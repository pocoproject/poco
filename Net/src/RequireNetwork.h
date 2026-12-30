//
// RequireNetwork.h
//
// Library: Net
// Package: NetCore
// Module:  RequireNetwork
//
// Declaration of the requireNetwork() function.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_RequireNetwork_INCLUDED
#define Net_RequireNetwork_INCLUDED


namespace Poco::Net {


void requireNetwork();
	/// Calls initializeNetwork() once per process (Windows only, no-op
	/// elsewhere and with POCO_NO_AUTOMATIC_LIB_INIT). Not done when the
	/// library is loaded, because WSAStartup() can deadlock under the loader
	/// lock, and not undone at exit for the same reason.


} // namespace Poco::Net


#endif // Net_RequireNetwork_INCLUDED
