//
// Base64Encoder.cpp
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


#include "Poco/Base64Encoder.h"
#include "Base64Codec.h"
#include <stdexcept>


namespace Poco {


const unsigned char Base64EncoderBuf::OUT_ENCODING[64] =
{
	'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',
	'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
	'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
	'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
	'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n',
	'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
	'w', 'x', 'y', 'z', '0', '1', '2', '3',
	'4', '5', '6', '7', '8', '9', '+', '/'
};


const unsigned char Base64EncoderBuf::OUT_ENCODING_URL[64] =
{
	'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H',
	'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P',
	'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X',
	'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f',
	'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n',
	'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
	'w', 'x', 'y', 'z', '0', '1', '2', '3',
	'4', '5', '6', '7', '8', '9', '-', '_'
};


Base64EncoderBuf::Base64EncoderBuf(std::ostream& ostr, int options):
	_options(options),
	_groupLength(0),
	_pos(0),
	_lineLength((options & BASE64_URL_ENCODING) ? 0 : 72),
	_buf(*ostr.rdbuf()),
	_pOutEncoding((options & BASE64_URL_ENCODING) ? Base64Codec::ENCODING_URL : Base64Codec::ENCODING)
{
}


Base64EncoderBuf::~Base64EncoderBuf()
{
	try
	{
		close();
	}
	catch (...)
	{
	}
}


void Base64EncoderBuf::setLineLength(int lineLength)
{
	_lineLength = lineLength;
}


int Base64EncoderBuf::getLineLength() const
{
	return _lineLength;
}



int Base64EncoderBuf::writeToDevice(char c)
{
        static constexpr int eof = std::char_traits<char>::eof();

        if (_groupLength < 0) return eof;

        _group[_groupLength++] = static_cast<unsigned char>(c);

        if (_groupLength == 3)
        {
                unsigned char idx = _group[0] >> 2;
                if (_buf.sputc(_pOutEncoding[idx]) == eof)
                {
                        _groupLength = -1;
                        return eof;
                }

                idx = ((_group[0] & 0x03) << 4) | (_group[1] >> 4);
                if (_buf.sputc(_pOutEncoding[idx]) == eof)
                {
                        _groupLength = -1;
                        return eof;
                }

                idx = ((_group[1] & 0x0F) << 2) | (_group[2] >> 6);
                if (_buf.sputc(_pOutEncoding[idx]) == eof)
                {
                        _groupLength = -1;
                        return eof;
                }

                idx = _group[2] & 0x3F;
                if (_buf.sputc(_pOutEncoding[idx]) == eof)
                {
                        _groupLength = -1;
                        return eof;
                }

                _pos += 4;

                if (_lineLength > 0 && _pos >= _lineLength)
                {
                        if (_buf.sputc('\r') == eof ||
                                _buf.sputc('\n') == eof)
                        {
                                _groupLength = -1;
                                return eof;
                        }

                        _pos = 0;
                }

                _groupLength = 0;
        }

        return charToInt(c);
}


std::streamsize Base64EncoderBuf::xsputn(
        const char* s, std::streamsize n)
{
        if (n <= 0 || _groupLength < 0) return 0;

        static constexpr std::streamsize CHUNK_SIZE = 1024;

        char encoded[CHUNK_SIZE * 2 + 8];
        std::streamsize outputEnds[CHUNK_SIZE];

        std::streamsize copied = 0;

        while (copied < n)
        {
                const std::streamsize chunk =
                        (n - copied < CHUNK_SIZE)
                        ? n - copied
                        : CHUNK_SIZE;

                unsigned char group[3];
                int groupLength = _groupLength;

                for (int i = 0; i < groupLength; ++i)
                        group[i] = _group[i];

                int linePos = _pos;
                std::streamsize outputPos = 0;

                for (std::streamsize i = 0; i < chunk; ++i)
                {
                        group[groupLength++] =
                                static_cast<unsigned char>(s[copied + i]);

                        if (groupLength == 3)
                        {
                                Base64Codec::encodeGroup(
                                        group[0], group[1], group[2],
                                        _pOutEncoding, encoded + outputPos);

                                outputPos += 4;
                                linePos += 4;

                                if (_lineLength > 0 && linePos >= _lineLength)
                                {
                                        encoded[outputPos++] = '\r';
                                        encoded[outputPos++] = '\n';
                                        linePos = 0;
                                }

                                // Record the end of this complete encoded group.
                                outputEnds[i] = outputPos;
                                groupLength = 0;
                        }
                        else
                        {
                                outputEnds[i] = 0;
                        }
                }

                const std::streamsize written = outputPos > 0
                        ? _buf.sputn(encoded, outputPos)
                        : 0;

                if (outputPos > 0 && written != outputPos)
                {
                        const std::streamsize accepted =
                                written < 0 ? 0 :
                                (written > outputPos ? outputPos : written);

                        std::streamsize completed = 0;

                        for (std::streamsize i = 0; i < chunk; ++i)
                        {
                                if (outputEnds[i] > 0 &&
                                        outputEnds[i] <= accepted)
                                {
                                        completed = i + 1;
                                }
                        }

                        // A partially emitted encoded group cannot be resumed safely.
                        _groupLength = -1;
                        return copied + completed;
                }

                for (int i = 0; i < groupLength; ++i)
                        _group[i] = group[i];

                _groupLength = groupLength;
                _pos = linePos;

                copied += chunk;
        }

        return copied;
}


int Base64EncoderBuf::close()
{
        static constexpr int eof = std::char_traits<char>::eof();

        // Do not retry output after a previous partial write.
        if (_groupLength < 0) return eof;

        if (sync() == eof)
        {
                _groupLength = -1;
                return eof;
        }

        char tail[4];
        int tailLength = 0;

        if (_groupLength == 1)
        {
                const unsigned char a = _group[0];

                tail[tailLength++] = _pOutEncoding[a >> 2];
                tail[tailLength++] = _pOutEncoding[(a & 0x03) << 4];

                if (!(_options & BASE64_NO_PADDING))
                {
                        tail[tailLength++] = '=';
                        tail[tailLength++] = '=';
                }
        }
        else if (_groupLength == 2)
        {
                const unsigned char a = _group[0];
                const unsigned char b = _group[1];

                tail[tailLength++] = _pOutEncoding[a >> 2];
                tail[tailLength++] =
                        _pOutEncoding[((a & 0x03) << 4) | (b >> 4)];
                tail[tailLength++] = _pOutEncoding[(b & 0x0F) << 2];

                if (!(_options & BASE64_NO_PADDING))
                        tail[tailLength++] = '=';
        }

        for (int i = 0; i < tailLength; ++i)
        {
                if (_buf.sputc(tail[i]) == eof)
                {
                        _groupLength = -1;
                        return eof;
                }
        }

        _groupLength = 0;

        const int result = _buf.pubsync();

        if (result == eof)
                _groupLength = -1;

        return result;
}


std::string Base64Encoder::encode(std::string_view data, int options)
{
        std::string result;

        const bool noPadding = (options & BASE64_NO_PADDING) != 0;
        const unsigned char* alphabet =
                (options & BASE64_URL_ENCODING)
                ? Base64Codec::ENCODING_URL
                : Base64Codec::ENCODING;

        const std::size_t fullGroups = data.size() / 3;
        const std::size_t remainder = data.size() % 3;

        if (fullGroups > result.max_size() / 4)
                throw std::length_error("Base64 encoded data is too large");

        std::size_t outputSize = fullGroups * 4;

        const std::size_t tailSize =
                remainder == 0 ? 0 :
                (noPadding ? remainder + 1 : 4);

        if (tailSize > result.max_size() - outputSize)
                throw std::length_error("Base64 encoded data is too large");

        outputSize += tailSize;
        result.resize(outputSize);

        std::size_t inputPos = 0;
        std::size_t outputPos = 0;

        for (std::size_t i = 0; i < fullGroups; ++i)
        {
                Base64Codec::encodeGroup(
                        static_cast<unsigned char>(data[inputPos]),
                        static_cast<unsigned char>(data[inputPos + 1]),
                        static_cast<unsigned char>(data[inputPos + 2]),
                        alphabet,
                        &result[outputPos]);

                inputPos += 3;
                outputPos += 4;
        }

        if (remainder > 0)
        {
                const unsigned char a =
                        static_cast<unsigned char>(data[inputPos]);

                const unsigned char b = remainder == 2
                        ? static_cast<unsigned char>(data[inputPos + 1])
                        : 0;

                result[outputPos++] = alphabet[a >> 2];
                result[outputPos++] =
                        alphabet[((a & 0x03) << 4) | (b >> 4)];

                if (remainder == 2)
                {
                        result[outputPos++] = alphabet[(b & 0x0F) << 2];

                        if (!noPadding)
                                result[outputPos++] = '=';
                }
                else if (!noPadding)
                {
                        result[outputPos++] = '=';
                        result[outputPos++] = '=';
                }
        }

        return result;
}


Base64EncoderIOS::Base64EncoderIOS(std::ostream& ostr, int options): _buf(ostr, options)
{
	poco_ios_init(&_buf);
}


Base64EncoderIOS::~Base64EncoderIOS()
{
}


int Base64EncoderIOS::close()
{
	return _buf.close();
}


Base64EncoderBuf* Base64EncoderIOS::rdbuf()
{
	return &_buf;
}


Base64Encoder::Base64Encoder(std::ostream& ostr, int options): Base64EncoderIOS(ostr, options), std::ostream(&_buf)
{
}


Base64Encoder::~Base64Encoder()
{
}


} // namespace Poco
