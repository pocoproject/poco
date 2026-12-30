//
// HTTPChunkSize.h
//
// Library: Net
// Package: HTTP
// Module:  HTTPChunkSize
//
// Definition of the parseChunkSize() function.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_HTTPChunkSize_INCLUDED
#define Net_HTTPChunkSize_INCLUDED


#include "Poco/Net/NetException.h"
#include "Poco/Ascii.h"
#include "Poco/Types.h"
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <string_view>
#include <system_error>


namespace Poco::Net {


[[nodiscard]] inline Poco::UInt32 parseChunkSize(std::string_view line)
	/// Returns the size in a chunk size line without its CR LF: one to eight hex
	/// digits, then nothing, spaces and tabs, or a chunk extension. Throws a
	/// MessageException for any other line.
{
	constexpr std::size_t MAX_CHUNK_SIZE_DIGITS = 8;
	std::size_t digits = 0;
	while (digits < line.size() && digits < MAX_CHUNK_SIZE_DIGITS && Poco::Ascii::isHexDigit(line[digits])) ++digits;
	const std::size_t extension = line.find_first_not_of(" \t", digits);
	const bool validExtension = extension == std::string_view::npos || (line[extension] == ';' &&
		std::none_of(line.begin() + extension, line.end(), [](char c) { return c != '\t' && Poco::Ascii::hasProperties(c, Poco::Ascii::ACP_CONTROL); }));
	Poco::UInt32 size = 0;
	if (digits == 0 || !validExtension || std::from_chars(line.data(), line.data() + digits, size, 16).ec != std::errc())
		throw MessageException("Invalid chunk size line");
	return size;
}


} // namespace Poco::Net


#endif // Net_HTTPChunkSize_INCLUDED
