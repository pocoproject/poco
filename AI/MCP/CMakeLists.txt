# Sources
file(GLOB SRCS_G "src/*.cpp")
POCO_SOURCES_AUTO(MCP_SRCS ${SRCS_G})

# Headers
file(GLOB_RECURSE HDRS_G "include/*.h")
POCO_HEADERS_AUTO(MCP_SRCS ${HDRS_G})

# Version Resource
if(MSVC AND BUILD_SHARED_LIBS)
	source_group("Resources" FILES ${PROJECT_SOURCE_DIR}/DLLVersion.rc)
	list(APPEND MCP_SRCS ${PROJECT_SOURCE_DIR}/DLLVersion.rc)
endif()

add_library(AIMCP ${MCP_SRCS})
add_library(Poco::AIMCP ALIAS AIMCP)
set_target_properties(AIMCP
	PROPERTIES
	VERSION ${SHARED_LIBRARY_VERSION} SOVERSION ${SHARED_LIBRARY_VERSION}
	OUTPUT_NAME PocoAIMCP
	DEFINE_SYMBOL AIMCP_EXPORTS
)

# The core is the protocol plus the stream transports: JSON and Foundation only.
target_link_libraries(AIMCP PUBLIC Poco::JSON)
target_include_directories(AIMCP
	PUBLIC
		$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
		$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src
)

POCO_INSTALL(AIMCP)
POCO_GENERATE_PACKAGE(AIMCP)

if(ENABLE_AI_MCP_HTTP)
	add_subdirectory(HTTP)
endif()

# The programs of the MCP conformance test suite, a server and a client
# under test, are test programs. They speak HTTP, and are applications:
# ENABLE_AI_MCP_CONFORMANCE builds them, with Util, and so do the tests
# where Util is built.
if(ENABLE_AI_MCP_HTTP AND TARGET Poco::Util AND (ENABLE_TESTS OR ENABLE_AI_MCP_CONFORMANCE))
	add_subdirectory(Server)
	add_subdirectory(Client)
endif()

if(ENABLE_SAMPLES)
	add_subdirectory(samples)
endif()

if(ENABLE_TESTS)
	add_subdirectory(testsuite)
endif()

if(ENABLE_FUZZING)
	add_subdirectory(fuzzing)
endif()
