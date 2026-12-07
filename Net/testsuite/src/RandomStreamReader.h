//
// RandomStreamReader.h
//
// Definition of the RandomStreamReader class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RandomStreamReader_INCLUDED
#define RandomStreamReader_INCLUDED


#include "Poco/Random.h"
#include <istream>
#include <string>
#include <vector>


class RandomStreamReader
	/// Reads a stream with a random sequence of peek(), get(), unget() and
	/// reads of random length, done with read() or with get(), so that a test
	/// can compare the block path of a stream buffer with its per-character path.
{
public:
	enum class ReadMode
		/// How the reads of random length extract the characters.
	{
		BLOCKS,     /// with read()
		CHARACTERS  /// with get() per character
	};

	enum class Unget
		/// Whether unget() is part of the random sequence.
	{
		YES,
		NO
	};

	RandomStreamReader() = delete;
	~RandomStreamReader() = default;

	struct Result
		/// What reading the stream gave.
	{
		std::string bytes;
		std::vector<int> peeks;
		bool thrown = false;
		std::string state;
		std::string sourceState;
	};

	[[nodiscard]] static Result read(std::istream& stream, std::istream& source, Poco::UInt32 seed, ReadMode mode, Unget unget);
		/// Reads stream until it is no longer good, with the random sequence
		/// that seed gives; reads of random length use read() or get() as mode
		/// says. unget() is part of the sequence only with Unget::YES (it makes
		/// the bytes contain characters twice). Catches Poco::IOException
		/// (thrown is then true) and records the states of stream and source.
		///
		/// Requires data without a NUL character, because the characters that
		/// read() stored before an exception are taken up to the first NUL, an
		/// exception mask of stream without bits other than badbit, and a stream
		/// buffer that throws Poco::IOException only. Other exceptions, such as
		/// the std::ios_base::failure that failbit or eofbit in the mask cause,
		/// propagate to the caller.

	[[nodiscard]] static std::string state(const std::ios& ios);
		/// The state as good(), eof(), fail() and bad() report it.

	[[nodiscard]] static std::streamsize randomLength(Poco::Random& rnd);
		/// Returns a random length, short or long with equal probability.

private:
	static constexpr Poco::UInt32 OPERATIONS = 4;
	static constexpr Poco::UInt32 MAX_SHORT_LENGTH = 8;
	static constexpr Poco::UInt32 MAX_LONG_LENGTH = 300;

	static std::streamsize getCharacters(std::istream& stream, std::streamsize count, std::string& bytes);
		/// Extracts up to count characters with get(), appends them to bytes
		/// and returns their number.
};


#endif // RandomStreamReader_INCLUDED
