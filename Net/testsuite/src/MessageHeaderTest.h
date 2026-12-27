//
// MessageHeaderTest.h
//
// Definition of the MessageHeaderTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MessageHeaderTest_INCLUDED
#define MessageHeaderTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class MessageHeaderTest: public CppUnit::TestCase
{
public:
	explicit MessageHeaderTest(const std::string& name);
	~MessageHeaderTest() override;

	void testWrite();
	void testRead1();
	void testRead2();
	void testRead3();
	void testRead4();
	void testRead5();
	void testReadFolding1();
	void testReadFolding2();
	void testReadFolding3();
	void testReadFolding4();
	void testReadFolding5();
	void testReadInvalid1();
	void testReadInvalid2();
	void testSplitElements();
	void testSplitParameters();
	void testFieldLimit();
	void testNameLengthLimit();
	void testValueLengthLimit();
	void testLongValue();
	void testDecodeWord();
	void testDecodeWordNotEncoded();
	void testDecodeWordMalformed();
	void testDecodeWordAdjacent();
	void testDecodeRFC2047();
	void testDecodeWordLongValue();
	void testNoDecodeFramingHeaders();
	void testAutoDecode();
	void testStrictFieldName();
	void testStrictValueWhitespace();
	void testFieldLimitLinesWithoutColon();
	void testWriteInvalidFieldValue();
	void testWriteInvalidFieldName();
	void testWriteValidFields();
	void testReadDecodedControlCharacters();
	void testAutoDecodeCopy();
	void testStrictParsingCopy();
	void testAutoDecodeAddressFields();
	void testAutoDecodeDomainLiteral();
	void testAutoDecodeQuotedLocalPart();
	void testNoDecodeStructuredFields();
	void testWriteReceivedForm();
	void testEraseDropsReceivedForm();
	void testCopyKeepsLimits();
	void testMove();
	void testSplitParametersDecodesNames();
	void testSwapAndSecureClear();
	void testSecureEraseIterator();
	void testQuote();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // MessageHeaderTest_INCLUDED
