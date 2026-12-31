cmake_minimum_required(VERSION 3.26.0)

# Minimum macOS version.
# Must be set before the project.
set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "macOS minimum supported target")

# Compiler selection (must be processed before project())
# Provides POCO_COMPILER and POCO_CROSS_COMPILE cache variables.
include(cmake/PocoCompilerSelect.cmake)

project(Poco)

file(STRINGS "${PROJECT_SOURCE_DIR}/libversion" SHARED_LIBRARY_VERSION)
# Read the version information from the VERSION file
file(STRINGS "${PROJECT_SOURCE_DIR}/VERSION" PACKAGE_VERSION)
string(REGEX REPLACE "([0-9]+)\\.[0-9]+\\.[0-9]+.*" "\\1" CPACK_PACKAGE_VERSION_MAJOR ${PACKAGE_VERSION})
string(REGEX REPLACE "[0-9]+\\.([0-9]+)\\.[0-9]+.*" "\\1" CPACK_PACKAGE_VERSION_MINOR ${PACKAGE_VERSION})
string(REGEX REPLACE "[0-9]+\\.[0-9]+\\.([0-9]+).*" "\\1" CPACK_PACKAGE_VERSION_PATCH ${PACKAGE_VERSION})

set(PROJECT_VERSION ${CPACK_PACKAGE_VERSION_MAJOR}.${CPACK_PACKAGE_VERSION_MINOR}.${CPACK_PACKAGE_VERSION_PATCH})
set(RELEASE_NAME "Unstable-trunk")

# Put the libaries and binaries that get built into directories at the
# top of the build tree rather than in hard-to-find leaf
# directories. This simplifies manual testing and the use of the build
# tree rather than installed Boost libraries.
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib CACHE PATH "Library output")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib CACHE PATH "Archive output")
# Windows DLLs are "runtime" for CMake. Output them to "bin" like the Visual Studio projects do.
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin CACHE PATH "Runtime output")

# Reset output dirs for multi-config builds
foreach(OUTPUTCONFIG ${CMAKE_CONFIGURATION_TYPES})
	string(TOUPPER ${OUTPUTCONFIG} OUTPUTCONFIG)
	set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${OUTPUTCONFIG} ${CMAKE_BINARY_DIR}/bin CACHE PATH "Runtime output for ${OUTPUTCONFIG}")
	set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${OUTPUTCONFIG} ${CMAKE_BINARY_DIR}/lib CACHE PATH "Library output for ${OUTPUTCONFIG}")
	set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${OUTPUTCONFIG} ${CMAKE_BINARY_DIR}/lib CACHE PATH "Archive output for ${OUTPUTCONFIG}")
endforeach(OUTPUTCONFIG)

file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
file(MAKE_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# Append our module directory to CMake
list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

#################################################################################
# Setup C/C++ compiler options
#################################################################################

# POCO requires C++20. A later standard set by the user or a parent project is kept.
if(NOT CMAKE_CXX_STANDARD)
	set(CMAKE_CXX_STANDARD 20)
elseif(CMAKE_CXX_STANDARD LESS 20 OR CMAKE_CXX_STANDARD EQUAL 98)
	message(FATAL_ERROR "POCO requires C++20 or later, but CMAKE_CXX_STANDARD is ${CMAKE_CXX_STANDARD}. "
		"Set CMAKE_CXX_STANDARD to 20 or later, or do not set it.")
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(CXX2x)
check_for_cxx20_compiler(_poco_cxx20)
if(NOT _poco_cxx20)
	message(FATAL_ERROR "POCO requires C++20 or later: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION} "
		"cannot compile cmake/test_compiler_cxx20.cpp as C++${CMAKE_CXX_STANDARD}. "
		"Use a C++20 compiler and standard library (GCC 12, Clang 16, Apple Clang 16, Visual C++ 2022 or newer); "
		"the compiler output above shows the cause.")
endif()
unset(_poco_cxx20)
message(STATUS "Building Poco with C++${CMAKE_CXX_STANDARD} standard")


if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE "RelWithDebInfo")
endif()

# Enable standard installation directories
include(GNUInstallDirs)

# Include some common macros to simpilfy the Poco CMake files
include(PocoMacros)

if(EMSCRIPTEN)
	# Static by default: programs do not link against wasm shared libraries.
	option(BUILD_SHARED_LIBS "Build shared libraries" OFF)
else()
	option(BUILD_SHARED_LIBS "Build shared libraries" ON)
endif()

option(POCO_MINIMAL_BUILD "Build only bare minimum Poco libraries identifoed with ENABLE options." OFF)

set(POCO_SANITIZEFLAGS CACHE STRING "Compiler-dependent sanitizer flags (like -fsanitize=address or /fsanitize=address")

if(EMSCRIPTEN)
	set(POCO_EMSCRIPTEN_FLAGS "-pthread -fexceptions" CACHE STRING "Compile and link flags for Emscripten: threads and C++ exceptions, which Emscripten leaves off by default")
endif()

if(MSVC)
	option(POCO_MT "Set to OFF|ON (default is OFF) to control static build of POCO as /MT instead of /MD" OFF)

	if(BUILD_SHARED_LIBS AND POCO_MT)
		message(FATAL_ERROR "Cannot have both BUILD_SHARED_LIBS and POCO_MT")
	endif()
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /Zc:__cplusplus")
endif()

#
# Path to OpenSSL installation root can be provided by setting a variable
# OPENSSL_ROOT_DIR.
#

# CMake pre-4.1 does not have fixes to find ARM Windows OpenSSL built-in yet.
# Corrected find script is included with Poco for older version of CMake.
if (WIN32 AND CMAKE_VERSION VERSION_LESS  "4.1.0")
	if (${CMAKE_SYSTEM_PROCESSOR} STREQUAL "ARM64")
		message(STATUS "OpenSSL: Importing custom FindOpenSSL with updates for ARM64 Windows.")
		cmake_minimum_required(VERSION 3.29.0)
		list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake/openssl)
	endif()
endif()

# Resolve zlib before find_package(OpenSSL ...): in static builds FindOpenSSL
# transitively imports ZLIB::ZLIB non-globally at this scope, which would then
# block dependencies/zlib from promoting it to IMPORTED_GLOBAL. The other dep
# subdirs are feature-gated on ENABLE_XML / ENABLE_DATA_SQLITE / ENABLE_PDF
# and stay at their original post-cascade position.
#
# POCO_UNBUNDLED / POCO_SQLITE_UNBUNDLED are declared here because
# dependencies/zlib reads them. ENABLE_TRACE / ENABLE_FASTLOGGER and
# DefinePlatformSpecific are pulled up so their directory-scope compile
# definitions reach a bundled zlib object library.

option(POCO_UNBUNDLED
	"Set to OFF|ON (default is OFF) to control linking dependencies as external" OFF)

option(POCO_SQLITE_UNBUNDLED
	"Set to OFF|ON (default is OFF) to control linking sqlite dependency as external" OFF)

if (POCO_UNBUNDLED)
	set(POCO_SQLITE_UNBUNDLED ON CACHE BOOL "Enable Unbundled SQLite" FORCE)
endif()

option(ENABLE_TRACE "Enable stack tracing" OFF)
option(ENABLE_FASTLOGGER "Enable FastLogger (Quill-based high-performance logger)" ON)

# FastLogger uses Quill which only supports specific platforms.
# Auto-disable on unsupported OS or CPU architecture.
# Supported platforms are derived from quill source code:
#   OS:   ThreadUtilities.h (get_thread_id), BackendWorkerLock.h
#   Arch: Rdtsc.h
set(_FASTLOGGER_SUPPORTED_OS FALSE)
set(_FASTLOGGER_SUPPORTED_ARCH FALSE)

if(CMAKE_SYSTEM_NAME MATCHES "^(Windows|Linux|Darwin|FreeBSD|NetBSD|OpenBSD|DragonFly|Android)$")
	set(_FASTLOGGER_SUPPORTED_OS TRUE)
endif()

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^([xX]86_64|[aA][mM][dD]64|[xX]86|i[3-6]86|aarch64|[aA][rR][mM]64|[aA][rR][mM]|riscv|loongarch64|s390x)")
	set(_FASTLOGGER_SUPPORTED_ARCH TRUE)
endif()
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(ppc64|powerpc64)")
	set(_FASTLOGGER_SUPPORTED_ARCH TRUE)
endif()

if(NOT _FASTLOGGER_SUPPORTED_OS OR NOT _FASTLOGGER_SUPPORTED_ARCH OR EMSCRIPTEN)
	if(ENABLE_FASTLOGGER)
		message(STATUS "FastLogger disabled: unsupported platform (${CMAKE_SYSTEM_NAME}/${CMAKE_SYSTEM_PROCESSOR})")
	endif()
	set(ENABLE_FASTLOGGER OFF CACHE BOOL "Enable FastLogger" FORCE)
endif()

include(DefinePlatformSpecific)
add_compile_definitions(POCO_CMAKE)

if (POCO_UNBUNDLED)
	add_subdirectory(dependencies/zlib)
endif()

if (NOT POCO_MINIMAL_BUILD)
	find_package(OpenSSL 1.1.1)
	find_package(MySQL)
	find_package(PostgreSQL)
	find_package(ODBC)

	find_package(APR)
	find_package(APRUTIL)
	find_package(Apache2)

	if(OPENSSL_FOUND)
		option(ENABLE_NETSSL "Enable NetSSL" ON)
		option(ENABLE_CRYPTO "Enable Crypto" ON)
		option(ENABLE_JWT "Enable JWT" ON)
	else()
		option(ENABLE_NETSSL "Enable NetSSL" OFF)
		option(ENABLE_CRYPTO "Enable Crypto" OFF)
		option(ENABLE_JWT "Enable JWT" OFF)
	endif()

	if(APR_FOUND AND APRUTIL_FOUND AND APACHE2_FOUND AND
		EXISTS ${PROJECT_SOURCE_DIR}/ApacheConnector)
		option(ENABLE_APACHECONNECTOR "Enable ApacheConnector" ON)
	else()
		option(ENABLE_APACHECONNECTOR "Enable ApacheConnector" OFF)
	endif()

	if(MYSQL_FOUND)
		option(ENABLE_DATA_MYSQL "Enable Data MySQL or MariaDB" ON)
	else()
		option(ENABLE_DATA_MYSQL "Enable Data MySQL or MariaDB" OFF)
	endif()

	if(PostgreSQL_FOUND)
		option(ENABLE_DATA_POSTGRESQL "Enable Data PosgreSQL" ON)
	else()
		option(ENABLE_DATA_POSTGRESQL "Enable Data PosgreSQL" OFF)
	endif()

	if(ODBC_FOUND)
		option(ENABLE_DATA_ODBC "Enable Data ODBC" ON)
		option(ENABLE_DATA_SQL_SERVER_BIG_STRINGS "Enable MS SQL Server big strings" ON)
	else()
		option(ENABLE_DATA_ODBC "Enable Data ODBC" OFF)
		option(ENABLE_DATA_SQL_SERVER_BIG_STRINGS "Enable MS SQL Server big strings" OFF)
	endif()

	set(_enable_default ON)
else()
	option(ENABLE_NETSSL "Enable NetSSL" OFF)
	option(ENABLE_CRYPTO "Enable Crypto" OFF)
	option(ENABLE_JWT "Enable JWT" OFF)
	option(ENABLE_APACHECONNECTOR "Enable ApacheConnector" OFF)
	option(ENABLE_DATA_MYSQL "Enable Data MySQL or MariaDB" OFF)
	option(ENABLE_DATA_POSTGRESQL "Enable Data PosgreSQL" OFF)
	option(ENABLE_DATA_ODBC "Enable Data ODBC" OFF)
	option(ENABLE_DATA_SQL_SERVER_BIG_STRINGS "Enable MS SQL Server big strings" OFF)

	set(_enable_default OFF)
endif()

# Foundation is always required; force it ON regardless of user setting
set(ENABLE_FOUNDATION ON CACHE BOOL "Enable Foundation (required)" FORCE)

# Allow enabling and disabling optional components

option(ENABLE_ENCODINGS "Enable Encodings" ${_enable_default})
option(ENABLE_XML "Enable XML" ${_enable_default})
option(ENABLE_JSON "Enable JSON" ${_enable_default})
option(ENABLE_BSON "Enable BSON" ${_enable_default})
option(ENABLE_DATA "Enable Data" ${_enable_default})
option(ENABLE_DATA_SQLITE "Enable Data SQlite" ${_enable_default})
option(ENABLE_MONGODB "Enable MongoDB" ${_enable_default})
option(ENABLE_REDIS "Enable Redis" ${_enable_default})
option(ENABLE_SSH "Enable SSH" OFF)
option(ENABLE_PROMETHEUS "Enable Prometheus" ${_enable_default})
option(ENABLE_AI_MCP "Enable AI MCP (Model Context Protocol 2026-07-28: server, clients, stdio transport)" OFF)
option(ENABLE_AI_MCP_HTTP "Enable AI MCP HTTP (Streamable HTTP client and server transport)" OFF)
option(ENABLE_AI_MCP_CONFORMANCE "Enable the programs of the MCP conformance test suite (a server and a client under test)" OFF)
option(ENABLE_AI "Enable AI (LLM providers and agent runtime; experimental)" OFF)
option(ENABLE_UTIL "Enable Util" ${_enable_default})
option(ENABLE_NET "Enable Net" ${_enable_default})
option(ENABLE_ZIP "Enable Zip" ${_enable_default})
option(ENABLE_PAGECOMPILER "Enable PageCompiler" ${_enable_default})
option(ENABLE_PAGECOMPILER_FILE2PAGE "Enable File2Page" ${_enable_default})
option(ENABLE_ACTIVERECORD "Enable ActiveRecord" ${_enable_default})
option(ENABLE_ACTIVERECORD_COMPILER "Enable ActiveRecord Compiler" ${_enable_default})
option(ENABLE_CODEGENERATION "Enable CodeGeneration" ${_enable_default})
option(ENABLE_REMOTINGNG "Enable RemotingNG" ${_enable_default})
option(ENABLE_REMOTINGNG_TCP "Enable RemotingNG TCP transport" ${_enable_default})
option(ENABLE_REMOTINGNG_HTTP "Enable RemotingNG HTTP transport" ${_enable_default})
option(ENABLE_REMOTINGNG_JSONRPC "Enable RemotingNG JSONRPC transport" ${_enable_default})
option(ENABLE_REMOTINGNG_REST "Enable RemotingNG REST transport" ${_enable_default})
option(ENABLE_REMOTINGNG_SOAP "Enable RemotingNG SOAP transport" ${_enable_default})
option(ENABLE_REMOTINGNG_REMOTEGEN "Enable RemotingNG code generator (RemoteGenNG)" ${_enable_default})
option(ENABLE_XSD_TYPES "Enable XSD Types (XML Schema object model)" ${_enable_default})
option(ENABLE_XSD_PARSER "Enable XSD Parser (XML Schema and WSDL parser)" ${_enable_default})
option(ENABLE_XSD_CODEGEN "Enable XSD code generator (XSDGen)" ${_enable_default})
option(ENABLE_XSD_VALIDATOR "Enable XSD Validator (XML validation against XML Schema, requires libxml2)" OFF)
option(ENABLE_GEO "Enable Geo" ${_enable_default})
option(ENABLE_SERIAL "Enable Serial (serial port I/O)" ${_enable_default})

if(WIN32)
	option(ENABLE_NETSSL_WIN "Enable NetSSL Windows" OFF)
else()
	set(ENABLE_NETSSL_WIN OFF CACHE BOOL "Enable NetSSL Windows (Windows only)" FORCE)
endif()

option(ENABLE_ENCODINGS_COMPILER "Enable Encodings Compiler" OFF)
option(ENABLE_DNSSD "Enable DNSSD" OFF)
option(ENABLE_DNSSD_DEFAULT "Enable DNSSD Default" OFF)
option(ENABLE_DNSSD_AVAHI "Enable DNSSD Avahi" OFF)
option(ENABLE_DNSSD_BONJOUR "Enable DNSSD Bonjour" OFF)
option(ENABLE_SEVENZIP "Enable SevenZip" OFF)
option(ENABLE_CPPPARSER "Enable C++ parser" OFF)
option(ENABLE_POCODOC "Enable Poco Documentation Generator" OFF)
option(ENABLE_PDF "Enable PDF" OFF)

option(ENABLE_MODULES "Build the C++ module Poco (requires CMake 3.28+)" OFF)

option(ENABLE_BENCHMARK
	"Set to OFF|ON (default is OFF) to enable Benchmark application (requires Google Benchmark library)" OFF)

option(ENABLE_CPPUNIT
	"Set to OFF|ON (default is OFF) to enable CppUnit library" OFF)

option(ENABLE_INSTALL_CPPUNIT
	"Set to OFF|ON (default is OFF) to install CppUnit headers and libraries" OFF)

option(ENABLE_TESTS
	"Set to OFF|ON (default is OFF) to control build of POCO tests" OFF)

option(ENABLE_TEST_DEPRECATED
	"Set to OFF|ON (default is OFF) to enable build of tests for deprecated functionality" OFF)

option(POCO_DATA_NO_SQL_PARSER "Set to OFF|ON (default is OFF) to build Poco::Data without the SQL parser" OFF)

option(POCO_DATA_ODBC_UNICODE
	"Set to OFF|ON (default is OFF) to build Poco::Data::ODBC on the wide-character (UTF-16) API of unixODBC; Windows always uses it" OFF)

option(ENABLE_COMPILER_WARNINGS
	"Set to OFF|ON (default is OFF) to enable additional compiler warnings. Intended primarily for maintainers." OFF)

option(POCO_HARDENING
	"Set to OFF|ON (default is ON) to build POCO with the run-time checks of the C++ standard library" ON)

option(ENABLE_SAMPLES
	"Set to OFF|ON (default is OFF) to control build of POCO samples" OFF)

option(ENABLE_FUZZING
	"Set to OFF|ON (default is OFF) to control build of fuzzing targets for oss-fuzz (Clang compiler is required)" OFF)

option(POCO_SOO
	"Set to OFF|ON (default is ON) to control small object optimization in Poco::Foundation" ON)

if(ENABLE_TESTS)
	include(CTest)
	enable_testing()
	message(STATUS "Building with unit tests")
	if(ENABLE_TEST_DEPRECATED)
		add_compile_definitions(POCO_TEST_DEPRECATED)
	endif()
else()
	message(STATUS "Building without unit tests")
endif()

if(ENABLE_SAMPLES)
	message(STATUS "Building with samples")
else()
	message(STATUS "Building without samples")
endif()

if(ENABLE_FUZZING)
	if(NOT "${CMAKE_CXX_COMPILER_ID}" STREQUAL "Clang")
		message(FATAL_ERROR "ENABLE_FUZZING flag requires using Clang compiler")
	else()
		message(STATUS "Building fuzzing test targets with engine $ENV{LIB_FUZZING_ENGINE}")
	endif()
endif()

# Disable fork exec
option(POCO_NO_FORK_EXEC "Set to OFF|ON (default is OFF) to disable use of fork() and exec*() which are not allowed on some Apple platforms (iOS, watchOS, iPadOS, tvOS)." OFF)

if(POCO_NO_FORK_EXEC)
	add_definitions(-DPOCO_NO_FORK_EXEC=1)
endif()

option(POCO_ENABLE_STD_MUTEX "Set to OFF|ON (default is OFF) to implement Poco::Mutex and Poco::FastMutex with std::recursive_mutex and std::mutex" OFF)

# Options that leave features out of Foundation and Util. An option is ON by
# default on the platforms that lack its feature.
if(CYGWIN OR IOS OR ANDROID)
	set(_poco_no_fpenvironment_default ON)
else()
	set(_poco_no_fpenvironment_default OFF)
endif()
if(CYGWIN OR ANDROID)
	set(_poco_no_wstring_default ON)
else()
	set(_poco_no_wstring_default OFF)
endif()
if(ANDROID)
	set(_poco_no_sharedmemory_default ON)
else()
	set(_poco_no_sharedmemory_default OFF)
endif()
if("${CMAKE_SYSTEM_NAME}" STREQUAL "QNX")
	set(_poco_no_syslogchannel_default ON)
else()
	set(_poco_no_syslogchannel_default OFF)
endif()

option(POCO_NO_FILECHANNEL "Set to OFF|ON (default is OFF) to leave FileChannel and SimpleFileChannel out of the channel classes that LoggingFactory registers" OFF)
option(POCO_NO_SPLITTERCHANNEL "Set to OFF|ON (default is OFF) to leave SplitterChannel out of the channel classes that LoggingFactory registers" OFF)
option(POCO_NO_SYSLOGCHANNEL "Set to OFF|ON (default is ON on QNX, OFF elsewhere) to leave SyslogChannel out of the channel classes that LoggingFactory registers" ${_poco_no_syslogchannel_default})
option(POCO_NO_WSTRING "Set to OFF|ON (default is ON on Cygwin and Android, OFF elsewhere) to build Poco::UTF16String and Poco::UTF32String without wchar_t and std::wstring, and Poco::cstrlen() without its wchar_t overload; not supported on Windows" ${_poco_no_wstring_default})
option(POCO_NO_FPENVIRONMENT "Set to OFF|ON (default is ON on Cygwin, iOS and Android, OFF elsewhere) to build Poco::FPEnvironment without access to the rounding mode and the floating-point exception flags" ${_poco_no_fpenvironment_default})
option(POCO_NO_SHAREDMEMORY "Set to OFF|ON (default is ON on Android, OFF elsewhere) to build Poco::SharedMemory as a dummy that maps no memory" ${_poco_no_sharedmemory_default})
option(POCO_UTIL_NO_INIFILECONFIGURATION "Set to OFF|ON (default is OFF) to build Util without Poco::Util::IniFileConfiguration and without the .ini files of Poco::Util::Application" OFF)

unset(_poco_no_fpenvironment_default)
unset(_poco_no_wstring_default)
unset(_poco_no_sharedmemory_default)
unset(_poco_no_syslogchannel_default)

# Poco/Foundation.h rejects POCO_NO_WSTRING on Windows
if(WIN32 AND POCO_NO_WSTRING)
	message(FATAL_ERROR "POCO_NO_WSTRING is not supported on Windows")
endif()

if(ENABLE_TRACE)
	add_compile_definitions(POCO_ENABLE_TRACE)
endif()

# Collect the built libraries and include dirs, the will be used to create the PocoConfig.cmake file
set(Poco_COMPONENTS "")


if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/OSP)
	list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/OSP/cmake)
	include (PocoProOspSetup)
endif()

# - resolve dependencies

if(ENABLE_SAMPLES)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
	set(ENABLE_JSON ON CACHE BOOL "Enable JSON" FORCE)
	set(ENABLE_XML ON CACHE BOOL "Enable XML" FORCE)
endif()

if(ENABLE_ENCODINGS_COMPILER)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
endif()

if(ENABLE_APACHECONNECTOR)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
endif()

if(ENABLE_PAGECOMPILER)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
endif()

if(ENABLE_PAGECOMPILER_FILE2PAGE)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
endif()

if(ENABLE_ACTIVERECORD_COMPILER)
	set(ENABLE_ACTIVERECORD ON CACHE BOOL "Enable ActiveRecord" FORCE)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
endif()

if(ENABLE_ACTIVERECORD)
	set(ENABLE_DATA ON CACHE BOOL "Enable Data" FORCE)
	set(ENABLE_XML ON CACHE BOOL "Enable XML" FORCE)
endif()

if(ENABLE_DATA_MYSQL OR ENABLE_DATA_ODBC OR ENABLE_DATA_POSTGRESQL)
	set(ENABLE_DATA ON CACHE BOOL "Enable Data" FORCE)
endif()

if (ENABLE_DNSSD)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
endif()

if(ENABLE_JWT)
	set(ENABLE_CRYPTO ON CACHE BOOL "Enable Crypto" FORCE)
	set(ENABLE_JSON ON CACHE BOOL "Enable JSON" FORCE)
endif()

if(ENABLE_REMOTINGNG_REMOTEGEN)
	set(ENABLE_REMOTINGNG ON CACHE BOOL "Enable RemotingNG" FORCE)
	set(ENABLE_CODEGENERATION ON CACHE BOOL "Enable CodeGeneration" FORCE)
	set(ENABLE_CPPPARSER ON CACHE BOOL "Enable C++ parser" FORCE)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
	set(ENABLE_XML ON CACHE BOOL "Enable XML" FORCE)
	set(ENABLE_JSON ON CACHE BOOL "Enable JSON" FORCE)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
endif()

if(ENABLE_REMOTINGNG_TCP OR ENABLE_REMOTINGNG_HTTP OR ENABLE_REMOTINGNG_JSONRPC OR ENABLE_REMOTINGNG_REST)
	set(ENABLE_REMOTINGNG ON CACHE BOOL "Enable RemotingNG" FORCE)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
endif()

if(ENABLE_REMOTINGNG_SOAP)
	set(ENABLE_REMOTINGNG ON CACHE BOOL "Enable RemotingNG" FORCE)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
	set(ENABLE_XML ON CACHE BOOL "Enable XML" FORCE)
endif()

if(ENABLE_CODEGENERATION)
	set(ENABLE_CPPPARSER ON CACHE BOOL "Enable C++ parser" FORCE)
endif()

if(ENABLE_XSD_CODEGEN)
	set(ENABLE_XSD_PARSER ON CACHE BOOL "Enable XSD Parser (XML Schema and WSDL parser)" FORCE)
	set(ENABLE_XSD_TYPES ON CACHE BOOL "Enable XSD Types (XML Schema object model)" FORCE)
	set(ENABLE_XML ON CACHE BOOL "Enable XML" FORCE)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
endif()

if(ENABLE_XSD_PARSER)
	set(ENABLE_XSD_TYPES ON CACHE BOOL "Enable XSD Types (XML Schema object model)" FORCE)
	set(ENABLE_XML ON CACHE BOOL "Enable XML" FORCE)
endif()

if(ENABLE_XSD_TYPES)
	set(ENABLE_XML ON CACHE BOOL "Enable XML" FORCE)
endif()

if(ENABLE_MONGODB OR ENABLE_REDIS OR ENABLE_PROMETHEUS)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
endif()

if(ENABLE_MONGODB)
	set(ENABLE_BSON ON CACHE BOOL "Enable BSON" FORCE)
endif()

# MSVC before 19.51 fails on member access to the result of a consteval call,
# https://developercommunity.visualstudio.com/t/11077170
if(ENABLE_BSON AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 19.51)
	message(WARNING "Visual C++ ${CMAKE_CXX_COMPILER_VERSION} is older than 19.51 - disabling BSON and MongoDB")
	set(ENABLE_BSON OFF CACHE BOOL "Enable BSON" FORCE)
	set(ENABLE_MONGODB OFF CACHE BOOL "Enable MongoDB" FORCE)
endif()

if(ENABLE_AI)
	set(ENABLE_AI_MCP_HTTP ON CACHE BOOL "Enable AI MCP HTTP (Streamable HTTP client and server transport)" FORCE)
endif()

if(ENABLE_AI_MCP_CONFORMANCE)
	# The programs are applications: they need Util, which is built without
	# XML where nothing else asks for XML.
	set(ENABLE_AI_MCP_HTTP ON CACHE BOOL "Enable AI MCP HTTP (Streamable HTTP client and server transport)" FORCE)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
endif()

if(ENABLE_AI_MCP_HTTP)
	set(ENABLE_AI_MCP ON CACHE BOOL "Enable AI MCP (Model Context Protocol core and stdio transport)" FORCE)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
endif()

if(ENABLE_AI_MCP)
	set(ENABLE_JSON ON CACHE BOOL "Enable JSON" FORCE)
endif()

if(ENABLE_SSH)
	find_package(libssh CONFIG)
	if(NOT libssh_FOUND)
		message(STATUS "libssh not found - disabling SSH")
		set(ENABLE_SSH OFF CACHE BOOL "Enable SSH" FORCE)
	endif()
endif()

if(ENABLE_XSD_VALIDATOR)
	find_package(LibXml2)
	if(NOT LibXml2_FOUND)
		message(STATUS "libxml2 not found - disabling XSD Validator")
		set(ENABLE_XSD_VALIDATOR OFF CACHE BOOL "Enable XSD Validator (XML validation against XML Schema, requires libxml2)" FORCE)
	endif()
endif()

if(ENABLE_SERIAL AND EMSCRIPTEN)
	message(STATUS "emscripten target - disabling Serial")
	set(ENABLE_SERIAL OFF CACHE BOOL "Enable Serial (serial port I/O)" FORCE)
endif()

if(ENABLE_NETSSL)
	set(ENABLE_CRYPTO ON CACHE BOOL "Enable Crypto" FORCE)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
endif()

if(ENABLE_NETSSL_WIN)
	set(ENABLE_NET ON CACHE BOOL "Enable Net" FORCE)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
endif()

if(ENABLE_BENCHMARK)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
endif()

if(ENABLE_PDF)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
	set(ENABLE_XML ON CACHE BOOL "Enable XML" FORCE)
endif()

if(ENABLE_POCODOC)
	set(ENABLE_UTIL ON CACHE BOOL "Enable Util" FORCE)
	set(ENABLE_XML ON CACHE BOOL "Enable XML" FORCE)
	set(ENABLE_CPPPARSER ON CACHE BOOL "Enable C++ parser" FORCE)
	set(ENABLE_DATA ON CACHE BOOL "Enable Data" FORCE)
	set(ENABLE_DATA_SQLITE ON CACHE BOOL "Enable Data SQLite" FORCE)
endif()

if(ENABLE_INSTALL_CPPUNIT)
	set(ENABLE_CPPUNIT ON CACHE BOOL "Enable CppUnit" FORCE)
endif()

if(ENABLE_TESTS)
	set(ENABLE_CPPUNIT ON CACHE BOOL "Enable CppUnit" FORCE)

	if (ENABLE_DATA OR ENABLE_ACTIVERECORD)
		set(ENABLE_DATA_SQLITE ON CACHE BOOL "Enable Data SQlite" FORCE)
	endif()
	if(ENABLE_UTIL)
		set(ENABLE_JSON ON CACHE BOOL "Enable JSON" FORCE)
		set(ENABLE_XML ON CACHE BOOL "Enable XML" FORCE)
	endif()

endif()

# ENABLE_DATA_SQLITE_VEC is declared in dependencies/sqlite-vec; a
# command-line -D already exists in the cache at this point.
if(ENABLE_DATA_SQLITE_VEC)
	set(ENABLE_DATA_SQLITE ON CACHE BOOL "Enable Data SQlite" FORCE)
endif()

if(ENABLE_DATA_SQLITE)
	set(ENABLE_DATA ON CACHE BOOL "Enable Data" FORCE)
endif()

# - find external dependencies

if(ENABLE_APACHECONNECTOR)
	find_package(APR REQUIRED)
	find_package(APRUTIL REQUIRED)
	find_package(Apache2 REQUIRED)
endif()

if(ENABLE_CRYPTO OR ENABLE_NETSSL OR ENABLE_JWT)
	find_package(OpenSSL 1.1.1 REQUIRED)
endif()

if(ENABLE_DATA_MYSQL)
	find_package(MySQL REQUIRED)
endif()

if(ENABLE_DATA_POSTGRESQL)
	find_package(PostgreSQL REQUIRED)
endif()

if(ENABLE_DATA_ODBC)
	find_package(ODBC REQUIRED)
endif()

# Feature-gated dep subdirs must run after the enablement cascade so
# ENABLE_XML / ENABLE_DATA_SQLITE / ENABLE_PDF etc. are finalised. zlib may
# already have been added early; dependencies/CMakeLists.txt skips it in that
# case.
add_subdirectory(dependencies)

# Enable detailed compiler warnings for Poco code only (after dependencies to exclude them)
poco_enable_detailed_compiler_warnings()
poco_enable_mandatory_compiler_errors()
poco_enable_hardening()

if(ENABLE_FOUNDATION)
	add_subdirectory(Foundation)
	list(APPEND Poco_COMPONENTS "Foundation")
endif()

if(ENABLE_CPPUNIT)
	add_subdirectory(CppUnit)
	list(APPEND Poco_COMPONENTS "CppUnit")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/Encodings AND ENABLE_ENCODINGS)
	add_subdirectory(Encodings)
	list(APPEND Poco_COMPONENTS "Encodings")
endif()

if(ENABLE_XML)
	add_subdirectory(XML)
	list(APPEND Poco_COMPONENTS "XML")
endif()

if(ENABLE_JSON)
	add_subdirectory(JSON)
	list(APPEND Poco_COMPONENTS "JSON")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/BSON AND ENABLE_BSON)
	add_subdirectory(BSON)
	list(APPEND Poco_COMPONENTS "BSON")
endif()

if(ENABLE_UTIL)
	add_subdirectory(Util)
	list(APPEND Poco_COMPONENTS "Util")
endif()

if(ENABLE_NET)
	add_subdirectory(Net)
	list(APPEND Poco_COMPONENTS "Net")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/MongoDB AND ENABLE_MONGODB)
	add_subdirectory(MongoDB)
	list(APPEND Poco_COMPONENTS "MongoDB")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/Redis AND ENABLE_REDIS)
	add_subdirectory(Redis)
	list(APPEND Poco_COMPONENTS "Redis")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/SSH AND ENABLE_SSH)
	add_subdirectory(SSH)
	list(APPEND Poco_COMPONENTS "SSH")
endif()

if(ENABLE_DNSSD)
	add_subdirectory(DNSSD)
	list(APPEND Poco_COMPONENTS "DNSSD")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/Prometheus AND ENABLE_PROMETHEUS)
	add_subdirectory(Prometheus)
	list(APPEND Poco_COMPONENTS "Prometheus")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/AI AND ENABLE_AI_MCP)
	add_subdirectory(AI)
	list(APPEND Poco_COMPONENTS "AI/MCP")
	if(ENABLE_AI_MCP_HTTP)
		list(APPEND Poco_COMPONENTS "AI/MCP/HTTP")
	endif()
	if(ENABLE_AI)
		list(APPEND Poco_COMPONENTS "AI")
	endif()
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/PDF AND ENABLE_PDF)
	add_subdirectory(PDF)
	list(APPEND Poco_COMPONENTS "PDF")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/JWT AND ENABLE_JWT)
	add_subdirectory(JWT)
	list(APPEND Poco_COMPONENTS "JWT")
endif()

#NetSSL

if(WIN32 AND EXISTS ${PROJECT_SOURCE_DIR}/NetSSL_Win AND ENABLE_NETSSL_WIN)
	add_subdirectory(NetSSL_Win)
	list(APPEND Poco_COMPONENTS "NetSSL_Win")
endif(WIN32 AND EXISTS ${PROJECT_SOURCE_DIR}/NetSSL_Win AND ENABLE_NETSSL_WIN)

if(OPENSSL_FOUND)
	if(EXISTS ${PROJECT_SOURCE_DIR}/NetSSL_OpenSSL AND ENABLE_NETSSL)
		add_subdirectory(NetSSL_OpenSSL)
		list(APPEND Poco_COMPONENTS "NetSSL_OpenSSL")
	endif()
	if(EXISTS ${PROJECT_SOURCE_DIR}/Crypto AND ENABLE_CRYPTO)
		add_subdirectory(Crypto)
		list(APPEND Poco_COMPONENTS "Crypto")
	endif()
endif(OPENSSL_FOUND)


if(EXISTS ${PROJECT_SOURCE_DIR}/Data AND ENABLE_DATA)
	add_subdirectory(Data)
	list(APPEND Poco_COMPONENTS "Data")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/Data/SQLite AND ENABLE_DATA_SQLITE)
	list(APPEND Poco_COMPONENTS "Data/SQLite")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/Data/MySQL AND ENABLE_DATA_MYSQL)
	list(APPEND Poco_COMPONENTS "Data/MySQL")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/Data/PostgreSQL AND ENABLE_DATA_POSTGRESQL)
	list(APPEND Poco_COMPONENTS "Data/PostgreSQL")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/Data/ODBC AND ENABLE_DATA_ODBC)
	list(APPEND Poco_COMPONENTS "Data/ODBC")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/ActiveRecord AND ENABLE_ACTIVERECORD)
	add_subdirectory(ActiveRecord)
	list(APPEND Poco_COMPONENTS "ActiveRecord")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/ActiveRecord/Compiler AND ENABLE_ACTIVERECORD_COMPILER)
	add_subdirectory(ActiveRecord/Compiler)
	list(APPEND Poco_COMPONENTS "ActiveRecordCompiler")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/SevenZip AND ENABLE_SEVENZIP)
	add_subdirectory(SevenZip)
	list(APPEND Poco_COMPONENTS "SevenZip")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/Zip AND ENABLE_ZIP)
	add_subdirectory(Zip)
	list(APPEND Poco_COMPONENTS "Zip")
endif()

if(APRUTIL_FOUND AND APACHE2_FOUND AND
	EXISTS ${PROJECT_SOURCE_DIR}/ApacheConnector AND ENABLE_APACHECONNECTOR)
	add_subdirectory(ApacheConnector)
	list(APPEND Poco_COMPONENTS "ApacheConnector")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/CppParser AND ENABLE_CPPPARSER)
	add_subdirectory(CppParser)
	list(APPEND Poco_COMPONENTS "CppParser")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/CodeGeneration AND ENABLE_CODEGENERATION)
	add_subdirectory(CodeGeneration)
	list(APPEND Poco_COMPONENTS "CodeGeneration")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/RemotingNG AND ENABLE_REMOTINGNG)
	add_subdirectory(RemotingNG)
	list(APPEND Poco_COMPONENTS "RemotingNG")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/RemotingNG/TCP AND ENABLE_REMOTINGNG_TCP)
	list(APPEND Poco_COMPONENTS "RemotingNG/TCP")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/RemotingNG/HTTP AND ENABLE_REMOTINGNG_HTTP)
	list(APPEND Poco_COMPONENTS "RemotingNG/HTTP")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/RemotingNG/JSONRPC AND ENABLE_REMOTINGNG_JSONRPC)
	list(APPEND Poco_COMPONENTS "RemotingNG/JSONRPC")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/RemotingNG/REST AND ENABLE_REMOTINGNG_REST)
	list(APPEND Poco_COMPONENTS "RemotingNG/REST")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/RemotingNG/SOAP AND ENABLE_REMOTINGNG_SOAP)
	list(APPEND Poco_COMPONENTS "RemotingNG/SOAP")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/RemotingNG/RemoteGen AND ENABLE_REMOTINGNG_REMOTEGEN)
	list(APPEND Poco_COMPONENTS "RemotingNG/RemoteGen")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/XSD/Types AND ENABLE_XSD_TYPES)
	add_subdirectory(XSD/Types)
	list(APPEND Poco_COMPONENTS "XSD/Types")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/XSD/Parser AND ENABLE_XSD_PARSER)
	add_subdirectory(XSD/Parser)
	list(APPEND Poco_COMPONENTS "XSD/Parser")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/XSD/CodeGen AND ENABLE_XSD_CODEGEN)
	add_subdirectory(XSD/CodeGen)
	list(APPEND Poco_COMPONENTS "XSD/CodeGen")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/XSD/Validator AND ENABLE_XSD_VALIDATOR)
	add_subdirectory(XSD/Validator)
	list(APPEND Poco_COMPONENTS "XSD/Validator")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/Geo AND ENABLE_GEO)
	add_subdirectory(Geo)
	list(APPEND Poco_COMPONENTS "Geo")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/Serial AND ENABLE_SERIAL)
	add_subdirectory(Serial)
	list(APPEND Poco_COMPONENTS "Serial")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/PocoDoc AND ENABLE_POCODOC)
	add_subdirectory(PocoDoc)
	list(APPEND Poco_COMPONENTS "PocoDoc")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/PageCompiler AND ENABLE_PAGECOMPILER)
	add_subdirectory(PageCompiler)
	list(APPEND Poco_COMPONENTS "PageCompiler")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/PageCompiler/File2Page AND ENABLE_PAGECOMPILER_FILE2PAGE)
	add_subdirectory(PageCompiler/File2Page)
	list(APPEND Poco_COMPONENTS "File2Page")
endif()

if(EXISTS ${PROJECT_SOURCE_DIR}/Encodings/Compiler AND ENABLE_ENCODINGS_COMPILER)
	add_subdirectory(Encodings/Compiler)
	list(APPEND Poco_COMPONENTS "EncodingsCompiler")
endif()

if(ENABLE_MODULES AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.28)
	add_subdirectory(modules)
	list(APPEND Poco_COMPONENTS "C++ modules")
endif()

#############################################################
# Benchmark application (optional, requires Google Benchmark)

if(ENABLE_BENCHMARK)
	find_package(benchmark QUIET)
	if(benchmark_FOUND)
		message(STATUS "Google Benchmark found - building Benchmark application")
		add_subdirectory(Benchmark)
		list(APPEND Poco_COMPONENTS "Benchmark")
	else()
		message(STATUS "Google Benchmark not found - skipping Benchmark application")
		message(STATUS "Install with: brew install google-benchmark (macOS) or apt install libbenchmark-dev (Linux)")
	endif()
endif()


#############################################################
# Uninstall stuff see: http://www.vtk.org/Wiki/CMake_FAQ
configure_file(
	"${CMAKE_CURRENT_SOURCE_DIR}/cmake/cmake_uninstall.cmake.in"
	"${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake"
	IMMEDIATE @ONLY)

add_custom_target(uninstall-poco
	"${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_BINARY_DIR}/cmake_uninstall.cmake"
)

#############################################################
# Enable packaging

if (CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
	include(InstallRequiredSystemLibraries)
endif()

set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Poco Libraries")
set(CPACK_PACKAGE_VENDOR "Applied Informatics Software Engineering GmbH")
set(CPACK_PACKAGE_DESCRIPTION_FILE "${CMAKE_CURRENT_SOURCE_DIR}/README.md")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "/usr/local")

include(CPack)

#############################################################
# cmake config files

include(CMakePackageConfigHelpers)
write_basic_package_version_file(
	"${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}/${PROJECT_NAME}ConfigVersion.cmake"
	VERSION ${PROJECT_VERSION}
	COMPATIBILITY AnyNewerVersion
)

# Set config script install location in a location that find_package() will
# look for, which is different on MS Windows than for UNIX
# Note: also set in POCO_GENERATE_PACKAGE macro in cmake/PocoMacros.cmake
if(WIN32)
	set(PocoConfigPackageLocation "cmake")
else()
	set(PocoConfigPackageLocation "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}")
endif()

configure_file(cmake/${PROJECT_NAME}Config.cmake.in "${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}/${PROJECT_NAME}Config.cmake" @ONLY)
install(
	FILES
		${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}/${PROJECT_NAME}Config.cmake
		${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}/${PROJECT_NAME}ConfigVersion.cmake
	DESTINATION
		"${PocoConfigPackageLocation}"
	COMPONENT
		Devel
)

message(STATUS " * CMake '${CMAKE_VERSION}' successfully configured '${PROJECT_NAME}'")
message(STATUS " * ${PROJECT_NAME} package version: '${PROJECT_VERSION}'")

# -- Dependency status summary --
# Report which third-party libraries are bundled (internal) vs system (external).
# Always present: zlib, pcre2, utf8proc.
# Feature-gated: expat (XML), sqlite (Data/SQLite), libpng (PDF).
# Printed after the enablement cascade and find_package() calls above so the
# status reflects the final resolved state.
set(_opt_deps "")
if(ENABLE_XML)
	string(APPEND _opt_deps ", expat")
endif()
if(ENABLE_DATA_SQLITE)
	string(APPEND _opt_deps ", sqlite")
endif()
if(ENABLE_PDF)
	string(APPEND _opt_deps ", libpng")
endif()
if(ENABLE_TRACE)
	string(APPEND _opt_deps ", cpptrace")
endif()

if(POCO_UNBUNDLED)
	# All bundled deps become external (sqlite-vec is always bundled)
	message(STATUS "Using external zlib, pcre2, utf8proc${_opt_deps}")
	if(ENABLE_DATA_SQLITE_VEC)
		message(STATUS "Using internal sqlite-vec")
	endif()
elseif(POCO_SQLITE_UNBUNDLED)
	# Only sqlite is external; rebuild the internal list without it
	if(ENABLE_DATA_SQLITE)
		message(STATUS "Using external sqlite")
	endif()
	set(_int_deps "")
	if(ENABLE_XML)
		string(APPEND _int_deps ", expat")
	endif()
	if(ENABLE_PDF)
		string(APPEND _int_deps ", libpng")
	endif()
	if(ENABLE_DATA_SQLITE_VEC)
		string(APPEND _int_deps ", sqlite-vec")
	endif()
	message(STATUS "Using internal zlib, pcre2, utf8proc${_int_deps}")
else()
	# Fully bundled
	if(ENABLE_DATA_SQLITE_VEC)
		string(APPEND _opt_deps ", sqlite-vec")
	endif()
	message(STATUS "Using internal zlib, pcre2, utf8proc${_opt_deps}")
endif()

# Always-external dependencies: these are never bundled, only report when enabled
set(_ext_deps "")
if(ENABLE_NETSSL OR ENABLE_CRYPTO OR ENABLE_JWT)
	list(APPEND _ext_deps "OpenSSL")
endif()
if(ENABLE_DATA_MYSQL)
	list(APPEND _ext_deps "MySQL")
endif()
if(ENABLE_DATA_POSTGRESQL)
	list(APPEND _ext_deps "PostgreSQL")
endif()
if(ENABLE_DATA_ODBC)
	list(APPEND _ext_deps "ODBC")
endif()
if(ENABLE_APACHECONNECTOR)
	list(APPEND _ext_deps "APR" "Apache")
endif()
if(_ext_deps)
	list(JOIN _ext_deps ", " _ext_deps_str)
	message(STATUS "Using external ${_ext_deps_str}")
endif()


math(EXPR POCO_ARCH "${CMAKE_SIZEOF_VOID_P} * 8")

if(BUILD_SHARED_LIBS)
	message(STATUS "Building dynamic libraries")
else()
	message(STATUS "Building static libraries")
endif()
message(STATUS "[cmake] Installation target path: ${CMAKE_INSTALL_PREFIX}")
if(CMAKE_TOOLCHAIN_FILE)
	message(STATUS "[cmake] Use toolchain file:		${CMAKE_TOOLCHAIN_FILE}")
endif()
if(POCO_COMPILER_SELECTION)
	message(STATUS "[cmake] POCO compiler select:   ${POCO_COMPILER_SELECTION}")
endif()
message(STATUS "[cmake] C compiler:             ${CMAKE_C_COMPILER}")
message(STATUS "[cmake] C++ compiler:           ${CMAKE_CXX_COMPILER}")
message(STATUS "[cmake] C++ compiler ID:        ${CMAKE_CXX_COMPILER_ID}")
message(STATUS "[cmake] C++ compiler version:   ${CMAKE_CXX_COMPILER_VERSION}")
if (ENABLE_MODULES)
    if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.28)
        message(STATUS "Building the C++ module Poco")
    else()
        message(WARNING "Skipping the C++ module Poco (requires CMake 3.28+, found ${CMAKE_VERSION})")
    endif()
endif()
message(STATUS "[cmake] Build for OS type:      ${CMAKE_SYSTEM_NAME}")
message(STATUS "[cmake] Build for OS version:   ${CMAKE_SYSTEM_VERSION}")
message(STATUS "[cmake] Build for CPU type:     ${CMAKE_SYSTEM_PROCESSOR} (${POCO_ARCH}-bit)")
message(STATUS "[cmake] Generator:              ${CMAKE_GENERATOR}")
message(STATUS "[cmake] Generator platorm:      ${CMAKE_GENERATOR_PLATFORM}")
message(STATUS "[cmake] Build type:             ${CMAKE_BUILD_TYPE}")
string(TOUPPER "${CMAKE_BUILD_TYPE}" BUILD_TYPE)
message(STATUS "[cmake] Build with C++ flags:   ${CMAKE_CXX_FLAGS_${BUILD_TYPE}} ${CMAKE_CXX_FLAGS}")
message(STATUS "[cmake] Build with C flags:     ${CMAKE_C_FLAGS_${BUILD_TYPE}} ${CMAKE_C_FLAGS}")
message(STATUS "[cmake] C++ symbol visibility:  ${CMAKE_CXX_VISIBILITY_PRESET}")

foreach(component ${Poco_COMPONENTS})
	message(STATUS "Building: ${component}")
endforeach()

# Uniform feature status summary. Every feature is printed as
#     Feature: <name> <enabled|disabled>
# so the state of each option is explicit regardless of its default.
# Features are phrased in the positive form; options that carry a
# negated name (POCO_NO_*, POCO_DATA_NO_*) are inverted before printing.
function(poco_feature_status name value)
	if(value)
		message(STATUS "Feature: ${name} enabled")
	else()
		message(STATUS "Feature: ${name} disabled")
	endif()
endfunction()

function(poco_feature_status_negated name value)
	if(value)
		poco_feature_status("${name}" OFF)
	else()
		poco_feature_status("${name}" ON)
	endif()
endfunction()

poco_feature_status("minimal build"              ${POCO_MINIMAL_BUILD})
poco_feature_status("small object optimization"  ${POCO_SOO})
poco_feature_status("stack tracing"              ${ENABLE_TRACE})
poco_feature_status("FastLogger"                 ${ENABLE_FASTLOGGER})
poco_feature_status_negated("Data SQL parser"            "${POCO_DATA_NO_SQL_PARSER}")
poco_feature_status_negated("Process uses fork()/exec*()" "${POCO_NO_FORK_EXEC}")
poco_feature_status("Poco::Mutex on std::mutex"  ${POCO_ENABLE_STD_MUTEX})
poco_feature_status_negated("FileChannel in LoggingFactory" "${POCO_NO_FILECHANNEL}")
poco_feature_status_negated("SplitterChannel in LoggingFactory" "${POCO_NO_SPLITTERCHANNEL}")
if(UNIX)
	poco_feature_status_negated("SyslogChannel in LoggingFactory" "${POCO_NO_SYSLOGCHANNEL}")
endif()
poco_feature_status_negated("wide strings"               "${POCO_NO_WSTRING}")
poco_feature_status_negated("FPEnvironment"              "${POCO_NO_FPENVIRONMENT}")
poco_feature_status_negated("SharedMemory"               "${POCO_NO_SHAREDMEMORY}")
poco_feature_status_negated("Util IniFileConfiguration"  "${POCO_UTIL_NO_INIFILECONFIGURATION}")
poco_feature_status("compiler warnings"          ${ENABLE_COMPILER_WARNINGS})
poco_feature_status("hardening"                  ${POCO_HARDENING})
poco_feature_status("deprecated tests"           ${ENABLE_TEST_DEPRECATED})
poco_feature_status("CppUnit build"              ${ENABLE_CPPUNIT})
poco_feature_status("CppUnit install"            ${ENABLE_INSTALL_CPPUNIT})
poco_feature_status("Encodings Compiler"         ${ENABLE_ENCODINGS_COMPILER})
