//
// Authorization.h
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  Authorization
//
// Helpers the HTTP client and the OAuth client share for authorization; not installed.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCPHTTP_Authorization_INCLUDED
#define AIMCPHTTP_Authorization_INCLUDED


#include "Poco/AI/MCP/HTTP/HTTP.h"
#include "Poco/URI.h"
#include <cstddef>
#include <map>
#include <string>


namespace Poco::AI::MCP::HTTP {


inline constexpr std::size_t ERROR_EXCERPT = 200;
	/// The most an exception text takes of a value a server sent, in bytes.


[[nodiscard]] std::map<std::string, std::string> bearerChallenge(const std::string& header);
	/// The parameters of the first Bearer challenge of the WWW-Authenticate
	/// headers of an answer, by their names in lower case; none without
	/// such a challenge.


[[nodiscard]] std::string challengeParameter(const std::map<std::string, std::string>& parameters, const std::string& name);
	/// The value of a parameter of a challenge; empty without it.


[[nodiscard]] std::string errorText(const std::string& error, const std::string& description);
	/// An error code and its description, if there is one, in parentheses,
	/// each cut to ERROR_EXCERPT bytes, for an exception.


[[nodiscard]] bool isLocalHost(const std::string& host);
	/// Returns true for localhost and a loopback address, by the text
	/// alone: an answer of the name service does not make a host local.


[[nodiscard]] std::string redacted(const Poco::URI& uri);
	/// The URL without user information, query and fragment, which may
	/// carry credentials.


[[nodiscard]] std::string requestTarget(const Poco::URI& uri);
	/// The path and the query of the URL for a request line, with a slash
	/// for an empty path (RFC 9112, section 3.2.1).


} // namespace Poco::AI::MCP::HTTP


#endif // AIMCPHTTP_Authorization_INCLUDED
