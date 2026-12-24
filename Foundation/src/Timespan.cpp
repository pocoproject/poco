//
// Timespan.cpp
//
// Library: Foundation
// Package: DateTime
// Module:  Timespan
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Timespan.h"
#include <algorithm>


namespace Poco {


Timespan::Timespan():
	_span(0)
{
}


Timespan::Timespan(TimeDiff microSeconds):
	_span(microSeconds)
{
}


Timespan::Timespan(long seconds, long microSeconds):
	_span(static_cast<TimeDiff>(seconds)*SECONDS + microSeconds)
{
}


Timespan::Timespan(int days, int hours, int minutes, int seconds, int microSeconds):
	_span(static_cast<TimeDiff>(microSeconds) + static_cast<TimeDiff>(seconds)*SECONDS +
		static_cast<TimeDiff>(minutes)*MINUTES + static_cast<TimeDiff>(hours)*HOURS + static_cast<TimeDiff>(days)*DAYS)
{
}


Timespan::Timespan(const Timespan& timespan) = default;


Timespan& Timespan::operator = (const Timespan& timespan) = default;


Timespan& Timespan::operator = (TimeDiff microSeconds)
{
	_span = microSeconds;
	return *this;
}


Timespan& Timespan::assign(int days, int hours, int minutes, int seconds, int microSeconds)
{
	_span = static_cast<TimeDiff>(microSeconds) + static_cast<TimeDiff>(seconds)*SECONDS +
		static_cast<TimeDiff>(minutes)*MINUTES + static_cast<TimeDiff>(hours)*HOURS + static_cast<TimeDiff>(days)*DAYS;
	return *this;
}


Timespan& Timespan::assign(long seconds, long microSeconds)
{
	_span = static_cast<TimeDiff>(seconds)*SECONDS + static_cast<TimeDiff>(microSeconds);
	return *this;
}


void Timespan::swap(Timespan& timespan) noexcept
{
	std::swap(_span, timespan._span);
}


Timespan Timespan::operator + (const Timespan& d) const
{
	return Timespan(_span + d._span);
}


Timespan Timespan::operator - (const Timespan& d) const
{
	return Timespan(_span - d._span);
}


Timespan& Timespan::operator += (const Timespan& d)
{
	_span += d._span;
	return *this;
}


Timespan& Timespan::operator -= (const Timespan& d)
{
	_span -= d._span;
	return *this;
}


Timespan Timespan::operator + (TimeDiff microSeconds) const
{
	return Timespan(_span + microSeconds);
}


Timespan Timespan::operator - (TimeDiff microSeconds) const
{
	return Timespan(_span - microSeconds);
}


Timespan& Timespan::operator += (TimeDiff microSeconds)
{
	_span += microSeconds;
	return *this;
}


Timespan& Timespan::operator -= (TimeDiff microSeconds)
{
	_span -= microSeconds;
	return *this;
}


} // namespace Poco
