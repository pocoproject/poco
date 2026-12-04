//
// WeekdayName.h
//
// Library: Foundation
// Package: DateTime
// Module:  DateTimeFormatter
//
// Definition of the weekdayName() function.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_WeekdayName_INCLUDED
#define Foundation_WeekdayName_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Bugcheck.h"
#include "Poco/DateTime.h"
#include "Poco/DateTimeFormat.h"
#include <iterator>
#include <string>


namespace Poco {


inline const std::string& weekdayName(const DateTime& dateTime)
	/// Returns the English name of the weekday of dateTime.
	/// Throws an AssertionViolationException instead of reading outside
	/// DateTimeFormat::WEEKDAY_NAMES if the weekday is out of range.
{
	const int dayOfWeek = dateTime.dayOfWeek();
	poco_assert (dayOfWeek >= 0 && dayOfWeek < static_cast<int>(std::size(DateTimeFormat::WEEKDAY_NAMES)));
	return DateTimeFormat::WEEKDAY_NAMES[dayOfWeek];
}


} // namespace Poco


#endif // Foundation_WeekdayName_INCLUDED
