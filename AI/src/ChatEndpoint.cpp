//
// ChatEndpoint.cpp
//
// Library: AI
// Package: Chat
// Module:  ChatEndpoint
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/ChatEndpoint.h"
#include "ChatLog.h"
#include "ProviderCall.h"
#include "Poco/AI/Cancellation.h"
#include "Poco/AI/ChatSettings.h"
#include "Poco/AI/MCP/HTTP/Body.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/Net/HTTPMessage.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/MediaType.h"
#include "Poco/Net/NetException.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Handler.h"
#include "Poco/JSON/Parser.h"
#include "Poco/JSONString.h"
#include "Poco/Bugcheck.h"
#include "Poco/Message.h"
#include "Poco/Mutex.h"
#include "Poco/Event.h"
#include "Poco/Runnable.h"
#include "Poco/Thread.h"
#include "Poco/URI.h"
#include "Poco/UUIDGenerator.h"
#include "Poco/String.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <charconv>
#include <chrono>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <system_error>
#include <utility>


namespace Poco::AI {


namespace
{
	const std::map<std::string, std::string> ROUTES = {
		{"health", "GET"},
		{"chat/stream", "POST"},
		{"chat/cancel", "POST"},
		{"models", "GET, POST"},
		{"providers", "GET, POST"},
		{"config", "GET, POST"},
		{"key", "POST"}
	};
		/// The routes with the methods they take, as an Allow header lists them.

	constexpr Poco::UInt16 HTTP_PORT = 80;
	constexpr Poco::UInt16 HTTPS_PORT = 443;

	const std::string NO_OBJECT = "the body is not a JSON object";
	const std::string INVALID_MESSAGE = "a message is not an object with the role user or assistant and a text";


	POCO_DECLARE_EXCEPTION(, Refusal, Poco::Net::HTTPException)
		/// A request the endpoint refuses: code() is the status of the answer,
		/// message() the detail it carries.

	POCO_IMPLEMENT_EXCEPTION(Refusal, Poco::Net::HTTPException, "Request refused")


	[[nodiscard]] std::string errorOf(Poco::Net::HTTPResponse::HTTPStatus status)
		/// The error of an answer with the status.
	{
		switch (status)
		{
		case Poco::Net::HTTPResponse::HTTP_BAD_REQUEST: return "bad request";
		case Poco::Net::HTTPResponse::HTTP_FORBIDDEN: return "forbidden";
		case Poco::Net::HTTPResponse::HTTP_NOT_FOUND: return "not found";
		case Poco::Net::HTTPResponse::HTTP_METHOD_NOT_ALLOWED: return "method not allowed";
		case Poco::Net::HTTPResponse::HTTP_REQUEST_ENTITY_TOO_LARGE: return "too large";
		case Poco::Net::HTTPResponse::HTTP_UNSUPPORTED_MEDIA_TYPE: return "unsupported media type";
		default: return "internal error";
		}
	}


	void sendJSON(Poco::Net::HTTPServerResponse& response, Poco::Net::HTTPResponse::HTTPStatus status, const Poco::JSON::Object::Ptr& pBody)
	{
		const std::string text = serializeJSON(pBody);
		response.setStatusAndReason(status);
		response.setContentType("application/json");
		response.set("Cache-Control", "no-store");
		response.sendBuffer(text.data(), text.size());
	}


	void sendError(Poco::Net::HTTPServerResponse& response, Poco::Net::HTTPResponse::HTTPStatus status, const std::string& error, const std::string& detail)
		/// Sends an error reply unless a reply has gone out already. A reply
		/// that cannot be sent, as the client has gone away, is dropped. The
		/// stack trace of an exception is left out of detail.
	{
		if (response.sent()) return;
		try
		{
			const std::string shown = Poco::AI::MCP::Impl::withoutTrace(detail);
			Poco::JSON::Object::Ptr pBody = new Poco::JSON::Object;
			pBody->set("error", error);
			if (!shown.empty()) pBody->set("detail", shown);
			sendJSON(response, status, pBody);
		}
		catch (...)
		{
		}
	}


	[[nodiscard]] Poco::JSON::Object::Ptr ok()
	{
		Poco::JSON::Object::Ptr pBody = new Poco::JSON::Object;
		pBody->set("status", "ok");
		return pBody;
	}


	[[nodiscard]] Poco::JSON::Array::Ptr toArray(const std::vector<std::string>& strings)
	{
		Poco::JSON::Array::Ptr pArray = new Poco::JSON::Array;
		for (const std::string& text: strings) pArray->add(text);
		return pArray;
	}


	void needsMethod(const Poco::Net::HTTPServerRequest& request, const std::string& method)
	{
		if (request.getMethod() != method)
		{
			throw Refusal("the route takes " + method, Poco::Net::HTTPResponse::HTTP_METHOD_NOT_ALLOWED);
		}
	}


	void needsManager(const ChatEndpoint::Caller& caller)
	{
		if (!caller.canManage)
		{
			throw Refusal("the caller may not manage the chat", Poco::Net::HTTPResponse::HTTP_FORBIDDEN);
		}
	}


	void needsKeysFromRequests(const ChatEndpoint::Params& params)
	{
		if (!params.keysFromRequests)
		{
			throw Refusal("the keys of the providers come from the configuration of the host", Poco::Net::HTTPResponse::HTTP_FORBIDDEN);
		}
	}


	[[nodiscard]] bool isJSON(const std::string& contentType)
	{
		return !contentType.empty() && Poco::Net::MediaType(contentType).matches("application", "json");
	}


	struct HostAndPort
		/// What a Host header names, or an origin behind its scheme.
	{
		std::string host;
			/// As plainName() returns it, an IPv6 address with its brackets.
		Poco::UInt16 port = 0;
	};


	[[nodiscard]] std::string plainName(const std::string& name)
		/// The name of a host in lower case, without the dot of the root.
	{
		std::string result = Poco::toLower(name);
		if (result.ends_with('.')) result.pop_back();
		return result;
	}


	[[nodiscard]] std::optional<HostAndPort> parseHost(const std::string& text, Poco::UInt16 defaultPort)
		/// Reads host[:port]. Returns nothing for any other text, one with
		/// user information for example.
	{
		// The colons of an IPv6 address are inside its brackets.
		const std::string::size_type colon = text.find(':', text.starts_with('[') ? text.find(']') : 0);
		HostAndPort result;
		result.host = plainName(text.substr(0, colon));
		result.port = defaultPort;
		// IPAddress::tryParse() passes over what follows an address behind white space.
		if (result.host.empty() || result.host.find_first_of("@/?# \t\r\n\v\f") != std::string::npos) return std::nullopt;
		if (colon == std::string::npos || colon + 1 == text.size()) return result;
		const char* pEnd = text.data() + text.size();
		const auto [pNext, error] = std::from_chars(text.data() + colon + 1, pEnd, result.port);
		if (error != std::errc() || pNext != pEnd) return std::nullopt;
		return result;
	}


	[[nodiscard]] bool isIPAddress(const std::string& host)
		/// Returns true for an IPv4 address, and for an IPv6 address in
		/// brackets.
	{
		Poco::Net::IPAddress address;
		if (!host.starts_with('[')) return Poco::Net::IPAddress::tryParse(host, address);
		if (!host.ends_with(']')) return false;
		// The zone of a link-local address says something to the client only.
		const std::string::size_type end = std::min(host.find('%'), host.size() - 1);
		return Poco::Net::IPAddress::tryParse(host.substr(1, end - 1), address) && address.family() == Poco::Net::IPAddress::IPv6;
	}


	[[nodiscard]] bool servesHost(const ChatEndpoint::Params& params, const std::string& host)
		/// Returns true if the endpoint takes a request with this Host header:
		/// it names an IP address, the local host or one of the host names of
		/// the endpoint.
	{
		// A browser always names the host: this is none.
		if (host.empty()) return true;
		const std::optional<HostAndPort> named = parseHost(host, HTTP_PORT);
		for (const std::string& name: params.allowedHosts)
		{
			if (name == "*" || (named.has_value() && plainName(name) == named->host)) return true;
		}
		return named.has_value() && (named->host == "localhost" || named->host.ends_with(".localhost") || isIPAddress(named->host));
	}


	[[nodiscard]] bool isOwnPage(const std::string& origin, const std::string& host, bool secure)
		/// Returns true if origin is that of a page of the host that a request
		/// names in its Host header, over https if the request came so.
	{
		const std::string separator("://");
		const std::string::size_type schemeEnd = origin.find(separator);
		if (schemeEnd == std::string::npos) return false;
		const std::string scheme = Poco::toLower(origin.substr(0, schemeEnd));
		// A connection that is not secure can be that of a proxy, where the
		// page and the request came over https.
		if (scheme != "https" && (secure || scheme != "http")) return false;
		const Poco::UInt16 defaultPort = scheme == "https" ? HTTPS_PORT : HTTP_PORT;
		const std::optional<HostAndPort> page = parseHost(origin.substr(schemeEnd + separator.size()), defaultPort);
		const std::optional<HostAndPort> own = parseHost(host, defaultPort);
		return page.has_value() && own.has_value() && page->host == own->host && page->port == own->port;
	}


	[[nodiscard]] bool allowsOrigin(const ChatEndpoint::Params& params, const std::string& origin, const std::string& host, bool secure)
		/// Returns true if a page of origin may call the endpoint that a request
		/// reaches at host, its Host header: a page of that host, or one of an
		/// allowed origin.
	{
		if (isOwnPage(origin, host, secure)) return true;
		for (const std::string& allowed: params.allowedOrigins)
		{
			if (allowed == "*" || Poco::icompare(allowed, origin) == 0) return true;
		}
		return false;
	}


	[[nodiscard]] std::string detailFor(const ProviderStatus& status, const ChatEndpoint::Caller& caller)
		/// The detail of the status of a provider as the caller gets it: what
		/// the service knows for one who can manage the chat, which may quote
		/// the answers of the servers of the provider, and a fixed reason for
		/// others.
	{
		if (caller.canManage) return status.detail;
		return status.reachable ? std::string() : std::string("the provider does not answer");
	}


	void needsSameAddress(const ChatSettings& settings, const ProviderSettings& entry, bool hasKey)
		/// The address of a provider that uses a key comes from the host, as
		/// the key does, also while it has none.
	{
		for (const ProviderSettings& current: settings.providers)
		{
			if (current.name != entry.name || ChatService::sameAddress(current, entry)) continue;
			// The request may name another kind than the provider has.
			if (hasKey || ProviderSettings::usesApiKey(current.effectiveKind()) || ProviderSettings::usesApiKey(entry.effectiveKind()))
			{
				throw Refusal("the base URL and the servers of a provider that uses a key come from the configuration of the host", Poco::Net::HTTPResponse::HTTP_FORBIDDEN);
			}
		}
	}


	[[nodiscard]] std::string stringMember(const Poco::JSON::Object::Ptr& pObject, const std::string& name)
	{
		const Poco::Dynamic::Var value = pObject->get(name);
		if (value.isEmpty()) return std::string();
		if (!value.isString()) throw Refusal(name + " is not a string", Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
		return value.extract<std::string>();
	}


	[[nodiscard]] std::string readJSON(Poco::Net::HTTPServerRequest& request, std::size_t maxSize)
		/// Reads the body of a request, which has to be JSON of at most maxSize
		/// bytes.
	{
		if (!isJSON(request.getContentType()))
		{
			throw Refusal("the body is not JSON", Poco::Net::HTTPResponse::HTTP_UNSUPPORTED_MEDIA_TYPE);
		}
		if (request.hasContentLength() && static_cast<Poco::UInt64>(request.getContentLength64()) > maxSize)
		{
			throw Refusal("the body is larger than the limit", Poco::Net::HTTPResponse::HTTP_REQUEST_ENTITY_TOO_LARGE);
		}
		std::string body;
		try
		{
			body = Poco::AI::MCP::HTTP::Impl::readBody(request.stream(), maxSize);
		}
		catch (const Poco::DataFormatException&)
		{
			throw Refusal("the body is larger than the limit", Poco::Net::HTTPResponse::HTTP_REQUEST_ENTITY_TOO_LARGE);
		}
		catch (const Poco::Net::MessageException&)
		{
			throw Refusal("the chunks of the body are malformed", Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
		}
		catch (const Poco::Net::NetException& exc)
		{
			// The connection failed, mostly as the client has gone away.
			throw Refusal("the body broke off", exc, Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
		}
		catch (const Poco::TimeoutException& exc)
		{
			throw Refusal("the body did not come in time", exc, Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
		}
		if (Poco::AI::MCP::HTTP::Impl::brokeOff(request, body.size()))
		{
			throw Refusal("the body broke off", Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
		}
		return body;
	}


	class TurnReader: public Poco::JSON::Handler
		/// Builds the request of a turn from its JSON: an object with the
		/// messages, each with its role and content, and chat. Other members
		/// are passed over and take no memory. The first message that is not
		/// valid, or beyond the limit, ends the parsing with a Refusal.
	{
	public:
		TurnReader() = delete;
		explicit TurnReader(std::size_t maxMessages);

		void reset() override;
		void startObject() override;
		void endObject() override;
		void startArray() override;
		void endArray() override;
		void key(const std::string& k) override;
		void null() override;
		void value(int v) override;
		void value(unsigned v) override;
#if defined(POCO_HAVE_INT64)
		void value(Poco::Int64 v) override;
		void value(Poco::UInt64 v) override;
#endif
		void value(const std::string& v) override;
		void value(double v) override;
		void value(bool v) override;
		[[nodiscard]] Poco::Dynamic::Var asVar() const override;

	private:
		enum class Place
			/// Where the parser is, unless it passes over a member.
		{
			BODY,     /// Before or after the request.
			REQUEST,  /// In the object that is the request.
			MESSAGES, /// In the array of its messages.
			MESSAGE   /// In one of the messages.
		};

		void take(const Poco::Dynamic::Var& v);
			/// Keeps a value if the route takes it.
		void skip();
			/// Passes over an object or array until it ends.

		const std::size_t _maxMessages;
		Place _place = Place::BODY;
		int _skipped = 0;
			/// The depth in an object or array that is passed over.
		std::string _key;
		Poco::JSON::Object::Ptr _pRequest;
		Poco::JSON::Array::Ptr _pMessages;
		Poco::JSON::Object::Ptr _pMessage;
	};


	TurnReader::TurnReader(std::size_t maxMessages):
		_maxMessages(maxMessages)
	{
	}


	void TurnReader::reset()
	{
		_place = Place::BODY;
		_skipped = 0;
		_key.clear();
		_pRequest.reset();
		_pMessages.reset();
		_pMessage.reset();
	}


	void TurnReader::startObject()
	{
		if (_skipped == 0 && _place == Place::BODY)
		{
			_place = Place::REQUEST;
			_pRequest = new Poco::JSON::Object;
		}
		else if (_skipped == 0 && _place == Place::MESSAGES)
		{
			if (_pMessages->size() >= _maxMessages)
			{
				throw Refusal("the request has more messages than the limit", Poco::Net::HTTPResponse::HTTP_REQUEST_ENTITY_TOO_LARGE);
			}
			_place = Place::MESSAGE;
			_pMessage = new Poco::JSON::Object;
		}
		else skip();
	}


	void TurnReader::endObject()
	{
		if (_skipped > 0) --_skipped;
		else if (_place == Place::MESSAGE)
		{
			// Only text messages of the user and the assistant: what the
			// provider gets beyond them is the service's.
			const std::string role = _pMessage->optValue<std::string>("role", "");
			if ((role != "user" && role != "assistant") || !_pMessage->get("content").isString())
			{
				throw Refusal(INVALID_MESSAGE, Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
			}
			_pMessages->add(_pMessage);
			_place = Place::MESSAGES;
		}
		else _place = Place::BODY;
	}


	void TurnReader::startArray()
	{
		if (_skipped == 0 && _place == Place::REQUEST && _key == "messages")
		{
			_place = Place::MESSAGES;
			_pMessages = new Poco::JSON::Array;
			_pRequest->set(_key, _pMessages);
		}
		else skip();
	}


	void TurnReader::endArray()
	{
		if (_skipped > 0) --_skipped;
		else _place = Place::REQUEST;
	}


	void TurnReader::key(const std::string& k)
	{
		if (_skipped == 0) _key = k;
	}


	void TurnReader::null()
	{
		take(Poco::Dynamic::Var());
	}


	void TurnReader::value(int v)
	{
		take(v);
	}


	void TurnReader::value(unsigned v)
	{
		take(v);
	}


#if defined(POCO_HAVE_INT64)
	void TurnReader::value(Poco::Int64 v)
	{
		take(v);
	}


	void TurnReader::value(Poco::UInt64 v)
	{
		take(v);
	}
#endif


	void TurnReader::value(const std::string& v)
	{
		take(v);
	}


	void TurnReader::value(double v)
	{
		take(v);
	}


	void TurnReader::value(bool v)
	{
		take(v);
	}


	Poco::Dynamic::Var TurnReader::asVar() const
	{
		return _pRequest == nullptr ? Poco::Dynamic::Var() : Poco::Dynamic::Var(_pRequest);
	}


	void TurnReader::take(const Poco::Dynamic::Var& v)
	{
		if (_skipped > 0) return;
		switch (_place)
		{
		case Place::REQUEST:
			if (_key == "messages" || _key == "chat") _pRequest->set(_key, v);
			break;
		case Place::MESSAGES:
			throw Refusal(INVALID_MESSAGE, Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
		case Place::MESSAGE:
			if (_key == "role" || _key == "content") _pMessage->set(_key, v);
			break;
		default:
			throw Refusal(NO_OBJECT, Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
		}
	}


	void TurnReader::skip()
	{
		// The route takes no object or array here: it counts as a value that is
		// no text.
		if (_skipped == 0) take(false);
		++_skipped;
	}


	[[nodiscard]] Poco::JSON::Object::Ptr parseTurn(const std::string& body, std::size_t maxMessages)
		/// The request of a turn, as TurnReader builds it from the body.
	{
		try
		{
			Poco::JSON::Parser parser(new TurnReader(maxMessages));
			const Poco::Dynamic::Var parsed = parser.parse(body);
			if (!parsed.isEmpty()) return parsed.extract<Poco::JSON::Object::Ptr>();
		}
		catch (const Refusal&)
		{
			throw;
		}
		catch (const Poco::Exception&)
		{
		}
		throw Refusal(NO_OBJECT, Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
	}


	class Heartbeat: public Poco::Runnable
		/// Writes a comment to an event stream at an interval, until it is
		/// stopped or the stream fails. An interval of zero or less writes
		/// none; another is taken between 10 milliseconds and a day.
	{
	public:
		Heartbeat() = delete;
		POCO_NODISCARD_CTOR Heartbeat(std::ostream& out, Poco::FastMutex& mutex, std::chrono::milliseconds interval, std::function<void ()> onFailure);
		~Heartbeat() override;

		Heartbeat(const Heartbeat&) = delete;
		Heartbeat(Heartbeat&&) = delete;
		Heartbeat& operator = (const Heartbeat&) = delete;
		Heartbeat& operator = (Heartbeat&&) = delete;

		void stop();
		void run() override;

	private:
		static constexpr std::chrono::milliseconds MIN_INTERVAL{10};
		static constexpr std::chrono::hours MAX_INTERVAL{24};

		std::ostream& _out;
		Poco::FastMutex& _mutex;
		long _interval;
		std::function<void ()> _onFailure;
		Poco::Event _stop;
		Poco::Thread _thread;
		bool _stopped = false;
	};


	Heartbeat::Heartbeat(std::ostream& out, Poco::FastMutex& mutex, std::chrono::milliseconds interval, std::function<void ()> onFailure):
		_out(out),
		_mutex(mutex),
		_interval(static_cast<long>(std::clamp<std::chrono::milliseconds>(interval, MIN_INTERVAL, MAX_INTERVAL).count())),
		_onFailure(std::move(onFailure)),
		_stopped(interval <= std::chrono::milliseconds::zero())
	{
		if (_stopped) return;
		try
		{
			_thread.start(*this);
		}
		catch (const Poco::Exception&)
		{
			// There is no thread left for it: the turn goes on without.
			_stopped = true;
		}
	}


	Heartbeat::~Heartbeat()
	{
		try
		{
			stop();
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	void Heartbeat::stop()
	{
		if (_stopped) return;
		_stopped = true;
		_stop.set();
		_thread.join();
	}


	void Heartbeat::run()
	{
		try
		{
			while (!_stop.tryWait(_interval))
			{
				Poco::FastMutex::ScopedLock lock(_mutex);
				_out << ": working\n\n";
				_out.flush();
				if (!_out.good())
				{
					_onFailure();
					return;
				}
			}
		}
		catch (...)
		{
			_onFailure();
		}
	}
}


ChatEndpoint::ChatEndpoint(ChatService& service):
	_service(service)
{
}


ChatEndpoint::ChatEndpoint(ChatService& service, const Params& params):
	_service(service),
	_params(params)
{
}


bool ChatEndpoint::isRoute(const std::string& route)
{
	return ROUTES.contains(route);
}


void ChatEndpoint::handle(const std::string& route, Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const
{
	// What an unexpected failure says may name addresses and files: the log
	// has it, and of the callers only one who can manage the chat. It may also
	// quote a request: escaped, it stays one entry of the log.
	const auto failed = [&](const std::string& what)
	{
		logChat(_params.loggerName, Poco::Message::PRIO_ERROR, "AI chat request " + route + " failed: " + Poco::toJSON(what, 0));
		sendError(response, Poco::Net::HTTPResponse::HTTP_INTERNAL_SERVER_ERROR, "internal error", caller.canManage ? what : std::string());
	};
	try
	{
		// Another site can point a name of its own at this address. Its page is
		// then one of the host the request is sent to, and a browser gives no
		// origin when such a page reads from that host.
		const std::string host = request.get(Poco::Net::HTTPRequest::HOST, "");
		if (!servesHost(_params, host))
		{
			logChat(_params.loggerName, Poco::Message::PRIO_DEBUG, "AI chat request refused: its host " + Poco::toJSON(host) + " is not one of ChatEndpoint::Params::allowedHosts");
			throw Refusal("the host of the request is not one of ChatEndpoint::Params::allowedHosts", Poco::Net::HTTPResponse::HTTP_FORBIDDEN);
		}
		if (request.has("Origin") && !allowsOrigin(_params, request.get("Origin"), host, request.secure()))
		{
			logChat(_params.loggerName, Poco::Message::PRIO_DEBUG, "AI chat request refused: its origin " + Poco::toJSON(request.get("Origin")) + " is not one of ChatEndpoint::Params::allowedOrigins, nor that of a page of its host " + Poco::toJSON(host));
			throw Refusal("the origin of the page is not one of ChatEndpoint::Params::allowedOrigins", Poco::Net::HTTPResponse::HTTP_FORBIDDEN);
		}
		if (route == "health")
		{
			needsMethod(request, Poco::Net::HTTPRequest::HTTP_GET);
			health(response, caller);
		}
		else if (route == "chat/stream") stream(request, response, caller);
		else if (route == "chat/cancel") cancel(request, response, caller);
		else if (route == "models") models(request, response, caller);
		else if (route == "providers") providers(request, response, caller);
		else if (route == "config") config(request, response, caller);
		else if (route == "key") key(request, response, caller);
		else throw Refusal("no route " + route, Poco::Net::HTTPResponse::HTTP_NOT_FOUND);
	}
	catch (const Refusal& refusal)
	{
		if (refusal.nested() != nullptr)
		{
			logChat(_params.loggerName, Poco::Message::PRIO_DEBUG, "Cannot read the body of the AI chat request " + route + ": " + Poco::toJSON(refusal.nested()->displayText(), 0));
		}
		const auto status = static_cast<Poco::Net::HTTPResponse::HTTPStatus>(refusal.code());
		std::string detail = refusal.message();
		if (status == Poco::Net::HTTPResponse::HTTP_METHOD_NOT_ALLOWED)
		{
			const std::string& methods = ROUTES.at(route);
			response.set("Allow", methods);
			detail = "the route takes " + methods;
		}
		sendError(response, status, errorOf(status), detail);
	}
	catch (const Poco::InvalidArgumentException& exc)
	{
		sendError(response, Poco::Net::HTTPResponse::HTTP_BAD_REQUEST, errorOf(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST), exc.message());
	}
	catch (const Poco::NotFoundException& exc)
	{
		sendError(response, Poco::Net::HTTPResponse::HTTP_NOT_FOUND, errorOf(Poco::Net::HTTPResponse::HTTP_NOT_FOUND), exc.message());
	}
	catch (const Poco::Exception& exc)
	{
		failed(exc.displayText());
	}
	catch (const std::exception& exc)
	{
		failed(exc.what());
	}
	catch (...)
	{
		failed("unknown exception");
	}
}


void ChatEndpoint::health(Poco::Net::HTTPServerResponse& response, const Caller& caller) const
{
	Poco::JSON::Object::Ptr pBody = ok();
	pBody->set("provider", _service.provider());
	// The models first: asking the provider for them may tell the model in use.
	const std::vector<std::string> models = _service.models();
	pBody->set("model", _service.model());
	pBody->set("models", toArray(models));
	pBody->set("providers", toArray(_service.providers()));
	pBody->set("providerStatus", providerStatus(caller));
	Poco::JSON::Object::Ptr pFeatures = new Poco::JSON::Object;
	pFeatures->set("manage", caller.canManage);
	pFeatures->set("keys", _params.keysFromRequests);
	pBody->set("features", pFeatures);
	sendJSON(response, Poco::Net::HTTPResponse::HTTP_OK, pBody);
}


void ChatEndpoint::stream(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const
{
	needsMethod(request, Poco::Net::HTTPRequest::HTTP_POST);
	const Poco::JSON::Object::Ptr pRequest = parseTurn(readJSON(request, _params.maxChatBodySize), _params.maxMessages);
	Poco::JSON::Array::Ptr pConversation = pRequest->getArray("messages");
	if (pConversation == nullptr || pConversation->size() == 0)
	{
		throw Refusal("the request has no messages", Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
	}
	std::string chatId = stringMember(pRequest, "chat");
	if (chatId.empty()) chatId = Poco::UUIDGenerator::defaultGenerator().createRandom().toString();

	response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_OK);
	response.setContentType("text/event-stream");
	response.set("Cache-Control", "no-cache");
	response.set("X-Accel-Buffering", "no");
	if (request.getVersion() == Poco::Net::HTTPMessage::HTTP_1_0)
	{
		// No chunks: the stream ends with the connection.
		response.setKeepAlive(false);
	}
	else
	{
		response.setChunkedTransferEncoding(true);
	}
	std::ostream& out = response.send();

	Poco::FastMutex mutex;
	bool gone = false;
	const std::shared_ptr<Cancellation> pCancellation = std::make_shared<Cancellation>();
	const auto leave = [&pCancellation]()
	{
		// The client has gone away: nobody reads the rest of this turn. Other
		// turns of the user in the chat, e.g. in another tab, go on.
		pCancellation->cancel();
	};
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		out << ": connected\n\n";
		out.flush();
		if (!out.good()) return;
	}
	Heartbeat heartbeat(out, mutex, _params.heartbeat, leave);
	_service.chat(*pConversation, caller.identity, chatId, [&](const Poco::JSON::Object::Ptr& pEvent)
		{
			std::string text = serializeJSON(pEvent);
			if (!caller.canManage && pEvent->has("detail"))
			{
				logChat(_params.loggerName, Poco::Message::PRIO_WARNING, "AI chat turn failed: " + text);
				Poco::JSON::Object::Ptr pShown = new Poco::JSON::Object(*pEvent);
				pShown->remove("detail");
				text = serializeJSON(pShown);
			}
			Poco::FastMutex::ScopedLock lock(mutex);
			if (gone) return;
			out << "data: " << text << "\n\n";
			out.flush();
			if (!out.good())
			{
				gone = true;
				leave();
			}
		}, pCancellation);
	heartbeat.stop();
	Poco::FastMutex::ScopedLock lock(mutex);
	if (gone) return;
	out << "data: [DONE]\n\n";
	out.flush();
}


void ChatEndpoint::cancel(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const
{
	needsMethod(request, Poco::Net::HTTPRequest::HTTP_POST);
	std::string chatId;
	try
	{
		for (const auto& parameter: Poco::URI(request.getURI()).getQueryParameters())
		{
			if (parameter.first == "chat") chatId = parameter.second;
		}
	}
	catch (const Poco::SyntaxException&)
	{
		throw Refusal("the URI of the request is malformed", Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
	}
	Poco::JSON::Object::Ptr pBody = ok();
	pBody->set("cancelled", _service.cancel(caller.identity.principal, chatId));
	sendJSON(response, Poco::Net::HTTPResponse::HTTP_OK, pBody);
}


void ChatEndpoint::models(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const
{
	if (request.getMethod() == Poco::Net::HTTPRequest::HTTP_GET)
	{
		Poco::JSON::Object::Ptr pBody = ok();
		const std::vector<std::string> models = _service.models();
		pBody->set("provider", _service.provider());
		pBody->set("model", _service.model());
		pBody->set("models", toArray(models));
		sendJSON(response, Poco::Net::HTTPResponse::HTTP_OK, pBody);
		return;
	}
	needsMethod(request, Poco::Net::HTTPRequest::HTTP_POST);
	needsManager(caller);
	const Poco::JSON::Object::Ptr pRequest = readObject(request, _params.maxBodySize);
	_service.selectModel(stringMember(pRequest, "model"));
	Poco::JSON::Object::Ptr pBody = ok();
	pBody->set("model", _service.model());
	sendJSON(response, Poco::Net::HTTPResponse::HTTP_OK, pBody);
}


void ChatEndpoint::providers(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const
{
	if (request.getMethod() == Poco::Net::HTTPRequest::HTTP_GET)
	{
		Poco::JSON::Object::Ptr pBody = ok();
		pBody->set("provider", _service.provider());
		pBody->set("providers", toArray(_service.providers()));
		pBody->set("providerStatus", providerStatus(caller));
		sendJSON(response, Poco::Net::HTTPResponse::HTTP_OK, pBody);
		return;
	}
	needsMethod(request, Poco::Net::HTTPRequest::HTTP_POST);
	const Poco::JSON::Object::Ptr pRequest = readObject(request, _params.maxBodySize);
	const std::string provider = stringMember(pRequest, "provider");
	Poco::JSON::Object::Ptr pBody = ok();
	if (stringMember(pRequest, "op") == "retry")
	{
		// Asking a provider again changes nothing of the settings: anybody may.
		const ProviderStatus status = _service.retry(provider);
		pBody->set("provider", provider);
		pBody->set("reachable", status.reachable);
		const std::string detail = detailFor(status, caller);
		if (!detail.empty()) pBody->set("detail", detail);
		if (status.reachable) pBody->set("models", toArray(_service.models(provider)));
		sendJSON(response, Poco::Net::HTTPResponse::HTTP_OK, pBody);
		return;
	}
	needsManager(caller);
	_service.selectProvider(provider);
	const std::vector<std::string> models = _service.models();
	pBody->set("provider", _service.provider());
	pBody->set("model", _service.model());
	pBody->set("models", toArray(models));
	sendJSON(response, Poco::Net::HTTPResponse::HTTP_OK, pBody);
}


void ChatEndpoint::config(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const
{
	needsManager(caller);
	if (request.getMethod() == Poco::Net::HTTPRequest::HTTP_GET)
	{
		const ChatSettings settings = _service.settings();
		Poco::JSON::Object::Ptr pBody = new Poco::JSON::Object;
		pBody->set("current", settings.provider);
		Poco::JSON::Array::Ptr pProviders = new Poco::JSON::Array;
		for (const ProviderSettings& entry: settings.providers)
		{
			Poco::JSON::Object::Ptr pEntry = entry.toJSON();
			// Never a key.
			pEntry->remove("apiKey");
			pEntry->set("kind", entry.effectiveKind());
			pEntry->set("defaultBaseUrl", ProviderSettings::defaultBaseUrl(entry.effectiveKind()));
			pEntry->set("hasApiKey", _service.hasKey(entry.name));
			pEntry->set("usesApiKey", _params.keysFromRequests && ProviderSettings::usesApiKey(entry.effectiveKind()));
			pEntry->set("usesServers", ProviderSettings::usesServers(entry.effectiveKind()));
			pProviders->add(pEntry);
		}
		pBody->set("providers", pProviders);
		sendJSON(response, Poco::Net::HTTPResponse::HTTP_OK, pBody);
		return;
	}
	needsMethod(request, Poco::Net::HTTPRequest::HTTP_POST);
	const Poco::JSON::Object::Ptr pRequest = readObject(request, _params.maxBodySize);
	if (!pRequest->isArray("providers"))
	{
		throw Refusal("the request has no providers", Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
	}
	const Poco::JSON::Array::Ptr pProviders = pRequest->getArray("providers");
	const ChatSettings current = _service.settings();
	std::vector<ProviderSettings> providers;
	for (std::size_t i = 0; i < pProviders->size(); ++i)
	{
		if (!pProviders->isObject(static_cast<unsigned>(i)))
		{
			throw Refusal("a provider is not an object", Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
		}
		ProviderSettings entry;
		try
		{
			entry = ProviderSettings::fromJSON(pProviders->getObject(static_cast<unsigned>(i)));
		}
		catch (const Poco::DataFormatException& exc)
		{
			throw Refusal(exc.message(), Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
		}
		if (!entry.apiKey.empty()) needsKeysFromRequests(_params);
		if (!_params.keysFromRequests) needsSameAddress(current, entry, _service.hasKey(entry.name));
		providers.push_back(std::move(entry));
	}
	_service.configure(providers);
	Poco::JSON::Object::Ptr pBody = ok();
	const std::vector<std::string> models = _service.models();
	pBody->set("provider", _service.provider());
	pBody->set("model", _service.model());
	pBody->set("models", toArray(models));
	pBody->set("providers", toArray(_service.providers()));
	sendJSON(response, Poco::Net::HTTPResponse::HTTP_OK, pBody);
}


void ChatEndpoint::key(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const Caller& caller) const
{
	needsMethod(request, Poco::Net::HTTPRequest::HTTP_POST);
	needsManager(caller);
	needsKeysFromRequests(_params);
	const Poco::JSON::Object::Ptr pRequest = readObject(request, _params.maxBodySize);
	const std::string provider = stringMember(pRequest, "provider");
	_service.setKey(provider, stringMember(pRequest, "apiKey"));
	Poco::JSON::Object::Ptr pBody = ok();
	pBody->set("provider", provider);
	sendJSON(response, Poco::Net::HTTPResponse::HTTP_OK, pBody);
}


Poco::JSON::Object::Ptr ChatEndpoint::readObject(Poco::Net::HTTPServerRequest& request, std::size_t maxSize) const
{
	const Poco::JSON::Object::Ptr pObject = Poco::AI::MCP::HTTP::Impl::parseObject(readJSON(request, maxSize));
	if (pObject == nullptr)
	{
		throw Refusal(NO_OBJECT, Poco::Net::HTTPResponse::HTTP_BAD_REQUEST);
	}
	return pObject;
}


Poco::JSON::Array::Ptr ChatEndpoint::providerStatus(const Caller& caller) const
{
	Poco::JSON::Array::Ptr pStatus = new Poco::JSON::Array;
	for (const ProviderStatus& status: _service.providerStatus())
	{
		Poco::JSON::Object::Ptr pEntry = new Poco::JSON::Object;
		pEntry->set("name", status.name);
		if (status.probed)
		{
			pEntry->set("reachable", status.reachable);
			const std::string detail = detailFor(status, caller);
			if (!detail.empty()) pEntry->set("detail", detail);
			pEntry->set("modelCount", static_cast<Poco::UInt64>(status.modelCount));
		}
		pStatus->add(pEntry);
	}
	return pStatus;
}


} // namespace Poco::AI
