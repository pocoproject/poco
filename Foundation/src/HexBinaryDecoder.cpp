//
// HexBinaryDecoder.cpp
//
// Library: Foundation
// Package: Streams
// Module:  HexBinary
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/HexBinaryDecoder.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "DecoderError.h"
#include "HexBinaryCodec.h"


namespace Poco {


namespace
{
	[[noreturn]] void throwInvalidDigit(int n, std::streamoff pos)
	{
		throw DataFormatException("invalid hex digit " + describeDecoderChar(n) + " at position " + NumberFormatter::format(static_cast<Int64>(pos)));
	}

	inline int decodeDigit(int n, std::streamoff pos)
                /// Returns the value of the hex digit n, or throws if n is not a hex digit.
        {
                const unsigned char value =
                        HexBinaryCodec::decodeDigit(static_cast<unsigned char>(n));

                if (value == HexBinaryCodec::INVALID)
                        throwInvalidDigit(n, pos);

                return value;
        }
}


HexBinaryDecoderBuf::HexBinaryDecoderBuf(std::istream& istr):
	_pos(0),
	_buf(*istr.rdbuf())
{
}


HexBinaryDecoderBuf::~HexBinaryDecoderBuf()
{
}


int HexBinaryDecoderBuf::readFromDevice()
{
	int n;
	if ((n = readOne()) == -1) return -1;
	int c = decodeDigit(n, _pos - 1) << 4;
	if ((n = readOne()) == -1) throw DataFormatException("odd number of hex digits");
	c |= decodeDigit(n, _pos - 1);
	return c;
}


std::streamsize HexBinaryDecoderBuf::xsgetn(char* s, std::streamsize n)
{
        if (n <= 0) return 0;

        static constexpr int eof = std::char_traits<char>::eof();

        std::streamsize copied = 0;

        // Consume a pending peek or putback character first.
        int c = uflow();

        if (c == eof) return 0;

        *s++ = static_cast<char>(c);
        ++copied;

        // Decode remaining bytes directly, avoiding repeated virtual calls.
        while (copied < n)
        {
                c = readFromDevice();

                if (c == eof) break;

                *s++ = static_cast<char>(c);
                ++copied;
        }

        return copied;
}


int HexBinaryDecoderBuf::readOne()
{
	int ch = _buf.sbumpc();
	++_pos;
	while (ch == ' ' || ch == '\r' || ch == '\t' || ch == '\n')
	{
		ch = _buf.sbumpc();
		++_pos;
	}
	return ch;
}


std::string HexBinaryDecoder::decode(std::string_view hex)
{
        std::string result;
        result.reserve(hex.size() / 2);

        int high = -1;
        std::streamoff pos = 0;

        for (unsigned char c: hex)
        {
                if (HexBinaryCodec::isWhitespace(c))
                {
                        ++pos;
                        continue;
                }

                if (high == -1)
                {
                        high = decodeDigit(c, pos);
                }
                else
                {
                        const int low = decodeDigit(c, pos);
                        result += static_cast<char>((high << 4) | low);
                        high = -1;
                }

                ++pos;
        }

        if (high != -1)
                throw DataFormatException("odd number of hex digits");

        return result;
}


HexBinaryDecoderIOS::HexBinaryDecoderIOS(std::istream& istr): _buf(istr)
{
	poco_ios_init(&_buf);
}


HexBinaryDecoderIOS::~HexBinaryDecoderIOS()
{
}


HexBinaryDecoderBuf* HexBinaryDecoderIOS::rdbuf()
{
	return &_buf;
}


HexBinaryDecoder::HexBinaryDecoder(std::istream& istr): HexBinaryDecoderIOS(istr), std::istream(&_buf)
{
}


HexBinaryDecoder::~HexBinaryDecoder()
{
}


} // namespace Poco
