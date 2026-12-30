//
// FixedString.h
//
// Library: BSON
// Package: BSON
// Module:  FixedString
//
// The text of a BSON literal as a template argument.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_FixedString_INCLUDED
#define BSON_FixedString_INCLUDED


#include "Poco/BSON/BSON.h"
#include <algorithm>
#include <cstddef>
#include <string_view>


namespace Poco::BSON {


namespace Impl {
	// Used by the BSON literals: no part of the public interface.


template <std::size_t N>
struct FixedString
	/// The characters of a string literal as a template argument, always stored as char,
	/// so that R"(...)" and u8R"(...)" with the same text are the same template argument.
	/// The constructors are implicit, so that a string literal is a template argument.
{
	char chars[N] {};

	FixedString() = delete;

	consteval FixedString(const char (&text)[N]);
		/// Copies text.

	consteval FixedString(const char8_t (&text)[N]);
		/// Converts text element by element.

	[[nodiscard]] constexpr std::string_view view() const noexcept;
		/// Returns the characters without the terminator.
};


enum class LiteralMode: unsigned char
	/// How a literal is written.
{
	VALUE, /// a document or array with its size field and terminator
	SPLICE /// the members of a document, without size field and terminator
};


} // namespace Impl


template <Impl::FixedString S>
class Literal;


template <typename L, typename... A>
class BoundLiteral;


//
// inlines
//
namespace Impl {


template <std::size_t N>
consteval FixedString<N>::FixedString(const char (&text)[N])
{
	std::ranges::copy(text, chars);
}


template <std::size_t N>
consteval FixedString<N>::FixedString(const char8_t (&text)[N])
{
	std::ranges::transform(text, chars, [](char8_t c) { return static_cast<char>(c); });
}


template <std::size_t N>
constexpr std::string_view FixedString<N>::view() const noexcept
{
	return {chars, N - 1};
}


} // namespace Impl


} // namespace Poco::BSON


#endif // BSON_FixedString_INCLUDED
