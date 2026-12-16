# Sources
file(GLOB SRCS_G "src/*.cpp")
POCO_SOURCES_AUTO(TEST_SRCS ${SRCS_G})

# Headers
file(GLOB_RECURSE HDRS_G "src/*.h")
POCO_HEADERS_AUTO(TEST_SRCS ${HDRS_G})

poco_add_executable(Net-testrunner ${TEST_SRCS})
if(ANDROID)
	add_test(
		NAME Net
		WORKING_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
		COMMAND ${CMAKE_COMMAND} -DANDROID_NDK=${ANDROID_NDK} -DLIBRARY_DIR=${CMAKE_BINARY_DIR}/lib -DUNITTEST=$<TARGET_FILE:Net-testrunner> -DTEST_PARAMETER=-all -P ${PROJECT_SOURCE_DIR}/cmake/ExecuteOnAndroid.cmake
	)
else()
	if(WIN32)
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.win")
	else()
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.lnx")
	endif()
	add_test(
		NAME Net
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
		COMMAND Net-testrunner -ignore ${CPPIGNORE_FILE} -all
	)
endif()
target_link_libraries(Net-testrunner PUBLIC Poco::Net CppUnit)
# Guards and error handlers shared with the Foundation test suite.
target_include_directories(Net-testrunner PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../Foundation/testsuite/src)

if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
	add_subdirectory(UnixLocalConsumer)
	add_dependencies(Net-testrunner UnixLocalConsumer)
endif()
