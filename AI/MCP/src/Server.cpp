//
// Server.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  Server
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/Server.h"
#include "InputMethods.h"
#include "TemplateMatcher.h"
#include "Poco/AI/MCP/InputRequests.h"
#include "Poco/AI/MCP/Logging.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/JSON/Array.h"
#include "Poco/Exception.h"
#include "Poco/JSONString.h"
#include "Poco/Message.h"
#include "Poco/String.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <istream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <ostream>
#include <ranges>
#include <set>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>


namespace Poco::AI::MCP {


namespace
{
	using Id = Request::Id;
	using ErrorCode = Response::ErrorCode;

	constexpr Poco::Int64 MAX_TTL_MILLISECONDS = 9007199254740991;
		/// The longest time a client may keep a result: a larger number is
		/// outside the safe range of JavaScript, and a client may refuse it.


	[[nodiscard]] Poco::JSON::Object::Ptr invalidParams(const Id& id, const std::string& message, const Poco::JSON::Object::Ptr& pData = nullptr)
	{
		return Response::error(id, ErrorCode::INVALID_PARAMS, message, pData);
	}


	[[nodiscard]] Poco::JSON::Object::Ptr unsupportedVersion(const Id& id, const Poco::Dynamic::Var& requested)
		/// The error that names the supported revision, in its message and in
		/// its data, and the one the request asked for: empty when it named
		/// none.
	{
		Poco::JSON::Array::Ptr pSupported = new Poco::JSON::Array;
		pSupported->add(std::string(PROTOCOL_VERSION));
		Poco::JSON::Object::Ptr pData = new Poco::JSON::Object;
		pData->set("supported", pSupported);
		pData->set("requested", requested.isString() ? requested.extract<std::string>() : std::string());
		return Response::error(id, ErrorCode::UNSUPPORTED_PROTOCOL_VERSION, std::string("Unsupported protocol version: this server implements ") + PROTOCOL_VERSION, pData);
	}


	[[nodiscard]] bool hasCursor(const Poco::JSON::Object::Ptr& pParams)
	{
		return pParams != nullptr && pParams->has("cursor");
	}


	[[nodiscard]] Poco::JSON::Object::Ptr invalidCursor(const Id& id)
		/// Every list comes in one page, so no cursor is valid.
	{
		return invalidParams(id, "Invalid cursor");
	}


	[[nodiscard]] Poco::JSON::Object::Ptr missingCapabilities(const Id& id, const Poco::JSON::Object::Ptr& pRequired)
		/// The error that carries, in its data, the capabilities the client
		/// did not declare.
	{
		const std::vector<std::string> names = pRequired->getNames();
		Poco::JSON::Object::Ptr pData = new Poco::JSON::Object;
		pData->set("requiredCapabilities", pRequired);
		return Response::error(id, ErrorCode::MISSING_REQUIRED_CLIENT_CAPABILITY,
			"Missing required client capability: " + Poco::cat(std::string(", "), names.begin(), names.end()), pData);
	}


	[[nodiscard]] Poco::JSON::Object::Ptr missingCapability(const Id& id, const std::string& capability)
	{
		Poco::JSON::Object::Ptr pRequired = new Poco::JSON::Object;
		pRequired->set(capability, Poco::JSON::Object::Ptr(new Poco::JSON::Object));
		return missingCapabilities(id, pRequired);
	}


	[[nodiscard]] Poco::JSON::Object::Ptr subscriptionMeta(const Id& id)
		/// The _meta object of a message of a subscription, which names the
		/// subscription by the id of its request.
	{
		Poco::JSON::Object::Ptr pMeta = new Poco::JSON::Object;
		pMeta->set(META_SUBSCRIPTION_ID, id);
		return pMeta;
	}


	[[nodiscard]] bool readObject(const Poco::JSON::Object::Ptr& pObject, const std::string& name, Poco::JSON::Object::Ptr& pMember)
		/// Sets pMember to the member of that name, null without it, and
		/// returns true; false for any other value, an object held by value
		/// included.
	{
		pMember = pObject->getObject(name);
		return pMember != nullptr || !pObject->has(name);
	}


	[[nodiscard]] bool flag(const Poco::JSON::Object::Ptr& pFilter, const std::string& name, bool& value)
		/// Sets value to a boolean member of a notification filter, false
		/// without the member, and returns true; false for a member that is
		/// no boolean.
	{
		value = false;
		if (!pFilter->has(name)) return true;
		const Poco::Dynamic::Var member = pFilter->get(name);
		if (!member.isBoolean()) return false;
		value = member.extract<bool>();
		return true;
	}


	[[nodiscard]] bool stringMembers(const Poco::JSON::Object::Ptr& pObject, std::map<std::string, std::string>& values)
		/// Sets values to the members of the object and returns true, if all
		/// of them are strings.
	{
		for (const std::string& name: pObject->getNames())
		{
			const Poco::Dynamic::Var value = pObject->get(name);
			if (!value.isString()) return false;
			values[name] = value.extract<std::string>();
		}
		return true;
	}


	constexpr auto uriTemplateOf = [](const auto& entry) -> const std::string&
	{
		return entry.resourceTemplate.uriTemplate;
	};


	[[nodiscard]] Poco::JSON::Object::Ptr readMeta(const Id& id, const std::string& method, const Poco::JSON::Object::Ptr& pParams, RequestContext& context)
		/// Adds what the request's _meta object carries to the context and
		/// returns null, or returns the error reply for a missing or invalid
		/// _meta object.
	{
		static const std::string META("_meta");
		static const std::string VERSION(META_PROTOCOL_VERSION);
		static const std::string CAPABILITIES(META_CLIENT_CAPABILITIES);
		static const std::string CLIENT_INFO(META_CLIENT_INFO);
		static const std::string PROGRESS_TOKEN("progressToken");

		const Poco::JSON::Object::Ptr pMeta = pParams != nullptr ? pParams->getObject(META) : Poco::JSON::Object::Ptr();
		if (pMeta == nullptr && pParams != nullptr && pParams->isObject(META))
		{
			// An object held by value. Taken as missing, it would make an
			// initialize that of a client of an earlier revision.
			return invalidParams(id, "The _meta must be an object");
		}
		const Poco::Dynamic::Var version = pMeta != nullptr ? pMeta->get(VERSION) : Poco::Dynamic::Var();
		if (method == "initialize" && !version.isString())
		{
			// A client of an earlier revision: tell it which revision this server speaks. With a
			// revision in _meta, initialize is a method this revision does not have.
			return unsupportedVersion(id, pParams != nullptr ? pParams->get("protocolVersion") : Poco::Dynamic::Var());
		}
		if (pMeta == nullptr)
		{
			return invalidParams(id, "The request has no _meta object");
		}
		if (!version.isString())
		{
			return invalidParams(id, std::string("The _meta object has no ") + META_PROTOCOL_VERSION);
		}
		if (version.extract<std::string>() != PROTOCOL_VERSION)
		{
			return unsupportedVersion(id, version);
		}
		const Poco::JSON::Object::Ptr pCapabilities = pMeta->getObject(CAPABILITIES);
		if (pCapabilities == nullptr)
		{
			return invalidParams(id, std::string("The _meta object has no ") + META_CLIENT_CAPABILITIES);
		}
		const Poco::JSON::Object::Ptr pClientInfo = pMeta->getObject(CLIENT_INFO);
		if (pClientInfo == nullptr && pMeta->isObject(CLIENT_INFO))
		{
			// An object held by value. What is no object at all counts as no
			// client info, which is for display only.
			return invalidParams(id, std::string("The ") + META_CLIENT_INFO + " must be an object");
		}

		context.protocolVersion = version.extract<std::string>();
		context.clientCapabilities = pCapabilities;
		context.clientInfo = Implementation::fromObject(pClientInfo);
		// A progress token is a string or an integer, as an id is.
		const Poco::Dynamic::Var progressToken = pMeta->get(PROGRESS_TOKEN);
		context.progressToken = isValidId(progressToken) ? progressToken : Poco::Dynamic::Var();
		return Poco::JSON::Object::Ptr();
	}


	[[nodiscard]] Poco::JSON::Object::Ptr readArguments(const Id& id, const Poco::JSON::Object::Ptr& pParams, const char* invalid, Poco::JSON::Object::Ptr& pArguments)
		/// Sets pArguments to the request's arguments object, an empty one if
		/// there is none, and returns null. Returns the error reply with the
		/// message invalid for any other value, an object put in by value
		/// included.
	{
		static const std::string ARGUMENTS("arguments");

		if (!readObject(pParams, ARGUMENTS, pArguments)) return invalidParams(id, invalid);
		if (pArguments == nullptr) pArguments = new Poco::JSON::Object;
		return Poco::JSON::Object::Ptr();
	}


	[[nodiscard]] std::string keyOf(const Poco::Dynamic::Var& id)
		/// The key of a valid request id: "1" and 1 are two ids.
	{
		return (id.isString() ? "s:" : "i:") + id.toString();
	}


	[[nodiscard]] Poco::Dynamic::Var cancelledId(const Poco::JSON::Object::Ptr& pMessage)
		/// The id of the request that a message cancels; empty unless it is a
		/// valid notifications/cancelled. A message that the server refuses, and
		/// one with an id of its own, cancels nothing.
	{
		if (pMessage->has("id") || pMessage->optValue<std::string>("jsonrpc", "") != JSONRPC_VERSION) return Poco::Dynamic::Var();
		const Poco::Dynamic::Var method = pMessage->get("method");
		if (!method.isString() || method.extract<std::string>() != "notifications/cancelled") return Poco::Dynamic::Var();
		if (!pMessage->isObject("params")) return Poco::Dynamic::Var();
		const Poco::Dynamic::Var requestId = pMessage->getObject("params")->get("requestId");
		return isValidId(requestId) ? requestId : Poco::Dynamic::Var();
	}


	class StreamSubscriptions
		/// The subscriptions of a stream that Server::serve() serves, by
		/// request id, at most LIMIT. They end with the stream, which their
		/// sink writes to.
	{
	public:
		explicit StreamSubscriptions(Server& server);
		~StreamSubscriptions();

		StreamSubscriptions() = delete;
		StreamSubscriptions(const StreamSubscriptions&) = delete;
		StreamSubscriptions(StreamSubscriptions&&) = delete;
		StreamSubscriptions& operator = (const StreamSubscriptions&) = delete;
		StreamSubscriptions& operator = (StreamSubscriptions&&) = delete;

		[[nodiscard]] Poco::JSON::Object::Ptr listen(const Poco::JSON::Object::Ptr& pMessage, const Id& id, const RequestContext& context, const Server::NotificationSink& sink);
			/// Answers a subscriptions/listen request. One with the id of a
			/// lasting subscription replaces it once the server takes it, and
			/// leaves it if refused.

		void cancel(const Poco::Dynamic::Var& requestId);
			/// Ends the subscription of the request, if it has one.

	private:
		static constexpr std::size_t LIMIT = 64;

		Server& _server;
		std::map<std::string, Server::SubscriptionHandle> _subscriptions;
	};


	StreamSubscriptions::StreamSubscriptions(Server& server):
		_server(server)
	{
	}


	StreamSubscriptions::~StreamSubscriptions()
	{
		for (const Server::SubscriptionHandle subscription: std::views::values(_subscriptions))
		{
			try
			{
				_server.unsubscribe(subscription);
			}
			catch (...)
			{
				poco_unexpected();
			}
		}
	}


	Poco::JSON::Object::Ptr StreamSubscriptions::listen(const Poco::JSON::Object::Ptr& pMessage, const Id& id, const RequestContext& context, const Server::NotificationSink& sink)
	{
		// Those the server has ended leave room.
		std::erase_if(_subscriptions, [this](const auto& entry) { return !_server.subscribed(entry.second); });
		const auto [it, added] = _subscriptions.try_emplace(keyOf(id), 0);
		if (added && _subscriptions.size() > LIMIT)
		{
			_subscriptions.erase(it);
			return Response::error(id, ErrorCode::INTERNAL_ERROR, "Too many subscriptions");
		}
		const Server::ListenResult result = _server.listen(pMessage, context, sink);
		if (result.subscription != 0)
		{
			_server.unsubscribe(it->second);
			it->second = result.subscription;
		}
		else if (added)
		{
			_subscriptions.erase(it);
		}
		return result.reply;
	}


	void StreamSubscriptions::cancel(const Poco::Dynamic::Var& requestId)
	{
		if (const auto it = _subscriptions.find(keyOf(requestId)); it != _subscriptions.end())
		{
			_server.unsubscribe(it->second);
			_subscriptions.erase(it);
		}
	}


	class StreamMessages
		/// Reads the messages of a stream that Server::serve() serves on a
		/// thread of its own, so that the cancel of a request arrives while
		/// its handler runs. They come out in the order of the stream.
	{
	public:
		struct Message
		{
			Poco::JSON::Object::Ptr pObject;
				/// Null for a line that is no message; then there is a refusal.
			Poco::JSON::Object::Ptr pRefusal;
			std::string method;
			Poco::Dynamic::Var id;
			Poco::Dynamic::Var cancelledId;
				/// The id of the request that this message cancels; empty if it
				/// cancels none.
			std::atomic<bool> cancelled{false};
				/// Whether the client has cancelled this request.
		};

		StreamMessages(std::istream& in, std::size_t maxMessageSize, std::size_t maxMessageValues);
			/// Starts to read.
			///
			/// Throws Poco::SystemException if the thread cannot be started.

		~StreamMessages();
			/// Ends the reading, once the stream gives its next message or
			/// ends, and leaves the stream in the state it was read to.

		StreamMessages() = delete;
		StreamMessages(const StreamMessages&) = delete;
		StreamMessages(StreamMessages&&) = delete;
		StreamMessages& operator = (const StreamMessages&) = delete;
		StreamMessages& operator = (StreamMessages&&) = delete;

		[[nodiscard]] std::shared_ptr<const Message> next();
			/// Waits for the next message; null at the end of the stream.
			/// The message before it counts as answered. Throws what reading
			/// the stream threw.

	private:
		static constexpr std::size_t LIMIT = 16;
			/// The most messages that wait: a client that sends more is held
			/// up, as it is by a server that does not read.

		void read(std::size_t maxMessageSize, std::size_t maxMessageValues);
		void cancel(const Poco::Dynamic::Var& requestId);

		std::istream& _in;
		std::istream _reader;
			/// Reads the buffer of the stream with a state of its own: the
			/// replies may go out on the same stream, whose end of the input
			/// must not stop them. Nor does it flush a stream that is tied to
			/// the other one, as std::cout is to std::cin.
		std::mutex _mutex;
		std::condition_variable _changed;
		std::deque<std::shared_ptr<Message>> _waiting;
		std::shared_ptr<Message> _pCurrent;
		std::exception_ptr _pFailure;
		bool _ended = false;
		bool _stopped = false;
		std::thread _thread;
	};


	StreamMessages::StreamMessages(std::istream& in, std::size_t maxMessageSize, std::size_t maxMessageValues):
		_in(in),
		_reader(in.rdbuf())
	{
		_reader.clear(in.rdstate());
		_reader.exceptions(in.exceptions());
		try
		{
			_thread = std::thread([this, maxMessageSize, maxMessageValues]() { read(maxMessageSize, maxMessageValues); });
		}
		catch (const std::system_error& exc)
		{
			throw Poco::SystemException("Cannot start the thread that reads the MCP messages", exc.what());
		}
	}


	StreamMessages::~StreamMessages()
	{
		try
		{
			{
				const std::scoped_lock lock(_mutex);
				_stopped = true;
			}
			_changed.notify_all();
			_thread.join();
			_in.setstate(_reader.rdstate());
		}
		catch (const std::ios_base::failure&)
		{
			// The stream has its state, and next() has thrown the exception.
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	std::shared_ptr<const StreamMessages::Message> StreamMessages::next()
	{
		std::unique_lock lock(_mutex);
		_pCurrent = nullptr;
		_changed.wait(lock, [this]() { return _ended || !_waiting.empty(); });
		if (_waiting.empty())
		{
			if (_pFailure != nullptr) std::rethrow_exception(_pFailure);
			return nullptr;
		}
		_pCurrent = _waiting.front();
		_waiting.pop_front();
		_changed.notify_all();
		return _pCurrent;
	}


	void StreamMessages::read(std::size_t maxMessageSize, std::size_t maxMessageValues)
	{
		std::exception_ptr pFailure;
		try
		{
			for (;;)
			{
				const auto pMessage = std::make_shared<Message>();
				try
				{
					pMessage->pObject = readMessage(_reader, maxMessageSize, maxMessageValues);
					if (pMessage->pObject == nullptr) break;
					const Poco::Dynamic::Var name = pMessage->pObject->get("method");
					if (name.isString()) pMessage->method = name.extract<std::string>();
					pMessage->id = pMessage->pObject->get("id");
					pMessage->cancelledId = cancelledId(pMessage->pObject);
				}
				catch (const MCPException& exc)
				{
					pMessage->pObject = nullptr;
					pMessage->pRefusal = Response::error(Id(), static_cast<ErrorCode>(exc.code()), exc.message());
				}
				std::unique_lock lock(_mutex);
				if (!pMessage->cancelledId.isEmpty()) cancel(pMessage->cancelledId);
				_changed.wait(lock, [this]() { return _stopped || _waiting.size() < LIMIT; });
				if (_stopped) break;
				_waiting.push_back(pMessage);
				_changed.notify_all();
			}
		}
		catch (...)
		{
			pFailure = std::current_exception();
		}
		const std::scoped_lock lock(_mutex);
		_pFailure = pFailure;
		_ended = true;
		_changed.notify_all();
	}


	void StreamMessages::cancel(const Poco::Dynamic::Var& requestId)
	{
		const std::string key = keyOf(requestId);
		const auto cancelIf = [&key](const std::shared_ptr<Message>& pMessage)
		{
			if (pMessage != nullptr && isValidId(pMessage->id) && keyOf(pMessage->id) == key) pMessage->cancelled = true;
		};
		cancelIf(_pCurrent);
		std::ranges::for_each(_waiting, cancelIf);
	}
}


class Server::Subscription
	/// A subscriptions/listen request that lasts. Its mutex is held while
	/// the sink is called and to end it, so the sink is not called after
	/// the end.
{
public:
	struct Filter
		/// The notifications the client asked for.
	{
		bool tools = false;
		bool prompts = false;
		bool resources = false;
		std::set<std::string> uris;
			/// The resources whose updates the client asked for.
	};

	Subscription(const Id& id, const Filter& filter, const NotificationSink& sink);
	~Subscription() = default;

	Subscription() = delete;
	Subscription(const Subscription&) = delete;
	Subscription(Subscription&&) = delete;
	Subscription& operator = (const Subscription&) = delete;
	Subscription& operator = (Subscription&&) = delete;

	[[nodiscard]] static std::string readFilter(const Poco::JSON::Object::Ptr& params, Filter& filter);
		/// Sets filter from the parameters of a subscriptions/listen request
		/// and returns an empty string, or returns what is wrong with them.

	[[nodiscard]] const Id& id() const;
		/// Returns the id of the request, which its messages carry.

	[[nodiscard]] Poco::JSON::Object::Ptr acknowledgement() const;
		/// Returns the notification that tells the client which
		/// notifications the subscription brings.

	[[nodiscard]] bool wants(Change change, const std::string& uri) const;
		/// Returns true if the client asked to be told of the change.

	[[nodiscard]] bool begin(const std::function<bool ()>& registration, const Poco::JSON::Object::Ptr& pAcknowledgement);
		/// Calls registration and, if it returns true, delivers the
		/// acknowledgement, all under the mutex. Returns what registration
		/// returns.

	void deliver(const Poco::JSON::Object::Ptr& pMessage);
		/// Sends a message, unless the subscription has ended.

	[[nodiscard]] bool close(const Poco::JSON::Object::Ptr& pMessage);
		/// Sends the last message and ends the subscription under one lock.
		/// Returns false, and sends nothing, if the subscription had ended.

	void end();
		/// Ends the subscription; waits for a message on its way to the sink.

private:
	void call(const Poco::JSON::Object::Ptr& pMessage) const;
		/// Hands a message to the sink, with the mutex held. What the sink
		/// throws against its contract is dropped: a subscription is no
		/// reason for the change that caused the message to fail.

	const Id _id;
	const Filter _filter;
	const NotificationSink _sink;
	Poco::FastMutex _mutex;
	bool _ended = false;
};


Server::Subscription::Subscription(const Id& id, const Filter& filter, const NotificationSink& sink):
	_id(id),
	_filter(filter),
	_sink(sink)
{
}


std::string Server::Subscription::readFilter(const Poco::JSON::Object::Ptr& params, Filter& filter)
{
	const Poco::JSON::Object::Ptr pFilter = params->getObject("notifications");
	if (pFilter == nullptr)
	{
		return "A subscriptions/listen request needs a notifications object";
	}
	if (!flag(pFilter, "toolsListChanged", filter.tools)
		|| !flag(pFilter, "promptsListChanged", filter.prompts)
		|| !flag(pFilter, "resourcesListChanged", filter.resources))
	{
		return "The list changes of a notification filter must be booleans";
	}
	if (pFilter->has("resourceSubscriptions"))
	{
		const Poco::JSON::Array::Ptr pURIs = pFilter->getArray("resourceSubscriptions");
		if (pURIs == nullptr)
		{
			return "The resourceSubscriptions of a notification filter must be an array of strings";
		}
		for (const Poco::Dynamic::Var& uri: *pURIs)
		{
			if (!uri.isString())
			{
				return "The resourceSubscriptions of a notification filter must be an array of strings";
			}
			filter.uris.insert(uri.extract<std::string>());
		}
	}
	return std::string();
}


const Id& Server::Subscription::id() const
{
	return _id;
}


Poco::JSON::Object::Ptr Server::Subscription::acknowledgement() const
{
	Poco::JSON::Object::Ptr pHonored = new Poco::JSON::Object;
	if (_filter.tools) pHonored->set("toolsListChanged", true);
	if (_filter.prompts) pHonored->set("promptsListChanged", true);
	if (_filter.resources) pHonored->set("resourcesListChanged", true);
	if (!_filter.uris.empty())
	{
		Poco::JSON::Array::Ptr pURIs = new Poco::JSON::Array;
		for (const std::string& uri: _filter.uris) pURIs->add(uri);
		pHonored->set("resourceSubscriptions", pURIs);
	}
	Poco::JSON::Object::Ptr pParams = new Poco::JSON::Object;
	pParams->set("_meta", subscriptionMeta(_id));
	pParams->set("notifications", pHonored);
	return Request::makeNotification("notifications/subscriptions/acknowledged", pParams);
}


bool Server::Subscription::wants(Change change, const std::string& uri) const
{
	return (change == Change::TOOLS && _filter.tools)
		|| (change == Change::PROMPTS && _filter.prompts)
		|| (change == Change::RESOURCES && _filter.resources)
		|| (change == Change::RESOURCE && _filter.uris.contains(uri));
}


bool Server::Subscription::begin(const std::function<bool ()>& registration, const Poco::JSON::Object::Ptr& pAcknowledgement)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (!registration()) return false;
	call(pAcknowledgement);
	return true;
}


void Server::Subscription::deliver(const Poco::JSON::Object::Ptr& pMessage)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (!_ended) call(pMessage);
}


bool Server::Subscription::close(const Poco::JSON::Object::Ptr& pMessage)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (_ended) return false;
	call(pMessage);
	_ended = true;
	return true;
}


void Server::Subscription::end()
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_ended = true;
}


void Server::Subscription::call(const Poco::JSON::Object::Ptr& pMessage) const
{
	try
	{
		_sink(pMessage);
	}
	catch (...)
	{
		// Nobody to tell: the sink does not throw.
	}
}


Server::Server()
{
	_settings.serverInfo = Implementation::library();
}


Server::~Server() = default;


void Server::registerTool(const Tool& tool)
{
	if (tool.name.empty())
	{
		throw Poco::InvalidArgumentException("A tool needs a name");
	}
	if (tool.handler == nullptr)
	{
		throw Poco::InvalidArgumentException("A tool needs a handler", tool.name);
	}
	if (tool.inputSchema != nullptr)
	{
		const Poco::Dynamic::Var type = tool.inputSchema->get("type");
		if (!type.isString() || type.extract<std::string>() != "object")
		{
			throw Poco::InvalidArgumentException("The input schema of a tool must have the type object", tool.name);
		}
		try
		{
			static_cast<void>(tool.headerAnnotations());
		}
		catch (const Poco::DataFormatException& exc)
		{
			// A client leaves such a tool out of its list.
			throw Poco::InvalidArgumentException("The input schema of the tool " + tool.name + " has an x-mcp-header annotation that is not valid", exc.message());
		}
	}
	// A handler that is replaced ends after the lock: it may hold what takes
	// its time to end, such as the client of another server.
	Tool entry(tool);
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		std::swap(_tools[tool.name], entry);
	}
	publish(Change::TOOLS);
}


void Server::registerTool(const std::string& name, const std::string& description, const Poco::JSON::Object::Ptr& inputSchema, Tool::Handler handler)
{
	if (handler == nullptr)
	{
		throw Poco::InvalidArgumentException("A tool needs a handler", name);
	}
	Tool tool;
	tool.name = name;
	tool.description = description;
	tool.inputSchema = inputSchema;
	tool.handler = [handler = std::move(handler)](const Poco::JSON::Object::Ptr& arguments, const RequestContext&)
	{
		return handler(arguments);
	};
	registerTool(tool);
}


std::optional<Tool> Server::findTool(const std::string& name) const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	const auto it = _tools.find(name);
	if (it == _tools.end()) return std::nullopt;
	return it->second;
}


void Server::registerResource(const Resource& resource, Resource::Reader reader)
{
	if (resource.uri.empty())
	{
		throw Poco::InvalidArgumentException("A resource needs a URI");
	}
	if (reader == nullptr)
	{
		throw Poco::InvalidArgumentException("A resource needs a reader", resource.uri);
	}
	ResourceEntry entry{resource, std::move(reader)};
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		std::swap(_resources[resource.uri], entry);
	}
	publish(Change::RESOURCES);
}


void Server::registerResourceTemplate(const ResourceTemplate& resourceTemplate, ResourceTemplate::Reader reader)
{
	if (resourceTemplate.uriTemplate.empty())
	{
		throw Poco::InvalidArgumentException("A resource template needs a URI template");
	}
	if (reader == nullptr)
	{
		throw Poco::InvalidArgumentException("A resource template needs a reader", resourceTemplate.uriTemplate);
	}
	std::shared_ptr<const TemplateMatcher> pMatcher;
	try
	{
		pMatcher = std::make_shared<const TemplateMatcher>(resourceTemplate.uriTemplate);
	}
	catch (const Poco::DataFormatException& exc)
	{
		throw Poco::InvalidArgumentException("The URI template " + resourceTemplate.uriTemplate + " is not valid", exc.message());
	}
	TemplateEntry entry{resourceTemplate, std::move(pMatcher), std::move(reader)};
	std::shared_ptr<const std::vector<TemplateEntry>> pReplaced;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		auto pTemplates = std::make_shared<std::vector<TemplateEntry>>(*_pTemplates);
		const auto it = std::ranges::lower_bound(*pTemplates, resourceTemplate.uriTemplate, {}, uriTemplateOf);
		if (it != pTemplates->end() && it->resourceTemplate.uriTemplate == resourceTemplate.uriTemplate)
		{
			*it = std::move(entry);
		}
		else
		{
			pTemplates->insert(it, std::move(entry));
		}
		pReplaced = std::exchange(_pTemplates, std::move(pTemplates));
	}
	publish(Change::RESOURCES);
}


void Server::registerPrompt(const Prompt& prompt, Prompt::Renderer renderer)
{
	if (prompt.name.empty())
	{
		throw Poco::InvalidArgumentException("A prompt needs a name");
	}
	if (renderer == nullptr)
	{
		throw Poco::InvalidArgumentException("A prompt needs a renderer", prompt.name);
	}
	PromptEntry entry{prompt, std::move(renderer)};
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		std::swap(_prompts[prompt.name], entry);
	}
	publish(Change::PROMPTS);
}


void Server::registerPromptCompleter(const std::string& promptName, Completer completer)
{
	if (promptName.empty())
	{
		throw Poco::InvalidArgumentException("A prompt completer needs the name of its prompt");
	}
	if (completer == nullptr)
	{
		throw Poco::InvalidArgumentException("A prompt completer must not be empty", promptName);
	}
	Poco::FastMutex::ScopedLock lock(_mutex);
	std::swap(_promptCompleters[promptName], completer);
}


void Server::registerResourceCompleter(const std::string& uriTemplate, Completer completer)
{
	if (uriTemplate.empty())
	{
		throw Poco::InvalidArgumentException("A resource completer needs the URI template of its resources");
	}
	if (completer == nullptr)
	{
		throw Poco::InvalidArgumentException("A resource completer must not be empty", uriTemplate);
	}
	Poco::FastMutex::ScopedLock lock(_mutex);
	std::swap(_resourceCompleters[uriTemplate], completer);
}


void Server::setServerInfo(const Implementation& info)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_settings.serverInfo = info;
}


void Server::setInstructions(const std::string& instructions)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_settings.instructions = instructions;
}


void Server::setCacheHints(std::chrono::milliseconds ttl, CacheScope scope)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_settings.ttl = ttl;
	_settings.scope = scope;
}


void Server::setLoggerName(const std::string& name)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_settings.loggerName = name;
}


Server::Settings Server::settings() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _settings;
}


Server::Features Server::features() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	Features current;
	current.resources = !_resources.empty() || !_pTemplates->empty();
	current.prompts = !_prompts.empty();
	current.completions = !_promptCompleters.empty() || !_resourceCompleters.empty();
	return current;
}


Poco::JSON::Object::Ptr Server::handle(const Poco::JSON::Object::Ptr& message, const RequestContext& context)
{
	return answer(message, context, nullptr, nullptr, NO_SUBSCRIPTION_LIMIT);
}


Server::ListenResult Server::listen(const Poco::JSON::Object::Ptr& message, const RequestContext& context, const NotificationSink& sink, std::size_t maxSubscriptions)
{
	ListenResult result;
	result.reply = answer(message, context, &sink, &result, maxSubscriptions);
	return result;
}


Poco::JSON::Object::Ptr Server::answer(const Poco::JSON::Object::Ptr& message, const RequestContext& context, const NotificationSink* pSink, ListenResult* pResult, std::size_t maxSubscriptions)
{
	static const std::string ID("id");
	static const std::string METHOD("method");
	static const std::string JSONRPC("jsonrpc");
	static const std::string PARAMS("params");

	if (message == nullptr)
	{
		return Response::error(Id(), ErrorCode::INVALID_REQUEST, "Invalid Request");
	}

	// An id of null is a value that is empty, as a missing one is.
	const Poco::Dynamic::Var idValue = message->get(ID);
	const bool hasId = !idValue.isEmpty() || message->has(ID);
	if (hasId && !isValidId(idValue))
	{
		// Requests carry a string or an integer id, never null.
		return Response::error(Id(), ErrorCode::INVALID_REQUEST, "Invalid Request: the id must be a string or an integer");
	}
	const Id id = hasId ? idValue : Id();

	const Poco::Dynamic::Var method = message->get(METHOD);
	if (message->optValue<std::string>(JSONRPC, "") != JSONRPC_VERSION || !method.isString())
	{
		// Only a well-formed notification goes without a reply.
		return Response::error(id, ErrorCode::INVALID_REQUEST, "Invalid Request");
	}
	if (!hasId)
	{
		return Poco::JSON::Object::Ptr();
	}
	const std::string& name = method.extract<std::string>();

	Poco::JSON::Object::Ptr pParams;
	if (!readObject(message, PARAMS, pParams))
	{
		return invalidParams(id, "The params must be an object");
	}

	RequestContext requestContext(context);
	if (const Poco::JSON::Object::Ptr pError = readMeta(id, name, pParams, requestContext); pError != nullptr)
	{
		return pError;
	}

	try
	{
		// A request to listen is one for a transport that keeps it open;
		// any other transport has no such method.
		if (name == "subscriptions/listen" && pSink != nullptr && *pSink != nullptr && pResult != nullptr)
		{
			return onListen(id, pParams, *pSink, *pResult, maxSubscriptions);
		}
		return takesInput(name) ? dispatchWithInput(id, name, pParams, requestContext) : dispatch(id, name, pParams, requestContext);
	}
	catch (...)
	{
		return exceptionReply(id, name);
	}
}


Poco::JSON::Object::Ptr Server::exceptionReply(const Id& id, const std::string& method) const
	/// The error reply to a request whose handling threw the exception that
	/// is being handled.
{
	try
	{
		throw;
	}
	catch (const MissingCapabilityException& exc)
	{
		return missingCapability(id, exc.capability());
	}
	catch (const RequestRefusedException& exc)
	{
		// The only text of a handler that is meant for the client: another
		// MCPException may be the error of a server the handler asked.
		return Response::error(id, exc.code() != 0 ? static_cast<ErrorCode>(exc.code()) : ErrorCode::INTERNAL_ERROR, exc.message());
	}
	catch (...)
	{
		return failed(id, method, Impl::caughtText());
	}
}


Poco::JSON::Object::Ptr Server::failed(const Id& id, const std::string& method, const std::string& what) const
	/// The reply to a request that failed for a reason the client has no
	/// business to know: the reason goes to the log.
{
	try
	{
		// The reason may quote the client, or another server: escaped, it stays
		// one entry of the log.
		Impl::log(settings().loggerName, Poco::Message::PRIO_ERROR, "MCP request %s failed: %s", method, Poco::toJSON(what, 0));
	}
	catch (...)
	{
		// The request is answered also when there is no memory to escape the
		// reason, which may be long.
	}
	return Response::error(id, ErrorCode::INTERNAL_ERROR, "Internal error");
}


Poco::JSON::Object::Ptr Server::dispatch(const Id& id, const std::string& method, const Poco::JSON::Object::Ptr& params, const RequestContext& context) const
{
	if (method == "server/discover") return onDiscover(id, context);
	if (method == "tools/list") return onToolsList(id, params);
	if (method == "tools/call") return onToolsCall(id, params, context);
	const Features current = features();
	// The methods of a capability server/discover does not advertise are not
	// found.
	if (current.resources)
	{
		if (method == "resources/list") return onResourcesList(id, params);
		if (method == "resources/templates/list") return onResourceTemplatesList(id, params);
		if (method == "resources/read") return onResourcesRead(id, params, context);
	}
	if (current.prompts)
	{
		if (method == "prompts/list") return onPromptsList(id, params);
		if (method == "prompts/get") return onPromptsGet(id, params, context);
	}
	if (current.completions)
	{
		if (method == "completion/complete") return onComplete(id, params, context);
	}
	return Response::error(id, ErrorCode::METHOD_NOT_FOUND, "Method not found: " + method);
}


Poco::JSON::Object::Ptr Server::dispatchWithInput(const Id& id, const std::string& method, const Poco::JSON::Object::Ptr& params, RequestContext& context) const
{
	// A method of a capability the server does not advertise is not found,
	// whatever its params are.
	if (method != "tools/call")
	{
		const Features current = features();
		if ((method == "resources/read" && !current.resources) || (method == "prompts/get" && !current.prompts))
		{
			return dispatch(id, method, params, context);
		}
	}

	static const std::string INPUT_RESPONSES("inputResponses");
	static const std::string REQUEST_STATE("requestState");

	// What the client answers to the input requests of an earlier round, and
	// the request state of that round: a map of objects and a string, else
	// the request is refused before its handler reads them.
	Poco::JSON::Object::Ptr pResponses;
	if (!readObject(params, INPUT_RESPONSES, pResponses))
	{
		return invalidParams(id, "The inputResponses must be an object");
	}
	if (pResponses != nullptr)
	{
		context.inputResponses = pResponses;
		for (const std::string& key: pResponses->getNames())
		{
			if (pResponses->getObject(key) == nullptr)
			{
				return invalidParams(id, "The input response " + key + " must be an object");
			}
		}
	}
	if (params->has(REQUEST_STATE))
	{
		const Poco::Dynamic::Var state = params->get(REQUEST_STATE);
		if (!state.isString())
		{
			return invalidParams(id, "The requestState must be a string");
		}
		context.requestState = state.extract<std::string>();
	}

	try
	{
		if (method == "tools/call") return onToolsCall(id, params, context);
		if (method == "resources/read") return onResourcesRead(id, params, context);
		if (method == "prompts/get") return onPromptsGet(id, params, context);
		return dispatch(id, method, params, context);
	}
	catch (const InputRequiredException& exc)
	{
		return inputRequired(id, method, exc, context);
	}
}


Poco::JSON::Object::Ptr Server::inputRequired(const Id& id, const std::string& method, const InputRequiredException& exc, const RequestContext& context) const
{
	const InputRequests& requests = exc.requests();
	if (requests.empty() && exc.requestState().empty())
	{
		// The client could not tell this result from the one before it.
		return failed(id, method, "an input_required result needs input requests or a request state");
	}
	// A client is asked only for what it declared a capability for.
	const Poco::JSON::Object::Ptr pMissing = requests.missingCapabilities(context.clientCapabilities);
	if (pMissing != nullptr) return missingCapabilities(id, pMissing);
	Poco::JSON::Object::Ptr pResult = new Poco::JSON::Object;
	if (!requests.empty()) pResult->set("inputRequests", requests.toObject());
	if (!exc.requestState().empty()) pResult->set("requestState", exc.requestState());
	return finish(id, pResult, "input_required", settings());
}


Poco::JSON::Object::Ptr Server::complete(const Id& id, Poco::JSON::Object::Ptr result, bool cacheable) const
{
	const Settings current = settings();
	if (cacheable)
	{
		result->set("ttlMs", std::clamp<Poco::Int64>(current.ttl.count(), 0, MAX_TTL_MILLISECONDS));
		result->set("cacheScope", current.scope == CacheScope::PUBLIC ? "public" : "private");
	}
	return finish(id, result, "complete", current);
}


Poco::JSON::Object::Ptr Server::finish(const Id& id, Poco::JSON::Object::Ptr result, const std::string& resultType, const Settings& current) const
{
	result->set("resultType", resultType);
	if (!current.serverInfo.empty())
	{
		Poco::JSON::Object::Ptr pMeta = new Poco::JSON::Object;
		pMeta->set(META_SERVER_INFO, current.serverInfo.toObject());
		result->set("_meta", pMeta);
	}
	return Response::result(id, result);
}


Poco::JSON::Object::Ptr Server::onDiscover(const Id& id, const RequestContext& context) const
{
	const Features current = features();
	// A client can be told of changes over a transport that keeps its
	// subscriptions/listen request open.
	Poco::JSON::Object::Ptr pTools = new Poco::JSON::Object;
	Poco::JSON::Object::Ptr pResources = new Poco::JSON::Object;
	Poco::JSON::Object::Ptr pPrompts = new Poco::JSON::Object;
	if (context.subscriptions)
	{
		pTools->set("listChanged", true);
		pResources->set("listChanged", true);
		pResources->set("subscribe", true);
		pPrompts->set("listChanged", true);
	}
	Poco::JSON::Object::Ptr pCapabilities = new Poco::JSON::Object;
	pCapabilities->set("tools", pTools);
	if (current.resources) pCapabilities->set("resources", pResources);
	if (current.prompts) pCapabilities->set("prompts", pPrompts);
	if (current.completions) pCapabilities->set("completions", Poco::JSON::Object::Ptr(new Poco::JSON::Object));

	Poco::JSON::Array::Ptr pVersions = new Poco::JSON::Array;
	pVersions->add(std::string(PROTOCOL_VERSION));

	Poco::JSON::Object::Ptr pResult = new Poco::JSON::Object;
	pResult->set("supportedVersions", pVersions);
	pResult->set("capabilities", pCapabilities);
	const std::string instructions = settings().instructions;
	if (!instructions.empty()) pResult->set("instructions", instructions);
	return complete(id, pResult, true);
}


Poco::JSON::Object::Ptr Server::onToolsList(const Id& id, const Poco::JSON::Object::Ptr& params) const
{
	if (hasCursor(params)) return invalidCursor(id);
	std::vector<Tool> tools;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		tools.reserve(_tools.size());
		for (const auto& entry: _tools) tools.push_back(entry.second);
	}
	Poco::JSON::Array::Ptr pList = new Poco::JSON::Array;
	for (const Tool& tool: tools) pList->add(tool.toObject());

	Poco::JSON::Object::Ptr pResult = new Poco::JSON::Object;
	pResult->set("tools", pList);
	return complete(id, pResult, true);
}


Poco::JSON::Object::Ptr Server::onToolsCall(const Id& id, const Poco::JSON::Object::Ptr& params, const RequestContext& context) const
{
	static const std::string NAME("name");

	const Poco::Dynamic::Var name = params->get(NAME);
	if (!name.isString())
	{
		return invalidParams(id, "The tool name must be a string");
	}
	Poco::JSON::Object::Ptr pArguments;
	if (const Poco::JSON::Object::Ptr pError = readArguments(id, params, "The tool arguments must be an object", pArguments); pError != nullptr)
	{
		return pError;
	}
	const std::string& toolName = name.extract<std::string>();

	Tool::ContextHandler handler;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		const auto it = _tools.find(toolName);
		if (it == _tools.end())
		{
			return invalidParams(id, "Unknown tool: " + toolName);
		}
		handler = it->second.handler;
	}

	ToolResult result;
	try
	{
		result = handler(pArguments, context);
	}
	catch (const InputRequiredException&)
	{
		throw;
	}
	catch (const RequestRefusedException&)
	{
		// The handler refuses the call itself.
		throw;
	}
	catch (const MissingCapabilityException&)
	{
		throw;
	}
	catch (...)
	{
		result = ToolResult::error(Impl::caughtText());
	}
	return complete(id, result.toObject(), false);
}


Poco::JSON::Object::Ptr Server::onResourcesList(const Id& id, const Poco::JSON::Object::Ptr& params) const
{
	if (hasCursor(params)) return invalidCursor(id);
	std::vector<Resource> resources;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		resources.reserve(_resources.size());
		for (const auto& entry: _resources) resources.push_back(entry.second.resource);
	}
	Poco::JSON::Array::Ptr pList = new Poco::JSON::Array;
	for (const Resource& resource: resources) pList->add(resource.toObject());

	Poco::JSON::Object::Ptr pResult = new Poco::JSON::Object;
	pResult->set("resources", pList);
	return complete(id, pResult, true);
}


Poco::JSON::Object::Ptr Server::onResourceTemplatesList(const Id& id, const Poco::JSON::Object::Ptr& params) const
{
	if (hasCursor(params)) return invalidCursor(id);
	std::shared_ptr<const std::vector<TemplateEntry>> pTemplates;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		pTemplates = _pTemplates;
	}
	Poco::JSON::Array::Ptr pList = new Poco::JSON::Array;
	for (const TemplateEntry& entry: *pTemplates) pList->add(entry.resourceTemplate.toObject());

	Poco::JSON::Object::Ptr pResult = new Poco::JSON::Object;
	pResult->set("resourceTemplates", pList);
	return complete(id, pResult, true);
}


Poco::JSON::Object::Ptr Server::onResourcesRead(const Id& id, const Poco::JSON::Object::Ptr& params, const RequestContext& context) const
{
	static const std::string URI("uri");

	const Poco::Dynamic::Var uri = params->get(URI);
	if (!uri.isString())
	{
		return invalidParams(id, "The resource URI must be a string");
	}
	const std::string& resourceURI = uri.extract<std::string>();

	Resource::Reader reader;
	std::string mimeType;
	std::shared_ptr<const std::vector<TemplateEntry>> pTemplates;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		const auto it = _resources.find(resourceURI);
		if (it != _resources.end())
		{
			reader = it->second.reader;
			mimeType = it->second.resource.mimeType;
		}
		else
		{
			pTemplates = _pTemplates;
		}
	}
	std::optional<ResourceContents> contents;
	if (reader != nullptr)
	{
		contents = reader(resourceURI, context);
	}
	else
	{
		// No resource of that URI: the first template the URI matches.
		for (const TemplateEntry& entry: *pTemplates)
		{
			if (const auto values = entry.pMatcher->match(resourceURI); values.has_value())
			{
				// A copy: the snapshot is shared, and a reader may keep state.
				const ResourceTemplate::Reader templateReader = entry.reader;
				contents = templateReader(resourceURI, *values, context);
				mimeType = entry.resourceTemplate.mimeType;
				break;
			}
		}
	}
	if (!contents.has_value())
	{
		Poco::JSON::Object::Ptr pData = new Poco::JSON::Object;
		pData->set(URI, resourceURI);
		return invalidParams(id, "Resource not found: " + resourceURI, pData);
	}

	if (contents->uri.empty()) contents->uri = resourceURI;
	if (contents->mimeType.empty()) contents->mimeType = mimeType;

	Poco::JSON::Array::Ptr pContents = new Poco::JSON::Array;
	pContents->add(contents->toObject());
	Poco::JSON::Object::Ptr pResult = new Poco::JSON::Object;
	pResult->set("contents", pContents);
	return complete(id, pResult, true);
}


Poco::JSON::Object::Ptr Server::onPromptsList(const Id& id, const Poco::JSON::Object::Ptr& params) const
{
	if (hasCursor(params)) return invalidCursor(id);
	std::vector<Prompt> prompts;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		prompts.reserve(_prompts.size());
		for (const auto& entry: _prompts) prompts.push_back(entry.second.prompt);
	}
	Poco::JSON::Array::Ptr pList = new Poco::JSON::Array;
	for (const Prompt& prompt: prompts) pList->add(prompt.toObject());

	Poco::JSON::Object::Ptr pResult = new Poco::JSON::Object;
	pResult->set("prompts", pList);
	return complete(id, pResult, true);
}


Poco::JSON::Object::Ptr Server::onPromptsGet(const Id& id, const Poco::JSON::Object::Ptr& params, const RequestContext& context) const
{
	static const std::string NAME("name");

	const Poco::Dynamic::Var name = params->get(NAME);
	if (!name.isString())
	{
		return invalidParams(id, "The prompt name must be a string");
	}
	Poco::JSON::Object::Ptr pArguments;
	if (const Poco::JSON::Object::Ptr pError = readArguments(id, params, "The prompt arguments must be an object", pArguments); pError != nullptr)
	{
		return pError;
	}
	const std::string& promptName = name.extract<std::string>();

	Prompt prompt;
	Prompt::Renderer renderer;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		const auto it = _prompts.find(promptName);
		if (it == _prompts.end())
		{
			return invalidParams(id, "Unknown prompt: " + promptName);
		}
		prompt = it->second.prompt;
		renderer = it->second.renderer;
	}

	for (const std::string& argumentName: pArguments->getNames())
	{
		if (!pArguments->get(argumentName).isString())
		{
			return invalidParams(id, "The prompt argument " + argumentName + " must be a string");
		}
	}
	for (const PromptArgument& argument: prompt.arguments)
	{
		if (argument.required && !pArguments->has(argument.name))
		{
			return invalidParams(id, "Missing required argument: " + argument.name);
		}
	}

	const Poco::JSON::Array::Ptr pMessages = renderer(pArguments, context);
	Poco::JSON::Object::Ptr pResult = new Poco::JSON::Object;
	if (!prompt.description.empty()) pResult->set("description", prompt.description);
	pResult->set("messages", pMessages != nullptr ? pMessages : Poco::JSON::Array::Ptr(new Poco::JSON::Array));
	return complete(id, pResult, false);
}


Poco::JSON::Object::Ptr Server::onComplete(const Id& id, const Poco::JSON::Object::Ptr& params, const RequestContext& context) const
{
	const Poco::JSON::Object::Ptr pRef = params->getObject("ref");
	const Poco::JSON::Object::Ptr pArgument = params->getObject("argument");
	if (pRef == nullptr || pArgument == nullptr)
	{
		return invalidParams(id, "A completion request needs a ref object and an argument object");
	}
	const Poco::Dynamic::Var argumentName = pArgument->get("name");
	const Poco::Dynamic::Var argumentValue = pArgument->get("value");
	if (!argumentName.isString() || !argumentValue.isString())
	{
		return invalidParams(id, "The argument of a completion request needs a string name and a string value");
	}
	Poco::JSON::Object::Ptr pContext;
	if (!readObject(params, "context", pContext))
	{
		return invalidParams(id, "The context of a completion request must be an object");
	}
	std::map<std::string, std::string> resolved;
	Poco::JSON::Object::Ptr pResolved;
	if (pContext != nullptr && (!readObject(pContext, "arguments", pResolved) || (pResolved != nullptr && !stringMembers(pResolved, resolved))))
	{
		return invalidParams(id, "The arguments of the context of a completion request must be an object of strings");
	}

	Completer completer;
	if (const Poco::JSON::Object::Ptr pError = findCompleter(id, pRef, completer); pError != nullptr)
	{
		return pError;
	}

	std::vector<std::string> values;
	if (completer != nullptr)
	{
		values = completer(argumentName.extract<std::string>(), argumentValue.extract<std::string>(), resolved, context);
	}
	const std::size_t total = values.size();
	if (total > MAX_COMPLETION_VALUES) values.resize(MAX_COMPLETION_VALUES);
	Poco::JSON::Array::Ptr pValues = new Poco::JSON::Array;
	for (const std::string& value: values) pValues->add(value);

	Poco::JSON::Object::Ptr pCompletion = new Poco::JSON::Object;
	pCompletion->set("values", pValues);
	pCompletion->set("total", total);
	pCompletion->set("hasMore", total > MAX_COMPLETION_VALUES);
	Poco::JSON::Object::Ptr pResult = new Poco::JSON::Object;
	pResult->set("completion", pCompletion);
	return complete(id, pResult, false);
}


Poco::JSON::Object::Ptr Server::findCompleter(const Id& id, const Poco::JSON::Object::Ptr& ref, Completer& completer) const
	/// Sets completer to that of the prompt or resource the ref names, empty
	/// if it has none, and returns null; returns the error reply for a ref
	/// that names neither.
{
	const std::string type = ref->optValue<std::string>("type", "");
	if (type == "ref/prompt")
	{
		const Poco::Dynamic::Var name = ref->get("name");
		if (!name.isString())
		{
			return invalidParams(id, "A prompt reference needs a string name");
		}
		const std::string& promptName = name.extract<std::string>();
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (!_prompts.contains(promptName))
		{
			return invalidParams(id, "Unknown prompt: " + promptName);
		}
		if (const auto it = _promptCompleters.find(promptName); it != _promptCompleters.end()) completer = it->second;
		return Poco::JSON::Object::Ptr();
	}
	if (type == "ref/resource")
	{
		const Poco::Dynamic::Var uri = ref->get("uri");
		if (!uri.isString())
		{
			return invalidParams(id, "A resource reference needs a string uri");
		}
		const std::string& resourceURI = uri.extract<std::string>();
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (!std::ranges::binary_search(*_pTemplates, resourceURI, {}, uriTemplateOf) && !_resources.contains(resourceURI))
		{
			return invalidParams(id, "Unknown resource: " + resourceURI);
		}
		if (const auto it = _resourceCompleters.find(resourceURI); it != _resourceCompleters.end()) completer = it->second;
		return Poco::JSON::Object::Ptr();
	}
	return invalidParams(id, "The ref of a completion request must be a ref/prompt or a ref/resource");
}


Poco::JSON::Object::Ptr Server::onListen(const Id& id, const Poco::JSON::Object::Ptr& params, const NotificationSink& sink, ListenResult& result, std::size_t maxSubscriptions)
{
	Subscription::Filter filter;
	const std::string invalid = Subscription::readFilter(params, filter);
	if (!invalid.empty()) return invalidParams(id, invalid);

	// The server tells of what it has: a client that asks for the changes of
	// prompts or resources of a server without any is told so by their
	// absence from the acknowledgement.
	const Features current = features();
	if (!current.prompts) filter.prompts = false;
	if (!current.resources)
	{
		filter.resources = false;
		filter.uris.clear();
	}

	// The acknowledgement is the first message of the subscription, and no
	// change is missed once it is out: the subscription is registered and
	// acknowledged with its mutex held, so that a change that finds it waits
	// with its notification until the acknowledgement has gone.
	const std::shared_ptr<Subscription> pSubscription = std::make_shared<Subscription>(id, filter, sink);
	const bool registered = pSubscription->begin([this, &pSubscription, &result, maxSubscriptions]()
		{
			Poco::FastMutex::ScopedLock lock(_mutex);
			if (maxSubscriptions != NO_SUBSCRIPTION_LIMIT && _subscriptions.size() >= maxSubscriptions) return false;
			const SubscriptionHandle subscription = ++_lastSubscription;
			_subscriptions[subscription] = pSubscription;
			result.subscription = subscription;
			return true;
		}, pSubscription->acknowledgement());
	if (!registered)
	{
		result.full = true;
		return Response::error(id, ErrorCode::INTERNAL_ERROR, "Too many subscriptions");
	}
	return Poco::JSON::Object::Ptr();
}


void Server::unsubscribe(SubscriptionHandle subscription)
{
	std::shared_ptr<Subscription> pSubscription;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		const auto it = _subscriptions.find(subscription);
		if (it == _subscriptions.end()) return;
		pSubscription = it->second;
		_subscriptions.erase(it);
	}
	// Waits for a message that is on its way to the sink.
	pSubscription->end();
}


bool Server::subscribed(SubscriptionHandle subscription) const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _subscriptions.contains(subscription);
}


std::size_t Server::subscriptionCount() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _subscriptions.size();
}


void Server::closeSubscriptions()
{
	std::map<SubscriptionHandle, std::shared_ptr<Subscription>> subscriptions;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		subscriptions = _subscriptions;
	}
	const Implementation serverInfo = settings().serverInfo;
	for (const auto& [handle, pSubscription]: subscriptions)
	{
		// The result of the request, which a subscription that ends in good
		// order has, and one that breaks off has not.
		Poco::JSON::Object::Ptr pMeta = subscriptionMeta(pSubscription->id());
		if (!serverInfo.empty()) pMeta->set(META_SERVER_INFO, serverInfo.toObject());
		Poco::JSON::Object::Ptr pResult = new Poco::JSON::Object;
		pResult->set("resultType", "complete");
		pResult->set("_meta", pMeta);
		// A subscription that has ended meanwhile is gone, or about to be.
		if (!pSubscription->close(Response::result(pSubscription->id(), pResult))) continue;
		// The subscription lasts, for its transport, until its sink has seen
		// its last call: a transport that finds it gone may take the sink
		// away.
		Poco::FastMutex::ScopedLock lock(_mutex);
		_subscriptions.erase(handle);
	}
}


void Server::notifyResourceUpdated(const std::string& uri) const
{
	publish(Change::RESOURCE, uri);
}


void Server::publish(Change change, const std::string& uri) const
{
	std::vector<std::shared_ptr<Subscription>> subscriptions;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		for (const std::shared_ptr<Subscription>& pSubscription: std::views::values(_subscriptions))
		{
			if (pSubscription->wants(change, uri)) subscriptions.push_back(pSubscription);
		}
	}
	std::string method;
	switch (change)
	{
	case Change::TOOLS:
		method = "notifications/tools/list_changed";
		break;
	case Change::PROMPTS:
		method = "notifications/prompts/list_changed";
		break;
	case Change::RESOURCES:
		method = "notifications/resources/list_changed";
		break;
	case Change::RESOURCE:
		method = "notifications/resources/updated";
		break;
	default:
		poco_bugcheck();
	}
	// Outside the lock of the server: a sink may take its time.
	for (const std::shared_ptr<Subscription>& pSubscription: subscriptions)
	{
		Poco::JSON::Object::Ptr pParams = new Poco::JSON::Object;
		pParams->set("_meta", subscriptionMeta(pSubscription->id()));
		if (change == Change::RESOURCE) pParams->set("uri", uri);
		pSubscription->deliver(Request::makeNotification(method, pParams));
	}
}


void Server::serve(std::istream& in, std::ostream& out, std::size_t maxMessageSize, std::size_t maxMessageValues)
{
	// The output takes the replies and the notifications of a handler from
	// the thread that serves the stream, and the messages of subscriptions
	// from the threads that change what the server offers.
	Poco::FastMutex outMutex;
	const auto write = [&out, &outMutex](const Poco::JSON::Object::Ptr& pMessage)
	{
		Poco::FastMutex::ScopedLock lock(outMutex);
		writeMessage(out, pMessage);
	};
	const NotificationSink sink = [&write](const Poco::JSON::Object::Ptr& pMessage)
	{
		try
		{
			write(pMessage);
		}
		catch (const Poco::Exception&)
		{
			// The client has gone away: the loop below finds out with its
			// next reply.
		}
	};
	RequestContext context;
	context.subscriptions = true;
	context.notify = sink;

	StreamMessages messages(in, maxMessageSize, maxMessageValues);
	StreamSubscriptions subscriptions(*this);
	while (const std::shared_ptr<const StreamMessages::Message> pMessage = messages.next())
	{
		Poco::JSON::Object::Ptr pReply = pMessage->pRefusal;
		if (pMessage->pObject != nullptr)
		{
			context.cancelled = [pMessage]() { return pMessage->cancelled.load(); };
			if (pMessage->method == "subscriptions/listen" && isValidId(pMessage->id))
			{
				// Its cancel comes out behind it, and ends the subscription.
				pReply = subscriptions.listen(pMessage->pObject, pMessage->id, context, sink);
			}
			else
			{
				// The client ends a subscription by cancelling its request.
				if (!pMessage->cancelledId.isEmpty()) subscriptions.cancel(pMessage->cancelledId);
				if (!pMessage->cancelled) pReply = handle(pMessage->pObject, context);
				// A cancelled request gets no reply.
				if (pMessage->cancelled) continue;
			}
		}
		if (pReply == nullptr) continue;
		try
		{
			write(pReply);
		}
		catch (const Poco::WriteFileException&)
		{
			// The client has gone away.
			throw;
		}
		catch (...)
		{
			// Nothing of a reply that has no JSON form was written.
			write(failed(pReply->get("id"), pMessage->method, "The reply has no JSON form: " + Impl::caughtText()));
		}
	}
}


} // namespace Poco::AI::MCP
