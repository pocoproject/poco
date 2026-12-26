//
// Decimal128Fuzz.cpp
//
// Reads arbitrary bytes as the string form of a Decimal128 value with
// Impl::DecimalParser::parse() and Decimal128::fromString(). A rejected text
// gives no bits, and fromString() throws SyntaxException for a syntax error and
// RangeException for a range error.
// An accepted finite value must be canonical, and the string that toString()
// gives for it must parse to the same value.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DecimalParser.h"
#include "Poco/Exception.h"
#include "Poco/Types.h"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>


using Poco::BSON::Decimal128;
using Poco::BSON::Impl::DecimalParser;


namespace
{
	constexpr std::size_t MAX_INPUT_SIZE = 4096;
	constexpr Poco::UInt64 TEN_TO_34_HIGH = 0x0001ED09BEAD87C0;
	constexpr Poco::UInt64 TEN_TO_34_LOW = 0x378D8E6400000000;


	[[noreturn]] void fail(std::string_view reason)
	{
		std::cerr << reason << '\n';
		std::abort();
	}


	enum class Outcome
		/// How fromString() answers a text.
	{
		VALUE,
		SYNTAX_ERROR,
		RANGE_ERROR
	};


	struct Parsed
		/// The answer of fromString() to a text.
	{
		Outcome outcome = Outcome::VALUE;
		Decimal128 value; /// valid if outcome is VALUE
	};


	[[nodiscard]] Parsed parse(const std::string& text)
		/// Returns the value of text, or which exception fromString() throws for a text
		/// that is no Decimal128. Any other exception is a finding.
	{
		try
		{
			return {.value = Decimal128::fromString(text)};
		}
		catch (const Poco::SyntaxException&)
		{
			return {.outcome = Outcome::SYNTAX_ERROR};
		}
		catch (const Poco::RangeException&)
		{
			return {.outcome = Outcome::RANGE_ERROR};
		}
	}


	[[nodiscard]] Outcome expectedOutcome(DecimalParser::Error error)
		/// Returns how fromString() must answer a text for which DecimalParser::parse() gives error.
	{
		using enum DecimalParser::Error;
		switch (error)
		{
		case NONE:
			return Outcome::VALUE;
		case EMPTY:
		case MISSING_DIGITS:
		case JUNK_AFTER_NAN:
		case JUNK_AFTER_INFINITY:
		case MULTIPLE_POINTS:
		case INVALID_CHARACTER:
		case NO_DIGITS:
		case MISSING_EXPONENT_DIGITS:
		case INVALID_EXPONENT:
			return Outcome::SYNTAX_ERROR;
		case TOO_MANY_DIGITS:
		case EXPONENT_TOO_SMALL:
		case VALUE_TOO_LARGE:
			return Outcome::RANGE_ERROR;
		default:
			fail("DecimalParser::parse() gives an unknown error");
		}
	}


	void checkCanonical(const Decimal128& value)
		/// Checks that a finite value has an exponent in range and a coefficient
		/// below 10^34, in the form without the implicit leading bits.
	{
		const Poco::UInt64 high = value.high();
		// The large coefficient form is also the only one with a biased exponent above the range.
		if ((high & Decimal128::LARGE_COEFFICIENT_MASK) == Decimal128::LARGE_COEFFICIENT_MASK)
			fail("fromString() gives the large coefficient form or an exponent above the range");
		const Poco::UInt64 coefficientHigh = high & Decimal128::COEFFICIENT_HIGH_MASK;
		if (coefficientHigh > TEN_TO_34_HIGH || (coefficientHigh == TEN_TO_34_HIGH && value.low() >= TEN_TO_34_LOW))
			fail("fromString() gives a coefficient of more than 34 digits");
	}
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > MAX_INPUT_SIZE) return 0;

	const std::string text(data, data + size);
	const DecimalParser::Result result = DecimalParser::parse(text);
	if (result.error != DecimalParser::Error::NONE && (result.low != 0 || result.high != 0))
		fail("DecimalParser::parse() gives bits for a rejected text");
	const Parsed parsed = parse(text);
	if (parsed.outcome != expectedOutcome(result.error))
		fail("fromString() does not answer as the error of DecimalParser::parse() requires");
	if (parsed.outcome != Outcome::VALUE) return 0;

	const Decimal128& value = parsed.value;
	if (!value.isNaN() && !value.isInfinite())
		checkCanonical(value);

	const Parsed again = parse(value.toString());
	if (again.outcome != Outcome::VALUE)
		fail("fromString() rejects the string that toString() gives");
	if (value.isNaN() ? !again.value.isNaN() : again.value != value)
		fail("the string that toString() gives parses to another value");

	return 0;
}
