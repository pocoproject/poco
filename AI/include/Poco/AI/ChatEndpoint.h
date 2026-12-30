//
// ChatEndpoint.h
//
// Library: AI
// Package: Chat
// Module:  ChatEndpoint
//
// Definition of the ChatEndpoint class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AI_ChatEndpoint_INCLUDED
#define AI_ChatEndpoint_INCLUDED


#include "Poco/AI/AI.h"
#include "Poco/AI/ChatService.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Object.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include <chrono>
#include <cstddef>
#include <string>
#include <vector>


namespace Poco::AI {


class AI_API ChatEndpoint
	/// The HTTP interface of a ChatService for a chat in a browser, below a
	/// base path the host chooses, e.g. /api/ai. Its routes, relative to the
	/// base:
	///
	///   - GET health: {"status": "ok", "provider", "model", "models",
	///     "providers", "providerStatus": [{"name", "reachable", "detail",
	///     "modelCount"}], "features": {"manage", "keys"}}, where reachable,
	///     detail and modelCount are there for a provider that was probed,
	///     manage tells whether the caller can manage the chat, and keys
	///     whether keys are set here. detail, which may quote the answer
	///     of a server of the provider, is what the service knows (see
	///     ProviderStatus) for a caller who can manage the chat; others get
	///     only "the provider does not answer" for a provider that does not;
	///   - POST chat/stream with {"messages": [{"role", "content"}], "chat"}:
	///     the events of the turn (see ChatService) as server-sent events, a
	///     data line with the JSON of each, comments while the model works,
	///     and a last data line [DONE]. The detail of an error goes only to a
	///     caller who can manage the chat; that of others is logged. The roles
	///     are user and assistant, the contents strings, and chat is the id by
	///     which the turn can be cancelled. Other members are ignored, the
	///     reasoning of earlier answers among them. A provider that requires
	///     it in later requests, as DeepSeek does for requests with tools,
	///     needs thinking switched off with its request members (see
	///     ProviderSettings), for DeepSeek {"thinking": {"type": "disabled"}};
	///   - POST chat/cancel?chat=<id>: cancels the caller's turn in the chat,
	///     or all of the caller's turns without the parameter: {"status": "ok",
	///     "cancelled"}. A caller who is not signed in cancels none (see
	///     ChatService::cancel()); their turn stops when they close its stream;
	///   - GET models: {"status": "ok", "provider", "model", "models"};
	///   - POST models with {"model"}: puts the model in use; one that the
	///     provider in use does not list, where it has a list, gets 404;
	///   - GET providers: {"status": "ok", "provider", "providers",
	///     "providerStatus"};
	///   - POST providers with {"provider"}: puts the provider in use; with
	///     {"op": "retry", "provider"}: asks it for its models again;
	///   - GET config: {"current", "providers": [{"name", "kind", "enabled",
	///     "baseUrl", "defaultBaseUrl", "servers", "models", "maxTokens",
	///     "timeout", "probeTimeout", "tools", "requestMembers", "hasApiKey",
	///     "usesApiKey", "usesServers"}]}, never a key. kind is the effective
	///     one (see ProviderSettings); requestMembers is there only when it is
	///     set; hasApiKey tells whether the provider has a key, from the
	///     settings or the environment; usesApiKey whether one of its kind can
	///     be set here;
	///   - POST config with {"providers": [...]}: replaces the providers, as
	///     ChatService::configure() does, each read by
	///     ProviderSettings::fromJSON(), whose rules a wrong type breaks with
	///     400; an entry's apiKey sets its key, where keys may be set here.
	///     The list names every provider that is to stay: one left out is
	///     removed, and its key with it, but a kind with defaults comes back
	///     disabled and keeps its key, as ChatService::configure() says;
	///   - POST key with {"provider", "apiKey"}: sets the key of a provider,
	///     where keys may be set here, under the name POST config gives it.
	///
	/// Putting a provider or model in use, the configuration and the keys need
	/// a caller who can manage the chat; others get 403. Keys are set here
	/// only where the host lets them be (Params::keysFromRequests): by default
	/// they come from its configuration or the environment, and a request that
	/// sets one, or that gives another base URL or other servers to a provider
	/// that has a key or is of a kind that uses one, gets 403. Errors come as
	/// {"error", "detail"}, with 400, 403, 404, 405, 413, 415 or 500. A 500 is
	/// an unexpected failure, whose text is logged and is the detail for a
	/// caller who can manage the chat only. The log has it with the stack trace
	/// that Poco::Exception appends in a build with POCO_ENABLE_TRACE, which no
	/// reply has.
	///
	/// A page of another site cannot have the browser send what the endpoint
	/// takes without a preflight request, which the endpoint does not answer:
	/// a body that is not JSON (Content-Type application/json) gets 415, and a
	/// request with an Origin header gets 403 unless the origin is one of
	/// Params::allowedOrigins or that of a page of the host the request is
	/// sent to. Such a page has the host and port of the Host header, and came
	/// over https if the connection of the request is secure: one that came in
	/// the clear can be anyone's. A host that signs users in with cookies
	/// protects its routes against requests of other sites as it does its
	/// other pages, e.g. with SameSite cookies or a token header.
	///
	/// Another site can point a host name of its own at the address of the
	/// endpoint (DNS rebinding): its page is then one of the host the request
	/// is sent to. So a request gets 403, with or without an Origin header,
	/// unless its Host header names an IP address, localhost or a name under
	/// it, e.g. chat.localhost, or one of Params::allowedHosts: a host that
	/// users reach by a name has to give that name there. A request with an
	/// empty Host header or without one is taken, as no browser sends it; its
	/// Origin header, if any, has to be one of Params::allowedOrigins.
	///
	/// Behind a proxy that ends TLS the endpoint cannot tell whether a page
	/// came over https, and takes one that came in the clear as well: the
	/// proxy keeps browsers from loading such pages with a
	/// Strict-Transport-Security header. Behind a proxy that replaces the Host
	/// header, the name that the proxy sends has to be among
	/// Params::allowedHosts and the origins of the host's own pages among
	/// Params::allowedOrigins, and the proxy itself has to refuse requests to
	/// names that are not its own.
	///
	/// The host signs the caller in before, and says who it is.
{
public:
	struct Caller
		/// Who calls, as the host signed them in.
	{
		Poco::AI::MCP::Identity identity;
			/// The caller as the host authenticated them: the principal, whose
			/// turns cancel requests cancel, and the scope, what the caller may
			/// do in the terms of the host, e.g. the permissions. The tools of
			/// a turn run with it. An empty principal is a caller who is not
			/// signed in.
		bool canManage = false;
			/// Whether the caller can manage the chat: change its settings,
			/// and read the detail of a provider status and of a failure.
	};

	struct Params
		/// The limits of the endpoint.
	{
		std::size_t maxChatBodySize = 4*1024*1024;
			/// The limit of the body of a chat/stream request, in bytes.
		std::size_t maxBodySize = 64*1024;
			/// The limit of the body of any other request, in bytes.
		std::chrono::milliseconds heartbeat = std::chrono::seconds(5);
			/// The interval of the comments of an event stream while nothing
			/// else comes, so that the client and the proxies between see the
			/// connection alive. Zero or less sends none; another interval is
			/// taken between 10 milliseconds and a day.
		bool keysFromRequests = false;
			/// Whether a caller who can manage the chat sets the keys of the
			/// providers, and changes the base URL and servers of a provider
			/// that has a key or is of a kind that uses one; else a request
			/// that does gets 403.
		std::vector<std::string> allowedOrigins;
			/// The origins of pages of other hosts that may call the endpoint,
			/// as a browser names them: scheme://host, and :port unless it is
			/// the default one. "*" allows every origin. A page of the host
			/// the request is sent to needs none, and neither does a request
			/// without an Origin header. Behind a proxy that replaces the Host
			/// header the endpoint does not know that host, and the origins of
			/// its own pages belong here, e.g. https://chat.example.
		std::string loggerName = "AI.ChatEndpoint";
			/// The logger of the endpoint.
		std::vector<std::string> allowedHosts = {};
			/// The names under which the host serves the endpoint, as a
			/// request has them in its Host header but without a port, and
			/// compared without case. A request to any other name gets 403,
			/// but for an IP address, localhost and the names under it, which
			/// need not be here. "*" takes every name, for a host that checks
			/// the Host header itself or stands behind a proxy that does.
		std::size_t maxMessages = 10000;
			/// The limit of the messages of a chat/stream request. They are held
			/// in memory as JSON objects while the turn runs, which takes more
			/// than 1 KB for each beside its text.
	};

	ChatEndpoint() = delete;

	explicit ChatEndpoint(ChatService& service);
		/// Creates the endpoint of the service, which must outlive it.

	ChatEndpoint(ChatService& service, const Params& params);
		/// Creates the endpoint of the service, which must outlive it.

	[[nodiscard]] static bool isRoute(const std::string& route);
		/// Returns true if route is one of the endpoint's.

	void handle(const std::string& route, Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const;
		/// Answers a request to the route, the path below the base without a
		/// leading slash, e.g. "chat/stream". An unknown route gets 404, a
		/// method the route does not take 405 with an Allow header. Never
		/// throws: a reply that cannot be sent, because the client has gone
		/// away, is dropped.

private:
	void health(Poco::Net::HTTPServerResponse& response, const Caller& caller) const;
	void stream(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const;
	void cancel(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const;
	void models(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const;
	void providers(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const;
	void config(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const;
	void key(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const;
	[[nodiscard]] Poco::JSON::Object::Ptr readObject(Poco::Net::HTTPServerRequest& request, std::size_t maxSize) const;
	[[nodiscard]] Poco::JSON::Array::Ptr providerStatus(const Caller& caller) const;

	ChatService& _service;
	const Params _params;
};


} // namespace Poco::AI


#endif // AI_ChatEndpoint_INCLUDED
