//
// RandomStream.h
//
// Library: Foundation
// Package: Crypt
// Module:  RandomStream
//
// Definition of class RandomInputStream.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_RandomStream_INCLUDED
#define Foundation_RandomStream_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/BufferedStreamBuf.h"
#include <istream>


namespace Poco {


class Foundation_API RandomBuf: public BufferedStreamBuf
	/// This streambuf generates random data.
	/// On Windows NT, the cryptographic API is used.
	/// On Unix, /dev/urandom is used, if available.
	/// Otherwise, and if the random source of the
	/// system fails, a random number generator, some
	/// more-or-less random data and a SHA-1 digest
	/// is used to generate random data.
	///
	/// Such generated data is not fit for keys and
	/// other secrets. A RandomBuf created with
	/// SOURCE_SYSTEM does not generate it: its read
	/// ends instead, as at the end of a stream.
{
public:
	enum Source
	{
		SOURCE_ANY,
			/// The random source of the system, and
			/// generated data where there is none, or
			/// if it fails.
		SOURCE_SYSTEM
			/// The random source of the system only.
	};

	explicit RandomBuf(Source source = SOURCE_ANY);
	~RandomBuf() override;
	std::streamsize readFromDevice(char* buffer, std::streamsize length) override;

private:
	std::streamsize readFromSystem(char* buffer, std::streamsize length);
		/// Fills the buffer from the random source of
		/// the system. Returns the number of bytes, or
		/// -1 if the system has no source, or it fails.

	Source _source;
};


class Foundation_API RandomIOS: public virtual std::ios
	/// The base class for RandomInputStream.
	///
	/// This class is needed to ensure the correct initialization
	/// order of the stream buffer and base classes.
{
public:
	explicit RandomIOS(RandomBuf::Source source = RandomBuf::SOURCE_ANY);
	~RandomIOS() override;
	[[nodiscard]] RandomBuf* rdbuf();

protected:
	RandomBuf _buf;
};


class Foundation_API RandomInputStream: public RandomIOS, public std::istream
	/// This istream generates random data
	/// using the RandomBuf.
	///
	/// A stream created with RandomBuf::SOURCE_SYSTEM
	/// delivers the data of the random source of the
	/// system only, for keys and other secrets: if
	/// the source fails, a read comes back short, and
	/// the stream is at its end.
{
public:
	explicit RandomInputStream(RandomBuf::Source source = RandomBuf::SOURCE_ANY);
	~RandomInputStream() override;
};


} // namespace Poco


#endif // Foundation_RandomStream_INCLUDED
