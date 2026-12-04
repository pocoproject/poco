//
// SymbolicLink.h
//
// Library: Zip
// Package: Zip
// Module:  SymbolicLink
//
// Definition of the internal functions that read and create symbolic links.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Zip_SymbolicLink_INCLUDED
#define Zip_SymbolicLink_INCLUDED


#include "Poco/Zip/Zip.h"
#include "Poco/DateTime.h"
#include "Poco/Path.h"
#include <optional>
#include <string>
#include <utility>


#if defined(POCO_OS_FAMILY_UNIX) && POCO_OS != POCO_OS_VXWORKS
#define POCO_ZIP_HAVE_SYMBOLIC_LINKS 1
#endif


namespace Poco::Zip::Impl {


#if defined(POCO_ZIP_HAVE_SYMBOLIC_LINKS)
inline constexpr bool HAVE_SYMBOLIC_LINKS = true;
	/// True on the platforms where the Zip library reads and creates symbolic links.
	/// The other functions that use the file system are called only there.
#else
inline constexpr bool HAVE_SYMBOLIC_LINKS = false;
#endif


struct SymbolicLink
	/// The target of a symbolic link and the modification time of the link itself.
{
	std::string target;
	Poco::DateTime lastModifiedAt;
};


using FileId = std::pair<Poco::UInt64, Poco::UInt64>;
	/// Device and inode number of a file.


void checkSymbolicLinkTarget(const std::string& target, const std::string& linkName);
	/// Throws a ZipException if target is empty, contains a NUL character or is longer
	/// than ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE. linkName is used in the message.

[[nodiscard]] SymbolicLink readSymbolicLink(const Poco::Path& path);
	/// Returns the target of the symbolic link at path and the modification time of the link itself.
	/// A target longer than ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE is returned with one byte more.
	/// Throws an IOException if the link cannot be read.

void createSymbolicLink(const std::string& target, const Poco::Path& linkPath);
	/// Creates a symbolic link at linkPath that points to target, which is passed unchanged.
	/// Throws an IOException if the link cannot be created.

[[nodiscard]] std::optional<FileId> fileId(const Poco::Path& path);
	/// Returns the identity of the file at path, without following a symbolic link,
	/// or nothing if path does not exist. Throws an IOException for any other error.


} // namespace Poco::Zip::Impl


#endif // Zip_SymbolicLink_INCLUDED
