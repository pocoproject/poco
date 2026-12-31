//
// FilePermissions.h
//
// Definition of the UmaskGuard class and the permissions() function.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FilePermissions_INCLUDED
#define FilePermissions_INCLUDED


#include "Poco/Platform.h"
#if defined(POCO_OS_FAMILY_UNIX)


#include "Poco/Exception.h"
#include <string>
#include <sys/stat.h>


class UmaskGuard
	/// Sets the file mode creation mask of the process and restores it, also when an assertion fails.
{
public:
	explicit UmaskGuard(mode_t mask): _previous(::umask(mask))
	{
	}

	~UmaskGuard()
	{
		::umask(_previous);
	}

	UmaskGuard(const UmaskGuard&) = delete;
	UmaskGuard& operator = (const UmaskGuard&) = delete;

private:
	mode_t _previous;
};


inline int permissions(const std::string& path)
	/// Returns the permission bits of the file for the owner, the group and others.
{
	struct stat st{};
	if (::stat(path.c_str(), &st) != 0) throw Poco::FileException(path);
	return static_cast<int>(st.st_mode & (S_IRWXU | S_IRWXG | S_IRWXO));
}


#endif // POCO_OS_FAMILY_UNIX


#endif // FilePermissions_INCLUDED
