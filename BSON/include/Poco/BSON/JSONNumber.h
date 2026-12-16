//
// JSONNumber.h
//
// Library: BSON
// Package: BSON
// Module:  JSONNumber
//
// The constexpr parser of the JSON numbers in BSON literals.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_JSONNumber_INCLUDED
#define BSON_JSONNumber_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/DecimalParser.h"
#include "Poco/BSON/Format.h"
#include "Poco/Types.h"
#include <array>
#include <bit>
#include <cstddef>
#include <limits>
#include <optional>
#include <string_view>


namespace Poco::BSON::Impl {
	// Used by the BSON literals: no part of the public interface.


enum class NumberError: unsigned char
	/// The error of a JSON number.
{
	NONE,                  /// no error
	INVALID_NUMBER,        /// not a number of RFC 8259 section 6
	TOO_MANY_DIGITS,       /// a double with more than 40 significant digits
	DOUBLE_OUT_OF_RANGE,   /// above the largest double
	DOUBLE_ROUNDS_TO_ZERO  /// a value other than zero that rounds to zero
};


class JSONNumber
	/// The parsers of the numbers of RFC 8259 section 6 in a literal.
{
public:
	JSONNumber() = delete;

	[[nodiscard]] static constexpr std::optional<double> parseDouble(std::string_view text, NumberError& error) noexcept;
		/// Returns the double nearest to the number text in the JSON syntax, ties to even, or
		/// nothing with error set to INVALID_NUMBER, TOO_MANY_DIGITS, DOUBLE_OUT_OF_RANGE or
		/// DOUBLE_ROUNDS_TO_ZERO. Hand-written: std::from_chars is not constexpr for double.

	struct NumberText
		/// The parts of a number of RFC 8259 section 6.
	{
		bool negative = false;
		std::string_view integer;  /// the digits before the decimal point
		std::string_view fraction; /// the digits after the decimal point
		std::string_view exponent; /// the exponent with its sign, without the indicator
	};

	[[nodiscard]] static constexpr std::optional<NumberText> splitNumber(std::string_view text) noexcept;
		/// Splits text if it is a number of RFC 8259 section 6.
		/// Hand-written: Poco::NumberParser is not constexpr and does not return the parts.

	[[nodiscard]] static constexpr std::optional<Poco::Int64> integerValue(const NumberText& number) noexcept;
		/// Returns the integer part of number, or nothing if it is beyond the Int64 range.
		/// Hand-written: std::from_chars is constexpr only from C++23.

private:
	class BigInteger
		// An unsigned integer of at most WORDS 32-bit words, for the exact conversion of
		// a decimal number to double. The operations touch only the words in use.
		// Hand-written: neither the standard library nor Poco has a constexpr big integer.
	{
	public:
		static constexpr std::size_t WORDS = 80;

		BigInteger() = default;
			// Creates the value 0.

		constexpr void multiplyAdd(Poco::UInt32 factor, Poco::UInt32 addend) noexcept;
			// Sets the value to value * factor + addend.

		constexpr void multiplyByPowerOfTen(Poco::Int64 exponent) noexcept;
			// Multiplies the value by 10^exponent; exponent is not negative.

		[[nodiscard]] constexpr std::size_t bitLength() const noexcept;
			// Returns the number of bits up to the highest one; 0 for the value 0.

		[[nodiscard]] static constexpr Poco::UInt64 scaledQuotient(BigInteger numerator, BigInteger denominator, Poco::Int64 shift, int& halfComparison) noexcept;
			// Returns numerator * 2^-shift / denominator, which must be below 2^64, and sets halfComparison
			// to -1, 0 or 1 as twice the remainder is below, equal to or above the divisor. denominator is not 0.

	private:
		constexpr void shiftLeft(std::size_t bits) noexcept;

		[[nodiscard]] static constexpr int compare(const BigInteger& left, const BigInteger& right) noexcept;

		[[nodiscard]] static constexpr Poco::UInt64 divide(const BigInteger& numerator, const BigInteger& divisor, int& halfComparison) noexcept;
			// Long division of Knuth, The Art of Computer Programming, volume 2, 4.3.1, algorithm D.

		std::array<Poco::UInt32, WORDS> _words {};
		std::size_t _size = 0;
	};

	static constexpr int MANTISSA_BITS = std::numeric_limits<double>::digits;
		// With the hidden bit.
	static constexpr Poco::UInt64 MANTISSA_LIMIT = static_cast<Poco::UInt64>(1) << MANTISSA_BITS;

	[[nodiscard]] static constexpr std::optional<double> fastPathDouble(Poco::UInt64 digits, Poco::Int64 exponent) noexcept;
		// Returns digits * 10^exponent if both factors are exact doubles, so that one
		// operation rounds the value as IEEE 754 defines; otherwise nothing.

	[[nodiscard]] static constexpr std::optional<double> exactPathDouble(BigInteger numerator, Poco::Int64 exponent, NumberError& error) noexcept;
		// Returns numerator * 10^exponent rounded to the nearest double, ties to even, or nothing
		// with error set to DOUBLE_OUT_OF_RANGE or DOUBLE_ROUNDS_TO_ZERO.
};


//
// inlines
//


// JSONNumber


constexpr std::optional<JSONNumber::NumberText> JSONNumber::splitNumber(std::string_view text) noexcept
{
	NumberText number;
	std::size_t position = 0;
	const auto digitsEnd = [text](std::size_t start)
	{
		while (start < text.size() && isDecimalDigit(text[start])) ++start;
		return start;
	};
	if (position < text.size() && text[position] == '-')
	{
		number.negative = true;
		++position;
	}
	std::size_t end = digitsEnd(position);
	number.integer = text.substr(position, end - position);
	if (number.integer.empty() || (number.integer.size() > 1 && number.integer.front() == '0'))
		return {};
	position = end;
	if (position < text.size() && text[position] == '.')
	{
		end = digitsEnd(++position);
		number.fraction = text.substr(position, end - position);
		if (number.fraction.empty())
			return {};
		position = end;
	}
	if (position < text.size() && (text[position] == 'e' || text[position] == 'E'))
	{
		const std::size_t start = ++position;
		if (position < text.size() && (text[position] == '+' || text[position] == '-')) ++position;
		end = digitsEnd(position);
		if (end == position)
			return {};
		number.exponent = text.substr(start, end - start);
		position = end;
	}
	if (position != text.size())
		return {};
	return number;
}


constexpr std::optional<Poco::Int64> JSONNumber::integerValue(const NumberText& number) noexcept
{
	constexpr Poco::UInt64 LARGEST_POSITIVE = 0x7FFFFFFFFFFFFFFF;
	const Poco::UInt64 largest = number.negative ? LARGEST_POSITIVE + 1 : LARGEST_POSITIVE;
	Poco::UInt64 magnitude = 0;
	for (const char c: number.integer)
	{
		const auto digit = static_cast<Poco::UInt64>(c - '0');
		if (magnitude > (largest - digit) / 10)
			return {};
		magnitude = magnitude * 10 + digit;
	}
	// Two's complement conversion: defined since C++20, and the only form of -2^63.
	return static_cast<Poco::Int64>(number.negative ? 0 - magnitude : magnitude);
}


// JSONNumber::BigInteger


constexpr void JSONNumber::BigInteger::multiplyAdd(Poco::UInt32 factor, Poco::UInt32 addend) noexcept
{
	Poco::UInt64 carry = addend;
	for (std::size_t i = 0; i < _size; ++i)
	{
		const Poco::UInt64 product = static_cast<Poco::UInt64>(_words[i]) * factor + carry;
		_words[i] = static_cast<Poco::UInt32>(product);
		carry = product >> 32;
	}
	if (carry != 0 && _size < WORDS)
		_words[_size++] = static_cast<Poco::UInt32>(carry);
}


constexpr void JSONNumber::BigInteger::multiplyByPowerOfTen(Poco::Int64 exponent) noexcept
{
	constexpr std::array<Poco::UInt32, 10> POWERS = {
		1, 10, 100, 1000, 10000, 100000, 1000000, 10000000, 100000000, 1000000000
	};
	for (; exponent >= 9; exponent -= 9)
		multiplyAdd(POWERS[9], 0);
	multiplyAdd(POWERS[static_cast<std::size_t>(exponent)], 0);
}


constexpr std::size_t JSONNumber::BigInteger::bitLength() const noexcept
{
	if (_size == 0) return 0;
	return (_size - 1) * 32 + static_cast<std::size_t>(std::bit_width(_words[_size - 1]));
}


constexpr Poco::UInt64 JSONNumber::BigInteger::scaledQuotient(BigInteger numerator, BigInteger denominator, Poco::Int64 shift, int& halfComparison) noexcept
{
	if (shift >= 0)
		denominator.shiftLeft(static_cast<std::size_t>(shift));
	else
		numerator.shiftLeft(static_cast<std::size_t>(-shift));
	return divide(numerator, denominator, halfComparison);
}


constexpr void JSONNumber::BigInteger::shiftLeft(std::size_t bits) noexcept
{
	if (_size == 0) return;
	const std::size_t wordShift = bits / 32;
	const unsigned bitShift = static_cast<unsigned>(bits % 32);
	std::size_t size = _size + wordShift + (bitShift != 0 ? 1 : 0);
	if (size > WORDS) size = WORDS;
	for (std::size_t i = size; i-- > wordShift;)
	{
		const std::size_t source = i - wordShift;
		Poco::UInt32 word = source < _size ? _words[source] << bitShift : 0;
		if (bitShift != 0 && source >= 1 && source - 1 < _size)
			word |= _words[source - 1] >> (32 - bitShift);
		_words[i] = word;
	}
	for (std::size_t i = 0; i < wordShift && i < size; ++i)
		_words[i] = 0;
	_size = size;
	while (_size > 0 && _words[_size - 1] == 0) --_size;
}


constexpr int JSONNumber::BigInteger::compare(const BigInteger& left, const BigInteger& right) noexcept
{
	if (left._size != right._size)
		return left._size < right._size ? -1 : 1;
	for (std::size_t i = left._size; i-- > 0;)
	{
		if (left._words[i] != right._words[i])
			return left._words[i] < right._words[i] ? -1 : 1;
	}
	return 0;
}


constexpr Poco::UInt64 JSONNumber::BigInteger::divide(const BigInteger& numerator, const BigInteger& divisor, int& halfComparison) noexcept
{
	if (compare(numerator, divisor) < 0)
	{
		BigInteger twice = numerator;
		twice.shiftLeft(1);
		halfComparison = compare(twice, divisor);
		return 0;
	}
	// Normalised: the top bit of the divisor is set, so that each estimated quotient word is at most 2 too large.
	const std::size_t n = divisor._size;
	const std::size_t m = numerator._size - n;
	const auto shift = static_cast<unsigned>(std::countl_zero(divisor._words[n - 1]));
	const auto normalised = [shift](const BigInteger& value, std::size_t i) -> Poco::UInt32
	{
		Poco::UInt32 word = value._words[i] << shift;
		if (shift != 0 && i > 0) word |= value._words[i - 1] >> (32 - shift);
		return word;
	};
	std::array<Poco::UInt32, WORDS + 1> u {};
	std::array<Poco::UInt32, WORDS> v {};
	for (std::size_t i = 0; i < n; ++i)
		v[i] = normalised(divisor, i);
	for (std::size_t i = 0; i < numerator._size; ++i)
		u[i] = normalised(numerator, i);
	u[numerator._size] = shift != 0 ? numerator._words[numerator._size - 1] >> (32 - shift) : 0;

	std::array<Poco::UInt32, WORDS + 1> quotient {};
	for (std::size_t j = m + 1; j-- > 0;)
	{
		const Poco::UInt64 top = (static_cast<Poco::UInt64>(u[j + n]) << 32) | u[j + n - 1];
		Poco::UInt64 estimate = top / v[n - 1];
		Poco::UInt64 rest = top % v[n - 1];
		while (estimate > 0xFFFFFFFF || (n >= 2 && estimate * v[n - 2] > ((rest << 32) | u[j + n - 2])))
		{
			--estimate;
			rest += v[n - 1];
			if (rest > 0xFFFFFFFF) break;
		}
		Poco::UInt64 carry = 0;
		Poco::UInt64 borrow = 0;
		for (std::size_t i = 0; i < n; ++i)
		{
			const Poco::UInt64 product = estimate * v[i] + carry;
			carry = product >> 32;
			const Poco::UInt64 difference = static_cast<Poco::UInt64>(u[i + j]) - (product & 0xFFFFFFFF) - borrow;
			u[i + j] = static_cast<Poco::UInt32>(difference);
			borrow = difference >> 63;
		}
		const Poco::UInt64 difference = static_cast<Poco::UInt64>(u[j + n]) - carry - borrow;
		u[j + n] = static_cast<Poco::UInt32>(difference);
		if ((difference >> 63) != 0)
		{
			// The estimate was one too large: add the divisor back.
			--estimate;
			Poco::UInt64 sum = 0;
			for (std::size_t i = 0; i < n; ++i)
			{
				sum = static_cast<Poco::UInt64>(u[i + j]) + v[i] + (sum >> 32);
				u[i + j] = static_cast<Poco::UInt32>(sum);
			}
			u[j + n] += static_cast<Poco::UInt32>(sum >> 32);
		}
		quotient[j] = static_cast<Poco::UInt32>(estimate);
	}

	// Twice the remainder against the divisor, both normalised.
	BigInteger remainder;
	BigInteger normalisedDivisor;
	for (std::size_t i = 0; i < n; ++i)
	{
		remainder._words[i] = u[i];
		normalisedDivisor._words[i] = v[i];
	}
	remainder._size = n;
	while (remainder._size > 0 && remainder._words[remainder._size - 1] == 0) --remainder._size;
	remainder.shiftLeft(1);
	normalisedDivisor._size = n;
	halfComparison = compare(remainder, normalisedDivisor);
	return quotient[0] | (static_cast<Poco::UInt64>(quotient[1]) << 32);
}


// Doubles


constexpr std::optional<double> JSONNumber::parseDouble(std::string_view text, NumberError& error) noexcept
{
	constexpr std::size_t MAX_SIGNIFICANT_DIGITS = 40;
	constexpr Poco::Int64 LARGEST_DECIMAL_EXPONENT = 308;   // the largest double is below 10^309
	constexpr Poco::Int64 SMALLEST_DECIMAL_EXPONENT = -324; // below 10^-324 a double rounds to zero
	constexpr Poco::Int64 FAST_PATH_DIGITS = 16;

	const std::optional<NumberText> number = splitNumber(text);
	if (!number.has_value())
	{
		error = NumberError::INVALID_NUMBER;
		return {};
	}
	const std::size_t integerDigits = number->integer.size();
	const std::size_t digitCount = integerDigits + number->fraction.size();
	const auto digitAt = [&number, integerDigits](std::size_t index)
	{
		return index < integerDigits ? number->integer[index] : number->fraction[index - integerDigits];
	};
	const auto withSign = [&number](double magnitude) { return number->negative ? -magnitude : magnitude; };

	std::size_t first = 0;
	while (first < digitCount && digitAt(first) == '0') ++first;
	if (first == digitCount)
	{
		error = NumberError::NONE;
		return withSign(0.0);
	}
	std::size_t last = digitCount;
	while (digitAt(last - 1) == '0') --last;
	const auto significant = static_cast<Poco::Int64>(last - first);
	if (significant > static_cast<Poco::Int64>(MAX_SIGNIFICANT_DIGITS))
	{
		error = NumberError::TOO_MANY_DIGITS;
		return {};
	}

	Poco::Int64 exponent = saturatedExponent(number->exponent);
	// The value is digits * 10^exponent, the digits without leading and trailing zeros.
	exponent += static_cast<Poco::Int64>(digitCount - last) - static_cast<Poco::Int64>(number->fraction.size());

	if (exponent + significant - 1 > LARGEST_DECIMAL_EXPONENT)
	{
		error = NumberError::DOUBLE_OUT_OF_RANGE;
		return {};
	}
	if (exponent + significant <= SMALLEST_DECIMAL_EXPONENT)
	{
		error = NumberError::DOUBLE_ROUNDS_TO_ZERO;
		return {};
	}
	error = NumberError::NONE;

	if (significant <= FAST_PATH_DIGITS)
	{
		Poco::UInt64 digits = 0;
		for (std::size_t i = first; i < last; ++i)
			digits = digits * 10 + static_cast<Poco::UInt64>(digitAt(i) - '0');
		const std::optional<double> value = fastPathDouble(digits, exponent);
		if (value.has_value())
			return withSign(*value);
	}

	BigInteger numerator;
	for (std::size_t i = first; i < last; ++i)
		numerator.multiplyAdd(10, static_cast<Poco::UInt32>(digitAt(i) - '0'));
	const std::optional<double> value = exactPathDouble(numerator, exponent, error);
	if (!value.has_value())
		return {};
	return withSign(*value);
}


constexpr std::optional<double> JSONNumber::fastPathDouble(Poco::UInt64 digits, Poco::Int64 exponent) noexcept
{
	constexpr Poco::Int64 EXACT_POWERS = 22;
	constexpr std::array<double, EXACT_POWERS + 1> POWERS = {
		1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11,
		1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22
	};
	while (exponent > EXACT_POWERS && digits <= MANTISSA_LIMIT / 10)
	{
		digits *= 10;
		--exponent;
	}
	if (digits > MANTISSA_LIMIT || exponent < -EXACT_POWERS || exponent > EXACT_POWERS)
		return {};
	const auto value = static_cast<double>(digits);
	return exponent < 0
		? value / POWERS[static_cast<std::size_t>(-exponent)]
		: value * POWERS[static_cast<std::size_t>(exponent)];
}


constexpr std::optional<double> JSONNumber::exactPathDouble(BigInteger numerator, Poco::Int64 exponent, NumberError& error) noexcept
{
	constexpr Poco::Int64 SUBNORMAL_EXPONENT = -1074; // the binary exponent of the smallest subnormal
	constexpr Poco::UInt64 EXPONENT_FIELD = 0x7FF0000000000000;

	BigInteger denominator;
	denominator.multiplyAdd(1, 1);
	if (exponent > 0)
		numerator.multiplyByPowerOfTen(exponent);
	else
		denominator.multiplyByPowerOfTen(-exponent);

	// The binary exponent that puts the quotient at MANTISSA_BITS bits, or at the exponent of the subnormals.
	Poco::Int64 shift = static_cast<Poco::Int64>(numerator.bitLength()) - static_cast<Poco::Int64>(denominator.bitLength()) - MANTISSA_BITS;
	if (shift < SUBNORMAL_EXPONENT) shift = SUBNORMAL_EXPONENT;
	int halfComparison = 0;
	Poco::UInt64 mantissa = BigInteger::scaledQuotient(numerator, denominator, shift, halfComparison);
	if (mantissa >= MANTISSA_LIMIT)
	{
		++shift;
		mantissa = BigInteger::scaledQuotient(numerator, denominator, shift, halfComparison);
	}
	if (halfComparison > 0 || (halfComparison == 0 && (mantissa & 1) != 0)) ++mantissa;
	if (mantissa == 0)
	{
		error = NumberError::DOUBLE_ROUNDS_TO_ZERO;
		return {};
	}
	// The mantissa includes the hidden bit, so a carry to MANTISSA_LIMIT increments the exponent field.
	const Poco::UInt64 bits = (static_cast<Poco::UInt64>(shift - SUBNORMAL_EXPONENT) << (MANTISSA_BITS - 1)) + mantissa;
	if (bits >= EXPONENT_FIELD)
	{
		error = NumberError::DOUBLE_OUT_OF_RANGE;
		return {};
	}
	return std::bit_cast<double>(bits);
}


} // namespace Poco::BSON::Impl


#endif // BSON_JSONNumber_INCLUDED
