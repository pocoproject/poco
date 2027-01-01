set(TESTUNIT "Foundation-testrunner")

# Test data
file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/data DESTINATION ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})

# Sources
file(GLOB SRCS_G "src/*.cpp")
file(GLOB SRCS_G_REMOVE
	src/TestApp.cpp
	src/TestLibrary.cpp
	src/TestLibraryMissingDeps.cpp
	src/TestPlugin.cpp
)
# Exclude FastLogger tests if FastLogger is disabled
if(NOT ENABLE_FASTLOGGER)
	list(APPEND SRCS_G_REMOVE
		src/FastLoggerTest.cpp
		src/FastLoggerChannelsTest.cpp
	)
endif()
list(REMOVE_ITEM SRCS_G ${SRCS_G_REMOVE})
POCO_SOURCES_AUTO(TEST_SRCS ${SRCS_G})

# Headers
file(GLOB_RECURSE HDRS_G "src/*.h")
POCO_HEADERS_AUTO(TEST_SRCS ${HDRS_G})

set(VAR_TEST_SRCS
	src/VarTest.cpp
	src/VarConversionTest.cpp
	src/VarOperatorTest.cpp
	src/VarContainerTest.cpp
	src/VarJSONTest.cpp
)
if(MSVC)
	set_source_files_properties(${VAR_TEST_SRCS}
		PROPERTIES COMPILE_FLAGS "/bigobj")
elseif(MINGW)
	set_source_files_properties(${VAR_TEST_SRCS}
		PROPERTIES COMPILE_FLAGS "-Wa,-mbig-obj")
endif()
# Code that includes the Any and Var headers is built with this warning as an error.
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	set_source_files_properties(src/AnyTest.cpp ${VAR_TEST_SRCS}
		PROPERTIES COMPILE_OPTIONS "-Wnull-dereference;-Werror=null-dereference")
endif()

poco_add_executable(Foundation-testrunner ${TEST_SRCS})
if(ANDROID)
	# The tests start TestApp and load TestLibrary from the directory of the test runner.
	set(_poco_test_files "${CMAKE_CURRENT_SOURCE_DIR}/data" "$<TARGET_FILE:TestApp>")
	if(BUILD_SHARED_LIBS)
		list(APPEND _poco_test_files "$<TARGET_FILE:TestLibrary>")
	endif()
	add_test(
		NAME Foundation
		WORKING_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
		COMMAND ${CMAKE_COMMAND} -DANDROID_NDK=${ANDROID_NDK} "-DTEST_FILES=${_poco_test_files}" -DLIBRARY_DIR=${CMAKE_BINARY_DIR}/lib -DUNITTEST=$<TARGET_FILE:Foundation-testrunner> -DTEST_PARAMETER=-all -P ${PROJECT_SOURCE_DIR}/cmake/ExecuteOnAndroid.cmake
	)
	unset(_poco_test_files)
else()
	if(WIN32)
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.win")
	else()
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.lnx")
	endif()
	add_test(
		NAME Foundation
		WORKING_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
		COMMAND Foundation-testrunner -ignore ${CPPIGNORE_FILE} -all
	)
	set_tests_properties(Foundation PROPERTIES ENVIRONMENT "LD_LIBRARY_PATH=${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")	# The SharedLibaryTest has to look for shared libraries in the working directory
	set_property(TEST Foundation APPEND PROPERTY ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:${CMAKE_RUNTIME_OUTPUT_DIRECTORY}") # The ProcessTest has to look for the TestApp in the working directory
endif()

target_link_libraries(Foundation-testrunner PUBLIC Poco::Foundation CppUnit)
# ChecksumTest compares the CRC and Adler-32 implementations through the private headers CRC.h and Adler32.h
target_include_directories(Foundation-testrunner PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
if(UNIX AND NOT ANDROID)
	target_link_libraries(Foundation-testrunner PUBLIC pthread)
endif(UNIX AND NOT ANDROID)

if(Poco_ATOMIC_LIBRARIES)
	target_link_libraries(Foundation-testrunner PUBLIC ${Poco_ATOMIC_LIBRARIES})
endif()

# TestApp
poco_add_executable(TestApp src/TestApp.cpp)
# The test is run in the runtime directory. So the TestApp is built there too because it is used by the tests
set_target_properties(TestApp PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
)
target_link_libraries(TestApp PUBLIC Poco::Foundation)

add_dependencies(Foundation-testrunner TestApp)

# TestLibrary and related shared libraries - only for shared library builds
# SharedLibrary and ClassLoader tests require dynamically loadable libraries
if(BUILD_SHARED_LIBS)
	# Share the plugin base class and its type information with the test runner.
	add_library(TestPlugin SHARED src/TestPlugin.cpp src/TestPlugin.h)
	set_target_properties(TestPlugin PROPERTIES DEBUG_POSTFIX "d")
	target_compile_definitions(TestPlugin PUBLIC POCO_TESTPLUGIN_SHARED)
	target_link_libraries(TestPlugin PRIVATE Poco::Foundation)
	target_link_libraries(Foundation-testrunner PRIVATE TestPlugin)

	add_library(TestLibrary SHARED src/TestLibrary.cpp)
	set_target_properties(TestLibrary PROPERTIES
		DEBUG_POSTFIX "d"
		# The test requires the library named TestLibrary. By default it is prefixed with lib.
		PREFIX ""
		# Hidden visibility, as many applications build their libraries, so that values created
		# in the library must use the instantiations that Foundation exports.
		CXX_VISIBILITY_PRESET hidden
		VISIBILITY_INLINES_HIDDEN ON
	)

	# The test is run in the runtime directory. So the TestLibrary is built there too because it is used by the tests
	set_target_properties(TestLibrary PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY})
	target_link_libraries(TestLibrary PUBLIC Poco::Foundation PRIVATE TestPlugin)

	add_dependencies(Foundation-testrunner TestLibrary)

	# TestLibraryMissingDeps - a library with missing dependencies for testing findMissingDependencies
	# Build a stub library that TestLibraryMissingDeps links against
	# The test will delete it at runtime to simulate a missing dependency
	add_library(NonExistentLibrary SHARED src/NonExistentStub.c)
	set_target_properties(NonExistentLibrary PROPERTIES
		DEBUG_POSTFIX "d"
		LIBRARY_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
		RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
		ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY}
	)
	# For multi-config generators (Visual Studio), set per-configuration archive output
	foreach(OUTPUTCONFIG ${CMAKE_CONFIGURATION_TYPES})
		string(TOUPPER ${OUTPUTCONFIG} OUTPUTCONFIG_UPPER)
		set_target_properties(NonExistentLibrary PROPERTIES
			ARCHIVE_OUTPUT_DIRECTORY_${OUTPUTCONFIG_UPPER} ${CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${OUTPUTCONFIG_UPPER}}
		)
	endforeach()

	add_library(TestLibraryMissingDeps SHARED src/TestLibraryMissingDeps.cpp)
	set_target_properties(TestLibraryMissingDeps PROPERTIES
		DEBUG_POSTFIX "d"
		PREFIX ""
		LIBRARY_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
		RUNTIME_OUTPUT_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
	)
	target_link_libraries(TestLibraryMissingDeps PUBLIC Poco::Foundation NonExistentLibrary)
	add_dependencies(TestLibraryMissingDeps NonExistentLibrary)

	add_dependencies(Foundation-testrunner TestLibraryMissingDeps)
endif()
