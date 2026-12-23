//
// ReplicaSetURI.cpp
//
// Library: MongoDB
// Package: MongoDB
// Module:  ReplicaSetURI
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/MongoDB/ReplicaSetURI.h"
#include "ConnectionString.h"
#include "Poco/Exception.h"
#include "Poco/URI.h"
#include <optional>
#include <sstream>
#include <string_view>

using namespace std::string_literals;


namespace Poco::MongoDB {


namespace
{
	[[nodiscard]] std::string encodeUserInfo(std::string_view text)
		/// Percent-encodes a user name, a password or a database name.
	{
		std::string encoded;
		Poco::URI::encode(std::string(text), ":/?#[]@", encoded);
		return encoded;
	}


	[[nodiscard]] std::string encodeQueryPart(std::string_view text)
		/// Percent-encodes the value of an option.
	{
		std::string encoded;
		Poco::URI::encode(std::string(text), "?#/:;+@&=,", encoded);
		return encoded;
	}
}


ReplicaSetURI::ReplicaSetURI()
{
}


ReplicaSetURI::ReplicaSetURI(const std::string& uri)
{
	parse(uri);
}


ReplicaSetURI::~ReplicaSetURI()
{
}


const std::vector<std::string>& ReplicaSetURI::servers() const
{
	return _servers;
}


void ReplicaSetURI::setServers(const std::vector<std::string>& servers)
{
	_servers = servers;
}


void ReplicaSetURI::addServer(const std::string& server)
{
	_servers.push_back(server);
}


void ReplicaSetURI::clearServers()
{
	_servers.clear();
}


std::string ReplicaSetURI::replicaSet() const
{
	return _replicaSet;
}


void ReplicaSetURI::setReplicaSet(const std::string& name)
{
	_replicaSet = name;
}


ReadPreference ReplicaSetURI::readPreference() const
{
	return _readPreference;
}


void ReplicaSetURI::setReadPreference(const ReadPreference& pref)
{
	_readPreference = pref;
}


void ReplicaSetURI::setReadPreference(const std::string& mode)
{
	const std::optional<ReadPreference::Mode> readPreferenceMode = Impl::findReadPreferenceMode(mode);
	if (!readPreferenceMode.has_value())
	{
		throw Poco::InvalidArgumentException("Invalid read preference mode");
	}
	_readPreference = ReadPreference(*readPreferenceMode);
}


unsigned int ReplicaSetURI::connectTimeoutMS() const
{
	return _connectTimeoutMS;
}


void ReplicaSetURI::setConnectTimeoutMS(unsigned int timeoutMS)
{
	_connectTimeoutMS = timeoutMS;
}


unsigned int ReplicaSetURI::socketTimeoutMS() const
{
	return _socketTimeoutMS;
}


void ReplicaSetURI::setSocketTimeoutMS(unsigned int timeoutMS)
{
	_socketTimeoutMS = timeoutMS;
}


unsigned int ReplicaSetURI::heartbeatFrequencyMS() const
{
	return _heartbeatFrequencyMS;
}


void ReplicaSetURI::setHeartbeatFrequencyMS(unsigned int milliseconds)
{
	if (milliseconds < MIN_HEARTBEAT_FREQUENCY_MS)
	{
		throw Poco::InvalidArgumentException(
			"heartbeatFrequencyMS must be at least " +
			std::to_string(MIN_HEARTBEAT_FREQUENCY_MS) +
			" milliseconds per MongoDB SDAM specification");
	}
	_heartbeatFrequencyMS = milliseconds;
}


unsigned int ReplicaSetURI::reconnectRetries() const
{
	return _reconnectRetries;
}


void ReplicaSetURI::setReconnectRetries(unsigned int retries)
{
	_reconnectRetries = retries;
}


unsigned int ReplicaSetURI::reconnectDelay() const
{
	return _reconnectDelay;
}


void ReplicaSetURI::setReconnectDelay(unsigned int seconds)
{
	_reconnectDelay = seconds;
}


bool ReplicaSetURI::lazyDiscovery() const
{
	return _lazyDiscovery;
}


void ReplicaSetURI::setLazyDiscovery(bool lazy)
{
	_lazyDiscovery = lazy;
}


bool ReplicaSetURI::tls() const
{
	return _tls;
}


void ReplicaSetURI::setTLS(bool tls)
{
	_tls = tls;
}


std::string ReplicaSetURI::database() const
{
	return _database;
}


void ReplicaSetURI::setDatabase(const std::string& database)
{
	_database = database;
}


std::string ReplicaSetURI::username() const
{
	return _username;
}


void ReplicaSetURI::setUsername(const std::string& username)
{
	_username = username;
}


std::string ReplicaSetURI::password() const
{
	return _password;
}


void ReplicaSetURI::setPassword(const std::string& password)
{
	_password = password;
}


std::string ReplicaSetURI::authSource() const
{
	return _authSource;
}


void ReplicaSetURI::setAuthSource(const std::string& database)
{
	_authSource = database;
}


std::string ReplicaSetURI::authMechanism() const
{
	return _authMechanism;
}


void ReplicaSetURI::setAuthMechanism(const std::string& mechanism)
{
	_authMechanism = mechanism;
}


std::string ReplicaSetURI::toString() const
{
	const std::string redacted = "<redacted>"s;
	return buildURI(_username.empty() ? ""s : redacted, _password.empty() ? ""s : redacted);
}


std::string ReplicaSetURI::toStringWithCredentials() const
{
	return buildURI(encodeUserInfo(_username), encodeUserInfo(_password));
}


std::string ReplicaSetURI::buildURI(const std::string& username, const std::string& password) const
{
	if (_servers.empty())
	{
		throw Poco::InvalidArgumentException("Cannot generate URI: no servers configured");
	}

	std::ostringstream uri;

	// Scheme
	uri << "mongodb://";

	// User info
	if (!username.empty())
	{
		uri << username;
		if (!password.empty())
		{
			uri << ":" << password;
		}
		uri << "@";
	}

	// Hosts
	for (std::size_t i = 0; i < _servers.size(); ++i)
	{
		if (i > 0)
		{
			uri << ",";
		}
		uri << _servers[i];
	}

	// Database
	if (!_database.empty())
	{
		uri << "/" << encodeUserInfo(_database);
	}

	// Query parameters
	std::string queryString = buildQueryString();
	if (!queryString.empty())
	{
		// Add leading '/' if we don't have a database
		if (_database.empty())
		{
			uri << "/";
		}
		uri << "?" << queryString;
	}

	return uri.str();
}


void ReplicaSetURI::parse(const std::string& uri)
{
	const Impl::ConnectionString parsed = Impl::parseConnectionString(uri);

	// A URI that is rejected leaves the object unchanged.
	ReplicaSetURI result(*this);
	result._servers.clear();
	for (const auto& host: parsed.hosts)
	{
		result._servers.push_back(host.text);
	}
	result._database = parsed.database;
	result._username = parsed.username;
	result._password = parsed.password;
	result._authSource = parsed.authSource;
	result._authMechanism = parsed.authMechanism;

	// Another option keeps its value if the URI does not set it.
	result._replicaSet = parsed.replicaSet.value_or(_replicaSet);
	result._connectTimeoutMS = parsed.connectTimeoutMS.value_or(_connectTimeoutMS);
	result._socketTimeoutMS = parsed.socketTimeoutMS.value_or(_socketTimeoutMS);
	result._reconnectRetries = parsed.reconnectRetries.value_or(_reconnectRetries);
	result._reconnectDelay = parsed.reconnectDelay.value_or(_reconnectDelay);
	result._lazyDiscovery = parsed.lazyDiscovery.value_or(_lazyDiscovery);
	result._tls = parsed.tls.value_or(_tls);
	if (parsed.heartbeatFrequencyMS.has_value())
	{
		result.setHeartbeatFrequencyMS(*parsed.heartbeatFrequencyMS);
	}
	if (parsed.readPreferenceMode.has_value())
	{
		result._readPreference = ReadPreference(*parsed.readPreferenceMode);
	}
	*this = result;
}


std::string ReplicaSetURI::buildQueryString() const
{
	std::vector<std::string> params;

	if (!_replicaSet.empty())
	{
		params.push_back("replicaSet=" + encodeQueryPart(_replicaSet));
	}

	if (_readPreference.mode() != ReadPreference::Primary)
	{
		params.push_back("readPreference=" + _readPreference.toString());
	}

	if (_connectTimeoutMS != DEFAULT_CONNECT_TIMEOUT_MS)  // Only add if non-default
	{
		params.push_back("connectTimeoutMS=" + std::to_string(_connectTimeoutMS));
	}

	if (_socketTimeoutMS != DEFAULT_SOCKET_TIMEOUT_MS)  // Only add if non-default
	{
		params.push_back("socketTimeoutMS=" + std::to_string(_socketTimeoutMS));
	}

	if (_heartbeatFrequencyMS != DEFAULT_HEARTBEAT_FREQUENCY_MS)  // Only add if non-default
	{
		params.push_back("heartbeatFrequencyMS=" + std::to_string(_heartbeatFrequencyMS));
	}

	if (_reconnectRetries != DEFAULT_RECONNECT_RETRIES)  // Only add if non-default
	{
		params.push_back("reconnectRetries=" + std::to_string(_reconnectRetries));
	}

	if (_reconnectDelay != DEFAULT_RECONNECT_DELAY)  // Only add if non-default
	{
		params.push_back("reconnectDelay=" + std::to_string(_reconnectDelay));
	}

	if (_lazyDiscovery)  // Only add if non-default
	{
		params.push_back("lazyDiscovery=true"s);
	}

	if (_tls)  // Only add if non-default
	{
		params.push_back("tls=true"s);
	}

	if (!_authSource.empty())
	{
		params.push_back("authSource="s + encodeQueryPart(_authSource));
	}

	if (!_authMechanism.empty())
	{
		params.push_back("authMechanism="s + encodeQueryPart(_authMechanism));
	}

	if (params.empty())
	{
		return "";
	}

	std::ostringstream queryString;
	for (std::size_t i = 0; i < params.size(); ++i)
	{
		if (i > 0)
		{
			queryString << "&";
		}
		queryString << params[i];
	}

	return queryString.str();
}


} // namespace Poco::MongoDB
