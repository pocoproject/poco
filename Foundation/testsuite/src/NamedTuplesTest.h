//
// NamedTuplesTest.h
//
// Definition of the NamedTuplesTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef NamedTuplesTest_INCLUDED
#define NamedTuplesTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class NamedTuplesTest: public CppUnit::TestCase
{
public:
	explicit NamedTuplesTest(const std::string& name);
	~NamedTuplesTest() override;

	void testNamedTuple1();
	void testNamedTuple2();
	void testNamedTuple3();
	void testNamedTuple4();
	void testNamedTuple5();
	void testNamedTuple6();
	void testNamedTuple7();
	void testNamedTuple8();
	void testNamedTuple9();
	void testNamedTuple10();
	void testNamedTuple11();
	void testNamedTuple12();
	void testNamedTuple13();
	void testNamedTuple14();
	void testNamedTuple15();
	void testNamedTuple16();
	void testNamedTuple17();
	void testNamedTuple18();
	void testNamedTuple19();
	void testNamedTuple20();
	void testNamedTuple21();
	void testNamedTuple22();
	void testNamedTuple23();
	void testNamedTuple24();
	void testNamedTuple25();
	void testNamedTuple26();
	void testNamedTuple27();
	void testNamedTuple28();
	void testNamedTuple29();
	void testNamedTuple30();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // NamedTuplesTest_INCLUDED
