//
// FileStreamRWLockTest.h
//
// Definition of the FileStreamRWLockTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef FileStreamRWLockTest_INCLUDED
#define FileStreamRWLockTest_INCLUDED


#include "Poco/Foundation.h"
#include "CppUnit/TestCase.h"


class FileStreamRWLockTest: public CppUnit::TestCase
{
public:
	explicit FileStreamRWLockTest(const std::string& name);
	~FileStreamRWLockTest() override;

	void testFSLock();
	void testFSTryLock();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif // FileStreamRWLockTest_INCLUDED
