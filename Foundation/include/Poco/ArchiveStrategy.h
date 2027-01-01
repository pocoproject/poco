//
// ArchiveStrategy.h
//
// Library: Foundation
// Package: Logging
// Module:  FileChannel
//
// Definition of the ArchiveStrategy class and subclasses.
//
// Copyright (c) 2004-2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_ArchiveStrategy_INCLUDED
#define Foundation_ArchiveStrategy_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/LogFile.h"
#include "Poco/File.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Mutex.h"
#include "Poco/Condition.h"
#include "Poco/Timestamp.h"
#include <atomic>
#include <functional>
#include <optional>


namespace Poco {


class ArchiveCompressor;


class Foundation_API ArchiveStrategy
	/// The ArchiveStrategy is used by FileChannel
	/// to rename a rotated log file for archiving.
	///
	/// Archived files can be automatically compressed,
	/// using the gzip file format.
{
public:
	using PurgeCallback = std::function<void()>;

	ArchiveStrategy();
	ArchiveStrategy(const ArchiveStrategy&) = delete;
	ArchiveStrategy& operator = (const ArchiveStrategy&) = delete;
	virtual ~ArchiveStrategy();

	[[nodiscard]] virtual LogFile* open(LogFile* pFile) = 0;
		/// Open a new log file and return it.

	[[nodiscard]] virtual LogFile* archive(LogFile* pFile) = 0;
		/// Renames the given log file for archiving
		/// and creates and returns a new log file.
		/// The given LogFile object is deleted.

	void close();

	void compress(bool flag = true);
		/// Enables or disables compression of archived files.

	void setPurgeCallback(PurgeCallback callback);
		/// Sets a callback to be invoked after compression completes.
		/// Used by FileChannel to trigger purging at the right time.

protected:
	void moveFile(const std::string& oldName, const std::string& newName);
	[[nodiscard]] bool exists(const std::string& name);

	void limitModificationTimes(const std::string& path);
		/// If the clock has gone back, moves the modification times of all
		/// archives of path back by the same amount, so that none is later
		/// than the log file. Skips symbolic links and ignores errors.
		/// The caller holds _rotateMutex.

	Poco::FastMutex _rotateMutex;

	// Log rotation must wait until all of the compression tasks complete
	int _compressingCount = 0;
	Poco::Condition _compressingComplete;

private:
	friend class ArchiveCompressor;

	void compressFile(const std::string& path);

	std::atomic<bool> _compress;
	std::atomic<ArchiveCompressor*> _pCompressor;
	std::optional<Timestamp> _lastLogTime;

protected:
	PurgeCallback _purgeCallback;
};


class Foundation_API ArchiveByNumberStrategy: public ArchiveStrategy
	/// A monotonic increasing number is appended to the
	/// log file name. The most recent archived file
	/// always has the number zero.
	///
	/// After the clock goes back, the modification times of the
	/// archives are moved back to keep the order of archiving.
{
public:
	ArchiveByNumberStrategy();
	~ArchiveByNumberStrategy() override;

	[[nodiscard]] LogFile* open(LogFile *pFile) override;
	[[nodiscard]] LogFile* archive(LogFile *pFile) override;
};


template <class DT>
class ArchiveByTimestampStrategy: public ArchiveStrategy
	/// A timestamp (YYYYMMDDhhmmssiii) is appended to archived
	/// log files.
	///
	/// After the clock goes back, the modification times of the
	/// archives are moved back to keep the order of archiving.
{
public:
	ArchiveByTimestampStrategy() = default;

	~ArchiveByTimestampStrategy() override = default;

	[[nodiscard]] LogFile* open(LogFile* pFile) override
	{
		return pFile;
	}

	[[nodiscard]] LogFile* archive(LogFile* pFile) override
	/// Archives the file by appending the current timestamp to the
	/// file name. If an archive of that name exists, a monotonic
	/// increasing number is first appended to the name of that archive.
	{
		FastMutex::ScopedLock l(_rotateMutex);

		while (_compressingCount > 0)
			_compressingComplete.wait(_rotateMutex, 1000);

		std::string path = pFile->path();
		delete pFile;
		limitModificationTimes(path);
		std::string archPath = path;
		archPath.append(".");
		DateTimeFormatter::append(archPath, DT().timestamp(), "%Y%m%d%H%M%S%i");

		if (exists(archPath)) archiveByNumber(archPath);
		moveFile(path, archPath);

		// If no compression was started, invoke purge callback now.
		// Otherwise, it will be invoked when compression completes.
		if (_compressingCount == 0 && _purgeCallback != nullptr)
			_purgeCallback();

		return new LogFile(path);
	}

private:
	void archiveByNumber(const std::string& basePath)
		/// Appends a monotonic increasing number to the name of
		/// the archive at basePath, so that basePath is free. The
		/// most recent of the numbered archives always has the
		/// number zero.
	{
		int n = -1;
		std::string path;
		do
		{
			path = basePath;
			path.append(".");
			NumberFormatter::append(path, ++n);
		}
		while (exists(path));

		while (n >= 0)
		{
			std::string oldPath = basePath;
			if (n > 0)
			{
				oldPath.append(".");
				NumberFormatter::append(oldPath, n - 1);
			}
			std::string newPath = basePath;
			newPath.append(".");
			NumberFormatter::append(newPath, n);
			moveFile(oldPath, newPath);
			--n;
		}
	}
};


} // namespace Poco


#endif // Foundation_ArchiveStrategy_INCLUDED
