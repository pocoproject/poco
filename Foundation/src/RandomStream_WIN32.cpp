//
// RandomStream_WIN32.cpp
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
#include "Poco/UnWindows.h"
#include <bcrypt.h>
#include <algorithm>
#include <limits>


#if defined(_MSC_VER)
#pragma comment(lib, "bcrypt.lib")
#endif


namespace Poco {


bool RandomBuf::readFromSystem(char* buffer, std::size_t length, [[maybe_unused]] bool wait) noexcept
{
	std::size_t n = 0;
	while (n < length)
	{
		const auto piece = static_cast<ULONG>(std::min<std::size_t>(length - n, std::numeric_limits<ULONG>::max()));
		const NTSTATUS status = ::BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(buffer + n), piece, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
		if (!BCRYPT_SUCCESS(status)) return false;
		n += piece;
	}
	return true;
}


} // namespace Poco
