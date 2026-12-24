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
#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/LogFile.h"
#include "Poco/StringTokenizer.h"
#include "Poco/DateTimeParser.h"
#include "Poco/NumberParser.h"
#include <concepts>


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


template <std::constructible_from<const DateTime&> DT, std::derived_from<Timestamp> Now = Timestamp>
class RotateAtTimeStrategy: public RotateStrategy
	/// The file is rotated at specified [day,][hour]:minute.
	/// If several rotation times have passed, the file is rotated once.
	/// If the clock goes back, rotation continues at the next rotation time.
	///
	/// The hour must be in the range 0-23 and the minute in the range 0-59,
	/// otherwise the constructor throws an InvalidArgumentException.
	///
	/// DT is DateTime (UTC) or LocalDateTime (local time).
	/// A default-constructed Now is the current time.
{
public:
	RotateAtTimeStrategy() = delete;

	explicit RotateAtTimeStrategy(const std::string& rtime);

	~RotateAtTimeStrategy() override = default;

	[[nodiscard]] bool mustRotate(LogFile*) override;

private:
	void schedule(const Timestamp& now);
		/// Sets the next rotation time after now.

	[[nodiscard]] DT nextRollover(const DT& time) const;
		/// Returns the first rotation time after the given time,
		/// with the seconds set to zero.

	[[nodiscard]] static DateTime wallTime(const DT& time);
		/// Returns the date and time fields of the given time.

	template <class T>
	[[nodiscard]] T nextMatch(T time) const;
		/// Returns the next minute after time that matches the rotation time.

	template <class T>
	[[nodiscard]] bool matches(const T& time) const;
		/// Returns true if time matches the rotation time.

	Timestamp _scheduledFrom;
	Timestamp _threshold;
	int _day;
	int _hour;
	int _minute;
};


//
// inlines
//
template <std::constructible_from<const DateTime&> DT, std::derived_from<Timestamp> Now>
RotateAtTimeStrategy<DT, Now>::RotateAtTimeStrategy(const std::string& rtime):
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
	schedule(Now());
}


template <std::constructible_from<const DateTime&> DT, std::derived_from<Timestamp> Now>
bool RotateAtTimeStrategy<DT, Now>::mustRotate(LogFile*)
{
	const Now now;
	if (now < _scheduledFrom)
		schedule(now);
	if (now >= _threshold)
	{
		schedule(now);
		return true;
	}
	return false;
}


template <std::constructible_from<const DateTime&> DT, std::derived_from<Timestamp> Now>
void RotateAtTimeStrategy<DT, Now>::schedule(const Timestamp& now)
{
	_threshold = Timestamp::fromUtcTime(nextRollover(DT(DateTime(now))).utcTime());
	_scheduledFrom = now;
}


template <std::constructible_from<const DateTime&> DT, std::derived_from<Timestamp> Now>
DT RotateAtTimeStrategy<DT, Now>::nextRollover(const DT& time) const
{
	// Steps at a fixed UTC offset; if the offset changes on the way, steps in real time.
	const DateTime local = wallTime(time);
	DT result = time + (nextMatch(local) - local);
	if (!matches(result))
	{
		// A daily or weekly rotation time is not taken again in a repeated hour.
		result = nextMatch(time);
		while (_hour != -1 && wallTime(result) <= local)
			result = nextMatch(result);
	}
	// Subtracting, unlike assign(), keeps the occurrence of a repeated local time.
	result -= Timespan(0, 0, 0, result.second(), result.millisecond()*1000 + result.microsecond());
	return result;
}


template <std::constructible_from<const DateTime&> DT, std::derived_from<Timestamp> Now>
DateTime RotateAtTimeStrategy<DT, Now>::wallTime(const DT& time)
{
	return DateTime(time.year(), time.month(), time.day(), time.hour(), time.minute(),
		time.second(), time.millisecond(), time.microsecond());
}


template <std::constructible_from<const DateTime&> DT, std::derived_from<Timestamp> Now>
template <class T>
T RotateAtTimeStrategy<DT, Now>::nextMatch(T time) const
{
	// A change of the UTC offset can skip one occurrence of the rotation time.
	constexpr int MAX_STEPS = 3*7*24*60;
	const Timespan step(Timespan::MINUTES);
	int steps = 0;
	do
	{
		if (++steps > MAX_STEPS)
			poco_bugcheck_msg("Rotation time not reached within three weeks");
		time += step;
	}
	while (!matches(time));
	return time;
}


template <std::constructible_from<const DateTime&> DT, std::derived_from<Timestamp> Now>
template <class T>
bool RotateAtTimeStrategy<DT, Now>::matches(const T& time) const
{
	return time.minute() == _minute &&
		(-1 == _hour || time.hour() == _hour) &&
		(-1 == _day  || time.dayOfWeek() == _day);
}


class Foundation_API RotateByIntervalStrategy: public RotateStrategy
	/// The file is rotated when the log file
	/// exceeds a given age.
	///
	/// For this to work reliably across all platforms and file systems
	/// (there are severe issues on most platforms finding out the real
	/// creation date of a file), the creation date of the file is
	/// written into the log file as the first entry.
	///
	/// A file with a creation date in the future, as the clock going
	/// back leaves it, is rotated at once.
{
public:
	explicit RotateByIntervalStrategy(const Timespan& span);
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
	explicit RotateBySizeStrategy(UInt64 size);
	~RotateBySizeStrategy() override;
	[[nodiscard]] bool mustRotate(LogFile* pFile) override;

private:
	UInt64 _size;
};


} // namespace Poco


#endif // Foundation_RotateStrategy_INCLUDED
