//
// TimezoneGuard.h
//
// Definition of the TimezoneGuard class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TimezoneGuard_INCLUDED
#define TimezoneGuard_INCLUDED


#include "Poco/Foundation.h"


#if defined(POCO_OS_FAMILY_UNIX)


#include "Poco/Timezone.h"
#include <cstdlib>
#include <optional>
#include <string>


class TimezoneGuard
	/// Sets the TZ environment variable and restores it on destruction.
{
public:
	TimezoneGuard() = delete;
	explicit TimezoneGuard(const std::string& tz);
	TimezoneGuard(const TimezoneGuard&) = delete;
	TimezoneGuard(TimezoneGuard&&) = delete;
	~TimezoneGuard();
	TimezoneGuard& operator = (const TimezoneGuard&) = delete;
	TimezoneGuard& operator = (TimezoneGuard&&) = delete;

private:
	std::optional<std::string> _oldTZ;
};


//
// inlines
//
inline TimezoneGuard::TimezoneGuard(const std::string& tz)
{
	const char* pOldTZ = std::getenv("TZ");
	if (pOldTZ != nullptr) _oldTZ = pOldTZ;
	::setenv("TZ", tz.c_str(), 1);
	Poco::Timezone::reloadCache();
}


inline TimezoneGuard::~TimezoneGuard()
{
	try
	{
		if (_oldTZ.has_value())
			::setenv("TZ", _oldTZ->c_str(), 1);
		else
			::unsetenv("TZ");
		Poco::Timezone::reloadCache();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


#endif // POCO_OS_FAMILY_UNIX


#endif // TimezoneGuard_INCLUDED
