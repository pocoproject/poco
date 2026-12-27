//
// NumberParser.h
//
// Library: Foundation
// Package: Core
// Module:  NumberParser
//
// Definition of the NumberParser class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_NumberParser_INCLUDED
#define Foundation_NumberParser_INCLUDED


#include "Poco/Foundation.h"
#include <string>
#include <limits>


namespace Poco {


class Foundation_API NumberParser
	/// The NumberParser class provides static methods
	/// for parsing numbers out of strings.
	///
	/// All methods that parse a number follow the same rules:
	///
	///   - Leading whitespace is skipped. Trailing whitespace is accepted only by
	///     parseFloat() and tryParseFloat(); Poco::trim() or Poco::trimInPlace()
	///     can be used to remove it before an integer is parsed.
	///   - Decimal integers and the integer part of floating-point numbers may contain
	///     thousand separators between groups of three digits ("1,000", "12,345.5"), which
	///     are skipped; a separator in another position makes the number invalid ("1,5").
	///     Hexadecimal and octal numbers do not accept them.
	///   - A floating-point number may end with one 'f' suffix after a digit or the decimal
	///     point, as the C literal 1.5f; an 'f' anywhere else makes it invalid. An integer
	///     takes no suffix.
	///   - A number may have one '+' sign before its digits.
	///   - Text of white space only, or a thousand separator alone, is not a number.
	///   - A floating-point number below the range of double parses as zero; one above it is
	///     invalid: parseFloat() throws a SyntaxException, tryParseFloat() returns false.
	///   - The separators are the arguments, not those of the locale, and the result
	///     does not depend on LC_NUMERIC.
{
public:
	static constexpr unsigned short NUM_BASE_OCT = 010;
	static constexpr unsigned short NUM_BASE_DEC = 10;
	static constexpr unsigned short NUM_BASE_HEX = 0x10;

	[[nodiscard]] static int parse(const std::string& s, char thousandSeparator = ',');
		/// Parses an integer value in decimal notation from the given string.
		/// Throws a SyntaxException if the string does not hold a number in decimal notation.

	[[nodiscard]] static bool tryParse(const std::string& s, int& value, char thousandSeparator = ',');
		/// Parses an integer value in decimal notation from the given string.
		/// Returns true if a valid integer has been found, false otherwise.
		/// If parsing was not successful, value is not changed.

	[[nodiscard]] static unsigned int parseUnsigned(const std::string& s, char thousandSeparator = ',');
		/// Parses an unsigned integer value in decimal notation from the given string.
		/// Throws a SyntaxException if the string does not hold a number in decimal notation.

	[[nodiscard]] static bool tryParseUnsigned(const std::string& s, unsigned& value, char thousandSeparator = ',');
		/// Parses an unsigned integer value in decimal notation from the given string.
		/// Returns true if a valid integer has been found, false otherwise.
		/// If parsing was not successful, value is not changed.

	[[nodiscard]] static unsigned int parseHex(const std::string& s);
		/// Parses an integer value in hexadecimal notation from the given string.
		/// Throws a SyntaxException if the string does not hold a number in
		/// hexadecimal notation.

	[[nodiscard]] static bool tryParseHex(const std::string& s, unsigned& value);
		/// Parses an unsigned integer value in hexadecimal notation from the given string.
		/// Returns true if a valid integer has been found, false otherwise.
		/// If parsing was not successful, value is not changed.

	[[nodiscard]] static unsigned int parseOct(const std::string& s);
		/// Parses an integer value in octal notation from the given string.
		/// Throws a SyntaxException if the string does not hold a number in
		/// hexadecimal notation.

	[[nodiscard]] static bool tryParseOct(const std::string& s, unsigned& value);
		/// Parses an unsigned integer value in octal notation from the given string.
		/// Returns true if a valid integer has been found, false otherwise.
		/// If parsing was not successful, value is not changed.

#if defined(POCO_HAVE_INT64)

	[[nodiscard]] static Int64 parse64(const std::string& s, char thousandSeparator = ',');
		/// Parses a 64-bit integer value in decimal notation from the given string.
		/// Throws a SyntaxException if the string does not hold a number in decimal notation.

	[[nodiscard]] static bool tryParse64(const std::string& s, Int64& value, char thousandSeparator = ',');
		/// Parses a 64-bit integer value in decimal notation from the given string.
		/// Returns true if a valid integer has been found, false otherwise.
		/// If parsing was not successful, value is not changed.

	[[nodiscard]] static UInt64 parseUnsigned64(const std::string& s, char thousandSeparator = ',');
		/// Parses an unsigned 64-bit integer value in decimal notation from the given string.
		/// Throws a SyntaxException if the string does not hold a number in decimal notation.

	[[nodiscard]] static bool tryParseUnsigned64(const std::string& s, UInt64& value, char thousandSeparator = ',');
		/// Parses an unsigned 64-bit integer value in decimal notation from the given string.
		/// Returns true if a valid integer has been found, false otherwise.
		/// If parsing was not successful, value is not changed.

	[[nodiscard]] static UInt64 parseHex64(const std::string& s);
		/// Parses a 64 bit-integer value in hexadecimal notation from the given string.
		/// Throws a SyntaxException if the string does not hold a number in hexadecimal notation.

	[[nodiscard]] static bool tryParseHex64(const std::string& s, UInt64& value);
		/// Parses an unsigned 64-bit integer value in hexadecimal notation from the given string.
		/// Returns true if a valid integer has been found, false otherwise.
		/// If parsing was not successful, value is not changed.

	[[nodiscard]] static UInt64 parseOct64(const std::string& s);
		/// Parses a 64 bit-integer value in octal notation from the given string.
		/// Throws a SyntaxException if the string does not hold a number in hexadecimal notation.

	[[nodiscard]] static bool tryParseOct64(const std::string& s, UInt64& value);
		/// Parses an unsigned 64-bit integer value in octal notation from the given string.
		/// Returns true if a valid integer has been found, false otherwise.
		/// If parsing was not successful, value is not changed.

#endif // defined(POCO_HAVE_INT64)

	[[nodiscard]] static double parseFloat(const std::string& s, char decimalSeparator = '.', char thousandSeparator = ',');
		/// Parses a double value in decimal floating point notation
		/// from the given string.
		/// Throws a SyntaxException if the string does not hold a floating-point
		/// number in decimal notation.

	[[nodiscard]] static bool tryParseFloat(const std::string& s, double& value, char decimalSeparator = '.', char thousandSeparator = ',');
		/// Parses a double value in decimal floating point notation
		/// from the given string.
		/// Returns true if a valid floating point number has been found,
		/// false otherwise.
		/// If parsing was not successful, value is undefined.

	[[nodiscard]] static bool parseBool(const std::string& s);
		/// Parses a bool value in decimal or string notation
		/// from the given string.
		/// Valid forms are: "0", "1", "true", "on", false", "yes", "no", "off".
		/// String forms are NOT case sensitive.
		/// Throws a SyntaxException if the string does not hold a valid bool number

	[[nodiscard]] static bool tryParseBool(const std::string& s, bool& value);
		/// Parses a bool value in decimal or string notation
		/// from the given string.
		/// Valid forms are: "0", "1", "true", "on", false", "yes", "no", "off".
		/// String forms are NOT case sensitive.
		/// Returns true if a valid bool number has been found,
		/// false otherwise.
		/// If parsing was not successful, value is undefined.
};


} // namespace Poco


#endif // Foundation_NumberParser_INCLUDED
