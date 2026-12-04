#
# Makefile
#
# Makefile for Poco AI MCP (Model Context Protocol core and the stream transports)
#

include $(POCO_BASE)/build/rules/global

objects = MCPException Message Implementation JSONCopy InputMethods RequestContext RequestStateSigner InputRequests ToolResult TemplateMatcher Resource Tool Server Client StreamClient ProcessClient

target         = PocoAIMCP
target_version = $(LIBVERSION)
target_libs    = PocoJSON PocoFoundation

include $(POCO_BASE)/build/rules/lib
