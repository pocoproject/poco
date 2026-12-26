//
// VarConversionTest.h
//
// Library: Foundation
// Package: Dynamic
// Module:  VarConversionTest
//
// Definition of the VarConversionTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef VarConversionTest_INCLUDED
#define VarConversionTest_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Exception.h"
#include "CppUnit/TestCase.h"
#include <cmath>
#include <limits>
#include <string>


POCO_CHECK_MINMAX_MACROS


class VarConversionTest: public CppUnit::TestCase
{
public:
	explicit VarConversionTest(const std::string& name);
	~VarConversionTest() override;

	void testInt8();
	void testInt16();
	void testInt32();
	void testInt64();
	void testUInt8();
	void testUInt16();
	void testUInt32();
	void testUInt64();
	void testBool();
	void testChar();
	void testFloat();
	void testDouble();
	void testLong();
	void testULong();
	void testLongLong();
	void testULongLong();
	void testEnumType();
	void testString();
	void testConversionOperator();
	void testLimitsInt();
	void testLimitsFloat();
	void testLongConvertsAtItsWidth();
	void testIntegerToFloatingPointIsExact();
	void testStringToTimeUsesZoneOffset();
	void testEmptyUTF16StringIsFalse();
	void testEpochMicrosecondsOutsideDateTimeRange();
	void testEveryIntegerTypeConvertsToTimeValues();
	void testNegativeEpochToUnsigned();
	void testIsArrayOnlyForContainers();
	void testCharConvertsAsUnsignedByte();
	void testNumbersConvertToUTF16String();
	void testUUIDConvertsToUUID();
	void testTimeValuesKeepFractionalSeconds();
	void testBoolIsNotNumeric();
	void testStringToNumberIsConsistent();
	void testStringToIntegerRange();
	void testInfinityConvertsToFloat();
	void testEnumConvertsAsUnderlyingType();
	void testLongDouble();
	void testLongDoubleToString();
	void testNumericConversionBoundaries();
	void testFloatingPointToIntegerTruncates();
	void testLocalDateTimeConvertsToUTC();
	void testTimeStringOutsideDateTimeRange();
	void testRangeExceptionMessages();
	void testLocalTimeOutsideDateTimeRange();
	void testTimestampOutsideDateTimeRange();
	void testFloatMaxConvertsBackFromString();
	void testOtherValuesConvertToUTF16String();
	void testBlankStringIsNotANumber();
	void testNonFiniteTextConverts();

	void setUp() override;
	void tearDown() override;
	static CppUnit::Test* suite();

private:
	template<typename TL, typename TS>
	void testLimitsSigned()
	{
		TL iMin = std::numeric_limits<TS>::min();
		Poco::Dynamic::Var da = iMin - 1;
		try { static_cast<void>(da.convert<TS>()); fail("must fail"); }
		catch (Poco::RangeException&) {}

		TL iMax = std::numeric_limits<TS>::max();
		da = iMax + 1;
		try { static_cast<void>(da.convert<TS>()); fail("must fail"); }
		catch (Poco::RangeException&) {}
	}

	template<typename TL, typename TS>
	void testLimitsFloatToInt()
	{
		Poco::Dynamic::Var da;

		if (std::numeric_limits<TS>::is_signed)
		{
			TL iMin = static_cast<TL>(std::numeric_limits<TS>::min());
			da = iMin * 10;
			try { static_cast<void>(da.convert<TS>()); fail("must fail"); }
			catch (Poco::RangeException&) {}
		}

		TL iMax = static_cast<TL>(std::numeric_limits<TS>::max());
		da = iMax * 10;
		try { static_cast<void>(da.convert<TS>()); fail("must fail"); }
		catch (Poco::RangeException&) {}

		// max() + 1 = 2^digits; float and double round max() of the wider types up to it.
		const TL maxPlusOne = std::ldexp(TL{1}, std::numeric_limits<TS>::digits);
		da = maxPlusOne;
		try { static_cast<void>(da.convert<TS>()); fail("must fail"); }
		catch (Poco::RangeException&) {}

		const TL largest = std::nextafter(maxPlusOne, TL{0});
		da = largest;
		assertEqual (static_cast<TS>(largest), da.convert<TS>());

		const TL lowest = static_cast<TL>(std::numeric_limits<TS>::lowest());
		da = lowest;
		assertEqual (std::numeric_limits<TS>::lowest(), da.convert<TS>());

		// The next value below lowest() converts only if it truncates to lowest().
		const TL below = std::nextafter(lowest, -std::numeric_limits<TL>::infinity());
		da = below;
		if (std::trunc(below) == lowest)
		{
			assertEqual (std::numeric_limits<TS>::lowest(), da.convert<TS>());
		}
		else
		{
			try { static_cast<void>(da.convert<TS>()); fail("must fail"); }
			catch (Poco::RangeException&) {}
		}

		da = std::numeric_limits<TL>::quiet_NaN();
		try { static_cast<void>(da.convert<TS>()); fail("must fail"); }
		catch (Poco::RangeException&) {}
	}

	template<typename TS, typename TU>
	void testLimitsSignedUnsigned()
	{
		assertTrue (std::numeric_limits<TS>::is_signed);
		assertTrue (!std::numeric_limits<TU>::is_signed);

		TS iMin = std::numeric_limits<TS>::min();
		Poco::Dynamic::Var dMin = iMin;
		try { static_cast<void>(dMin.convert<TU>()); fail("must fail"); }
		catch (Poco::RangeException&) {}

		if constexpr (sizeof(TS) == sizeof(TU))
		{
			TU iMax = std::numeric_limits<TU>::max();
			Poco::Dynamic::Var dMax = iMax;
			try { static_cast<void>(dMax.convert<TS>()); fail("must fail"); }
			catch (Poco::RangeException&) {}
		}
	}

	template<typename TL, typename TS>
	void testLimitsUnsigned()
	{
		TL iMax = std::numeric_limits<TS>::max();
		Poco::Dynamic::Var da = iMax + 1;
		try { static_cast<void>(da.convert<TS>()); fail("must fail"); }
		catch (Poco::RangeException&) {}
	}
};


#endif // VarConversionTest_INCLUDED
