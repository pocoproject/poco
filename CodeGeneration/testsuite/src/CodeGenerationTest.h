//
// CodeGenerationTest.h
//
// Definition of the CodeGenerationTest class.
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef CodeGenerationTest_INCLUDED
#define CodeGenerationTest_INCLUDED


#ifndef CppUnit_TestCase_INCLUDED
#include "CppUnit/TestCase.h"
#endif


class CodeGenerationTest: public CppUnit::TestCase
{
public:
	CodeGenerationTest(const std::string& name);
	~CodeGenerationTest() override;

	void testGenerateClass();
	void testPointerMemberInitializer();
	void testOverrideMember();
	void testDefaultedDestructor();
	void testFinalClass();
	void testExplicitConstructor();
	void testNestedNameSpace();
	void testAttributeList();
	void testUnnamedParameter();
	void testPlainDefaultValue();
	void testInlineConstructorInitializer();
	void testStdHeader();
	void testCreateInclude();
	void testIncludeOfUnknownParentClass();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // CodeGenerationTest_INCLUDED
