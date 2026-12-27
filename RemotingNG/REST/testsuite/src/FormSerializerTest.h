//
// FormSerializerTest.h
//
// Definition of the FormSerializerTest class.
//
// Copyright (c) 2010-2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FormSerializerTest_INCLUDED
#define FormSerializerTest_INCLUDED


#include "Poco/RemotingNG/REST/REST.h"
#include "CppUnit/TestCase.h"


class FormSerializerTest: public CppUnit::TestCase
{
public:
	explicit FormSerializerTest(const std::string& name);
	~FormSerializerTest() override;

	void testGetRequest();
	void testPostRequest();
	void testPostMultipartRequest();
	void testPostMultipartCharVectorRequest();
	void testPostMultipartCharVectorRequestWithContentType();
	void testResponse();
	void testTypes();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // FormSerializerTest_INCLUDED
