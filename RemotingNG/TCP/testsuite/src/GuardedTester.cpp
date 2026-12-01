//
// GuardedTester.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "GuardedTester.h"


GuardedTester::GuardedTester() = default;


GuardedTester::~GuardedTester() = default;


int GuardedTester::testInt1(int i)
{
	return i;
}


void GuardedTester::fireTestOneWayEvent(const std::string& arg)
{
	std::string mutableArg(arg);
	testOneWayEvent(this, mutableArg);
}
