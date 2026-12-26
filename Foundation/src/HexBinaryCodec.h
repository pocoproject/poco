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

namespace Poco {
namespace HexBinaryCodec {

inline constexpr unsigned char INVALID = 0xFF;

static constexpr char ENCODING[] =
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

static constexpr auto DECODING = makeDecodingTable();


inline void encodeByte(unsigned char value, bool uppercase, char* output)
{
        const unsigned int offset = uppercase ? 16 : 0;

        output[0] = ENCODING[offset + (value >> 4)];
        output[1] = ENCODING[offset + (value & 0x0F)];
}


inline unsigned char decodeDigit(unsigned char value)
{
        return DECODING[value];
}


inline bool isWhitespace(int c)
{
        return c == ' ' || c == '\r' || c == '\t' || c == '\n';
}

} // namespace HexBinaryCodec
} // namespace Poco

#endif // Foundation_HexBinaryCodec_INCLUDED
