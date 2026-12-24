//
// RandomStream.cpp
//
// Library: Foundation
// Package: Crypt
// Module:  RandomStream
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RandomStream.h"
#include "Poco/Random.h"
#include "Poco/SHA1Engine.h"
#include "Poco/Exception.h"
#include <bit>
#include <cstdint>
#include <ctime>


#if defined(POCO_OS_FAMILY_WINDOWS)
#include "RandomStream_WIN32.cpp"
#elif defined(POCO_OS_FAMILY_UNIX)
#include "RandomStream_UNIX.cpp"
#endif


namespace Poco {


RandomBuf::RandomBuf(): BufferedStreamBuf(256, std::ios::in)
{
}


RandomBuf::~RandomBuf() = default;


#if !defined(POCO_OS_FAMILY_WINDOWS) && !defined(POCO_OS_FAMILY_UNIX)
bool RandomBuf::readFromSystem(char*, std::size_t, bool) noexcept
{
	return false;
}
#endif


std::streamsize RandomBuf::readFromDevice(char* buffer, std::streamsize length)
{
	if (readFromSystem(buffer, static_cast<std::size_t>(length), false)) return length;

	// x is here as a source of randomness, so it does not make
	// much sense to protect it with a Mutex.
	static UInt32 x = 0;
	Random rnd1(256);
	Random rnd2(64);
	x += rnd1.next();

	std::streamsize n = 0;
	SHA1Engine engine;
	UInt32 t = static_cast<UInt32>(std::time(nullptr));
	engine.update(&t, sizeof(t));
	const auto address = std::bit_cast<std::uintptr_t>(this);
	engine.update(&address, sizeof(address));
	engine.update(buffer, length);
	while (n < length)
	{
		for (int i = 0; i < 100; ++i)
		{
			UInt32 r = rnd2.next();
			engine.update(&r, sizeof(r));
			engine.update(&x, sizeof(x));
			x += rnd1.next();
		}
		DigestEngine::Digest d = engine.digest();
		for (DigestEngine::Digest::const_iterator it = d.begin(); it != d.end() && n < length; ++it, ++n)
		{
			engine.update(*it);
			*buffer++ = *it;
		}
	}
	return n;
}


void RandomBuf::fillFromSystem(void* buffer, std::size_t length)
{
	if (length == 0) return;
	if (!readFromSystem(static_cast<char*>(buffer), length, true))
	{
		throw SystemException("Cannot read the random source of the system");
	}
}


RandomIOS::RandomIOS()
{
	poco_ios_init(&_buf);
}


RandomIOS::~RandomIOS() = default;


RandomBuf* RandomIOS::rdbuf()
{
	return &_buf;
}


RandomInputStream::RandomInputStream(): std::istream(&_buf)
{
}


RandomInputStream::~RandomInputStream() = default;


} // namespace Poco
