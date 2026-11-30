//
// LineMarker.h
//
// Library: CppParser
// Package: CppParser
// Module:  LineMarker
//
// Reading of the line markers in the output of a preprocessor.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CppParser_LineMarker_INCLUDED
#define CppParser_LineMarker_INCLUDED


#include "Poco/Ascii.h"
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>


namespace Poco::CppParser {


struct LineMarker
	/// A line marker in the output of a preprocessor.
{
	int line = 0;
		/// The number of the line that follows the marker.
	std::optional<std::string> file;
		/// The file that the following lines belong to, if the marker names one.
};


[[nodiscard]] inline std::optional<LineMarker> parseLineMarker(std::string_view text)
	/// Reads a line marker: # <line> "<file>", as GCC and Clang write it, or
	/// #line <line> "<file>". Blanks may precede the '#'. Returns no value if text
	/// is not a line marker.
{
	// Not the tokenizer: it is several times slower, and an input has thousands of line markers.
	static constexpr std::string_view BLANKS(" \t");
	static constexpr std::string_view LINE_DIRECTIVE("line");

	std::string_view rest = text;
	if (rest.ends_with('\r')) rest.remove_suffix(1);
	const auto skipBlanks = [&rest]()
	{
		rest.remove_prefix(std::min(rest.find_first_not_of(BLANKS), rest.size()));
	};

	skipBlanks();
	if (!rest.starts_with('#'))
		return std::nullopt;
	rest.remove_prefix(1);
	skipBlanks();
	if (rest.starts_with(LINE_DIRECTIVE))
	{
		rest.remove_prefix(LINE_DIRECTIVE.size());
		if (rest.empty() || BLANKS.find(rest.front()) == std::string_view::npos)
			return std::nullopt;
		skipBlanks();
	}
	if (rest.empty() || !Poco::Ascii::isDigit(rest.front()))
		return std::nullopt;
	LineMarker marker;
	const auto [pEnd, ec] = std::from_chars(rest.data(), rest.data() + rest.size(), marker.line);
	if (ec != std::errc())
		return std::nullopt;
	rest.remove_prefix(static_cast<std::size_t>(pEnd - rest.data()));

	skipBlanks();
	if (rest.starts_with('"'))
	{
		std::string& file = marker.file.emplace();
		auto it = rest.begin() + 1;
		while (it != rest.end() && *it != '"')
		{
			if (*it == '\\') ++it;
			if (it != rest.end()) file += *it++;
		}
	}
	return marker;
}


} // namespace Poco::CppParser


#endif // CppParser_LineMarker_INCLUDED
