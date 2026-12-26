//
// Base64Decoder.cpp
//
// Library: Foundation
// Package: Streams
// Module:  Base64
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Base64Decoder.h"
#include "Poco/Base64Encoder.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "DecoderError.h"
#include "Base64Codec.h"


namespace Poco {


namespace
{
        constexpr unsigned char INVALID = Base64Codec::INVALID;

        [[noreturn]] void throwIncompleteGroup()
	{
		throw DataFormatException("incomplete Base64 group at end of input");
	}

	[[noreturn]] void throwDataAfterPadding(int c, std::streamoff pos)
	{
		throw DataFormatException("Base64 data after padding: " + describeDecoderChar(c) + " at position " + NumberFormatter::format(static_cast<Int64>(pos)));
	}

	[[noreturn]] void throwInvalidChar(int c, std::streamoff pos)
	{
		if (c == '=')
			throw DataFormatException("unexpected Base64 padding at position " + NumberFormatter::format(static_cast<Int64>(pos)));
		throw DataFormatException("invalid Base64 character " + describeDecoderChar(c) + " at position " + NumberFormatter::format(static_cast<Int64>(pos)));
	}

	inline unsigned char decodeChar(const unsigned char* pTable, int c, std::streamoff pos)
		/// Returns the 6-bit value of c, or throws if c is padding or not in the alphabet.
	{
		const unsigned char value = pTable[static_cast<unsigned char>(c)];
		if (c == '=' || value == INVALID) throwInvalidChar(c, pos);
		return value;
	}
}


Base64DecoderBuf::Base64DecoderBuf(std::istream& istr, int options):
	_options(options),
	_groupLength(0),
	_groupIndex(0),
	_pos(0),
	_buf(*istr.rdbuf()),
	_pInEncoding((options & BASE64_URL_ENCODING) ? Base64Codec::DECODING_URL.data() : Base64Codec::DECODING.data())
{
}


Base64DecoderBuf::~Base64DecoderBuf()
{
}


int Base64DecoderBuf::readFromDevice()
{
	if (_groupIndex < _groupLength)
	{
		return _group[_groupIndex++];
	}

	const bool noPadding = (_options & BASE64_NO_PADDING) != 0;
	int c;
	if (_groupLength > 0 && _groupLength < 3)
	{
		// The previous group was the final one; only whitespace may follow.
		if ((c = readOne()) != -1) throwDataAfterPadding(c, _pos - 1);
		return -1;
	}

	std::array<unsigned char, 4> value{};
	if ((c = readOne()) == -1) return -1;
	value[0] = decodeChar(_pInEncoding, c, _pos - 1);
	if ((c = readOne()) == -1) throwIncompleteGroup();
	value[1] = decodeChar(_pInEncoding, c, _pos - 1);

	int length = 3;
	if ((c = readOne()) == -1)
	{
		if (!noPadding) throwIncompleteGroup();
		length = 1;
	}
	else if (c == '=')
	{
		if ((c = readOne()) == -1)
		{
			if (!noPadding) throwIncompleteGroup();
		}
		else if (c != '=')
		{
			throwDataAfterPadding(c, _pos - 1);
		}
		length = 1;
	}
	else
	{
		value[2] = decodeChar(_pInEncoding, c, _pos - 1);
		if ((c = readOne()) == -1)
		{
			if (!noPadding) throwIncompleteGroup();
			length = 2;
		}
		else if (c == '=')
		{
			length = 2;
		}
		else
		{
			value[3] = decodeChar(_pInEncoding, c, _pos - 1);
		}
	}

	_group[0] = static_cast<unsigned char>((value[0] << 2) | (value[1] >> 4));
	_group[1] = static_cast<unsigned char>(((value[1] & 0x0F) << 4) | (value[2] >> 2));
	_group[2] = static_cast<unsigned char>((value[2] << 6) | value[3]);
	_groupLength = length;
	_groupIndex = 1;
	return _group[0];
}


std::streamsize Base64DecoderBuf::xsgetn(char* s, std::streamsize n)
{
        if (n <= 0) return 0;

        static constexpr int eof = std::char_traits<char>::eof();

        std::streamsize copied = 0;

        // Consume a pending peek or putback character first.
        int c = uflow();

        if (c == eof) return 0;

        *s++ = static_cast<char>(c);
        ++copied;

        // Decode subsequent bytes directly, avoiding repeated uflow calls.
        while (copied < n)
        {
                c = readFromDevice();

                if (c == eof) break;

                *s++ = static_cast<char>(c);
                ++copied;
        }

        return copied;
}


int Base64DecoderBuf::readOne()
{
	int ch = _buf.sbumpc();
	++_pos;
	if (!(_options & BASE64_URL_ENCODING))
	{
		while (ch == ' ' || ch == '\r' || ch == '\t' || ch == '\n')
		{
			ch = _buf.sbumpc();
			++_pos;
		}
	}
	return ch;
}


std::string Base64Decoder::decode(std::string_view data, int options)
{
        std::string result;
        result.reserve(data.size());

        const bool urlEncoding = (options & BASE64_URL_ENCODING) != 0;
        const bool noPadding = (options & BASE64_NO_PADDING) != 0;

        const unsigned char* table = urlEncoding
                ? Base64Codec::DECODING_URL.data()
                : Base64Codec::DECODING.data();

        std::size_t position = 0;

        auto readOne = [&]() -> int
        {
                if (position >= data.size())
                        return std::char_traits<char>::eof();

                int c = static_cast<unsigned char>(data[position++]);

                if (!urlEncoding)
                {
                        while (Base64Codec::isWhitespace(c))
                        {
                                if (position >= data.size())
                                        return std::char_traits<char>::eof();

                                c = static_cast<unsigned char>(data[position++]);
                        }
                }

                return c;
        };

        bool terminalGroup = false;

        while (true)
        {
                if (terminalGroup)
                {
                        const int c = readOne();

                        if (c != std::char_traits<char>::eof())
                        {
                                throwDataAfterPadding(
                                        c, static_cast<std::streamoff>(position - 1));
                        }

                        break;
                }

                int c = readOne();

                if (c == std::char_traits<char>::eof())
                        break;

                const unsigned char a = decodeChar(
                        table, c, static_cast<std::streamoff>(position - 1));

                c = readOne();

                if (c == std::char_traits<char>::eof())
                        throwIncompleteGroup();

                const unsigned char b = decodeChar(
                        table, c, static_cast<std::streamoff>(position - 1));

                unsigned char v2 = 0;
                unsigned char v3 = 0;
                int length = 3;

                c = readOne();

                if (c == std::char_traits<char>::eof())
                {
                        if (!noPadding)
                                throwIncompleteGroup();

                        length = 1;
                }
                else if (c == '=')
                {
                        c = readOne();

                        if (c == std::char_traits<char>::eof())
                        {
                                if (!noPadding)
                                        throwIncompleteGroup();
                        }
                        else if (c != '=')
                        {
                                throwDataAfterPadding(
                                        c, static_cast<std::streamoff>(position - 1));
                        }

                        length = 1;
                }
                else
                {
                        v2 = decodeChar(
                                table, c, static_cast<std::streamoff>(position - 1));

                        c = readOne();

                        if (c == std::char_traits<char>::eof())
                        {
                                if (!noPadding)
                                        throwIncompleteGroup();

                                length = 2;
                        }
                        else if (c == '=')
                        {
                                length = 2;
                        }
                        else
                        {
                                v3 = decodeChar(
                                        table, c,
                                        static_cast<std::streamoff>(position - 1));
                        }
                }

                result += static_cast<char>((a << 2) | (b >> 4));

                if (length > 1)
                {
                        result += static_cast<char>(
                                ((b & 0x0F) << 4) | (v2 >> 2));
                }

                if (length > 2)
                {
                        result += static_cast<char>(
                                ((v2 & 0x03) << 6) | v3);
                }

                if (length < 3)
                        terminalGroup = true;
        }

        return result;
}


Base64DecoderIOS::Base64DecoderIOS(std::istream& istr, int options): _buf(istr, options)
{
	poco_ios_init(&_buf);
}


Base64DecoderIOS::~Base64DecoderIOS()
{
}


Base64DecoderBuf* Base64DecoderIOS::rdbuf()
{
	return &_buf;
}


Base64Decoder::Base64Decoder(std::istream& istr, int options): Base64DecoderIOS(istr, options), std::istream(&_buf)
{
}


Base64Decoder::~Base64Decoder()
{
}


} // namespace Poco
