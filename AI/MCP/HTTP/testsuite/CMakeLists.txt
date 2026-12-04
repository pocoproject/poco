# Sources
file(GLOB SRCS_G "src/*.cpp")
POCO_SOURCES_AUTO(TEST_SRCS ${SRCS_G})

# Headers
file(GLOB_RECURSE HDRS_G "src/*.h")
POCO_HEADERS_AUTO(TEST_SRCS ${HDRS_G})

poco_add_executable(AIMCPHTTP-testrunner ${TEST_SRCS})
if(ANDROID)
	add_test(
		NAME AIMCPHTTP
		WORKING_DIRECTORY ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}
		COMMAND ${CMAKE_COMMAND} -DANDROID_NDK=${ANDROID_NDK} -DLIBRARY_DIR=${CMAKE_BINARY_DIR}/lib -DUNITTEST=$<TARGET_FILE:AIMCPHTTP-testrunner> -DTEST_PARAMETER=-all -P ${PROJECT_SOURCE_DIR}/cmake/ExecuteOnAndroid.cmake
	)
else()
	if(WIN32)
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.win")
	else()
		set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.lnx")
	endif()
	add_test(
		NAME AIMCPHTTP
		WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
		COMMAND AIMCPHTTP-testrunner -ignore ${CPPIGNORE_FILE} -all
	)
	set_tests_properties(AIMCPHTTP PROPERTIES ENVIRONMENT POCO_BASE=${PROJECT_SOURCE_DIR})
endif()
target_link_libraries(AIMCPHTTP-testrunner PUBLIC Poco::AIMCPHTTP CppUnit)
# A deadline test talks https where NetSSL is built.
if(ENABLE_NETSSL AND EXISTS ${PROJECT_SOURCE_DIR}/NetSSL_OpenSSL)
	target_link_libraries(AIMCPHTTP-testrunner PUBLIC Poco::NetSSL)
	target_compile_definitions(AIMCPHTTP-testrunner PRIVATE POCO_AI_MCP_HTTP_TEST_NETSSL)
	if(MSVC)
		target_link_libraries(AIMCPHTTP-testrunner PRIVATE OpenSSL::applink)
	endif()
endif()
