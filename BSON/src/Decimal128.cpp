//
// Decimal128.cpp
//
// Library: BSON
// Package: BSON
// Module:  Decimal128
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DecimalParser.h"
#include "Poco/Bugcheck.h"
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include <algorithm>
#include <string_view>


namespace Poco::BSON {


namespace
{
	struct Coefficient
		/// 113-bit unsigned integer stored as four little-endian UInt32 limbs.
		/// Used for in-place decimal-by-10 division when stringifying.
	{
		Poco::UInt32 limbs[4];

		void clear() noexcept
		{
			limbs[0] = limbs[1] = limbs[2] = limbs[3] = 0;
		}

		void fromHighLow(Poco::UInt64 coeffHigh, Poco::UInt64 coeffLow) noexcept
		{
			limbs[0] = static_cast<Poco::UInt32>(coeffLow);
			limbs[1] = static_cast<Poco::UInt32>(coeffLow >> 32);
			limbs[2] = static_cast<Poco::UInt32>(coeffHigh);
			limbs[3] = static_cast<Poco::UInt32>(coeffHigh >> 32);
		}

		[[nodiscard]] bool isZero() const noexcept
		{
			return limbs[0] == 0 && limbs[1] == 0 && limbs[2] == 0 && limbs[3] == 0;
		}

		unsigned divmod10() noexcept
		{
			Poco::UInt64 r = 0;
			for (int i = 3; i >= 0; --i)
			{
				Poco::UInt64 v = (r << 32) | limbs[i];
				limbs[i] = static_cast<Poco::UInt32>(v / 10);
				r = v % 10;
			}
			return static_cast<unsigned>(r);
		}
	};


	[[nodiscard]] std::string_view describe(Impl::DecimalParser::Error error)
		/// Returns what fromString() rejected, as its exception messages state it.
	{
		using enum Impl::DecimalParser::Error;
		switch (error)
		{
		case EMPTY:
			return "empty string";
		case MISSING_DIGITS:
			return "missing digits";
		case JUNK_AFTER_NAN:
			return "trailing junk after NaN";
		case JUNK_AFTER_INFINITY:
			return "trailing junk after Infinity";
		case MULTIPLE_POINTS:
			return "multiple decimal points";
		case INVALID_CHARACTER:
			return "invalid character";
		case NO_DIGITS:
			return "no digits";
		case MISSING_EXPONENT_DIGITS:
			return "missing exponent digits";
		case INVALID_EXPONENT:
			return "invalid exponent";
		case TOO_MANY_DIGITS:
			return "more than 34 significant digits";
		case EXPONENT_TOO_SMALL:
		case VALUE_TOO_LARGE:
			return "exponent out of range";
		default:
			poco_bugcheck();
		}
	}


	[[nodiscard]] std::string errorMessage(Impl::DecimalParser::Error error, const std::string& s)
		/// Returns the message of the exception that fromString() throws for s.
	{
		if (error == Impl::DecimalParser::Error::EMPTY)
			return Poco::format("Decimal128::fromString: %v", describe(error));
		return Poco::format("Decimal128::fromString: %v in '%s'", describe(error), s);
	}
} // namespace


Decimal128::Decimal128():
	_low(0),
	_high(ZERO_HIGH)
{
}


Decimal128::Decimal128(Poco::UInt64 low, Poco::UInt64 high):
	_low(low),
	_high(high)
{
}


bool Decimal128::isNaN() const noexcept
{
	return (_high & SPECIAL_MASK) == NAN_HIGH;
}


bool Decimal128::isInfinite() const noexcept
{
	return (_high & SPECIAL_MASK) == INFINITY_HIGH;
}


bool Decimal128::isNegative() const noexcept
{
	return (_high & SIGN_MASK) != 0;
}


Decimal128 Decimal128::positiveZero()
{
	return Decimal128(0, ZERO_HIGH);
}


Decimal128 Decimal128::negativeZero()
{
	return Decimal128(0, ZERO_HIGH | SIGN_MASK);
}


Decimal128 Decimal128::positiveInfinity()
{
	return Decimal128(0, INFINITY_HIGH);
}


Decimal128 Decimal128::negativeInfinity()
{
	return Decimal128(0, INFINITY_HIGH | SIGN_MASK);
}


Decimal128 Decimal128::nan()
{
	return Decimal128(0, NAN_HIGH);
}


std::string Decimal128::toString() const
{
	const bool negative = isNegative();

	if (isNaN()) return "NaN";
	if (isInfinite()) return negative ? "-Infinity" : "Infinity";

	Poco::Int32 biasedExponent;
	Coefficient coeff;
	coeff.clear();

	if ((_high & LARGE_COEFFICIENT_MASK) == LARGE_COEFFICIENT_MASK)
	{
		// Large-coefficient encoding: implicit leading "100" makes the
		// coefficient >= 10^33 and therefore representable, but the
		// resulting value is non-canonical. Per the BSON spec the value
		// renders as zero with the encoded exponent.
		biasedExponent = static_cast<Poco::Int32>((_high >> LARGE_EXPONENT_SHIFT) & EXPONENT_MASK);
	}
	else
	{
		// Standard encoding: bits 126..113 = biased exponent, bits 112..0 =
		// coefficient.
		biasedExponent = static_cast<Poco::Int32>((_high >> EXPONENT_SHIFT) & EXPONENT_MASK);
		const Poco::UInt64 coeffHigh = _high & COEFFICIENT_HIGH_MASK;
		coeff.fromHighLow(coeffHigh, _low);
	}

	const Poco::Int32 exponent = biasedExponent - EXPONENT_BIAS;

	std::string mantissa;
	mantissa.reserve(static_cast<std::size_t>(MAX_DIGITS));
	if (coeff.isZero())
	{
		mantissa.push_back('0');
	}
	else
	{
		while (!coeff.isZero())
		{
			mantissa.push_back(static_cast<char>('0' + coeff.divmod10()));
		}
		std::reverse(mantissa.begin(), mantissa.end());
	}

	const int significantDigits = static_cast<int>(mantissa.size());
	const Poco::Int32 adjusted = exponent + significantDigits - 1;

	std::string out;
	out.reserve(48);
	if (negative) out += '-';

	// Canonical form (IEEE 754-2008 Section 5.12.4): non-scientific notation
	// when exponent <= 0 AND adjusted >= -6, otherwise one-digit-then-E.
	if (exponent <= 0 && adjusted >= -6)
	{
		if (exponent == 0)
		{
			out += mantissa;
		}
		else
		{
			const int integerDigits = significantDigits + exponent; // exponent < 0
			if (integerDigits <= 0)
			{
				out += "0.";
				out.append(-integerDigits, '0');
				out += mantissa;
			}
			else
			{
				out.append(mantissa, 0, integerDigits);
				out += '.';
				out.append(mantissa, integerDigits, std::string::npos);
			}
		}
	}
	else
	{
		out += mantissa[0];
		if (significantDigits > 1)
		{
			out += '.';
			out.append(mantissa, 1, std::string::npos);
		}
		out += 'E';
		if (adjusted >= 0) out += '+';
		out += std::to_string(adjusted);
	}

	return out;
}


Decimal128 Decimal128::fromString(const std::string& s)
{
	using enum Impl::DecimalParser::Error;
	const Impl::DecimalParser::Result result = Impl::DecimalParser::parse(s);
	switch (result.error)
	{
	case NONE:
		return Decimal128(result.low, result.high);
	case EMPTY:
	case MISSING_DIGITS:
	case JUNK_AFTER_NAN:
	case JUNK_AFTER_INFINITY:
	case MULTIPLE_POINTS:
	case INVALID_CHARACTER:
	case NO_DIGITS:
	case MISSING_EXPONENT_DIGITS:
	case INVALID_EXPONENT:
		throw Poco::SyntaxException(errorMessage(result.error, s));
	case TOO_MANY_DIGITS:
	case EXPONENT_TOO_SMALL:
	case VALUE_TOO_LARGE:
		throw Poco::RangeException(errorMessage(result.error, s));
	default:
		poco_bugcheck();
	}
}


} // namespace Poco::BSON
