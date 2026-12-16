//
// DecimalParser.h
//
// Library: BSON
// Package: BSON
// Module:  DecimalParser
//
// The constexpr parser of the string form of a Decimal128 value.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_DecimalParser_INCLUDED
#define BSON_DecimalParser_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/Types.h"
#include <algorithm>
#include <cstddef>
#include <string_view>


namespace Poco::BSON::Impl {


inline constexpr Poco::Int64 EXPONENT_SATURATION = 100000000000000000;
	/// Above this, the exponent in the text of a number is no longer computed: no coefficient
	/// that a text can hold brings it into range, and every sum stays within Int64.

[[nodiscard]] constexpr Poco::Int64 saturatedExponent(std::string_view text) noexcept;
	/// Returns the exponent text, an optional sign and decimal digits, as a number whose
	/// magnitude saturates above EXPONENT_SATURATION.


class DecimalParser
	/// Parses the string form of a Decimal128 value at compile time or run time.
	/// Used by Decimal128::fromString(): no part of the public interface.
{
public:
	DecimalParser() = delete;

	enum class Error
		/// What parse() rejected.
	{
		NONE,                    /// nothing: the text is a value
		EMPTY,                   /// the text is empty
		MISSING_DIGITS,          /// the text is only a sign
		JUNK_AFTER_NAN,          /// characters follow NaN
		JUNK_AFTER_INFINITY,     /// characters follow Inf or Infinity
		MULTIPLE_POINTS,         /// a second decimal point
		INVALID_CHARACTER,       /// a character that is no digit, point or exponent indicator
		NO_DIGITS,               /// no digit before the exponent
		MISSING_EXPONENT_DIGITS, /// no digit after the exponent indicator and its sign
		INVALID_EXPONENT,        /// a character in the exponent that is no digit
		TOO_MANY_DIGITS,         /// more than 34 significant digits, of which a removed one is not 0
		EXPONENT_TOO_SMALL,      /// below the smallest exponent, and a removed digit is not 0
		VALUE_TOO_LARGE          /// above the largest finite Decimal128
	};

	struct Result
		/// The result of parse().
	{
		Error error = Error::NONE;
		Poco::UInt64 low = 0;  /// 0 unless error is NONE
		Poco::UInt64 high = 0; /// 0 unless error is NONE
	};

	[[nodiscard]] static constexpr Result parse(std::string_view text) noexcept;
		/// Parses a numeric string of the BSON Decimal128 specification: an optional sign,
		/// then NaN, Inf or Infinity in any case, or digits with an optional decimal point
		/// and an optional exponent ("E" or "e", optional sign, digits).
		///
		/// A value whose exponent is out of range is clamped: zeros are appended to the
		/// coefficient, or trailing zeros removed from it, as far as the value stays exact.
		/// The exponent of a zero is clamped to the range. A value that needs rounding
		/// gives TOO_MANY_DIGITS or EXPONENT_TOO_SMALL, a value above the largest finite
		/// Decimal128 VALUE_TOO_LARGE. The other errors are syntax errors.

private:
	[[nodiscard]] static constexpr bool startsWithKeyword(std::string_view text, std::string_view keyword) noexcept;
		/// Returns true if text starts with keyword, which is in lower case, in any case.

	[[nodiscard]] static constexpr std::string_view skipLeadingZeros(std::string_view digits) noexcept;
		/// Returns digits without its leading zeros.

	[[nodiscard]] static constexpr Poco::Int64 countTrailingZeros(std::string_view digits) noexcept;
		/// Returns the number of zeros at the end of digits.

	static constexpr void multiplyAdd(Poco::UInt64& high, Poco::UInt64& low, unsigned digit) noexcept;
		/// Sets the 128-bit value high:low to its tenfold plus digit. The value stays below 10^34.

	[[nodiscard]] static constexpr Error parseExponent(std::string_view text, Poco::Int64& exponent) noexcept;
		/// Parses the exponent after the exponent indicator into exponent; its magnitude
		/// saturates above EXPONENT_SATURATION.

	[[nodiscard]] static constexpr Poco::UInt64 exponentBits(Poco::Int64 exponent) noexcept;
		/// Returns the biased exponent, which is in range, at its position in the high half.

	[[nodiscard]] static constexpr Result encode(
		std::string_view integer,
		std::string_view fraction,
		Poco::Int64 count,
		Poco::Int64 appendedZeros,
		Poco::UInt64 highBits) noexcept;
		/// Returns the first count digits of integer and fraction, followed by appendedZeros
		/// zeros, as the coefficient, with highBits (sign and exponent) set in the high half.
		/// The coefficient has at most 34 digits.

	[[nodiscard]] static constexpr Result parseFinite(std::string_view text, Poco::UInt64 sign) noexcept;
		/// Parses the text after the sign as a finite number; rounds exactly and clamps the
		/// exponent as the specification requires.
};


//
// inlines
//
constexpr Poco::Int64 saturatedExponent(std::string_view text) noexcept
{
	const bool negative = text.starts_with('-');
	if (negative || text.starts_with('+')) text.remove_prefix(1);
	Poco::Int64 magnitude = 0;
	for (const char c: text)
	{
		if (magnitude <= EXPONENT_SATURATION)
			magnitude = magnitude * 10 + (c - '0');
	}
	return negative ? -magnitude : magnitude;
}


constexpr DecimalParser::Result DecimalParser::parse(std::string_view text) noexcept
{
	using enum Error;
	if (text.empty())
		return {.error = EMPTY};

	const bool negative = text.starts_with('-');
	if (negative || text.starts_with('+')) text.remove_prefix(1);
	if (text.empty())
		return {.error = MISSING_DIGITS};
	const Poco::UInt64 sign = negative ? Decimal128::SIGN_MASK : 0;

	constexpr std::string_view NAN_KEYWORD = "nan";
	constexpr std::string_view INF_KEYWORD = "inf";
	constexpr std::string_view INFINITY_KEYWORD = "infinity";
	if (startsWithKeyword(text, NAN_KEYWORD))
	{
		if (text.size() != NAN_KEYWORD.size())
			return {.error = JUNK_AFTER_NAN};
		return {.high = Decimal128::NAN_HIGH | sign};
	}
	if (startsWithKeyword(text, INF_KEYWORD))
	{
		const std::size_t length = startsWithKeyword(text, INFINITY_KEYWORD) ? INFINITY_KEYWORD.size() : INF_KEYWORD.size();
		if (text.size() != length)
			return {.error = JUNK_AFTER_INFINITY};
		return {.high = Decimal128::INFINITY_HIGH | sign};
	}
	return parseFinite(text, sign);
}


constexpr bool DecimalParser::startsWithKeyword(std::string_view text, std::string_view keyword) noexcept
{
	constexpr char LOWER_CASE_BIT = 0x20;
	// Only the letter of the keyword and its upper case form give the letter with the bit set.
	const auto withLowerCaseBit = [](char c) { return static_cast<char>(c | LOWER_CASE_BIT); };
	return std::ranges::equal(text.substr(0, keyword.size()), keyword, {}, withLowerCaseBit);
}


constexpr std::string_view DecimalParser::skipLeadingZeros(std::string_view digits) noexcept
{
	const std::size_t first = digits.find_first_not_of('0');
	return first == std::string_view::npos ? std::string_view() : digits.substr(first);
}


constexpr Poco::Int64 DecimalParser::countTrailingZeros(std::string_view digits) noexcept
{
	const std::size_t last = digits.find_last_not_of('0');
	const std::size_t zeros = last == std::string_view::npos ? digits.size() : digits.size() - last - 1;
	return static_cast<Poco::Int64>(zeros);
}


constexpr void DecimalParser::multiplyAdd(Poco::UInt64& high, Poco::UInt64& low, unsigned digit) noexcept
{
	constexpr Poco::UInt64 LOWER_32_BITS = 0xFFFFFFFF;
	const Poco::UInt64 lowerPart = (low & LOWER_32_BITS) * 10 + digit;
	const Poco::UInt64 upperPart = (low >> 32) * 10 + (lowerPart >> 32);
	low = (upperPart << 32) | (lowerPart & LOWER_32_BITS);
	high = high * 10 + (upperPart >> 32);
}


constexpr DecimalParser::Error DecimalParser::parseExponent(std::string_view text, Poco::Int64& exponent) noexcept
{
	using enum Error;
	std::string_view digits = text;
	if (digits.starts_with('-') || digits.starts_with('+')) digits.remove_prefix(1);
	if (digits.empty()) return MISSING_EXPONENT_DIGITS;
	if (digits.find_first_not_of("0123456789") != std::string_view::npos) return INVALID_EXPONENT;

	exponent = saturatedExponent(text);
	return NONE;
}


constexpr Poco::UInt64 DecimalParser::exponentBits(Poco::Int64 exponent) noexcept
{
	return static_cast<Poco::UInt64>(exponent + Decimal128::EXPONENT_BIAS) << Decimal128::EXPONENT_SHIFT;
}


constexpr DecimalParser::Result DecimalParser::encode(
	std::string_view integer,
	std::string_view fraction,
	Poco::Int64 count,
	Poco::Int64 appendedZeros,
	Poco::UInt64 highBits) noexcept
{
	Poco::UInt64 high = 0;
	Poco::UInt64 low = 0;
	const auto appendDigits = [&high, &low](std::string_view part)
	{
		for (const char c: part)
			multiplyAdd(high, low, static_cast<unsigned>(c - '0'));
	};
	const auto digits = static_cast<std::size_t>(count);
	const std::string_view integerDigits = integer.substr(0, digits);
	appendDigits(integerDigits);
	appendDigits(fraction.substr(0, digits - integerDigits.size()));
	for (Poco::Int64 index = 0; index < appendedZeros; ++index)
		multiplyAdd(high, low, 0);
	return {.low = low, .high = highBits | high};
}


constexpr DecimalParser::Result DecimalParser::parseFinite(std::string_view text, Poco::UInt64 sign) noexcept
{
	using enum Error;
	const std::size_t exponentAt = text.find_first_of("eE");
	const std::string_view mantissa = text.substr(0, exponentAt);
	const std::size_t firstPoint = mantissa.find('.');
	const std::size_t secondPoint = firstPoint == std::string_view::npos ? std::string_view::npos : mantissa.find('.', firstPoint + 1);
	const std::size_t invalidAt = mantissa.find_first_not_of("0123456789.");
	// The first error in the text decides.
	if (secondPoint < invalidAt) return {.error = MULTIPLE_POINTS};
	if (invalidAt != std::string_view::npos) return {.error = INVALID_CHARACTER};

	std::string_view integer = mantissa.substr(0, firstPoint);
	std::string_view fraction = firstPoint == std::string_view::npos ? std::string_view() : mantissa.substr(firstPoint + 1);
	if (integer.empty() && fraction.empty()) return {.error = NO_DIGITS};

	Poco::Int64 exponent = 0;
	if (exponentAt != std::string_view::npos)
	{
		const Error error = parseExponent(text.substr(exponentAt + 1), exponent);
		if (error != NONE) return {.error = error};
	}
	exponent -= static_cast<Poco::Int64>(fraction.size());

	integer = skipLeadingZeros(integer);
	if (integer.empty()) fraction = skipLeadingZeros(fraction);
	if (integer.empty() && fraction.empty())
	{
		// A zero is exact at every exponent.
		exponent = std::clamp<Poco::Int64>(exponent, Decimal128::EXPONENT_MIN, Decimal128::EXPONENT_MAX);
		return {.high = exponentBits(exponent) | sign};
	}

	// Only trailing zeros may be removed: the value stays exact.
	Poco::Int64 count = static_cast<Poco::Int64>(integer.size() + fraction.size());
	Poco::Int64 trailingZeros = countTrailingZeros(fraction);
	if (trailingZeros == static_cast<Poco::Int64>(fraction.size())) trailingZeros += countTrailingZeros(integer);
	if (const Poco::Int64 excess = count - Decimal128::MAX_DIGITS; excess > 0)
	{
		if (excess > trailingZeros) return {.error = TOO_MANY_DIGITS};
		count -= excess;
		trailingZeros -= excess;
		exponent += excess;
	}

	Poco::Int64 appendedZeros = 0;
	if (exponent > Decimal128::EXPONENT_MAX)
	{
		appendedZeros = exponent - Decimal128::EXPONENT_MAX;
		if (count + appendedZeros > Decimal128::MAX_DIGITS) return {.error = VALUE_TOO_LARGE};
		exponent = Decimal128::EXPONENT_MAX;
	}
	else if (exponent < Decimal128::EXPONENT_MIN)
	{
		const Poco::Int64 removed = Decimal128::EXPONENT_MIN - exponent;
		if (removed > trailingZeros) return {.error = EXPONENT_TOO_SMALL};
		count -= removed;
		exponent = Decimal128::EXPONENT_MIN;
	}
	return encode(integer, fraction, count, appendedZeros, exponentBits(exponent) | sign);
}


} // namespace Poco::BSON::Impl


#endif // BSON_DecimalParser_INCLUDED
