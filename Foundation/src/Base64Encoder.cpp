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
#include <algorithm>
#include <limits>
#include <stdexcept>


namespace Poco {


namespace
{
	constexpr std::streamsize INPUT_CHUNK_SIZE = 1024;
		/// xsputn() writes the output of the groups that end in a chunk
		/// of this many input bytes with one sputn() call.

	constexpr std::size_t MAX_CHUNK_GROUPS = (INPUT_CHUNK_SIZE + 2) / 3;
		/// A chunk also ends the group that starts in the chunk before it.

	constexpr std::size_t MAX_GROUP_OUTPUT = 6;
		/// Four characters and a line break.

	constexpr std::size_t OUTPUT_BUFFER_SIZE = MAX_CHUNK_GROUPS * MAX_GROUP_OUTPUT;

	constexpr int FAILED = -1;
		/// Value of _groupLength in the failed state. It is set before output to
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


	[[nodiscard]] std::size_t groupsToLineEnd(int linePos, int lineLength)
		/// Returns the number of groups up to and including the group that
		/// makes linePos reach or pass the positive lineLength.
	{
		if (linePos >= lineLength) return 1;
		return static_cast<std::size_t>((lineLength - linePos - 1) / 4 + 1);
	}


	[[nodiscard]] std::size_t encodeLines(const char* pIn, std::size_t groups, const unsigned char* pAlphabet, int lineLength, int& linePos, char* pOut)
		/// Encodes groups * 3 bytes from pIn into pOut and, if lineLength is
		/// positive, appends a line break after each group that makes linePos
		/// reach or pass lineLength, as Base64EncoderBuf::writeToDevice() does.
		/// Returns the number of characters stored.
	{
		std::size_t length = 0;
		while (groups > 0)
		{
			const std::size_t run = lineLength > 0 ? std::min(groups, groupsToLineEnd(linePos, lineLength)) : groups;
			Base64Codec::encodeGroups(pIn, run, pAlphabet, pOut + length);
			pIn += 3 * run;
			groups -= run;
			length += 4 * run;
			linePos = advanceLinePos(linePos, static_cast<int>(4 * run));
			if (lineLength > 0 && linePos >= lineLength)
			{
				pOut[length++] = '\r';
				pOut[length++] = '\n';
				linePos = 0;
			}
		}
		return length;
	}


	[[nodiscard]] std::size_t acceptedGroups(std::size_t groups, int lineLength, int linePos, std::streamsize accepted)
		/// Returns the number of groups whose characters, and the line break
		/// that follows them, are within the first accepted characters that
		/// encodeLines() stored for groups, starting at linePos.
	{
		std::size_t count = 0;
		std::streamsize end = 0;
		while (count < groups)
		{
			end += 4;
			linePos = advanceLinePos(linePos, 4);
			if (lineLength > 0 && linePos >= lineLength)
			{
				end += 2;
				linePos = 0;
			}
			if (end > accepted) break;
			++count;
		}
		return count;
	}
}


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
		_groupLength = FAILED;
		char encoded[4];
		Base64Codec::encodeGroup(_group[0], _group[1], _group[2], _pOutEncoding, encoded);
		for (const char ch: encoded)
		{
			if (_buf.sputc(ch) == eof) return eof;
		}

		_pos = advanceLinePos(_pos, 4);
		if (_lineLength > 0 && _pos >= _lineLength)
		{
			if (_buf.sputc('\r') == eof || _buf.sputc('\n') == eof) return eof;
			_pos = 0;
		}

		_groupLength = 0;
	}

	return charToInt(c);
}


std::streamsize Base64EncoderBuf::xsputn(const char* s, std::streamsize n)
{
	static constexpr int eof = std::char_traits<char>::eof();

	if (n <= 0 || _groupLength < 0) return 0;

	std::streamsize next = 0;
	while (_groupLength > 0)
	{
		if (next == n) return n;
		if (writeToDevice(s[next++]) == eof) return 0;
	}

	for (std::streamsize chunkStart = 0; chunkStart < n; chunkStart += INPUT_CHUNK_SIZE)
	{
		const std::streamsize chunkEnd = std::min(n, chunkStart + INPUT_CHUNK_SIZE);
		const auto groups = static_cast<std::size_t>((chunkEnd - next) / 3);
		if (groups == 0) continue;

		char buffer[OUTPUT_BUFFER_SIZE];
		int linePos = _pos;
		const auto length = static_cast<std::streamsize>(encodeLines(s + next, groups, _pOutEncoding, _lineLength, linePos, buffer));
		_groupLength = FAILED;
		const std::streamsize written = _buf.sputn(buffer, length);
		if (written != length)
		{
			// A partially written group cannot be resumed. All bytes before the
			// chunk count as written, also the first bytes of a group that ends
			// in the chunk.
			const auto completed = static_cast<std::streamsize>(3 * acceptedGroups(groups, _lineLength, _pos, written));
			return std::max(chunkStart, next + completed);
		}
		_groupLength = 0;
		_pos = linePos;
		next += static_cast<std::streamsize>(3 * groups);
	}

	while (next < n)
	{
		_group[_groupLength++] = static_cast<unsigned char>(s[next++]);
	}
	return n;
}


int Base64EncoderBuf::close()
{
        static constexpr int eof = std::char_traits<char>::eof();

        // Do not retry output after a previous partial write.
        if (_groupLength < 0) return eof;

        if (sync() == eof)
        {
                _groupLength = FAILED;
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

	_groupLength = FAILED;
	for (int i = 0; i < tailLength; ++i)
	{
		if (_buf.sputc(tail[i]) == eof) return eof;
	}

	_groupLength = 0;

        const int result = _buf.pubsync();

        if (result == eof)
                _groupLength = FAILED;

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

	Base64Codec::encodeGroups(data.data(), fullGroups, alphabet, result.data());
	const std::size_t inputPos = 3 * fullGroups;
	std::size_t outputPos = 4 * fullGroups;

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
