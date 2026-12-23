//
// Message.h
//
// Library: AI/MCP
// Package: Core
// Module:  Message
//
// JSON-RPC 2.0 envelope builders and the newline-delimited JSON framing
// used by the stream transports.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_Message_INCLUDED
#define AIMCP_Message_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Object.h"
#include "Poco/Dynamic/Var.h"
#include <iosfwd>
#include <string>


namespace Poco::AI::MCP {


class AIMCP_API Request
	/// Builders for outbound JSON-RPC requests and notifications.
{
public:
	using Id = Poco::Dynamic::Var;
		/// A JSON-RPC request id: a string or an integer. An empty Var stands
		/// for no id: a notification, or an error reply to a message whose id
		/// cannot be read.

	Request() = delete;

	[[nodiscard]] static Poco::JSON::Object::Ptr make(const Id& id, const std::string& method, const Poco::JSON::Object::Ptr& params = nullptr);
		/// Builds a request envelope {jsonrpc, id, method, params?}.

	[[nodiscard]] static Poco::JSON::Object::Ptr makeNotification(const std::string& method, const Poco::JSON::Object::Ptr& params = nullptr);
		/// Builds a notification envelope {jsonrpc, method, params?} (no id).
};


class AIMCP_API Response
	/// Builders for JSON-RPC responses.
{
public:
	enum class ErrorCode: int
		/// The JSON-RPC error codes MCP uses. Tool execution failures are not
		/// reported with these: they come back as a result with isError set.
	{
		PARSE_ERROR                        = -32700,
		INVALID_REQUEST                    = -32600,
		METHOD_NOT_FOUND                   = -32601,
		INVALID_PARAMS                     = -32602,
		INTERNAL_ERROR                     = -32603,
		HEADER_MISMATCH                    = -32020,
			/// An HTTP header does not match the request it carries.
		MISSING_REQUIRED_CLIENT_CAPABILITY = -32021,
			/// The request needs a capability the client did not declare.
		UNSUPPORTED_PROTOCOL_VERSION       = -32022
			/// The request names a protocol revision the server does not
			/// implement.
	};

	Response() = delete;

	[[nodiscard]] static Poco::JSON::Object::Ptr result(const Request::Id& id, const Poco::Dynamic::Var& result);
		/// Builds a success envelope {jsonrpc, id, result}.

	[[nodiscard]] static Poco::JSON::Object::Ptr error(const Request::Id& id, ErrorCode code, const std::string& message, const Poco::JSON::Object::Ptr& data = nullptr);
		/// Builds an error envelope {jsonrpc, id?, error: {code, message, data?}}.
		/// The stack trace that Poco::Exception appends to its message in a
		/// build with POCO_ENABLE_TRACE is left out of message.
		///
		/// An empty id is left out. That is how the MCP schema has an error
		/// reply to a message whose id cannot be read: its id is optional and
		/// never null, while JSON-RPC 2.0 writes null. Client accepts both.
};


[[nodiscard]] AIMCP_API bool isValidId(const Poco::Dynamic::Var& id);
	/// Returns true if id is a string or an integer, the two kinds of id a
	/// request may carry. Null, booleans, fractions, arrays and objects are not.


[[nodiscard]] AIMCP_API bool sameId(const Request::Id& first, const Request::Id& second);
	/// Returns true if both are valid ids and equal: a string id equals the
	/// same string, an integer id the same integer.


[[nodiscard]] AIMCP_API bool isResponseTo(const Poco::JSON::Object::Ptr& message, const Request::Id& id);
	/// Returns true if message is a response (it carries a result or an
	/// error) whose id equals id: a string id equals the same string, an
	/// integer id the same integer.


[[nodiscard]] AIMCP_API std::string serialize(const Poco::JSON::Object::Ptr& message);
	/// Serializes a message to a single compact JSON line. Control characters
	/// in strings are escaped, so the line holds no newline. Text that is not
	/// well-formed UTF-8, e.g. a path in another encoding in the text of an
	/// exception, goes out with U+FFFD in place of what is ill-formed.
	///
	/// Throws a Poco::Exception if a value has no JSON form, e.g. an object
	/// of a class the JSON library does not know.


AIMCP_API void writeMessage(std::ostream& out, const Poco::JSON::Object::Ptr& message);
	/// Writes a message as one newline-terminated JSON line and flushes.
	///
	/// Throws Poco::WriteFileException if the stream fails, so that a
	/// transport whose peer has gone away stops serving. For a message
	/// serialize() throws for, throws the same and writes nothing.


[[nodiscard]] AIMCP_API Poco::JSON::Object::Ptr parseMessage(const std::string& text, std::size_t maxValues = DEFAULT_MAX_MESSAGE_VALUES);
	/// Parses one message, which is a JSON object.
	///
	/// Throws MCPException with code PARSE_ERROR if text is not JSON or has
	/// more than maxValues values, where zero is no limit (see
	/// Poco::JSON::Parser::setValueLimit()), and with code INVALID_REQUEST
	/// if it is JSON but not an object (a scalar or an array). The exception
	/// with code PARSE_ERROR is an UnreadableMessageException for text that
	/// begins as a JSON object and has the member "jsonrpc": a broken
	/// message, and not, e.g., a line of a log.


[[nodiscard]] AIMCP_API Poco::JSON::Object::Ptr readMessage(std::istream& in, std::size_t maxSize = DEFAULT_MAX_MESSAGE_SIZE, std::size_t maxValues = DEFAULT_MAX_MESSAGE_VALUES);
	/// Reads the next newline-delimited JSON object, of at most maxValues
	/// values, from the stream, skipping blank lines. Returns null at the end
	/// of the stream; a last line without its newline is read as well.
	///
	/// Throws the exceptions of parseMessage(), and MessageTooLargeException
	/// (an MCPException with code INVALID_REQUEST) if the line is longer than
	/// maxSize bytes. In each case the rest of the line is skipped, so the
	/// stream stays usable.


namespace Impl {
	// Internal to the AI libraries, which share these helpers: they are no
	// part of the public interface and may change.


[[nodiscard]] AIMCP_API std::string wellFormed(std::string text);
	/// The text with U+FFFD in place of each byte that starts no UTF-8
	/// character, together with the continuation bytes after it. No ASCII
	/// character is lost, so JSON text stays JSON text.


[[nodiscard]] AIMCP_API std::string caughtText();
	/// The text of the exception that is being handled, of whatever class:
	/// for a catch block.


[[nodiscard]] AIMCP_API std::string withoutTrace(std::string text);
	/// The text of an exception, its message() or displayText(), without the
	/// stack trace that Poco::Exception appends in a build with
	/// POCO_ENABLE_TRACE, and without what follows it: a peer gets neither
	/// the function names nor the source paths of this process.


[[nodiscard]] AIMCP_API Poco::JSON::Object::Ptr objectMember(const Poco::JSON::Object::Ptr& object, const std::string& name);
	/// The member of that name if it is an object, else null, also for a
	/// null object. One held by value, which an application may put in and
	/// for which Poco::JSON::Object::getObject() returns null, is copied.


[[nodiscard]] AIMCP_API Poco::JSON::Array::Ptr arrayMember(const Poco::JSON::Object::Ptr& object, const std::string& name);
	/// The member of that name if it is an array, else null, also for a null
	/// object. One that is held by value, or that holds an object or an array
	/// by value, is copied.


} // namespace Impl


} // namespace Poco::AI::MCP


#endif // AIMCP_Message_INCLUDED
