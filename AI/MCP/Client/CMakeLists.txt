# The client program of the MCP conformance test suite: a client under test
# that the suite runs against its own servers, one scenario at a time.
poco_add_executable(MCPConformanceClient src/MCPConformanceClient.cpp)
target_link_libraries(MCPConformanceClient PUBLIC Poco::AIMCPHTTP Poco::Util)
# With NetSSL the program speaks https as well.
if(ENABLE_NETSSL AND EXISTS ${PROJECT_SOURCE_DIR}/NetSSL_OpenSSL)
	target_link_libraries(MCPConformanceClient PUBLIC Poco::NetSSL)
	target_compile_definitions(MCPConformanceClient PRIVATE POCO_MCP_CONFORMANCE_NETSSL)
endif()
