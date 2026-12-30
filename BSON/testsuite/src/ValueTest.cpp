//
// ValueTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ValueTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/Timestamp.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <ctime>
#include <string>
#include <type_traits>


using Poco::BSON::Binary;
using Poco::BSON::BSONTimestamp;
using Poco::BSON::Decimal128;
using Poco::BSON::JavaScriptCode;
using Poco::BSON::MaxKey;
using Poco::BSON::MinKey;
using Poco::BSON::ObjectId;
using Poco::BSON::RegularExpression;
using namespace std::string_literals;


namespace {


template <typename E>
[[nodiscard]] std::string rejection(const std::string& text)
	// The message of the E that Decimal128::fromString() throws for text, or an
	// empty string if it accepts text.
{
	try
	{
		[[maybe_unused]] const Decimal128 value = Decimal128::fromString(text);
	}
	catch (const E& exc)
	{
		// POCO_ENABLE_TRACE appends a stack trace on a new line.
		return exc.message().substr(0, exc.message().find('\n'));
	}
	return {};
}


} // namespace


ValueTest::ValueTest(const std::string& name): CppUnit::TestCase(name)
{
}


ValueTest::~ValueTest() = default;


void ValueTest::setUp()
{
}


void ValueTest::tearDown()
{
}


void ValueTest::testObjectIdFromString()
{
	const ObjectId lower("507f1f77bcf86cd799439011");
	assertEqual("507f1f77bcf86cd799439011"s, lower.toString());

	const ObjectId upper("507F1F77BCF86CD799439011");
	assertEqual("507f1f77bcf86cd799439011"s, upper.toString());
	assertEqual("507F1F77BCF86CD799439011"s, upper.toString("%02X"));
}


void ValueTest::testObjectIdInvalidString()
{
	try
	{
		ObjectId tooShort("507f1f77bcf86cd79943901");
		fail("a string of 23 characters must throw");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}

	try
	{
		ObjectId notHex("507f1f77bcf86cd79943901g");
		fail("a string with a character that is not a hexadecimal digit must throw");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
}


void ValueTest::testObjectIdFromBytes()
{
	static constexpr unsigned char BYTES[ObjectId::SIZE] = {
		0x50, 0x7f, 0x1f, 0x77, 0xbc, 0xf8, 0x6c, 0xd7, 0x99, 0x43, 0x90, 0x11
	};
	const ObjectId fromBytes(BYTES);
	assertEqual("507f1f77bcf86cd799439011"s, fromBytes.toString());
	assertTrue(std::ranges::equal(BYTES, fromBytes.bytes()));

	const ObjectId fromString("507f1f77bcf86cd799439011");
	assertTrue(std::ranges::equal(BYTES, fromString.bytes()));

	const ObjectId copy(fromString.bytes());
	assertEqual(fromString.toString(), copy.toString());

	static_assert(!std::is_default_constructible_v<ObjectId>,
		"an ObjectId is always created from its value");
}


void ValueTest::testObjectIdTimestamp()
{
	const ObjectId id("536aeebba081de6815000002");
	assertEqual(static_cast<std::time_t>(0x536aeebb), id.timestamp().epochTime());

	// The seconds are unsigned: from 2038-01-19T03:14:08Z on, they do not fit an Int32.
	assertTrue(ObjectId("800000000000000000000000").timestamp() == Poco::DateTime(2038, 1, 19, 3, 14, 8).timestamp());
	assertTrue(ObjectId("ffffffff0000000000000000").timestamp() == Poco::DateTime(2106, 2, 7, 6, 28, 15).timestamp());
}


void ValueTest::testObjectIdEquality()
{
	const ObjectId id("507f1f77bcf86cd799439011");
	assertTrue(id == ObjectId("507F1F77BCF86CD799439011"));
	assertTrue(id == ObjectId(id.bytes()));
	assertTrue(id != ObjectId("507f1f77bcf86cd799439012"));
	assertTrue(id != ObjectId("407f1f77bcf86cd799439011"));
}


void ValueTest::testBinaryFromString()
{
	const Binary empty;
	assertEqual(0u, static_cast<unsigned>(empty.subtype()));
	assertEqual(std::size_t{0}, empty.buffer().size());
	assertEqual("\"\""s, empty.toString());

	const Binary generic("abc"s);
	assertEqual(static_cast<unsigned>(Binary::SUBTYPE_GENERIC), static_cast<unsigned>(generic.subtype()));
	assertEqual("abc"s, generic.toRawString());
	assertEqual("\"YWJj\""s, generic.toString());

	const std::string withNull("a\0b", 3);
	Binary userDefined(withNull, Binary::SUBTYPE_USER_DEFINED);
	assertEqual(static_cast<unsigned>(Binary::SUBTYPE_USER_DEFINED), static_cast<unsigned>(userDefined.subtype()));
	assertEqual(withNull, userDefined.toRawString());

	userDefined.subtype(Binary::SUBTYPE_MD5);
	assertEqual(static_cast<unsigned>(Binary::SUBTYPE_MD5), static_cast<unsigned>(userDefined.subtype()));

	const Binary sized(4, Binary::SUBTYPE_GENERIC);
	assertEqual(std::size_t{4}, sized.buffer().size());
}


void ValueTest::testBinaryFromUUID()
{
	const Poco::UUID uuid("550e8400-e29b-41d4-a716-446655440000");
	const Binary binary(uuid);
	assertEqual(static_cast<unsigned>(Binary::SUBTYPE_UUID), static_cast<unsigned>(binary.subtype()));
	assertEqual(std::size_t{16}, binary.buffer().size());
	assertTrue(binary.uuid() == uuid);
	assertEqual("\"UUID(550e8400-e29b-41d4-a716-446655440000)\""s, binary.toString());
}


void ValueTest::testBinaryNotUUID()
{
	const Binary binary("0123456789abcdef"s, Binary::SUBTYPE_GENERIC);
	try
	{
		[[maybe_unused]] const Poco::UUID uuid = binary.uuid();
		fail("a binary of subtype 0 holds no UUID");
	}
	catch (Poco::BadCastException&)
	{
	}
}


void ValueTest::testBinaryToStringHasNoLineBreaks()
{
	// 54 bytes give 72 characters, the default line length of Poco::Base64Encoder.
	const Binary line(std::string(54, 'a'));
	assertEqual("\"YWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFh\""s, line.toString());

	const std::string text = Binary(std::string(200, 'a')).toString();
	assertEqual(std::size_t{270}, text.size());
	assertTrue(text.find_first_of("\r\n") == std::string::npos);
}


void ValueTest::testDecimal128FromString()
{
	assertEqual("0"s, Decimal128().toString());
	assertTrue(Decimal128() == Decimal128::positiveZero());

	assertEqual("1.5"s, Decimal128::fromString("1.5").toString());
	assertEqual("-0.001"s, Decimal128::fromString("-0.001").toString());
	assertEqual("1.00"s, Decimal128::fromString("1.00").toString());
	assertEqual("1E+3"s, Decimal128::fromString("1E3").toString());
	assertEqual("1.23E-10"s, Decimal128::fromString("1.23e-10").toString());
	assertEqual("-0"s, Decimal128::fromString("-0").toString());
	assertTrue(Decimal128::fromString("-0") == Decimal128::negativeZero());

	const Decimal128 value = Decimal128::fromString("12345.6789");
	assertTrue(Decimal128(value.low(), value.high()) == value);
	assertTrue(Decimal128::fromString("12345.678") != value);
}


void ValueTest::testDecimal128SpecialValues()
{
	assertTrue(Decimal128::nan().isNaN());
	assertEqual("NaN"s, Decimal128::fromString("nan").toString());
	assertTrue(Decimal128::positiveInfinity().isInfinite());
	assertFalse(Decimal128::positiveInfinity().isNegative());
	assertTrue(Decimal128::negativeInfinity().isNegative());
	assertEqual("Infinity"s, Decimal128::fromString("Inf").toString());
	assertEqual("-Infinity"s, Decimal128::fromString("-Infinity").toString());
}


void ValueTest::testDecimal128InvalidString()
{
	try
	{
		[[maybe_unused]] const Decimal128 value = Decimal128::fromString("1.2.3");
		fail("a string with two decimal points must throw");
	}
	catch (Poco::SyntaxException&)
	{
	}

	try
	{
		[[maybe_unused]] const Decimal128 value = Decimal128::fromString("12345678901234567890123456789012345");
		fail("35 significant digits must throw");
	}
	catch (Poco::RangeException&)
	{
	}
}


void ValueTest::testDecimal128ErrorMessages()
{
	assertEqual("Decimal128::fromString: empty string"s, rejection<Poco::SyntaxException>(""));
	assertEqual("Decimal128::fromString: missing digits in '-'"s, rejection<Poco::SyntaxException>("-"));
	assertEqual("Decimal128::fromString: trailing junk after NaN in 'NaNx'"s, rejection<Poco::SyntaxException>("NaNx"));
	assertEqual("Decimal128::fromString: trailing junk after Infinity in 'Infx'"s, rejection<Poco::SyntaxException>("Infx"));
	assertEqual("Decimal128::fromString: multiple decimal points in '1.2.3'"s, rejection<Poco::SyntaxException>("1.2.3"));
	assertEqual("Decimal128::fromString: invalid character in '1x'"s, rejection<Poco::SyntaxException>("1x"));
	assertEqual("Decimal128::fromString: no digits in '.'"s, rejection<Poco::SyntaxException>("."));
	assertEqual("Decimal128::fromString: missing exponent digits in '1E'"s, rejection<Poco::SyntaxException>("1E"));
	assertEqual("Decimal128::fromString: invalid exponent in '1E+x'"s, rejection<Poco::SyntaxException>("1E+x"));
	assertEqual("Decimal128::fromString: more than 34 significant digits in '12345678901234567890123456789012345'"s,
		rejection<Poco::RangeException>("12345678901234567890123456789012345"));
	assertEqual("Decimal128::fromString: exponent out of range in '1E-6177'"s, rejection<Poco::RangeException>("1E-6177"));
	assertEqual("Decimal128::fromString: exponent out of range in '1E+6145'"s, rejection<Poco::RangeException>("1E+6145"));
}


void ValueTest::testDecimal128ExponentRange()
{
	assertEqual("1.0E+6112"s, Decimal128::fromString("1E+6112").toString());
	assertEqual("1E-6176"s, Decimal128::fromString("1E-6176").toString());
	assertEqual("0E+6111"s, Decimal128::fromString("0E+8000").toString());
}


void ValueTest::testDecimal128RoundTrip()
{
	const Decimal128 values[] = {
		Decimal128::fromString("1.5"),
		Decimal128::fromString("-0"),
		Decimal128::fromString("0.000001"),
		Decimal128::fromString("1.23E-10"),
		Decimal128::fromString("-0E-6176"),
		Decimal128::fromString("-1E+6111"),
		Decimal128::fromString("9999999999999999999999999999999999E+6111"),
		Decimal128::fromString("0E+6111"),
		Decimal128::positiveInfinity(),
		Decimal128::negativeInfinity(),
	};
	for (const Decimal128& value: values)
		assertTrue(Decimal128::fromString(value.toString()) == value);
}


void ValueTest::testRegularExpression()
{
	RegularExpression regex("^ab+c$", "i");
	assertEqual("^ab+c$"s, regex.getPattern());
	assertEqual("i"s, regex.getOptions());
	assertTrue(regex.createRE()->match("ABBC"));

	regex.setPattern("^x$");
	regex.setOptions("");
	assertEqual("^x$"s, regex.getPattern());
	assertEqual(""s, regex.getOptions());
	assertFalse(regex.createRE()->match("X"));

	const RegularExpression empty;
	assertTrue(empty.getPattern().empty());
	assertTrue(empty.getOptions().empty());
}


void ValueTest::testJavaScriptCode()
{
	JavaScriptCode code;
	assertTrue(code.getCode().empty());

	code.setCode("function() { return 1; }");
	assertEqual("function() { return 1; }"s, code.getCode());
}


void ValueTest::testSentinelsAndTimestamp()
{
	static_assert(std::is_empty_v<MinKey>, "MinKey has no payload");
	static_assert(std::is_empty_v<MaxKey>, "MaxKey has no payload");

	const BSONTimestamp timestamp{Poco::Timestamp::fromEpochTime(1700000000), 7};
	assertEqual(static_cast<std::time_t>(1700000000), timestamp.ts.epochTime());
	assertEqual(7, timestamp.inc);

	const Poco::Timestamp beforeInitial;
	const BSONTimestamp initial;
	assertTrue(initial.ts >= beforeInitial);
	assertEqual(0, initial.inc);

	const BSONTimestamp largestIncrement{Poco::Timestamp::fromEpochTime(1700000000), 0xFFFFFFFF};
	assertEqual(0xFFFFFFFFu, Poco::BSON::decodeTimestamp(Poco::BSON::encodeTimestamp(largestIncrement)).inc);
}


CppUnit::Test* ValueTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ValueTest");

	CppUnit_addTest(pSuite, ValueTest, testObjectIdFromString);
	CppUnit_addTest(pSuite, ValueTest, testObjectIdInvalidString);
	CppUnit_addTest(pSuite, ValueTest, testObjectIdFromBytes);
	CppUnit_addTest(pSuite, ValueTest, testObjectIdTimestamp);
	CppUnit_addTest(pSuite, ValueTest, testObjectIdEquality);
	CppUnit_addTest(pSuite, ValueTest, testBinaryFromString);
	CppUnit_addTest(pSuite, ValueTest, testBinaryFromUUID);
	CppUnit_addTest(pSuite, ValueTest, testBinaryNotUUID);
	CppUnit_addTest(pSuite, ValueTest, testBinaryToStringHasNoLineBreaks);
	CppUnit_addTest(pSuite, ValueTest, testDecimal128FromString);
	CppUnit_addTest(pSuite, ValueTest, testDecimal128SpecialValues);
	CppUnit_addTest(pSuite, ValueTest, testDecimal128InvalidString);
	CppUnit_addTest(pSuite, ValueTest, testDecimal128ErrorMessages);
	CppUnit_addTest(pSuite, ValueTest, testDecimal128ExponentRange);
	CppUnit_addTest(pSuite, ValueTest, testDecimal128RoundTrip);
	CppUnit_addTest(pSuite, ValueTest, testRegularExpression);
	CppUnit_addTest(pSuite, ValueTest, testJavaScriptCode);
	CppUnit_addTest(pSuite, ValueTest, testSentinelsAndTimestamp);

	return pSuite;
}
