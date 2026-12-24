//
// Date.h
//
// Library: Data
// Package: DataCore
// Module:  Date
//
// Definition of the Date class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_Date_INCLUDED
#define Data_Date_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Dynamic/VarHolder.h"


namespace Poco {

class DateTime;

namespace Dynamic {

class Var;

} // namespace Dynamic

namespace Data {


class Time;


class Data_API Date
	/// Date class wraps a DateTime and exposes date related interface.
	/// The purpose of this class is binding/extraction support for date fields.
{
public:
	Date();
		/// Creates the Date

	Date(int year, int month, int day);
		/// Creates the Date

	explicit Date(const DateTime& dt);
		/// Creates the Date from DateTime

	~Date() = default;
		/// Destroys the Date.

	Date(const Date& d) noexcept = default;
		/// Copy constructor.

	Date(Date&& d) noexcept = default;
		/// Move constructor.

	[[nodiscard]] int year() const;
		/// Returns the year.

	[[nodiscard]] int month() const;
		/// Returns the month.

	[[nodiscard]] int day() const;
		/// Returns the day.

	void assign(int year, int month, int day);
		/// Assigns date.

	Date& operator = (const Date& d) noexcept = default;
		/// Assignment operator for Date.

	Date& operator = (Date&& d) noexcept = default;
		/// Move assignment operator for Date.

	Date& operator = (const DateTime& dt);
		/// Assignment operator for DateTime.

	Date& operator = (const Poco::Dynamic::Var& var);
		/// Assignment operator for Var.

	[[nodiscard]] bool operator == (const Date& date) const;
		/// Equality operator.

	[[nodiscard]] bool operator != (const Date& date) const;
		/// Inequality operator.

	[[nodiscard]] bool operator < (const Date& date) const;
		/// Less then operator.

	[[nodiscard]] bool operator > (const Date& date) const;
		/// Greater then operator.

private:
	int _year;
	int _month;
	int _day;
};


//
// inlines
//
inline int Date::year() const
{
	return _year;
}


inline int Date::month() const
{
	return _month;
}


inline int Date::day() const
{
	return _day;
}


inline Date& Date::operator = (const DateTime& dt)
{
	assign(dt.year(), dt.month(), dt.day());
	return *this;
}


inline bool Date::operator == (const Date& date) const
{
	return _year == date.year() &&
		_month == date.month() &&
		_day == date.day();
}


inline bool Date::operator != (const Date& date) const
{
	return !(*this == date);
}


inline bool Date::operator > (const Date& date) const
{
	return !(*this == date) && !(*this < date);
}


} // namespace Data
} // namespace Poco


//
// VarHolderImpl<Date>
//


namespace Poco::Dynamic {


template <>
class Data_API VarHolderImpl<Poco::Data::Date>: public VarHolder
{
public:
	explicit VarHolderImpl(const Poco::Data::Date& val) noexcept(std::is_nothrow_copy_constructible_v<Poco::Data::Date>): _val(val)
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

	[[nodiscard]] bool isDate() const override
	{
		return true;
	}

	[[nodiscard]] const Poco::Data::Date& value() const
	{
		return _val;
	}

protected:
	VarHolder* moveTo(Placeholder<VarHolder>* pVarHolder) noexcept override
	{
		return moveHolder(pVarHolder, _val);
	}

private:
	Poco::Data::Date _val;
};


} // namespace Poco::Dynamic


#endif // Data_Date_INCLUDED
