//
// Platform_POSIX.h
//
// Library: Foundation
// Package: Core
// Module:  Platform
//
// Platform and architecture identification macros
// and platform-specific definitions for various POSIX platforms
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Platform_POSIX_INCLUDED
#define Foundation_Platform_POSIX_INCLUDED


//
// No syslog.h on QNX/BB10
//
#if defined(__QNXNTO__) && !defined(POCO_NO_SYSLOGCHANNEL)
	#define POCO_NO_SYSLOGCHANNEL
#endif


#endif // Foundation_Platform_POSIX_INCLUDED
