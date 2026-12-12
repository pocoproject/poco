//
// TestRawSocket.h
//
// Definition of the TestRawSocket class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TestRawSocket_INCLUDED
#define TestRawSocket_INCLUDED


#include "Poco/Net/RawSocket.h"


class TestRawSocket: public Poco::Net::RawSocket
	/// Creates a RawSocket without a descriptor, which needs no privileges.
{
public:
	TestRawSocket();
	~TestRawSocket() override = default;
};


#endif // TestRawSocket_INCLUDED
