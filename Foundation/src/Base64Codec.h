//
// Base64Codec.h
//
// Library: Foundation
// Package: Streams
// Module:  Base64
//
// Internal shared implementation for Base64 encoding and decoding.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//

#ifndef Foundation_Base64Codec_INCLUDED
#define Foundation_Base64Codec_INCLUDED

#include <array>
#include <cstddef>

namespace Poco {
namespace Base64Codec {

inline constexpr unsigned char INVALID = 0xFF;

inline constexpr unsigned char ENCODING[64] = {
        'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',
        'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
        'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
        'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
        'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n',
        'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
        'w', 'x', 'y', 'z', '0', '1', '2', '3',
        '4', '5', '6', '7', '8', '9', '+', '/'
};

inline constexpr unsigned char ENCODING_URL[64] = {
        'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',
        'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
        'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
        'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
        'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n',
        'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
        'w', 'x', 'y', 'z', '0', '1', '2', '3',
        '4', '5', '6', '7', '8', '9', '-', '_'
};

constexpr std::array<unsigned char, 256> makeDecodingTable(
        const unsigned char* alphabet)
{
        std::array<unsigned char, 256> table{};

        for (auto& value: table)
                value = INVALID;

        for (unsigned int i = 0; i < 64; ++i)
                table[alphabet[i]] = static_cast<unsigned char>(i);

        return table;
}

inline constexpr auto DECODING = makeDecodingTable(ENCODING);
inline constexpr auto DECODING_URL = makeDecodingTable(ENCODING_URL);

inline void encodeGroup(
        unsigned char a,
        unsigned char b,
        unsigned char c,
        const unsigned char* alphabet,
        char* output)
{
        output[0] = alphabet[a >> 2];
        output[1] = alphabet[((a & 0x03) << 4) | (b >> 4)];
        output[2] = alphabet[((b & 0x0F) << 2) | (c >> 6)];
        output[3] = alphabet[c & 0x3F];
}


inline void encodeGroups(const char* pIn, std::size_t groups, const unsigned char* pAlphabet, char* pOut)
	/// Encodes groups * 3 bytes from pIn into groups * 4 characters in pOut.
{
	for (std::size_t i = 0; i < groups; ++i)
	{
		encodeGroup(
			static_cast<unsigned char>(pIn[0]),
			static_cast<unsigned char>(pIn[1]),
			static_cast<unsigned char>(pIn[2]),
			pAlphabet,
			pOut);
		pIn += 3;
		pOut += 4;
	}
}


[[nodiscard]] inline std::size_t decodeQuads(const char* pIn, std::size_t quads, const unsigned char* pTable, char* pOut)
	/// Decodes groups of four characters from pIn into three bytes each in pOut.
	/// Stops before the first group with a character that is not in the alphabet:
	/// white space, padding or an invalid character.
	/// Returns the number of groups decoded.
{
	for (std::size_t i = 0; i < quads; ++i)
	{
		const unsigned char a = pTable[static_cast<unsigned char>(pIn[0])];
		const unsigned char b = pTable[static_cast<unsigned char>(pIn[1])];
		const unsigned char c = pTable[static_cast<unsigned char>(pIn[2])];
		const unsigned char d = pTable[static_cast<unsigned char>(pIn[3])];
		// Alphabet values are below 64; INVALID has the two high bits set.
		if (((a | b | c | d) & 0xC0) != 0) return i;
		pOut[0] = static_cast<char>((a << 2) | (b >> 4));
		pOut[1] = static_cast<char>(((b & 0x0F) << 4) | (c >> 2));
		pOut[2] = static_cast<char>(((c & 0x03) << 6) | d);
		pIn += 4;
		pOut += 3;
	}
	return quads;
}


inline bool isWhitespace(int c)
{
        return c == ' ' || c == '\r' || c == '\t' || c == '\n';
}

} // namespace Base64Codec
} // namespace Poco

#endif // Foundation_Base64Codec_INCLUDED
