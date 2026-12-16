# Sources
file(GLOB SRCS_G "src/*.cpp")
POCO_SOURCES_AUTO(TEST_SRCS ${SRCS_G})

# Headers
file(GLOB_RECURSE HDRS_G "src/*.h")
POCO_HEADERS_AUTO(TEST_SRCS ${HDRS_G})

poco_add_executable(BSON-testrunner ${TEST_SRCS})
if(ANDROID)
	add_test(
		NAME BSON
		WORKING_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
		COMMAND ${CMAKE_COMMAND} -DANDROID_NDK=${ANDROID_NDK} -DLIBRARY_DIR=${CMAKE_BINARY_DIR}/lib -DUNITTEST=$<TARGET_FILE:BSON-testrunner> -DTEST_PARAMETER=-all -P ${PROJECT_SOURCE_DIR}/cmake/ExecuteOnAndroid.cmake
	)
else()
	if(WIN32)
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.win")
	else()
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.lnx")
	endif()
	add_test(
		NAME BSON
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
		COMMAND BSON-testrunner -ignore ${CPPIGNORE_FILE} -all
	)
	set_tests_properties(BSON PROPERTIES ENVIRONMENT POCO_BASE=${PROJECT_SOURCE_DIR})
endif()

target_link_libraries(BSON-testrunner PUBLIC Poco::BSON CppUnit)

# Code that must not compile. A failed consteval call or static_assert is a hard error, so
# these are compiled here instead of in the test suite, next to controls that must compile.
# STATEMENTS form the body of a function that returns std::size_t; the optional PREFIX goes
# before the include of HEADER. The output is in English and without colour codes, so that the
# checks below find the errors.
function(bson_try_compile RESULT OUTPUT HEADER STATEMENTS PREFIX)
	set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
	foreach(VARIABLE LC_ALL VSLANG)
		if(DEFINED ENV{${VARIABLE}})
			set(SAVED_${VARIABLE} "$ENV{${VARIABLE}}")
		endif()
	endforeach()
	set(ENV{LC_ALL} C)
	set(ENV{VSLANG} 1033)
	try_compile(COMPILES
		SOURCE_FROM_CONTENT CompileCheck.cpp
			"${PREFIX}#include \"Poco/BSON/${HEADER}\"\nstd::size_t check()\n{\n\t${STATEMENTS}\n}\n"
		NO_CACHE
		CMAKE_FLAGS "-DINCLUDE_DIRECTORIES=${PROJECT_SOURCE_DIR}/Foundation/include;${PROJECT_SOURCE_DIR}/BSON/include"
		CXX_STANDARD 20
		CXX_STANDARD_REQUIRED ON
		OUTPUT_VARIABLE COMPILE_OUTPUT
	)
	foreach(VARIABLE LC_ALL VSLANG)
		if(DEFINED SAVED_${VARIABLE})
			set(ENV{${VARIABLE}} "${SAVED_${VARIABLE}}")
		else()
			unset(ENV{${VARIABLE}})
		endif()
	endforeach()
	string(ASCII 27 ESCAPE)
	string(REGEX REPLACE "${ESCAPE}\\[[0-9;]*[mK]" "" COMPILE_OUTPUT "${COMPILE_OUTPUT}")
	set(${RESULT} ${COMPILES} PARENT_SCOPE)
	set(${OUTPUT} "${COMPILE_OUTPUT}" PARENT_SCOPE)
endfunction()

function(bson_check_compiles DESCRIPTION HEADER STATEMENTS EXPECTED)
	set(PREFIX "")
	if(ARGC GREATER 4)
		set(PREFIX "${ARGV4}\n")
	endif()
	bson_try_compile(COMPILES COMPILE_OUTPUT "${HEADER}" "${STATEMENTS}" "${PREFIX}")
	if(COMPILES AND NOT EXPECTED)
		message(SEND_ERROR "BSON compile check: ${DESCRIPTION} compiles")
	elseif(NOT COMPILES AND EXPECTED)
		message(SEND_ERROR "BSON compile check: ${DESCRIPTION} does not compile:\n${COMPILE_OUTPUT}")
	elseif(COMPILES)
		message(STATUS "BSON compile check: ${DESCRIPTION} compiles (expected)")
	else()
		message(STATUS "BSON compile check: ${DESCRIPTION} does not compile (expected)")
	endif()
endfunction()

bson_check_compiles("a literal as a name" ElementName.h
	"const Poco::BSON::ElementName name(\"name\");\n\treturn name.view().size();" TRUE)
bson_check_compiles("a literal with an embedded null character as a name" ElementName.h
	"const Poco::BSON::ElementName name(\"a\\0b\");\n\treturn name.view().size();" FALSE)
bson_check_compiles("a constant array without a terminator as a name" ElementName.h
	"static constexpr char NAME[] = {'a', 'b'};\n\tconst Poco::BSON::ElementName name(NAME);\n\treturn name.view().size();" FALSE)
bson_check_compiles("a char array that is not a constant as a name" ElementName.h
	"char buffer[] = \"name\";\n\tconst Poco::BSON::ElementName name(buffer);\n\treturn name.view().size();" FALSE)
