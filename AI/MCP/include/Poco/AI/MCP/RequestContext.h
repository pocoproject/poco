//
// RequestContext.h
//
// Library: AI/MCP
// Package: Core
// Module:  RequestContext
//
// Definition of the Identity and RequestContext structs.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_RequestContext_INCLUDED
#define AIMCP_RequestContext_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/Implementation.h"
#include "Poco/JSON/Object.h"
#include "Poco/Dynamic/Var.h"
#include <functional>
#include <string>


namespace Poco::AI::MCP {


struct AIMCP_API Identity
	/// The caller of a request, as the transport authenticated it. The
	/// library never fills it in itself: an authenticating transport sets
	/// it, so that handlers can make authorization decisions.
{
	std::string principal;
		/// The authenticated user or client, e.g. the subject of a token.
	std::string scope;
		/// Free-form authorization scope, e.g. the scopes of a token.
	bool authenticated = false;
		/// Whether the transport authenticated the caller.
};


struct AIMCP_API RequestContext
	/// What a handler knows about the request it serves. The transport sets
	/// the identity; the server adds what the request's _meta object carries,
	/// since every request of the stateless protocol describes its client
	/// anew.
{
	Identity identity;
		/// Set by the transport.

	std::string protocolVersion;
		/// The protocol revision the request names.

	Poco::JSON::Object::Ptr clientCapabilities;
		/// The capabilities the client declared with the request; never
		/// null within a handler.

	Implementation clientInfo;
		/// The client's name and version, if the request carried them.

	std::function<bool ()> cancelled = [] { return false; };
		/// Returns true once the work for the request is to be abandoned; a
		/// handler that runs long asks it now and then, best through
		/// isCancelled(). It returns false unless a transport or an agent
		/// loop sets it: the Server serves a request synchronously, and an
		/// agent loop asks the Cancellation of its run besides the function it
		/// was given. It is valid while the handler runs, not after.

	Poco::JSON::Object::Ptr inputResponses;
		/// What the client answers to the input requests of an earlier round
		/// of the request, by the keys of the requests (see
		/// InputRequiredException). Never null within a handler of
		/// tools/call, resources/read or prompts/get, and empty in the first
		/// round; every member is an object. It comes from the client: a
		/// handler checks what it reads from it, passes over keys it did not
		/// ask for, and asks again for what is missing.

	std::string requestState;
		/// The request state the server sent with an input_required result,
		/// as the client sent it back; empty when the request carries none.
		/// It comes from the client, which may have changed it.

	Poco::Dynamic::Var progressToken;
		/// The progress token of the request, a string or an integer; empty
		/// when the client asked for no progress notifications.

	std::function<void (const Poco::JSON::Object::Ptr& notification)> notify;
		/// Sends the client a notification that belongs to the request,
		/// ahead of the reply. Set by a transport that can send one:
		/// Server::serve() and the Streamable HTTP transport, for a client
		/// that accepts an event stream; empty otherwise. It is valid while
		/// the handler runs, not after, and is called from the thread of the
		/// handler.

	bool subscriptions = false;
		/// Whether the transport of the request can keep a
		/// subscriptions/listen request open, as Server::serve() and the
		/// Streamable HTTP transport can. server/discover advertises the
		/// capabilities that need it, list changes and resource updates,
		/// only then.

	[[nodiscard]] bool isCancelled() const;
		/// Returns what cancelled returns; false when it is empty.

	[[nodiscard]] bool hasCapability(const std::string& name) const;
		/// Returns true if the client declared the capability with the
		/// request, e.g. "sampling", "elicitation" or "roots".

	void requireCapability(const std::string& name) const;
		/// Throws MissingCapabilityException unless the client declared the
		/// capability: a handler that cannot do its work without one calls
		/// this first, and the server replies with the error
		/// MISSING_REQUIRED_CLIENT_CAPABILITY.

	[[nodiscard]] Poco::JSON::Object::Ptr inputResponse(const std::string& key) const;
		/// Returns what the client answers to the input request with the
		/// key, or null if it sent no answer to it.

	void progress(double progress, double total = 0, const std::string& message = std::string()) const;
		/// Sends a notifications/progress notification with the progress so
		/// far, which must grow from one notification to the next, the total
		/// if it is known (above zero), and a message for the user if there
		/// is one. Does nothing when the client asked for no progress
		/// notifications, the transport cannot send one, or the progress is
		/// not a finite number.
};


//
// inlines
//
inline bool RequestContext::isCancelled() const
{
	return cancelled && cancelled();
}


} // namespace Poco::AI::MCP


#endif // AIMCP_RequestContext_INCLUDED
