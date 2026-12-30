//
// Tool.h
//
// Library: AI/MCP
// Package: Core
// Module:  Tool
//
// Definition of the Tool struct and the tool handler types.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_Tool_INCLUDED
#define AIMCP_Tool_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/JSON/Object.h"
#include <functional>
#include <string>
#include <vector>


namespace Poco::AI::MCP {


struct AIMCP_API Tool
	/// Describes a tool the server lists in tools/list and runs for tools/call.
{
	using ContextHandler = std::function<ToolResult (const Poco::JSON::Object::Ptr& arguments, const RequestContext& context)>;
		/// Invoked for tools/call with the never-null arguments object and the
		/// context of the request, so that a handler can make authorization
		/// decisions.
		///
		/// Throwing is allowed: the server turns any exception into a result
		/// with isError set and the text of the exception, which the client,
		/// and a model that reads the result, gets. The text is the
		/// displayText() of a Poco::Exception, without a stack trace, the
		/// what() of another std::exception, and "unknown exception" for
		/// anything else. A handler whose exceptions may tell what a client
		/// must not know, such as the path of a file or the name of a host,
		/// catches them itself. The server does not log the exception.
		///
		/// The server does not check the arguments against the input schema of
		/// the tool. They come from the client: a required one can be missing,
		/// and any can have another type or value than the schema allows. The
		/// handler checks those it uses, and answers wrong ones with
		/// ToolResult::error().
		///
		/// Three exceptions are no failure of the tool. A
		/// RequestRefusedException refuses the call itself: it becomes an error
		/// reply with its code and message, e.g. INVALID_PARAMS for a request
		/// state that was changed. A MissingCapabilityException refuses it for
		/// a capability the client did not declare. An InputRequiredException
		/// asks the client for input: the result is input_required, and the
		/// client calls again with its answers.

	using Handler = std::function<ToolResult (const Poco::JSON::Object::Ptr& arguments)>;
		/// A handler that does not need the request context.
		/// Server::registerTool() takes it in its short form and wraps it into
		/// a ContextHandler: the text of its exceptions goes to the client in
		/// the same way.

	std::string name;
		/// Should be 1 to 128 characters from A-Z, a-z, 0-9, '_', '-' and '.'.
	std::string title;
		/// Optional name for display.
	std::string description;
	Poco::JSON::Object::Ptr inputSchema;
		/// A JSON Schema object describing the arguments, with type object at
		/// its root. A tool without one is listed with {"type": "object"}.
		/// It tells a client what to send; the handler checks what it gets.
	Poco::JSON::Object::Ptr outputSchema;
		/// Optional JSON Schema of the tool's structured content.
	Poco::JSON::Object::Ptr annotations;
		/// Optional hints, e.g. readOnlyHint or destructiveHint. Hints from a
		/// remote server are untrusted.
	ContextHandler handler;
		/// Required when the tool is registered with a server.

	struct HeaderAnnotation
		/// A parameter the input schema marks with x-mcp-header: the header
		/// name without the Mcp-Param- prefix, the property path from the
		/// root of the arguments, and the type of the parameter: string,
		/// integer or boolean.
	{
		std::string name;
		std::vector<std::string> path;
		std::string type;
	};

	static constexpr std::size_t MAX_HEADER_ANNOTATIONS = 100;
		/// The most x-mcp-header annotations an input schema can have. Each
		/// is a header of a tool call over HTTP, and Poco::Net::MessageHeader
		/// reads no more header fields than that by default.

	static constexpr std::size_t MAX_ANNOTATION_NAME = 246;
		/// The most characters the name of an annotation can have. With the
		/// prefix Mcp-Param- it is a header name of 256 characters, the
		/// longest that Poco::Net::MessageHeader reads by default.

	static constexpr std::size_t MAX_ANNOTATION_PATH = 1024;
		/// The most bytes the property names on the path to an annotated
		/// parameter can have together.

	[[nodiscard]] std::vector<HeaderAnnotation> headerAnnotations() const;
		/// Returns the x-mcp-header annotations of the input schema; none
		/// without a schema.
		///
		/// Throws Poco::DataFormatException for an annotation that is not
		/// valid: at the root of the schema, not a header name (a token of at
		/// most MAX_ANNOTATION_NAME characters), on a parameter that is not a
		/// string, an integer or a boolean, a name used twice (compared
		/// without case), or on a parameter reached through other keywords
		/// than properties, e.g. items, oneOf or $ref; and for more
		/// annotations than MAX_HEADER_ANNOTATIONS or a path longer than
		/// MAX_ANNOTATION_PATH, so that the annotations of an untrusted
		/// server take no more than some sixty times the size of the schema.
		///
		/// Server::registerTool() refuses such a definition. The client over
		/// HTTP, which has to send the headers, leaves the tool out of
		/// listTools() and logs a warning; other clients list it, as they do
		/// not read the annotations.

	[[nodiscard]] Poco::JSON::Object::Ptr toObject() const;
		/// Returns the tools/list entry. The schema and annotation objects
		/// are deep copies, so that replies serialized on different threads
		/// share no object.

	[[nodiscard]] static Tool fromObject(const Poco::JSON::Object::Ptr& object);
		/// Reads a tools/list entry; the handler stays empty.
		///
		/// Throws Poco::DataFormatException if the name is not a non-empty
		/// string or inputSchema is not an object.
};


} // namespace Poco::AI::MCP


#endif // AIMCP_Tool_INCLUDED
