//
// MailMessageTest.h
//
// Definition of the MailMessageTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MailMessageTest_INCLUDED
#define MailMessageTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class MailMessageTest: public CppUnit::TestCase
{
public:
	explicit MailMessageTest(const std::string& name);
	~MailMessageTest() override;

	void testWriteQP();
	void testWrite8Bit();
	void testWriteBase64();
	void testWriteManyRecipients();
	void testWriteMultiPart();
	void testReadWriteMultiPart();
	void testReadWriteMultiPartStore();
	void testPartStoreFilePermissions();
	void testReadDefaultTransferEncoding();
	void testReadQP();
	void testRead8Bit();
	void testReadMultiPart();
	void testReadMultiPartWithAttachmentNames();
	void testReadMultiPartPartParameters();
	void testReadMultiPartDefaultContentType();
	void testReadRecipients();
	void testReadRecipientsEncodedWords();
	void testReadWriteRecipientFieldsUnchanged();
	void testWriteOmitsBccFields();
	void testReadHeaderLineTooLong();
	void testReadAddRecipientEscapesRealName();
	void testReadAddRecipientRewritesFields();
	void testReadMultiPartDefaultTransferEncoding();
	void testReadMultiPartMixedCaseHeaders();
	void testReadMultiPartInvalidContentDisposition();
	void testReadMultiPartNoFinalBoundaryFromFile();
	void testEncodeWord();
	void testReadMultiPartEmptyBoundary();
	void testReadMultiPartWithContentLength();
	void testReadMultiPartWithZeroContentLength();
	void testReadMultiPartManyParts();
	void testReadMultiPartTooManyParts();
	void testReadMultiPartLarge();
	void testWriteFoldedField();
	void testValidateHeaders();
	void testReadMultiPartEncodedFileName();
	void testWriteRejectsControlCharacterInEncodedText();
	void testWriteEncodesGroupName();
	void testReadWriteEncodedFieldsUnchanged();
	void testWriteEncodesNonAsciiText();
	void testEncodeWordB();
	void testEncodeWordAuto();
	void testEncodeWordLength();
	void testWriteEncodesShorterWord();
	void testMove();
	void testWriteKeepsNonUTF8Text();
	void testReadRecipientsDomainLiteral();
	void testReadRecipientsMalformedDomainLiteral();
	void testWriteEncodesNameWithComment();
	void testWriteEncodesDomainLiteral();
	void testWriteEscapesPartParameters();
	void testWriteRealNameQuotedPair();
	void testReadRecipientsQuotedLocalPart();
	void testWriteKeepsQuotedLocalPart();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // MailMessageTest_INCLUDED
