//
// JoinGuard.h
//
// Definition of the JoinGuard class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef JoinGuard_INCLUDED
#define JoinGuard_INCLUDED


#include "Poco/Thread.h"
#include "Poco/Bugcheck.h"


class JoinGuard
	/// Joins a thread when the test leaves its scope.
{
public:
	POCO_NODISCARD_CTOR explicit JoinGuard(Poco::Thread& thread);
	~JoinGuard();

	JoinGuard() = delete;
	JoinGuard(const JoinGuard&) = delete;
	JoinGuard(JoinGuard&&) = delete;
	JoinGuard& operator = (const JoinGuard&) = delete;
	JoinGuard& operator = (JoinGuard&&) = delete;

private:
	Poco::Thread& _thread;
};


//
// inlines
//
inline JoinGuard::JoinGuard(Poco::Thread& thread):
	_thread(thread)
{
}


inline JoinGuard::~JoinGuard()
{
	try
	{
		_thread.join();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


#endif // JoinGuard_INCLUDED
