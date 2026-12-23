//
// Headers.h
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  Headers
//
// MCP header values and loggable peer text of the Streamable HTTP transport,
// shared by the client and the server transport; not installed.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCPHTTP_Headers_INCLUDED
#define AIMCPHTTP_Headers_INCLUDED


#include "Poco/AI/MCP/HTTP/HTTP.h"
#include "Poco/JSON/Object.h"
#include "Poco/Dynamic/Var.h"
#include <string>
#include <vector>


namespace Poco::AI::MCP::HTTP {


[[nodiscard]] bool isPlain(const std::string& value);
	/// Returns true if value can be sent as it is: printable ASCII without
	/// leading or trailing spaces, and without "=?", which starts the base64
	/// form and an RFC 2047 encoded word.


[[nodiscard]] bool isHeaderText(const std::string& value);
	/// Returns true if value holds only characters a header value may hold:
	/// printable ASCII and horizontal tabs.


[[nodiscard]] std::string headerValue(const std::string& value);
	/// The value as a header carries it: as it is, or in the base64 form
	/// =?base64?<base64>?=.


inline constexpr std::size_t MAX_HEADER_VALUE = 8192;
	/// The most characters a header value may have: Poco::Net::HTTPServer
	/// refuses a request with a longer one, and other HTTP servers have
	/// limits of about that size.


[[nodiscard]] bool decodeHeaderValue(const std::string& received, std::string& value);
	/// Sets value to what a header received carries: the decoded text of
	/// the base64 form, else the header as it is. Returns false for a header
	/// that is not header text (see isHeaderText()), and for a base64 form
	/// whose payload is not canonical base64 (padded, without line breaks or
	/// other characters) or does not decode to UTF-8.
	///
	/// Poco::Net::MessageHeader decodes RFC 2047 encoded words in every
	/// header it reads, and drops the "=?" of a value that only starts like
	/// one, as the base64 form does: a value that starts with "base64?" and
	/// ends with "?=" is taken as the base64 form without its "=?".


[[nodiscard]] bool renderParam(const Poco::Dynamic::Var& value, std::string& text);
	/// Renders a parameter value as its Mcp-Param header carries it: a
	/// string as it is, a boolean as true or false, an integer within the
	/// safe range of JavaScript, a number without a fraction as such an
	/// integer. Returns false for a value that has no header.


[[nodiscard]] Poco::Dynamic::Var valueAt(const Poco::JSON::Object::Ptr& pArguments, const std::vector<std::string>& path);
	/// The value at the property path of the arguments, or an empty Var.


inline constexpr std::size_t MAX_LOGGED_TEXT = 128;
	/// The most bytes of text that loggable() keeps.


[[nodiscard]] std::string loggable(const std::string& text);
	/// Text from the peer as a log line may carry it: control bytes and DEL
	/// escaped as \xNN, cut to at most MAX_LOGGED_TEXT bytes ending with "..."
	/// when longer.


} // namespace Poco::AI::MCP::HTTP


#endif // AIMCPHTTP_Headers_INCLUDED
