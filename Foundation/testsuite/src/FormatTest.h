//
// FormatTest.h
//
// Definition of the FormatTest class.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FormatTest_INCLUDED
#define FormatTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class FormatTest: public CppUnit::TestCase
{
public:
	explicit FormatTest(const std::string& name);
	~FormatTest() override;

	void testChar();
	void testInt();
	void testBool();
	void testAnyInt();
	void testFloatFix();
	void testFloatSci();
	void testString();
	void testStringView();
	void testShortestRepr();
	void testMultiple();
	void testIndex();
	void testAny();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // FormatTest_INCLUDED
