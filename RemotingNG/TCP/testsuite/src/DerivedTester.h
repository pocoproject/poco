//
// DerivedTester.h
//
// Definition of the DerivedTester class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DerivedTester_INCLUDED
#define DerivedTester_INCLUDED


#include "GuardedBase.h"


//@ remote
class DerivedTester: public GuardedBase
	/// A service without attributes of its own that inherits the methods
	/// and events of GuardedBase and their requirement of an authenticated client.
{
public:
	DerivedTester();
	~DerivedTester() override;

	int testInt1(int i);
		/// Returns i.
};


#endif // DerivedTester_INCLUDED
