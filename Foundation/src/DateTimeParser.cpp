//
// DateTimeParser.cpp
//
// Library: Foundation
// Package: DateTime
// Module:  DateTimeParser
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/DateTimeParser.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/Ascii.h"
#include "Poco/NumberParser.h"
#include "Poco/NumericString.h"
#include "Poco/String.h"
#include <initializer_list>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>

namespace {
	using ParseIter = std::string::const_iterator;

	constexpr std::string_view INVALID_DATE_TIME = "Invalid DateTimeString: ";
	constexpr int ANY_NUMBER_OF_DIGITS = std::numeric_limits<int>::max();


	[[nodiscard]] bool failed(std::string* pError, std::initializer_list<std::string_view> parts)
		/// Returns false. Joins the parts to the error text, if pError is not null.
	{
		if (pError != nullptr)
		{
			pError->clear();
			for (const auto part: parts) pError->append(part);
		}
		return false;
	}


	[[nodiscard]] bool failedWithName(std::string* pError, std::string_view message, std::string_view name)
		/// Like failed(), with the text that SyntaxException(message, name) has.
	{
		return name.empty() ? failed(pError, {message}) : failed(pError, {message, ": ", name});
	}


	[[nodiscard]] ParseIter skipNonDigits(ParseIter it, ParseIter end)
	{
		while (it != end && !Poco::Ascii::isDigit(*it))
		{
			++it;
		}
		return it;
	}


	[[nodiscard]] ParseIter skipDigits(ParseIter it, ParseIter end)
	{
		while (it != end && Poco::Ascii::isDigit(*it))
		{
			++it;
		}
		return it;
	}


	[[nodiscard]] bool tryParseNumberN(ParseIter& it, ParseIter end, int n, int& number)
		/// Parses a number of at most n digits and moves it past them. Returns
		/// false if there is no digit or if the number does not fit.
	{
		const ParseIter itStart = it;
		for (int i = 0; it != end && i < n && Poco::Ascii::isDigit(*it); ++i) ++it;
		const std::string_view digits(itStart, it);
		return Poco::strToInt(digits.data(), digits.data() + digits.size(), number, Poco::NumberParser::NUM_BASE_DEC);
	}


	[[nodiscard]] int parseFractionalN(ParseIter& it, ParseIter end, int n)
		/// Parses at most n digits after a decimal point. Returns the
		/// fraction in units of the n-th decimal place.
	{
		const ParseIter itStart = it;
		int number = 0;
		if (!tryParseNumberN(it, end, n, number)) return 0;
		for (auto digits = it - itStart; digits < n; ++digits) number *= 10;
		return number;
	}
}

namespace Poco {


namespace {


[[nodiscard]] bool tryParseTZD(ParseIter& it, const ParseIter& end, int& tzd, std::string* pError);
[[nodiscard]] bool tryParseMonth(ParseIter& it, const ParseIter& end, int& month, std::string* pError);
[[nodiscard]] bool tryParseAMPM(ParseIter& it, const ParseIter& end, int& hour, std::string* pError);


[[nodiscard]] bool tryParseDateTime(
	const std::string& fmt,
	const std::string& dtStr,
	const std::string& str,
	DateTime& dateTime,
	int& timeZoneDifferential,
	std::string* pError)
	/// Parses str, which is dtStr without the surrounding white space.
	/// Changes dateTime and timeZoneDifferential only if it returns true.
{
	int year   = 0;
	int month  = 0;
	int day    = 0;
	int hour   = 0;
	int minute = 0;
	int second = 0;
	int millis = 0;
	int micros = 0;
	int tzd    = 0;

	bool dayParsed = false;
	bool monthParsed = false;

	std::string::const_iterator it   = str.begin();
	std::string::const_iterator end  = str.end();
	std::string::const_iterator itf  = fmt.begin();
	std::string::const_iterator endf = fmt.end();

	const auto parseNumber = [&](int n, int& number)
	{
		const ParseIter itStart = it;
		if (tryParseNumberN(it, end, n, number)) return true;
		if (it == itStart)
			return failed(pError, {INVALID_DATE_TIME, dtStr, ", No number found to parse"});
		return failed(pError, {INVALID_DATE_TIME, dtStr, ", invalid number: ", std::string_view(itStart, it)});
	};

	// %S optionally swallows '.NNN'/',NNN' so a trailing %z can still reach
	// the timezone designator, but only when the format does not capture the
	// fractional itself via %c/%i/%F/%s.
	bool fmtHasFracSpec = false;
	for (auto p = fmt.begin(); p + 1 < fmt.end(); ++p)
	{
		if (*p == '%')
		{
			char n = *(p + 1);
			if (n == 'c' || n == 'i' || n == 'F' || n == 's')
			{
				fmtHasFracSpec = true;
				break;
			}
		}
	}

	while (itf != endf && it != end)
	{
		if (*itf == '%')
		{
			if (++itf != endf)
			{
				switch (*itf)
				{
				case 'w': // Weekday, abbreviated
				case 'W': // Weekday
					while (it != end && Ascii::isSpace(*it)) ++it;
					while (it != end && Ascii::isAlpha(*it)) ++it;
					break;
				case 'b':
				case 'B':
					if (!tryParseMonth(it, end, month, pError)) return false;
					monthParsed = true;
					break;
				case 'd':
				case 'e':
				case 'f':
					it = skipNonDigits(it, end);
					if (!parseNumber(2, day)) return false;
					dayParsed = true;
					break;
				case 'm':
				case 'n':
				case 'o':
					it = skipNonDigits(it, end);
					if (!parseNumber(2, month)) return false;
					monthParsed = true;
					break;
				case 'y':
					it = skipNonDigits(it, end);
					if (!parseNumber(2, year)) return false;
					if (year >= 69)
						year += 1900;
					else
						year += 2000;
					break;
				case 'Y':
					it = skipNonDigits(it, end);
					if (!parseNumber(4, year)) return false;
					break;
				case 'r':
					it = skipNonDigits(it, end);
					if (!parseNumber(ANY_NUMBER_OF_DIGITS, year)) return false;

					if (year < 1000)
					{
						if (year >= 69)
							year += 1900;
						else
							year += 2000;
					}
					break;
				case 'H':
				case 'h':
					it = skipNonDigits(it, end);
					if (!parseNumber(2, hour)) return false;
					break;
				case 'a':
				case 'A':
					if (!tryParseAMPM(it, end, hour, pError)) return false;
					break;
				case 'M':
					it = skipNonDigits(it, end);
					if (!parseNumber(2, minute)) return false;
					break;
				case 'S':
					it = skipNonDigits(it, end);
					if (!parseNumber(2, second)) return false;
					// Consume optional fractional seconds ('.NNN' or ',NNN') so that a
					// subsequent %z specifier can reach the timezone designator.
					// A decimal point/comma not followed by a digit is an error.
					// Skipped when the format captures the fractional itself via
					// %c/%i/%F/%s -- those specifiers must see the digits.
					if (!fmtHasFracSpec && it != end && (*it == '.' || *it == ','))
					{
						++it;
						if (it == end || !Ascii::isDigit(*it))
						{
							return failed(pError, {INVALID_DATE_TIME, dtStr, ", missing fractional digits"});
						}
						it = skipDigits(it, end);
					}
					break;
				case 's':
					it = skipNonDigits(it, end);
					if (!parseNumber(2, second)) return false;

					if (it != end && (*it == '.' || *it == ','))
					{
						++it;

						if (it != end && !Ascii::isDigit(*it))
						{
							return failed(pError, {INVALID_DATE_TIME, dtStr, ", missing millisecond"});
						}
						
						millis = parseFractionalN(it, end, 3);
						micros = parseFractionalN(it, end, 3);
						it = skipDigits(it, end);
					}
					break;
				case 'i':
					it = skipNonDigits(it, end);
					if (!parseNumber(3, millis)) return false;
					break;
				case 'c':
					it = skipNonDigits(it, end);
					if (!parseNumber(2, millis)) return false;
					millis *= 10;
					break;
				case 'F':
					it = skipNonDigits(it, end);
					if (!parseNumber(3, millis)) return false;
					if (!parseNumber(3, micros)) return false;
					it = skipDigits(it, end);
					break;
				case 'z':
				case 'Z':
					if (!tryParseTZD(it, end, tzd, pError)) return false;
					break;
				}
				++itf;
			}
		}
		else
		{
			// Match literal characters from format against input
			if (Ascii::isSpace(*itf))
			{
				// Whitespace in format: skip whitespace in both
				while (itf != endf && Ascii::isSpace(*itf)) ++itf;
				while (it != end && Ascii::isSpace(*it)) ++it;
			}
			else if (it != end && *it == *itf)
			{
				// Non-whitespace literal matches - advance both
				++it;
				++itf;
			}
			else
			{
				// Literal doesn't match - just skip format char (lenient mode for backwards compatibility)
				++itf;
			}
		}
	}
	// Skip trailing whitespace
	while (it != end && Ascii::isSpace(*it)) ++it;
	// Check for unconsumed input
	if (it != end)
		return failed(pError, {INVALID_DATE_TIME, dtStr, ", unexpected trailing characters"});
	if (!monthParsed) month = 1;
	if (!dayParsed) day = 1;
	if (DateTime::isValid(year, month, day, hour, minute, second, millis, micros))
		dateTime.assign(year, month, day, hour, minute, second, millis, micros);
	else
		return failed(pError, {"date/time component out of range"});

	timeZoneDifferential = tzd;
	return true;
}


} // namespace


void DateTimeParser::parse(const std::string& fmt, const std::string& dtStr, DateTime& dateTime, int& timeZoneDifferential)
{
	const auto str = Poco::trim(dtStr);

	if (fmt.empty() || str.empty())
	{
		throw SyntaxException(std::string(INVALID_DATE_TIME) + dtStr);
	}
	else if (DateTimeFormat::hasFormat(fmt) && !DateTimeFormat::isValid(str))
	{
		throw SyntaxException(std::string(INVALID_DATE_TIME) + dtStr);
	}

	std::string error;
	if (!tryParseDateTime(fmt, dtStr, str, dateTime, timeZoneDifferential, &error))
		throw SyntaxException(error);
}


DateTime DateTimeParser::parse(const std::string& fmt, const std::string& str, int& timeZoneDifferential)
{
	DateTime result;
	parse(fmt, str, result, timeZoneDifferential);
	return result;
}


bool DateTimeParser::tryParse(const std::string& fmt, const std::string& str, DateTime& dateTime, int& timeZoneDifferential)
{
	const auto trimmed = Poco::trim(str);
	if (fmt.empty() || trimmed.empty()) return false;

	DateTime result(dateTime);
	int tzd = 0;
	if (!tryParseDateTime(fmt, str, trimmed, result, tzd, nullptr)) return false;

	try
	{
		// isValid() takes longer than the parser, so it is called last. It throws
		// if the text exceeds a limit of the regular expression library.
		if (DateTimeFormat::hasFormat(fmt) && !DateTimeFormat::isValid(trimmed)) return false;
	}
	catch (const Exception&)
	{
		return false;
	}

	dateTime = result;
	timeZoneDifferential = tzd;
	return true;
}


void DateTimeParser::parse(const std::string& str, DateTime& dateTime, int& timeZoneDifferential)
{
	if (!tryParse(str, dateTime, timeZoneDifferential))
		throw SyntaxException("Unsupported or invalid date/time format");
}


DateTime DateTimeParser::parse(const std::string& str, int& timeZoneDifferential)
{
	DateTime result;
	if (tryParse(str, result, timeZoneDifferential))
		return result;
	else
		throw SyntaxException("Unsupported or invalid date/time format");
}


bool DateTimeParser::tryParse(const std::string& dtStr, DateTime& dateTime, int& timeZoneDifferential)
{
	const auto str = Poco::trim(dtStr);

	if (str.length() < 4) return false;

	if (str[3] == ',')
		return tryParse("%w, %e %b %r %H:%M:%S %Z", str, dateTime, timeZoneDifferential);
	else if (str[3] == ' ')
		return tryParse(DateTimeFormat::ASCTIME_FORMAT, str, dateTime, timeZoneDifferential);
	else if (str.find(',') < 10)
		return tryParse("%W, %e %b %r %H:%M:%S %Z", str, dateTime, timeZoneDifferential);
	else if (Ascii::isDigit(str[0]))
	{
		if (str.find(' ') != std::string::npos || str.length() == 10)
			return tryParse(DateTimeFormat::SORTABLE_FORMAT, str, dateTime, timeZoneDifferential);
		else if (str.find('.') != std::string::npos || str.find(',') != std::string::npos)
			return tryParse(DateTimeFormat::ISO8601_FRAC_FORMAT, str, dateTime, timeZoneDifferential);
		else
			return tryParse(DateTimeFormat::ISO8601_FORMAT, str, dateTime, timeZoneDifferential);
	}
	else return false;
}


namespace {


bool tryParseTZD(ParseIter& it, const ParseIter& end, int& tzd, std::string* pError)
{
	struct Zone
	{
		const char* designator;
		int         timeZoneDifferential;
		bool        allowsDifference;
	};

	static const Zone zones[] =
	{
		{"Z",           0, true},
		{"UT",          0, true},
		{"GMT",         0, true},
		{"BST",    1*3600, false},
		{"IST",    1*3600, false},
		{"WET",         0, false},
		{"WEST",   1*3600, false},
		{"CET",    1*3600, false},
		{"CEST",   2*3600, false},
		{"EET",    2*3600, false},
		{"EEST",   3*3600, false},
		{"MSK",    3*3600, false},
		{"MSD",    4*3600, false},
		{"NST",   -3*3600-1800, false},
		{"NDT",   -2*3600-1800, false},
		{"AST",   -4*3600, false},
		{"ADT",   -3*3600, false},
		{"EST",   -5*3600, false},
		{"EDT",   -4*3600, false},
		{"CST",   -6*3600, false},
		{"CDT",   -5*3600, false},
		{"MST",   -7*3600, false},
		{"MDT",   -6*3600, false},
		{"PST",   -8*3600, false},
		{"PDT",   -7*3600, false},
		{"AKST",  -9*3600, false},
		{"AKDT",  -8*3600, false},
		{"HST",  -10*3600, false},
		{"AEST",  10*3600, false},
		{"AEDT",  11*3600, false},
		{"ACST",   9*3600+1800, false},
		{"ACDT",  10*3600+1800, false},
		{"AWST",   8*3600, false},
		{"AWDT",   9*3600, false}
	};

	tzd = 0;
	while (it != end && Ascii::isSpace(*it)) ++it;
	const Zone* zone = nullptr;
	std::string designator;
	if (it != end)
	{
		if (Ascii::isAlpha(*it))
		{
			designator += *it++;
			if (it != end && Ascii::isAlpha(*it)) designator += *it++;
			if (it != end && Ascii::isAlpha(*it)) designator += *it++;
			if (it != end && Ascii::isAlpha(*it)) designator += *it++;
			for (const auto& knownZone: zones)
			{
				if (designator == knownZone.designator)
				{
					zone = &knownZone;
					tzd = zone->timeZoneDifferential;
					break;
				}
			}
		}
		if (!designator.empty() && zone == nullptr)
			return failed(pError, {"Unknown timezone designator ", designator});

		if (it != end && (*it == '+' || *it == '-'))
		{
			// Time difference is allowed only for some timezone designators in general
			// Some formats prevent even that with regular expression
			if (zone != nullptr && !zone->allowsDifference)
				return failed(pError, {"Timezone does not allow difference ", zone->designator});

			int sign = *it == '+' ? 1 : -1;
			++it;
			int hours = 0;
			if (!tryParseNumberN(it, end, 2, hours))
				return failed(pError, {"Timezone invalid number: hours"});
			if (hours < 0 || hours > 23)
				return failed(pError, {"Timezone difference hours out of range"});
			if (it != end && *it == ':') ++it;
			int minutes = 0;
			if (!tryParseNumberN(it, end, 2, minutes))
				return failed(pError, {"Timezone invalid number: minutes"});
			if (minutes < 0 || minutes > 59)
				return failed(pError, {"Timezone difference minutes out of range"});
			tzd += sign*(hours*3600 + minutes*60);
		}
	}
	return true;
}


} // namespace


int DateTimeParser::parseTZD(std::string::const_iterator& it, const std::string::const_iterator& end)
{
	int tzd = 0;
	std::string error;
	if (!tryParseTZD(it, end, tzd, &error)) throw SyntaxException(error);
	return tzd;
}


namespace {


bool tryParseMonth(ParseIter& it, const ParseIter& end, int& month, std::string* pError)
{
	std::string name;
	while (it != end && (Ascii::isSpace(*it) || Ascii::isPunct(*it))) ++it;
	bool isFirst = true;
	while (it != end && Ascii::isAlpha(*it))
	{
		char ch = (*it++);
		if (isFirst) { name += static_cast<char>(Ascii::toUpper(ch)); isFirst = false; }
		else name += static_cast<char>(Ascii::toLower(ch));
	}
	if (name.length() < 3) return failedWithName(pError, "Month name must be at least three characters long", name);
	for (int i = 0; i < 12; ++i)
	{
		if (DateTimeFormat::MONTH_NAMES[i].starts_with(name))
		{
			month = i + 1;
			return true;
		}
	}
	return failedWithName(pError, "Not a valid month name", name);
}


} // namespace


int DateTimeParser::parseMonth(std::string::const_iterator& it, const std::string::const_iterator& end)
{
	int month = 0;
	std::string error;
	if (!tryParseMonth(it, end, month, &error)) throw SyntaxException(error);
	return month;
}


int DateTimeParser::parseDayOfWeek(std::string::const_iterator& it, const std::string::const_iterator& end)
{
	std::string dow;
	while (it != end && (Ascii::isSpace(*it) || Ascii::isPunct(*it))) ++it;
	bool isFirst = true;
	while (it != end && Ascii::isAlpha(*it))
	{
		char ch = (*it++);
		if (isFirst) { dow += static_cast<char>(Ascii::toUpper(ch)); isFirst = false; }
		else dow += static_cast<char>(Ascii::toLower(ch));
	}
	if (dow.length() < 3) throw SyntaxException("Weekday name must be at least three characters long", dow);
	for (int i = 0; i < 7; ++i)
	{
		if (DateTimeFormat::WEEKDAY_NAMES[i].starts_with(dow))
			return i;
	}
	throw SyntaxException("Not a valid weekday name", dow);
}


namespace {


bool tryParseAMPM(ParseIter& it, const ParseIter& end, int& hour, std::string* pError)
{
	std::string ampm;
	while (it != end && (Ascii::isSpace(*it) || Ascii::isPunct(*it))) ++it;
	while (it != end && Ascii::isAlpha(*it))
	{
		char ch = (*it++);
		ampm += static_cast<char>(Ascii::toUpper(ch));
	}
	if (ampm == "AM")
	{
		if (hour == 12)
			hour = 0;
	}
	else if (ampm == "PM")
	{
		if (hour < 12)
			hour += 12;
	}
	else return failedWithName(pError, "Not a valid AM/PM designator", ampm);
	return true;
}


} // namespace


int DateTimeParser::parseAMPM(std::string::const_iterator& it, const std::string::const_iterator& end, int hour)
{
	std::string error;
	if (!tryParseAMPM(it, end, hour, &error)) throw SyntaxException(error);
	return hour;
}


} // namespace Poco
