//
// TextConverter.h
//
// Library: Foundation
// Package: Text
// Module:  TextConverter
//
// Definition of the TextConverter class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_TextConverter_INCLUDED
#define Foundation_TextConverter_INCLUDED


#include "Poco/Foundation.h"
#include <string_view>


namespace Poco {


class TextEncoding;


class Foundation_API TextConverter
	/// A TextConverter converts strings from one encoding
	/// into another.
{
public:
	using Transform = int (*)(int);
		/// Transform function for converting characters.

	static constexpr Transform NO_TRANSFORM = nullptr;
		/// No transform is applied to the characters.

	TextConverter() = delete;

	TextConverter(const TextEncoding& inEncoding, const TextEncoding& outEncoding, int defaultChar = '?');
		/// Creates the TextConverter. The encoding objects must outlive
		/// the TextConverter.

	~TextConverter() = default;
		/// Destroys the TextConverter.

	TextConverter(const TextEncoding&&, const TextEncoding&&, int = '?') = delete;
	TextConverter(const TextEncoding&&, const TextEncoding&, int = '?') = delete;
	TextConverter(const TextEncoding&, const TextEncoding&&, int = '?') = delete;
	TextConverter& operator = (const TextConverter&) = delete;
	TextConverter(const TextConverter&) = delete;

	std::size_t convert(
		std::string_view source,
		std::string& destination,
		Transform trans = NO_TRANSFORM) const;
		/// Converts the source string from inEncoding to outEncoding
		/// and appends the result to destination. Every character is
		/// passed to the transform function if trans is not NO_TRANSFORM.
		/// If a character cannot be represented in outEncoding, defaultChar
		/// is used instead.
		///
		/// Returns the number of encoding errors (invalid byte sequences
		/// in source).
		///
		/// The source may refer to the characters of destination.

	std::size_t convert(
		const void* source,
		std::size_t length,
		std::string& destination,
		Transform trans = NO_TRANSFORM) const;
		/// Converts the source buffer from inEncoding to outEncoding
		/// and appends the result to destination. Every character is
		/// passed to the transform function if trans is not NO_TRANSFORM.
		/// If a character cannot be represented in outEncoding, defaultChar
		/// is used instead.
		///
		/// Returns the number of encoding errors (invalid byte sequences
		/// in source).
		///
		/// Throws a NullPointerException if source is nullptr when length != 0.
		///
		/// The source must not point into the storage of destination.

private:
	const TextEncoding& _inEncoding;
	const TextEncoding& _outEncoding;
	int                 _defaultChar;
};


} // namespace Poco


#endif // Foundation_TextConverter_INCLUDED
