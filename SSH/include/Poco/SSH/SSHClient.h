//
// SSHClient.h
//
// Library: SSH
// Package: SSH
// Module:  SSHClient
//
// Definition of the SSHClient class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC
// and Contributors.
//
// SPDX-License-Identifier: BSL-1.0
//


#ifndef SSH_SSHClient_INCLUDED
#define SSH_SSHClient_INCLUDED


#include "Poco/SSH/SSH.h"
#include "Poco/SSH/SSHTypes.h"
#include "Poco/Types.h"
#include <functional>
#include <string>


namespace Poco::SSH {


class SSH_API SSHClient
	/// SSH client for connecting to an SSH server.
	///
	/// Provides connect, authenticate (password or public key),
	/// and channel management. RAII - disconnects on destruction.
	///
	/// connect() accepts the host key of the server only if the known
	/// hosts files have it or the host key verifier accepts it, see
	/// setKnownHostsFile() and setHostKeyVerifier().
{
public:
	enum class HostKeyStatus
		/// Why connect() asks the host key verifier, see HostKey::status.
	{
		UNKNOWN,
			/// The known hosts files have no key for the host.
		CHANGED
			/// The known hosts files have another key for the host.
	};

	struct HostKey
		/// The host key a server presented in the key exchange.
	{
		std::string type;
			/// The key type as a known hosts file writes it, for example "ssh-ed25519".
		std::string publicKey;
			/// The public key in base64, as a known hosts file writes it.
		std::string fingerprint;
			/// The SHA-256 fingerprint of the public key in the form OpenSSH shows it:
			/// "SHA256:" followed by the hash in base64 without padding.
		HostKeyStatus status = HostKeyStatus::UNKNOWN;
	};

	using HostKeyVerifier = std::function<bool(const HostKey& hostKey)>;
		/// Decides whether connect() accepts a host key the known hosts
		/// files do not have, see setHostKeyVerifier().

	SSHClient();

	SSHClient(const SSHClient&) = delete;
	SSHClient& operator = (const SSHClient&) = delete;

	~SSHClient();

	void connect(const std::string& host, Poco::UInt16 port = 22);
		/// Connects to the SSH server at host:port.
		/// Performs key exchange automatically and checks the host key of
		/// the server against the known hosts files.
		///
		/// Throws a SSHHostKeyException, after disconnecting, when the host
		/// key is not in the known hosts files or differs from the key
		/// recorded there, unless the host key verifier accepts it.

	void setKnownHostsFile(const std::string& path);
		/// Sets the known hosts file connect() checks the host key of the
		/// server against. The file has the format of the known_hosts file
		/// of OpenSSH; a host with a port other than 22 is written as
		/// "[host]:port".
		///
		/// The default is the known hosts file of the user
		/// (~/.ssh/known_hosts). The global known hosts file of the system
		/// is read in any case.
		///
		/// Throws a SSHException for an empty path. A UserKnownHostsFile in
		/// the configuration files of OpenSSH does not override the file set
		/// here.

	void setHostKeyVerifier(HostKeyVerifier verifier);
		/// Sets the function connect() calls when the host key of the server
		/// is not in the known hosts files (HostKeyStatus::UNKNOWN) or
		/// differs from the key recorded there (HostKeyStatus::CHANGED).
		/// The function returns true to accept the key; connect() then
		/// continues and leaves the known hosts file unchanged, unless the
		/// function calls addToKnownHosts().
		///
		/// Without a verifier, connect() accepts only a host key the known
		/// hosts files have.

	void addToKnownHosts();
		/// Records the host key of the connected server in the known hosts
		/// file, so that a later connection to the host accepts the key
		/// without asking the verifier. A host key verifier calls this to
		/// accept a key the way the ssh command does.
		///
		/// Throws a SSHConnectionException when the client is not connected,
		/// and a SSHHostKeyException when the key cannot be written.

	bool authenticatePassword(const std::string& user, const std::string& password);
		/// Authenticates using username and password.
		/// Returns true on success.

	bool authenticatePublicKey(const std::string& user, const std::string& keyFile = "");
		/// Authenticates using public key.
		/// If keyFile is empty, tries default keys from ~/.ssh/.
		/// Returns true on success.

	[[nodiscard]] ssh_channel openShellChannel();
		/// Opens a session channel and requests a shell.
		/// Returns the channel on success, nullptr on failure.
		/// Caller owns the channel and must free it.

	void disconnect();
		/// Disconnects from the server.

	[[nodiscard]] bool isConnected() const;
		/// Returns true if connected.

	[[nodiscard]] ssh_session session() const;
		/// Returns the underlying ssh_session.

private:
	void verifyHostKey(const std::string& host);
		/// Checks the host key of the connected server against the known hosts
		/// files and asks the verifier for a key they do not have. Disconnects
		/// and throws a SSHHostKeyException for a key that is not accepted.

	void readServerHostKey(HostKey& hostKey) const;
		/// Fills type, publicKey and fingerprint with the host key of the connected server.

	ssh_session _session;
	bool _connected = false;
	std::string _knownHostsFile;
	HostKeyVerifier _hostKeyVerifier;
};


inline bool SSHClient::isConnected() const
{
	return _connected;
}


inline ssh_session SSHClient::session() const
{
	return _session;
}


} // namespace Poco::SSH


#endif // SSH_SSHClient_INCLUDED
