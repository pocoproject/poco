//
// HexBinaryCodec.h
//
// Library: Foundation
// Package: Streams
// Module:  HexBinary
//
// Internal shared implementation for HexBinary encoding and decoding.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//

#ifndef Foundation_HexBinaryCodec_INCLUDED
#define Foundation_HexBinaryCodec_INCLUDED

#include <array>
#include <cstddef>

namespace Poco {
namespace HexBinaryCodec {

inline constexpr unsigned char INVALID = 0xFF;

inline constexpr char ENCODING[] =
        "0123456789abcdef0123456789ABCDEF";

constexpr std::array<unsigned char, 256> makeDecodingTable()
{
        std::array<unsigned char, 256> table{};

        for (auto& value: table)
                value = INVALID;

        for (unsigned int i = 0; i < 10; ++i)
                table[static_cast<unsigned char>('0' + i)] = i;

        for (unsigned int i = 0; i < 6; ++i)
        {
                table[static_cast<unsigned char>('a' + i)] = i + 10;
                table[static_cast<unsigned char>('A' + i)] = i + 10;
        }

        return table;
}

inline constexpr auto DECODING = makeDecodingTable();


[[nodiscard]] constexpr std::array<char, 2 * 256> makeEncodingPairs(unsigned int offset)
	/// Returns the two digits of every byte value, taken from ENCODING
	/// at offset (0 for lowercase, 16 for uppercase digits).
{
	std::array<char, 2 * 256> pairs{};
	for (unsigned int i = 0; i < 256; ++i)
	{
		pairs[2 * i] = ENCODING[offset + (i >> 4)];
		pairs[2 * i + 1] = ENCODING[offset + (i & 0x0F)];
	}
	return pairs;
}


inline constexpr auto ENCODING_PAIRS = makeEncodingPairs(0);
inline constexpr auto ENCODING_PAIRS_UPPER = makeEncodingPairs(16);


inline void encodeByte(unsigned char value, bool uppercase, char* output)
{
        const unsigned int offset = uppercase ? 16 : 0;

        output[0] = ENCODING[offset + (value >> 4)];
        output[1] = ENCODING[offset + (value & 0x0F)];
}


inline void encodeBytes(const char* pIn, std::size_t count, bool uppercase, char* pOut)
	/// Encodes count bytes from pIn into 2 * count digits in pOut.
{
	const char* pPairs = uppercase ? ENCODING_PAIRS_UPPER.data() : ENCODING_PAIRS.data();
	for (std::size_t i = 0; i < count; ++i)
	{
		const char* pPair = pPairs + 2 * static_cast<unsigned char>(pIn[i]);
		pOut[2 * i] = pPair[0];
		pOut[2 * i + 1] = pPair[1];
	}
}


inline unsigned char decodeDigit(unsigned char value)
{
        return DECODING[value];
}


[[nodiscard]] inline std::size_t decodePairs(const char* pIn, std::size_t pairs, char* pOut)
	/// Decodes pairs of digits from pIn into one byte each in pOut.
	/// Stops before the first pair with a character that is not a digit.
	/// Returns the number of pairs decoded.
{
	for (std::size_t i = 0; i < pairs; ++i)
	{
		const unsigned char high = DECODING[static_cast<unsigned char>(pIn[2 * i])];
		const unsigned char low = DECODING[static_cast<unsigned char>(pIn[2 * i + 1])];
		// Digit values are below 16; INVALID has the four high bits set.
		if (((high | low) & 0xF0) != 0) return i;
		pOut[i] = static_cast<char>((high << 4) | low);
	}
	return pairs;
}


inline bool isWhitespace(int c)
{
        return c == ' ' || c == '\r' || c == '\t' || c == '\n';
}

} // namespace HexBinaryCodec
} // namespace Poco

#endif // Foundation_HexBinaryCodec_INCLUDED
