include(CheckCXXSourceCompiles)

# Get Quill version from include/quill/core/Attributes.h and store it as QUILL_VERSION
function(quill_extract_version)
    file(READ "${CMAKE_CURRENT_LIST_DIR}/include/quill/core/Attributes.h" file_contents)

    string(REGEX MATCH "#define QUILL_VERSION_MAJOR ([0-9]+)" _ "${file_contents}")
    if (NOT CMAKE_MATCH_COUNT EQUAL 1)
        message(FATAL_ERROR "Failed to extract major version number from quill/core/Attributes.h")
    endif ()
    set(version_major ${CMAKE_MATCH_1})

    string(REGEX MATCH "#define QUILL_VERSION_MINOR ([0-9]+)" _ "${file_contents}")
    if (NOT CMAKE_MATCH_COUNT EQUAL 1)
        message(FATAL_ERROR "Failed to extract minor version number from quill/core/Attributes.h")
    endif ()
    set(version_minor ${CMAKE_MATCH_1})

    string(REGEX MATCH "#define QUILL_VERSION_PATCH ([0-9]+)" _ "${file_contents}")
    if (NOT CMAKE_MATCH_COUNT EQUAL 1)
        message(FATAL_ERROR "Failed to extract patch version number from quill/core/Attributes.h")
    endif ()
    set(version_patch ${CMAKE_MATCH_1})

    set(QUILL_VERSION "${version_major}.${version_minor}.${version_patch}" PARENT_SCOPE)
endfunction()

# Define the function to set common compile options
function(set_common_compile_options target_name)
    cmake_parse_arguments(COMPILE_OPTIONS "" "VISIBILITY" "" ${ARGN})

    # Set default visibility to PRIVATE if not provided
    if (NOT DEFINED COMPILE_OPTIONS_VISIBILITY)
        set(COMPILE_OPTIONS_VISIBILITY PRIVATE)
    endif ()

    # These options apply to Quill's own build targets, including tests and examples.
    target_compile_options(${target_name} ${COMPILE_OPTIONS_VISIBILITY}
            # General warnings for GNU, AppleClang and Clang, but NOT for Clang on Windows
            $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:AppleClang>,$<AND:$<CXX_COMPILER_ID:Clang>,$<NOT:$<PLATFORM_ID:Windows>>>>:
            -Wall -Wextra -pedantic -Werror -Wredundant-decls -Wfloat-equal
            -Wshadow -Wsign-conversion -Wcast-align -Wcast-qual -Wdouble-promotion -Wnon-virtual-dtor
            -Wold-style-cast -Woverloaded-virtual -Wsuggest-override -Wundef -Wzero-as-null-pointer-constant
            >

            # Warnings that only GCC has
            $<$<CXX_COMPILER_ID:GNU>:
            -Wduplicated-branches -Wduplicated-cond -Wlogical-op
            >

            # GCC 12 to 15 also report it in the standard library
            $<$<AND:$<CXX_COMPILER_ID:GNU>,$<VERSION_GREATER_EQUAL:$<CXX_COMPILER_VERSION>,16>>:
            -Wnull-dereference
            >

            # -Wextra-semi is available from GCC 8, but NOT on Windows
            $<$<AND:$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>,$<AND:$<CXX_COMPILER_ID:GNU>,$<VERSION_GREATER_EQUAL:$<CXX_COMPILER_VERSION>,8.0>>>,$<NOT:$<PLATFORM_ID:Windows>>>:
            -Wextra-semi
            >

            # GCC-specific hardening and security flags, with the libstdc++ assertions that
            # distributions build their packages with
            $<$<AND:$<CXX_COMPILER_ID:GNU>,$<BOOL:${QUILL_ENABLE_GCC_HARDENING}>>:
            -fstack-protector-strong
            -fstack-clash-protection
            -Wformat
            -Werror=format-security
            -fcf-protection
            -Wdate-time
            -D_FORTIFY_SOURCE=2
            -D_GLIBCXX_ASSERTIONS
            >

            # GCC >= 7.1 specific: suppress PSABI warning
            $<$<AND:$<CXX_COMPILER_ID:GNU>,$<VERSION_GREATER_EQUAL:$<CXX_COMPILER_VERSION>,7.1>>:
            -Wno-psabi
            >

            # Clang specific options, but NOT on Windows
            $<$<AND:$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>,$<NOT:$<PLATFORM_ID:Windows>>>:
            -Wimplicit-int-float-conversion -Wdocumentation
            >

            # Disable C++20 extension warnings for Clang > 17, but NOT on Windows
            $<$<AND:$<CXX_COMPILER_ID:Clang>,$<VERSION_GREATER:$<CXX_COMPILER_VERSION>,17>,$<NOT:$<PLATFORM_ID:Windows>>>:
            -Wno-c++20-extensions
            >

            # Disable specific warning for Clang and AppleClang, but NOT on Windows
            $<$<AND:$<OR:$<CXX_COMPILER_ID:Clang>,$<CXX_COMPILER_ID:AppleClang>>,$<NOT:$<PLATFORM_ID:Windows>>>:
            -Wno-gnu-zero-variadic-macro-arguments
            >
    )

    # The options are spelled for the command line of the compiler: MSVC is true for cl and for
    # clang-cl, which take MSVC options, and false for GCC and for Clang with its GNU command line,
    # also on Windows. clang-cl ignores -fno-exceptions and -fno-rtti, and clang++ reads /W4 as a file
    if (MSVC)
        target_compile_options(${target_name} ${COMPILE_OPTIONS_VISIBILITY} /bigobj /WX /W4)

        # Unreachable code in the headers of an external {fmt}, which /external:W0 does not silence
        if (QUILL_FMT_EXTERNAL OR QUILL_FMT_EXTERNAL_HO)
            target_compile_options(${target_name} ${COMPILE_OPTIONS_VISIBILITY} /wd4702)
        endif ()
    endif ()

    if (QUILL_NO_EXCEPTIONS)
        # Add flags -fno-exceptions -fno-rtti to make sure we support them.
        # Note: for MSVC, /EHsc is stripped from CMAKE_CXX_FLAGS at the root
        # CMakeLists.txt scope (function-local string(REPLACE ...) would be a no-op).
        if (MSVC)
            target_compile_options(${target_name} ${COMPILE_OPTIONS_VISIBILITY}
                    /wd4702 /GR- /EHs-c- /D_HAS_EXCEPTIONS=0)
        elseif (CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
            target_compile_options(${target_name} ${COMPILE_OPTIONS_VISIBILITY} -fno-exceptions -fno-rtti)
        endif ()
    elseif (MSVC)
        # Additional MSVC specific options - only set for non-QUILL_NO_EXCEPTIONS builds
        target_compile_options(${target_name} ${COMPILE_OPTIONS_VISIBILITY} /EHsc)
    endif ()
endfunction()

# Checks that a program using std::atomic<uint64_t> links, with the libraries given after variable
function(check_cxx_atomics_available variable)
  # Link a program: a static library try-compile only archives the object, whatever it references.
  # A toolchain that cannot link at configure time can set the cache variable instead.
  set(CMAKE_TRY_COMPILE_TARGET_TYPE EXECUTABLE)
  set(CMAKE_REQUIRED_LIBRARIES ${ARGN})

  check_cxx_source_compiles("
    #include <atomic>
    #include <cstdint>
    std::atomic<uint64_t> counter;
    int main() {
      return counter.fetch_add(1) != 0;
    }" ${variable})
endfunction()
