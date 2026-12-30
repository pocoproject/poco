//
// NodeAppenderTest.h
//
// Definition of the NodeAppenderTest class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef NodeAppenderTest_INCLUDED
#define NodeAppenderTest_INCLUDED


#include "Poco/XML/XML.h"
#include "CppUnit/TestCase.h"


class NodeAppenderTest: public CppUnit::TestCase
{
public:
	explicit NodeAppenderTest(const std::string& name);
	~NodeAppenderTest() override;

	void testAppendNode();
	void testAppendNodeList();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // NodeAppenderTest_INCLUDED
