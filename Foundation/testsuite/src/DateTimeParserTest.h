//
// DateTimeParserTest.h
//
// Definition of the DateTimeParserTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DateTimeParserTest_INCLUDED
#define DateTimeParserTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class DateTimeParserTest: public CppUnit::TestCase
{
public:
	explicit DateTimeParserTest(const std::string& name);
	~DateTimeParserTest() override;

	void testISO8601();
	void testISO8601Frac();
	void testRFC822();
	void testRFC1123();
	void testHTTP();
	void testRFC850();
	void testRFC1036();
	void testASCTIME();
	void testSORTABLE();
	void testCustom();
	void testISO8601FracSeconds();
	void testFractionalSpecifiers();
	void testGuess();
	void testCleanup();
	void testParseMonth();
	void testParseDayOfWeek();
	void testFailedParse();
	void testFailedParseWithoutFormat();
	void testParseComponents();
	void testISO8601Separators();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void testBad(const std::string& fmt, const std::string& dateStr, int tzd);
};


#endif // DateTimeParserTest_INCLUDED
