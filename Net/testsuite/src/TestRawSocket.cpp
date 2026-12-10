//
// TestRawSocket.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TestRawSocket.h"
#include "Poco/Net/RawSocketImpl.h"
#include "Poco/Net/SocketDefs.h"


TestRawSocket::TestRawSocket():
	Poco::Net::RawSocket(new Poco::Net::RawSocketImpl(POCO_INVALID_SOCKET))
{
}
