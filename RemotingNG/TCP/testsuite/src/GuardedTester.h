//
// GuardedTester.h
//
// Definition of the GuardedTester class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef GuardedTester_INCLUDED
#define GuardedTester_INCLUDED


#include "Poco/BasicEvent.h"
#include <string>


//@ remote
//@ permission="perm1"
class GuardedTester
	/// A service whose methods and events need the permission "perm1".
{
public:
	GuardedTester();
	~GuardedTester();

	int testInt1(int i);
		/// Returns i.

	//@ oneway
	void fireTestOneWayEvent(const std::string& arg);
		/// Fires testOneWayEvent with the given argument.

	//@ oneway
	Poco::BasicEvent<std::string> testOneWayEvent;
};


#endif // GuardedTester_INCLUDED
