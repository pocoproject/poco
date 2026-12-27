//
// DialogSocketTest.h
//
// Definition of the DialogSocketTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DialogSocketTest_INCLUDED
#define DialogSocketTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


class DialogSocketTest: public CppUnit::TestCase
{
public:
	explicit DialogSocketTest(const std::string& name);
	~DialogSocketTest() override;

	void testDialogSocket();
	void testReceiveStatusMessageAtEndOfConnection();
	void testSendMessageRejectsCRLF();
	void testSwap();
	void testMoveFromSocket();
	void testMovedFromThrows();
	void testMoveKeepsUnreadBytes();
	void testBaseMovedOut();
	void testMoveAssignment();
	void testSelfAssignment();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // DialogSocketTest_INCLUDED
