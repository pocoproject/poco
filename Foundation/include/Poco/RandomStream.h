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
#include <cstddef>
#include <istream>


namespace Poco {


class Foundation_API RandomBuf: public BufferedStreamBuf
	/// This streambuf generates random data from the random
	/// source of the system. If the system has none, or it
	/// fails, a random number generator, some more-or-less
	/// random data and a SHA-1 digest are used instead.
	///
	/// Such generated data is not fit for keys and other
	/// secrets: use fillFromSystem() for those.
{
public:
	RandomBuf();
	~RandomBuf() override;
	std::streamsize readFromDevice(char* buffer, std::streamsize length) override;

	static void fillFromSystem(void* buffer, std::size_t length);
		/// Fills the buffer with bytes from the random source
		/// of the system. On Linux, waits until the source is
		/// initialized, unless getrandom() is refused and
		/// /dev/urandom is read instead.
		///
		/// Throws a Poco::SystemException if the system has
		/// no such source, or it fails.

private:
	[[nodiscard]] static bool readFromSystem(char* buffer, std::size_t length, bool wait) noexcept;
		/// Fills the buffer from the random source of the
		/// system. Returns false if there is none, or it fails.
};


class Foundation_API RandomIOS: public virtual std::ios
	/// The base class for RandomInputStream.
	///
	/// This class is needed to ensure the correct initialization
	/// order of the stream buffer and base classes.
{
public:
	RandomIOS();
	~RandomIOS() override;
	[[nodiscard]] RandomBuf* rdbuf();

protected:
	RandomBuf _buf;
};


class Foundation_API RandomInputStream: public RandomIOS, public std::istream
	/// This istream generates random data
	/// using the RandomBuf.
	///
	/// For keys and other secrets, use
	/// RandomBuf::fillFromSystem() instead.
{
public:
	RandomInputStream();
	~RandomInputStream() override;
};


} // namespace Poco


#endif // Foundation_RandomStream_INCLUDED
