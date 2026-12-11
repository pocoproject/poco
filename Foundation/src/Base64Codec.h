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

namespace Poco {
namespace Base64Codec {

inline constexpr unsigned char INVALID = 0xFF;

static constexpr unsigned char ENCODING[64] = {
        'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',
        'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
        'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
        'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
        'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n',
        'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
        'w', 'x', 'y', 'z', '0', '1', '2', '3',
        '4', '5', '6', '7', '8', '9', '+', '/'
};

static constexpr unsigned char ENCODING_URL[64] = {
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

static constexpr auto DECODING = makeDecodingTable(ENCODING);
static constexpr auto DECODING_URL = makeDecodingTable(ENCODING_URL);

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

inline bool isWhitespace(int c)
{
        return c == ' ' || c == '\r' || c == '\t' || c == '\n';
}

} // namespace Base64Codec
} // namespace Poco

#endif // Foundation_Base64Codec_INCLUDED
