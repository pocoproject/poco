//
// InputRequests.h
//
// Library: AI/MCP
// Package: Core
// Module:  InputRequests
//
// Definition of the InputRequests class and the InputRequiredException.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_InputRequests_INCLUDED
#define AIMCP_InputRequests_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/JSON/Object.h"
#include "Poco/Exception.h"
#include <string>


namespace Poco::AI::MCP {


class AIMCP_API InputRequests
	/// The requests a server sends its client with an input_required
	/// result: what the server needs from the user, the model or the client
	/// before it can complete a tools/call, resources/read or prompts/get.
	/// Every request has a key the server chooses; the client sends the
	/// request again with its responses under the same keys (see
	/// RequestContext::inputResponses).
	///
	/// A client fulfills only the kinds of requests it declared a capability
	/// for: elicitation for elicitation/create, in the mode of the request,
	/// sampling for sampling/createMessage and roots for roots/list. A server
	/// that asks a client for another kind replies with the error
	/// MISSING_REQUIRED_CLIENT_CAPABILITY instead; a handler finds out with
	/// RequestContext::hasCapability() what it may ask for.
{
public:
	InputRequests();
		/// Creates an empty set of requests.

	InputRequests(const InputRequests& other);
		/// Creates a copy that shares no object with the other.

	InputRequests(InputRequests&& other) noexcept;
		/// Takes over the requests of the other, which is then empty.

	~InputRequests();
		/// Destroys the requests.

	InputRequests& operator = (const InputRequests& other);
		/// Assigns a copy that shares no object with the other.

	InputRequests& operator = (InputRequests&& other) noexcept;
		/// Takes over the requests of the other, which is then empty.

	InputRequests& elicit(const std::string& key, const std::string& message, const Poco::JSON::Object::Ptr& requestedSchema);
		/// Adds an elicitation/create request, which asks the user to fill in
		/// a form: the message tells the user what is asked for, and the
		/// schema, a JSON Schema object with flat properties of primitive
		/// types, describes the form. Returns *this.
		///
		/// Throws Poco::InvalidArgumentException if the key is empty or used
		/// already, or if the schema is null.

	InputRequests& sample(const std::string& key, const Poco::JSON::Object::Ptr& params);
		/// Adds a sampling/createMessage request, which asks the client for a
		/// completion of its model: params holds the messages, maxTokens and
		/// what else the request takes. Returns *this.
		///
		/// Throws Poco::InvalidArgumentException if the key is empty or used
		/// already, or if params is null.

	InputRequests& listRoots(const std::string& key);
		/// Adds a roots/list request, which asks the client for the
		/// directories or files it lets the server work with. Returns *this.
		///
		/// Throws Poco::InvalidArgumentException if the key is empty or used
		/// already.

	InputRequests& add(const std::string& key, const std::string& method, const Poco::JSON::Object::Ptr& params);
		/// Adds a request with the params as they are, e.g. an
		/// elicitation/create request of the url mode; params may be null.
		/// The requests keep a copy of the params. Returns *this.
		///
		/// Throws Poco::InvalidArgumentException if the key is empty or used
		/// already, or if the method is not one a server may ask of a client:
		/// elicitation/create, sampling/createMessage or roots/list.

	[[nodiscard]] bool empty() const;
		/// Returns true if there is no request.

	[[nodiscard]] Poco::JSON::Object::Ptr missingCapabilities(const Poco::JSON::Object::Ptr& clientCapabilities) const;
		/// Returns what the requests need and the capabilities of a client
		/// do not have, in the form of client capabilities, e.g.
		/// {"elicitation": {"url": {}}, "roots": {}}; null if the client can
		/// fulfill every request. An elicitation request needs its mode: form
		/// unless its params name another, which a client takes that declares
		/// the form mode, or elicitation without a mode. A sampling request
		/// with tools needs the tools of the sampling capability.

	[[nodiscard]] Poco::JSON::Object::Ptr toObject() const;
		/// Returns the inputRequests object of an input_required result: a
		/// deep copy, so that results serialized on different threads share
		/// no object.

private:
	Poco::JSON::Object::Ptr _pRequests;
		/// Null until the first request is added, and after a move.
};


class AIMCP_API InputRequiredException: public Poco::Exception
	/// Thrown by a tool handler, a resource reader or a prompt renderer that
	/// cannot complete its request without input from the client. The server
	/// replies with an input_required result that carries the requests and
	/// the request state; the client then sends the request again, with its
	/// responses and the state, and the handler runs anew: the protocol is
	/// stateless, so what the handler has to remember between the rounds
	/// goes into the request state.
	///
	/// The request state is an opaque string that passes through the client,
	/// which may change it: a handler whose decisions depend on it signs it
	/// with a RequestStateSigner.
{
public:
	InputRequiredException() = delete;

	explicit InputRequiredException(const InputRequests& requests, const std::string& requestState = std::string());
		/// Creates the exception with the requests and the request state;
		/// without a state, the result carries none.

	explicit InputRequiredException(const std::string& requestState);
		/// Creates the exception for a result without requests: the client
		/// sends the request again as soon as it likes, with the state.

	InputRequiredException(const InputRequiredException& exc);
		/// Creates a copy of the exception.

	~InputRequiredException() noexcept override;
		/// Destroys the exception.

	InputRequiredException& operator = (const InputRequiredException& exc);
		/// Assigns another exception.

	[[nodiscard]] const InputRequests& requests() const;
		/// Returns the requests.

	[[nodiscard]] const std::string& requestState() const;
		/// Returns the request state; empty for none.

	[[nodiscard]] const char* name() const noexcept override;
		/// Returns a static string describing the exception.

	[[nodiscard]] const char* className() const noexcept override;
		/// Returns the name of the exception class.

	[[nodiscard]] Poco::Exception* clone() const override;
		/// Creates an exact copy of the exception.

	[[noreturn]] void rethrow() const override;
		/// Throws a copy of the exception.

private:
	InputRequests _requests;
	std::string _requestState;
};


//
// inlines
//
inline const InputRequests& InputRequiredException::requests() const
{
	return _requests;
}


inline const std::string& InputRequiredException::requestState() const
{
	return _requestState;
}


} // namespace Poco::AI::MCP


#endif // AIMCP_InputRequests_INCLUDED
