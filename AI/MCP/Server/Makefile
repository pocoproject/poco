#
# Makefile
#
# Makefile for the MCP conformance server
#

include $(POCO_BASE)/build/rules/global

objects = MCPConformanceServer Fixtures

target         = MCPConformanceServer
target_version = $(LIBVERSION)
target_libs    = PocoAIMCPHTTP PocoAIMCP PocoUtil PocoNet
ifndef POCO_UTIL_NO_XMLCONFIGURATION
target_libs   += PocoXML
endif
target_libs   += PocoJSON PocoFoundation

include $(POCO_BASE)/build/rules/exec
