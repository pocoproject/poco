//
// FormDeserializerTest.h
//
// Definition of the FormDeserializerTest class.
//
// Copyright (c) 2010-2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FormDeserializerTest_INCLUDED
#define FormDeserializerTest_INCLUDED


#include "Poco/RemotingNG/REST/REST.h"
#include "CppUnit/TestCase.h"


class FormDeserializerTest: public CppUnit::TestCase
{
public:
	explicit FormDeserializerTest(const std::string& name);
	~FormDeserializerTest() override;

	void testGetRequest();
	void testPostRequest();
	void testPostRequestMultiPart();
	void testResponse();
	void testTypes();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // FormDeserializerTest_INCLUDED
