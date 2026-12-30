//
// PDFTest.h
//
// Definition of the PDFTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef PDFTest_INCLUDED
#define PDFTest_INCLUDED


#include "Poco/PDF/PDF.h"
#include "CppUnit/TestCase.h"


class PDFTest: public CppUnit::TestCase
{
public:
	explicit PDFTest(const std::string& name);
	~PDFTest() override;

	void testDocument();
	void testInsertPage();
	void testPage();
	void testImage();
	void testFont();
	void testEncoding();
	void testNoCurrentEncoder();
	void testOutline();
	void testDestination();
	void testAnnotation();
	void testHandle();
	void testAttributedString();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // PDFTest_INCLUDED
