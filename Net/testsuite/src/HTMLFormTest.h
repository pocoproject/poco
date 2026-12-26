//
// HTMLFormTest.h
//
// Definition of the HTMLFormTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTMLFormTest_INCLUDED
#define HTMLFormTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class HTMLFormTest: public CppUnit::TestCase
{
public:
	explicit HTMLFormTest(const std::string& name);
	~HTMLFormTest() override;

	void testWriteUrl();
	void testWriteMultipart();
	void testWriteMultipartEscaping();
	void testReadUrlGET();
	void testReadUrlGETMultiple();
	void testReadUrlGETAll();
	void testReadUrlPOST();
	void testReadUrlPUT();
	void testReadUrlBOM();
	void testReadMultipart();
	void testReadMultipartPartContentLength();
	void testReadMultipartEncodedFileName();
	void testSubmit1();
	void testSubmit2();
	void testSubmit3();
	void testSubmit4();
	void testSubmit5();
	void testFieldLimitUrl();
	void testFieldLimitMultipart();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // HTMLFormTest_INCLUDED
