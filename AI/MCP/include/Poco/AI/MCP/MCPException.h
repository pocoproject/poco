//
// MCPException.h
//
// Library: AI/MCP
// Package: Core
// Module:  MCPException
//
// Definition of the MCPException class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_MCPException_INCLUDED
#define AIMCP_MCPException_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/Exception.h"
#include <string>


namespace Poco::AI::MCP {


POCO_DECLARE_EXCEPTION(AIMCP_API, MCPException, Poco::RuntimeException)
	/// An MCP error. code() is the JSON-RPC error code (see
	/// Response::ErrorCode): the code of an error reply a peer sent, or the
	/// code a reply to the message that caused the exception would carry.


POCO_DECLARE_EXCEPTION(AIMCP_API, MessageTooLargeException, MCPException)
	/// A message longer than the size limit of the reader. code() is
	/// INVALID_REQUEST, what a server replies to it.


POCO_DECLARE_EXCEPTION(AIMCP_API, UnreadableMessageException, MCPException)
	/// A JSON-RPC message that cannot be parsed, e.g. because a number in it
	/// is out of range, or because it has more values than its reader takes.
	/// Out of range is an integer below -2^63 or above 2^64-1, and a number
	/// with a decimal point or an exponent that is beyond the range of a
	/// double, such as 1e309. code() is PARSE_ERROR, what a server replies to
	/// it.


POCO_DECLARE_EXCEPTION(AIMCP_API, CallCancelledException, Poco::RuntimeException)
	/// Thrown by a Client whose caller has cancelled the call (see
	/// Client::callTool()). The server may have run the call all the same.


POCO_DECLARE_EXCEPTION(AIMCP_API, RequestRefusedException, MCPException)
	/// Thrown by a handler that refuses the request itself, e.g. with the
	/// code INVALID_PARAMS for a request state that was changed: the server
	/// replies with an error that has its message and its code, or
	/// INTERNAL_ERROR for a code of 0.
	///
	/// An MCPException of another class, e.g. the one a Client throws for the
	/// error of another server, is a failure like any other exception, unless
	/// it is a MissingCapabilityException. The failure of a tool goes to the
	/// client as the result of the tool, with the text of the exception; for
	/// that of a reader, a renderer or a completer the client gets
	/// INTERNAL_ERROR without the text, which the server logs. A handler that
	/// passes the error of another server on throws a RequestRefusedException
	/// with what its own client may know of it.


class AIMCP_API MissingCapabilityException: public MCPException
	/// A request that needs a capability its client did not declare. A
	/// server whose handler throws it replies with the error
	/// MISSING_REQUIRED_CLIENT_CAPABILITY, which names the capability in its
	/// data; RequestContext::requireCapability() throws it. code() is the
	/// code of that error.
{
public:
	MissingCapabilityException() = delete;

	explicit MissingCapabilityException(const std::string& capability);
		/// Creates the exception for the capability the client did not
		/// declare, e.g. "sampling".

	MissingCapabilityException(const MissingCapabilityException& exc);
		/// Creates a copy of the exception.

	~MissingCapabilityException() noexcept override;
		/// Destroys the exception.

	MissingCapabilityException& operator = (const MissingCapabilityException& exc);
		/// Assigns another exception.

	[[nodiscard]] const std::string& capability() const;
		/// Returns the name of the capability.

	[[nodiscard]] const char* name() const noexcept override;
		/// Returns a static string describing the exception.

	[[nodiscard]] const char* className() const noexcept override;
		/// Returns the name of the exception class.

	[[nodiscard]] Poco::Exception* clone() const override;
		/// Creates an exact copy of the exception.

	[[noreturn]] void rethrow() const override;
		/// Throws a copy of the exception.

private:
	std::string _capability;
};


//
// inlines
//
inline const std::string& MissingCapabilityException::capability() const
{
	return _capability;
}


} // namespace Poco::AI::MCP


#endif // AIMCP_MCPException_INCLUDED
