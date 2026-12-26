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


	[[nodiscard]] std::string formatTags(const Document& tags)
		/// Returns the percent-encoded option value for the tag set.
		/// Throws Poco::InvalidArgumentException for a tag that a connection string cannot express.
	{
		std::vector<std::string> names;
		tags.elementNames(names);
		std::string result;
		for (const auto& name: names)
		{
			if (!tags.isType<std::string>(name) || name.find_first_of(",:") != std::string::npos ||
				tags.get<std::string>(name).find(',') != std::string::npos)
			{
				throw Poco::InvalidArgumentException("The read preference tags cannot be written to a MongoDB URI");
			}
			if (!result.empty())
			{
				result += ',';
			}
			result += encodeQueryPart(name) + ':' + encodeQueryPart(tags.get<std::string>(name));
		}
		return result;
	}


	[[nodiscard]] ReadPreference applyReadPreference(const Impl::ConnectionString& parsed, const ReadPreference& current)
		/// Returns the read preference of a ReplicaSetURI with the read preference current
		/// after it has read the connection string: the option readPreference replaces
		/// the whole read preference, readPreferenceTags its tags and
		/// maxStalenessSeconds its maximum staleness.
		///
		/// Throws Poco::NotImplementedException for more than one tag set, and
		/// Poco::SyntaxException for tags or a maximum staleness with the mode primary.
	{
		if (parsed.readPreferenceTags.size() > 1)
		{
			throw Poco::NotImplementedException("The MongoDB URI option readPreferenceTags is supported once");
		}
		ReadPreference result = parsed.readPreferenceMode.has_value() ? ReadPreference(*parsed.readPreferenceMode) : current;
		if (!parsed.readPreferenceTags.empty() || parsed.maxStalenessSeconds.has_value())
		{
			result = ReadPreference(result.mode(),
				parsed.readPreferenceTags.empty() ? result.tags() : parsed.readPreferenceTags.front(),
				parsed.maxStalenessSeconds.value_or(result.maxStalenessSeconds()));
			if (result.mode() == ReadPreference::Primary && (!result.tags().empty() || result.maxStalenessSeconds() > 0))
			{
				throw Poco::SyntaxException("The MongoDB URI options readPreferenceTags and maxStalenessSeconds need a readPreference other than primary");
			}
		}
		return result;
	}
}


ReplicaSetURI::ReplicaSetURI() = default;


ReplicaSetURI::ReplicaSetURI(const std::string& uri)
{
	parse(uri);
}


ReplicaSetURI::~ReplicaSetURI() = default;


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
	result._readPreference = applyReadPreference(parsed, _readPreference);
	*this = result;
}


std::string ReplicaSetURI::buildQueryString() const
{
	Poco::URI uri;

	if (!_replicaSet.empty())
	{
		uri.addQueryParameter("replicaSet", _replicaSet);
	}

	if (_readPreference.mode() != ReadPreference::Primary)
	{
		uri.addQueryParameter("readPreference", std::string(Impl::readPreferenceModeName(_readPreference.mode())));
	}

	if (!_readPreference.tags().empty())
	{
		// addQueryParameter() would percent-encode the separators ':' and ','.
		const std::string query = uri.getRawQuery();
		uri.setRawQuery(query + (query.empty() ? "" : "&") + "readPreferenceTags=" + formatTags(_readPreference.tags()));
	}

	if (_readPreference.maxStalenessSeconds() > 0)
	{
		uri.addQueryParameter("maxStalenessSeconds", std::to_string(_readPreference.maxStalenessSeconds()));
	}

	if (_connectTimeoutMS != DEFAULT_CONNECT_TIMEOUT_MS)  // Only add if non-default
	{
		uri.addQueryParameter("connectTimeoutMS", std::to_string(_connectTimeoutMS));
	}

	if (_socketTimeoutMS != DEFAULT_SOCKET_TIMEOUT_MS)  // Only add if non-default
	{
		uri.addQueryParameter("socketTimeoutMS", std::to_string(_socketTimeoutMS));
	}

	if (_heartbeatFrequencyMS != DEFAULT_HEARTBEAT_FREQUENCY_MS)  // Only add if non-default
	{
		uri.addQueryParameter("heartbeatFrequencyMS", std::to_string(_heartbeatFrequencyMS));
	}

	if (_reconnectRetries != DEFAULT_RECONNECT_RETRIES)  // Only add if non-default
	{
		uri.addQueryParameter("reconnectRetries", std::to_string(_reconnectRetries));
	}

	if (_reconnectDelay != DEFAULT_RECONNECT_DELAY)  // Only add if non-default
	{
		uri.addQueryParameter("reconnectDelay", std::to_string(_reconnectDelay));
	}

	if (_lazyDiscovery)  // Only add if non-default
	{
		uri.addQueryParameter("lazyDiscovery", "true");
	}

	if (_tls)  // Only add if non-default
	{
		uri.addQueryParameter("tls", "true");
	}

	if (!_authSource.empty())
	{
		uri.addQueryParameter("authSource", _authSource);
	}

	if (!_authMechanism.empty())
	{
		uri.addQueryParameter("authMechanism", _authMechanism);
	}

	return uri.getRawQuery();
}


} // namespace Poco::MongoDB
