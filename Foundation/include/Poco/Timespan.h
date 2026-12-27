//
// Timespan.h
//
// Library: Foundation
// Package: DateTime
// Module:  Timespan
//
// Definition of the Timespan class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Timespan_INCLUDED
#define Foundation_Timespan_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Timestamp.h"
#include <chrono>
#include <compare>
#include <concepts>


namespace Poco {


class Foundation_API Timespan
	/// A class that represents time spans up to microsecond resolution.
{
public:
	using TimeDiff = Timestamp::TimeDiff;

	Timespan();
		/// Creates a zero Timespan.

	Timespan(TimeDiff microseconds);
		/// Creates a Timespan.
		/// The conversion is implicit.

	Timespan(long seconds, long microseconds);
		/// Creates a Timespan. Useful for creating
		/// a Timespan from a struct timeval.

	Timespan(int days, int hours, int minutes, int seconds, int microSeconds);
		/// Creates a Timespan.

	Timespan(const Timespan& timespan);
		/// Creates a Timespan from another one.

	template <class T, class Period>
	explicit(!std::convertible_to<std::chrono::duration<T, Period>, std::chrono::microseconds>)
	Timespan(const std::chrono::duration<T, Period>& dtime) :
		_span(std::chrono::duration_cast<std::chrono::microseconds>(dtime).count()) {}
		/// Creates a Timespan from std::chrono::duration.
		/// The conversion is implicit if the duration converts
		/// to microseconds without loss.

	~Timespan();
		/// Destroys the Timespan.

	Timespan& operator = (const Timespan& timespan);
		/// Assignment operator.

	Timespan& operator = (TimeDiff microseconds);
		/// Assignment operator.

	Timespan& assign(int days, int hours, int minutes, int seconds, int microSeconds);
		/// Assigns a new span.

	Timespan& assign(long seconds, long microseconds);
		/// Assigns a new span. Useful for assigning
		/// from a struct timeval.

	template <class T, class Period>
	Timespan& assign(const std::chrono::duration<T, Period>& dtime)
		/// Assigns a new span from std::chrono::duration.
	{
		_span = std::chrono::duration_cast<std::chrono::microseconds>(dtime).count();
		return *this;
	}

	void swap(Timespan& timespan) noexcept;
		/// Swaps the Timespan with another one.

	[[nodiscard]] bool operator == (const Timespan& ts) const;
	[[nodiscard]] bool operator != (const Timespan& ts) const;
	[[nodiscard]] bool operator >  (const Timespan& ts) const;
	[[nodiscard]] bool operator >= (const Timespan& ts) const;
	[[nodiscard]] bool operator <  (const Timespan& ts) const;
	[[nodiscard]] bool operator <= (const Timespan& ts) const;

	[[nodiscard]] bool operator == (TimeDiff microSeconds) const;
	[[nodiscard]] bool operator != (TimeDiff microSeconds) const;
	[[nodiscard]] bool operator >  (TimeDiff microSeconds) const;
	[[nodiscard]] bool operator >= (TimeDiff microSeconds) const;
	[[nodiscard]] bool operator <  (TimeDiff microSeconds) const;
	[[nodiscard]] bool operator <= (TimeDiff microSeconds) const;

	Timespan operator + (const Timespan& d) const;
	Timespan operator - (const Timespan& d) const;
	Timespan& operator += (const Timespan& d);
	Timespan& operator -= (const Timespan& d);

	Timespan operator + (TimeDiff microSeconds) const;
	Timespan operator - (TimeDiff microSeconds) const;
	Timespan& operator += (TimeDiff microSeconds);
	Timespan& operator -= (TimeDiff microSeconds);

	[[nodiscard]] int days() const;
		/// Returns the number of days.

	[[nodiscard]] int hours() const;
		/// Returns the number of hours (0 to 23).

	[[nodiscard]] int totalHours() const;
		/// Returns the total number of hours.

	[[nodiscard]] int minutes() const;
		/// Returns the number of minutes (0 to 59).

	[[nodiscard]] int totalMinutes() const;
		/// Returns the total number of minutes.

	[[nodiscard]] int seconds() const;
		/// Returns the number of seconds (0 to 59).

	[[nodiscard]] int totalSeconds() const;
		/// Returns the total number of seconds.

	[[nodiscard]] int milliseconds() const;
		/// Returns the number of milliseconds (0 to 999).

	[[nodiscard]] TimeDiff totalMilliseconds() const;
		/// Returns the total number of milliseconds.

	[[nodiscard]] int microseconds() const;
		/// Returns the fractions of a millisecond
		/// in microseconds (0 to 999).

	[[nodiscard]] int useconds() const;
		/// Returns the fractions of a second
		/// in microseconds (0 to 999999).

	[[nodiscard]] TimeDiff totalMicroseconds() const;
		/// Returns the total number of microseconds.

	static constexpr TimeDiff MILLISECONDS = 1000;              /// The number of microseconds in a millisecond.
	static constexpr TimeDiff SECONDS      = 1000*MILLISECONDS; /// The number of microseconds in a second.
	static constexpr TimeDiff MINUTES      = 60*SECONDS;        /// The number of microseconds in a minute.
	static constexpr TimeDiff HOURS        = 60*MINUTES;        /// The number of microseconds in a hour.
	static constexpr TimeDiff DAYS         = 24*HOURS;          /// The number of microseconds in a day.

private:
	TimeDiff _span;
};


//
// inlines
//
inline int Timespan::days() const
{
	return static_cast<int>(_span/DAYS);
}


inline int Timespan::hours() const
{
	return static_cast<int>((_span/HOURS) % 24);
}


inline int Timespan::totalHours() const
{
	return static_cast<int>(_span/HOURS);
}


inline int Timespan::minutes() const
{
	return static_cast<int>((_span/MINUTES) % 60);
}


inline int Timespan::totalMinutes() const
{
	return static_cast<int>(_span/MINUTES);
}


inline int Timespan::seconds() const
{
	return static_cast<int>((_span/SECONDS) % 60);
}


inline int Timespan::totalSeconds() const
{
	return static_cast<int>(_span/SECONDS);
}


inline int Timespan::milliseconds() const
{
	return static_cast<int>((_span/MILLISECONDS) % 1000);
}


inline Timespan::TimeDiff Timespan::totalMilliseconds() const
{
	return _span/MILLISECONDS;
}


inline int Timespan::microseconds() const
{
	return static_cast<int>(_span % 1000);
}


inline int Timespan::useconds() const
{
	return static_cast<int>(_span % 1000000);
}


inline Timespan::TimeDiff Timespan::totalMicroseconds() const
{
	return _span;
}


inline bool Timespan::operator == (const Timespan& ts) const
{
	return _span == ts._span;
}


inline bool Timespan::operator != (const Timespan& ts) const
{
	return _span != ts._span;
}


inline bool Timespan::operator >  (const Timespan& ts) const
{
	return _span > ts._span;
}


inline bool Timespan::operator >= (const Timespan& ts) const
{
	return _span >= ts._span;
}


inline bool Timespan::operator <  (const Timespan& ts) const
{
	return _span < ts._span;
}


inline bool Timespan::operator <= (const Timespan& ts) const
{
	return _span <= ts._span;
}


inline bool Timespan::operator == (TimeDiff microSeconds) const
{
	return _span == microSeconds;
}


inline bool Timespan::operator != (TimeDiff microSeconds) const
{
	return _span != microSeconds;
}


inline bool Timespan::operator >  (TimeDiff microSeconds) const
{
	return _span > microSeconds;
}


inline bool Timespan::operator >= (TimeDiff microSeconds) const
{
	return _span >= microSeconds;
}


inline bool Timespan::operator <  (TimeDiff microSeconds) const
{
	return _span < microSeconds;
}


inline bool Timespan::operator <= (TimeDiff microSeconds) const
{
	return _span <= microSeconds;
}


inline void swap(Timespan& s1, Timespan& s2) noexcept
{
	s1.swap(s2);
}

inline Timespan::~Timespan() = default;


template <std::same_as<Timespan> T, std::same_as<Timespan> U>
[[nodiscard]] std::strong_ordering operator <=> (const T& a, const U& b)
	/// Compares two time spans. Operators <, <=, > and >= do not use it. A template for
	/// exactly this class, so that it takes part in no comparison with another class.
{
	return a.totalMicroseconds() <=> b.totalMicroseconds();
}


} // namespace Poco


#endif // Foundation_Timespan_INCLUDED
