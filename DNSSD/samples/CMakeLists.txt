# The samples include the header of the implementation library that they are linked with.
if (DNSSD_IMPLEMENTATION_LIBRARY STREQUAL "DNSSDBonjour")
    add_compile_definitions(DNSSD_SAMPLE_BONJOUR)
endif ()

add_subdirectory(DNSSDBrowser)
add_subdirectory(HTTPTimeServer)
