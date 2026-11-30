//
// LocalEventTester.cpp
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  LocalEventTester
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "LocalEventTester.h"


LocalEventTester::LocalEventTester() = default;


LocalEventTester::~LocalEventTester() = default;


int LocalEventTester::echo(int i)
{
	return i;
}


LocalEventBase::LocalEventBase() = default;


LocalEventBase::~LocalEventBase() = default;


DerivedLocalEventTester::DerivedLocalEventTester() = default;


DerivedLocalEventTester::~DerivedLocalEventTester() = default;


int DerivedLocalEventTester::echo(int i)
{
	return i;
}
