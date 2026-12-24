//
// SimpleFileChannelTest.h
//
// Definition of the SimpleFileChannelTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SimpleFileChannelTest_INCLUDED
#define SimpleFileChannelTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class SimpleFileChannelTest: public CppUnit::TestCase
{
public:
	explicit SimpleFileChannelTest(const std::string& name);
	~SimpleFileChannelTest() override;

	void testRotate();
	void testRotateBySizeUnits();
	void testRotationOverflow();
	void testPathWhileSetPath();
	void testSizeWhileClosing();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void remove(const std::string& baseName);
	std::string filename() const;
};


#endif // SimpleFileChannelTest_INCLUDED
