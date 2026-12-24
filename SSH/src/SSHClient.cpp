//
// SSHClient.cpp
//
// Library: SSH
// Package: SSH
// Module:  SSHClient
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC
// and Contributors.
//
// SPDX-License-Identifier: BSL-1.0
//


#include "Poco/SSH/SSHClient.h"
#include "Poco/SSH/SSHException.h"
#include <libssh/libssh.h>
#include <memory>
#include <utility>


namespace Poco::SSH {


SSHClient::SSHClient():
	_session(ssh_new())
{
	if (_session == nullptr)
		throw SSHException("Failed to create SSH session");
}


SSHClient::~SSHClient()
{
	disconnect();
	if (_session != nullptr)
	{
		ssh_free(_session);
		_session = nullptr;
	}
}


void SSHClient::connect(const std::string& host, Poco::UInt16 port)
{
	if (_connected)
		disconnect();

	int p = port;
	ssh_options_set(_session, SSH_OPTIONS_HOST, host.c_str());
	ssh_options_set(_session, SSH_OPTIONS_PORT, &p);
	// ssh_connect() would read the configuration files of OpenSSH after the
	// options set here; read them first, so that UserKnownHostsFile and
	// StrictHostKeyChecking there cannot override the host key check.
	if (ssh_options_parse_config(_session, nullptr) != SSH_OK)
		throw SSHConnectionException("Cannot read the SSH configuration files", ssh_get_error(_session));
	if (!_knownHostsFile.empty() && ssh_options_set(_session, SSH_OPTIONS_KNOWNHOSTS, _knownHostsFile.c_str()) != SSH_OK)
		throw SSHConnectionException("Cannot set the known hosts file", _knownHostsFile);
	const int strictHostKeyChecking = 1;
	if (ssh_options_set(_session, SSH_OPTIONS_STRICTHOSTKEYCHECK, &strictHostKeyChecking) != SSH_OK)
		throw SSHConnectionException("Cannot enable strict host key checking", ssh_get_error(_session));

	int rc = ssh_connect(_session);
	if (rc != SSH_OK)
	{
		std::string err = ssh_get_error(_session);
		throw SSHConnectionException("SSH connect failed: " + err);
	}

	_connected = true;
	verifyHostKey(host);
}


void SSHClient::setKnownHostsFile(const std::string& path)
{
	if (path.empty())
		throw SSHException("The name of the known hosts file is empty");

	// connect() sets the option after it has read the configuration files of OpenSSH
	_knownHostsFile = path;
}


void SSHClient::setHostKeyVerifier(HostKeyVerifier verifier)
{
	_hostKeyVerifier = std::move(verifier);
}


void SSHClient::addToKnownHosts()
{
	if (!_connected)
		throw SSHConnectionException("Not connected");

	if (ssh_session_update_known_hosts(_session) != SSH_OK)
		throw SSHHostKeyException("Cannot record the host key of the server", ssh_get_error(_session));
}


void SSHClient::verifyHostKey(const std::string& host)
{
	// The key exchange alone does not authenticate the server: without this
	// check, any host that answers on the way to the server gets the credentials.
	HostKey hostKey;
	switch (ssh_session_is_known_server(_session))
	{
	case SSH_KNOWN_HOSTS_OK:
		return;
	case SSH_KNOWN_HOSTS_UNKNOWN:
	case SSH_KNOWN_HOSTS_NOT_FOUND:
		hostKey.status = HostKeyStatus::UNKNOWN;
		break;
	case SSH_KNOWN_HOSTS_CHANGED:
	case SSH_KNOWN_HOSTS_OTHER:
		hostKey.status = HostKeyStatus::CHANGED;
		break;
	default:
		{
			const std::string err = ssh_get_error(_session);
			disconnect();
			throw SSHHostKeyException("Cannot check the host key of " + host, err);
		}
	}

	bool accepted = false;
	try
	{
		readServerHostKey(hostKey);
		accepted = _hostKeyVerifier != nullptr && _hostKeyVerifier(hostKey);
	}
	catch (...)
	{
		disconnect();
		throw;
	}
	if (!accepted)
	{
		disconnect();
		const std::string key = hostKey.type + " " + hostKey.fingerprint;
		if (hostKey.status == HostKeyStatus::CHANGED)
			throw SSHHostKeyException("Host key of " + host + " differs from the known hosts entry", key);
		else
			throw SSHHostKeyException("Host key of " + host + " is not in the known hosts files", key);
	}
}


void SSHClient::readServerHostKey(HostKey& hostKey) const
{
	ssh_key key = nullptr;
	if (ssh_get_server_publickey(_session, &key) != SSH_OK)
		throw SSHHostKeyException("Cannot read the host key of the server", ssh_get_error(_session));
	const std::unique_ptr<ssh_key_struct, void (*)(ssh_key)> keyGuard(key, ssh_key_free);

	unsigned char* hash = nullptr;
	std::size_t hashLength = 0;
	if (ssh_get_publickey_hash(key, SSH_PUBLICKEY_HASH_SHA256, &hash, &hashLength) != SSH_OK)
		throw SSHHostKeyException("Cannot hash the host key of the server");
	const std::unique_ptr<char, void (*)(char*)> fingerprint(
		ssh_get_fingerprint_hash(SSH_PUBLICKEY_HASH_SHA256, hash, hashLength), ssh_string_free_char);
	ssh_clean_pubkey_hash(&hash);

	char* base64 = nullptr;
	if (fingerprint == nullptr || ssh_pki_export_pubkey_base64(key, &base64) != SSH_OK)
		throw SSHHostKeyException("Cannot encode the host key of the server");
	const std::unique_ptr<char, void (*)(char*)> publicKey(base64, ssh_string_free_char);

	const char* type = ssh_key_type_to_char(ssh_key_type(key));
	hostKey.type = type != nullptr ? type : "";
	hostKey.publicKey = publicKey.get();
	hostKey.fingerprint = fingerprint.get();
}


bool SSHClient::authenticatePassword(const std::string& user, const std::string& password)
{
	if (!_connected)
		throw SSHConnectionException("Not connected");

	int rc = ssh_userauth_password(_session, user.c_str(), password.c_str());
	return rc == SSH_AUTH_SUCCESS;
}


bool SSHClient::authenticatePublicKey(const std::string& user, const std::string& keyFile)
{
	if (!_connected)
		throw SSHConnectionException("Not connected");

	int rc = SSH_AUTH_ERROR;
	if (keyFile.empty())
	{
		rc = ssh_userauth_publickey_auto(_session, user.c_str(), nullptr);
	}
	else
	{
		ssh_key key = nullptr;
		// Passphrase-protected keys are not supported here: the passphrase
		// callback is nullptr, so ssh_pki_import_privkey_file fails fast
		// rather than blocking on interactive prompting.
		const int importRc = ssh_pki_import_privkey_file(keyFile.c_str(), nullptr, nullptr, nullptr, &key);
		if (importRc != SSH_OK)
			return false;
		rc = ssh_userauth_publickey(_session, user.c_str(), key);
		ssh_key_free(key);
	}

	return rc == SSH_AUTH_SUCCESS;
}


ssh_channel SSHClient::openShellChannel()
{
	if (!_connected)
		throw SSHConnectionException("Not connected");

	ssh_channel channel = ssh_channel_new(_session);
	if (channel == nullptr)
		return nullptr;

	if (ssh_channel_open_session(channel) != SSH_OK)
	{
		ssh_channel_free(channel);
		return nullptr;
	}

	if (ssh_channel_request_pty(channel) != SSH_OK)
	{
		ssh_channel_close(channel);
		ssh_channel_free(channel);
		return nullptr;
	}

	if (ssh_channel_request_shell(channel) != SSH_OK)
	{
		ssh_channel_close(channel);
		ssh_channel_free(channel);
		return nullptr;
	}

	return channel;
}


void SSHClient::disconnect()
{
	if (_connected)
	{
		ssh_disconnect(_session);
		_connected = false;
	}
}


} // namespace Poco::SSH
