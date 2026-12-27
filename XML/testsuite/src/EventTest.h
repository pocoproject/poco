//
// EventTest.h
//
// Definition of the EventTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef EventTest_INCLUDED
#define EventTest_INCLUDED


#include "Poco/XML/XML.h"
#include "CppUnit/TestCase.h"


class EventTest: public CppUnit::TestCase
{
public:
	explicit EventTest(const std::string& name);
	~EventTest() override;

	void testInsert();
	void testInsertSubtree();
	void testRemove();
	void testRemoveSubtree();
	void testCharacterData();
	void testCancel();
	void testAttributes();
	void testAddRemoveInEvent();
	void testSuspended();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // EventTest_INCLUDED
