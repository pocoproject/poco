//
// HexBinaryEncoder.cpp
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


#include "Poco/HexBinaryEncoder.h"
#include "HexBinaryCodec.h"
#include <stdexcept>


namespace Poco {


HexBinaryEncoderBuf::HexBinaryEncoderBuf(std::ostream& ostr):
	_pos(0),
	_lineLength(72),
	_uppercase(0),
	_buf(*ostr.rdbuf())
{
}


HexBinaryEncoderBuf::~HexBinaryEncoderBuf()
{
	try
	{
		close();
	}
	catch (...)
	{
	}
}


void HexBinaryEncoderBuf::setLineLength(int lineLength)
{
	_lineLength = lineLength;
}


int HexBinaryEncoderBuf::getLineLength() const
{
	return _lineLength;
}


void HexBinaryEncoderBuf::setUppercase(bool flag)
{
        if (_uppercase >= 0)
                _uppercase = flag ? 16 : 0;
}


int HexBinaryEncoderBuf::writeToDevice(char c)
{
        static constexpr int eof = std::char_traits<char>::eof();

        if (_uppercase < 0) return eof;

        char encoded[2];
        HexBinaryCodec::encodeByte(
                static_cast<unsigned char>(c), _uppercase != 0, encoded);

        if (_buf.sputc(encoded[0]) == eof)
        {
                _uppercase = -1;
                return eof;
        }
        ++_pos;

        if (_buf.sputc(encoded[1]) == eof)
        {
                _uppercase = -1;
                return eof;
        }

        if (++_pos >= _lineLength && _lineLength > 0)
        {
                if (_buf.sputc('\n') == eof)
                {
                        _uppercase = -1;
                        return eof;
                }
                _pos = 0;
        }
        return charToInt(c);
}


std::streamsize HexBinaryEncoderBuf::xsputn(
        const char* s, std::streamsize n)
{
        if (n <= 0 || _uppercase < 0) return 0;

        static constexpr std::streamsize CHUNK_SIZE = 1024;
        char encoded[CHUNK_SIZE * 3];
        std::streamsize outputEnds[CHUNK_SIZE];

        std::streamsize copied = 0;

        while (copied < n)
        {
                const std::streamsize chunk =
                        (n - copied < CHUNK_SIZE) ? n - copied : CHUNK_SIZE;

                std::streamsize outputPos = 0;
                int linePos = _pos;

                for (std::streamsize i = 0; i < chunk; ++i)
                {
                        const unsigned char c =
                                static_cast<unsigned char>(s[copied + i]);

                        HexBinaryCodec::encodeByte(
                                c, _uppercase != 0, encoded + outputPos);
                        outputPos += 2;
                        linePos += 2;

                        if (_lineLength > 0 && linePos >= _lineLength)
                        {
                                encoded[outputPos++] = '\n';
                                linePos = 0;
                        }

                        outputEnds[i] = outputPos;
                }

                const std::streamsize written = _buf.sputn(encoded, outputPos);

                if (written == outputPos)
                {
                        _pos = linePos;
                        copied += chunk;
                        continue;
                }

                const std::streamsize accepted =
                        written < 0 ? 0 :
                        (written > outputPos ? outputPos : written);

                for (std::streamsize i = 0; i < accepted; ++i)
                {
                        if (encoded[i] == '\n')
                                _pos = 0;
                        else
                                ++_pos;
                }

                std::streamsize completed = 0;
                while (completed < chunk &&
                        outputEnds[completed] <= accepted)
                {
                        ++completed;
                }

                // A partially emitted hexadecimal byte cannot be resumed safely.
                _uppercase = -1;
                return copied + completed;
        }

        return copied;
}


std::string HexBinaryEncoder::encode(std::string_view data, bool uppercase)
{
        std::string result;

        if (data.size() > result.max_size() / 2)
                throw std::length_error("HexBinary encoded data is too large");

        result.resize(data.size() * 2);

        for (std::size_t i = 0; i < data.size(); ++i)
        {
                HexBinaryCodec::encodeByte(
                        static_cast<unsigned char>(data[i]),
                        uppercase,
                        &result[i * 2]);
        }

        return result;
}


int HexBinaryEncoderBuf::close()
{
        static constexpr int eof = std::char_traits<char>::eof();

        if (_uppercase < 0) return eof;

        if (sync() == eof)
        {
                _uppercase = -1;
                return eof;
        }

        const int result = _buf.pubsync();

        if (result == eof)
                _uppercase = -1;

        return result;
}


HexBinaryEncoderIOS::HexBinaryEncoderIOS(std::ostream& ostr): _buf(ostr)
{
	poco_ios_init(&_buf);
}


HexBinaryEncoderIOS::~HexBinaryEncoderIOS()
{
}


int HexBinaryEncoderIOS::close()
{
	return _buf.close();
}


HexBinaryEncoderBuf* HexBinaryEncoderIOS::rdbuf()
{
	return &_buf;
}


HexBinaryEncoder::HexBinaryEncoder(std::ostream& ostr): HexBinaryEncoderIOS(ostr), std::ostream(&_buf)
{
}


HexBinaryEncoder::~HexBinaryEncoder()
{
}


} // namespace Poco
