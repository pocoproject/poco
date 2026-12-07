# PageCompiler must run on the build host to generate the sample sources.
if(CMAKE_CROSSCOMPILING)
	return()
endif()

set(SRCS src/HTTPTimeServerApp.cpp)
poco_pagecompiler_page(src/TimeHandler.cpsp TimeHandler SRCS)
poco_add_executable(PageCompiler-HTTPTimeServer ${SRCS})
target_include_directories(PageCompiler-HTTPTimeServer PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(PageCompiler-HTTPTimeServer PUBLIC Poco::Net Poco::Util)
