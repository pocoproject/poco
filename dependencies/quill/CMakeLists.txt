cmake_minimum_required(VERSION 3.12...4.0)
# Quill - High-performance logging library
# Version: 15.0.0
# Source: https://github.com/odygrd/quill/releases/tag/v15.0.0

#-------------------------------------------------------------------------------------------------------
# Options
#-------------------------------------------------------------------------------------------------------

option(QUILL_NO_EXCEPTIONS "Enable this option to build without exception handling support." OFF)

option(QUILL_NO_THREAD_NAME_SUPPORT "Enable this option to disable thread names, for toolchains that do not support them. Android and old Windows versions do not need it." OFF)

option(QUILL_USE_SEQUENTIAL_THREAD_ID "Enable this option to use a sequential counter for thread IDs instead of OS-assigned thread IDs. Requires defining QUILL_DEFINE_SEQUENTIAL_THREAD_ID (from quill/Utility.h) in exactly one translation unit, except with the C++20 module, which defines it." OFF)

option(QUILL_DISABLE_NON_PREFIXED_MACROS "Enable this option to disable non-prefixed `LOG_*` macros, keeping only the `QUILL_LOG_*` macros to avoid conflicts with other logging libraries." OFF)

option(QUILL_DISABLE_FUNCTION_NAME "Disable the use of __FUNCTION__ in `LOG_*` macros when the function name is not needed." OFF)

option(QUILL_DETAILED_FUNCTION_NAME "Use detailed function name (__PRETTY_FUNCTION__ or __FUNCSIG__) instead of __FUNCTION__ in LOG_* macros" OFF)

option(QUILL_DISABLE_FILE_INFO "Disable the use of __FILE__ and __LINE__ in `LOG_*` macros when the file name and the line number are not needed." OFF)

option(QUILL_ENABLE_ASSERTIONS "Enable assertions in release builds. When disabled, assertions are only active in debug builds." OFF)

option(QUILL_FMT_EXTERNAL "Enable this option to use your compiled {fmt} 12 library, fmt::fmt, instead of the bundled {fmt}." OFF)

option(QUILL_FMT_EXTERNAL_HO "Enable this option to use your header-only {fmt} 12 library, fmt::fmt-header-only, instead of the bundled {fmt}." OFF)

option(QUILL_BUILD_EXAMPLES "Enable this option to build and install the examples. Set this to ON to include example projects in the build process and have them installed after configuring with CMake." OFF)

option(QUILL_BUILD_MODULE "Enable this option to build the experimental C++20 named module target." OFF)

option(QUILL_IMPORT_STD "Use import std in the experimental named module instead of standard C++ headers." OFF)

option(QUILL_BUILD_EXAMPLE_PROMETHEUS "Build the prometheus-cpp metric publishing example. Requires prometheus-cpp to be installed and findable via CMAKE_PREFIX_PATH." OFF)

option(QUILL_BUILD_TOOLS "Enable this option to build and install quill-cat, which prints the files of CompactFileSink." OFF)

option(QUILL_BUILD_TESTS "Enable this option to build the test suite." OFF)

option(QUILL_ENABLE_EXTENSIVE_TESTS "Enable extensive tests that may require more resources and are not suitable for hosted CI runners." OFF)

option(QUILL_BUILD_BENCHMARKS "Enable this option to build the benchmarks." OFF)
# The divisors of the benchmark workloads. 1 is the full workload.
set(QUILL_BENCHMARK_DIVISOR_HOT_PATH 1 CACHE STRING "Divide the iterations of the hot path latency benchmarks by this number. 1 is the full workload.")
set(QUILL_BENCHMARK_DIVISOR_BACKEND_THROUGHPUT 1 CACHE STRING "Divide the iterations of the backend throughput benchmarks by this number. 1 is the full workload.")
if (NOT QUILL_BENCHMARK_DIVISOR_HOT_PATH MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "QUILL_BENCHMARK_DIVISOR_HOT_PATH must be a positive integer, 1 is the full workload.")
endif ()
if (NOT QUILL_BENCHMARK_DIVISOR_BACKEND_THROUGHPUT MATCHES "^[1-9][0-9]*$")
    message(FATAL_ERROR "QUILL_BENCHMARK_DIVISOR_BACKEND_THROUGHPUT must be a positive integer, 1 is the full workload.")
endif ()

option(QUILL_SANITIZE_ADDRESS "Enable AddressSanitizer (ASan) for memory error detection in tests." OFF)

option(QUILL_SANITIZE_THREAD "Enable ThreadSanitizer (TSan) for detecting thread-related issues in tests. Note: Using this option with non-Clang compilers may produce false positives." OFF)

option(QUILL_BUILD_FUZZING "Enable fuzzing with libFuzzer, AddressSanitizer, and UndefinedBehaviorSanitizer. Requires Clang compiler." OFF)

option(QUILL_CODE_COVERAGE "Enable code coverage analysis during the build." OFF)

option(QUILL_USE_VALGRIND "Use Valgrind as the default memory checking tool in CTest. Valgrind must be installed." OFF)

option(QUILL_ENABLE_INSTALL "Enable the CMake install target when Quill is not the master project." OFF)

option(QUILL_DOCS_GEN "Generate documentation during the build process." OFF)

option(QUILL_ENABLE_TIME_TRACE "Enable -ftime-trace to generate compile-time profiling data. Requires Clang." OFF)

# Internal option
set(QUILL_ENABLE_GCC_HARDENING OFF CACHE INTERNAL "")

#-------------------------------------------------------------------------------------------------------
# Determine if quill is built as a subproject (using add_subdirectory) or if it is the master project.
#-------------------------------------------------------------------------------------------------------
set(QUILL_MASTER_PROJECT FALSE CACHE BOOL "Master Project" FORCE)
if (CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(QUILL_MASTER_PROJECT TRUE CACHE BOOL "Master Project" FORCE)
endif ()

#-------------------------------------------------------------------------------------------------------
# Custom cmake functions
#-------------------------------------------------------------------------------------------------------
# Before project(), which needs the version: relative to this file, as PROJECT_SOURCE_DIR is still
# the directory of a parent project or unset
set(CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake" ${CMAKE_MODULE_PATH})
include(QuillUtils)

#-------------------------------------------------------------------------------------------------------
# Resolve version
#-------------------------------------------------------------------------------------------------------
quill_extract_version()
project(quill VERSION ${QUILL_VERSION} LANGUAGES CXX)

#-------------------------------------------------------------------------------------------------------
# Set default build to release, unless the build type is the one of a parent project
#-------------------------------------------------------------------------------------------------------
if (QUILL_MASTER_PROJECT AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build" FORCE)
endif ()

#---------------------------------------------------------------------------------------
# Compiler config
#---------------------------------------------------------------------------------------
if (NOT CMAKE_CXX_STANDARD)
    # If CMAKE_CXX_STANDARD is not set, build Quill's own targets as C++20. C++17 is still supported:
    # set CMAKE_CXX_STANDARD to 17 to use it
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
elseif (CMAKE_CXX_STANDARD LESS 17)
    # If CMAKE_CXX_STANDARD is set but less than 17, issue a fatal error
    message(FATAL_ERROR "Quill requires at least C++17. Please set CMAKE_CXX_STANDARD to 17 or higher.")
endif ()

#-------------------------------------------------------------------------------------------------------
# Required Packages
#-------------------------------------------------------------------------------------------------------
find_package(Threads REQUIRED)

if (QUILL_BUILD_TESTS)
    enable_testing()

    if (QUILL_USE_VALGRIND)
        # find valgrind
        find_program(MEMORYCHECK_COMMAND NAMES valgrind)
        if (NOT MEMORYCHECK_COMMAND)
            message(WARNING "Valgrind not found")
        endif ()

        # Keep test executables' replacement new/delete active for allocation-failure injection.
        set(MEMORYCHECK_COMMAND_OPTIONS "--tool=memcheck --soname-synonyms=somalloc=nouserintercepts --leak-check=full --leak-resolution=med --show-leak-kinds=all --track-origins=yes --vgdb=no --fair-sched=yes")

        # add memcheck test action to ctest
        include(CTest)
    endif ()
endif ()

# Error out if QUILL_ENABLE_EXTENSIVE_TESTS is ON but QUILL_BUILD_TESTS is OFF
if (QUILL_ENABLE_EXTENSIVE_TESTS AND NOT QUILL_BUILD_TESTS)
    message(FATAL_ERROR "QUILL_ENABLE_EXTENSIVE_TESTS requires QUILL_BUILD_TESTS to be enabled. Please enable QUILL_BUILD_TESTS.")
endif ()

#-------------------------------------------------------------------------------------------------------
# Log Info
#-------------------------------------------------------------------------------------------------------
if (QUILL_MASTER_PROJECT)
    option(QUILL_VERBOSE_MAKEFILE "Enable verbose output for makefiles when Quill is the master project. This provides detailed information about the build process." OFF)
    message(STATUS "CMAKE_BUILD_TYPE: " ${CMAKE_BUILD_TYPE})
    message(STATUS "QUILL_VERSION: ${QUILL_VERSION}")
endif ()

message(STATUS "QUILL_NO_EXCEPTIONS: " ${QUILL_NO_EXCEPTIONS})
message(STATUS "QUILL_NO_THREAD_NAME_SUPPORT: " ${QUILL_NO_THREAD_NAME_SUPPORT})
message(STATUS "QUILL_USE_SEQUENTIAL_THREAD_ID: " ${QUILL_USE_SEQUENTIAL_THREAD_ID})
message(STATUS "QUILL_DISABLE_NON_PREFIXED_MACROS: " ${QUILL_DISABLE_NON_PREFIXED_MACROS})
message(STATUS "QUILL_DISABLE_FUNCTION_NAME: " ${QUILL_DISABLE_FUNCTION_NAME})
message(STATUS "QUILL_DETAILED_FUNCTION_NAME: " ${QUILL_DETAILED_FUNCTION_NAME})
message(STATUS "QUILL_DISABLE_FILE_INFO: " ${QUILL_DISABLE_FILE_INFO})
message(STATUS "QUILL_ENABLE_ASSERTIONS: " ${QUILL_ENABLE_ASSERTIONS})
message(STATUS "QUILL_FMT_EXTERNAL: " ${QUILL_FMT_EXTERNAL})
message(STATUS "QUILL_FMT_EXTERNAL_HO: " ${QUILL_FMT_EXTERNAL_HO})
message(STATUS "QUILL_ENABLE_INSTALL: " ${QUILL_ENABLE_INSTALL})
message(STATUS "QUILL_BUILD_MODULE: " ${QUILL_BUILD_MODULE})
message(STATUS "QUILL_IMPORT_STD: " ${QUILL_IMPORT_STD})

#---------------------------------------------------------------------------------------
# Verbose make file option
#---------------------------------------------------------------------------------------
if (QUILL_VERBOSE_MAKEFILE)
    set(CMAKE_VERBOSE_MAKEFILE TRUE CACHE BOOL "Verbose output" FORCE)
endif ()

# Strip MSVC default /EHsc when building without exceptions so that /EHs-c- is not
# silently overridden. Must happen at directory scope; doing this inside a function
# would be a no-op because CMAKE_CXX_FLAGS assignments would not escape the function.
# MSVC is also true for clang-cl, whose default flags have /EHsc as well.
if (QUILL_NO_EXCEPTIONS AND MSVC)
    string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
endif ()

# address and undefined behaviour sanitizer flags. A finding of either ends the program with an
# error: the undefined behaviour sanitizer reports and carries on by default, which a test passes
if (QUILL_SANITIZE_ADDRESS)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g")
endif ()

# thread sanitizer flags
if (QUILL_SANITIZE_THREAD)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=thread -fno-omit-frame-pointer -g")
endif ()

# Append extra options for gcov coverage; the Clang options are set on the quill target below.
# Atomic counters keep the counts of code that several threads run exact.
if (QUILL_CODE_COVERAGE AND NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -O0 -fno-omit-frame-pointer -g -fprofile-arcs -ftest-coverage -fprofile-update=atomic")
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -fprofile-arcs -ftest-coverage")
elseif (QUILL_CODE_COVERAGE AND MSVC)
    # clang-cl names the profile runtime in each object file; the linker needs its directory
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" /clang:-print-runtime-dir
            OUTPUT_VARIABLE QUILL_CLANG_RUNTIME_DIR OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} \"/LIBPATH:${QUILL_CLANG_RUNTIME_DIR}\"")
    set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} \"/LIBPATH:${QUILL_CLANG_RUNTIME_DIR}\"")
endif ()

# Clang -ftime-trace for compile-time profiling
if (QUILL_ENABLE_TIME_TRACE)
    if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -ftime-trace")
    else ()
        message(WARNING "QUILL_ENABLE_TIME_TRACE is only supported with Clang. Ignoring.")
    endif ()
endif ()

if (QUILL_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif ()

# A test runs quill-cat, which needs exceptions
if ((QUILL_BUILD_TOOLS OR QUILL_BUILD_TESTS) AND NOT QUILL_NO_EXCEPTIONS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tools)
    add_subdirectory(tools)
endif ()

if (QUILL_BUILD_TESTS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/test)
    add_subdirectory(test)
endif ()

if (QUILL_BUILD_FUZZING)
    if (NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "QUILL_BUILD_FUZZING requires Clang compiler")
    endif ()
    
    add_subdirectory(fuzz)
endif ()

# library name
set(TARGET_NAME quill)

# header files
set(HEADER_FILES
        include/quill/backend/ArgsEncoder.h
        include/quill/backend/BackendManager.h
        include/quill/backend/BackendMdcState.h
        include/quill/backend/BackendOptions.h
        include/quill/backend/BackendUtilities.h
        include/quill/backend/BackendWorker.h
        include/quill/backend/BackendWorkerLock.h
        include/quill/backend/BacktraceStorage.h
        include/quill/backend/CompactLogFormat.h
        include/quill/backend/FrontendDefinitions.h
        include/quill/backend/ManualBackendWorker.h
        include/quill/backend/MessageArena.h
        include/quill/backend/MessageFormat.h
        include/quill/backend/NamedArgsFormat.h
        include/quill/backend/NamedArgsTemplate.h
        include/quill/backend/NamedArgsTemplateCache.h
        include/quill/backend/PatternFormatter.h
        include/quill/backend/RdtscClock.h
        include/quill/backend/SignalHandler.h
        include/quill/backend/SignalHandlerFlush.h
        include/quill/backend/StringFromTime.h
        include/quill/backend/ThreadUtilities.h
        include/quill/backend/TimestampFormatter.h
        include/quill/backend/TransitEvent.h
        include/quill/backend/TransitEventBuffer.h
        include/quill/backend/Utf8Conv.h

        include/quill/bundled/ExternalFmt.h
        include/quill/bundled/fmt/args.h
        include/quill/bundled/fmt/base.h
        include/quill/bundled/fmt/chrono.h
        include/quill/bundled/fmt/color.h
        include/quill/bundled/fmt/compile.h
        include/quill/bundled/fmt/format-inl.h
        include/quill/bundled/fmt/format.h
        include/quill/bundled/fmt/os.h
        include/quill/bundled/fmt/ostream.h
        include/quill/bundled/fmt/printf.h
        include/quill/bundled/fmt/ranges.h
        include/quill/bundled/fmt/std.h
        include/quill/bundled/fmt/xchar.h

        include/quill/core/Attributes.h
        include/quill/core/BoundedSPSCQueue.h
        include/quill/core/BufferUtilities.h
        include/quill/core/ByteScan.h
        include/quill/core/ChronoTimeUtils.h
        include/quill/core/ClockSource.h
        include/quill/core/Codec.h
        include/quill/core/Common.h
        include/quill/core/DynamicFormatArgStore.h
        include/quill/core/Filesystem.h
        include/quill/core/FrontendOptions.h
        include/quill/core/InlinedVector.h
        include/quill/core/LoggerBase.h
        include/quill/core/LoggerManager.h
        include/quill/core/LogLevel.h
        include/quill/core/MacroMetadata.h
        include/quill/core/MathUtilities.h
        include/quill/core/Metric.h
        include/quill/core/MetricManager.h
        include/quill/core/PatternFormatterOptions.h
        include/quill/core/QuillError.h
        include/quill/core/Rdtsc.h
        include/quill/core/SinkManager.h
        include/quill/core/SourceLocation.h
        include/quill/core/Spinlock.h
        include/quill/core/ThreadContextManager.h
        include/quill/core/ThreadPrimitives.h
        include/quill/core/TimeUtilities.h
        include/quill/core/UnboundedSPSCQueue.h

        include/quill/filters/Filter.h

        include/quill/sinks/AndroidSink.h
        include/quill/sinks/BinaryRecord.h
        include/quill/sinks/CompactFileSink.h
        include/quill/sinks/ConsoleSink.h
        include/quill/sinks/FileSink.h
        include/quill/sinks/JsonSink.h
        include/quill/sinks/LogfmtSink.h
        include/quill/sinks/LogRecord.h
        include/quill/sinks/MetricRecord.h
        include/quill/sinks/metrics/PrometheusSink.h
        include/quill/sinks/NullSink.h
        include/quill/sinks/QtSink.h
        include/quill/sinks/RotatingCompactFileSink.h
        include/quill/sinks/RotatingFileSink.h
        include/quill/sinks/RotatingJsonFileSink.h
        include/quill/sinks/RotatingSink.h
        include/quill/sinks/Sink.h
        include/quill/sinks/StreamSink.h
        include/quill/sinks/SyslogSink.h
        include/quill/sinks/SystemdSink.h
        include/quill/sinks/WindowsDebuggerSink.h
        include/quill/sinks/WindowsEventLogSink.h

        include/quill/std/Array.h
        include/quill/std/Atomic.h
        include/quill/std/Bitset.h
        include/quill/std/Chrono.h
        include/quill/std/Complex.h
        include/quill/std/Deque.h
        include/quill/std/detail/SequenceCodec.h
        include/quill/std/Expected.h
        include/quill/std/FilesystemPath.h
        include/quill/std/ForwardList.h
        include/quill/std/List.h
        include/quill/std/Map.h
        include/quill/std/Optional.h
        include/quill/std/Pair.h
        include/quill/std/Set.h
        include/quill/std/Span.h
        include/quill/std/Stacktrace.h
        include/quill/std/SystemError.h
        include/quill/std/ThreadId.h
        include/quill/std/Tuple.h
        include/quill/std/UnorderedMap.h
        include/quill/std/UnorderedSet.h
        include/quill/std/Variant.h
        include/quill/std/Vector.h
        include/quill/std/WideString.h

        include/quill/Backend.h
        include/quill/BackendTscClock.h
        include/quill/BinaryDataDeferredFormatCodec.h
        include/quill/BinaryWriter.h
        include/quill/CompactLogReader.h
        include/quill/CsvWriter.h
        include/quill/DeferredFormatCodec.h
        include/quill/DirectFormatCodec.h
        include/quill/Frontend.h
        include/quill/HelperMacros.h
        include/quill/LogFunctions.h
        include/quill/Logger.h
        include/quill/LogMacros.h
        include/quill/MemberwiseCodec.h
        include/quill/PcapWriter.h
        include/quill/SimpleSetup.h
        include/quill/StopWatch.h
        include/quill/StringRef.h
        include/quill/UserClockSource.h
        include/quill/Utility.h
)

# Add as a library
add_library(${TARGET_NAME} INTERFACE)
add_library(${TARGET_NAME}::${TARGET_NAME} ALIAS ${TARGET_NAME})
target_compile_features(${TARGET_NAME} INTERFACE cxx_std_17)

if (QUILL_NO_EXCEPTIONS)
    target_compile_definitions(${TARGET_NAME} INTERFACE -DQUILL_NO_EXCEPTIONS)
endif ()

if (QUILL_NO_THREAD_NAME_SUPPORT)
    target_compile_definitions(${TARGET_NAME} INTERFACE -DQUILL_NO_THREAD_NAME_SUPPORT)
endif ()

if (QUILL_USE_SEQUENTIAL_THREAD_ID)
    target_compile_definitions(${TARGET_NAME} INTERFACE -DQUILL_USE_SEQUENTIAL_THREAD_ID)
endif ()

if (QUILL_DISABLE_NON_PREFIXED_MACROS)
    target_compile_definitions(${TARGET_NAME} INTERFACE -DQUILL_DISABLE_NON_PREFIXED_MACROS)
endif ()

if (QUILL_DISABLE_FUNCTION_NAME)
    target_compile_definitions(${TARGET_NAME} INTERFACE -DQUILL_DISABLE_FUNCTION_NAME)
endif ()

if (QUILL_DETAILED_FUNCTION_NAME)
    target_compile_definitions(${TARGET_NAME} INTERFACE -DQUILL_DETAILED_FUNCTION_NAME)
endif ()

if (QUILL_DISABLE_FILE_INFO)
    target_compile_definitions(${TARGET_NAME} INTERFACE -DQUILL_DISABLE_FILE_INFO)
endif ()

if (QUILL_ENABLE_ASSERTIONS)
    target_compile_definitions(${TARGET_NAME} INTERFACE -DQUILL_ENABLE_ASSERTIONS)
endif ()

if (CMAKE_VERSION VERSION_GREATER_EQUAL 3.19)
    # cmake prior to 3.19 does not support target_sources for interface libraries
    target_sources(${TARGET_NAME} PRIVATE ${HEADER_FILES})
endif ()

# Link dependencies
# Let the toolchain select the C runtime; mixing MinGW's MSVCRT and UCRT is unsafe.
target_link_libraries(${TARGET_NAME} INTERFACE Threads::Threads)

# std::atomic<uint64_t> needs libatomic on some 32-bit targets, e.g. ARMv5 (Debian armel)
check_cxx_atomics_available(QUILL_HAVE_CXX_ATOMIC)
if (NOT QUILL_HAVE_CXX_ATOMIC)
    # Link libatomic only when it is what the program was missing
    check_cxx_atomics_available(QUILL_HAVE_CXX_ATOMIC_WITH_LIBATOMIC atomic)
    if (QUILL_HAVE_CXX_ATOMIC_WITH_LIBATOMIC)
        target_link_libraries(${TARGET_NAME} INTERFACE atomic)
        set(QUILL_ATOMIC_LIBS "-latomic")
    endif ()
endif ()

# The exported link dependency follows the installing compiler.
# GCC 8 needs an install built with it.
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9.0)
    target_link_libraries(${TARGET_NAME} INTERFACE stdc++fs)
endif ()

# Add include directories for this library
target_include_directories(${TARGET_NAME}
        INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

# Expose the formatter independently of Quill's logging dependencies and options.
add_library(fmtquill INTERFACE)
add_library(quill::fmtquill ALIAS fmtquill)
target_compile_features(fmtquill INTERFACE cxx_std_17)
target_include_directories(fmtquill INTERFACE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

if (QUILL_FMT_EXTERNAL AND QUILL_FMT_EXTERNAL_HO)
    message(FATAL_ERROR "QUILL_FMT_EXTERNAL and QUILL_FMT_EXTERNAL_HO are mutually exclusive.")
elseif (QUILL_FMT_EXTERNAL)
    set(QUILL_FMT_TARGET fmt::fmt)
    set(QUILL_PKGCONFIG_FMT_REQUIRES "Requires: fmt >= 12, fmt < 13")
    set(QUILL_PKGCONFIG_FMT_CFLAGS "-DQUILL_FMT_EXTERNAL")
elseif (QUILL_FMT_EXTERNAL_HO)
    set(QUILL_FMT_TARGET fmt::fmt-header-only)
    # pkg-config adds the include directory of a private requirement, but not its library
    set(QUILL_PKGCONFIG_FMT_REQUIRES "Requires.private: fmt >= 12, fmt < 13")
    set(QUILL_PKGCONFIG_FMT_CFLAGS "-DQUILL_FMT_EXTERNAL -DFMT_HEADER_ONLY")
endif ()

if (QUILL_FMT_TARGET)
    if (NOT TARGET ${QUILL_FMT_TARGET})
        find_package(fmt 12 CONFIG REQUIRED)
    endif ()

    # The headers in include/quill/bundled/fmt then include the {fmt} of this target
    foreach (target ${TARGET_NAME} fmtquill)
        target_compile_definitions(${target} INTERFACE -DQUILL_FMT_EXTERNAL)
        target_link_libraries(${target} INTERFACE ${QUILL_FMT_TARGET})
    endforeach ()
endif ()

# Compiler options
target_compile_options(${TARGET_NAME} INTERFACE
        $<$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>:-Wno-gnu-zero-variadic-macro-arguments>)

if (QUILL_CODE_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    # Source-based coverage of every target that uses Quill, read by llvm-profdata and llvm-cov.
    # A program or shared library writes the counts of each of its runs to
    # <build dir>/profiles/<target>-*.profraw, so that each binary can be read with its own
    # counts; a static library is counted in the program that links it. A header function that a
    # file includes but never calls gets no record: Clang would map its whole body as one block,
    # so its comments and inactive #if branches would count as missed lines.
    set(QUILL_COVERAGE_IS_STATIC
            "$<OR:$<STREQUAL:$<TARGET_PROPERTY:TYPE>,STATIC_LIBRARY>,$<STREQUAL:$<TARGET_PROPERTY:TYPE>,OBJECT_LIBRARY>>")
    set(QUILL_COVERAGE_PROFILE "${CMAKE_BINARY_DIR}/profiles/$<TARGET_PROPERTY:NAME>-%4m.profraw")
    target_compile_options(${TARGET_NAME} INTERFACE
            "$<BUILD_INTERFACE:$<IF:${QUILL_COVERAGE_IS_STATIC},-fprofile-instr-generate,-fprofile-instr-generate=${QUILL_COVERAGE_PROFILE}>>"
            "$<BUILD_INTERFACE:-fcoverage-mapping>"
            "$<BUILD_INTERFACE:-fprofile-update=atomic>"
            "$<BUILD_INTERFACE:SHELL:-mllvm -limited-coverage-experimental=true>")
    if (NOT MSVC)
        # Every program and shared library that uses Quill links the profile runtime
        target_link_libraries(${TARGET_NAME} INTERFACE "$<BUILD_INTERFACE:-fprofile-instr-generate>")
    endif ()
endif ()

if (QUILL_BUILD_MODULE)
    if (CMAKE_VERSION VERSION_LESS 3.28)
        message(FATAL_ERROR "QUILL_BUILD_MODULE requires CMake 3.28 or newer.")
    endif ()

    if (CMAKE_CXX_STANDARD LESS 20)
        message(FATAL_ERROR "QUILL_BUILD_MODULE requires CMAKE_CXX_STANDARD to be 20 or higher.")
    endif ()

    if (WIN32)
        # A module exports no DLL symbols: with BUILD_SHARED_LIBS=ON, a DLL would have no import library
        add_library(quill_module STATIC)
    else ()
        add_library(quill_module)
    endif ()
    add_library(quill::quill_module ALIAS quill_module)

    target_sources(quill_module
            PUBLIC
            FILE_SET CXX_MODULES
            BASE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}
            FILES src/quill.cc)

    target_link_libraries(quill_module PUBLIC ${TARGET_NAME})
    target_compile_features(quill_module PUBLIC cxx_std_20)
    target_compile_definitions(quill_module INTERFACE QUILL_USE_MODULE=)
    set_target_properties(quill_module PROPERTIES CXX_SCAN_FOR_MODULES ON)

    if (QUILL_IMPORT_STD)
        if (CMAKE_VERSION VERSION_LESS 4.5)
            message(FATAL_ERROR "QUILL_IMPORT_STD requires CMake 4.5 or newer.")
        endif ()

        target_compile_definitions(quill_module PRIVATE QUILL_IMPORT_STD)
    endif ()

    if (QUILL_NO_EXCEPTIONS)
        # The module and its importers must agree on exception and RTTI support. MSVC is true for
        # cl and clang-cl, which take MSVC options, see set_common_compile_options()
        if (MSVC)
            target_compile_options(quill_module PUBLIC /GR- /EHs-c- /D_HAS_EXCEPTIONS=0)
        elseif (CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
            target_compile_options(quill_module PUBLIC -fno-exceptions -fno-rtti)
        endif ()
    endif ()

    if (QUILL_BUILD_TESTS AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/test/module)
        add_subdirectory(test/module)
    endif ()
endif ()

if (QUILL_BUILD_EXAMPLES)
    # The examples install to CMAKE_INSTALL_BINDIR, which CMake 3.12 and 3.13 require to be set
    include(GNUInstallDirs)
    add_subdirectory(examples)
    add_subdirectory(docs/snippets)
endif ()

# Install
if (QUILL_MASTER_PROJECT OR QUILL_ENABLE_INSTALL)
    # ---- Install ---- #
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)

    set(version_config ${PROJECT_BINARY_DIR}/quill-config-version.cmake)
    set(project_config ${PROJECT_BINARY_DIR}/quill-config.cmake)
    set(pkgconfig ${PROJECT_BINARY_DIR}/quill.pc)
    set(targets_export_name quill-targets)

    set(QUILL_CMAKE_DIR ${CMAKE_INSTALL_LIBDIR}/cmake/quill CACHE STRING
            "Installation directory for cmake files, relative to ${CMAKE_INSTALL_PREFIX}.")

    set(QUILL_LIB_DIR ${CMAKE_INSTALL_LIBDIR} CACHE STRING
            "Installation directory for libraries, relative to ${CMAKE_INSTALL_PREFIX}.")

    set(QUILL_INC_DIR ${CMAKE_INSTALL_INCLUDEDIR} CACHE STRING
            "Installation directory for include files, relative to ${CMAKE_INSTALL_PREFIX}.")

    set(QUILL_PKGCONFIG_DIR ${CMAKE_INSTALL_LIBDIR}/pkgconfig CACHE STRING
            "Installation directory for pkgconfig (.pc) files, relative to ${CMAKE_INSTALL_PREFIX}.")
    # install(FILES) converts backslashes to slashes. Use the same path in install(CODE).
    string(REPLACE "\\" "/" QUILL_PKGCONFIG_DIR "${QUILL_PKGCONFIG_DIR}")

    # Use the thread lib flag that find_package(Threads) resolved for this platform
    # (e.g. -pthread on FreeBSD, -lpthread on older Linux, empty where pthread is in libc).
    if (WIN32)
        set(QUILL_PTHREAD_LIBS "")
    else ()
        set(QUILL_PTHREAD_LIBS "${CMAKE_THREAD_LIBS_INIT}")
    endif ()

    # The include directory of quill.pc. Under the prefix it is given relative to the .pc file, so
    # that the package can be installed to another prefix with cmake --install --prefix.
    # pkg-config reads a backslash as an escape, so the separators are slashes
    string(REPLACE "\\" "/" quill_pkgconfig_inc_dir "${QUILL_INC_DIR}")
    set(QUILL_PKGCONFIG_CFLAGS "-I\"\${includedir}\"")
    if (IS_ABSOLUTE "${quill_pkgconfig_inc_dir}")
        set(QUILL_PKGCONFIG_INCLUDEDIR "${quill_pkgconfig_inc_dir}")
    elseif (IS_ABSOLUTE "${QUILL_PKGCONFIG_DIR}")
        # Only the headers move with --prefix. Resolve their prefix when CMake installs the file.
        set(QUILL_PKGCONFIG_INCLUDEDIR "\${CMAKE_INSTALL_PREFIX}/${quill_pkgconfig_inc_dir}")
    else ()
        file(RELATIVE_PATH quill_pkgconfig_to_include "${CMAKE_INSTALL_PREFIX}/${QUILL_PKGCONFIG_DIR}"
                "${CMAKE_INSTALL_PREFIX}/${quill_pkgconfig_inc_dir}")
        set(QUILL_PKGCONFIG_INCLUDEDIR "\${pcfiledir}/${quill_pkgconfig_to_include}")

        # pkgconf on Windows escapes the spaces of pcfiledir, and quotes would keep the escapes
        if (WIN32 AND NOT quill_pkgconfig_to_include MATCHES " ")
            set(QUILL_PKGCONFIG_CFLAGS "-I\${includedir}")
        endif ()
    endif ()

    # Generate pkgconfig
    configure_file(
            "${CMAKE_CURRENT_LIST_DIR}/cmake/quill.pc.in"
            "${pkgconfig}"
            @ONLY)

    install(FILES "${pkgconfig}" DESTINATION "${QUILL_PKGCONFIG_DIR}")
    if (IS_ABSOLUTE "${QUILL_PKGCONFIG_DIR}" AND NOT IS_ABSOLUTE "${QUILL_INC_DIR}")
        # Keep CMake's normal installation permissions, manifest and absolute-destination checks.
        string(CONFIGURE [[
            file(READ "@pkgconfig@" quill_pc_contents)
            string(REPLACE "\${CMAKE_INSTALL_PREFIX}" "${CMAKE_INSTALL_PREFIX}"
                    quill_pc_contents "${quill_pc_contents}")
            set(quill_pc_destination "$ENV{DESTDIR}@QUILL_PKGCONFIG_DIR@/quill.pc")
            # CMAKE_INSTALL_MODE can install the template as a symlink. Only this installation
            # receives the resolved prefix, so replace the link before writing its contents.
            if (IS_SYMLINK "${quill_pc_destination}")
                file(REMOVE "${quill_pc_destination}")
                configure_file("@pkgconfig@" "${quill_pc_destination}" COPYONLY)
            endif ()
            file(WRITE "${quill_pc_destination}" "${quill_pc_contents}")
        ]] quill_pkgconfig_install_code @ONLY)
        install(CODE "${quill_pkgconfig_install_code}")
    endif ()

    # Generate the version, config and target files into the build directory.
    # Installed packages also satisfy requests for older versions.
    write_basic_package_version_file(
            ${version_config}
            VERSION ${QUILL_VERSION}
            COMPATIBILITY AnyNewerVersion)

    configure_package_config_file(
            ${CMAKE_CURRENT_LIST_DIR}/cmake/quill-config.cmake.in
            ${project_config}
            INSTALL_DESTINATION ${QUILL_CMAKE_DIR})

    # Install version, config files
    install(FILES ${project_config} ${version_config}
            DESTINATION ${QUILL_CMAKE_DIR})

    # Install the headers
    install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/include/quill DESTINATION ${QUILL_INC_DIR})

    # Install the source of quill-cat, for users to compile
    if (EXISTS ${CMAKE_CURRENT_LIST_DIR}/tools/quill_cat.cpp)
        install(FILES ${CMAKE_CURRENT_LIST_DIR}/tools/quill_cat.cpp DESTINATION ${CMAKE_INSTALL_DATADIR}/quill)
    endif ()

    # Install the library
    install(TARGETS ${TARGET_NAME} fmtquill EXPORT ${targets_export_name}
            LIBRARY DESTINATION ${QUILL_LIB_DIR}
            ARCHIVE DESTINATION ${QUILL_LIB_DIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
            INCLUDES DESTINATION ${QUILL_INC_DIR})

    # Export the library
    install(EXPORT ${targets_export_name} DESTINATION ${QUILL_CMAKE_DIR}
            NAMESPACE quill::)
endif ()

# ---- Packaging ---- #
# CPack writes its configuration to the top-level build directory, which is a parent project's
if (QUILL_MASTER_PROJECT)
    set(CPACK_GENERATOR ZIP)
    set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY 0)
    set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR}" "${PROJECT_NAME}" ALL .)
    set(CPACK_PROJECT_URL "https://github.com/odygrd/quill")
    set(CPACK_PACKAGE_VENDOR "Odysseas Georgoudis")
    set(CPACK_PACKAGE_CONTACT "Odysseas Georgoudis <odygrd@hotmail.com>")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Asynchronous Low Latency C++ Logging Library")
    set(CPACK_PACKAGE_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
    set(CPACK_PACKAGE_VERSION_MINOR ${PROJECT_VERSION_MINOR})
    set(CPACK_PACKAGE_VERSION_PATCH ${PROJECT_VERSION_PATCH})
    set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}.${PROJECT_VERSION_PATCH})
    set(CPACK_PACKAGE_RELOCATABLE ON)
    set(CPACK_RPM_PACKAGE_LICENSE "MIT")
    set(CPACK_RPM_PACKAGE_GROUP "System Environment/Libraries")
    set(CPACK_RPM_PACKAGE_URL ${CPACK_PROJECT_URL})
    set(CPACK_RPM_PACKAGE_DESCRIPTION "Asynchronous Low Latency C++ Logging Library")
    include(CPack)
endif ()

if (QUILL_DOCS_GEN)
    if (NOT QUILL_BUILD_EXAMPLES)
        message(FATAL_ERROR "QUILL_DOCS_GEN requires QUILL_BUILD_EXAMPLES to be ON. Please enable QUILL_BUILD_EXAMPLES.")
    endif ()

    add_subdirectory(docs)
endif ()
