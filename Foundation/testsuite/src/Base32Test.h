//
// Base32Test.h
//
// Definition of the Base32Test class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Base32Test_INCLUDED
#define Base32Test_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class Base32Test: public CppUnit::TestCase
{
public:
	explicit Base32Test(const std::string& name);
	~Base32Test() override;

	void testEncoder();
	void testEncoderHex();
	void testEncoderCrockford();
	void testDecoder();
	void testDecoderHex();
	void testDecoderCrockford();
	void testEncodeDecode();
	void testEncodeDecodeHex();
	void testEncodeDecodeCrockford();
	void testDecoderMalformed();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // Base32Test_INCLUDED
