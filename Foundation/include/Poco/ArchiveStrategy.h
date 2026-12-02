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
#include <atomic>
#include <functional>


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
	virtual ~ArchiveStrategy();

	virtual LogFile* open(LogFile* pFile) = 0;
		/// Open a new log file and return it.

	// OOKLA MODIFICATION: archive() must delete pFile even if it throws, since FileChannel relies on it.
	virtual LogFile* archive(LogFile* pFile) = 0;
		/// Renames the given log file for archiving
		/// and creates and returns a new log file.
		/// The given LogFile object is deleted, even if an exception is thrown.

	void close();

	void compress(bool flag = true);
		/// Enables or disables compression of archived files.

	void setPurgeCallback(PurgeCallback callback);
		/// Sets a callback to be invoked after compression completes.
		/// Used by FileChannel to trigger purging at the right time.

protected:
	void moveFile(const std::string& oldName, const std::string& newName);
	bool exists(const std::string& name);

	Poco::FastMutex _rotateMutex;

	// Log rotation must wait until all of the compression tasks complete
	int _compressingCount;
	Poco::Condition _compressingComplete;

private:

	friend class ArchiveCompressor;

	ArchiveStrategy(const ArchiveStrategy&);
	ArchiveStrategy& operator = (const ArchiveStrategy&);

	void compressFile(const std::string& path);

	std::atomic<bool> _compress;
	std::atomic<ArchiveCompressor*> _pCompressor;

protected:
	PurgeCallback _purgeCallback;
};


class Foundation_API ArchiveByNumberStrategy: public ArchiveStrategy
	/// A monotonic increasing number is appended to the
	/// log file name. The most recent archived file
	/// always has the number zero.
{
public:
	ArchiveByNumberStrategy();
	~ArchiveByNumberStrategy() override;

	LogFile *open(LogFile *pFile) override;
	LogFile *archive(LogFile *pFile) override;
};


template <class DT>
class ArchiveByTimestampStrategy: public ArchiveStrategy
	/// A timestamp (YYYYMMDDhhmmssiii) is appended to archived
	/// log files.
{
public:
	ArchiveByTimestampStrategy() = default;

	~ArchiveByTimestampStrategy() override = default;

	LogFile* open(LogFile* pFile) override
	{
		return pFile;
	}

	LogFile *archive(LogFile* pFile) override
	/// Archives the file by appending the current timestamp to the
	/// file name. If the new file name exists, additionally a monotonic
	/// increasing number is appended to the log file name.
	{
		// OOKLA MODIFICATION
		// Delete the log file before anything that can throw, so it is always deleted as documented.
		std::string path = pFile->path();
		delete pFile;
		// END MODIFICATION

		FastMutex::ScopedLock l(_rotateMutex);

		// OOKLA MODIFICATION
		// tryWait() returns on timeout instead of throwing, so keep checking until all compressions finish.
		while (_compressingCount > 0)
			_compressingComplete.tryWait(_rotateMutex, 1000);
		// END MODIFICATION

		std::string archPath = path;
		archPath.append(".");
		DateTimeFormatter::append(archPath, DT().timestamp(), "%Y%m%d%H%M%S%i");

		if (exists(archPath)) archiveByNumber(archPath);
		else moveFile(path, archPath);

		// If no compression was started, invoke purge callback now.
		// Otherwise, it will be invoked when compression completes.
		if (_compressingCount == 0 && _purgeCallback)
			_purgeCallback();

		return new LogFile(path);
	}

private:
	void archiveByNumber(const std::string& basePath)
		/// A monotonic increasing number is appended to the
		/// log file name. The most recent archived file
		/// always has the number zero.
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
