//
// Server.h
//
// Library: AI/MCP
// Package: Core
// Module:  Server
//
// Definition of the Server class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_Server_INCLUDED
#define AIMCP_Server_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/Implementation.h"
#include "Poco/JSON/Object.h"
#include "Poco/Mutex.h"
#include <chrono>
#include <cstddef>
#include <functional>
#include <iosfwd>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>


namespace Poco::AI::MCP {


class InputRequiredException;
class TemplateMatcher;


class AIMCP_API Server
	/// An MCP server of protocol revision 2026-07-28. Register tools,
	/// resources and prompts, then serve requests through any transport:
	/// message by message with handle(), or as a newline-delimited stream
	/// with serve() (the stdio transport serves std::cin and std::cout).
	///
	/// The protocol is stateless. Every request carries the protocol revision
	/// and the client's capabilities in its _meta object, so one Server serves
	/// any number of clients and connections at once. It answers:
	///
	///   - server/discover, with the supported revision, the capabilities and
	///     the instructions;
	///   - tools/list and tools/call;
	///   - resources/list, resources/templates/list and resources/read, once
	///     a resource or a resource template is registered;
	///   - prompts/list and prompts/get, once a prompt is registered;
	///   - completion/complete, once a completer is registered.
	///
	/// server/discover advertises the resources, prompts and completions
	/// capabilities only then, and their methods get METHOD_NOT_FOUND before,
	/// as the specification has it for a capability the server does not
	/// advertise.
	///
	/// Every result carries its resultType and, when set, the server info in
	/// its _meta object. Lists come in one page, in name order.
	/// Notifications get no reply. With serve(), notifications/cancelled ends
	/// the subscription or cancels the request that it names.
	///
	/// A handler of tools/call, resources/read or prompts/get that needs
	/// input from the client, from its user or its model, throws an
	/// InputRequiredException: the result is then input_required, with the
	/// requests of the handler, and the client sends the request again with
	/// its answers, which the handler finds in its RequestContext. The server
	/// refuses requests the client declared no capability for with
	/// MISSING_REQUIRED_CLIENT_CAPABILITY, as it does for a handler that
	/// throws a MissingCapabilityException. A handler tells the client how
	/// far it is with RequestContext::progress().
	///
	/// A handler refuses a request with a RequestRefusedException, whose code
	/// and message the client gets. An exception that is none of these three
	/// is a failure: that of a tool becomes a result with isError set and the
	/// text of the exception; for that of a reader, a renderer or a completer
	/// the client gets INTERNAL_ERROR without the text, which the server logs.
	///
	/// A client learns of changes with subscriptions/listen, a request that
	/// stays open: the server sends it a notification when a tool, a prompt,
	/// a resource or a resource template is registered, and when the
	/// application says with notifyResourceUpdated() that a resource has
	/// changed, each to the subscriptions that asked for it. A transport
	/// that can keep the request open, as serve() and the Streamable HTTP
	/// transport do, takes the request to listen() instead of handle(), and
	/// sets RequestContext::subscriptions, so that server/discover
	/// advertises list changes and resource subscriptions.
	///
	/// Registration is thread-safe. Handlers run on the thread that calls
	/// handle() or serve(), outside the server's lock.
	///
	/// A stdio server must keep std::cout for the protocol: nothing else may
	/// write to it, so the application sends its log output to std::cerr or
	/// to a file.
{
public:
	static constexpr std::size_t MAX_COMPLETION_VALUES = 100;
		/// The most suggestions a completion/complete result carries.

	using Completer = std::function<std::vector<std::string> (const std::string& argument, const std::string& value, const std::map<std::string, std::string>& resolved, const RequestContext& context)>;
		/// Suggests values for an argument of a prompt, or for a variable of a
		/// resource template, to a user who is filling it in: argument is its
		/// name, value what the user has typed so far, and resolved the values
		/// of the arguments that are filled in already. Returns the
		/// suggestions, the best first; the server sends the first 100.
		/// Throwing is allowed, as for a Resource::Reader, but a completer
		/// cannot ask the client for input: an InputRequiredException is a
		/// failure like any other.

	using NotificationSink = std::function<void (const Poco::JSON::Object::Ptr& message)>;
		/// Takes the messages of a subscription to the client: the
		/// acknowledgement, the notifications and the closing result. Called
		/// from the threads that change what the server offers, one call at a
		/// time per subscription, and not after unsubscribe() or
		/// closeSubscriptions() has returned. Must not throw, change what the
		/// server offers, or call unsubscribe() or closeSubscriptions(): the
		/// server holds their lock while it calls the sink.

	using SubscriptionHandle = Poco::UInt64;
		/// Names a subscription of the server; zero names none.

	static constexpr std::size_t NO_SUBSCRIPTION_LIMIT = 0;
		/// For listen(): any number of subscriptions.

	struct ListenResult
		/// What listen() answers.
	{
		Poco::JSON::Object::Ptr reply;
			/// The reply; null while the subscription lasts and for a
			/// notification.
		SubscriptionHandle subscription = 0;
			/// The subscription that began; zero if none did.
		bool full = false;
			/// True if the request was refused at the subscription limit.
	};

	enum class CacheScope
		/// Whether caches may share what the server lists and returns.
	{
		PUBLIC,  /// The same for every caller.
		PRIVATE  /// May depend on the caller's authorization.
	};

	Server();
		/// Creates a server without tools, resources and prompts.

	Server(const Server&) = delete;
	Server(Server&&) = delete;
	Server& operator = (const Server&) = delete;
	Server& operator = (Server&&) = delete;

	~Server();
		/// Destroys the server.

	void registerTool(const Tool& tool);
		/// Registers a tool, replacing a tool of the same name. The schema and
		/// annotation objects must not be changed after registration. A tool
		/// without an input schema is listed with {"type": "object"}.
		///
		/// Throws Poco::InvalidArgumentException if the name is empty, the
		/// tool has no handler, or its input schema does not have the type
		/// "object" or has an x-mcp-header annotation that is not valid (see
		/// Tool::headerAnnotations()), which clients would leave out.

	void registerTool(const std::string& name, const std::string& description, const Poco::JSON::Object::Ptr& inputSchema, Tool::Handler handler);
		/// Registers a tool whose handler does not need the request context.
		///
		/// Throws Poco::InvalidArgumentException if the name is empty, the
		/// handler is empty, or the input schema does not have the type
		/// "object" or has an x-mcp-header annotation that is not valid.

	[[nodiscard]] std::optional<Tool> findTool(const std::string& name) const;
		/// Returns the definition of the tool of that name, or nothing. A
		/// transport checks with it what a call carries besides its message,
		/// e.g. the headers the input schema asks of a call over HTTP.

	void registerResource(const Resource& resource, Resource::Reader reader);
		/// Registers a resource, replacing one with the same URI.
		///
		/// Throws Poco::InvalidArgumentException if the URI is empty or the
		/// reader is empty.

	void registerResourceTemplate(const ResourceTemplate& resourceTemplate, ResourceTemplate::Reader reader);
		/// Registers a resource template, replacing one with the same URI
		/// template. resources/read serves a URI no resource is registered
		/// for with the first template it matches, in the order of the URI
		/// templates.
		///
		/// Throws Poco::InvalidArgumentException if the URI template is empty
		/// or not valid (see ResourceTemplate), or the reader is empty.

	void registerPrompt(const Prompt& prompt, Prompt::Renderer renderer);
		/// Registers a prompt, replacing one of the same name.
		///
		/// Throws Poco::InvalidArgumentException if the name is empty or the
		/// renderer is empty.

	void registerPromptCompleter(const std::string& promptName, Completer completer);
		/// Registers the completer that suggests values for the arguments of
		/// a prompt, replacing the one the prompt had. completion/complete
		/// answers for a prompt without one with no suggestions.
		///
		/// Throws Poco::InvalidArgumentException if the name is empty or the
		/// completer is empty.

	void registerResourceCompleter(const std::string& uriTemplate, Completer completer);
		/// Registers the completer that suggests values for the variables of
		/// a resource template, replacing the one the template had.
		/// completion/complete answers for a template without one with no
		/// suggestions.
		///
		/// Throws Poco::InvalidArgumentException if the URI template is empty
		/// or the completer is empty.

	void setServerInfo(const Implementation& info);
		/// Sets the name and version the server reports in the _meta object
		/// of every result, Implementation::library() by default. Without a
		/// name, results carry no server info; the specification asks a
		/// server to send it unless it is told not to.

	void setInstructions(const std::string& instructions);
		/// Sets the instructions server/discover returns.

	void setCacheHints(std::chrono::milliseconds ttl, CacheScope scope);
		/// Sets the caching hints of the results of server/discover, the lists
		/// and resources/read: how long a client may keep them, and whether
		/// caches may share them. The default is zero, stale at once, and
		/// PRIVATE.

	void setLoggerName(const std::string& name);
		/// Sets the logger to which the server writes, at the error level,
		/// why a request failed, "AI.MCP.Server" by default. The reply to
		/// such a request says no more than "Internal error", and goes out
		/// also when the log fails.

	[[nodiscard]] Poco::JSON::Object::Ptr handle(const Poco::JSON::Object::Ptr& message, const RequestContext& context = RequestContext());
		/// Message-level ingress: handles one parsed JSON-RPC message and
		/// returns the reply, or null for a notification. The transport sets
		/// the identity of the context; the server adds what the request's
		/// _meta object carries. Never throws: an exception of a handler or
		/// of the server ends in the reply.
		///
		/// A message that is neither a valid request nor a valid notification
		/// (no jsonrpc 2.0, no method, an id that is neither a string nor an
		/// integer) gets an INVALID_REQUEST reply, without an id when it has
		/// none that can be read. Only a valid notification gets no reply.
		///
		/// The message holds its objects and arrays as the parser does, by
		/// Poco::JSON::Object::Ptr and Poco::JSON::Array::Ptr. A request that
		/// holds one by value where the server reads an object or an array
		/// gets an INVALID_PARAMS reply. Only what the client capabilities
		/// hold is taken in both forms.

	[[nodiscard]] ListenResult listen(const Poco::JSON::Object::Ptr& message, const RequestContext& context, const NotificationSink& sink, std::size_t maxSubscriptions = NO_SUBSCRIPTION_LIMIT);
		/// Ingress of a transport that can keep a request open: for a
		/// subscriptions/listen request, sends the acknowledgement to the
		/// sink, starts the subscription and returns its handle without a
		/// reply. The transport ends the subscription with unsubscribe() when
		/// the client cancels the request or goes away.
		///
		/// With a limit, a request beyond maxSubscriptions is answered with
		/// INTERNAL_ERROR and full set.
		///
		/// A refused request, and any other message, is answered as handle()
		/// answers it. Never throws.

	void unsubscribe(SubscriptionHandle subscription);
		/// Ends a subscription without a word to the client, which has
		/// cancelled it or has gone. The sink of the subscription is not
		/// called once this has returned. Does nothing for a handle of no
		/// subscription.

	[[nodiscard]] bool subscribed(SubscriptionHandle subscription) const;
		/// Returns true while the subscription lasts: until unsubscribe()
		/// or closeSubscriptions() ends it.

	[[nodiscard]] std::size_t subscriptionCount() const;
		/// Returns the number of subscriptions that last.

	void closeSubscriptions();
		/// Ends every subscription, e.g. before shutdown: sends each, once and
		/// as its last message, the result of its subscriptions/listen
		/// request. A subscription counts for subscribed() until its result
		/// has gone to its sink.
		///
		/// Note: a subscriptions/listen request that arrives meanwhile may
		/// start a subscription that lasts; stop taking requests first.

	void notifyResourceUpdated(const std::string& uri) const;
		/// Tells the subscriptions that asked for the updates of the resource
		/// that it has changed, with notifications/resources/updated. The
		/// application calls it when the contents of a resource change.

	void serve(std::istream& in, std::ostream& out, std::size_t maxMessageSize = DEFAULT_MAX_MESSAGE_SIZE, std::size_t maxMessageValues = DEFAULT_MAX_MESSAGE_VALUES);
		/// Stream-level ingress: reads newline-delimited messages from in,
		/// writes the replies to out, and returns at the end of in. The
		/// notifications of a handler go to out ahead of its reply, and
		/// those of the subscriptions the client opens with
		/// subscriptions/listen as they happen, from the threads that cause
		/// them, until the client cancels the request or in ends; a client
		/// that does not read out holds those threads up, as it holds up
		/// the replies. A line
		/// that is not JSON, or has more than maxMessageValues values, gets a
		/// Parse error reply; a line that is JSON but not an object (a scalar,
		/// or a batch) or is longer than maxMessageSize bytes gets an Invalid
		/// Request reply. These replies carry no id.
		///
		/// The handlers run one after the other, on the calling thread, while
		/// another thread reads up to 16 messages ahead. A
		/// notifications/cancelled thus reaches the handler of its request
		/// through RequestContext::isCancelled(). A cancelled request gets no
		/// reply, and one that still waits does not run. A notification that
		/// is not valid cancels nothing. Nor does the end of in: every request
		/// before it is answered.
		///
		/// As in is read while out is written, they are one stream only if it
		/// can do both at a time, like that of a Poco::Net::StreamSocket; that
		/// of a secure socket cannot.
		///
		/// A process that a handler starts must not share the standard input
		/// that serve() reads: it could take a message, and on Windows some
		/// programs, such as git, hang until the next message comes. Launch it
		/// with a pipe for its input, or with PROCESS_CLOSE_STDIN.
		///
		/// A reply that has no JSON form, e.g. a tool result with a
		/// Poco::Timespan in its structured content, is replaced by
		/// an INTERNAL_ERROR reply with the id of the request, and the reason
		/// goes to the log (see setLoggerName()).
		///
		/// Throws Poco::WriteFileException when out fails, so that a server
		/// whose client has gone away stops, but not before in gives its next
		/// message or ends. Throws Poco::SystemException if the reading thread
		/// cannot be started.

private:
	struct ResourceEntry
	{
		Resource resource;
		Resource::Reader reader;
	};

	struct TemplateEntry
	{
		ResourceTemplate resourceTemplate;
		std::shared_ptr<const TemplateMatcher> pMatcher;
		ResourceTemplate::Reader reader;
	};

	struct PromptEntry
	{
		Prompt prompt;
		Prompt::Renderer renderer;
	};

	struct Features
		/// What the server has to offer besides tools.
	{
		bool resources = false;
		bool prompts = false;
		bool completions = false;
	};

	class Subscription;

	enum class Change
		/// What a subscription is told about.
	{
		TOOLS,
		PROMPTS,
		RESOURCES,
		RESOURCE
	};

	struct Settings
	{
		Implementation serverInfo;
		std::string instructions;
		std::chrono::milliseconds ttl{0};
		CacheScope scope = CacheScope::PRIVATE;
		std::string loggerName = "AI.MCP.Server";
	};

	[[nodiscard]] Poco::JSON::Object::Ptr answer(const Poco::JSON::Object::Ptr& message, const RequestContext& context, const NotificationSink* pSink, ListenResult* pResult, std::size_t maxSubscriptions);
	[[nodiscard]] Poco::JSON::Object::Ptr dispatch(const Request::Id& id, const std::string& method, const Poco::JSON::Object::Ptr& params, const RequestContext& context) const;
	[[nodiscard]] Poco::JSON::Object::Ptr dispatchWithInput(const Request::Id& id, const std::string& method, const Poco::JSON::Object::Ptr& params, RequestContext& context) const;
	[[nodiscard]] Poco::JSON::Object::Ptr failed(const Request::Id& id, const std::string& method, const std::string& what) const;
	[[nodiscard]] Poco::JSON::Object::Ptr exceptionReply(const Request::Id& id, const std::string& method) const;
	[[nodiscard]] Poco::JSON::Object::Ptr onDiscover(const Request::Id& id, const RequestContext& context) const;
	[[nodiscard]] Poco::JSON::Object::Ptr onListen(const Request::Id& id, const Poco::JSON::Object::Ptr& params, const NotificationSink& sink, ListenResult& result, std::size_t maxSubscriptions);
	void publish(Change change, const std::string& uri = std::string()) const;
	[[nodiscard]] Poco::JSON::Object::Ptr onToolsList(const Request::Id& id, const Poco::JSON::Object::Ptr& params) const;
	[[nodiscard]] Poco::JSON::Object::Ptr onToolsCall(const Request::Id& id, const Poco::JSON::Object::Ptr& params, const RequestContext& context) const;
	[[nodiscard]] Poco::JSON::Object::Ptr onResourcesList(const Request::Id& id, const Poco::JSON::Object::Ptr& params) const;
	[[nodiscard]] Poco::JSON::Object::Ptr onResourceTemplatesList(const Request::Id& id, const Poco::JSON::Object::Ptr& params) const;
	[[nodiscard]] Poco::JSON::Object::Ptr onResourcesRead(const Request::Id& id, const Poco::JSON::Object::Ptr& params, const RequestContext& context) const;
	[[nodiscard]] Poco::JSON::Object::Ptr onPromptsList(const Request::Id& id, const Poco::JSON::Object::Ptr& params) const;
	[[nodiscard]] Poco::JSON::Object::Ptr onPromptsGet(const Request::Id& id, const Poco::JSON::Object::Ptr& params, const RequestContext& context) const;
	[[nodiscard]] Poco::JSON::Object::Ptr onComplete(const Request::Id& id, const Poco::JSON::Object::Ptr& params, const RequestContext& context) const;
	[[nodiscard]] Poco::JSON::Object::Ptr findCompleter(const Request::Id& id, const Poco::JSON::Object::Ptr& ref, Completer& completer) const;
	[[nodiscard]] Poco::JSON::Object::Ptr complete(const Request::Id& id, Poco::JSON::Object::Ptr result, bool cacheable) const;
	[[nodiscard]] Poco::JSON::Object::Ptr inputRequired(const Request::Id& id, const std::string& method, const InputRequiredException& exc, const RequestContext& context) const;
	[[nodiscard]] Poco::JSON::Object::Ptr finish(const Request::Id& id, Poco::JSON::Object::Ptr result, const std::string& resultType, const Settings& current) const;
	[[nodiscard]] Settings settings() const;
	[[nodiscard]] Features features() const;

	mutable Poco::FastMutex _mutex;
	std::map<std::string, Tool> _tools;
	std::map<std::string, ResourceEntry> _resources;
	std::shared_ptr<const std::vector<TemplateEntry>> _pTemplates = std::make_shared<const std::vector<TemplateEntry>>();
		/// In URI template order. A registration replaces the vector, so that
		/// readers match URIs without the lock.
	std::map<std::string, PromptEntry> _prompts;
	std::map<std::string, Completer> _promptCompleters;
	std::map<std::string, Completer> _resourceCompleters;
	std::map<SubscriptionHandle, std::shared_ptr<Subscription>> _subscriptions;
	SubscriptionHandle _lastSubscription = 0;
	Settings _settings;
};


} // namespace Poco::AI::MCP


#endif // AIMCP_Server_INCLUDED
