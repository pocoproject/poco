# Sources
file(GLOB SRCS_G "src/*.cpp")
POCO_SOURCES_AUTO(TEST_SRCS ${SRCS_G})

# Headers
file(GLOB_RECURSE HDRS_G "src/*.h")
POCO_HEADERS_AUTO(TEST_SRCS ${HDRS_G})

# RemoteGenNG is an executable, so the test runner compiles the tested sources itself.
poco_add_executable(RemoteGenNG-testrunner ${TEST_SRCS} ../src/GenUtility.cpp)
if(ANDROID)
	add_test(
		NAME RemoteGenNG
		WORKING_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
		COMMAND ${CMAKE_COMMAND} -DANDROID_NDK=${ANDROID_NDK} -DLIBRARY_DIR=${CMAKE_BINARY_DIR}/lib -DUNITTEST=$<TARGET_FILE:RemoteGenNG-testrunner> -DTEST_PARAMETER=-all -P ${PROJECT_SOURCE_DIR}/cmake/ExecuteOnAndroid.cmake
	)
else()
	if(WIN32)
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.win")
	else()
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.lnx")
	endif()
	add_test(
		NAME RemoteGenNG
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
		COMMAND RemoteGenNG-testrunner -ignore ${CPPIGNORE_FILE} -all
	)
	set_tests_properties(RemoteGenNG PROPERTIES ENVIRONMENT POCO_BASE=${PROJECT_SOURCE_DIR})
endif()
target_link_libraries(RemoteGenNG-testrunner PUBLIC Poco::CodeGeneration Poco::CppParser CppUnit)
target_include_directories(RemoteGenNG-testrunner PRIVATE ../src)
