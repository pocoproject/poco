//
// LocalEventTester.h
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  LocalEventTester
//
// Definition of the LocalEventTester, LocalEventBase and DerivedLocalEventTester classes.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef LocalEventTester_INCLUDED
#define LocalEventTester_INCLUDED


#include "Poco/BasicEvent.h"
#include <string>


//@ remote
class LocalEventTester
	/// A service whose only event is not remote.
{
public:
	LocalEventTester();
	~LocalEventTester();

	int echo(int i);
		/// Returns i.

	//@ remote=false
	Poco::BasicEvent<int> localEvent;
};


class LocalEventBase
	/// A base class without remote attributes that has an event.
{
public:
	LocalEventBase();
	virtual ~LocalEventBase();

	Poco::BasicEvent<int> baseEvent;
};


//@ remote
class DerivedLocalEventTester: public LocalEventBase
	/// A service with a remote event of its own, derived from a class
	/// that is not remote and has an event.
{
public:
	DerivedLocalEventTester();
	~DerivedLocalEventTester() override;

	int echo(int i);
		/// Returns i.

	Poco::BasicEvent<std::string> derivedEvent;
};


#endif // LocalEventTester_INCLUDED
