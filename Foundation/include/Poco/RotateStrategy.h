//
// RotateStrategy.h
//
// Library: Foundation
// Package: Logging
// Module:  FileChannel
//
// Definition of the RotateStrategy class and subclasses.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_RotateStrategy_INCLUDED
#define Foundation_RotateStrategy_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/Exception.h"
#include "Poco/LogFile.h"
#include "Poco/StringTokenizer.h"
#include "Poco/DateTimeParser.h"
#include "Poco/NumberParser.h"
#include <utility>


namespace Poco {


class Foundation_API RotateStrategy
	/// The RotateStrategy is used by LogFile to determine when
	/// a file must be rotated.
{
public:
	RotateStrategy();
	virtual ~RotateStrategy();

	[[nodiscard]] virtual bool mustRotate(LogFile* pFile) = 0;
		/// Returns true if the given log file must
		/// be rotated, false otherwise.

private:
	RotateStrategy(const RotateStrategy&);
	RotateStrategy& operator = (const RotateStrategy&);
};


class Foundation_API NullRotateStrategy : public RotateStrategy
{
public:
	[[nodiscard]] bool mustRotate(LogFile *pFile) override;
};


template <class DT>
class RotateAtTimeStrategy: public RotateStrategy
	/// The file is rotated at specified [day,][hour]:minute.
	/// If several rotation times have passed, the file is rotated once.
	///
	/// The hour must be in the range 0-23 and the minute in the range 0-59,
	/// otherwise the constructor throws an InvalidArgumentException.
{
public:
	RotateAtTimeStrategy(const std::string& rtime):
		_day(-1),
		_hour(-1),
		_minute(0)
	{
		if (rtime.empty())
			throw InvalidArgumentException("Rotation time must be specified.");

		if ((rtime.find(',') != rtime.npos) && (rtime.find(':') == rtime.npos))
			throw InvalidArgumentException("Invalid rotation time specified.");

		StringTokenizer timestr(rtime, ",:", StringTokenizer::TOK_TRIM | StringTokenizer::TOK_IGNORE_EMPTY);
		int index = 0;

		switch (timestr.count())
		{
		case 3: // day,hh:mm
			{
				std::string::const_iterator it = timestr[index].begin();
				_day = DateTimeParser::parseDayOfWeek(it, timestr[index].end());
				++index;
			}
			[[fallthrough]];
		case 2: // hh:mm
			_hour = NumberParser::parse(timestr[index]);
			if (_hour < 0 || _hour > 23)
				throw InvalidArgumentException("Invalid rotation hour", timestr[index]);
			++index;
			[[fallthrough]];
		case 1: // mm
			_minute = NumberParser::parse(timestr[index]);
			if (_minute < 0 || _minute > 59)
				throw InvalidArgumentException("Invalid rotation minute", timestr[index]);
			break;
		default:
			throw InvalidArgumentException("Invalid rotation time specified.");
		}
		updateRollover(DT(), true);
	}

	~RotateAtTimeStrategy() override = default;

	[[nodiscard]] bool mustRotate([[maybe_unused]] LogFile* pFile) override
	{
		return updateRollover(DT(), false);
	}

private:
	bool updateRollover(DT time, bool initialize)
		/// Sets the initial deadline or advances an expired one. Returns true
		/// if a deadline was set. The search uses its own clock sample.
	{
		if (!initialize && !(std::move(time) >= _threshold)) return false;

		// A change of the UTC offset can skip one occurrence of the rotation time.
		constexpr int MAX_STEPS = 3*7*24*60;
		Timespan step(Timespan::MINUTES);
		int steps = 0;
		do
		{
			if (++steps > MAX_STEPS)
				poco_bugcheck_msg("Rotation time not reached within three weeks");
			time += step;
		}
		while (!(time.minute() == _minute &&
				 (-1 == _hour || time.hour() == _hour) &&
				 (-1 == _day  || time.dayOfWeek() == _day)));
		_threshold.assign(time.year(), time.month(), time.day(), time.hour(), time.minute());
		return true;
	}

	DT  _threshold;
	int _day;
	int _hour;
	int _minute;
};


class Foundation_API RotateByIntervalStrategy: public RotateStrategy
	/// The file is rotated when the log file
	/// exceeds a given age.
	///
	/// For this to work reliably across all platforms and file systems
	/// (there are severe issues on most platforms finding out the real
	/// creation date of a file), the creation date of the file is
	/// written into the log file as the first entry.
{
public:
	RotateByIntervalStrategy(const Timespan& span);
	~RotateByIntervalStrategy() override;
	[[nodiscard]] bool mustRotate(LogFile* pFile) override;

private:
	Timespan _span;
	Timestamp _lastRotate;
	static const std::string ROTATE_TEXT;
};


class Foundation_API RotateBySizeStrategy: public RotateStrategy
	/// The file is rotated when the log file
	/// exceeds a given size.
{
public:
	RotateBySizeStrategy(UInt64 size);
	~RotateBySizeStrategy() override;
	[[nodiscard]] bool mustRotate(LogFile* pFile) override;

private:
	UInt64 _size;
};


} // namespace Poco


#endif // Foundation_RotateStrategy_INCLUDED
