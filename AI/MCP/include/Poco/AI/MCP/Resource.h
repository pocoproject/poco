//
// Resource.h
//
// Library: AI/MCP
// Package: Core
// Module:  Resource
//
// Definition of the Resource, ResourceContents, PromptArgument and Prompt
// structs and their handler types.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_Resource_INCLUDED
#define AIMCP_Resource_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include <functional>
#include <map>
#include <string>
#include <vector>


namespace Poco::AI::MCP {


struct AIMCP_API Resource
	/// Describes a resource listed by resources/list and read by resources/read.
{
	std::string uri;
	std::string name;
	std::string title;
		/// Optional name for display.
	std::string description;
	std::string mimeType;

	[[nodiscard]] Poco::JSON::Object::Ptr toObject() const;
		/// Returns the resources/list entry; the optional members only when set.

	[[nodiscard]] static Resource fromObject(const Poco::JSON::Object::Ptr& object);
		/// Reads a resources/list entry.
		///
		/// Throws Poco::DataFormatException if uri or name is not a string.
};


struct AIMCP_API ResourceContents
	/// The contents of a resource, as resources/read returns them: text, or
	/// binary data encoded in base64.
{
	std::string uri;
	std::string mimeType;
	std::string text;
		/// The contents of a textual resource.
	std::string blob;
		/// The contents of a binary resource, in base64. When set, the
		/// contents are binary and text is not sent.
	bool binary = false;
		/// Whether the contents are binary also when blob is empty: a
		/// resource of zero bytes is sent with an empty blob, not as text.
		/// fromObject() sets it for contents that carry a blob.

	[[nodiscard]] Poco::JSON::Object::Ptr toObject() const;
		/// Returns the JSON form: {uri, mimeType?, blob} when the contents are
		/// binary (binary set, or blob not empty), {uri, mimeType?, text}
		/// otherwise.

	[[nodiscard]] static ResourceContents fromObject(const Poco::JSON::Object::Ptr& object);
		/// Reads the JSON form.
		///
		/// Throws Poco::DataFormatException if uri is not a string, or if the
		/// object carries neither a text nor a blob string.
};


using ResourceReader = std::function<ResourceContents (const std::string& uri, const RequestContext& context)>;
	/// Returns the contents of the resource identified by uri. Throwing is
	/// allowed: an MCPException becomes an error reply with its code and
	/// message; an InputRequiredException asks the client for input, with
	/// an input_required result; any other exception becomes an Internal
	/// error reply without its text, which the server logs (see
	/// Server::setLoggerName()).


struct AIMCP_API ResourceTemplate
	/// Describes a family of resources by a URI template, listed by
	/// resources/templates/list: resources/read serves every URI that
	/// matches the template.
	///
	/// The template is the URI with expressions in braces for its variable
	/// parts (RFC 6570). Two forms of expression are taken: {name}, whose
	/// value holds no slash in the URI and is percent-decoded, and {+name},
	/// whose value is taken as it is, slashes included. The values come from
	/// the client, and a decoded value may hold any character, a slash or
	/// ".." among them: a reader checks a value before it makes a file name
	/// of it. A variable name is made of
	/// letters, digits, underscores and dots, and text stands between two
	/// expressions. A value is never empty, and it ends where the text that
	/// follows its expression comes first; the value of an expression that
	/// only the last text of the template follows ends where that text ends
	/// the URI.
{
	std::string uriTemplate;
		/// E.g. file:///logs/{date}/{+path}.

	std::string name;

	std::string title;
		/// Optional name for display.

	std::string description;

	std::string mimeType;
		/// The MIME type of the resources, if all have the same.

	[[nodiscard]] std::vector<std::string> variables() const;
		/// Returns the names of the variables of the template, in its order.
		///
		/// Throws Poco::DataFormatException for a template that is not
		/// valid: a brace without its partner, an expression of another
		/// form, an empty or repeated variable name, or two expressions
		/// without text between them.

	[[nodiscard]] bool match(const std::string& uri, std::map<std::string, std::string>& values) const;
		/// Returns true if the URI matches the template, and sets values to
		/// the values of its variables then.
		///
		/// Throws Poco::DataFormatException for a template that is not valid.

	[[nodiscard]] Poco::JSON::Object::Ptr toObject() const;
		/// Returns the resources/templates/list entry; the optional members
		/// only when set.

	[[nodiscard]] static ResourceTemplate fromObject(const Poco::JSON::Object::Ptr& object);
		/// Reads a resources/templates/list entry.
		///
		/// Throws Poco::DataFormatException if uriTemplate or name is not a
		/// string.
};


using ResourceTemplateReader = std::function<ResourceContents (const std::string& uri, const std::map<std::string, std::string>& values, const RequestContext& context)>;
	/// Returns the contents of the resource identified by uri, which matches
	/// a resource template, with the values of the variables of the
	/// template. Throwing is allowed, as for a ResourceReader; a reader
	/// that has no resource for the values throws an MCPException with
	/// code INVALID_PARAMS.


using Completer = std::function<std::vector<std::string> (const std::string& argument, const std::string& value, const std::map<std::string, std::string>& resolved, const RequestContext& context)>;
	/// Suggests values for an argument of a prompt, or for a variable of a
	/// resource template, to a user who is filling it in: argument is its
	/// name, value what the user has typed so far, and resolved the values
	/// of the arguments that are filled in already. Returns the suggestions,
	/// the best first; the server sends the first 100. Throwing is allowed:
	/// an MCPException becomes an error reply with its code and message, any
	/// other exception an Internal error reply without its text, which the
	/// server logs. A completer cannot ask the client for input.


struct AIMCP_API PromptArgument
	/// An argument a prompt declares (listed by prompts/list).
{
	std::string name;
	std::string title;
		/// Optional name for display.
	std::string description;
	bool required = false;
		/// A prompts/get request without a required argument is refused.
};


struct AIMCP_API Prompt
	/// Describes a prompt listed by prompts/list and rendered by prompts/get.
{
	std::string name;
	std::string title;
		/// Optional name for display.
	std::string description;
	std::vector<PromptArgument> arguments;

	[[nodiscard]] Poco::JSON::Object::Ptr toObject() const;
		/// Returns the prompts/list entry.

	[[nodiscard]] static Prompt fromObject(const Poco::JSON::Object::Ptr& object);
		/// Reads a prompts/list entry.
		///
		/// Throws Poco::DataFormatException if name is not a string.
};


using PromptRenderer = std::function<Poco::JSON::Array::Ptr (const Poco::JSON::Object::Ptr& arguments, const RequestContext& context)>;
	/// Renders a prompt into the messages array prompts/get returns. Receives
	/// the never-null arguments object, whose members are strings and include
	/// every required argument. Throwing is allowed: an MCPException becomes
	/// an error reply with its code and message; an InputRequiredException
	/// asks the client for input, with an input_required result; any other
	/// exception becomes an Internal error reply without its text, which the
	/// server logs (see Server::setLoggerName()).


} // namespace Poco::AI::MCP


#endif // AIMCP_Resource_INCLUDED
