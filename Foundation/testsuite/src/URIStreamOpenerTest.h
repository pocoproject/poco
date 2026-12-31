//
// URIStreamOpenerTest.h
//
// Definition of the URIStreamOpenerTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef URIStreamOpenerTest_INCLUDED
#define URIStreamOpenerTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class URIStreamOpenerTest: public CppUnit::TestCase
{
public:
	explicit URIStreamOpenerTest(const std::string& name);
	~URIStreamOpenerTest() override;

	void testStreamOpenerFile();
	void testStreamOpenerRelative();
	void testStreamOpenerURI();
	void testStreamOpenerURIResolve();
	void testStreamOpenerPath();
	void testStreamOpenerPathResolve();
	void testRegisterUnregister();
	void testRedirectToFileSchemeRejected();
	void testRedirectToWebSchemeAllowed();
	void testMessagesWithoutUserInfo();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // URIStreamOpenerTest_INCLUDED
