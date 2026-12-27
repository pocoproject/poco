//
// ParserWriterTest.h
//
// Definition of the ParserWriterTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ParserWriterTest_INCLUDED
#define ParserWriterTest_INCLUDED


#include "Poco/XML/XML.h"
#include "CppUnit/TestCase.h"


class ParserWriterTest: public CppUnit::TestCase
{
public:
	explicit ParserWriterTest(const std::string& name);
	~ParserWriterTest() override;

	void testParseWriteXHTML();
	void testParseWriteXHTML2();
	void testParseWriteSimple();
	void testParseWriteCDATATerminator();
	void testWriteCommentPITerminator();
	void testMaxElementDepth();
	void testWriteParseTextCR();
	void testExternalEntityAttributeSpecified();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	static const std::string XHTML;
	static const std::string XHTML2;
};


#endif // ParserWriterTest_INCLUDED
