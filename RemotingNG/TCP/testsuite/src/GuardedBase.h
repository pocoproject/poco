//
// GuardedBase.h
//
// Definition of the GuardedBase class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef GuardedBase_INCLUDED
#define GuardedBase_INCLUDED


#include "Poco/BasicEvent.h"
#include <string>


//@ remote
//@ authenticated
class GuardedBase
	/// A service base class whose methods and events need an authenticated client.
{
public:
	GuardedBase();
	virtual ~GuardedBase();

	int baseInt(int i);
		/// Returns i.

	//@ oneway
	void fireBaseEvent(const std::string& arg);
		/// Fires baseEvent with the given argument.

	//@ oneway
	Poco::BasicEvent<std::string> baseEvent;
};


#endif // GuardedBase_INCLUDED
