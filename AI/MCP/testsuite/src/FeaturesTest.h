//
// FeaturesTest.h
//
// Definition of the FeaturesTest class, the tests of resources, resource
// templates, prompts and completion.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FeaturesTest_INCLUDED
#define FeaturesTest_INCLUDED


#include "CppUnit/TestCase.h"
#include <string>


class FeaturesTest: public CppUnit::TestCase
{
public:
	FeaturesTest() = delete;
	explicit FeaturesTest(const std::string& name);
	~FeaturesTest() override;

	void testResourcesList();
	void testResourceReadText();
	void testResourceReadBlob();
	void testResourceNotFound();
	void testHandlerExceptions();
	void testErrorOfAnotherServer();
	void testExceptionTextInLog();
	void testResourceTemplatesEmpty();
	void testResourceTemplateMatch();
	void testTemplateMatchValues();
	void testResourceTemplateInvalid();
	void testResourceTemplates();
	void testTemplatesChangedWhileReading();
	void testTemplateReaderIsCopied();
	void testCompletion();
	void testCompletionErrors();
	void testPromptsList();
	void testPromptGet();
	void testPromptArgumentErrors();
	void testCursorRefused();
	void testRegistrationRefused();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // FeaturesTest_INCLUDED
