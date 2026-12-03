//
// Time.h
//
// Library: Data
// Package: DataCore
// Module:  Time
//
// Definition of the Time class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_Time_INCLUDED
#define Data_Time_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Data/VarTypeIds.h"
#include "Poco/Dynamic/VarHolder.h"


namespace Poco {

namespace Dynamic {

class Var;

} // namespace Dynamic

class DateTime;

namespace Data {


class Date;


class Data_API Time
	/// Time class wraps a DateTime and exposes time related interface.
	/// The purpose of this class is binding/extraction support for time fields.
{
public:
	Time();
		/// Creates the Time

	Time(int hour, int minute, int second);
		/// Creates the Time

	Time(const DateTime& dt);
		/// Creates the Time from DateTime

	~Time() = default;
		/// Destroys the Time.

	Time(const Time& t) noexcept = default;
		/// Copy constructor.

	Time(Time&& t) noexcept = default;
		/// Move constructor.

	[[nodiscard]] int hour() const;
		/// Returns the hour.

	[[nodiscard]] int minute() const;
		/// Returns the minute.

	[[nodiscard]] int second() const;
		/// Returns the second.

	void assign(int hour, int minute, int second);
		/// Assigns time.

	Time& operator = (const Time& t) noexcept = default;
		/// Assignment operator for Time.

	Time& operator = (Time&& t) noexcept = default;
		/// Move assignment operator for Time.

	Time& operator = (const DateTime& dt);
		/// Assignment operator for DateTime.

	Time& operator = (const Poco::Dynamic::Var& var);
		/// Assignment operator for Var.

	[[nodiscard]] bool operator == (const Time& time) const;
		/// Equality operator.

	[[nodiscard]] bool operator != (const Time& time) const;
		/// Inequality operator.

	[[nodiscard]] bool operator < (const Time& time) const;
		/// Less then operator.

	[[nodiscard]] bool operator > (const Time& time) const;
		/// Greater then operator.

private:
	int _hour;
	int _minute;
	int _second;
};


//
// inlines
//
inline int Time::hour() const
{
	return _hour;
}


inline int Time::minute() const
{
	return _minute;
}


inline  int Time::second() const
{
	return _second;
}


inline Time& Time::operator = (const DateTime& dt)
{
	assign(dt.hour(), dt.minute(), dt.second());
	return *this;
}


inline bool Time::operator == (const Time& time) const
{
	return _hour == time.hour() &&
		_minute == time.minute() &&
		_second == time.second();
}


inline bool Time::operator != (const Time& time) const
{
	return !(*this == time);
}


inline bool Time::operator > (const Time& time) const
{
	return !(*this == time) && !(*this < time);
}


} // namespace Data
} // namespace Poco


//
// VarHolderImpl<Time>
//


namespace Poco {
namespace Dynamic {


template <>
class Data_API VarHolderImpl<Poco::Data::Time>: public VarHolder
{
public:
	explicit VarHolderImpl(const Poco::Data::Time& val) noexcept(std::is_nothrow_copy_constructible_v<Poco::Data::Time>): _val(val)
	{
	}

	~VarHolderImpl() override = default;

	using DestroysOnlyValue = VarHolderImpl; /// The destructor destroys only the value.

	VarHolderImpl() = delete;

	[[nodiscard]] const std::type_info& type() const override;

	void convert(Poco::Timestamp& val) const override;

	void convert(Poco::DateTime& val) const override;

	void convert(Poco::LocalDateTime& val) const override;

	void convert(std::string& val) const override;

	void appendJSON(std::string& json) const override
	{
		appendStringAsJSON(json);
	}

	[[nodiscard]] VarHolder* clone(Placeholder<VarHolder>* pVarHolder) const override
	{
		return cloneHolder(pVarHolder, _val);
	}

	bool isTime() const override
	{
		return true;
	}

	const Poco::Data::Time& value() const
	{
		return _val;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::Data::Time _val;
};


} } // namespace Poco::Dynamic


#endif // Data_Time_INCLUDED
