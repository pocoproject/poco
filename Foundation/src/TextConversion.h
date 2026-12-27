//
// TextConversion.h
//
// Library: Foundation
// Package: Text
// Module:  TextEncoding
//
// Functions shared by the classes that convert text.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_TextConversion_INCLUDED
#define Foundation_TextConversion_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/TextEncoding.h"
#include <algorithm>
#include <cstddef>
#include <cstdlib>


namespace Poco {


struct DecodedSequence
	/// The result of decodeSequence().
{
	int character; /// The code point, MALFORMED_SEQUENCE, or -n if n bytes are needed.
	int length;    /// The number of bytes that were decoded, or that are available if more are needed.
};


[[nodiscard]] inline DecodedSequence decodeSequence(const TextEncoding& encoding, const unsigned char* bytes, std::ptrdiff_t available)
	/// Decodes the sequence that starts at bytes, of which at least one
	/// is available.
{
	int length = 1;
	int n = encoding.queryConvert(bytes, length);
	while (n < -length)
	{
		if (n < -available) return {n, static_cast<int>(available)};
		length = -n;
		n = encoding.queryConvert(bytes, length);
	}
	return {n, length};
}


[[nodiscard]] inline int advanceLength(const TextEncoding& encoding, const unsigned char* bytes, const DecodedSequence& sequence)
	/// Returns the number of bytes, from 1 to sequence.length, after
	/// which the next sequence starts. An incomplete sequence is treated
	/// as malformed.
{
	if (sequence.character >= 0) return sequence.length;

	// A negative length is the one that an incomplete sequence needs.
	const int n = encoding.sequenceLength(bytes, sequence.length);
	return std::max(std::abs(std::clamp(n, -sequence.length, sequence.length)), 1);
}


[[nodiscard]] inline int encodeCharacter(const TextEncoding& encoding, int ch, int defaultChar, unsigned char (&buffer)[TextEncoding::MAX_SEQUENCE_LENGTH])
	/// Writes ch to buffer, or defaultChar if the encoding does not have
	/// ch. Returns the number of bytes, 0 if it has neither.
{
	int length = encoding.convert(ch, buffer, sizeof(buffer));
	if (length == 0) length = encoding.convert(defaultChar, buffer, sizeof(buffer));
	poco_assert (static_cast<std::size_t>(length) <= sizeof(buffer));
	return length;
}


} // namespace Poco


#endif // Foundation_TextConversion_INCLUDED
