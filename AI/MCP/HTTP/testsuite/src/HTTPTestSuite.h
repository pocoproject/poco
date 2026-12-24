//
// HTTPTestSuite.h
//
// Definition of the HTTPTestSuite class, the test suite of the AIMCPHTTP
// library.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPTestSuite_INCLUDED
#define HTTPTestSuite_INCLUDED


#include "CppUnit/TestSuite.h"


class HTTPTestSuite
{
public:
	static CppUnit::Test* suite();
};


#endif // HTTPTestSuite_INCLUDED
