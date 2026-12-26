//
// InputRequiredTest.h
//
// Definition of the InputRequiredTest class, the tests of handlers that ask
// the client for input, and of the RequestStateSigner.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef InputRequiredTest_INCLUDED
#define InputRequiredTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class InputRequiredTest: public CppUnit::TestCase
{
public:
	InputRequiredTest() = delete;
	explicit InputRequiredTest(const std::string& name);
	~InputRequiredTest() override;

	void testInputRequests();
	void testInputRequestsRefused();
	void testInputRequestsCopy();
	void testInputRequestsMoved();
	void testMissingCapabilities();
	void testInputResponse();
	void testToolAsksForInput();
	void testStateWithoutRequests();
	void testNeitherRequestsNorState();
	void testUndeclaredCapabilityRefused();
	void testInvalidInputRefused();
	void testPromptAndResourceAskForInput();
	void testOtherMethodsDoNotAsk();
	void testRequestStateSigner();
	void testRequestStateRefused();
	void testRequestStateLifetime();
	void testSignerKeyTooShort();
	void testStatePresentedAgain();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // InputRequiredTest_INCLUDED
