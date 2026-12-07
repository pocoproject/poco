//
// CountingStream.cpp
//
// Library: Foundation
// Package: Streams
// Module:  CountingStream
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/CountingStream.h"
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>


namespace Poco {


namespace {


// Returns the number of LFs in [begin, end), eight bytes at a time, because GCC does not
// vectorize std::count() at -O2. x has a zero byte exactly where word has an LF. Adding
// LOW_BITS to the low seven bits of a byte sets its high bit unless they are all zero,
// without a carry into the next byte, so mask has a high bit set exactly in the zero bytes of x.
[[nodiscard]] std::streamsize countLineFeeds(const char* begin, const char* end)
{
	constexpr std::uint64_t LINE_FEEDS = 0x0A0A0A0A0A0A0A0AULL;
	constexpr std::uint64_t LOW_BITS = 0x7F7F7F7F7F7F7F7FULL;
	constexpr std::ptrdiff_t WORD_SIZE = sizeof(std::uint64_t);

	std::streamsize lineFeeds = 0;
	const char* p = begin;
	while (end - p >= WORD_SIZE)
	{
		std::uint64_t word = 0;
		std::memcpy(&word, p, sizeof(word));
		const std::uint64_t x = word ^ LINE_FEEDS;
		const std::uint64_t mask = ~(((x & LOW_BITS) + LOW_BITS) | x | LOW_BITS);
		lineFeeds += std::popcount(mask);
		p += WORD_SIZE;
	}
	return lineFeeds + std::count(p, end, '\n');
}


} // namespace


CountingStreamBuf::CountingStreamBuf():
	_pIstr(nullptr),
	_pOstr(nullptr),
	_chars(0),
	_lines(0),
	_pos(0)
{
}


CountingStreamBuf::CountingStreamBuf(std::istream& istr):
	_pIstr(&istr),
	_pOstr(nullptr),
	_chars(0),
	_lines(0),
	_pos(0)
{
}


CountingStreamBuf::CountingStreamBuf(std::ostream& ostr):
	_pIstr(nullptr),
	_pOstr(&ostr),
	_chars(0),
	_lines(0),
	_pos(0)
{
}


CountingStreamBuf::~CountingStreamBuf()
{
}


int CountingStreamBuf::readFromDevice()
{
	if (_pIstr)
	{
		int c = readCharacter(*_pIstr);
		if (c != -1)
		{
			++_chars;
			if (_pos++ == 0) ++_lines;
			if (c == '\n') _pos = 0;
		}
		return c;
	}
	return -1;
}


std::streamsize CountingStreamBuf::readBlockFromDevice(char* buffer, std::streamsize length)
{
	if (_pIstr == nullptr) return 0;

	std::streamsize n = 0;
	while (n < length)
	{
		const std::streamsize k = readAvailable(*_pIstr, buffer + n, length - n);
		if (k > 0)
		{
			// Counted at once, so that an exception from the source later
			// in the block leaves the counters as the per-character path does.
			countBlock(buffer + n, k);
			n += k;
		}
		else
		{
			const int c = readFromDevice();
			if (c == char_traits::eof()) break;
			buffer[n++] = char_traits::to_char_type(c);
		}
	}
	return n;
}


int CountingStreamBuf::writeToDevice(char c)
{
	++_chars;
	if (_pos++ == 0) ++_lines;
	if (c == '\n') _pos = 0;
	if (_pOstr) _pOstr->put(c);
	return charToInt(c);
}


std::streamsize CountingStreamBuf::xsputn(const char* buffer, std::streamsize length)
{
	if (length <= 0) return 0;

	countBlock(buffer, length);
	if (_pOstr != nullptr) _pOstr->write(buffer, length);
	return length;
}


void CountingStreamBuf::countBlock(const char* buffer, std::streamsize length)
{
	_chars += length;

	// As writeToDevice() counts per character, the first run, up to and including
	// an LF, starts a line if it covers position 0; _pos may be negative after addPos().
	const char* end = buffer + length;
	const char* firstLineBreak = std::find(buffer, end, '\n');
	const std::streamsize firstRun = (firstLineBreak != end) ? (firstLineBreak - buffer + 1) : length;
	if (_pos <= 0 && _pos + firstRun > 0) ++_lines;
	if (firstLineBreak == end)
	{
		_pos += firstRun;
		return;
	}

	// Every run after the first LF starts at position 0 and counts as a line.
	const char* rest = firstLineBreak + 1;
	const char* tail = std::find(std::make_reverse_iterator(end), std::make_reverse_iterator(rest), '\n').base();
	const std::streamsize tailLength = end - tail;
	_lines += countLineFeeds(rest, end);
	if (tailLength > 0) ++_lines;
	_pos = tailLength;
}


void CountingStreamBuf::reset()
{
	_chars = 0;
	_lines = 0;
	_pos   = 0;
}


void CountingStreamBuf::setCurrentLineNumber(std::streamsize line)
{
	_lines = line;
}


void CountingStreamBuf::addChars(std::streamsize charsToAdd)
{
	_chars += charsToAdd;
}


void CountingStreamBuf::addLines(std::streamsize linesToAdd)
{
	_lines += linesToAdd;
}


void CountingStreamBuf::addPos(std::streamsize posToAdd)
{
	_pos += posToAdd;
}


CountingIOS::CountingIOS()
{
	poco_ios_init(&_buf);
}


CountingIOS::CountingIOS(std::istream& istr): _buf(istr)
{
	poco_ios_init(&_buf);
}


CountingIOS::CountingIOS(std::ostream& ostr): _buf(ostr)
{
	poco_ios_init(&_buf);
}


CountingIOS::~CountingIOS()
{
}


void CountingIOS::reset()
{
	_buf.reset();
}


void CountingIOS::setCurrentLineNumber(std::streamsize line)
{
	_buf.setCurrentLineNumber(line);
}


void CountingIOS::addChars(std::streamsize charsToAdd)
{
	_buf.addChars(charsToAdd);
}


void CountingIOS::addLines(std::streamsize linesToAdd)
{
	_buf.addLines(linesToAdd);
}


void CountingIOS::addPos(std::streamsize posToAdd)
{
	_buf.addPos(posToAdd);
}


CountingStreamBuf* CountingIOS::rdbuf()
{
	return &_buf;
}


CountingInputStream::CountingInputStream(std::istream& istr): CountingIOS(istr), std::istream(&_buf)
{
}


CountingInputStream::~CountingInputStream()
{
}


CountingOutputStream::CountingOutputStream(): std::ostream(&_buf)
{
}


CountingOutputStream::CountingOutputStream(std::ostream& ostr): CountingIOS(ostr), std::ostream(&_buf)
{
}


CountingOutputStream::~CountingOutputStream()
{
}


} // namespace Poco
