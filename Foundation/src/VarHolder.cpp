//
// VarHolder.cpp
//
// Library: Foundation
// Package: Core
// Module:  VarHolder
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Dynamic/VarHolder.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/JSONString.h"
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include "Poco/Types.h"
#include "Poco/UTFString.h"
#include "Poco/DateTime.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeParser.h"
#include "Poco/LocalDateTime.h"
#include "Poco/NumberFormatter.h"
#include "Poco/NumberParser.h"
#include "Poco/NumericString.h"
#include "Poco/String.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/Timezone.h"
#include "Poco/UnicodeConverter.h"
#include "Poco/UUID.h"
#include <functional>
#include <string>
#include <typeinfo>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <string_view>
#include <system_error>


namespace Poco::Dynamic {


namespace {


[[noreturn]] void throwCannotConvert(const VarHolder& holder, const char* target)
	/// Throws the BadCastException of a conversion that the holder does not support.
{
	throw BadCastException("Can not convert " + Poco::demangle(holder.type().name()) + " to " + target);
}


[[nodiscard]] constexpr bool isInDateTimeRange(Int64 microseconds)
	/// Returns true if the given number of microseconds since the epoch is
	/// within the years 0 to 9999, which DateTime supports.
{
	constexpr Int64 FIRST_MICROSECONDS = -62167219200000000; // 0000-01-01T00:00:00Z
	constexpr Int64 END_MICROSECONDS = 253402300800000000; // 10000-01-01T00:00:00Z
	return microseconds >= FIRST_MICROSECONDS && microseconds < END_MICROSECONDS;
}


template <typename T>
[[nodiscard]] T parseTimeValue(const std::string& str)
	/// Parses str as an ISO 8601 date and time with optional fractional seconds
	/// and returns it as a Timestamp, DateTime or LocalDateTime. A DateTime or
	/// Timestamp is the UTC time of str; a LocalDateTime keeps the time zone
	/// offset of str.
	///
	/// Throws a BadCastException if str is not such a date and time, and a
	/// RangeException if its UTC time is outside the years 0 to 9999.
{
	DateTime dateTime;
	int tzd = 0;
	if (!DateTimeParser::tryParse(DateTimeFormat::ISO8601_FRAC_FORMAT, str, dateTime, tzd))
		throw BadCastException("string -> " + Poco::demangle<T>());

	// The offset can move a time near the ends of the range of DateTime out of it.
	if (!isInDateTimeRange(dateTime.timestamp().epochMicroseconds() - tzd * Timespan::SECONDS))
		throw RangeException("string -> " + Poco::demangle<T>(), str);

	if constexpr (std::is_same_v<T, LocalDateTime>)
	{
		return LocalDateTime(tzd, dateTime, false);
	}
	else
	{
		dateTime.makeUTC(tzd);
		if constexpr (std::is_same_v<T, Timestamp>)
			return dateTime.timestamp();
		else
			return dateTime;
	}
}


template <typename T>
[[nodiscard]] std::string formatTimeValue(const T& value)
	/// Formats a DateTime or LocalDateTime in the ISO 8601 format,
	/// with fractional seconds if they are not zero.
{
	const bool hasFraction = value.millisecond() != 0 || value.microsecond() != 0;
	return DateTimeFormatter::format(value, hasFraction ? DateTimeFormat::ISO8601_FRAC_FORMAT : DateTimeFormat::ISO8601_FORMAT);
}


[[nodiscard]] bool parseBool(const std::string& str)
	/// Returns false for an empty string, "0" and "false" (not case sensitive), true otherwise.
{
	static const std::string VAL_FALSE("false");
	static const std::string VAL_INT_FALSE("0");
	return !str.empty() && str != VAL_INT_FALSE && icompare(str, VAL_FALSE) != 0;
}


[[nodiscard]] char firstCharOf(const std::string& str)
	/// Returns the first character of str, or '\0' if str is empty.
{
	return str.empty() ? '\0' : str[0];
}


#ifdef POCO_HAVE_LONG_DOUBLE_CHARCONV
constexpr bool FORMATS_LONG_DOUBLE_WITH_TO_CHARS = std::numeric_limits<long double>::digits > std::numeric_limits<double>::digits;
#else
constexpr bool FORMATS_LONG_DOUBLE_WITH_TO_CHARS = false;
#endif


template <typename T>
[[noreturn]] void throwNumberRangeException(T value, const std::type_info& from, const std::type_info& to)
	/// Implements Impl::throwRangeException() for a value that Impl::appendNumber() formats.
{
	std::string text;
	Impl::appendNumber(text, value);
	throw RangeException(Poco::format("%s value %s does not fit into %s", demangle(from.name()), text, demangle(to.name())));
}


template <typename T>
void appendJSONFloat(std::string& json, T value)
	/// Implements Impl::appendJSONNumber() for a floating-point value.
{
	if (!std::isfinite(value))
	{
		// JSON has no NaN and no infinity.
		json.append("null");
	}
	else if (value == 0)
	{
		// As JSON.stringify(); "-0" would parse as the integer 0.
		json.push_back('0');
	}
	else
	{
		Impl::appendNumber(json, value);
	}
}


} // namespace


namespace Impl {


void throwRangeException(Int64 value, const std::type_info& from, const std::type_info& to)
{
	throwNumberRangeException(value, from, to);
}


void throwRangeException(UInt64 value, const std::type_info& from, const std::type_info& to)
{
	throwNumberRangeException(value, from, to);
}


void throwRangeException(float value, const std::type_info& from, const std::type_info& to)
{
	throwNumberRangeException(value, from, to);
}


void throwRangeException(double value, const std::type_info& from, const std::type_info& to)
{
	throwNumberRangeException(value, from, to);
}


void throwRangeException(long double value, const std::type_info& from, const std::type_info& to)
{
	// appendNumber() would throw a RangeException again for such a value.
	if (FORMATS_LONG_DOUBLE_WITH_TO_CHARS || !std::isfinite(value) || std::fabs(value) <= std::numeric_limits<double>::max())
		throwNumberRangeException(value, from, to);
	throw RangeException(Poco::format("%s value outside the range of double does not fit into %s", demangle(from.name()), demangle(to.name())));
}


void throwIntegerParseError(const std::string& str, bool isSigned, const std::type_info& to)
{
	const auto isSpace = [](char ch) { return std::isspace(static_cast<unsigned char>(ch)) != 0; };
	std::string_view text(str);
	while (!text.empty() && isSpace(text.front())) text.remove_prefix(1);
	const bool negative = !text.empty() && text.front() == '-';
	if (!text.empty() && (negative || text.front() == '+')) text.remove_prefix(1);
	// As in NumberParser, digits follow the sign, and ',' thousand separators between groups of three digits are skipped.
	if (isGroupedByThousands(text.data(), text.data() + text.size(), ','))
	{
		std::string number(negative ? "-" : "");
		for (const char ch: text)
		{
			if (ch != ',') number.push_back(ch);
		}
		const auto isOutOfRange = [&number](auto value)
		{
			const auto [ptr, ec] = std::from_chars(number.data(), number.data() + number.size(), value);
			return ec == std::errc::result_out_of_range && ptr == number.data() + number.size();
		};
		if ((isSigned || negative) ? isOutOfRange(Int64{0}) : isOutOfRange(UInt64{0}))
			throw RangeException("string -> " + Poco::demangle(to.name()), str);
	}
	throw SyntaxException("string -> " + Poco::demangle(to.name()), str);
}


std::optional<double> nonFiniteOf(std::string_view text) noexcept
{
	const bool negative = text.starts_with('-');
	const std::string_view symbol = negative ? text.substr(1) : text;
	if (symbol == POCO_FLT_INF)
		return negative ? -std::numeric_limits<double>::infinity() : std::numeric_limits<double>::infinity();
	if (!negative && symbol == POCO_FLT_NAN) return std::numeric_limits<double>::quiet_NaN();
	return std::nullopt;
}


double parseDouble(const std::string& str)
{
	if (const std::optional<double> value = nonFiniteOf(str); value.has_value()) return *value;
	return NumberParser::parseFloat(str);
}


float parseFloat(const std::string& str)
{
	if (const std::optional<double> value = nonFiniteOf(str); value.has_value()) return static_cast<float>(*value);
	// The double nearest to the text of FLT_MAX is above FLT_MAX.
	float value = 0;
	if (strToFloat(str, value)) return value;
	return convertNumber<float>(NumberParser::parseFloat(str));
}


void timeFromEpochMicroseconds(Int64 microseconds, DateTime& dateTime)
{
	if (!isInDateTimeRange(microseconds)) throwRangeException<DateTime>(microseconds);
	dateTime = DateTime(Timestamp(microseconds));
}


void timeFromEpochMicroseconds(Int64 microseconds, LocalDateTime& localDateTime)
{
	if (isInDateTimeRange(microseconds))
	{
		// The offset of the local time zone, which LocalDateTime adds as here, can move a time
		// near the ends of the range of DateTime out of it.
		const Timestamp timestamp(microseconds);
		const Int64 offset = static_cast<Int64>(Timezone::utcOffset() + Timezone::dst(timestamp)) * Timespan::SECONDS;
		if (isInDateTimeRange(microseconds + offset))
		{
			localDateTime = LocalDateTime(DateTime(timestamp));
			return;
		}
	}
	throwRangeException<LocalDateTime>(microseconds);
}


void timeFromEpochMicroseconds(Int64 microseconds, Timestamp& timestamp)
{
	timestamp = Timestamp(microseconds);
}


void appendNumber(std::string& str, Int64 value)
{
	NumberFormatter::append(str, value);
}


void appendNumber(std::string& str, UInt64 value)
{
	NumberFormatter::append(str, value);
}


void appendNumber(std::string& str, float value)
{
	NumberFormatter::append(str, value);
}


void appendNumber(std::string& str, double value)
{
	NumberFormatter::append(str, value);
}


void appendNumber(std::string& str, long double value)
{
	// NumberFormatter has no overload for long double.
	if constexpr (FORMATS_LONG_DOUBLE_WITH_TO_CHARS)
	{
#ifdef POCO_HAVE_LONG_DOUBLE_CHARCONV
		char buffer[POCO_MAX_FLT_STRING_LEN];
		longDoubleToStr(buffer, POCO_MAX_FLT_STRING_LEN, value);
		str.append(buffer);
#endif
	}
	else
	{
		NumberFormatter::append(str, convertNumber<double>(value));
	}
}


void appendJSONNumber(std::string& json, Int64 value)
{
	appendNumber(json, value);
}


void appendJSONNumber(std::string& json, UInt64 value)
{
	appendNumber(json, value);
}


void appendJSONNumber(std::string& json, float value)
{
	appendJSONFloat(json, value);
}


void appendJSONNumber(std::string& json, double value)
{
	appendJSONFloat(json, value);
}


void appendJSONNumber(std::string& json, long double value)
{
	appendJSONFloat(json, value);
}


bool isJSONString(const Var& any)
{
	return any.type() == typeid(std::string) ||
		any.type() == typeid(Poco::UTF16String) ||
		any.type() == typeid(char) ||
		any.type() == typeid(Poco::DateTime) ||
		any.type() == typeid(Poco::LocalDateTime) ||
		any.type() == typeid(Poco::Timestamp) ||
		any.type() == typeid(Poco::UUID);
}


std::string toUTF8(char c)
{
	const auto code = static_cast<unsigned char>(c);
	if (code < 0x80) return std::string(1, c);
	return {static_cast<char>(0xC0 | (code >> 6)), static_cast<char>(0x80 | (code & 0x3F))};
}


void appendJSONString(std::string& val, const Var& any)
{
	val.append(toJSON(any.type() == typeid(char) ? toUTF8(any.extract<char>()) : any.convert<std::string>()));
}


void appendJSONKey(std::string& val, const Var& any)
{
	return appendJSONString(val, any);
}


void appendJSONValue(std::string& val, const Var& any, bool wrap)
{
	// isJSONString() compares type_info, so only the rare unwrapped output calls it.
	if (wrap || !isJSONString(any))
	{
		any.appendJSON(val);
	}
	else if (any.isString() && any.size() == 0)
	{
		val.append("\"\"");
	}
	else
	{
		val.append(any.convert<std::string>());
	}
}


} // namespace Impl


//
// VarHolder
//


void VarHolder::convert(Int8& /*val*/) const
{
	throwCannotConvert(*this, "Int8");
}


void VarHolder::convert(Int16& /*val*/) const
{
	throwCannotConvert(*this, "Int16");
}


void VarHolder::convert(Int32& /*val*/) const
{
	throwCannotConvert(*this, "Int32");
}


void VarHolder::convert(Int64& /*val*/) const
{
	throwCannotConvert(*this, "Int64");
}


void VarHolder::convert(UInt8& /*val*/) const
{
	throwCannotConvert(*this, "UInt8");
}


void VarHolder::convert(UInt16& /*val*/) const
{
	throwCannotConvert(*this, "UInt16");
}


void VarHolder::convert(UInt32& /*val*/) const
{
	throwCannotConvert(*this, "UInt32");
}


void VarHolder::convert(UInt64& /*val*/) const
{
	throwCannotConvert(*this, "UInt64");
}


void VarHolder::convert(DateTime& /*val*/) const
{
	throwCannotConvert(*this, "DateTime");
}


void VarHolder::convert(LocalDateTime& /*val*/) const
{
	throwCannotConvert(*this, "LocalDateTime");
}


void VarHolder::convert(Timestamp& /*val*/) const
{
	throwCannotConvert(*this, "Timestamp");
}


void VarHolder::convert(UUID& /*val*/) const
{
	throwCannotConvert(*this, "UUID");
}


#ifdef POCO_INT64_IS_LONG


void VarHolder::convert(long long& /*val*/) const
{
	throwCannotConvert(*this, "long long");
}


void VarHolder::convert(unsigned long long& /*val*/) const
{
	throwCannotConvert(*this, "unsigned long long");
}


#endif


void VarHolder::convert(bool& /*val*/) const
{
	throwCannotConvert(*this, "bool");
}


void VarHolder::convert(float& /*val*/) const
{
	throwCannotConvert(*this, "float");
}


void VarHolder::convert(double& /*val*/) const
{
	throwCannotConvert(*this, "double");
}


void VarHolder::convert(char& /*val*/) const
{
	throwCannotConvert(*this, "char");
}


void VarHolder::convert(std::string& /*val*/) const
{
	throwCannotConvert(*this, "std::string");
}


void VarHolder::convert(Poco::UTF16String& val) const
{
	std::string str;
	convert(str);
	UnicodeConverter::convert(str, val);
}


void VarHolder::appendJSON(std::string& json) const
{
	std::string text;
	convert(text);
	json.append(text);
}


void VarHolder::appendStringAsJSON(std::string& json) const
{
	std::string text;
	convert(text);
	json.append(Poco::toJSON(text));
}


bool VarHolder::isArray() const
{
	return false;
}


bool VarHolder::isVector() const
{
	return false;
}


bool VarHolder::isList() const
{
	return false;
}


bool VarHolder::isDeque() const
{
	return false;
}


bool VarHolder::isStruct() const
{
	return false;
}


bool VarHolder::isOrdered() const
{
	return false;
}


bool VarHolder::isInteger() const
{
	return false;
}


bool VarHolder::isSigned() const
{
	return false;
}


bool VarHolder::isNumeric() const
{
	return false;
}


bool VarHolder::isBoolean() const
{
	return false;
}


bool VarHolder::isString() const
{
	return false;
}


bool VarHolder::isDate() const
{
	return false;
}


bool VarHolder::isTime() const
{
	return false;
}


bool VarHolder::isDateTime() const
{
	return false;
}


bool VarHolder::isUUID() const
{
	return false;
}


std::size_t VarHolder::size() const
{
	return 1u;
}


Var& VarHolder::at(std::size_t /*index*/)
{
	throw InvalidAccessException("Not a container.");
}


const Var& VarHolder::at(std::size_t /*index*/) const
{
	throw InvalidAccessException("Not a container.");
}


Var& VarHolder::at(std::string_view /*name*/)
{
	throw InvalidAccessException("Not a struct.");
}


const Var& VarHolder::at(std::string_view /*name*/) const
{
	throw InvalidAccessException("Not a struct.");
}


bool VarHolder::varHoldsAddress(const Var& var, const void* pAddress)
{
	return var.holdsAddress(pAddress);
}


//
// VarHolderImpl<bool>
//


const std::type_info& VarHolderImpl<bool>::type() const
{
	return typeid(bool);
}


void VarHolderImpl<bool>::convert(std::string& val) const
{
	val = (_val ? "true" : "false");
}


void VarHolderImpl<bool>::appendJSON(std::string& json) const
{
	json.append(_val ? "true" : "false");
}


//
// VarHolderImpl<char>
//


const std::type_info& VarHolderImpl<char>::type() const
{
	return typeid(char);
}


void VarHolderImpl<char>::convert(std::string& val) const
{
	val = std::string(1, _val);
}


void VarHolderImpl<char>::appendJSON(std::string& json) const
{
	json.append(Poco::toJSON(Impl::toUTF8(_val)));
}


//
// VarHolderImpl<std::string>
//


const std::type_info& VarHolderImpl<std::string>::type() const
{
	return typeid(std::string);
}


void VarHolderImpl<std::string>::convert(bool& val) const
{
	val = parseBool(_val);
}


void VarHolderImpl<std::string>::convert(char& val) const
{
	val = firstCharOf(_val);
}


void VarHolderImpl<std::string>::convert(Poco::UTF16String& val) const
{
	Poco::UnicodeConverter::convert(_val, val);
}


void VarHolderImpl<std::string>::appendJSON(std::string& json) const
{
	json.append(Poco::toJSON(_val));
}


void VarHolderImpl<std::string>::convert(DateTime& val) const
{
	val = parseTimeValue<DateTime>(_val);
}


void VarHolderImpl<std::string>::convert(LocalDateTime& ldt) const
{
	ldt = parseTimeValue<LocalDateTime>(_val);
}


void VarHolderImpl<std::string>::convert(Timestamp& ts) const
{
	ts = parseTimeValue<Timestamp>(_val);
}


void VarHolderImpl<std::string>::convert(UUID& uuid) const
{
	uuid.parse(_val);
}


//
// VarHolderImpl<UTF16String>
//


VarHolderImpl<UTF16String>::VarHolderImpl(const char* pVal): _val(Poco::UnicodeConverter::to<UTF16String>(pVal))
{
}


const std::type_info& VarHolderImpl<UTF16String>::type() const
{
	return typeid(Poco::UTF16String);
}


void VarHolderImpl<UTF16String>::convert(Int8& val) const
{
	val = Impl::parseNumber<Int8>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(Int16& val) const
{
	val = Impl::parseNumber<Int16>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(Int32& val) const
{
	val = Impl::parseNumber<Int32>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(Int64& val) const
{
	val = Impl::parseNumber<Int64>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(UInt8& val) const
{
	val = Impl::parseNumber<UInt8>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(UInt16& val) const
{
	val = Impl::parseNumber<UInt16>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(UInt32& val) const
{
	val = Impl::parseNumber<UInt32>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(UInt64& val) const
{
	val = Impl::parseNumber<UInt64>(toStdString());
}


#ifdef POCO_INT64_IS_LONG


void VarHolderImpl<UTF16String>::convert(long long& val) const
{
	val = Impl::parseNumber<long long>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(unsigned long long& val) const
{
	val = Impl::parseNumber<unsigned long long>(toStdString());
}


#endif


void VarHolderImpl<UTF16String>::convert(bool& val) const
{
	val = parseBool(toStdString());
}


void VarHolderImpl<UTF16String>::convert(float& val) const
{
	val = Impl::parseNumber<float>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(double& val) const
{
	val = Impl::parseNumber<double>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(char& val) const
{
	val = firstCharOf(toStdString());
}


void VarHolderImpl<UTF16String>::convert(std::string& val) const
{
	UnicodeConverter::convert(_val, val);
}


void VarHolderImpl<UTF16String>::appendJSON(std::string& json) const
{
	appendStringAsJSON(json);
}


void VarHolderImpl<UTF16String>::convert(DateTime& val) const
{
	val = parseTimeValue<DateTime>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(LocalDateTime& ldt) const
{
	ldt = parseTimeValue<LocalDateTime>(toStdString());
}


void VarHolderImpl<UTF16String>::convert(Timestamp& ts) const
{
	ts = parseTimeValue<Timestamp>(toStdString());
}


std::string VarHolderImpl<UTF16String>::toStdString() const
{
	std::string str;
	UnicodeConverter::convert(_val, str);
	return str;
}


//
// VarHolderImpl of DateTime, LocalDateTime and Timestamp
//


template <Impl::IsTimeValue T>
const std::type_info& Impl::TimeVarHolder<T>::type() const
{
	return typeid(T);
}


template <Impl::IsTimeValue T>
void Impl::TimeVarHolder<T>::convert(Int64& val) const
{
	val = utcTimestamp().epochMicroseconds();
}


template <Impl::IsTimeValue T>
void Impl::TimeVarHolder<T>::convert(UInt64& val) const
{
	val = Impl::convertNumber<UInt64>(utcTimestamp().epochMicroseconds());
}


#ifdef POCO_INT64_IS_LONG


template <Impl::IsTimeValue T>
void Impl::TimeVarHolder<T>::convert(long long& val) const
{
	val = utcTimestamp().epochMicroseconds();
}


template <Impl::IsTimeValue T>
void Impl::TimeVarHolder<T>::convert(unsigned long long& val) const
{
	val = Impl::convertNumber<unsigned long long>(utcTimestamp().epochMicroseconds());
}


#endif


template <Impl::IsTimeValue T>
void Impl::TimeVarHolder<T>::convert(std::string& val) const
{
	if constexpr (std::is_same_v<T, Timestamp>)
	{
		DateTime dateTime;
		Impl::timeFromEpochMicroseconds(_val.epochMicroseconds(), dateTime);
		val = formatTimeValue(dateTime);
	}
	else
	{
		val = formatTimeValue(_val);
	}
}


template <Impl::IsTimeValue T>
void Impl::TimeVarHolder<T>::appendJSON(std::string& json) const
{
	appendStringAsJSON(json);
}


template <Impl::IsTimeValue T>
void Impl::TimeVarHolder<T>::convert(DateTime& val) const
{
	// A Timestamp, and the UTC time of a LocalDateTime near the end of the range of DateTime, can be outside it.
	if constexpr (std::is_same_v<T, DateTime>)
		val = _val;
	else
		Impl::timeFromEpochMicroseconds(utcTimestamp().epochMicroseconds(), val);
}


template <Impl::IsTimeValue T>
void Impl::TimeVarHolder<T>::convert(LocalDateTime& ldt) const
{
	if constexpr (std::is_same_v<T, LocalDateTime>)
		ldt = _val;
	else
		Impl::timeFromEpochMicroseconds(utcTimestamp().epochMicroseconds(), ldt);
}


template <Impl::IsTimeValue T>
void Impl::TimeVarHolder<T>::convert(Timestamp& ts) const
{
	ts = utcTimestamp();
}


template <Impl::IsTimeValue T>
Timestamp Impl::TimeVarHolder<T>::utcTimestamp() const
{
	if constexpr (std::is_same_v<T, Timestamp>)
		return _val;
	else if constexpr (std::is_same_v<T, LocalDateTime>)
		return Timestamp::fromUtcTime(_val.utcTime());
	else
		return _val.timestamp();
}


//
// VarHolderImpl<UUID>
//


const std::type_info& VarHolderImpl<UUID>::type() const
{
	return typeid(UUID);
}


void VarHolderImpl<UUID>::convert(std::string& val) const
{
	val = _val.toString();
}


void VarHolderImpl<UUID>::appendJSON(std::string& json) const
{
	appendStringAsJSON(json);
}


void VarHolderImpl<UUID>::convert(UUID& val) const
{
	val = _val;
}


//
// Explicit instantiations of the time holders
//
// They follow the out-of-line members of the time holders, which an explicit
// instantiation definition instantiates only if they are defined before it.
// The other instantiations are in VarHolderInstantiations.cpp.


#define POCO_DEFINE_TIME_HOLDER(...) Foundation_DEFINE_INSTANTIATION(Impl::TimeVarHolder<__VA_ARGS__>)


POCO_VAR_TIME_TYPES(POCO_DEFINE_TIME_HOLDER)


#undef POCO_DEFINE_TIME_HOLDER


} // namespace Poco::Dynamic
