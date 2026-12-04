//
// SymbolicLink.cpp
//
// Library: Zip
// Package: Zip
// Module:  SymbolicLink
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SymbolicLink.h"
#include "Poco/Zip/ZipCommon.h"
#include "Poco/Zip/ZipException.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#if defined(POCO_ZIP_HAVE_SYMBOLIC_LINKS)
#include "Poco/Error.h"
#include "Poco/Timestamp.h"
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <cerrno>
#include <cstddef>
#endif


namespace Poco::Zip::Impl {


void checkSymbolicLinkTarget(const std::string& target, const std::string& linkName)
{
	if (target.empty())
		throw ZipException("Empty target of symbolic link " + linkName);
	if (target.find('\0') != std::string::npos)
		throw ZipException("NUL character in the target of symbolic link " + linkName);
	if (target.size() > ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE)
		throw ZipException("Target of symbolic link " + linkName + " longer than " + Poco::NumberFormatter::format(ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE) + " bytes");
}


#if defined(POCO_ZIP_HAVE_SYMBOLIC_LINKS)


namespace {


[[noreturn]] void throwError(int error, const std::string& what, const std::string& path)
	/// Throws an IOException for the POSIX error code error.
{
	throw Poco::IOException(what + path, Poco::Error::getMessage(error));
}


} // namespace


SymbolicLink readSymbolicLink(const Poco::Path& path)
{
	const std::string linkPath = path.toString();
	struct stat st{};
	if (::lstat(linkPath.c_str(), &st) != 0)
	{
		const int error = Poco::Error::last();
		throwError(error, "Cannot get the status of symbolic link ", linkPath);
	}
	// One byte more than the limit: readlink() truncates silently, so a longer target fills the buffer.
	char buffer[ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE + 1];
	const ssize_t length = ::readlink(linkPath.c_str(), buffer, sizeof(buffer));
	if (length < 0)
	{
		const int error = Poco::Error::last();
		throwError(error, "Cannot read symbolic link ", linkPath);
	}
	// Zip times have a resolution of two seconds, so st_mtime in seconds is sufficient.
	return {std::string(buffer, static_cast<std::size_t>(length)), Poco::DateTime(Poco::Timestamp::fromEpochTime(st.st_mtime))};
}


void createSymbolicLink(const std::string& target, const Poco::Path& linkPath)
{
	const std::string link = linkPath.toString();
	if (::symlink(target.c_str(), link.c_str()) != 0)
	{
		const int error = Poco::Error::last();
		throwError(error, "Cannot create symbolic link ", link);
	}
}


std::optional<FileId> fileId(const Poco::Path& path)
{
	const std::string file = path.toString();
	struct stat st{};
	if (::lstat(file.c_str(), &st) != 0)
	{
		const int error = Poco::Error::last();
		if (error == ENOENT)
			return std::nullopt;
		throwError(error, "Cannot get the status of ", file);
	}
	return FileId(static_cast<Poco::UInt64>(st.st_dev), static_cast<Poco::UInt64>(st.st_ino));
}


#else


SymbolicLink readSymbolicLink([[maybe_unused]] const Poco::Path& path)
{
	throw Poco::NotImplementedException("Symbolic links");
}


void createSymbolicLink([[maybe_unused]] const std::string& target, [[maybe_unused]] const Poco::Path& linkPath)
{
	throw Poco::NotImplementedException("Symbolic links");
}


std::optional<FileId> fileId([[maybe_unused]] const Poco::Path& path)
{
	throw Poco::NotImplementedException("Symbolic links");
}


#endif


} // namespace Poco::Zip::Impl
