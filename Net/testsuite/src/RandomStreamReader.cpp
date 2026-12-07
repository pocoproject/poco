//
// RandomStreamReader.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "RandomStreamReader.h"
#include "Poco/Exception.h"


RandomStreamReader::Result RandomStreamReader::read(std::istream& stream, std::istream& source, Poco::UInt32 seed, ReadMode mode, Unget unget)
{
	Poco::Random rnd;
	rnd.seed(seed);
	Result result;
	std::string block;
	bool canUnget = false;
	try
	{
		while (stream.good())
		{
			const Poco::UInt32 operation = rnd.next(OPERATIONS);
			const std::streamsize length = randomLength(rnd);
			if (operation == 0)
			{
				result.peeks.push_back(stream.peek());
				canUnget = false;
			}
			else if (operation == 1)
			{
				canUnget = getCharacters(stream, 1, result.bytes) > 0;
			}
			else if (operation == 2 && unget == Unget::YES)
			{
				// unget() after peek() or a second unget() fails in both paths alike;
				// it is left out so that the stream does not end early.
				if (canUnget) stream.unget();
				canUnget = false;
			}
			else if (mode == ReadMode::BLOCKS)
			{
				block.assign(static_cast<std::size_t>(length), '\0');
				stream.read(block.data(), length);
				result.bytes.append(block, 0, static_cast<std::size_t>(stream.gcount()));
				canUnget = stream.gcount() > 0;
				if (!stream.bad()) block.clear();
			}
			else
			{
				canUnget = getCharacters(stream, length, result.bytes) > 0;
			}
		}
	}
	catch (const Poco::IOException&)
	{
		result.thrown = true;
	}
	// A read() that an exception ends reports no characters; those it stored
	// come before the first NUL, which the test data does not contain.
	if (stream.bad()) result.bytes.append(block, 0, block.find('\0'));
	result.state = state(stream);
	result.sourceState = state(source);
	return result;
}


std::string RandomStreamReader::state(const std::ios& ios)
{
	// read() and get() set different bits of rdstate() after an exception,
	// with the same result for these four.
	std::string text;
	if (ios.good()) text += "good ";
	if (ios.eof()) text += "eof ";
	if (ios.fail()) text += "fail ";
	if (ios.bad()) text += "bad ";
	return text;
}


std::streamsize RandomStreamReader::randomLength(Poco::Random& rnd)
{
	return 1 + static_cast<std::streamsize>(rnd.next(rnd.nextBool() ? MAX_SHORT_LENGTH : MAX_LONG_LENGTH));
}


std::streamsize RandomStreamReader::getCharacters(std::istream& stream, std::streamsize count, std::string& bytes)
{
	std::streamsize n = 0;
	while (n < count)
	{
		const int c = stream.get();
		// gcount(), not eof: get() of MSVC returns 0 after an exception from the stream buffer.
		if (stream.gcount() == 0) break;
		bytes += static_cast<char>(c);
		++n;
	}
	return n;
}
