//
// MD5EngineTest.h
//
// Definition of the MD5EngineTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MD5EngineTest_INCLUDED
#define MD5EngineTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class MD5EngineTest: public CppUnit::TestCase
{
public:
	explicit MD5EngineTest(const std::string& name);
	~MD5EngineTest() override;

	void testEmptyUpdate();
	void testMD5();
	void testLargeInput();
	void testConstantTimeEquals();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // MD5EngineTest_INCLUDED
