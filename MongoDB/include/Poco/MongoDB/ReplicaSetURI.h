//
// ReplicaSetURI.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  ReplicaSetURI
//
// Definition of the ReplicaSetURI class.
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_ReplicaSetURI_INCLUDED
#define MongoDB_ReplicaSetURI_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/ReadPreference.h"
#include <vector>
#include <string>


namespace Poco::MongoDB {


class MongoDB_API ReplicaSetURI
	/// Class for parsing and generating MongoDB replica set URIs.
	///
	/// This class handles parsing of MongoDB connection strings in the format:
	///   mongodb://[username:password@]host1[:port1][,host2[:port2],...][/[database][?options]]
	///
	/// It also provides functionality to:
	/// - Access and modify the list of servers
	/// - Access and modify configuration options
	/// - Generate a URI string from the current state
	///
	/// See the page "MongoDB Replica Sets" of the user guide for examples.
{
public:
	// Configuration constants (MongoDB specification compliance)
	static constexpr unsigned int DEFAULT_CONNECT_TIMEOUT_MS = 10000;
		/// Default connection timeout: 10 seconds

	static constexpr unsigned int DEFAULT_SOCKET_TIMEOUT_MS = 30000;
		/// Default socket timeout: 30 seconds

	static constexpr unsigned int DEFAULT_HEARTBEAT_FREQUENCY_MS = 10000;
		/// Default heartbeat frequency: 10 seconds

	static constexpr unsigned int MIN_HEARTBEAT_FREQUENCY_MS = 500;
		/// Minimum heartbeat frequency per MongoDB SDAM specification: 500 milliseconds

	static constexpr unsigned int DEFAULT_RECONNECT_RETRIES = 10;
		/// Default number of reconnect attempts

	static constexpr unsigned int DEFAULT_RECONNECT_DELAY = 1;
		/// Default reconnect delay: 1 second

public:
	ReplicaSetURI();
		/// Creates an empty ReplicaSetURI.

	explicit ReplicaSetURI(const std::string& uri);
		/// Creates a ReplicaSetURI by parsing the given MongoDB connection string.
		///
		/// Throws the exceptions of parse().

	~ReplicaSetURI();
		/// Destroys the ReplicaSetURI.

	// Server management
	[[nodiscard]] const std::vector<std::string>& servers() const;
		/// Returns the list of server addresses as strings (host:port format).
		/// Servers are NOT resolved - they remain as strings exactly as provided in the URI.

	void setServers(const std::vector<std::string>& servers);
		/// Sets the list of server addresses as strings (host:port format).

	void addServer(const std::string& server);
		/// Adds a server to the list as a string (host:port format).

	void clearServers();
		/// Clears the list of servers.

	// Configuration options
	[[nodiscard]] std::string replicaSet() const;
		/// Returns the replica set name, or empty string if not set.

	void setReplicaSet(const std::string& name);
		/// Sets the replica set name.

	[[nodiscard]] ReadPreference readPreference() const;
		/// Returns the read preference.

	void setReadPreference(const ReadPreference& pref);
		/// Sets the read preference.

	void setReadPreference(const std::string& mode);
		/// Sets the read preference from a string mode.
		/// Valid modes: primary, primaryPreferred, secondary, secondaryPreferred, nearest.
		/// The mode is not case-sensitive.
		///
		/// Throws Poco::InvalidArgumentException for any other mode.

	[[nodiscard]] unsigned int connectTimeoutMS() const;
		/// Returns the connection timeout in milliseconds.

	void setConnectTimeoutMS(unsigned int timeoutMS);
		/// Sets the connection timeout in milliseconds.

	[[nodiscard]] unsigned int socketTimeoutMS() const;
		/// Returns the socket timeout in milliseconds.

	void setSocketTimeoutMS(unsigned int timeoutMS);
		/// Sets the socket timeout in milliseconds.

	[[nodiscard]] unsigned int heartbeatFrequencyMS() const;
		/// Returns the heartbeat frequency in milliseconds.

	void setHeartbeatFrequencyMS(unsigned int milliseconds);
		/// Sets the heartbeat frequency in milliseconds.
		/// Throws Poco::InvalidArgumentException if milliseconds < MIN_HEARTBEAT_FREQUENCY_MS (500).
		/// Per MongoDB SDAM specification, minimum value is 500 milliseconds.

	[[nodiscard]] unsigned int reconnectRetries() const;
		/// Returns the number of reconnection retries.

	void setReconnectRetries(unsigned int retries);
		/// Sets the number of reconnection retries.

	[[nodiscard]] unsigned int reconnectDelay() const;
		/// Returns the reconnection delay in seconds.

	void setReconnectDelay(unsigned int seconds);
		/// Sets the reconnection delay in seconds.

	[[nodiscard]] bool lazyDiscovery() const;
		/// Returns true if the ReplicaSet defers topology discovery to its first
		/// use (option lazyDiscovery, see ReplicaSet::Config::lazyDiscovery).

	void setLazyDiscovery(bool lazy);
		/// Sets whether the ReplicaSet defers topology discovery to its first use.
		/// toString() writes the option only if it is true.

	[[nodiscard]] bool tls() const;
		/// Returns true if connections must use TLS (option tls, or its alias ssl,
		/// see ReplicaSet::Config::tls).

	void setTLS(bool tls);
		/// Sets whether connections must use TLS.
		/// toString() writes the option only if it is true.

	[[nodiscard]] std::string database() const;
		/// Returns the database name from the URI path, or empty string if not set.

	void setDatabase(const std::string& database);
		/// Sets the database name.

	[[nodiscard]] std::string username() const;
		/// Returns the username, or empty string if not set.

	void setUsername(const std::string& username);
		/// Sets the username.

	[[nodiscard]] std::string password() const;
		/// Returns the password, or empty string if not set.

	void setPassword(const std::string& password);
		/// Sets the password.

	[[nodiscard]] std::string authSource() const;
		/// Returns the database that authentication uses (option authSource),
		/// or empty string if not set.

	void setAuthSource(const std::string& database);
		/// Sets the database that authentication uses. An empty name clears the option.

	[[nodiscard]] std::string authMechanism() const;
		/// Returns the authentication mechanism (option authMechanism),
		/// or empty string if not set.

	void setAuthMechanism(const std::string& mechanism);
		/// Sets the authentication mechanism. An empty name clears the option.

	// URI generation
	[[nodiscard]] std::string toString() const;
		/// Generates a MongoDB connection string from the current configuration.
		/// Format: mongodb://[username:password@]host1:port1[,host2:port2,...][/database][?options]
		///
		/// Writes "<redacted>" in place of the user name and of the password. With
		/// credentials, the string is a text for display and logs and not for parse(),
		/// which takes the marker as the user name.
		///
		/// Throws Poco::InvalidArgumentException if no servers are set, or for read
		/// preference tags that a URI cannot express: a value that is not a string or
		/// contains ',', or a name that contains ',' or ':'.

	[[nodiscard]] std::string toStringWithCredentials() const;
		/// Generates the connection string with user name and password.
		///
		/// The string is percent-encoded where needed. For a configuration that parse()
		/// accepts, parse() reads it back to the same configuration.
		///
		/// Throws the exceptions of toString().

	// Parsing
	void parse(const std::string& uri);
		/// Parses a MongoDB connection string and updates the configuration.
		///
		/// Replaces the servers, the database, the user name, the password, authSource
		/// and authMechanism; another option keeps its value if the URI does not set it.
		/// Options are separated by '&' or ';'; their names are not case-sensitive, and a
		/// ';' of a value is percent-encoded. User name, password and database are
		/// percent-decoded, and a '#' does not start a fragment. Unknown options are
		/// ignored, and so are an integer or boolean option with an empty value and an
		/// authMechanism other than "SCRAM-SHA-256" and "SCRAM-SHA-1" in a URI without a
		/// user name.
		///
		/// The option readPreference replaces the whole read preference, so that tags and
		/// maximum staleness are those of the URI. readPreferenceTags is one tag set,
		/// "name:value,name:value", or empty for no tags; maxStalenessSeconds is a positive
		/// number, or -1 for no limit.
		///
		/// After an exception the object is unchanged. The text of the exception contains
		/// no part of the URI. Throws:
		///
		///   - Poco::UnknownURISchemeException if the URI does not start with "mongodb://",
		///     in lower case.
		///   - Poco::SyntaxException if the URI format is invalid, which includes
		///     user information that is not percent-encoded, an '@' in the database name
		///     that is not percent-encoded, an empty host or one with a control character
		///     or a '#', a port that is not a number from 1 to 65535, an option without '='
		///     and an invalid value of an option; if tls and ssl have different values; or
		///     for a SCRAM authMechanism without a user name; or for tags or a positive
		///     maxStalenessSeconds with the read preference primary.
		///   - Poco::NotImplementedException for a second readPreferenceTags.
		///   - Poco::InvalidArgumentException for a heartbeatFrequencyMS below
		///     MIN_HEARTBEAT_FREQUENCY_MS.

private:
	[[nodiscard]] std::string buildURI(const std::string& username, const std::string& password) const;
		/// Builds the connection string with the given percent-encoded user name and password.

	[[nodiscard]] std::string buildQueryString() const;
		/// Builds the query string from current configuration options.

	std::vector<std::string> _servers;
		/// Server addresses stored as strings (host:port format).
		/// NOT resolved to avoid DNS errors for non-existent hosts.

	std::string _replicaSet;
	ReadPreference _readPreference{ReadPreference::Primary};
	unsigned int _connectTimeoutMS{DEFAULT_CONNECT_TIMEOUT_MS};
	unsigned int _socketTimeoutMS{DEFAULT_SOCKET_TIMEOUT_MS};
	unsigned int _heartbeatFrequencyMS{DEFAULT_HEARTBEAT_FREQUENCY_MS};
	unsigned int _reconnectRetries{DEFAULT_RECONNECT_RETRIES};
	unsigned int _reconnectDelay{DEFAULT_RECONNECT_DELAY};
	bool _lazyDiscovery{false};
	bool _tls{false};
	std::string _database;
	std::string _username;
	std::string _password;
	std::string _authSource;
	std::string _authMechanism;
};


} // namespace Poco::MongoDB


#endif // MongoDB_ReplicaSetURI_INCLUDED
