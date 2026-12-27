//
// ConnectionString.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  ConnectionString
//
// The parser of the MongoDB connection string, which Connection and ReplicaSetURI use.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_ConnectionString_INCLUDED
#define MongoDB_ConnectionString_INCLUDED


#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/ReadPreference.h"
#include "Poco/Types.h"
#include <optional>
#include <string>
#include <string_view>
#include <vector>


namespace Poco::MongoDB::Impl {


struct ConnectionString
	/// The parts of a MongoDB connection string. An option that the string does not
	/// set has no value or is empty.
{
	static constexpr Poco::UInt16 DEFAULT_PORT = 27017;

	struct Host
		/// One host of a connection string.
	{
		std::string text;
			/// The host as written, with its port if the string gives one.
		std::string name;
			/// The host name or address without its port, an IPv6 address without its
			/// brackets, in lower case unless it starts with '%'.
		Poco::UInt16 port{DEFAULT_PORT};
	};

	std::vector<Host> hosts;
	std::string username;
	std::string password;
	std::string database;
	std::string authSource;
	std::string authMechanism;
	std::optional<std::string> replicaSet;
	std::optional<ReadPreference::Mode> readPreferenceMode;
	std::vector<Document> readPreferenceTags;
		/// One tag set for each option readPreferenceTags.
	std::optional<Poco::Int64> maxStalenessSeconds;
	std::optional<bool> tls;
	std::optional<unsigned> connectTimeoutMS;
	std::optional<unsigned> socketTimeoutMS;
	std::optional<unsigned> heartbeatFrequencyMS;
	std::optional<unsigned> reconnectRetries;
	std::optional<unsigned> reconnectDelay;
	std::optional<bool> lazyDiscovery;
};


[[nodiscard]] ConnectionString parseConnectionString(const std::string& uri);
	/// Parses a MongoDB connection string. The result has at least one host, an
	/// authSource that is not empty if the string sets it, and an authMechanism
	/// that is empty or one of Database::authenticate().
	///
	/// The text of an exception contains no part of the string. Throws:
	///
	///   - Poco::UnknownURISchemeException if the string does not start with
	///     "mongodb://".
	///   - Poco::SyntaxException for user information that is not percent-encoded
	///     or has no user name, for an '@' in the path that is not percent-encoded,
	///     for a host or a port that is not valid, for a string without a host, for
	///     a path or options that are not valid, for an option without a name or
	///     without '=', for an invalid value of an option, for different values of
	///     tls and ssl, and for a SCRAM authMechanism without a user name.

void checkCredentials(std::string_view username, std::string_view password, std::string_view mechanism);
	/// Throws Poco::InvalidArgumentException or Poco::NotImplementedException for
	/// credentials that Database::authenticate() cannot use. Three empty arguments,
	/// which stand for no credentials, are valid.

[[nodiscard]] std::optional<ReadPreference::Mode> findReadPreferenceMode(std::string_view name);
	/// Returns the read preference mode with the given name, which is not
	/// case-sensitive, or no value if no mode has that name.

[[nodiscard]] std::string_view readPreferenceModeName(ReadPreference::Mode mode);
	/// Returns the name of the mode, as a connection string and the element
	/// $readPreference have it.


} // namespace Poco::MongoDB::Impl


#endif // MongoDB_ConnectionString_INCLUDED
