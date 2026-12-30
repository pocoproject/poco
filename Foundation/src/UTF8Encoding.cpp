//
// UTF8Encoding.cpp
//
// Library: Foundation
// Package: Text
// Module:  UTF8Encoding
//
// Copyright (c) 2004-2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/UTF8Encoding.h"
#include "Poco/Ascii.h"
#include "Poco/String.h"
#include <algorithm>


namespace Poco {


namespace {
	// The largest code points in sequences of one to four bytes.
	constexpr int MAX_ONE_BYTE = 0x7F;
	constexpr int MAX_TWO_BYTES = 0x7FF;
	constexpr int MAX_THREE_BYTES = 0xFFFF;
	constexpr int MAX_CODE_POINT = 0x10FFFF;

	// The marker bits of a lead byte.
	constexpr int LEAD_OF_TWO = 0xC0;
	constexpr int LEAD_OF_THREE = 0xE0;
	constexpr int LEAD_OF_FOUR = 0xF0;
	constexpr int LEAD_PAYLOAD_MASK = 0x7F; // shifted right by the length of the sequence

	constexpr int CONTINUATION_BITS = 0x80;
	constexpr int CONTINUATION_MASK = 0xC0;
	constexpr int PAYLOAD_MASK = 0x3F;
	constexpr int PAYLOAD_SHIFT = 6;

	constexpr int FIRST_LEAD = 0xC2; // a smaller one starts only overlong sequences
	constexpr int LAST_LEAD = 0xF4; // a larger one exceeds MAX_CODE_POINT
	constexpr int SURROGATE_LEAD = 0xED;

	// The limits of the second byte after some lead bytes.
	constexpr int MIN_SECOND_OF_THREE = 0xA0; // U+0800
	constexpr int MIN_SURROGATE_SECOND = 0xA0; // U+D800
	constexpr int MIN_SECOND_OF_FOUR = 0x90; // U+10000
	constexpr int MIN_EXCESSIVE_SECOND = 0x90; // U+110000


	[[nodiscard]] inline bool isContinuation(unsigned char byte)
	{
		return (byte & CONTINUATION_MASK) == CONTINUATION_BITS;
	}


	[[nodiscard]] inline unsigned char continuationByte(int ch)
		/// Returns the continuation byte for the lowest bits of ch.
	{
		return static_cast<unsigned char>(CONTINUATION_BITS | (ch & PAYLOAD_MASK));
	}


	[[nodiscard]] inline bool isSecondByte(unsigned char lead, unsigned char byte)
		/// Returns true if byte can follow lead, the first byte of a
		/// sequence of two to four bytes.
	{
		if (!isContinuation(byte)) return false;
		switch (lead)
		{
		case LEAD_OF_THREE:
			return byte >= MIN_SECOND_OF_THREE;
		case SURROGATE_LEAD:
			return byte < MIN_SURROGATE_SECOND;
		case LEAD_OF_FOUR:
			return byte >= MIN_SECOND_OF_FOUR;
		case LAST_LEAD:
			return byte < MIN_EXCESSIVE_SECOND;
		default:
			return true;
		}
	}


	[[nodiscard]] inline int validLength(const unsigned char* bytes, int length)
		/// Returns how many of the length bytes can start a valid sequence,
		/// 0 if the first one cannot. The length is at least 1.
	{
		if (!Ascii::isAscii(*bytes) && (*bytes < FIRST_LEAD || *bytes > LAST_LEAD)) return 0;
		if (length == 1 || !isSecondByte(bytes[0], bytes[1])) return 1;
		int n = 2;
		while (n < length && isContinuation(bytes[n])) ++n;
		return n;
	}
} // namespace


const char* UTF8Encoding::_names[] =
{
	"UTF-8",
	"UTF8",
	nullptr
};


const TextEncoding::CharacterMap UTF8Encoding::_charMap =
{
	/* 00 */	0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
	/* 10 */	0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f,
	/* 20 */	0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f,
	/* 30 */	0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f,
	/* 40 */	0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f,
	/* 50 */	0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x5d, 0x5e, 0x5f,
	/* 60 */	0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f,
	/* 70 */	0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f,
	/* 80 */	  -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
	/* 90 */	  -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
	/* a0 */	  -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
	/* b0 */	  -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
	/* c0 */	  -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,
	/* d0 */	  -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,   -2,
	/* e0 */	  -3,   -3,   -3,   -3,   -3,   -3,   -3,   -3,   -3,   -3,   -3,   -3,   -3,   -3,   -3,   -3,
	/* f0 */	  -4,   -4,   -4,   -4,   -4,   -4,   -4,   -4,   -1,   -1,   -1,   -1,   -1,   -1,   -1,   -1,
};


UTF8Encoding::UTF8Encoding() = default;


UTF8Encoding::~UTF8Encoding() = default;


const char* UTF8Encoding::canonicalName() const
{
	return _names[0];
}


bool UTF8Encoding::isA(const std::string& encodingName) const
{
	for (const char** name = _names; *name != nullptr; ++name)
	{
		if (Poco::icompare(encodingName, *name) == 0)
			return true;
	}
	return false;
}


const TextEncoding::CharacterMap& UTF8Encoding::characterMap() const
{
	return _charMap;
}


int UTF8Encoding::convert(const unsigned char* bytes) const
{
	return UTF8Encoding::queryConvert(bytes, MAX_SEQUENCE_LENGTH);
}


int UTF8Encoding::convert(int ch, unsigned char* bytes, int length) const
{
	if (ch <= MAX_ONE_BYTE)
	{
		if (bytes != nullptr && length >= 1)
			*bytes = static_cast<unsigned char>(ch);
		return 1;
	}
	else if (ch <= MAX_TWO_BYTES)
	{
		if (bytes != nullptr && length >= 2)
		{
			*bytes++ = static_cast<unsigned char>(LEAD_OF_TWO | (ch >> PAYLOAD_SHIFT));
			*bytes   = continuationByte(ch);
		}
		return 2;
	}
	else if (ch <= MAX_THREE_BYTES)
	{
		if (bytes != nullptr && length >= 3)
		{
			*bytes++ = static_cast<unsigned char>(LEAD_OF_THREE | (ch >> 2*PAYLOAD_SHIFT));
			*bytes++ = continuationByte(ch >> PAYLOAD_SHIFT);
			*bytes   = continuationByte(ch);
		}
		return 3;
	}
	else if (ch <= MAX_CODE_POINT)
	{
		if (bytes != nullptr && length >= 4)
		{
			*bytes++ = static_cast<unsigned char>(LEAD_OF_FOUR | (ch >> 3*PAYLOAD_SHIFT));
			*bytes++ = continuationByte(ch >> 2*PAYLOAD_SHIFT);
			*bytes++ = continuationByte(ch >> PAYLOAD_SHIFT);
			*bytes   = continuationByte(ch);
		}
		return 4;
	}
	else return 0;
}


int UTF8Encoding::queryConvert(const unsigned char* bytes, int length) const
{
	const int n = _charMap[*bytes];
	if (n >= MALFORMED_SEQUENCE || -n > length) return n;
	if (validLength(bytes, -n) != -n) return MALFORMED_SEQUENCE;

	int uc = *bytes & (LEAD_PAYLOAD_MASK >> -n);
	for (int i = 1; i < -n; ++i)
	{
		uc = (uc << PAYLOAD_SHIFT) | (bytes[i] & PAYLOAD_MASK);
	}
	return uc;
}


int UTF8Encoding::sequenceLength(const unsigned char* bytes, int length) const
{
	if (length < 1) return -1; // one byte is needed

	// The first byte that does not fit ends the sequence.
	const int needed = std::max(-_charMap[*bytes], 1);
	const int available = std::min(length, needed);
	const int valid = validLength(bytes, available);
	return valid == available ? needed : std::max(valid, 1);
}


bool UTF8Encoding::isLegal(const unsigned char *bytes, int length)
{
	if (bytes == nullptr || length < 1 || length > MAX_SEQUENCE_LENGTH) return false;
	return validLength(bytes, length) == length;
}


} // namespace Poco
