//
// HeaderSerializerTest.h
//
// Definition of the HeaderSerializerTest class.
//
// Copyright (c) 2010-2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HeaderSerializerTest_INCLUDED
#define HeaderSerializerTest_INCLUDED


#include "Poco/RemotingNG/REST/REST.h"
#include "CppUnit/TestCase.h"


class HeaderSerializerTest: public CppUnit::TestCase
{
public:
	explicit HeaderSerializerTest(const std::string& name);
	~HeaderSerializerTest() override;

	void testParams();
	void testTypes();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // HeaderSerializerTest_INCLUDED
