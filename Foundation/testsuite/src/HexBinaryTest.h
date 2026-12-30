//
// HexBinaryTest.h
//
// Definition of the HexBinaryTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HexBinaryTest_INCLUDED
#define HexBinaryTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class HexBinaryTest: public CppUnit::TestCase
{
public:
	explicit HexBinaryTest(const std::string& name);
	~HexBinaryTest() override;

	void testEncoder();
	void testDecoder();
	void testEncodeDecode();
	void testDecoderMalformed();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // HexBinaryTest_INCLUDED
