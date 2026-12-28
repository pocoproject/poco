//
// Net.h
//
// Library: Net
// Package: NetCore
// Module:  Net
//
// Basic definitions for the Poco Net library.
// This file must be the first file included by every other Net
// header file.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_Net_INCLUDED
#define Net_Net_INCLUDED


#include "Poco/Foundation.h"


//
// Net_EXPORTS is defined only while this library is compiled (see POCO_API_EXPORT in Poco/Foundation.h).
//
#if defined(Net_EXPORTS)
	#define Net_API POCO_API_EXPORT
#else
	#define Net_API POCO_API_IMPORT
#endif


//
// Automatically link Net library.
//
#if defined(_MSC_VER)
	#if !defined(POCO_NO_AUTOMATIC_LIBS) && !defined(Net_EXPORTS)
		#pragma comment(lib, "PocoNet" POCO_LIB_SUFFIX)
	#endif
#endif


// Default to enabled local socket support if not explicitly disabled
#if !defined(POCO_NET_NO_UNIX_SOCKET) && !defined (POCO_HAVE_UNIX_SOCKET)
	#define POCO_HAVE_UNIX_SOCKET
#elif defined(POCO_NET_NO_UNIX_SOCKET) && defined (POCO_HAVE_UNIX_SOCKET)
	#undef POCO_HAVE_UNIX_SOCKET
#endif // POCO_NET_NO_UNIX_SOCKET, POCO_HAVE_UNIX_SOCKET


namespace Poco::Net {


void Net_API initializeNetwork();
	/// Initialize the network subsystem.
	/// (Windows only, no-op elsewhere)
	///
	/// The library calls it at the first use of a function that needs
	/// Winsock, unless it is built with POCO_NO_AUTOMATIC_LIB_INIT.
	/// Code that calls Winsock functions itself must not rely on that.


void Net_API uninitializeNetwork();
	/// Uninitialize the network subsystem.
	/// (Windows only, no-op elsewhere)


std::string Net_API htmlize(const std::string& str);
	/// Returns a copy of str with the reserved HTML characters
	/// (<, >, ", ', &) replaced by their character entities, so that
	/// the result is safe in element content and in an attribute value
	/// enclosed in either kind of quote.


} // namespace Poco::Net


//
// Define POCO_NET_HAS_INTERFACE for platforms that have network interface detection implemented.
//
#if defined(POCO_OS_FAMILY_WINDOWS) || (POCO_OS == POCO_OS_LINUX) || (POCO_OS == POCO_OS_ANDROID) || defined(POCO_OS_FAMILY_BSD) || (POCO_OS == POCO_OS_SOLARIS) || (POCO_OS == POCO_OS_QNX)
	#define POCO_NET_HAS_INTERFACE
#endif


//
// Emscripten uses poll(): it has no eventfd(), which PollSet needs with epoll.
//
#if ((POCO_OS == POCO_OS_LINUX) && !defined(POCO_EMSCRIPTEN)) || (POCO_OS == POCO_OS_WINDOWS_NT) || (POCO_OS == POCO_OS_ANDROID)
	#define POCO_HAVE_FD_EPOLL 1
#endif


#if defined(POCO_OS_FAMILY_BSD) || defined(POCO_EMSCRIPTEN)
	#ifndef POCO_HAVE_FD_POLL
		#define POCO_HAVE_FD_POLL 1
	#endif
#endif


//
// PollSet uses kqueue on macOS and FreeBSD, and poll() there if POCO_NO_FD_KQUEUE is defined.
// NetBSD and OpenBSD have EVFILT_USER, which kqueue needs, only in recent versions. poll() stays
// in use for Socket::select() and SocketImpl::poll().
//
#if ((POCO_OS == POCO_OS_MAC_OS_X) || (POCO_OS == POCO_OS_FREE_BSD)) && !defined(POCO_NO_FD_KQUEUE)
	#define POCO_HAVE_FD_KQUEUE 1
#endif


#endif // Net_Net_INCLUDED
