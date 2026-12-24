//
// ConnectionString.cpp
//
// Library: MongoDB
// Package: MongoDB
// Module:  ConnectionString
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ConnectionString.h"
#include "Poco/MongoDB/Database.h"
#include "Poco/Ascii.h"
#include "Poco/Exception.h"
#include "Poco/String.h"
#include "Poco/StringTokenizer.h"
#include "Poco/URI.h"
#include <algorithm>
#include <charconv>
#include <system_error>


namespace Poco::MongoDB::Impl {


namespace
{
	struct ReadPreferenceName
	{
		ReadPreference::Mode mode;
		std::string_view name;
	};


	constexpr ReadPreferenceName READ_PREFERENCE_NAMES[] {
		{ ReadPreference::Primary, "primary" },
		{ ReadPreference::PrimaryPreferred, "primaryPreferred" },
		{ ReadPreference::Secondary, "secondary" },
		{ ReadPreference::SecondaryPreferred, "secondaryPreferred" },
		{ ReadPreference::Nearest, "nearest" }
	};


	[[nodiscard]] std::string_view extractCredentials(std::string_view text, ConnectionString& result)
		/// Stores the decoded user name and password of text, a connection string
		/// without its scheme, in result. Returns the text after the user information.
		///
		/// The user information ends at the last '@' before the first '/' or '?'.
		/// Throws Poco::SyntaxException if the user information is not percent-encoded
		/// or has no user name, or if an '@' that is not percent-encoded stands in the
		/// path.
	{
		static constexpr const char* NOT_ENCODED = "User name, password and database name of a MongoDB URI must be percent-encoded";
		const std::string_view::size_type authorityEnd = std::min(text.find_first_of("/?"), text.size());
		// An '@' in the path ends user information that has a '/' which is not percent-encoded.
		const std::string_view::size_type pathEnd = std::min(text.find('?', authorityEnd), text.size());
		if (text.find('@', authorityEnd) < pathEnd)
			throw Poco::SyntaxException(NOT_ENCODED);

		const std::string_view::size_type userInfoEnd = text.substr(0, authorityEnd).rfind('@');
		if (userInfoEnd == std::string_view::npos)
			return text;

		const std::string userInfo(text.substr(0, userInfoEnd));
		const auto isInvalid = [](unsigned char c) { return c == '@' || Poco::Ascii::hasProperties(c, Poco::Ascii::ACP_CONTROL); };
		if (std::ranges::any_of(userInfo, isInvalid) || std::ranges::count(userInfo, ':') > 1)
			throw Poco::SyntaxException(NOT_ENCODED);

		const std::string::size_type usernameEnd = std::min(userInfo.find(':'), userInfo.size());
		try
		{
			Poco::URI::decode(userInfo.substr(0, usernameEnd), result.username);
			if (usernameEnd < userInfo.size())
				Poco::URI::decode(userInfo.substr(usernameEnd + 1), result.password);
		}
		catch (const Poco::SyntaxException&)
		{
			throw Poco::SyntaxException(NOT_ENCODED);
		}
		if (result.username.empty())
			throw Poco::SyntaxException("A MongoDB URI with credentials needs a user name");

		return text.substr(userInfoEnd + 1);
	}


	[[nodiscard]] ConnectionString::Host parseHost(std::string_view text)
		/// Returns one host of the host list. Throws Poco::SyntaxException if the host
		/// is empty or contains a control character or a '#', or if the brackets of an
		/// IPv6 address or the port are not valid.
	{
		std::string_view::size_type hostEnd = std::min(text.find(':'), text.size());
		std::string_view name = text.substr(0, hostEnd);
		bool validHost = !name.empty();
		if (text.starts_with('['))
		{
			const std::string_view::size_type bracket = text.find(']');
			validHost = bracket != std::string_view::npos && bracket > 1;
			if (validHost)
			{
				hostEnd = bracket + 1;
				name = text.substr(1, bracket - 1);
				validHost = hostEnd == text.size() || text[hostEnd] == ':';
			}
		}
		const auto isInvalid = [](unsigned char c) { return c == '#' || Poco::Ascii::hasProperties(c, Poco::Ascii::ACP_CONTROL); };
		if (!validHost || std::ranges::any_of(name, isInvalid))
			throw Poco::SyntaxException("Invalid host in the MongoDB URI");

		ConnectionString::Host result;
		result.text = text;
		result.name = name;
		if (!result.name.starts_with('%'))
			Poco::toLowerInPlace(result.name);
		if (hostEnd < text.size())
		{
			const char* pEnd = text.data() + text.size();
			const auto [pParsed, error] = std::from_chars(text.data() + hostEnd + 1, pEnd, result.port);
			if (error != std::errc() || pParsed != pEnd || result.port == 0)
				throw Poco::SyntaxException("Invalid port in the MongoDB URI");
		}
		return result;
	}


	[[nodiscard]] Poco::URI parsePathAndQuery(std::string_view text, Poco::URI::QueryParameters& options)
		/// Parses the path and the options of a connection string, the text from the
		/// first '/' or '?' after the hosts. '&' or ';' separate the options, and a
		/// '#' is read as text. Throws Poco::URISyntaxException if the text is not valid.
	{
		try
		{
			// A connection string has no fragment: a '#' is text.
			Poco::URI result(Poco::replace(std::string("mongodb://localhost").append(text), "#", "%23"));
			// ';' separates options as '&' does.
			std::string query = result.getRawQuery();
			std::ranges::replace(query, ';', '&');
			result.setRawQuery(query);
			options = result.getQueryParameters();
			return result;
		}
		catch (const Poco::SyntaxException&)
		{
			throw Poco::URISyntaxException("Invalid MongoDB URI");
		}
	}


	void checkDatabaseName(const std::string& database)
		/// Throws Poco::SyntaxException if the decoded database name has a character that
		/// is not valid in the name of a database.
	{
		if (database.find_first_of("/\\ \"$") != std::string::npos)
			throw Poco::SyntaxException("Invalid auth database in the MongoDB URI");
	}


	void checkQuery(std::string_view rawQuery)
		/// Throws Poco::SyntaxException if an option has no name or no '='.
	{
		const Poco::StringTokenizer options(std::string(rawQuery), "&", Poco::StringTokenizer::TOK_IGNORE_EMPTY);
		for (const auto& option: options)
		{
			const std::string::size_type nameEnd = option.find('=');
			if (nameEnd == 0 || nameEnd == std::string::npos)
				throw Poco::SyntaxException("Invalid option in the MongoDB URI");
		}
	}


	[[noreturn]] void throwInvalidOption(const char* name)
		/// Throws the Poco::SyntaxException for an invalid value of the option name.
	{
		throw Poco::SyntaxException(std::string("Invalid value of the MongoDB URI option ") + name);
	}


	[[nodiscard]] bool parseBoolOption(const char* name, const std::string& value)
		/// Returns the value of a boolean option, "true" or "false".
		/// Throws Poco::SyntaxException for any other text.
	{
		if (value == "true")
			return true;
		if (value == "false")
			return false;
		throwInvalidOption(name);
	}


	[[nodiscard]] unsigned parseUnsignedOption(const char* name, const std::string& value)
		/// Returns the value of an integer option, which has only decimal digits.
		/// Throws Poco::SyntaxException for any other text and for a value out of range.
	{
		unsigned result = 0;
		const char* pEnd = value.data() + value.size();
		const auto [pParsed, error] = std::from_chars(value.data(), pEnd, result);
		if (error != std::errc() || pParsed != pEnd)
			throwInvalidOption(name);
		return result;
	}


	void parseTLSOption(const char* name, const std::string& value, std::optional<bool>& tls)
		/// Stores the value of an instance of the options tls and ssl.
		///
		/// Throws Poco::SyntaxException if the value differs from the one of an earlier instance.
	{
		const bool enabled = parseBoolOption(name, value);
		if (tls.value_or(enabled) != enabled)
			throw Poco::SyntaxException("Conflicting values of the MongoDB URI options tls and ssl");
		tls = enabled;
	}


	void checkAuthSource(const std::string& authSource)
		/// Throws Poco::SyntaxException if the value of the option authSource is empty.
	{
		if (authSource.empty())
			throwInvalidOption("authSource");
	}


	[[nodiscard]] bool isSupportedAuthMechanism(std::string_view mechanism)
		/// Returns true for the mechanisms of Database::authenticate().
	{
		return mechanism == Database::AUTH_SCRAM_SHA1 || mechanism == Database::AUTH_SCRAM_SHA256;
	}


	[[nodiscard]] bool acceptAuthMechanism(const std::string& mechanism, bool credentialsPresent)
		/// Returns true if the value of the option authMechanism applies, and false if it is ignored.
		///
		/// Throws Poco::SyntaxException for a mechanism that is not supported in a URI with
		/// credentials, and for a supported one in a URI without them.
	{
		const bool supported = isSupportedAuthMechanism(mechanism);
		if (credentialsPresent && !supported)
			throwInvalidOption("authMechanism");
		if (!credentialsPresent && supported)
			throw Poco::SyntaxException("The MongoDB URI option authMechanism needs a user name");
		return supported;
	}


	[[nodiscard]] Document parseTags(const std::string& value)
		/// Returns the tag set of the option value "name:value,name:value".
		/// Throws Poco::SyntaxException for a tag without ':'.
	{
		Document tags;
		if (value.empty())
			return tags;

		const Poco::StringTokenizer pairs(value, ",");
		for (const auto& pair: pairs)
		{
			const std::string::size_type nameEnd = pair.find(':');
			if (nameEnd == std::string::npos)
				throwInvalidOption("readPreferenceTags");
			tags.add(pair.substr(0, nameEnd), pair.substr(nameEnd + 1));
		}
		return tags;
	}


	[[nodiscard]] Poco::Int64 parseMaxStaleness(const std::string& value)
		/// Returns the value of the option maxStalenessSeconds, "-1" or a positive number.
		/// Throws Poco::SyntaxException for any other text.
	{
		if (value == "-1")
			return ReadPreference::NO_MAX_STALENESS;

		const unsigned seconds = parseUnsignedOption("maxStalenessSeconds", value);
		if (seconds == 0)
			throwInvalidOption("maxStalenessSeconds");
		return seconds;
	}


	void parseOptions(const Poco::URI::QueryParameters& options, ConnectionString& result)
		/// Stores the values of the options in result, whose user name is already set.
		/// The last instance of an option applies.
		///
		/// Throws Poco::SyntaxException for an invalid value of an option.
	{
		for (const auto& [key, value]: options)
		{
			const std::string name = Poco::toLower(key);
			if (name == "replicaset")
			{
				result.replicaSet = value;
			}
			else if (name == "readpreference")
			{
				result.readPreferenceMode = findReadPreferenceMode(value);
				if (!result.readPreferenceMode.has_value())
					throwInvalidOption("readPreference");
			}
			else if (name == "readpreferencetags")
			{
				result.readPreferenceTags.push_back(parseTags(value));
			}
			else if (name == "authsource")
			{
				checkAuthSource(value);
				result.authSource = value;
			}
			else if (name == "authmechanism")
			{
				if (acceptAuthMechanism(value, !result.username.empty()))
					result.authMechanism = value;
			}
			else if (value.empty())
			{
				// An integer or boolean option with an empty value is ignored.
				continue;
			}
			else if (name == "maxstalenessseconds")
				result.maxStalenessSeconds = parseMaxStaleness(value);
			else if (name == "connecttimeoutms")
				result.connectTimeoutMS = parseUnsignedOption("connectTimeoutMS", value);
			else if (name == "sockettimeoutms")
				result.socketTimeoutMS = parseUnsignedOption("socketTimeoutMS", value);
			else if (name == "heartbeatfrequencyms")
				result.heartbeatFrequencyMS = parseUnsignedOption("heartbeatFrequencyMS", value);
			else if (name == "reconnectretries")
				result.reconnectRetries = parseUnsignedOption("reconnectRetries", value);
			else if (name == "reconnectdelay")
				result.reconnectDelay = parseUnsignedOption("reconnectDelay", value);
			else if (name == "lazydiscovery")
				result.lazyDiscovery = parseBoolOption("lazyDiscovery", value);
			else if (name == "tls")
				parseTLSOption("tls", value, result.tls);
			else if (name == "ssl")
				parseTLSOption("ssl", value, result.tls);
		}
	}
}


ConnectionString parseConnectionString(const std::string& uri)
{
	static constexpr std::string_view SCHEME = "mongodb://";
	if (!uri.starts_with(SCHEME))
		throw Poco::UnknownURISchemeException("A MongoDB URI needs the scheme mongodb");

	ConnectionString result;
	const std::string_view text = extractCredentials(std::string_view(uri).substr(SCHEME.size()), result);

	const std::string_view::size_type hostsEnd = std::min(text.find_first_of("/?"), text.size());
	const Poco::StringTokenizer hosts(std::string(text.substr(0, hostsEnd)), ",", Poco::StringTokenizer::TOK_IGNORE_EMPTY);
	for (const auto& host: hosts)
		result.hosts.push_back(parseHost(host));
	if (result.hosts.empty())
		throw Poco::SyntaxException("A MongoDB URI needs a host");

	Poco::URI::QueryParameters options;
	const Poco::URI pathAndQuery = parsePathAndQuery(text.substr(hostsEnd), options);
	result.database = pathAndQuery.getPath();
	if (result.database.starts_with('/'))
		result.database.erase(0, 1);
	checkDatabaseName(result.database);
	checkQuery(pathAndQuery.getRawQuery());
	parseOptions(options, result);
	return result;
}


void checkCredentials(std::string_view username, std::string_view password, std::string_view mechanism)
{
	if (username.empty() && password.empty() && mechanism.empty())
		return;

	if (username.empty())
		throw Poco::InvalidArgumentException("MongoDB credentials need a user name");
	if (password.empty())
		throw Poco::InvalidArgumentException("MongoDB credentials need a password");
	if (!mechanism.empty() && !isSupportedAuthMechanism(mechanism))
		throw Poco::InvalidArgumentException("Unsupported MongoDB authentication mechanism");

	const bool isAscii = std::ranges::all_of(password, [](unsigned char c) { return Poco::Ascii::isAscii(c); });
	if (!isAscii && mechanism != Database::AUTH_SCRAM_SHA1)
		throw Poco::NotImplementedException("A non-ASCII MongoDB password needs the authentication mechanism SCRAM-SHA-1");
}


std::optional<ReadPreference::Mode> findReadPreferenceMode(std::string_view name)
{
	for (const auto& entry: READ_PREFERENCE_NAMES)
	{
		if (Poco::icompare(name, entry.name) == 0)
			return entry.mode;
	}
	return std::nullopt;
}


std::string_view readPreferenceModeName(ReadPreference::Mode mode)
{
	for (const auto& entry: READ_PREFERENCE_NAMES)
	{
		if (entry.mode == mode)
			return entry.name;
	}
	return "primary";
}


} // namespace Poco::MongoDB::Impl
