//
// EnvelopeTest.h
//
// Definition of the EnvelopeTest class, the tests of building, reading and
// writing JSON-RPC messages.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef EnvelopeTest_INCLUDED
#define EnvelopeTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class EnvelopeTest: public CppUnit::TestCase
{
public:
	EnvelopeTest() = delete;
	explicit EnvelopeTest(const std::string& name);
	~EnvelopeTest() override;

	void testRequestBuild();
	void testNotificationBuild();
	void testResultRoundTrip();
	void testErrorRoundTrip();
	void testErrorWithoutTrace();
	void testUnknownId();
	void testIdTypeFidelity();
	void testSerializeIsSingleLine();
	void testSerializeWellFormed();
	void testValidIds();
	void testIsResponseTo();
	void testReadMessage();
	void testReadMessageLimit();
	void testReadMessageNotAnObject();
	void testUnreadableMessage();
	void testValueLimit();
	void testParseMessage();
	void testWriteMessageFailure();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // EnvelopeTest_INCLUDED
