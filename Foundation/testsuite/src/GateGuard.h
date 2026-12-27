//
// GateGuard.h
//
// Definition of the GateGuard class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef GateGuard_INCLUDED
#define GateGuard_INCLUDED


#include "Poco/Event.h"
#include "Poco/Bugcheck.h"


class GateGuard
	/// Sets an event when the test leaves its scope.
{
public:
	POCO_NODISCARD_CTOR explicit GateGuard(Poco::Event& gate);
	~GateGuard();

	GateGuard() = delete;
	GateGuard(const GateGuard&) = delete;
	GateGuard(GateGuard&&) = delete;
	GateGuard& operator = (const GateGuard&) = delete;
	GateGuard& operator = (GateGuard&&) = delete;

private:
	Poco::Event& _gate;
};


//
// inlines
//
inline GateGuard::GateGuard(Poco::Event& gate):
	_gate(gate)
{
}


inline GateGuard::~GateGuard()
{
	try
	{
		_gate.set();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


#endif // GateGuard_INCLUDED
