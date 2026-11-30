# Expat XML parser library
# Version: 2.11.0
# Source: https://github.com/libexpat/libexpat/releases/tag/R_2_11_0

if(POCO_UNBUNDLED)
	if (ENABLE_XML)
		# 2.4 added the billion laughs protection that Poco::XML exposes.
		find_package(EXPAT 2.4 REQUIRED)
		set_target_properties(EXPAT::EXPAT PROPERTIES IMPORTED_GLOBAL TRUE)
	endif()
else()
	# Core sources -- exclude the per-entropy-source random_*.c files;
	# those are added conditionally below to mirror the upstream
	# CMakeLists gating (see expat-2.8.1/CMakeLists.txt).
	# xmltok_impl.c/xmltok_ns.c guard themselves with #ifdef XML_TOK_IMPL_C/
	# XML_TOK_NS_C and compile to an empty translation unit standalone, so
	# they need no exclusion. xcs.c (2.10+, replaces the #include-only
	# xcsinc.c) is a regular translation unit.
	file(GLOB SRCS_G "src/*.c")
	list(FILTER SRCS_G EXCLUDE REGEX "/random_.*\\.c$")
	POCO_SOURCES(SRCS expat ${SRCS_G})

	# Headers
	file(GLOB_RECURSE HDRS_G "src/*.h")
	POCO_HEADERS(SRCS expat ${HDRS_G})

	# Platform-specific entropy source for Expat's hash salt generation.
	# Each random_*.c file is only meaningful when its corresponding
	# HAVE_* macro is defined; compiling otherwise yields undefined
	# symbols (e.g. SYS_getrandom on macOS).
	set(_BUNDLED_EXPAT_RANDOM_SRCS "")
	if(WIN32)
		# Windows uses rand_s() by default
		list(APPEND _BUNDLED_EXPAT_RANDOM_SRCS src/random_rand_s.c)
	elseif(APPLE OR CMAKE_SYSTEM_NAME MATCHES ".*BSD")
		list(APPEND _BUNDLED_EXPAT_RANDOM_SRCS src/random_arc4random_buf.c)
	elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		list(APPEND _BUNDLED_EXPAT_RANDOM_SRCS src/random_getrandom.c)
	elseif(UNIX)
		list(APPEND _BUNDLED_EXPAT_RANDOM_SRCS src/random_dev_urandom.c)
	endif()

	# NOTE: We use object library to be able to link it with static or shared libraries
	add_library(_BUNDLED_EXPAT OBJECT EXCLUDE_FROM_ALL ${SRCS} ${_BUNDLED_EXPAT_RANDOM_SRCS})

	set_property(TARGET _BUNDLED_EXPAT PROPERTY POSITION_INDEPENDENT_CODE ON)

	# Expat 2.11.0 restored -fno-strict-aliasing in its own build systems and
	# recommends it to embedders: known strict aliasing violations that
	# -Wstrict-aliasing=3 does not detect risk miscompilation at -O2/-O3.
	if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
		target_compile_options(_BUNDLED_EXPAT PRIVATE -fno-strict-aliasing)
	endif()

	# Match each entropy source file with the macro its body checks for.
	if(WIN32)
		# random_rand_s.c body is unconditional
	elseif(APPLE OR CMAKE_SYSTEM_NAME MATCHES ".*BSD")
		target_compile_definitions(_BUNDLED_EXPAT PRIVATE HAVE_ARC4RANDOM_BUF)
	elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
		target_compile_definitions(_BUNDLED_EXPAT PRIVATE HAVE_GETRANDOM)
	elseif(UNIX)
		target_compile_definitions(_BUNDLED_EXPAT PRIVATE XML_DEV_URANDOM)
	endif()

	target_compile_definitions(_BUNDLED_EXPAT
		PUBLIC XML_DTD XML_STATIC
		PRIVATE XML_NS HAVE_EXPAT_CONFIG_H
	)

	target_include_directories(_BUNDLED_EXPAT
		PUBLIC
			$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
	)

	add_library(EXPAT::EXPAT ALIAS _BUNDLED_EXPAT)
endif()
