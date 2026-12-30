//
// LiteralParserTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "LiteralParserTest.h"
#include "TestDocuments.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/FixedString.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JSONNumber.h"
#include "Poco/BSON/LiteralEvent.h"
#include "Poco/BSON/LiteralParser.h"
#include "Poco/BSON/LiteralPlanner.h"
#include "Poco/BSON/LiteralScalarParser.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/Writer.h"
#include "Poco/DateTime.h"
#include "Poco/NumericString.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <iterator>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>


using Poco::BSON::BSONTimestamp;
using Poco::BSON::Binary;
using Poco::BSON::Decimal128;
using Poco::BSON::ElementType;
using Poco::BSON::ObjectId;
using Poco::BSON::Writer;
using Poco::BSON::Impl::CountingLiteralParser;
using Poco::BSON::Impl::FixedString;
using Poco::BSON::Impl::JSONNumber;
using Poco::BSON::Impl::LiteralCapacities;
using Poco::BSON::Impl::LiteralError;
using Poco::BSON::Impl::LiteralEvent;
using Poco::BSON::Impl::LiteralForm;
using Poco::BSON::Impl::LiteralMode;
using Poco::BSON::Impl::LiteralParser;
using Poco::BSON::Impl::LiteralPlanner;
using Poco::BSON::Impl::LiteralPosition;
using Poco::BSON::Impl::LiteralScalarParser;
using Poco::BSON::Impl::LiteralSyntax;
using Poco::BSON::Impl::NumberError;
using Poco::BSON::Impl::PlanCapacities;
using Poco::BSON::Impl::literalPosition;
using Poco::BSON::Impl::planCapacities;


namespace {


constexpr LiteralCapacities PARSER_CAPACITIES = {.bytes = 65536, .events = 16384, .placeholders = 1024, .containers = 1024};
constexpr PlanCapacities PLANNER_CAPACITIES = {.text = planCapacities(PARSER_CAPACITIES).text, .steps = 64,
	.containers = PARSER_CAPACITIES.containers};

using Parser = LiteralParser<PARSER_CAPACITIES>;
	// Large enough for every text of this test; allocated, as it does not fit on the stack.
using Planner = LiteralPlanner<PLANNER_CAPACITIES>;
	// Large enough for every parse of Parser without placeholders, whose plan is one COPY step; small
	// enough for the stack, on which plan() returns the plan.


[[nodiscard]] std::unique_ptr<Parser> parseText(std::string_view text, LiteralSyntax syntax = LiteralSyntax::LITERAL)
{
	return std::make_unique<Parser>(text, syntax);
}


[[nodiscard]] std::string literalBytes(std::string_view text)
	// The bytes that the plan of text, a literal without placeholders, writes, or the name of the error.
{
	const std::unique_ptr<Parser> parser = parseText(text);
	if (parser->error() != LiteralError::NONE)
		return "error " + std::to_string(static_cast<int>(parser->error())) + " at " + std::to_string(parser->errorOffset());
	const auto plan = Planner::plan(parser->bytes(), parser->events(), {}, LiteralMode::VALUE);
	return std::string(plan.text.data(), plan.textSize);
}


[[nodiscard]] Poco::UInt64 bitsOf(double value)
{
	return std::bit_cast<Poco::UInt64>(value);
}


struct ErrorCase
	// A text, the error that the parser reports for it and the position of the error.
{
	int line;
	std::string_view text;
	LiteralError error;
	std::size_t errorLine;
	std::size_t errorColumn;
};


[[nodiscard]] bool reports(const ErrorCase& expected, LiteralSyntax syntax = LiteralSyntax::LITERAL)
{
	const std::unique_ptr<Parser> parser = parseText(expected.text, syntax);
	const LiteralPosition position = literalPosition(expected.text, parser->errorOffset());
	// The same error when the parse reuses the grammar scan of a counting parse.
	const auto reused = std::make_unique<Parser>(CountingLiteralParser(expected.text, syntax));
	return parser->error() == expected.error && position.line == expected.errorLine && position.column == expected.errorColumn &&
		reused->error() == parser->error() && reused->errorOffset() == parser->errorOffset();
}


constexpr ErrorCase GRAMMAR_ERRORS[] = {
	{__LINE__, "", LiteralError::EXPECTED_DOCUMENT_OR_ARRAY, 1, 1},
	{__LINE__, "x", LiteralError::EXPECTED_DOCUMENT_OR_ARRAY, 1, 1},
	{__LINE__, "  \n x", LiteralError::EXPECTED_DOCUMENT_OR_ARRAY, 2, 2},
	{__LINE__, R"({"a": 1)", LiteralError::UNEXPECTED_END, 1, 8},
	{__LINE__, "[1,\n", LiteralError::UNEXPECTED_END, 2, 1},
	{__LINE__, "{", LiteralError::UNEXPECTED_END, 1, 2},
	{__LINE__, R"({"a": })", LiteralError::EXPECTED_VALUE, 1, 7},
	{__LINE__, "[tru]", LiteralError::EXPECTED_VALUE, 1, 2},
	{__LINE__, "[+1]", LiteralError::EXPECTED_VALUE, 1, 2},
	{__LINE__, "[NaN]", LiteralError::EXPECTED_VALUE, 1, 2},
	{__LINE__, "[.5]", LiteralError::EXPECTED_VALUE, 1, 2},
	{__LINE__, "{1: 2}", LiteralError::EXPECTED_NAME, 1, 2},
	{__LINE__, "{'a': 1}", LiteralError::EXPECTED_NAME, 1, 2},
	{__LINE__, R"({"a" 1})", LiteralError::EXPECTED_COLON, 1, 6},
	{__LINE__, "[1 2]", LiteralError::EXPECTED_COMMA_OR_CLOSE, 1, 4},
	{__LINE__, R"({"a": 1 "b": 2})", LiteralError::EXPECTED_COMMA_OR_CLOSE, 1, 9},
	{__LINE__, "[1,]", LiteralError::TRAILING_COMMA, 1, 3},
	{__LINE__, "{\"a\": 1,\n}", LiteralError::TRAILING_COMMA, 1, 8},
	{__LINE__, "{} x", LiteralError::TRAILING_CHARACTERS, 1, 4},
	{__LINE__, "[1] [2]", LiteralError::TRAILING_CHARACTERS, 1, 5},
	{__LINE__, R"({"a": "abc)", LiteralError::UNTERMINATED_STRING, 1, 7},
	{__LINE__, R"(["\"])", LiteralError::UNTERMINATED_STRING, 1, 2},
	{__LINE__, "[\"a\tb\"]", LiteralError::CONTROL_CHARACTER_IN_STRING, 1, 4},
	{__LINE__, "[\"a\nb\"]", LiteralError::CONTROL_CHARACTER_IN_STRING, 1, 4},
	{__LINE__, R"(["\x"])", LiteralError::INVALID_ESCAPE, 1, 3},
	{__LINE__, R"(["ab\uDC00"])", LiteralError::INVALID_ESCAPE, 1, 5},
	{__LINE__, R"(["\uD800x"])", LiteralError::INVALID_ESCAPE, 1, 3},
	{__LINE__, R"(["\uD800\u0041"])", LiteralError::INVALID_ESCAPE, 1, 3},
	{__LINE__, R"(["\u12G4"])", LiteralError::INVALID_ESCAPE, 1, 3},
	{__LINE__, "[\"\xC3\x28\"]", LiteralError::INVALID_UTF8, 1, 3},
	{__LINE__, "[\"\xC0\xAF\"]", LiteralError::INVALID_UTF8, 1, 3},
	{__LINE__, "[\"\xE0\x80\xAF\"]", LiteralError::INVALID_UTF8, 1, 3},
	{__LINE__, "[\"\xED\xA0\x80\"]", LiteralError::INVALID_UTF8, 1, 3},
	{__LINE__, "[\"\xF4\x90\x80\x80\"]", LiteralError::INVALID_UTF8, 1, 3},
	{__LINE__, "[\"\xF0\x8F\xBF\xBF\"]", LiteralError::INVALID_UTF8, 1, 3},
	{__LINE__, "[\"\xF5\x80\x80\x80\"]", LiteralError::INVALID_UTF8, 1, 3},
	{__LINE__, "[\"a\x80\"]", LiteralError::INVALID_UTF8, 1, 4},
	{__LINE__, "[\"\xE2\x82\"]", LiteralError::INVALID_UTF8, 1, 3},
	{__LINE__, R"({"a\u0000": 1})", LiteralError::NULL_CHARACTER_IN_NAME, 1, 4},
	{__LINE__, "[01]", LiteralError::INVALID_NUMBER, 1, 2},
	{__LINE__, "[-01]", LiteralError::INVALID_NUMBER, 1, 2},
	{__LINE__, "[1.]", LiteralError::INVALID_NUMBER, 1, 2},
	{__LINE__, "[-]", LiteralError::INVALID_NUMBER, 1, 2},
	{__LINE__, "[1e]", LiteralError::INVALID_NUMBER, 1, 2},
	{__LINE__, "[1e+]", LiteralError::INVALID_NUMBER, 1, 2},
	{__LINE__, "[1.5.2]", LiteralError::INVALID_NUMBER, 1, 2},
	{__LINE__, "[0x1F]", LiteralError::INVALID_NUMBER, 1, 2},
	{__LINE__, "[-Infinity]", LiteralError::INVALID_NUMBER, 1, 2},
};


constexpr ErrorCase VALUE_ERRORS[] = {
	{__LINE__, R"({"a": 1, "a": 2})", LiteralError::DUPLICATE_NAME, 1, 10},
	{__LINE__, "{\n\"b\": 1,\n\"a\": 2,\n\"b\": 3}", LiteralError::DUPLICATE_NAME, 4, 1},
	{__LINE__, "[9223372036854775808]", LiteralError::INTEGER_OUT_OF_RANGE, 1, 2},
	{__LINE__, "[-9223372036854775809]", LiteralError::INTEGER_OUT_OF_RANGE, 1, 2},
	{__LINE__, "[1.0000000000000000000000000000000000000001]", LiteralError::TOO_MANY_DIGITS, 1, 2},
	{__LINE__, "[1e309]", LiteralError::DOUBLE_OUT_OF_RANGE, 1, 2},
	{__LINE__, "[1, -2e308]", LiteralError::DOUBLE_OUT_OF_RANGE, 1, 5},
	{__LINE__, "[1e-400]", LiteralError::DOUBLE_ROUNDS_TO_ZERO, 1, 2},
	// Grammar errors come before the other errors, wherever they are.
	{__LINE__, R"({"a": 1e999, "b": tru})", LiteralError::EXPECTED_VALUE, 1, 19},
};


constexpr ErrorCase WRAPPER_ERRORS[] = {
	{__LINE__, R"({"x": {"$oid": ?}})", LiteralError::PLACEHOLDER_IN_TYPE_WRAPPER, 1, 16},
	{__LINE__, R"({"x": {?, "$oid": "0123456789abcdef01234567"}})", LiteralError::PLACEHOLDER_IN_TYPE_WRAPPER, 1, 8},
	{__LINE__, R"({"x": {"$date": {"$numberLong": ?}}})", LiteralError::PLACEHOLDER_IN_TYPE_WRAPPER, 1, 33},
	{__LINE__, R"({"x": {"$symbol": "a", "y": ?}})", LiteralError::PLACEHOLDER_IN_TYPE_WRAPPER, 1, 29},
	{__LINE__, R"({"x": {"$symbol": "a"}})", LiteralError::UNSUPPORTED_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$dbPointer": {}}})", LiteralError::UNSUPPORTED_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$undefined": true}})", LiteralError::UNSUPPORTED_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$code": "f", "$scope": {}}})", LiteralError::UNSUPPORTED_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$binary": "AQID", "$type": "00"}})", LiteralError::UNSUPPORTED_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$type": "00", "$binary": "AQID"}})", LiteralError::UNSUPPORTED_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$binary": "AQID", "$type": 0}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$symbol": 1, "y": 2}})", LiteralError::UNSUPPORTED_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$date": 123}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$oid": 1}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$uuid": null}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$numberInt": 1}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$code": 1}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$timestamp": {"t": "1", "i": 1}}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$timestamp": {"t": 1, "t": 2}}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$binary": "AQID"}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$binary": {"base64": "", "subType": "00", "x": 1}}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$binary": {"base64": "", "subType": 0}}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$date": {"$numberLong": 1}}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$date": {"$numberInt": "1"}}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$regularExpression": {"pattern": "a"}}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$oid": "0123456789abcdef01234567", "y": 1}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$oid": "zz", "y": 1}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$oid": "0123456789abcdef01234567", "$date": "2020-01-01T00:00:00Z"}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$minKey": 2}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$maxKey": 1.0}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
	{__LINE__, R"({"x": {"$oid": "0123456789abcdef0123456"}})", LiteralError::INVALID_OBJECT_ID, 1, 16},
	{__LINE__, R"({"x": {"$oid": "0123456789abcdef0123456g"}})", LiteralError::INVALID_OBJECT_ID, 1, 16},
	{__LINE__, R"({"x": {"$oid": "0123456789abcdef012345678"}})", LiteralError::INVALID_OBJECT_ID, 1, 16},
	{__LINE__, R"({"x": {"$date": "2020-02-30T00:00:00Z"}})", LiteralError::INVALID_DATE, 1, 17},
	{__LINE__, R"({"x": {"$date": "2020-01-01T00:00:60Z"}})", LiteralError::INVALID_DATE, 1, 17},
	{__LINE__, R"({"x": {"$date": "2020-01-01T00:00:00.1234Z"}})", LiteralError::INVALID_DATE, 1, 17},
	{__LINE__, R"({"x": {"$date": {"$numberLong": "01"}}})", LiteralError::INVALID_DATE, 1, 33},
	{__LINE__, R"({"x": {"$date": {"$numberLong": "9223372036854775808"}}})", LiteralError::INVALID_DATE, 1, 33},
	{__LINE__, R"({"x": {"$uuid": "0123456789abcdef0123456789abcdef"}})", LiteralError::INVALID_UUID, 1, 17},
	{__LINE__, R"({"x": {"$uuid": "0123456-789ab-cdef-0123-456789abcdef"}})", LiteralError::INVALID_UUID, 1, 17},
	{__LINE__, R"({"x": {"$uuid": "01234567-89ab-cdef-0123-456789abcdeg"}})", LiteralError::INVALID_UUID, 1, 17},
	{__LINE__, R"({"x": {"$binary": {"base64": "Zg=", "subType": "00"}}})", LiteralError::INVALID_BASE64, 1, 30},
	{__LINE__, R"({"x": {"$binary": {"base64": "", "subType": "100"}}})", LiteralError::INVALID_SUBTYPE, 1, 45},
	{__LINE__, R"({"x": {"$binary": {"base64": "", "subType": ""}}})", LiteralError::INVALID_SUBTYPE, 1, 45},
	{__LINE__, R"({"x": {"$binary": {"base64": "!", "subType": "zz"}}})", LiteralError::INVALID_BASE64, 1, 30},
	{__LINE__, R"({"x": {"$binary": {"subType": "zz", "base64": "!"}}})", LiteralError::INVALID_SUBTYPE, 1, 31},
	{__LINE__, R"({"x": {"$numberInt": "01"}})", LiteralError::INVALID_NUMBER, 1, 22},
	{__LINE__, R"({"x": {"$numberInt": "2147483648"}})", LiteralError::INTEGER_OUT_OF_RANGE, 1, 22},
	{__LINE__, R"({"x": {"$numberLong": "1.0"}})", LiteralError::INVALID_NUMBER, 1, 23},
	{__LINE__, R"({"x": {"$numberLong": "-9223372036854775809"}})", LiteralError::INTEGER_OUT_OF_RANGE, 1, 23},
	{__LINE__, R"({"x": {"$numberDouble": "inf"}})", LiteralError::INVALID_NUMBER, 1, 25},
	{__LINE__, R"({"x": {"$numberDouble": "1.0000000000000000000000000000000000000001"}})", LiteralError::TOO_MANY_DIGITS, 1, 25},
	{__LINE__, R"({"x": {"$numberDouble": "1e400"}})", LiteralError::DOUBLE_OUT_OF_RANGE, 1, 25},
	{__LINE__, R"({"x": {"$numberDouble": "1e-400"}})", LiteralError::DOUBLE_ROUNDS_TO_ZERO, 1, 25},
	{__LINE__, R"({"x": {"$numberDecimal": "1.2.3"}})", LiteralError::DECIMAL_SYNTAX, 1, 26},
	{__LINE__, R"({"x": {"$numberDecimal": "1.00000000000000000000000000000000001"}})", LiteralError::DECIMAL_INEXACT, 1, 26},
	{__LINE__, R"({"x": {"$numberDecimal": "1e6145"}})", LiteralError::DECIMAL_OVERFLOW, 1, 26},
	{__LINE__, R"({"x": {"$regularExpression": {"pattern": "a\u0000", "options": ""}}})", LiteralError::INVALID_REGULAR_EXPRESSION, 1, 42},
	{__LINE__, R"({"x": {"$regularExpression": {"options": "", "pattern": "\u0000"}}})", LiteralError::INVALID_REGULAR_EXPRESSION, 1, 57},
	{__LINE__, R"({"x": {"$timestamp": {"t": -1, "i": 0}}})", LiteralError::INVALID_TIMESTAMP, 1, 28},
	{__LINE__, R"({"x": {"$timestamp": {"t": -1, "i": -1}}})", LiteralError::INVALID_TIMESTAMP, 1, 28},
	{__LINE__, R"({"x": {"$timestamp": {"t": 1, "i": 4294967296}}})", LiteralError::INVALID_TIMESTAMP, 1, 36},
	{__LINE__, R"({"x": {"$timestamp": {"i": 1.5, "t": 1e2}}})", LiteralError::INVALID_TIMESTAMP, 1, 28},
	{__LINE__, R"({"x": {"$timestamp": {"t": 1, "i": 0.0}}})", LiteralError::INVALID_TIMESTAMP, 1, 36},
};


constexpr ErrorCase READ_PATTERN_ERRORS[] = {
	{__LINE__, "[?]", LiteralError::NOT_A_READ_PATTERN, 1, 1},
	{__LINE__, R"({"a": 1})", LiteralError::NOT_A_READ_PATTERN, 1, 7},
	{__LINE__, R"({"a": "x"})", LiteralError::NOT_A_READ_PATTERN, 1, 7},
	{__LINE__, R"({"a": null})", LiteralError::NOT_A_READ_PATTERN, 1, 7},
	{__LINE__, R"({"a": [?]})", LiteralError::NOT_A_READ_PATTERN, 1, 7},
	{__LINE__, R"({"a": {"$oid": ?}})", LiteralError::NOT_A_READ_PATTERN, 1, 7},
	{__LINE__, R"({"a": {"b": 1, "$oid": "x"}})", LiteralError::NOT_A_READ_PATTERN, 1, 7},
	{__LINE__, R"({"a": ?, "a": ?})", LiteralError::DUPLICATE_NAME, 1, 10},
};


struct DoubleCase
	// A number and the bits of the double it is.
{
	int line;
	std::string_view text;
	Poco::UInt64 bits;
};


constexpr DoubleCase DOUBLE_BOUNDARIES[] = {
	{__LINE__, "1.7976931348623157e308", 0x7FEFFFFFFFFFFFFF},
	{__LINE__, "1.7976931348623158e308", 0x7FEFFFFFFFFFFFFF},
	{__LINE__, "-1.7976931348623157e308", 0xFFEFFFFFFFFFFFFF},
	{__LINE__, "2.2250738585072014e-308", 0x0010000000000000},
	{__LINE__, "2.2250738585072011e-308", 0x000FFFFFFFFFFFFF},
	{__LINE__, "4.9406564584124654e-324", 0x0000000000000001},
	{__LINE__, "5e-324", 0x0000000000000001},
	{__LINE__, "3e-324", 0x0000000000000001},
	{__LINE__, "2.4703282292062328e-324", 0x0000000000000001},
	{__LINE__, "9007199254740993e0", 0x4340000000000000},
	{__LINE__, "9007199254740995e0", 0x4340000000000002},
	{__LINE__, "18014398509481986e0", 0x4350000000000000},
	{__LINE__, "18014398509481990e0", 0x4350000000000002},
	{__LINE__, "1e23", 0x44B52D02C7E14AF6},
	{__LINE__, "8.98846567431158e307", 0x7FE0000000000000},
	{__LINE__, "0.1", 0x3FB999999999999A},
	{__LINE__, "-0.0", 0x8000000000000000},
	{__LINE__, "0e400", 0x0000000000000000},
	{__LINE__, "0.000000000000000000000000000000000000000000000000000000000000000001e66", 0x3FF0000000000000},
	{__LINE__, "1000000000000000000000000000000000000000e-39", 0x3FF0000000000000},
	{__LINE__, "1234567890123456789012345678901234567890e-20", 0x43E56A95319D63E1},
	{__LINE__, "1e308", 0x7FE1CCF385EBC8A0},
	{__LINE__, "1e-323", 0x0000000000000002},
};


struct DoubleErrorCase
	// A number that is no double, and why.
{
	int line;
	std::string_view text;
	NumberError error;
};


constexpr DoubleErrorCase DOUBLE_ERRORS[] = {
	{__LINE__, "1.7976931348623159e308", NumberError::DOUBLE_OUT_OF_RANGE},
	{__LINE__, "9.99e308", NumberError::DOUBLE_OUT_OF_RANGE},
	{__LINE__, "1e309", NumberError::DOUBLE_OUT_OF_RANGE},
	{__LINE__, "0.1e310", NumberError::DOUBLE_OUT_OF_RANGE},
	{__LINE__, "2.4703282292062327e-324", NumberError::DOUBLE_ROUNDS_TO_ZERO},
	{__LINE__, "1e-324", NumberError::DOUBLE_ROUNDS_TO_ZERO},
	{__LINE__, "9e-325", NumberError::DOUBLE_ROUNDS_TO_ZERO},
	{__LINE__, "10e-325", NumberError::DOUBLE_ROUNDS_TO_ZERO},
	{__LINE__, "1.0000000000000000000000000000000000000001", NumberError::TOO_MANY_DIGITS},
	{__LINE__, "01.5", NumberError::INVALID_NUMBER},
	{__LINE__, "1.5x", NumberError::INVALID_NUMBER},
	{__LINE__, "", NumberError::INVALID_NUMBER},
};


struct DateCase
	// An RFC 3339 date-time and its milliseconds since the Unix epoch.
{
	int line;
	std::string_view text;
	Poco::Int64 milliseconds;
};


constexpr DateCase DATES[] = {
	{__LINE__, "1970-01-01T00:00:00Z", 0},
	{__LINE__, "1970-01-01t00:00:00z", 0},
	{__LINE__, "1970-01-01T00:00:00.5Z", 500},
	{__LINE__, "1970-01-01T00:00:00.05Z", 50},
	{__LINE__, "1970-01-01T00:00:00.005Z", 5},
	{__LINE__, "1970-01-01T01:00:00+01:00", 0},
	{__LINE__, "1969-12-31T19:00:00-05:00", 0},
	{__LINE__, "1970-01-01T00:00:00+23:59", -86340000},
	{__LINE__, "1969-12-31T23:59:59.999Z", -1},
	{__LINE__, "2000-02-29T00:00:00Z", 951782400000},
	{__LINE__, "2024-02-29T12:00:00Z", 1709208000000},
	{__LINE__, "0000-01-01T00:00:00Z", -62167219200000},
	{__LINE__, "9999-12-31T23:59:59.999Z", 253402300799999},
};


constexpr std::string_view INVALID_DATES[] = {
	"1900-02-29T00:00:00Z",
	"2023-02-29T00:00:00Z",
	"2020-13-01T00:00:00Z",
	"2020-00-01T00:00:00Z",
	"2020-01-00T00:00:00Z",
	"2020-04-31T00:00:00Z",
	"2020-01-01T24:00:00Z",
	"2020-01-01T00:60:00Z",
	"2020-01-01T00:00:60Z",
	"2020-01-01T00:00:00.Z",
	"2020-01-01T00:00:00.1234Z",
	"2020-01-01T00:00:00",
	"2020-01-01T00:00:00+0100",
	"2020-01-01T00:00:00+24:00",
	"2020-01-01T00:00:00+01:60",
	"2020-01-01 00:00:00Z",
	"20200-01-01T00:00:00Z",
	"2020-1-01T00:00:00Z",
	"2020-01-01T00:00:00ZZ",
	"",
};


constexpr std::string_view COMPILE_TIME_TEXT = R"({
	"i": 1, "l": 5000000000, "d": 0.1, "s": "\u00e9",
	"o": {"$oid": "0123456789abcdef01234567"},
	"t": {"$date": "2020-02-29T12:00:00Z"},
	"b": {"$binary": {"base64": "AQID", "subType": "02"}},
	"n": {"$numberDecimal": "1.5"},
	"a": [true, null, ?],
	?
})";

constexpr LiteralCapacities COMPILE_TIME_CAPACITIES = CountingLiteralParser(COMPILE_TIME_TEXT, LiteralSyntax::LITERAL).used();


[[nodiscard]] constexpr bool parsesAtCompileTime()
{
	const LiteralParser<COMPILE_TIME_CAPACITIES> parser(COMPILE_TIME_TEXT, LiteralSyntax::LITERAL);
	return parser.error() == LiteralError::NONE && !parser.capacityExceeded() && parser.used() == COMPILE_TIME_CAPACITIES &&
		parser.placeholders().size() == 2 && parser.maxDepth() == 1;
}


template <std::size_t N>
[[nodiscard]] constexpr LiteralError compileTimeError(const char (&text)[N])
{
	const LiteralParser<LiteralCapacities{.bytes = 64, .events = 16, .placeholders = 4, .containers = 4}> parser(std::string_view(text, N - 1),
		LiteralSyntax::LITERAL);
	return parser.error();
}


[[nodiscard]] constexpr Poco::UInt64 compileTimeDouble(std::string_view text)
{
	NumberError error = NumberError::NONE;
	return std::bit_cast<Poco::UInt64>(JSONNumber::parseDouble(text, error).value_or(0.0));
}


[[nodiscard]] constexpr Poco::Int64 compileTimeDate(std::string_view text)
{
	return LiteralScalarParser::parseDateTime(text).value_or(0);
}


template <FixedString S>
struct TextTag
{
};


static_assert(parsesAtCompileTime(), "LiteralParser parses a literal with every kind of value at compile time");
static_assert(compileTimeError("[1,]") == LiteralError::TRAILING_COMMA, "LiteralParser reports errors at compile time");
static_assert(compileTimeError(R"({"x": {"$oid": "0"}})") == LiteralError::INVALID_OBJECT_ID, "LiteralParser checks type wrappers at compile time");
static_assert(compileTimeDouble("2.2250738585072011e-308") == 0x000FFFFFFFFFFFFF, "JSONNumber::parseDouble() takes the exact path at compile time");
static_assert(compileTimeDouble("0.1") == 0x3FB999999999999A, "JSONNumber::parseDouble() takes the fast path at compile time");
static_assert(compileTimeDate("2020-02-29T12:34:56.789+01:00") == 1582976096789, "LiteralScalarParser::parseDateTime() runs at compile time");
static_assert(literalPosition("a\nbc", 3).line == 2 && literalPosition("a\nbc", 3).column == 2, "literalPosition() counts lines and columns");
static_assert(std::is_same_v<TextTag<"{}">, TextTag<u8"{}">>, "R\"()\" and u8R\"()\" with the same text are one template argument");


} // namespace


LiteralParserTest::LiteralParserTest(const std::string& name): CppUnit::TestCase(name)
{
}


LiteralParserTest::~LiteralParserTest() = default;


void LiteralParserTest::setUp()
{
}


void LiteralParserTest::tearDown()
{
}


void LiteralParserTest::testValues()
{
	assertEqual (document([](Writer&) {}), literalBytes("{}"));
	assertEqual (document([](Writer&) {}), literalBytes(" \t\r\n[ ] \n"));
	assertEqual (document([](Writer& w)
	{
		w.appendInt32("a", 1);
		w.appendBool("t", true);
		w.appendBool("f", false);
		w.appendNull("n");
		w.appendString("s", "text");
		w.appendDouble("d", 1.5);
		const std::size_t nested = w.beginDocument("o");
		w.appendInt32("x", -2);
		const std::size_t inner = w.beginArray("y");
		w.endDocument(inner);
		w.endDocument(nested);
		const std::size_t array = w.beginArray("arr");
		w.appendInt32("0", 1);
		w.appendString("1", "two");
		const std::size_t element = w.beginDocument("2");
		w.endDocument(element);
		w.endDocument(array);
	}), literalBytes(R"({"a": 1, "t": true, "f": false, "n": null, "s": "text", "d": 1.5,
		"o": {"x": -2, "y": []}, "arr": [1, "two", {}]})"));
	assertEqual (document([](Writer& w)
	{
		w.appendInt32("0", 1);
		const std::size_t nested = w.beginDocument("1");
		w.appendBool("a", true);
		w.endDocument(nested);
	}), literalBytes(R"([1, {"a": true}])"));

	const std::unique_ptr<Parser> parser = parseText(R"({"a": [1]})");
	assertTrue (parser->form() == LiteralForm::DOCUMENT);
	assertEqual (1, parser->maxDepth());
	assertTrue (parseText("[]")->form() == LiteralForm::ARRAY);
}


void LiteralParserTest::testStrings()
{
	assertEqual (document([](Writer& w)
	{
		w.appendString("0", "a\"b\\c/d\b\f\n\r\t");
		w.appendString("1", "\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80");
		w.appendString("2", std::string_view("a\0b", 3));
		w.appendString("3", "caf\xC3\xA9");
		w.appendString("4", "");
	}), literalBytes(R"(["a\"b\\c\/d\b\f\n\r\t", "\u00e9\u20AC\ud83d\ude00", "a\u0000b", )" "\"caf\xC3\xA9\", \"\"]"));
	assertEqual (document([](Writer& w)
	{
		w.appendInt32("\xC3\xA9", 1);
		w.appendInt32("a\"", 2);
	}), literalBytes(R"({"\u00e9": 1, "a\"": 2})"));
	// The first and last code points of the UTF-8 sequence lengths, raw and escaped.
	assertEqual (document([](Writer& w)
	{
		w.appendString("0", "\xE0\xA0\x80\xED\x9F\xBF\xEE\x80\x80\xEF\xBF\xBF\xF0\x90\x80\x80\xF4\x8F\xBF\xBF");
		w.appendString("1", "\xDF\xBF\xE0\xA0\x80\xEF\xBF\xBF");
	}), literalBytes("[\"\xE0\xA0\x80\xED\x9F\xBF\xEE\x80\x80\xEF\xBF\xBF\xF0\x90\x80\x80\xF4\x8F\xBF\xBF\", "
		R"("\u07FF\u0800\uFFFF"])"));
}


void LiteralParserTest::testIntegers()
{
	assertEqual (document([](Writer& w)
	{
		w.appendInt32("0", 2147483647);
		w.appendInt32("1", -2147483647 - 1);
		w.appendInt64("2", 2147483648);
		w.appendInt64("3", -2147483649);
		w.appendInt64("4", 9223372036854775807);
		w.appendInt64("5", -9223372036854775807 - 1);
		w.appendInt32("6", 0);
		w.appendInt32("7", 0);
	}), literalBytes("[2147483647, -2147483648, 2147483648, -2147483649, 9223372036854775807, -9223372036854775808, -0, 0]"));
	assertEqual (document([](Writer& w)
	{
		w.appendDouble("0", -0.0);
		w.appendDouble("1", 1.0);
		w.appendDouble("2", 1000.0);
		w.appendDouble("3", 0.01);
		w.appendDouble("4", 250.0);
	}), literalBytes("[-0.0, 1.0, 1e3, 1E-2, 2.5e+2]"));
}


void LiteralParserTest::testDoubleBoundaries()
{
	for (const DoubleCase& doubleCase: DOUBLE_BOUNDARIES)
	{
		NumberError error = NumberError::NONE;
		const std::optional<double> value = JSONNumber::parseDouble(doubleCase.text, error);
		loop_1_assert(doubleCase.line, value.has_value() && error == NumberError::NONE && bitsOf(*value) == doubleCase.bits);
	}
	for (const DoubleErrorCase& errorCase: DOUBLE_ERRORS)
	{
		NumberError error = NumberError::NONE;
		loop_1_assert(errorCase.line, !JSONNumber::parseDouble(errorCase.text, error).has_value());
		loop_1_assert(errorCase.line, error == errorCase.error);
	}
	// 40 significant digits are accepted.
	NumberError error = NumberError::NONE;
	assertTrue (JSONNumber::parseDouble("1.000000000000000000000000000000000000001", error).has_value());
}


void LiteralParserTest::testRandomDoubles()
{
	std::mt19937_64 random(20261215);
	for (int i = 0; i < 100000; ++i)
	{
		const double value = std::bit_cast<double>(static_cast<Poco::UInt64>(random()));
		if (!std::isfinite(value))
			continue;
		std::array<char, 64> buffer {};
		const std::to_chars_result printed = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
		const std::string_view text(buffer.data(), static_cast<std::size_t>(printed.ptr - buffer.data()));
		// The shortest form of a double reads back as the same double.
		NumberError error = NumberError::NONE;
		const std::optional<double> parsed = JSONNumber::parseDouble(text, error);
		if (!parsed.has_value() || bitsOf(*parsed) != bitsOf(value))
			failmsg("JSONNumber::parseDouble(\"" + std::string(text) + "\") does not read back the double std::to_chars() printed");
	}
}


void LiteralParserTest::testRandomDigitStrings()
{
	std::mt19937_64 random(20261216);
	std::uniform_int_distribution<int> digitCount(1, 40);
	std::uniform_int_distribution<int> digit(0, 9);
	std::uniform_int_distribution<int> exponentValue(-345, 310);
	for (int i = 0; i < 100000; ++i)
	{
		const int count = digitCount(random);
		std::string digits;
		digits.push_back(static_cast<char>('1' + digit(random) % 9));
		for (int k = 1; k < count; ++k)
			digits.push_back(static_cast<char>('0' + digit(random)));
		std::uniform_int_distribution<int> pointPosition(0, count);
		const int point = pointPosition(random);
		std::string text = (random() & 1) != 0 ? "-" : "";
		if (point == 0)
			text += "0." + digits;
		else if (point == count)
			text += digits;
		else
			text += digits.substr(0, static_cast<std::size_t>(point)) + "." + digits.substr(static_cast<std::size_t>(point));
		text += "e" + std::to_string(exponentValue(random));

		// std::from_chars() where the standard library has it for double, otherwise double-conversion;
		// infinity above the range, zero below it.
		const double expected = Poco::strToDouble(text.c_str());
		NumberError error = NumberError::NONE;
		const std::optional<double> parsed = JSONNumber::parseDouble(text, error);
		bool same = false;
		if (parsed.has_value())
			same = bitsOf(*parsed) == bitsOf(expected);
		else if (error == NumberError::DOUBLE_OUT_OF_RANGE)
			same = std::isinf(expected);
		else if (error == NumberError::DOUBLE_ROUNDS_TO_ZERO)
			same = expected == 0.0;
		if (!same)
			failmsg("JSONNumber::parseDouble(\"" + text + "\") differs from Poco::strToDouble()");
	}
}


void LiteralParserTest::testDates()
{
	for (const DateCase& dateCase: DATES)
	{
		const std::optional<Poco::Int64> milliseconds = LiteralScalarParser::parseDateTime(dateCase.text);
		loop_1_assert(dateCase.line, milliseconds.has_value() && *milliseconds == dateCase.milliseconds);
	}
	for (const std::string_view text: INVALID_DATES)
	{
		assertTrue (!LiteralScalarParser::parseDateTime(text).has_value());
	}
	// Leap days of a $date wrapper.
	assertEqual (document([](Writer& w) { w.appendDateTime("d", Poco::Timestamp(951782400000LL * 1000)); }),
		literalBytes(R"({"d": {"$date": "2000-02-29T00:00:00Z"}})"));
}


void LiteralParserTest::testRandomDates()
{
	std::mt19937_64 random(20261217);
	std::uniform_int_distribution<int> year(0, 9999);
	std::uniform_int_distribution<int> month(1, 12);
	std::uniform_int_distribution<int> hour(0, 23);
	std::uniform_int_distribution<int> minute(0, 59);
	std::uniform_int_distribution<int> fractionDigits(0, 3);
	std::uniform_int_distribution<int> zone(0, 2);
	for (int i = 0; i < 100000; ++i)
	{
		const int y = year(random);
		const int m = month(random);
		std::uniform_int_distribution<int> day(1, Poco::DateTime::daysOfMonth(y, m));
		const int d = day(random);
		const int h = hour(random);
		const int mi = minute(random);
		const int s = minute(random);
		const int digits = fractionDigits(random);
		int fraction = 0;
		int scale = 1000;
		for (int k = 0; k < digits; ++k)
		{
			fraction = fraction * 10 + static_cast<int>(random() % 10);
			scale /= 10;
		}
		std::array<char, 64> text {};
		int length = std::snprintf(text.data(), text.size(), "%04d-%02d-%02dT%02d:%02d:%02d", y, m, d, h, mi, s);
		if (digits > 0)
			length += std::snprintf(text.data() + length, text.size() - static_cast<std::size_t>(length), ".%0*d", digits, fraction);
		const int zoneKind = zone(random);
		int offset = 0;
		if (zoneKind == 0)
		{
			length += std::snprintf(text.data() + length, text.size() - static_cast<std::size_t>(length), "Z");
		}
		else
		{
			const int offsetHour = hour(random);
			const int offsetMinute = minute(random);
			offset = (offsetHour * 60 + offsetMinute) * (zoneKind == 1 ? 1 : -1);
			length += std::snprintf(text.data() + length, text.size() - static_cast<std::size_t>(length), "%c%02d:%02d",
				zoneKind == 1 ? '+' : '-', offsetHour, offsetMinute);
		}
		const Poco::DateTime dateTime(y, m, d, h, mi, s, fraction * scale);
		const Poco::Int64 expected = dateTime.timestamp().epochMicroseconds() / 1000 - static_cast<Poco::Int64>(offset) * 60000;
		const std::string_view dateText(text.data(), static_cast<std::size_t>(length));
		const std::optional<Poco::Int64> parsed = LiteralScalarParser::parseDateTime(dateText);
		if (!parsed.has_value() || *parsed != expected)
			failmsg("LiteralScalarParser::parseDateTime(\"" + std::string(dateText) + "\") differs from Poco::DateTime");
	}
}


void LiteralParserTest::testBase64()
{
	constexpr std::pair<std::string_view, std::string_view> VECTORS[] = {
		{"", ""},
		{"f", "Zg=="},
		{"fo", "Zm8="},
		{"foo", "Zm9v"},
		{"foob", "Zm9vYg=="},
		{"fooba", "Zm9vYmE="},
		{"foobar", "Zm9vYmFy"},
	};
	for (const auto& [data, text]: VECTORS)
	{
		const std::string expected = document([data](Writer& w)
		{
			w.appendBinary("b", std::span(reinterpret_cast<const unsigned char*>(data.data()), data.size()), Binary::SUBTYPE_GENERIC);
		});
		assertEqual (expected, literalBytes(R"({"b": {"$binary": {"base64": ")" + std::string(text) + R"(", "subType": "00"}}})"));
	}
	for (const std::string_view text: {"Zg=", "Zg", "Zh==", "Zm9=", "Z===", "=", "Zm9v=", "Zm8=Zm8=", "Zm 9v", "Zm9v\\n", "Zg==Zg==", "Zm9-"})
	{
		const std::string literal = R"({"b": {"$binary": {"base64": ")" + std::string(text) + R"(", "subType": "00"}}})";
		assertTrue (parseText(literal)->error() == LiteralError::INVALID_BASE64);
	}
}


void LiteralParserTest::testWrappers()
{
	// Static: MSVC 19.52 does not capture a constexpr local array.
	static constexpr unsigned char DATA[] = {1, 2, 3};
	static constexpr Poco::UInt64 INFINITY_BITS = 0x7FF0000000000000;
	static constexpr Poco::UInt64 NEGATIVE_INFINITY_BITS = 0xFFF0000000000000;
	static constexpr Poco::UInt64 NAN_BITS = 0x7FF8000000000000;
	assertEqual (document([](Writer& w)
	{
		w.appendObjectId("oid", ObjectId("0123456789abcdef01234567"));
		w.appendObjectId("upper", ObjectId("0123456789abcdef01234567"));
		w.appendDateTime("date", Poco::Timestamp(-1000));
		w.appendDateTime("long", Poco::Timestamp(1700000000123LL * 1000));
		w.appendUUID("uuid", Poco::UUID("01234567-89ab-cdef-0123-456789abcdef"));
		w.appendBinary("generic", DATA, Binary::SUBTYPE_GENERIC);
		w.appendBinary("old", DATA, Binary::SUBTYPE_BINARY_OLD);
		w.appendBinary("uuidSubtype", DATA, Binary::SUBTYPE_UUID);
		w.appendBinary("user", DATA, Binary::SUBTYPE_USER_DEFINED);
		w.appendInt32("int", -5);
		w.appendInt64("long64", 5);
		w.appendDouble("double", 0.1);
		w.appendDouble("negativeZero", -0.0);
		w.appendDouble("infinity", std::bit_cast<double>(INFINITY_BITS));
		w.appendDouble("negativeInfinity", std::bit_cast<double>(NEGATIVE_INFINITY_BITS));
		w.appendDouble("nan", std::bit_cast<double>(NAN_BITS));
		w.appendDecimal128("decimal", Decimal128::fromString("-1.5E+3"));
		w.appendRegularExpression("regex", "a.*b", "xmi");
		w.appendTimestamp("timestamp", BSONTimestamp{Poco::Timestamp::fromEpochTime(1700000000), 7});
		w.appendMinKey("min");
		w.appendMaxKey("max");
		w.appendJavaScriptCode("code", "function() {}");
		w.appendObjectId("escaped", ObjectId("0123456789abcdef01234567"));
	}), literalBytes(R"({
		"oid": {"$oid": "0123456789abcdef01234567"},
		"upper": {"$oid": "0123456789ABCDEF01234567"},
		"date": {"$date": "1969-12-31T23:59:59.999Z"},
		"long": {"$date": {"$numberLong": "1700000000123"}},
		"uuid": {"$uuid": "01234567-89ab-cdef-0123-456789ABCDEF"},
		"generic": {"$binary": {"base64": "AQID", "subType": "0"}},
		"old": {"$binary": {"subType": "02", "base64": "AQID"}},
		"uuidSubtype": {"$binary": {"base64": "AQID", "subType": "04"}},
		"user": {"$binary": {"base64": "AQID", "subType": "80"}},
		"int": {"$numberInt": "-5"},
		"long64": {"$numberLong": "5"},
		"double": {"$numberDouble": "0.1"},
		"negativeZero": {"$numberDouble": "-0"},
		"infinity": {"$numberDouble": "Infinity"},
		"negativeInfinity": {"$numberDouble": "-Infinity"},
		"nan": {"$numberDouble": "NaN"},
		"decimal": {"$numberDecimal": "-1.5E+3"},
		"regex": {"$regularExpression": {"pattern": "a.*b", "options": "xmi"}},
		"timestamp": {"$timestamp": {"t": 1700000000, "i": 7}},
		"min": {"$minKey": 1},
		"max": {"$maxKey": 1},
		"code": {"$code": "function() {}"},
		"escaped": {"\u0024oid": "0123456789abcdef01234567"}
	})"));
	// $numberDecimal takes what Decimal128::fromString() takes, beyond the JSON number syntax.
	assertEqual (document([](Writer& w)
	{
		w.appendDecimal128("nan", Decimal128::fromString("NaN"));
		w.appendDecimal128("inf", Decimal128::fromString("inf"));
		w.appendDecimal128("plus", Decimal128::fromString("+1"));
		w.appendDecimal128("point", Decimal128::fromString(".5"));
	}), literalBytes(R"({"nan": {"$numberDecimal": "NaN"}, "inf": {"$numberDecimal": "inf"},
		"plus": {"$numberDecimal": "+1"}, "point": {"$numberDecimal": ".5"}})"));
	// In an array, and with whitespace around the members.
	assertEqual (document([](Writer& w)
	{
		w.appendInt64("0", 1);
		w.appendMinKey("1");
	}), literalBytes(R"([{ "$numberLong" : "1" }, {"$minKey":1}])"));
}


void LiteralParserTest::testOrdinaryDocuments()
{
	// The outermost document is never a type wrapper.
	assertEqual (document([](Writer& w) { w.appendString("$oid", "x"); }), literalBytes(R"({"$oid": "x"})"));
	assertEqual (document([](Writer& w)
	{
		const std::size_t query = w.beginDocument("q");
		w.appendString("$regex", "x");
		w.appendString("$options", "i");
		w.endDocument(query);
		const std::size_t type = w.beginDocument("t");
		w.appendString("$type", "string");
		w.endDocument(type);
		const std::size_t reference = w.beginDocument("r");
		w.appendString("$ref", "c");
		w.appendInt32("$id", 1);
		w.appendString("$db", "d");
		w.endDocument(reference);
		const std::size_t scope = w.beginDocument("s");
		const std::size_t empty = w.beginDocument("$scope");
		w.endDocument(empty);
		w.endDocument(scope);
		const std::size_t operators = w.beginDocument("o");
		w.appendInt32("$gt", 1);
		w.endDocument(operators);
	}), literalBytes(R"({"q": {"$regex": "x", "$options": "i"}, "t": {"$type": "string"},
		"r": {"$ref": "c", "$id": 1, "$db": "d"}, "s": {"$scope": {}}, "o": {"$gt": 1}})"));
}


void LiteralParserTest::testWrapperErrorOrder()
{
	// A type wrapper outside an invalid one decides the error.
	constexpr ErrorCase CASES[] = {
		{__LINE__, R"({"x": {"a": {"$oid": "zz"}}})", LiteralError::INVALID_OBJECT_ID, 1, 22},
		{__LINE__, R"({"x": {"a": {"$oid": "zz"}, "$date": 1}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
		{__LINE__, R"({"x": {"a": 1e999, "$oid": "0123456789abcdef01234567"}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
		{__LINE__, R"({"x": {"y": {"a": 1, "a": 2}, "$oid": "0123456789abcdef01234567"}})", LiteralError::INVALID_TYPE_WRAPPER, 1, 7},
		{__LINE__, R"([{"x": {"a": 1e999}}])", LiteralError::DOUBLE_OUT_OF_RANGE, 1, 14},
	};
	for (const ErrorCase& errorCase: CASES)
		loop_1_assert(errorCase.line, reports(errorCase));
}


void LiteralParserTest::testDuplicateNames()
{
	constexpr ErrorCase CASES[] = {
		{__LINE__, R"({"a": 1, "b": 2, "a": 3, "b": 4})", LiteralError::DUPLICATE_NAME, 1, 18},
		{__LINE__, R"({"b": 1, "b": 2, "a": 3, "a": 4})", LiteralError::DUPLICATE_NAME, 1, 10},
		{__LINE__, R"({"a": 1, "a": 2, "a": 3})", LiteralError::DUPLICATE_NAME, 1, 10},
		{__LINE__, R"({"a": 1, "\u0061": 2})", LiteralError::DUPLICATE_NAME, 1, 10},
		{__LINE__, R"({"x": {"a": 1, "a": 2}})", LiteralError::DUPLICATE_NAME, 1, 16},
		{__LINE__, R"({"a": {"b": {"c": 1}, "d": [1]}, "e": 2, "a": 3})", LiteralError::DUPLICATE_NAME, 1, 42},
	};
	for (const ErrorCase& errorCase: CASES)
		loop_1_assert(errorCase.line, reports(errorCase));
	assertTrue (parseText(R"({"a": 1, "b": {"a": 1}, "c": [1, 1], ?, ?, "A": 2})")->error() == LiteralError::NONE);
}


void LiteralParserTest::testPlaceholders()
{
	const std::string_view text = R"({"a": ?, ?, "b": [?, 1]})";
	const std::unique_ptr<Parser> parser = parseText(text);
	assertTrue (parser->error() == LiteralError::NONE);
	const std::span<const std::size_t> placeholders = parser->placeholders();
	assertEqual (3, placeholders.size());
	assertEqual (6, placeholders[0]);
	assertEqual (9, placeholders[1]);
	assertEqual (18, placeholders[2]);

	using Kind = LiteralEvent::Kind;
	constexpr Kind KINDS[] = {
		Kind::OPEN, Kind::ELEMENT, Kind::VALUE, Kind::MEMBERS, Kind::ELEMENT, Kind::OPEN,
		Kind::ELEMENT, Kind::VALUE, Kind::ELEMENT, Kind::BYTES, Kind::CLOSE, Kind::CLOSE
	};
	const std::span<const LiteralEvent> events = parser->events();
	assertEqual (std::size(KINDS), events.size());
	for (std::size_t i = 0; i < events.size(); ++i)
		loop_1_assert(static_cast<int>(i), events[i].kind == KINDS[i]);

	const std::span<const char> bytes = parser->bytes();
	assertTrue (bytes[events[1].offset] == 0);
	assertEqual ("a", std::string(bytes.data() + events[1].offset + 1, events[1].length - 2));
	assertEqual (0, events[2].index);
	assertEqual (6, events[2].textOffset);
	assertEqual (1, events[3].index);
	assertEqual (static_cast<int>(ElementType::ARRAY), static_cast<int>(bytes[events[4].offset]));
	assertEqual (1, events[5].level);
	assertEqual (1, events[5].index);
	assertEqual (5, events[5].length);
	assertEqual (17, events[5].textOffset);
	assertTrue (bytes[events[6].offset] == 0);
	assertTrue (events[7].array);
	assertEqual (1, events[7].level);
	assertEqual (2, events[7].index);
	assertEqual ("1", std::string(bytes.data() + events[8].offset + 1, events[8].length - 2));
	assertEqual (0, events[11].index);
	assertEqual (0, events[11].level);
}


void LiteralParserTest::testReadPatterns()
{
	const std::unique_ptr<Parser> pattern = parseText(R"({"a": ?, "b": {"c": ?, ?}, ?, "d": {}, "$oid": ?})", LiteralSyntax::READ_PATTERN);
	assertTrue (pattern->error() == LiteralError::NONE);
	assertEqual (5, pattern->placeholders().size());
	for (const ErrorCase& errorCase: READ_PATTERN_ERRORS)
		loop_1_assert(errorCase.line, reports(errorCase, LiteralSyntax::READ_PATTERN));
}


void LiteralParserTest::testDepth()
{
	const auto nested = [](int levels)
	{
		return std::string(static_cast<std::size_t>(levels), '[') + std::string(static_cast<std::size_t>(levels), ']');
	};
	const std::string deepest = nested(Poco::BSON::Impl::MAX_LITERAL_DEPTH + 1);
	const std::unique_ptr<Parser> parser = parseText(deepest);
	assertTrue (parser->error() == LiteralError::NONE);
	assertEqual (Poco::BSON::Impl::MAX_LITERAL_DEPTH, parser->maxDepth());

	const std::string tooDeep = nested(Poco::BSON::Impl::MAX_LITERAL_DEPTH + 2);
	assertTrue (reports({__LINE__, tooDeep, LiteralError::TOO_DEEP, 1, 66}));
	std::string documents;
	for (int i = 0; i <= Poco::BSON::Impl::MAX_LITERAL_DEPTH + 1; ++i)
		documents += "{\"a\":";
	documents += "1" + std::string(Poco::BSON::Impl::MAX_LITERAL_DEPTH + 2, '}');
	assertTrue (reports({__LINE__, documents, LiteralError::TOO_DEEP, 1, 326}));
}


void LiteralParserTest::testErrorPositions()
{
	for (const ErrorCase& errorCase: GRAMMAR_ERRORS)
		loop_1_assert(errorCase.line, reports(errorCase));
	for (const ErrorCase& errorCase: VALUE_ERRORS)
		loop_1_assert(errorCase.line, reports(errorCase));
	for (const ErrorCase& errorCase: WRAPPER_ERRORS)
		loop_1_assert(errorCase.line, reports(errorCase));
}


void LiteralParserTest::testCapacities()
{
	constexpr std::string_view TEXTS[] = {
		"{}",
		"[[], {}, [[[1]]]]",
		R"({"a": 1, "b": "two", "c": [true, null, 1.5], "d": {"e": ?}, ?})",
		R"({"x": {"$binary": {"base64": "Zm9vYmFy", "subType": "02"}}, "y": {"$regularExpression": {"pattern": "a", "options": "ix"}}})",
		R"({"x": {"$date": "2020-01-01T00:00:00Z"}, "d": {"$numberDecimal": "12345678901234567890"}, "e": [{"$numberLong": "7"}]})",
		R"({"z": 1, "y": 2, "x": 3, "w": {"v": 4, "u": 5}})",
	};
	for (const std::string_view text: TEXTS)
	{
		const std::unique_ptr<Parser> parser = parseText(text);
		assertTrue (parser->error() == LiteralError::NONE);
		const CountingLiteralParser counted(text, LiteralSyntax::LITERAL);
		assertTrue (parser->used() == counted.used());
		const auto reused = std::make_unique<Parser>(counted);
		assertTrue (reused->error() == LiteralError::NONE);
		assertTrue (reused->used() == parser->used());
		assertTrue (reused->form() == parser->form() && reused->maxDepth() == parser->maxDepth());
		assertTrue (std::ranges::equal(reused->bytes(), parser->bytes()));
		assertTrue (std::ranges::equal(reused->placeholders(), parser->placeholders()));
		assertTrue (std::ranges::equal(reused->events(), parser->events(), [](const LiteralEvent& a, const LiteralEvent& b)
		{
			return a.kind == b.kind && a.array == b.array && a.level == b.level && a.offset == b.offset && a.length == b.length &&
				a.index == b.index && a.textOffset == b.textOffset;
		}));
	}
	// For a malformed literal, the capacities are an upper bound.
	constexpr std::string_view MALFORMED[] = {
		R"({"x": {"a": 1, "b": [1, 2, 3], "$date": "2020-01-01T00:00:00Z"}})",
		R"({"x": {"a": 1e999, "$oid": "0123456789abcdef01234567"}})",
		R"({"x": {"$oid": "zz"}, "y": [1, 2]})",
		R"({"a": 1, "b": 2, "a": 3})",
		R"({"a": [1, 2, {"b": 1e-999}]})",
	};
	for (const std::string_view text: MALFORMED)
	{
		const std::unique_ptr<Parser> parser = parseText(text);
		assertTrue (parser->error() != LiteralError::NONE);
		const LiteralCapacities used = parser->used();
		const LiteralCapacities capacities = CountingLiteralParser(text, LiteralSyntax::LITERAL).used();
		assertTrue (used.bytes <= capacities.bytes);
		assertTrue (used.events <= capacities.events);
		assertTrue (used.placeholders <= capacities.placeholders);
		assertTrue (used.containers <= capacities.containers);
	}

	// One less than CountingLiteralParser states: the parse stops.
	constexpr std::string_view TEXT = R"({"a": "text", "b": [1, 2]})";
	constexpr LiteralCapacities CAPACITIES = CountingLiteralParser(TEXT, LiteralSyntax::LITERAL).used();
	constexpr LiteralCapacities FEWER_BYTES = {.bytes = CAPACITIES.bytes - 1, .events = CAPACITIES.events,
		.placeholders = CAPACITIES.placeholders, .containers = CAPACITIES.containers};
	constexpr LiteralCapacities FEWER_EVENTS = {.bytes = CAPACITIES.bytes, .events = CAPACITIES.events - 1,
		.placeholders = CAPACITIES.placeholders, .containers = CAPACITIES.containers};
	constexpr LiteralCapacities FEWER_CONTAINERS = {.bytes = CAPACITIES.bytes, .events = CAPACITIES.events,
		.placeholders = CAPACITIES.placeholders, .containers = CAPACITIES.containers - 1};
	const LiteralParser<FEWER_BYTES> small(TEXT, LiteralSyntax::LITERAL);
	assertTrue (small.capacityExceeded());
	assertTrue (small.error() == LiteralError::NONE);
	const LiteralParser<FEWER_EVENTS> fewEvents(TEXT, LiteralSyntax::LITERAL);
	assertTrue (fewEvents.capacityExceeded());
	const LiteralParser<FEWER_CONTAINERS> fewContainers(TEXT, LiteralSyntax::LITERAL);
	assertTrue (fewContainers.capacityExceeded());
	const LiteralParser<CAPACITIES> exact(TEXT, LiteralSyntax::LITERAL);
	assertTrue (!exact.capacityExceeded());
}


CppUnit::Test* LiteralParserTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("LiteralParserTest");

	CppUnit_addTest(pSuite, LiteralParserTest, testValues);
	CppUnit_addTest(pSuite, LiteralParserTest, testStrings);
	CppUnit_addTest(pSuite, LiteralParserTest, testIntegers);
	CppUnit_addTest(pSuite, LiteralParserTest, testDoubleBoundaries);
	CppUnit_addTest(pSuite, LiteralParserTest, testRandomDoubles);
	CppUnit_addTest(pSuite, LiteralParserTest, testRandomDigitStrings);
	CppUnit_addTest(pSuite, LiteralParserTest, testDates);
	CppUnit_addTest(pSuite, LiteralParserTest, testRandomDates);
	CppUnit_addTest(pSuite, LiteralParserTest, testBase64);
	CppUnit_addTest(pSuite, LiteralParserTest, testWrappers);
	CppUnit_addTest(pSuite, LiteralParserTest, testOrdinaryDocuments);
	CppUnit_addTest(pSuite, LiteralParserTest, testWrapperErrorOrder);
	CppUnit_addTest(pSuite, LiteralParserTest, testDuplicateNames);
	CppUnit_addTest(pSuite, LiteralParserTest, testPlaceholders);
	CppUnit_addTest(pSuite, LiteralParserTest, testReadPatterns);
	CppUnit_addTest(pSuite, LiteralParserTest, testDepth);
	CppUnit_addTest(pSuite, LiteralParserTest, testErrorPositions);
	CppUnit_addTest(pSuite, LiteralParserTest, testCapacities);

	return pSuite;
}
