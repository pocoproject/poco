# The server program of the MCP conformance test suite: the fixtures the
# suite asks of a server under test, over HTTP or stdio.
poco_add_executable(MCPConformanceServer src/MCPConformanceServer.cpp src/Fixtures.cpp)
target_link_libraries(MCPConformanceServer PUBLIC Poco::AIMCPHTTP Poco::Util)
# With NetSSL the program speaks https as well.
if(ENABLE_NETSSL AND EXISTS ${PROJECT_SOURCE_DIR}/NetSSL_OpenSSL)
	target_link_libraries(MCPConformanceServer PUBLIC Poco::NetSSL)
	target_compile_definitions(MCPConformanceServer PRIVATE POCO_MCP_CONFORMANCE_NETSSL)
endif()
