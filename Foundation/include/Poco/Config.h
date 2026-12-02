//
// Config.h
//
// Library: Foundation
// Package: Core
// Module:  Foundation
//
// Feature configuration for the POCO libraries.
//
// Copyright (c) 2006-2016, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Config_INCLUDED
#define Foundation_Config_INCLUDED


// Define to disable implicit linking
// #define POCO_NO_AUTOMATIC_LIBS


// Define to disable automatic initialization
// Defining this will disable ALL automatic
// initialization framework-wide (e.g. Net
// on Windows, all Data back-ends, etc).
//
// #define POCO_NO_AUTOMATIC_LIB_INIT


// Define to disable FPEnvironment support
// #define POCO_NO_FPENVIRONMENT


// Define if std::wstring is not available
// #define POCO_NO_WSTRING


// Define to disable shared memory
// #define POCO_NO_SHAREDMEMORY


// Define if no <locale> header is available
// #define POCO_NO_LOCALE


// Define to desired default thread stack size
// Zero means OS default
#ifndef POCO_THREAD_STACK_SIZE
	#define POCO_THREAD_STACK_SIZE 0
#endif

// Defined to desired max thread name length
#ifndef POCO_MAX_THREAD_NAME_LEN
#define POCO_MAX_THREAD_NAME_LEN 15
#endif


// Define to override system-provided
// minimum thread priority value on POSIX
// platforms (returned by Poco::Thread::getMinOSPriority()).
// #define POCO_THREAD_PRIORITY_MIN 0


// Define to override system-provided
// maximum thread priority value on POSIX
// platforms (returned by Poco::Thread::getMaxOSPriority()).
// #define POCO_THREAD_PRIORITY_MAX 31


// Define to disable small object optimization. If not
// defined, Any and Dynamic::Var (and similar optimization
// candidates) will be auto-allocated on the stack in
// cases when value holder fits into POCO_SMALL_OBJECT_SIZE
// (see below).
//
// #define POCO_NO_SOO


// Small object size in bytes. When assigned to Any or Var,
// a value holder that fits into this size, needs no stronger
// alignment than std::max_align_t and can be moved without an
// exception is stored locally; any other value holder is
// stored on the heap.
#if !defined(POCO_SMALL_OBJECT_SIZE)
	#define POCO_SMALL_OBJECT_SIZE 64
#endif


// Define to disable compilation of DirectoryWatcher
// on platforms with no inotify.
// #define POCO_NO_INOTIFY

// Define to force the use of PollingDirectoryWatcher
// #define POCO_DW_FORCE_POLLING


// Define to get the complete <windows.h>. If not
// defined, Poco/UnWindows.h defines WIN32_LEAN_AND_MEAN
// before it includes <windows.h>. The complete
// <windows.h> includes <winsock.h>, which conflicts with
// the <winsock2.h> of POCO Net, so code that uses POCO Net
// must define NOMINMAX and include <winsock2.h> before
// any POCO header.
// #define POCO_BLOATED_WIN32


// Define to keep Poco/UnWindows.h from including
// <windows.h>. This is for tools that only preprocess
// the header files, such as PocoDoc. Code compiled with
// it must define NOMINMAX and WIN32_LEAN_AND_MEAN and
// include <windows.h> before any POCO header.
// #define POCO_NO_WINDOWS_H


// Following are options to remove certain features
// to reduce library/executable size for smaller
// embedded platforms. By enabling these options,
// the size of a statically executable can be
// reduced by a few 100 Kbytes.


// No automatic registration of FileChannel in
// LoggingFactory - avoids FileChannel and friends
// being linked to executable.
// #define POCO_NO_FILECHANNEL


// No automatic registration of SplitterChannel in
// LoggingFactory - avoids SplitterChannel being
// linked to executable.
// #define POCO_NO_SPLITTERCHANNEL


// No automatic registration of SyslogChannel in
// LoggingFactory - avoids SyslogChannel being
// linked to executable on Unix/Linux systems.
// #define POCO_NO_SYSLOGCHANNEL


// Define to enable MSVC secure warnings
// #define POCO_MSVC_SECURE_WARNINGS


// No support for INI file configurations in
// Poco::Util::Application.
// #define POCO_UTIL_NO_INIFILECONFIGURATION


// No support for JSON configuration in
// Poco::Util::Application. Avoids linking of JSON
// library and saves a few 100 Kbytes.
// #define POCO_UTIL_NO_JSONCONFIGURATION


// No support for XML configuration in
// Poco::Util::Application. Avoids linking of XML
// library and saves a few 100 Kbytes.
// #define POCO_UTIL_NO_XMLCONFIGURATION


// No IPv6 support
// Define to disable IPv6
// #define POCO_NET_NO_IPv6


// No UNIX socket support
// Define to disable unix sockets
// UNIX local sockets are default-enabled on
// all UNIX systems, on Windows if available
// See Net/SocketDefs.h
// See https://devblogs.microsoft.com/commandline/af_unix-comes-to-windows/
// #define POCO_NET_NO_UNIX_SOCKET


// Define to nonzero to enable move semantics
// on classes where it introduces a new state.
// For explanation, see:
// https://github.com/pocoproject/poco/wiki/Move-Semantics-in-POCO
#ifndef POCO_NEW_STATE_ON_MOVE
// #define POCO_NEW_STATE_ON_MOVE 1
#endif


// Enable the poco_debug_* and poco_trace_* macros
// even if the _DEBUG variable is not set.
// This allows the use of these macros in a release version.
// #define POCO_LOG_DEBUG


// Define to prevent changing the suffix for shared libraries
// to "d.so", "d.dll", etc. for _DEBUG builds in Poco::SharedLibrary.
// #define POCO_NO_SHARED_LIBRARY_DEBUG_SUFFIX

// Enable usage of Poco::Mutex and Poco::FastMutex
// as wrappers for std::recursive_mutex and std::mutex
#ifndef POCO_ENABLE_STD_MUTEX
//	#define POCO_ENABLE_STD_MUTEX
#endif

#ifndef POCO_HAVE_SENDFILE
//	#define POCO_HAVE_SENDFILE
#endif

// MSVC sets __cplusplus to the standard only with /Zc:__cplusplus, _MSVC_LANG always.
#if defined(_MSVC_LANG)
	#define POCO_CPLUSPLUS _MSVC_LANG
#else
	#define POCO_CPLUSPLUS __cplusplus
#endif
#if POCO_CPLUSPLUS < 202002L
	#error "POCO requires C++20 or later. Compile with -std=c++20 (GCC, Clang) or /std:c++20 (Visual C++)."
#endif

// C++20 is the minimum, so the first two are always 1; kept for code that also builds with POCO 1.x.
#define POCO_HAVE_CPP17_COMPILER 1
#define POCO_HAVE_CPP20_COMPILER 1
#define POCO_HAVE_CPP23_COMPILER (POCO_CPLUSPLUS >= 202302L)

#include <version>
#if defined(__cpp_lib_jthread)
	#define POCO_HAVE_JTHREAD true
#else
	#define POCO_HAVE_JTHREAD false
#endif
#if defined(__cpp_lib_atomic_shared_ptr) && __cpp_lib_atomic_shared_ptr >= 201711L
	#define POCO_HAVE_ATOMIC_SHARED_PTR true
#else
	#define POCO_HAVE_ATOMIC_SHARED_PTR false
#endif

// Float std::to_chars/from_chars support detection.
// - GCC (libstdc++): full support
// - MSVC: full support
// - Apple Clang: requires macOS 26.0+ deployment target (availability annotations)
// - Non-Apple libc++ (Android NDK, FreeBSD, Emscripten): requires libc++ 20+
//   (LLVM 20); libc++ 17-19 have float from_chars overloads explicitly deleted.
//   On macOS, even non-Apple LLVM (Homebrew) uses system libc++ headers with
//   Apple availability annotations, so __APPLE__ must also be excluded here.
#if defined(__APPLE__)
#include <AvailabilityMacros.h>
#endif
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 202306L
	#define POCO_HAS_FLOAT_CHARCONV 1
#elif defined(_MSC_VER)
	#define POCO_HAS_FLOAT_CHARCONV 1
#elif defined(__GNUC__) && !defined(__clang__)
	#define POCO_HAS_FLOAT_CHARCONV 1
#elif defined(__APPLE__) && defined(MAC_OS_X_VERSION_MIN_REQUIRED) && MAC_OS_X_VERSION_MIN_REQUIRED >= 260000
	#define POCO_HAS_FLOAT_CHARCONV 1
#elif defined(_LIBCPP_VERSION) && _LIBCPP_VERSION >= 200000 && !defined(__APPLE__)
	#define POCO_HAS_FLOAT_CHARCONV 1
#endif

// libc++ converts a long double through double, which loses digits and makes
// a long double outside the range of double infinite.
#if defined(POCO_HAS_FLOAT_CHARCONV) && !defined(_LIBCPP_VERSION)
	#define POCO_HAVE_LONG_DOUBLE_CHARCONV 1
#endif

// Option to silence deprecation warnings.
#ifndef POCO_SILENCE_DEPRECATED
	#define POCO_DEPRECATED(reason) [[deprecated(reason)]]
#else
	#define POCO_DEPRECATED(reason)
#endif

// [[nodiscard]] on constructors (C++20, P1771). Used to flag discarded
// temporaries of RAII types (scoped locks, transactions etc.).
// Note that [[nodiscard]] cannot be applied to the class itself when the
// class also carries an export/visibility attribute (eg. Foundation_API),
// because GCC does not allow standard and GNU attributes to be mixed in a
// class head; annotate the constructors with POCO_NODISCARD_CTOR instead.
#define POCO_NODISCARD_CTOR [[nodiscard]]

// Uncomment to explicitly disable SQLParser
// #define POCO_DATA_NO_SQL_PARSER

// Uncomment to enable stack trace autogeneration in Exception
//#define POCO_ENABLE_TRACE 1

// Enable FastLogger (Quill-based high-performance logger) by default.
// FastLogger provides ~9ns logging latency using the Quill library.
// Uncomment to disable FastLogger:
// #define POCO_NO_FASTLOGGER
#if !defined(POCO_NO_FASTLOGGER) && !defined(POCO_ENABLE_FASTLOGGER)
	#define POCO_ENABLE_FASTLOGGER
#endif

#if defined(__cpp_lib_atomic_wait)
	#if defined(__APPLE__) && __has_include(<Availability.h>)
		#include <Availability.h>
		#if __MAC_OS_X_VERSION_MIN_REQUIRED >= 110000
			#define POCO_HAVE_ATOMIC_WAIT 1
		#endif
	#else
		// Standard feature test macro (C++20)
		#define POCO_HAVE_ATOMIC_WAIT 1
	#endif
#endif

#endif // Foundation_Config_INCLUDED
