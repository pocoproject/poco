//
// MethodHandlerTest.h
//
// Library: RemotingNG
// Package: ORB
// Module:  MethodHandlerTest
//
// Definition of the MethodHandlerTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MethodHandlerTest_INCLUDED
#define MethodHandlerTest_INCLUDED


#include "Poco/RemotingNG/RemotingNG.h"
#include "CppUnit/TestCase.h"


class MethodHandlerTest: public CppUnit::TestCase
{
public:
	MethodHandlerTest() = delete;
	explicit MethodHandlerTest(const std::string& name);
	~MethodHandlerTest() override;

	void testReplyFaultKeepsPocoExceptionClass();
	void testReplyFaultConvertsStdException();
	void testReplyFaultConvertsUnknownException();
	void testReportAndReplyFaultKeepsPocoExceptionClass();
	void testReportAndReplyFaultConvertsStdException();
	void testReportAndReplyFaultConvertsUnknownException();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // MethodHandlerTest_INCLUDED
