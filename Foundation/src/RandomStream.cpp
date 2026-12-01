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
#if defined(POCO_OS_FAMILY_WINDOWS)
#include "Poco/UnWindows.h"
#include <wincrypt.h>
#elif defined(POCO_OS_FAMILY_UNIX)
#include <fcntl.h>
#include <unistd.h>
#endif
#include <cerrno>
#include <ctime>


namespace Poco {


RandomBuf::RandomBuf(Source source):
	BufferedStreamBuf(256, std::ios::in),
	_source(source)
{
}


RandomBuf::~RandomBuf()
{
}


std::streamsize RandomBuf::readFromSystem(char* buffer, std::streamsize length)
{
#if defined(POCO_OS_FAMILY_WINDOWS)
	HCRYPTPROV hProvider = 0;
	if (!CryptAcquireContext(&hProvider, nullptr, nullptr, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) return -1;
	const BOOL filled = CryptGenRandom(hProvider, (DWORD) length, (BYTE*) buffer);
	CryptReleaseContext(hProvider, 0);
	return filled ? length : -1;
#elif defined(POCO_OS_FAMILY_UNIX)
	int fd = open("/dev/urandom", O_RDONLY, 0);
	if (fd < 0) return -1;
	std::streamsize n = 0;
	while (n < length)
	{
		const auto rc = read(fd, buffer + n, static_cast<std::size_t>(length - n));
		if (rc > 0) n += rc;
		else if (rc == 0 || errno != EINTR) break;
	}
	close(fd);
	return n > 0 ? n : -1;
#else
	return -1;
#endif
}


std::streamsize RandomBuf::readFromDevice(char* buffer, std::streamsize length)
{
	std::streamsize n = readFromSystem(buffer, length);
	if (n > 0) return n;
	if (_source == SOURCE_SYSTEM) return -1;

	// x is here as a source of randomness, so it does not make
	// much sense to protect it with a Mutex.
	static UInt32 x = 0;
	Random rnd1(256);
	Random rnd2(64);
	x += rnd1.next();

	n = 0;
	SHA1Engine engine;
	UInt32 t = (UInt32) std::time(nullptr);
	engine.update(&t, sizeof(t));
	void* p = this;
	engine.update(&p, sizeof(p));
	engine.update(buffer, length);
	UInt32 junk[32];
	engine.update(junk, sizeof(junk));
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


RandomIOS::RandomIOS(RandomBuf::Source source):
	_buf(source)
{
	poco_ios_init(&_buf);
}


RandomIOS::~RandomIOS()
{
}


RandomBuf* RandomIOS::rdbuf()
{
	return &_buf;
}


RandomInputStream::RandomInputStream(RandomBuf::Source source):
	RandomIOS(source),
	std::istream(&_buf)
{
}


RandomInputStream::~RandomInputStream()
{
}


} // namespace Poco
