//
// RandomStream_UNIX.cpp
//
// Library: Foundation
// Package: Crypt
// Module:  RandomStream
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RandomStream.h"
#if defined(POCO_OS_FAMILY_BSD)
#include <stdlib.h>
#else
#if __has_include(<sys/random.h>) && ((POCO_OS == POCO_OS_LINUX && !defined(POCO_EMSCRIPTEN)) || (POCO_OS == POCO_OS_ANDROID && __ANDROID_API__ >= 28))
#define POCO_HAVE_GETRANDOM
#include <sys/random.h>
#endif
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#endif


namespace Poco {


bool RandomBuf::readFromSystem(char* buffer, std::size_t length, [[maybe_unused]] bool wait) noexcept
{
#if defined(POCO_OS_FAMILY_BSD)
	::arc4random_buf(buffer, length);
	return true;
#else
#if defined(POCO_HAVE_GETRANDOM)
	std::size_t received = 0;
	while (received < length)
	{
		const ssize_t rc = ::getrandom(buffer + received, length - received, wait ? 0 : GRND_NONBLOCK);
		if (rc > 0) received += static_cast<std::size_t>(rc);
		else if (rc == 0 || errno != EINTR) break;
	}
	// A sandbox may refuse the call, and the generator may not be ready
	// with GRND_NONBLOCK: the device file is the fallback for both.
	if (received == length) return true;
#endif
#if defined(O_CLOEXEC)
	const int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
#else
	const int fd = ::open("/dev/urandom", O_RDONLY);
#endif
	if (fd < 0) return false;
	std::size_t n = 0;
	while (n < length)
	{
		const ssize_t rc = ::read(fd, buffer + n, length - n);
		if (rc > 0) n += static_cast<std::size_t>(rc);
		else if (rc == 0 || errno != EINTR) break;
	}
	::close(fd);
	return n == length;
#endif
}


} // namespace Poco
