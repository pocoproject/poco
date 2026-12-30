set(SAMPLE "TimeServerSOAP")

# Sources
file(GLOB SRCS_G "src/*.cpp")
POCO_SOURCES_AUTO(SAMPLE_SRCS ${SRCS_G})

# Headers
file(GLOB_RECURSE HDRS_G "include/*.h")
POCO_HEADERS_AUTO(SAMPLE_SRCS ${HDRS_G})

add_executable(${SAMPLE} ${SAMPLE_SRCS})
target_link_libraries(${SAMPLE} PUBLIC Poco::RemotingNGSOAP Poco::Util)
target_include_directories(${SAMPLE}
	PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# The server looks for the WSDL documents in the directory wsdl next to the program.
add_custom_command(TARGET ${SAMPLE} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory
		"${CMAKE_CURRENT_SOURCE_DIR}/wsdl" "$<TARGET_FILE_DIR:${SAMPLE}>/wsdl"
	COMMENT "Copying the WSDL documents of ${SAMPLE}"
	VERBATIM
)
# A changed document is copied without a change of the program.
file(GLOB WSDL_FILES "${CMAKE_CURRENT_SOURCE_DIR}/wsdl/*.wsdl")
set_property(TARGET ${SAMPLE} APPEND PROPERTY LINK_DEPENDS ${WSDL_FILES})
