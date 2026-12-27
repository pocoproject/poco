//
// File_UNIX.cpp
//
// Library: Foundation
// Package: Filesystem
// Module:  File
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/File_UNIX.h"
#include "Poco/Buffer.h"
#include "Poco/Exception.h"
#include "Poco/Error.h"
#include "Poco/Path.h"
#include "Poco/Environment.h"
#include "Poco/StringTokenizer.h"
#include <algorithm>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/time.h>
#if defined(POCO_OS_FAMILY_BSD)
#include <sys/param.h>
#include <sys/mount.h>
#if POCO_OS == POCO_OS_NET_BSD
#include <sys/statvfs.h>
#endif
#elif (POCO_OS == POCO_OS_SOLARIS) || (POCO_OS == POCO_OS_QNX)
#include <sys/statvfs.h>
#else
#include <sys/statfs.h>
#endif
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>
#include <stdio.h>
#include <utime.h>
#include <cstring>
#include <vector>
#if POCO_OS == POCO_OS_MAC_OS_X
#include <membership.h>
#endif

// statvfs() counts blocks in units of f_frsize.
#if (POCO_OS == POCO_OS_SOLARIS) || (POCO_OS == POCO_OS_QNX) || (POCO_OS == POCO_OS_NET_BSD)
#define STATFSFN ::statvfs
#define STATFSSTRUCT statvfs
#define STATFSBLOCKSIZE f_frsize
#else
#define STATFSFN ::statfs
#define STATFSSTRUCT statfs
#define STATFSBLOCKSIZE f_bsize
#endif


namespace Poco {


FileImpl::FileImpl() = default;


FileImpl::FileImpl(const std::string& path): _path(path)
{
	std::string::size_type n = _path.size();
	if (n > 1 && _path[n - 1] == '/')
		_path.resize(n - 1);
}


FileImpl::~FileImpl() = default;


void FileImpl::swapImpl(FileImpl& file)
{
	std::swap(_path, file._path);
}


void FileImpl::setPathImpl(const std::string& path)
{
	_path = path;
	std::string::size_type n = _path.size();
	if (n > 1 && _path[n - 1] == '/')
		_path.resize(n - 1);
}


std::string FileImpl::getExecutablePathImpl() const
{
	if (_path.empty()) return {};

	if (_path.find('/') != std::string::npos)
	{
		Path p(_path);
		p.makeAbsolute();
		std::string absPath = p.toString();
		return canExecuteImpl(absPath) ? absPath : std::string();
	}

	// Bare name — search CWD then PATH, requiring regular executable file.
	// Cannot use findInPath() here because it returns the first existing
	// entry (including directories) with no way to continue searching.
	{
		Path curPath(Path::current());
		curPath.append(_path);
		curPath.makeAbsolute();
		std::string absPath = curPath.toString();
		if (canExecuteImpl(absPath))
			return absPath;
	}

	for (const auto& dir : getPathDirectories())
	{
		try
		{
			Path candidate(dir);
			candidate.append(_path);
			candidate.makeAbsolute();
			std::string absPath = candidate.toString();
			if (canExecuteImpl(absPath))
				return absPath;
		}
		catch (const Poco::PathSyntaxException&) {}
	}
	return {};
}


bool FileImpl::existsImpl() const
{
	poco_assert (!_path.empty());

	struct stat st;
	return ::stat(_path.c_str(), &st) == 0;
}


namespace
{
	bool isGroupMember(gid_t gid)
		/// Returns true if the effective user belongs to gid, counting supplementary
		/// groups. Mirrors the kernel's access(2) order: the process credential list
		/// is consulted first, a directory-service resolver (where one exists) only
		/// on a miss.
	{
		if (gid == ::getegid()) return true;

		// A permission query must not disturb the caller's errno.
		const int savedErrno = errno;
		bool member = false;

		constexpr int INLINE_GROUPS = 64;
		gid_t inlineGroups[INLINE_GROUPS];

		// getgroups() reports a group set that grew between the sizing call and the
		// fetch as EINVAL. Retry once; losing the race twice means the set is
		// churning and the query gives up, treating the gid as not held.
		for (int attempt = 0; attempt < 2; ++attempt)
		{
			const int count = ::getgroups(0, nullptr);
			if (count <= 0) break;

			gid_t* groups = inlineGroups;
			std::vector<gid_t> heapGroups;
			if (count > INLINE_GROUPS)
			{
				heapGroups.resize(count);
				groups = heapGroups.data();
			}

			const int actualCount = ::getgroups(count, groups);
			if (actualCount >= 0)
			{
				member = std::find(groups, groups + actualCount, gid) != groups + actualCount;
				break;
			}
			if (errno != EINVAL) break;
		}

#if POCO_OS == POCO_OS_MAC_OS_X
		// The credential list getgroups() returns is capped at NGROUPS_MAX (16) on
		// Darwin and omits nested directory-service memberships, so a miss there is
		// not final. Ask the membership resolver, as the kernel itself does after a
		// credential miss.
		if (!member)
		{
			uuid_t userUuid;
			uuid_t groupUuid;
			int isMember = 0;
			if (::mbr_uid_to_uuid(::geteuid(), userUuid) == 0
				&& ::mbr_gid_to_uuid(gid, groupUuid) == 0
				&& ::mbr_check_membership(userUuid, groupUuid, &isMember) == 0)
			{
				member = isMember != 0;
			}
		}
#endif

		errno = savedErrno;
		return member;
	}


	bool accessAllowed(const struct stat& st, mode_t usrBit, mode_t grpBit, mode_t othBit)
		/// Applies the mode bits the way the kernel does for a non-root caller:
		/// exactly one of the owner, group and other classes answers, with the group
		/// class selected by membership in the file's group. The membership query is
		/// skipped when it cannot change the outcome.
	{
		if (st.st_uid == ::geteuid())
			return (st.st_mode & usrBit) != 0;
		else if (((st.st_mode & grpBit) != 0) == ((st.st_mode & othBit) != 0))
			return (st.st_mode & othBit) != 0;
		else if (isGroupMember(st.st_gid))
			return (st.st_mode & grpBit) != 0;
		else
			return (st.st_mode & othBit) != 0;
	}
}


bool FileImpl::canReadImpl() const
{
	poco_assert (!_path.empty());

	struct stat st;
	if (::stat(_path.c_str(), &st) == 0)
	{
		if (::geteuid() == 0)
			return true;
		return accessAllowed(st, S_IRUSR, S_IRGRP, S_IROTH);
	}
	else if (const auto err = errno; err == ENOENT)
		return false;
	else
		handleLastErrorImpl(err, _path);
	return false;
}


bool FileImpl::canWriteImpl() const
{
	poco_assert (!_path.empty());

	struct stat st;
	if (::stat(_path.c_str(), &st) == 0)
	{
		if (::geteuid() == 0)
			return true;
		return accessAllowed(st, S_IWUSR, S_IWGRP, S_IWOTH);
	}
	else if (const auto err = errno; err == ENOENT)
		return false;
	else
		handleLastErrorImpl(err, _path);
	return false;
}


bool FileImpl::canExecuteImpl(const std::string& absolutePath) const
{
	poco_assert (!absolutePath.empty());

	struct stat st;
	if (::stat(absolutePath.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
		return false;

	if (::geteuid() == 0)
		return (st.st_mode & (S_IXUSR | S_IXGRP | S_IXOTH)) != 0;
	return accessAllowed(st, S_IXUSR, S_IXGRP, S_IXOTH);
}


bool FileImpl::isFileImpl() const
{
	poco_assert (!_path.empty());

	struct stat st;
	if (::stat(_path.c_str(), &st) == 0)
		return S_ISREG(st.st_mode);
	else if (const auto err = errno; err == ENOENT)
		return false;
	else
		handleLastErrorImpl(err, _path);
	return false;
}


bool FileImpl::isDirectoryImpl() const
{
	poco_assert (!_path.empty());

	struct stat st;
	if (::stat(_path.c_str(), &st) == 0)
		return S_ISDIR(st.st_mode);
	else if (const auto err = errno; err == ENOENT)
		return false;
	else
		handleLastErrorImpl(err, _path);
	return false;
}


bool FileImpl::isLinkImpl() const
{
	poco_assert (!_path.empty());

	struct stat st;
	if (::lstat(_path.c_str(), &st) == 0)
		return S_ISLNK(st.st_mode);
	else if (const auto err = errno; err == ENOENT)
		return false;
	else
		handleLastErrorImpl(err, _path);
	return false;
}


bool FileImpl::isDeviceImpl() const
{
	poco_assert (!_path.empty());

	struct stat st;
	if (::stat(_path.c_str(), &st) == 0)
		return S_ISCHR(st.st_mode) || S_ISBLK(st.st_mode);
	else if (const auto err = errno; err == ENOENT)
		return false;
	else
		handleLastErrorImpl(err, _path);
	return false;
}


bool FileImpl::isHiddenImpl() const
{
	poco_assert (!_path.empty());
	Path p(_path);
	p.makeFile();

	return p.getFileName()[0] == '.';
}


Timestamp FileImpl::createdImpl() const
{
	poco_assert (!_path.empty());

	using TV = Timestamp::TimeVal;

	// Nanosecond to timestamp resolution factor
	static constexpr TV nsk = 1'000'000'000ll / Timestamp::resolution();

	struct stat st;
	if (::stat(_path.c_str(), &st) == 0)
	{
#if defined(__FreeBSD__) || (defined(__APPLE__) && defined(_DARWIN_FEATURE_64_BIT_INODE))
		const TV tv = static_cast<TV>(st.st_birthtimespec.tv_sec) * Timestamp::resolution() + st.st_birthtimespec.tv_nsec/nsk;
		return Timestamp(tv);
#elif POCO_OS == POCO_OS_LINUX
		const TV tv = static_cast<TV>(st.st_ctim.tv_sec) * Timestamp::resolution() + st.st_ctim.tv_nsec/nsk;
		return Timestamp(tv);
#else
		return Timestamp::fromEpochTime(st.st_ctime);
#endif
	}
	else
		handleLastErrorImpl(_path);
	return Timestamp(0);
}


Timestamp FileImpl::getLastModifiedImpl() const
{
	poco_assert (!_path.empty());

	using TV = Timestamp::TimeVal;

	// Nanosecond to timestamp resolution factor
	static constexpr TV nsk = 1'000'000'000ll / Timestamp::resolution();

	struct stat st;
	if (::stat(_path.c_str(), &st) == 0)
	{
#if defined(__FreeBSD__) || (defined(__APPLE__) && defined(_DARWIN_FEATURE_64_BIT_INODE))
		const TV tv = static_cast<TV>(st.st_mtimespec.tv_sec) * Timestamp::resolution() + st.st_mtimespec.tv_nsec/nsk;
		return Timestamp(tv);
#elif POCO_OS == POCO_OS_LINUX
		const TV tv = static_cast<TV>(st.st_mtim.tv_sec) * Timestamp::resolution() + st.st_mtim.tv_nsec/nsk;
		return Timestamp(tv);
#else
		return Timestamp::fromEpochTime(st.st_mtime);
#endif
	}
	else
		handleLastErrorImpl(_path);
	return Timestamp(0);
}


void FileImpl::setLastModifiedImpl(const Timestamp& ts)
{
	poco_assert (!_path.empty());

	const ::time_t s = ts.epochTime();
	const ::suseconds_t us = ts.epochMicroseconds() % 1'000'000;
	const ::timeval times[2] = { {s, us}, {s, us} };

	if (::utimes(_path.c_str(), times) != 0)
		handleLastErrorImpl(_path);
}


FileImpl::FileSizeImpl FileImpl::getSizeImpl() const
{
	poco_assert (!_path.empty());

	struct stat st;
	if (::stat(_path.c_str(), &st) == 0)
		return st.st_size;
	else
		handleLastErrorImpl(_path);
	return 0;
}


void FileImpl::setSizeImpl(FileSizeImpl size)
{
	poco_assert (!_path.empty());

	if (::truncate(_path.c_str(), size) != 0)
		handleLastErrorImpl(_path);
}


void FileImpl::setWriteableImpl(bool flag)
{
	poco_assert (!_path.empty());

	struct stat st;
	if (::stat(_path.c_str(), &st) != 0)
		handleLastErrorImpl(_path);
	mode_t mode;
	if (flag)
	{
		mode = st.st_mode | S_IWUSR;
	}
	else
	{
		mode_t wmask = S_IWUSR | S_IWGRP | S_IWOTH;
		mode = st.st_mode & ~wmask;
	}
	if (::chmod(_path.c_str(), mode) != 0)
		handleLastErrorImpl(_path);
}


void FileImpl::setExecutableImpl(bool flag)
{
	poco_assert (!_path.empty());

	struct stat st;
	if (::stat(_path.c_str(), &st) != 0)
		handleLastErrorImpl(_path);
	mode_t mode;
	if (flag)
	{
		mode = st.st_mode | S_IXUSR;
		if (st.st_mode & S_IRGRP)
			mode |= S_IXGRP;
		if (st.st_mode & S_IROTH)
			mode |= S_IXOTH;
	}
	else
	{
		mode_t wmask = S_IXUSR | S_IXGRP | S_IXOTH;
		mode = st.st_mode & ~wmask;
	}
	if (::chmod(_path.c_str(), mode) != 0)
		handleLastErrorImpl(_path);
}


void FileImpl::copyToImpl(const std::string& path, int options) const
{
	poco_assert (!_path.empty());

	int sd = ::open(_path.c_str(), O_RDONLY);
	if (sd == -1) handleLastErrorImpl(_path);

	struct stat st;
	if (::fstat(sd, &st) != 0)
	{
		int err = errno;
		::close(sd);
		handleLastErrorImpl(err, _path);
	}
	const long blockSize = st.st_blksize;
	int dd;
	if (options & OPT_FAIL_ON_OVERWRITE_IMPL) {
		dd = ::open(path.c_str(), O_CREAT | O_TRUNC | O_EXCL | O_WRONLY, st.st_mode);
	} else {
		dd = ::open(path.c_str(), O_CREAT | O_TRUNC | O_WRONLY, st.st_mode);
	}
	if (dd == -1)
	{
		int err = errno;
		::close(sd);
		handleLastErrorImpl(err, path);
	}
	Buffer<char> buffer(blockSize);
	try
	{
		int n;
		while ((n = ::read(sd, buffer.begin(), blockSize)) > 0)
		{
			if (::write(dd, buffer.begin(), n) != n)
				handleLastErrorImpl(path);
		}
		if (n < 0)
		{
			handleLastErrorImpl(_path);
		}
	}
	catch (...)
	{
		::close(sd);
		::close(dd);
		throw;
	}
	::close(sd);
	if (::fsync(dd) != 0)
	{
		int err = errno;
		::close(dd);
		handleLastErrorImpl(err, path);
	}
	if (::close(dd) != 0)
	{
		handleLastErrorImpl(path);
	}
}


void FileImpl::renameToImpl(const std::string& path, int options)
{
	poco_assert (!_path.empty());

	struct stat st;

	if (::stat(path.c_str(), &st) == 0 && (options & OPT_FAIL_ON_OVERWRITE_IMPL))
		throw FileExistsException(path, EEXIST);

	if (::rename(_path.c_str(), path.c_str()) != 0)
		handleLastErrorImpl(_path);
}


void FileImpl::linkToImpl(const std::string& path, int type) const
{
	poco_assert (!_path.empty());

	if (type == 0)
	{
		if (::link(_path.c_str(), path.c_str()) != 0)
			handleLastErrorImpl(_path);
	}
	else
	{
		if (::symlink(_path.c_str(), path.c_str()) != 0)
			handleLastErrorImpl(_path);
	}
}


void FileImpl::removeImpl()
{
	poco_assert (!_path.empty());

	int rc;
	if (!isLinkImpl() && isDirectoryImpl())
		rc = ::rmdir(_path.c_str());
	else
		rc = ::unlink(_path.c_str());
	if (rc) handleLastErrorImpl(_path);
}


bool FileImpl::createFileImpl(bool createDirectories, bool ownerOnly)
{
	poco_assert (!_path.empty());

	if(createDirectories) {
		Path p(_path);
		p.makeDirectory();
	}

	const mode_t mode = ownerOnly ? (S_IRUSR | S_IWUSR) : (S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH);
	int n = ::open(_path.c_str(), O_WRONLY | O_CREAT | O_EXCL, mode);
	if (n != -1)
	{
		::close(n);
		return true;
	}
	if (n == -1 && errno == EEXIST)
		return false;
	else
		handleLastErrorImpl(_path);
	return false;
}


bool FileImpl::createDirectoryImpl()
{
	poco_assert (!_path.empty());

	if (existsImpl() && isDirectoryImpl())
		return false;
	if (::mkdir(_path.c_str(), S_IRWXU | S_IRWXG | S_IRWXO) != 0)
	{
		// Saved before existsImpl() and isDirectoryImpl() run stat(), which may change errno.
		const int err = errno;
		// Another thread or process may have created the directory since the check above.
		if (err == EEXIST && existsImpl() && isDirectoryImpl())
			return false;
		handleLastErrorImpl(err, _path);
	}
	return true;
}


FileImpl::FileSizeImpl FileImpl::totalSpaceImpl() const
{
	poco_assert(!_path.empty());

	struct STATFSSTRUCT stats;
	if (STATFSFN(const_cast<char*>(_path.c_str()), &stats) != 0)
		handleLastErrorImpl(_path);

	return static_cast<FileSizeImpl>(stats.f_blocks) * static_cast<FileSizeImpl>(stats.STATFSBLOCKSIZE);
}


FileImpl::FileSizeImpl FileImpl::usableSpaceImpl() const
{
	poco_assert(!_path.empty());

	struct STATFSSTRUCT stats;
	if (STATFSFN(const_cast<char*>(_path.c_str()), &stats) != 0)
		handleLastErrorImpl(_path);

	return static_cast<FileSizeImpl>(stats.f_bavail) * static_cast<FileSizeImpl>(stats.STATFSBLOCKSIZE);
}


FileImpl::FileSizeImpl FileImpl::freeSpaceImpl() const
{
	poco_assert(!_path.empty());

	struct STATFSSTRUCT stats;
	if (STATFSFN(const_cast<char*>(_path.c_str()), &stats) != 0)
		handleLastErrorImpl(_path);

	return static_cast<FileSizeImpl>(stats.f_bfree) * static_cast<FileSizeImpl>(stats.STATFSBLOCKSIZE);
}


void FileImpl::handleLastErrorImpl(int err, const std::string& path)
{
	switch (err)
	{
	case EIO:
		throw IOException(path, err);
	case EPERM:
		throw FileAccessDeniedException("insufficient permissions", path, err);
	case EACCES:
		throw FileAccessDeniedException(path, err);
	case ENOENT:
		throw FileNotFoundException(path, err);
	case ENOTDIR:
		throw OpenFileException("not a directory", path, err);
	case EISDIR:
		throw OpenFileException("not a file", path, err);
	case EROFS:
		throw FileReadOnlyException(path, err);
	case EEXIST:
		throw FileExistsException(path, err);
	case ENOSPC:
		throw FileException("no space left on device", path, err);
	case EDQUOT:
		throw FileException("disk quota exceeded", path, err);
#if !defined(_AIX)
	case ENOTEMPTY:
		throw DirectoryNotEmptyException(path, err);
#endif
	case ENAMETOOLONG:
		throw PathSyntaxException(path, err);
	case ENFILE:
	case EMFILE:
		throw FileException("too many open files", path, err);
	default:
		throw FileException(Error::getMessage(err), path, err);
	}
}


void FileImpl::handleLastErrorImpl(const std::string& path)
{
	handleLastErrorImpl(errno, path);
}


} // namespace Poco
