# The tests run mod_poco in an Apache httpd, which loads it and the test handlers at run time.
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT BUILD_SHARED_LIBS)
	message(STATUS "ApacheConnector tests need Linux and shared libraries - not building them")
	return()
endif()

find_program(POCO_APACHE2_HTTPD NAMES apache2 httpd DOC "Apache httpd that runs the ApacheConnector tests")
find_path(POCO_APACHE2_MODULES_DIR mod_authz_core.so
	PATHS
		/usr/lib/apache2/modules
		/usr/lib64/httpd/modules
		/usr/lib/httpd/modules
	DOC "Directory of the Apache httpd modules"
)
if(NOT POCO_APACHE2_HTTPD OR NOT POCO_APACHE2_MODULES_DIR)
	message(STATUS "Apache httpd or its modules not found - not building the ApacheConnector tests")
	return()
endif()

# httpd is not instrumented. A library built by Clang expects the sanitizer runtime in the program.
if(POCO_SANITIZEFLAGS AND NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
	message(STATUS "ApacheConnector tests run with the sanitizers of GCC only - not building them")
	return()
endif()

# The runtimes of ASan and TSan must be loaded before mod_poco.
# ASan also needs libstdc++ from the start, otherwise it aborts at the first C++ exception.
if(POCO_SANITIZEFLAGS MATCHES "address")
	set(_poco_preload_libs libasan.so libstdc++.so)
elseif(POCO_SANITIZEFLAGS MATCHES "thread")
	set(_poco_preload_libs libtsan.so)
endif()

# Sources
file(GLOB SRCS_G "src/*.cpp")
list(REMOVE_ITEM SRCS_G ${CMAKE_CURRENT_SOURCE_DIR}/src/TestHandlers.cpp)
POCO_SOURCES_AUTO(TEST_SRCS ${SRCS_G})

# Headers
file(GLOB_RECURSE HDRS_G "src/*.h")
POCO_HEADERS_AUTO(TEST_SRCS ${HDRS_G})

# Request handlers that mod_poco loads
add_library(ApacheConnectorTestHandlers SHARED src/TestHandlers.cpp)
target_link_libraries(ApacheConnectorTestHandlers PRIVATE Poco::Net)

poco_add_executable(ApacheConnector-testrunner ${TEST_SRCS})
target_link_libraries(ApacheConnector-testrunner PUBLIC Poco::Net CppUnit)
target_compile_definitions(ApacheConnector-testrunner
	PRIVATE
		POCO_APACHE2_HTTPD="${POCO_APACHE2_HTTPD}"
		POCO_APACHE2_MODULES_DIR="${POCO_APACHE2_MODULES_DIR}"
		POCO_TEST_MODULE="$<TARGET_FILE:mod_poco>"
		POCO_TEST_HANDLERS="$<TARGET_FILE:ApacheConnectorTestHandlers>"
)
add_dependencies(ApacheConnector-testrunner mod_poco ApacheConnectorTestHandlers)

add_test(
	NAME ApacheConnector
	WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
	COMMAND ApacheConnector-testrunner -ignore ${PROJECT_SOURCE_DIR}/cppignore.lnx -all
)

foreach(_poco_lib IN LISTS _poco_preload_libs)
	execute_process(
		COMMAND ${CMAKE_CXX_COMPILER} -print-file-name=${_poco_lib}
		OUTPUT_VARIABLE _poco_lib_path
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)
	set_property(TEST ApacheConnector APPEND PROPERTY ENVIRONMENT_MODIFICATION "LD_PRELOAD=path_list_append:${_poco_lib_path}")
endforeach()
unset(_poco_lib_path)
unset(_poco_preload_libs)
