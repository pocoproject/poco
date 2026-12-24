//
// FileChannel.cpp
//
// Library: Foundation
// Package: Logging
// Module:  FileChannel
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/FileChannel.h"
#include "Poco/ArchiveStrategy.h"
#include "Poco/RotateStrategy.h"
#include "Poco/PurgeStrategy.h"
#include "Poco/Message.h"
#include "Poco/NumberParser.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTime.h"
#include "Poco/LocalDateTime.h"
#include "Poco/String.h"
#include "Poco/Exception.h"
#include "Poco/Ascii.h"
#include <limits>
#include <memory>


namespace Poco {


const std::string FileChannel::PROP_PATH         = "path";
const std::string FileChannel::PROP_ROTATION     = "rotation";
const std::string FileChannel::PROP_ARCHIVE      = "archive";
const std::string FileChannel::PROP_TIMES        = "times";
const std::string FileChannel::PROP_COMPRESS     = "compress";
const std::string FileChannel::PROP_PURGEAGE     = "purgeAge";
const std::string FileChannel::PROP_PURGECOUNT   = "purgeCount";
const std::string FileChannel::PROP_FLUSH        = "flush";
const std::string FileChannel::PROP_ROTATEONOPEN = "rotateOnOpen";

FileChannel::FileChannel():
	_times("utc"),
	_compress(false),
	_flush(false),
	_rotateOnOpen(false),
	_pFile(nullptr),
	_pRotateStrategy(new NullRotateStrategy()),
	_pArchiveStrategy(new ArchiveByNumberStrategy),
	_pPurgeStrategy(std::make_shared<NullPurgeStrategy>())
{
	_pArchiveStrategy->setPurgeCallback([this]() { purge(); });
}


FileChannel::FileChannel(const std::string& path):
	_path(path),
	_times("utc"),
	_compress(false),
	_flush(false),
	_rotateOnOpen(false),
	_pFile(nullptr),
	_pRotateStrategy(new NullRotateStrategy()),
	_pArchiveStrategy(new ArchiveByNumberStrategy),
	_pPurgeStrategy(std::make_shared<NullPurgeStrategy>())
{
	_pArchiveStrategy->setPurgeCallback([this]() { purge(); });
}


FileChannel::~FileChannel()
{
	try
	{
		close();
		delete _pRotateStrategy;
		delete _pArchiveStrategy;
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void FileChannel::open()
{
	FastMutex::ScopedLock lock(_mutex);
	unsafeOpen();
}


void FileChannel::unsafeOpen()
{
	if (!_pFile)
	{
		_pFile = new LogFile(_path);
		if (_rotateOnOpen && _pFile.load()->size() > 0)
		{
			try
			{
				_pFile = _pArchiveStrategy->archive(_pFile);
			}
			catch (...)
			{
				_pFile = new LogFile(_path);
			}
		}

		_pFile = _pArchiveStrategy->open(_pFile);
	}
}


void FileChannel::close()
{
	FastMutex::ScopedLock lock(_mutex);

	if (_pFile != nullptr)
		_pArchiveStrategy->close();

	delete _pFile.exchange(nullptr);
}


void FileChannel::log(const Message& msg)
{
	// A channel that is not open is opened by open(), which a subclass
	// may have overridden.
	if (!_pFile) open();

	FastMutex::ScopedLock lock(_mutex);

	// The channel may have been closed again since.
	unsafeOpen();

	if (_pRotateStrategy->mustRotate(_pFile))
	{
		try
		{
			_pFile = _pArchiveStrategy->archive(_pFile);
		}
		catch (...)
		{
			_pFile = new LogFile(_path);
		}
		// we must call mustRotate() again to give the
		// RotateByIntervalStrategy a chance to write its timestamp
		// to the new file.
		(void) _pRotateStrategy->mustRotate(_pFile);
	}
	_pFile.load()->write(msg.getText(), _flush);
}


void FileChannel::setProperty(const std::string& name, const std::string& value)
{
	FastMutex::ScopedLock lock(_mutex);

	if (name == PROP_TIMES)
	{
		_times = value;

		if (!_rotation.empty())
			setRotation(_rotation);

		if (!_archive.empty())
			setArchive(_archive);
	}
	else if (name == PROP_PATH)
	{
		FastMutex::ScopedLock purgeLock(_purgeMutex);
		_path = value;
	}
	else if (name == PROP_ROTATION)
		setRotation(value);
	else if (name == PROP_ARCHIVE)
		setArchive(value);
	else if (name == PROP_COMPRESS)
		setCompress(value);
	else if (name == PROP_PURGEAGE)
		setPurgeAge(value);
	else if (name == PROP_PURGECOUNT)
		setPurgeCount(value);
	else if (name == PROP_FLUSH)
		setFlush(value);
	else if (name == PROP_ROTATEONOPEN)
		setRotateOnOpen(value);
	else
		Channel::setProperty(name, value);
}


std::string FileChannel::getProperty(const std::string& name) const
{
	FastMutex::ScopedLock lock(_mutex);

	if (name == PROP_TIMES)
		return _times;
	else if (name == PROP_PATH)
		return _path;
	else if (name == PROP_ROTATION)
		return _rotation;
	else if (name == PROP_ARCHIVE)
		return _archive;
	else if (name == PROP_COMPRESS)
		return std::string(_compress ? "true" : "false");
	else if (name == PROP_PURGEAGE)
		return _purgeAge;
	else if (name == PROP_PURGECOUNT)
		return _purgeCount;
	else if (name == PROP_FLUSH)
		return std::string(_flush ? "true" : "false");
	else if (name == PROP_ROTATEONOPEN)
		return std::string(_rotateOnOpen ? "true" : "false");
	else
		return Channel::getProperty(name);
}


Timestamp FileChannel::creationDate() const
{
	FastMutex::ScopedLock lock(_mutex);

	const LogFile* pFile = _pFile;
	if (pFile)
		return pFile->creationDate();
	else
		return Timestamp(0);
}


UInt64 FileChannel::size() const
{
	FastMutex::ScopedLock lock(_mutex);

	const LogFile* pFile = _pFile;
	if (pFile)
		return pFile->size();
	else
		return 0;
}


std::string FileChannel::path() const
{
	FastMutex::ScopedLock lock(_mutex);
	return _path;
}


namespace
{
	[[nodiscard]] Int64 scaled(Int64 n, Int64 factor, const std::string& rotation)
	{
		if (n > std::numeric_limits<Int64>::max()/factor)
			throw InvalidArgumentException("rotation", rotation);
		return n*factor;
	}
}


RotateStrategy* FileChannel::createRotationStrategy(const std::string& rotation, const std::string& times) const
{
	std::string::const_iterator it  = rotation.begin();
	std::string::const_iterator end = rotation.end();
	Poco::Int64 n = 0;
	while (it != end && Ascii::isSpace(*it)) ++it;
	std::string digits;
	while (it != end && Ascii::isDigit(*it)) digits += *it++;
	if (!digits.empty() && !NumberParser::tryParse64(digits, n))
		throw InvalidArgumentException("rotation", rotation);
	while (it != end && Ascii::isSpace(*it)) ++it;
	std::string unit;
	while (it != end && Ascii::isAlpha(*it)) unit += *it++;

	RotateStrategy* pStrategy = nullptr;
	if ((rotation.find(',') != std::string::npos) || (rotation.find(':') != std::string::npos))
	{
		if (times == "utc")
			pStrategy = new RotateAtTimeStrategy<DateTime>(rotation);
		else if (times == "local")
			pStrategy = new RotateAtTimeStrategy<LocalDateTime>(rotation);
		else
			throw PropertyNotSupportedException("times", times);
	}
	else if (unit == "daily")
		pStrategy = new RotateByIntervalStrategy(Timespan(1*Timespan::DAYS));
	else if (unit == "weekly")
		pStrategy = new RotateByIntervalStrategy(Timespan(7*Timespan::DAYS));
	else if (unit == "monthly")
		pStrategy = new RotateByIntervalStrategy(Timespan(30*Timespan::DAYS));
	else if (unit == "seconds") // for testing only
		pStrategy = new RotateByIntervalStrategy(Timespan(scaled(n, Timespan::SECONDS, rotation)));
	else if (unit == "minutes")
		pStrategy = new RotateByIntervalStrategy(Timespan(scaled(n, Timespan::MINUTES, rotation)));
	else if (unit == "hours")
		pStrategy = new RotateByIntervalStrategy(Timespan(scaled(n, Timespan::HOURS, rotation)));
	else if (unit == "days")
		pStrategy = new RotateByIntervalStrategy(Timespan(scaled(n, Timespan::DAYS, rotation)));
	else if (unit == "weeks")
		pStrategy = new RotateByIntervalStrategy(Timespan(scaled(n, 7*Timespan::DAYS, rotation)));
	else if (unit == "months")
		pStrategy = new RotateByIntervalStrategy(Timespan(scaled(n, 30*Timespan::DAYS, rotation)));
	else if (unit == "K")
		pStrategy = new RotateBySizeStrategy(scaled(n, 1024, rotation));
	else if (unit == "M")
		pStrategy = new RotateBySizeStrategy(scaled(n, 1024*1024, rotation));
	else if (unit == "G")
		pStrategy = new RotateBySizeStrategy(scaled(n, static_cast<Int64>(1024)*1024*1024, rotation));
	else if (unit.empty())
		pStrategy = new RotateBySizeStrategy(n);
	else if (unit == "never")
		pStrategy = new NullRotateStrategy();
	else
		throw InvalidArgumentException("rotation", rotation);

	return pStrategy;
}


void FileChannel::setRotationStrategy(RotateStrategy* strategy)
{
	poco_check_ptr(strategy);

	// The strategy that is replaced is deleted when the mutex is free again.
	std::unique_ptr<RotateStrategy> pReplaced;
	{
		FastMutex::ScopedLock lock(_mutex);
		pReplaced.reset(_pRotateStrategy);
		_pRotateStrategy = strategy;
	}
}


void FileChannel::unsafeSetRotationStrategy(RotateStrategy* strategy)
{
	poco_check_ptr(strategy);

	delete _pRotateStrategy;
	_pRotateStrategy = strategy;
}


void FileChannel::setRotation(const std::string& rotation)
{
	unsafeSetRotationStrategy(createRotationStrategy(rotation, _times));
	_rotation = rotation;
}


ArchiveStrategy* FileChannel::createArchiveStrategy(const std::string& archive, const std::string& times) const
{
	ArchiveStrategy* pStrategy = nullptr;
	if (archive == "number")
	{
		pStrategy = new ArchiveByNumberStrategy;
	}
	else if (archive == "timestamp")
	{
		if (times == "utc")
			pStrategy = new ArchiveByTimestampStrategy<DateTime>;
		else if (times == "local")
			pStrategy = new ArchiveByTimestampStrategy<LocalDateTime>;
		else
			throw PropertyNotSupportedException("times", times);
	}
	else throw InvalidArgumentException("archive", archive);
	return pStrategy;
}


void FileChannel::setArchiveStrategy(ArchiveStrategy* strategy)
{
	poco_check_ptr(strategy);

	strategy->setPurgeCallback([this]() { purge(); });

	// The strategy that is replaced is deleted when the mutex is free again.
	std::unique_ptr<ArchiveStrategy> pReplaced;
	{
		FastMutex::ScopedLock lock(_mutex);
		pReplaced.reset(_pArchiveStrategy);
		_pArchiveStrategy = strategy;
	}
}


void FileChannel::setArchive(const std::string& archive)
{
	ArchiveStrategy* pStrategy = nullptr;
	if (archive == "number")
	{
		pStrategy = new ArchiveByNumberStrategy;
	}
	else if (archive == "timestamp")
	{
		if (_times == "utc")
			pStrategy = new ArchiveByTimestampStrategy<DateTime>;
		else if (_times == "local")
			pStrategy = new ArchiveByTimestampStrategy<LocalDateTime>;
		else
			throw PropertyNotSupportedException("times", _times);
	}
	else throw InvalidArgumentException("archive", archive);
	delete _pArchiveStrategy;
	pStrategy->compress(_compress);
	pStrategy->setPurgeCallback([this]() { purge(); });
	_pArchiveStrategy = pStrategy;
	_archive = archive;
}


void FileChannel::setCompress(const std::string& compress)
{
	_compress = icompare(compress, "true") == 0;
	if (_pArchiveStrategy)
	_pArchiveStrategy->compress(_compress);
}


void FileChannel::setPurgeAge(const std::string& age)
{
	if (setNoPurge(age)) return;

	std::string::const_iterator nextToDigit;
	int num = extractDigit(age, &nextToDigit);
	Timespan::TimeDiff factor = extractFactor(age, nextToDigit);

	setPurgeStrategy(new PurgeByAgeStrategy(Timespan(num * factor)));
	_purgeAge = age;
}


void FileChannel::setPurgeCount(const std::string& count)
{
	if (setNoPurge(count)) return;

	setPurgeStrategy(new PurgeByCountStrategy(extractDigit(count)));
	_purgeCount = count;
}


void FileChannel::setFlush(const std::string& flush)
{
	_flush = icompare(flush, "true") == 0;
}


void FileChannel::setRotateOnOpen(const std::string& rotateOnOpen)
{
	_rotateOnOpen = icompare(rotateOnOpen, "true") == 0;
}


void FileChannel::purge()
{
	// The archive strategy calls this on a thread that logs, which holds
	// the mutex of the channel, and on the thread that compresses, which
	// does not. The purge strategy and the path are copied under a mutex
	// of their own, and the purge runs without it.
	std::shared_ptr<PurgeStrategy> pPurgeStrategy;
	std::string path;
	{
		FastMutex::ScopedLock lock(_purgeMutex);
		pPurgeStrategy = _pPurgeStrategy;
		path = _path;
	}
	if (pPurgeStrategy)
	{
		try
		{
			pPurgeStrategy->purge(path);
		}
		catch (...)
		{
		}
	}
}


bool FileChannel::setNoPurge(const std::string& value)
{
	if (value.empty() || 0 == icompare(value, "none"))
	{
		setPurgeStrategy(new NullPurgeStrategy());
		_purgeAge = "none";
		return true;
	}
	else return false;
}


int FileChannel::extractDigit(const std::string& value, std::string::const_iterator* nextToDigit) const
{
	std::string::const_iterator it  = value.begin();
	std::string::const_iterator end = value.end();
	int digit 						= 0;

	while (it != end && Ascii::isSpace(*it)) ++it;
	while (it != end && Ascii::isDigit(*it))
	{
		digit *= 10;
		digit += *it++ - '0';
	}

	if (digit == 0)
		throw InvalidArgumentException("Zero is not valid purge age.");

	if (nextToDigit) *nextToDigit = it;
	return digit;
}


void FileChannel::setPurgeStrategy(PurgeStrategy* strategy)
{
	poco_check_ptr(strategy);

	// The strategy that is replaced is released when the mutex is free
	// again, and not before a purge that uses it has returned.
	std::shared_ptr<PurgeStrategy> pPurgeStrategy(strategy);
	{
		FastMutex::ScopedLock lock(_purgeMutex);
		_pPurgeStrategy.swap(pPurgeStrategy);
	}
}


Timespan::TimeDiff FileChannel::extractFactor(const std::string& value, std::string::const_iterator start) const
{
	while (start != value.end() && Ascii::isSpace(*start)) ++start;

	std::string unit;
	while (start != value.end() && Ascii::isAlpha(*start)) unit += *start++;

	if (unit == "seconds")
		return Timespan::SECONDS;
	if (unit == "minutes")
		return Timespan::MINUTES;
	else if (unit == "hours")
		return Timespan::HOURS;
	else if (unit == "days")
		return Timespan::DAYS;
	else if (unit == "weeks")
		return 7 * Timespan::DAYS;
	else if (unit == "months")
		return 30 * Timespan::DAYS;
	else throw InvalidArgumentException("purgeAge", value);

	return Timespan::TimeDiff();
}



} // namespace Poco
