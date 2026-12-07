# PageCompiler must run on the build host to generate the test sources.
if(CMAKE_CROSSCOMPILING)
	return()
endif()

# Sources
file(GLOB SRCS_G "src/*.cpp")
POCO_SOURCES_AUTO(TEST_SRCS ${SRCS_G})

# Headers
file(GLOB_RECURSE HDRS_G "src/*.h")
POCO_HEADERS_AUTO(TEST_SRCS ${HDRS_G})

if(WIN32)
	set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.win")
else()
	set(CPPIGNORE_FILE "${PROJECT_SOURCE_DIR}/cppignore.lnx")
endif()

poco_pagecompiler_page(data/test.cpsp TestHandler TEST_SRCS)
poco_pagecompiler_page(data/test-no-form.cpsp TestHandlerNoForm TEST_SRCS)
poco_pagecompiler_page(data/test-stringify.cpsp StringifyHandler TEST_SRCS)
poco_pagecompiler_page(data/test-stringify-no-form.cpsp StringifyHandlerNoForm TEST_SRCS)
poco_pagecompiler_page(data/test-stringify-escape.cpsp StringifyEscapeHandler TEST_SRCS)
poco_pagecompiler_page(data/test-stringify-buffered.cpsp StringifyBufferedHandler TEST_SRCS)
poco_pagecompiler_page(data/test-stringify-compressed.cpsp StringifyCompressedHandler TEST_SRCS)

poco_add_executable(PageCompiler-testrunner ${TEST_SRCS})
target_include_directories(PageCompiler-testrunner PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(PageCompiler-testrunner PUBLIC Poco::Net CppUnit)

add_test(
	NAME PageCompiler
	WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
	COMMAND PageCompiler-testrunner -ignore ${CPPIGNORE_FILE} -all
)
set_tests_properties(PageCompiler PROPERTIES ENVIRONMENT POCO_BASE=${PROJECT_SOURCE_DIR})
