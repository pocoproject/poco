//
// BSONTestSuite.h
//
// Definition of the BSONTestSuite class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSONTestSuite_INCLUDED
#define BSONTestSuite_INCLUDED


#include "CppUnit/TestSuite.h"


class BSONTestSuite
{
public:
	static CppUnit::Test* suite();
};


#endif // BSONTestSuite_INCLUDED
