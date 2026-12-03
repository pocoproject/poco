//
// Compress_POSIX.cpp
//
// Library: Zip
// Package: Zip
// Module:  Compress
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Zip/ZipCommon.h"
#include "Poco/Zip/ZipException.h"
#include "Poco/DateTime.h"
#include "Poco/Error.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Path.h"
#include "Poco/Timestamp.h"
#include <sys/stat.h>
#include <unistd.h>
#include <cstddef>
#include <string>


namespace Poco::Zip {


namespace {


struct SymbolicLink
{
	std::string target;
	Poco::DateTime lastModifiedAt;
};


SymbolicLink readSymbolicLink(const Poco::Path& path)
	/// Returns the target of the symbolic link at path and the modification time of the link itself.
{
	const std::string linkPath = path.toString();
	struct stat st{};
	if (::lstat(linkPath.c_str(), &st) != 0)
	{
		const int error = Poco::Error::last();
		throw Poco::IOException("Cannot get the status of symbolic link " + linkPath, Poco::Error::getMessage(error));
	}
	char buffer[ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE + 1];
	const ssize_t length = ::readlink(linkPath.c_str(), buffer, sizeof(buffer));
	if (length < 0)
	{
		const int error = Poco::Error::last();
		throw Poco::IOException("Cannot read symbolic link " + linkPath, Poco::Error::getMessage(error));
	}
	const auto targetSize = static_cast<std::size_t>(length);
	if (targetSize > ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE)
		throw ZipException("Target of symbolic link " + linkPath + " longer than " + Poco::NumberFormatter::format(ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE) + " bytes");
	// Zip times have a resolution of two seconds, so st_mtime in seconds is sufficient.
	return {std::string(buffer, targetSize), Poco::DateTime(Poco::Timestamp::fromEpochTime(st.st_mtime))};
}


} // namespace


} // namespace Poco::Zip
