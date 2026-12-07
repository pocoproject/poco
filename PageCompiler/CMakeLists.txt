set(POCO_EXENAME "PageCompiler")

# Sources
file(GLOB SRCS_G "src/*.cpp")
POCO_SOURCES_AUTO(SRCS ${SRCS_G})

# Version Resource
if(MSVC)
	source_group("Resources" FILES ${PROJECT_SOURCE_DIR}/DLLVersion.rc)
	list(APPEND SRCS ${PROJECT_SOURCE_DIR}/DLLVersion.rc)
endif()

poco_add_executable(PageCompiler ${SRCS})
set_target_properties(PageCompiler
	PROPERTIES
	OUTPUT_NAME cpspc
)

target_link_libraries(PageCompiler PUBLIC Poco::Net Poco::Util)

install(
	TARGETS PageCompiler EXPORT PageCompilerTargets
	LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
	ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
	RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
	BUNDLE DESTINATION ${CMAKE_INSTALL_BINDIR}
	INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

# The output file names come from the class attribute of the page.
function(poco_pagecompiler_page page handler sources)
	if(WIN32)
		set(output_option "/output-dir=${CMAKE_CURRENT_BINARY_DIR}")
	else()
		set(output_option "--output-dir=${CMAKE_CURRENT_BINARY_DIR}")
	endif()
	set(page "${CMAKE_CURRENT_SOURCE_DIR}/${page}")
	set(source "${CMAKE_CURRENT_BINARY_DIR}/${handler}.cpp")
	set(header "${CMAKE_CURRENT_BINARY_DIR}/${handler}.h")
	add_custom_command(
		OUTPUT "${source}" "${header}"
		COMMAND PageCompiler "${output_option}" "${page}"
		DEPENDS PageCompiler "${page}"
		VERBATIM
	)
	set(${sources} ${${sources}} "${source}" "${header}" PARENT_SCOPE)
endfunction()


if(ENABLE_SAMPLES)
	add_subdirectory(samples)
endif()

if(ENABLE_TESTS)
	add_subdirectory(testsuite)
endif()
