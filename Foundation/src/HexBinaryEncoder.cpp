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
#include <algorithm>
#include <limits>
#include <stdexcept>


namespace Poco {


namespace
{
	constexpr std::streamsize INPUT_CHUNK_SIZE = 1024;
		/// xsputn() writes the output of a chunk of this many input bytes
		/// with one sputn() call.

	constexpr std::size_t MAX_BYTE_OUTPUT = 3;
		/// Two digits and a line break.

	constexpr std::size_t OUTPUT_BUFFER_SIZE = INPUT_CHUNK_SIZE * MAX_BYTE_OUTPUT;

	constexpr int FAILED = -1;
		/// Value of _uppercase in the failed state. It is set before output to
		/// the stream buffer starts and replaced only when the output completed,
		/// so it stays when the output fails or throws.


	[[nodiscard]] int advanceLinePos(int linePos, int count)
		/// Returns linePos + count, limited to the largest int to avoid an overflow
		/// when no line length is set. A limited position is at or past every
		/// positive line length, so line breaks follow as with an unlimited one.
	{
		if (linePos > std::numeric_limits<int>::max() - count) return std::numeric_limits<int>::max();
		return linePos + count;
	}


	[[nodiscard]] std::size_t bytesToLineEnd(int linePos, int lineLength)
		/// Returns the number of bytes up to and including the byte that
		/// makes linePos reach or pass the positive lineLength.
	{
		if (linePos >= lineLength) return 1;
		return static_cast<std::size_t>((lineLength - linePos - 1) / 2 + 1);
	}


	[[nodiscard]] std::size_t encodeLines(const char* pIn, std::size_t count, bool uppercase, int lineLength, int& linePos, char* pOut)
		/// Encodes count bytes from pIn into pOut and, if lineLength is
		/// positive, appends a line break after each byte that makes linePos
		/// reach or pass lineLength, as HexBinaryEncoderBuf::writeToDevice()
		/// does. Returns the number of characters stored.
	{
		std::size_t length = 0;
		while (count > 0)
		{
			const std::size_t run = lineLength > 0 ? std::min(count, bytesToLineEnd(linePos, lineLength)) : count;
			HexBinaryCodec::encodeBytes(pIn, run, uppercase, pOut + length);
			pIn += run;
			count -= run;
			length += 2 * run;
			linePos = advanceLinePos(linePos, static_cast<int>(2 * run));
			if (lineLength > 0 && linePos >= lineLength)
			{
				pOut[length++] = '\n';
				linePos = 0;
			}
		}
		return length;
	}


	[[nodiscard]] std::size_t acceptedBytes(std::size_t count, int lineLength, int linePos, std::streamsize accepted)
		/// Returns the number of bytes whose digits, and the line break that
		/// follows them, are within the first accepted characters that
		/// encodeLines() stored for count bytes, starting at linePos.
	{
		std::size_t bytes = 0;
		std::streamsize end = 0;
		while (bytes < count)
		{
			end += 2;
			linePos = advanceLinePos(linePos, 2);
			if (lineLength > 0 && linePos >= lineLength)
			{
				end += 1;
				linePos = 0;
			}
			if (end > accepted) break;
			++bytes;
		}
		return bytes;
	}
}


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
	HexBinaryCodec::encodeByte(static_cast<unsigned char>(c), _uppercase != 0, encoded);

	const int uppercase = _uppercase;
	_uppercase = FAILED;
	if (_buf.sputc(encoded[0]) == eof || _buf.sputc(encoded[1]) == eof) return eof;

	_pos = advanceLinePos(_pos, 2);
	if (_lineLength > 0 && _pos >= _lineLength)
	{
		if (_buf.sputc('\n') == eof) return eof;
		_pos = 0;
	}

	_uppercase = uppercase;
	return charToInt(c);
}


std::streamsize HexBinaryEncoderBuf::xsputn(const char* s, std::streamsize n)
{
	if (n <= 0 || _uppercase < 0) return 0;

	const int uppercase = _uppercase;
	for (std::streamsize chunkStart = 0; chunkStart < n; chunkStart += INPUT_CHUNK_SIZE)
	{
		const auto count = static_cast<std::size_t>(std::min(n - chunkStart, INPUT_CHUNK_SIZE));
		char buffer[OUTPUT_BUFFER_SIZE];
		int linePos = _pos;
		const auto length = static_cast<std::streamsize>(encodeLines(s + chunkStart, count, uppercase != 0, _lineLength, linePos, buffer));
		_uppercase = FAILED;
		const std::streamsize written = _buf.sputn(buffer, length);
		if (written != length)
		{
			// A partially written byte cannot be resumed.
			return chunkStart + static_cast<std::streamsize>(acceptedBytes(count, _lineLength, _pos, written));
		}
		_uppercase = uppercase;
		_pos = linePos;
	}
	return n;
}


std::string HexBinaryEncoder::encode(std::string_view data, bool uppercase)
{
        std::string result;

        if (data.size() > result.max_size() / 2)
                throw std::length_error("HexBinary encoded data is too large");

        result.resize(data.size() * 2);
	HexBinaryCodec::encodeBytes(data.data(), data.size(), uppercase, result.data());

        return result;
}


int HexBinaryEncoderBuf::close()
{
        static constexpr int eof = std::char_traits<char>::eof();

        if (_uppercase < 0) return eof;

        if (sync() == eof)
        {
                _uppercase = FAILED;
                return eof;
        }

        const int result = _buf.pubsync();

        if (result == eof)
                _uppercase = FAILED;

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
