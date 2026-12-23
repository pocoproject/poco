//
// ServerTransport.cpp
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  ServerTransport
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/HTTP/ServerTransport.h"
#include "Poco/AI/MCP/HTTP/Body.h"
#include "Headers.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Timeout.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/MediaType.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/MessageHeader.h"
#include "Poco/NumberParser.h"
#include "Poco/String.h"
#include "Poco/Format.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include "Poco/Exception.h"
#include "Poco/Event.h"
#include "Poco/Mutex.h"
#include "Poco/Clock.h"
#include "Poco/Timespan.h"
#include "Poco/Bugcheck.h"
#include "Poco/Dynamic/Var.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <limits>
#include <optional>
#include <deque>
#include <exception>
#include <ostream>
#include <set>
#include <utility>


#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_ANDROID
#include "ServerTransport_LINUX.cpp"
#else
#include "ServerTransport_DUMMY.cpp"
#endif


namespace Poco::AI::MCP::HTTP {


namespace
{
	using Id = Request::Id;
	using ErrorCode = Response::ErrorCode;

	const std::string PROTOCOL_VERSION_HEADER("MCP-Protocol-Version");
	const std::string METHOD_HEADER("Mcp-Method");
	const std::string NAME_HEADER("Mcp-Name");
	const std::string PARAM_HEADER_PREFIX("Mcp-Param-");

	constexpr long SUBSCRIPTION_POLL_MILLISECONDS = 100;
		/// How often the transport looks whether a subscription has ended.

	constexpr Poco::Timespan::TimeDiff MIN_USER_TIMEOUT_MILLISECONDS = 1000;
		/// The shortest user timeout of a subscriber's connection: TCP needs
		/// some hundred milliseconds to send a lost packet again.


	template <typename... Args>
	void log(const std::string& loggerName, Poco::Message::Priority priority, const std::string& format, const Args&... args)
		/// Logs a message. Never throws: a log that cannot be written costs
		/// no client its reply.
	{
		try
		{
			Poco::Logger& logger = Poco::Logger::get(loggerName);
			if (logger.is(priority)) logger.log(Poco::Message(logger.name(), Poco::format(format, args...), priority));
		}
		catch (...)
		{
			// There is no other place to report it.
		}
	}


	[[nodiscard]] std::optional<std::string> toJSON(const Poco::JSON::Object::Ptr& pMessage, std::string& failure)
		/// The message as JSON. Returns nothing, and sets failure to the
		/// reason, if a value in it has no JSON form, e.g. a null pointer that
		/// a handler put into its result.
	{
		try
		{
			return serialize(pMessage);
		}
		catch (const Poco::Exception& exc)
		{
			failure = exc.displayText();
		}
		catch (const std::exception& exc)
		{
			failure = exc.what();
		}
		return std::nullopt;
	}


	[[nodiscard]] ServerTransport::Reply refusal(Poco::Net::HTTPResponse::HTTPStatus status)
		/// A refusal of the request as a whole, without a message.
	{
		ServerTransport::Reply reply;
		reply.status = status;
		return reply;
	}


	[[nodiscard]] ServerTransport::Reply errorReply(Poco::Net::HTTPResponse::HTTPStatus status, const Id& id, ErrorCode code, const std::string& message)
	{
		ServerTransport::Reply reply;
		reply.status = status;
		reply.message = Response::error(id, code, message);
		return reply;
	}


	[[nodiscard]] ServerTransport::Reply closing(ServerTransport::Reply reply)
		/// The reply to a request whose body is left unread: the connection
		/// cannot carry another request.
	{
		reply.headers.set("Connection", "close");
		return reply;
	}


	[[nodiscard]] bool header(const Poco::Net::HTTPServerRequest& request, const std::string& name, std::string& value)
		/// Sets value to the header without the whitespace around it and
		/// returns true, if the request has the header.
	{
		const auto it = request.find(name);
		if (it == request.end()) return false;
		value = Poco::trim(it->second);
		return true;
	}


	[[nodiscard]] bool acceptHeader(const Poco::Net::HTTPServerRequest& request, std::string& value)
		/// Sets value to the Accept header and returns true, if the request
		/// has one. It is a list, which may come on several lines: they are
		/// joined.
	{
		const std::vector<std::string> lines = request.getAll("Accept");
		value = Poco::cat(std::string(", "), lines.begin(), lines.end());
		return !lines.empty();
	}


	[[nodiscard]] std::optional<Poco::Net::StreamSocket> socketOf(const Poco::Net::HTTPServerRequest& request)
		/// Returns the socket of a request, or nothing if the request does
		/// not give it.
	{
		const auto* pRequest = dynamic_cast<const Poco::Net::HTTPServerRequestImpl*>(&request);
		if (pRequest == nullptr) return std::nullopt;
		// socket() is not const; the request the HTTP server made is not
		// either.
		return const_cast<Poco::Net::HTTPServerRequestImpl*>(pRequest)->socket();
	}


	[[nodiscard]] std::function<bool ()> clientGone(const Poco::Net::HTTPServerRequest& request)
		/// Returns a function that tells, without waiting, whether the client
		/// of the request has closed its connection, or the server has shut it
		/// down: whether its socket reads the end, or fails. A request sent
		/// behind this one is no end, but while it waits in the socket, it
		/// hides that the client has closed the connection. Over TLS, where
		/// looking ahead may wait for a whole record, and for a request that
		/// does not give its socket, the function returns false.
	{
		if (request.secure()) return [] { return false; };
		const std::optional<Poco::Net::StreamSocket> connection = socketOf(request);
		if (!connection.has_value()) return [] { return false; };
		return [socket = *connection]() mutable
		{
			const Poco::Timespan noWait;
			try
			{
				if (!socket.poll(noWait, Poco::Net::Socket::SELECT_READ)) return false;
				char next = 0;
				if (socket.receiveBytes(&next, 1, MSG_PEEK) <= 0) return true;
				// On Linux, the bytes that wait can still be read after the
				// socket was shut down, but a poll for an error reports that.
				return socket.poll(noWait, Poco::Net::Socket::SELECT_ERROR);
			}
			catch (const Poco::Exception&)
			{
				return true;
			}
		};
	}


	class UnacknowledgedLimit
		/// While it lasts, the system closes the connection of a subscriber
		/// that leaves data unacknowledged for half the keep-alive time, so
		/// that the write of the comment line after the lost one fails. Where
		/// the system has no option for it, TCP decides when it gives up; an
		/// option that the host has set on its socket stays as it is.
	{
	public:
		POCO_NODISCARD_CTOR UnacknowledgedLimit(const Poco::Net::HTTPServerRequest& request, std::chrono::milliseconds keepAlive);
		~UnacknowledgedLimit();

		UnacknowledgedLimit() = delete;
		UnacknowledgedLimit(const UnacknowledgedLimit&) = delete;
		UnacknowledgedLimit(UnacknowledgedLimit&&) = delete;
		UnacknowledgedLimit& operator = (const UnacknowledgedLimit&) = delete;
		UnacknowledgedLimit& operator = (UnacknowledgedLimit&&) = delete;

	private:
		std::optional<Poco::Net::StreamSocket> _limited;
			/// The connection with the limit; empty if none was set.
	};


	UnacknowledgedLimit::UnacknowledgedLimit(const Poco::Net::HTTPServerRequest& request, std::chrono::milliseconds keepAlive)
	{
		std::optional<Poco::Net::StreamSocket> socket = socketOf(request);
		if (!socket.has_value()) return;
		const int milliseconds = static_cast<int>(std::clamp<Poco::Timespan::TimeDiff>(keepAlive.count()/2, MIN_USER_TIMEOUT_MILLISECONDS, std::numeric_limits<int>::max()));
		try
		{
			if (userTimeout(*socket) != 0) return;
			setUserTimeout(*socket, milliseconds);
			_limited = socket;
		}
		catch (const Poco::Exception&)
		{
			// The subscription goes on without the limit.
		}
	}


	UnacknowledgedLimit::~UnacknowledgedLimit()
	{
		if (!_limited.has_value()) return;
		try
		{
			// The connection may carry other requests.
			setUserTimeout(*_limited, 0);
		}
		catch (const Poco::Exception&)
		{
			// The connection has been closed.
		}
	}


	[[nodiscard]] std::string repeatedHeader(const Poco::Net::HTTPServerRequest& request)
		/// The name of an MCP header that the request has more than once, or
		/// an empty string.
	{
		std::set<std::string> seen;
		for (const auto& field: request)
		{
			const std::string name = Poco::toLower(field.first);
			const bool mcp = name == Poco::toLower(PROTOCOL_VERSION_HEADER) || name == Poco::toLower(METHOD_HEADER) || name == Poco::toLower(NAME_HEADER)
				|| name.compare(0, PARAM_HEADER_PREFIX.size(), Poco::toLower(PARAM_HEADER_PREFIX)) == 0;
			if (mcp && !seen.insert(name).second) return field.first;
		}
		return std::string();
	}


	[[nodiscard]] bool isJSON(const std::string& contentType)
	{
		return !contentType.empty() && Poco::Net::MediaType(contentType).matches("application", "json");
	}


	[[nodiscard]] bool acceptsJSON(const std::string& accept)
		/// Returns true if the Accept header has a range that takes
		/// application/json with a quality above zero.
	{
		std::vector<std::string> ranges;
		Poco::Net::MessageHeader::splitElements(accept, ranges);
		for (const std::string& text: ranges)
		{
			const Poco::Net::MediaType range(text);
			if (!range.matchesRange("application", "json")) continue;
			double quality = 1;
			if (range.hasParameter("q") && !Poco::NumberParser::tryParseFloat(range.getParameter("q"), quality)) continue;
			if (quality > 0) return true;
		}
		return false;
	}


	[[nodiscard]] bool acceptsEventStream(const Poco::Net::HTTPServerRequest& request)
		/// Returns true if the Accept header of the request names
		/// text/event-stream with a quality above zero. A range such as */*
		/// does not count: only a client that asks for event streams is
		/// sent one.
	{
		try
		{
			std::string accept;
			if (!acceptHeader(request, accept)) return false;
			std::vector<std::string> ranges;
			Poco::Net::MessageHeader::splitElements(accept, ranges);
			for (const std::string& text: ranges)
			{
				const Poco::Net::MediaType range(text);
				if (!range.matches("text", "event-stream")) continue;
				double quality = 1;
				if (range.hasParameter("q") && !Poco::NumberParser::tryParseFloat(range.getParameter("q"), quality)) continue;
				if (quality > 0) return true;
			}
		}
		catch (const std::exception&)
		{
			// A header that cannot be read asks for nothing.
			return false;
		}
		return false;
	}


	[[nodiscard]] bool isDecimal(const std::string& text)
		/// Returns true if text is a decimal number: digits, with a sign and
		/// a fraction or not.
	{
		std::size_t i = (!text.empty() && text[0] == '-') ? 1 : 0;
		const std::size_t integral = i;
		while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i;
		if (i == integral) return false;
		if (i == text.size()) return true;
		if (text[i] != '.') return false;
		const std::size_t fraction = ++i;
		while (i < text.size() && text[i] >= '0' && text[i] <= '9') ++i;
		return i > fraction && i == text.size();
	}


	[[nodiscard]] bool sameParam(const Tool::HeaderAnnotation& annotation, const Poco::Dynamic::Var& value, const std::string& rendered, const std::string& received)
		/// Returns true if a header received carries the value of the
		/// parameter: an integer as the same number, 42.0 as well as 42, any
		/// other value as the same text.
	{
		if (annotation.type == "integer" && !value.isString() && value.isNumeric() && isDecimal(received))
		{
			double number = 0;
			return Poco::NumberParser::tryParseFloat(received, number) && number == value.convert<double>();
		}
		return received == rendered;
	}


	[[nodiscard]] bool hasEnvelope(const Poco::JSON::Object::Ptr& pMessage)
		/// Returns true if the request carries the _meta object every request
		/// of the protocol needs, with a revision and the client capabilities.
	{
		if (!pMessage->isObject("params")) return false;
		const Poco::JSON::Object::Ptr pParams = pMessage->getObject("params");
		if (!pParams->isObject("_meta")) return false;
		const Poco::JSON::Object::Ptr pMeta = pParams->getObject("_meta");
		return pMeta->get(META_PROTOCOL_VERSION).isString() && pMeta->isObject(META_CLIENT_CAPABILITIES);
	}


	[[nodiscard]] Poco::Net::HTTPResponse::HTTPStatus statusOf(const Poco::JSON::Object::Ptr& pReply, const Poco::JSON::Object::Ptr& pMessage)
		/// The status of a reply of the server: 200, but for the errors that
		/// refuse a request before its method runs.
	{
		if (!pReply->isObject("error")) return Poco::Net::HTTPResponse::HTTP_OK;
		const Poco::Dynamic::Var code = pReply->getObject("error")->get("code");
		if (!code.isInteger()) return Poco::Net::HTTPResponse::HTTP_OK;
		const int value = code.convert<int>();
		if (value == static_cast<int>(ErrorCode::METHOD_NOT_FOUND))
		{
			return Poco::Net::HTTPResponse::HTTP_NOT_FOUND;
		}
		if (value == static_cast<int>(ErrorCode::INVALID_REQUEST)
			|| value == static_cast<int>(ErrorCode::UNSUPPORTED_PROTOCOL_VERSION)
			|| value == static_cast<int>(ErrorCode::MISSING_REQUIRED_CLIENT_CAPABILITY)
			|| !hasEnvelope(pMessage))
		{
			return Poco::Net::HTTPResponse::HTTP_BAD_REQUEST;
		}
		return Poco::Net::HTTPResponse::HTTP_OK;
	}


	[[nodiscard]] std::string nameMismatch(const Poco::Net::HTTPServerRequest& request, const std::string& method, const Poco::JSON::Object::Ptr& pParams)
		/// Checks the Mcp-Name header of a request that names a tool, a
		/// prompt or a resource.
	{
		std::string key;
		if (method == "tools/call" || method == "prompts/get") key = "name";
		else if (method == "resources/read") key = "uri";
		else return std::string();

		const Poco::Dynamic::Var name = pParams.isNull() ? Poco::Dynamic::Var() : pParams->get(key);
		std::string received;
		if (!header(request, NAME_HEADER, received))
		{
			return name.isString() ? "the request has no Mcp-Name header" : std::string();
		}
		std::string decoded;
		if (!decodeHeaderValue(received, decoded))
		{
			return isHeaderText(received) ? "the Mcp-Name header is not valid base64" : "the Mcp-Name header has invalid characters";
		}
		if (name.isString() && decoded != name.extract<std::string>())
		{
			return "the Mcp-Name header does not match the " + key + " of the request";
		}
		return std::string();
	}


	[[nodiscard]] std::string paramMismatch(const Server& server, const Poco::Net::HTTPServerRequest& request, const Poco::JSON::Object::Ptr& pParams)
		/// Checks the Mcp-Param headers of a tool call against the arguments
		/// the input schema of the tool marks with x-mcp-header. A parameter
		/// without a value has no header: one that is sent is a mismatch. So
		/// is a value that no header can carry.
	{
		if (pParams.isNull() || !pParams->get("name").isString()) return std::string();
		const std::optional<Tool> tool = server.findTool(pParams->getValue<std::string>("name"));
		if (!tool || tool->inputSchema.isNull()) return std::string();

		std::vector<Tool::HeaderAnnotation> annotations;
		try
		{
			annotations = tool->headerAnnotations();
		}
		catch (const Poco::DataFormatException&)
		{
			// The server takes no such tool (Server::registerTool()).
			return std::string();
		}
		const Poco::JSON::Object::Ptr pArguments = pParams->isObject("arguments") ? pParams->getObject("arguments") : Poco::JSON::Object::Ptr();
		for (const Tool::HeaderAnnotation& annotation: annotations)
		{
			const std::string name = PARAM_HEADER_PREFIX + annotation.name;
			std::string received;
			const bool sent = header(request, name, received);
			std::string decoded;
			if (sent && !decodeHeaderValue(received, decoded))
			{
				return isHeaderText(received) ? "the " + name + " header is not valid base64" : "the " + name + " header has invalid characters";
			}
			const Poco::Dynamic::Var value = valueAt(pArguments, annotation.path);
			if (value.isEmpty())
			{
				if (!sent) continue;
				return "the " + name + " header has no argument to match";
			}
			std::string rendered;
			// A text that is too long in the base64 form may have come as it is.
			if (!renderParam(value, rendered) || (!sent && headerValue(rendered).size() > MAX_HEADER_VALUE))
			{
				return "the " + name + " header cannot carry the argument";
			}
			if (!sent)
			{
				return "the request has no " + name + " header";
			}
			if (!sameParam(annotation, value, rendered, decoded))
			{
				return "the " + name + " header does not match the argument";
			}
		}
		return std::string();
	}


	[[nodiscard]] std::string headerMismatch(const Server& server, const Poco::Net::HTTPServerRequest& request, const Poco::JSON::Object::Ptr& pMessage)
		/// What in the MCP headers of the request does not match its message,
		/// or an empty string.
	{
		// A message that is neither a request nor a notification gets its
		// answer from the server.
		const Poco::Dynamic::Var method = pMessage->get("method");
		if (pMessage->optValue<std::string>("jsonrpc", "") != JSONRPC_VERSION || !method.isString()) return std::string();
		const bool isRequest = pMessage->has("id");
		if (isRequest && !isValidId(pMessage->get("id"))) return std::string();

		const std::string& methodName = method.extract<std::string>();
		const Poco::JSON::Object::Ptr pParams = pMessage->isObject("params") ? pMessage->getObject("params") : Poco::JSON::Object::Ptr();
		const Poco::JSON::Object::Ptr pMeta = (!pParams.isNull() && pParams->isObject("_meta")) ? pParams->getObject("_meta") : Poco::JSON::Object::Ptr();
		const Poco::Dynamic::Var revision = pMeta.isNull() ? Poco::Dynamic::Var() : pMeta->get(META_PROTOCOL_VERSION);

		// One field of each: an intermediary that routes on another of
		// several, or on all of them joined, would see another request.
		const std::string repeated = repeatedHeader(request);
		if (!repeated.empty()) return "the request has more than one " + repeated + " header";

		// A header that is sent matches the message, whatever it is.
		std::string version;
		const bool hasVersion = header(request, PROTOCOL_VERSION_HEADER, version);
		if (hasVersion && revision.isString() && version != revision.extract<std::string>())
		{
			return "the MCP-Protocol-Version header does not match the revision of the request";
		}
		std::string methodHeader;
		const bool hasMethod = header(request, METHOD_HEADER, methodHeader);
		if (hasMethod && methodHeader != methodName)
		{
			return "the Mcp-Method header does not match the method of the request";
		}

		// A request of this revision carries the headers it needs. Any other
		// request, e.g. one without a _meta object or of another revision,
		// gets the answer of the server, which names what it is missing.
		if (!isRequest || !revision.isString() || revision.extract<std::string>() != PROTOCOL_VERSION) return std::string();
		if (!hasVersion) return "the request has no MCP-Protocol-Version header";
		if (!hasMethod) return "the request has no Mcp-Method header";
		std::string mismatch = nameMismatch(request, methodName, pParams);
		if (mismatch.empty() && methodName == "tools/call")
		{
			mismatch = paramMismatch(server, request, pParams);
		}
		return mismatch;
	}
}


class ServerTransport::EventStream
	/// The response as an event stream of the handler's notifications, then
	/// the reply. It opens with its first message: a request without
	/// notifications gets its reply as a JSON object.
{
public:
	EventStream(const Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const std::string& loggerName);
	~EventStream() = default;

	EventStream() = delete;
	EventStream(const EventStream&) = delete;
	EventStream(EventStream&&) = delete;
	EventStream& operator = (const EventStream&) = delete;
	EventStream& operator = (EventStream&&) = delete;

	[[nodiscard]] bool opened() const;
		/// Returns true once the stream has sent its first message.

	[[nodiscard]] bool failed() const;
		/// Returns true once a write has failed: the client has gone away.
		/// Does not wait for a write that is in progress.

	void send(const Poco::JSON::Object::Ptr& pMessage);
		/// Sends a message as an event, from any thread. Never throws;
		/// drops a message that cannot be written as JSON, and every one
		/// once the client has gone away.

	void sendText(const std::string& json);
		/// Sends the JSON of a message as an event, from any thread. Never
		/// throws; drops it once the client has gone away.

	void comment();
		/// Sends a comment line, which a client ignores.

private:
	void write(const std::string& text);
	void open();
	void fail(const std::string& what);

	const Poco::Net::HTTPServerRequest& _request;
	Poco::Net::HTTPServerResponse& _response;
	std::string _loggerName;
	mutable Poco::FastMutex _mutex;
	std::ostream* _pStream = nullptr;
	std::atomic<bool> _failed{false};
};


ServerTransport::EventStream::EventStream(const Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const std::string& loggerName):
	_request(request),
	_response(response),
	_loggerName(loggerName)
{
}


bool ServerTransport::EventStream::opened() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _pStream != nullptr;
}


bool ServerTransport::EventStream::failed() const
{
	return _failed;
}


void ServerTransport::EventStream::send(const Poco::JSON::Object::Ptr& pMessage)
{
	if (pMessage.isNull()) return;
	std::string failure;
	const std::optional<std::string> json = toJSON(pMessage, failure);
	if (json.has_value()) sendText(*json);
	else log(_loggerName, Poco::Message::PRIO_WARNING, "MCP notification dropped because it cannot be written as JSON: %s", failure);
}


void ServerTransport::EventStream::sendText(const std::string& json)
{
	write("event: message\ndata: " + json + "\n\n");
}


void ServerTransport::EventStream::comment()
{
	write(":\n\n");
}


void ServerTransport::EventStream::write(const std::string& text)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (_failed) return;
	try
	{
		if (_pStream == nullptr) open();
		*_pStream << text;
		_pStream->flush();
		if (!_pStream->good()) fail("the stream failed");
	}
	catch (const Poco::Exception& exc)
	{
		fail(exc.displayText());
	}
	catch (const std::exception& exc)
	{
		fail(exc.what());
	}
}


void ServerTransport::EventStream::open()
{
	_response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_OK);
	_response.setContentType("text/event-stream");
	_response.set("Cache-Control", "no-cache");
	// Keeps a proxy from holding events back.
	_response.set("X-Accel-Buffering", "no");
	if (_request.getVersion() == Poco::Net::HTTPMessage::HTTP_1_0)
	{
		// No chunks: the stream ends with the connection.
		_response.setKeepAlive(false);
	}
	else
	{
		_response.setChunkedTransferEncoding(true);
	}
	_pStream = &_response.send();
}


void ServerTransport::EventStream::fail(const std::string& what)
{
	_failed = true;
	log(_loggerName, Poco::Message::PRIO_DEBUG, "Cannot send an event of an MCP response stream: %s", what);
}


class ServerTransport::Listening
	/// The subscription of a request that handle() serves, and the queue
	/// where its messages wait for the thread of the request, so that a slow
	/// client does not hold up the threads that send them. The server sends
	/// to this object, so the subscription ends with it. Only push() is
	/// called from other threads.
{
public:
	static constexpr std::size_t MAX_WAITING = 1024;
		/// The most messages that may wait. A client that falls further
		/// behind loses its subscription.

	explicit Listening(Server& server);
	~Listening();

	Listening() = delete;
	Listening(const Listening&) = delete;
	Listening(Listening&&) = delete;
	Listening& operator = (const Listening&) = delete;
	Listening& operator = (Listening&&) = delete;

	void begin(Server::SubscriptionHandle subscription, const Id& requestId);
		/// Takes the subscription that the request with the id has begun.

	void end();
		/// Ends the subscription, if it has begun; nothing arrives afterwards.

	void push(const Poco::JSON::Object::Ptr& pMessage);
		/// Queues a message for the thread of the request.

	[[nodiscard]] std::deque<Poco::JSON::Object::Ptr> take();
		/// Removes and returns the waiting messages.

	void awaitMessage();
		/// Waits for a message, at most until the next check whether the
		/// subscription has ended.

	[[nodiscard]] bool overflow() const;
		/// Returns true once a message found no room.

	[[nodiscard]] Server::SubscriptionHandle subscription() const;
		/// Returns the subscription; zero before it begins and after it ends.

	[[nodiscard]] const Id& requestId() const;
		/// Returns the id of the request of the subscription.

private:
	Server& _server;
	mutable Poco::FastMutex _mutex;
	std::deque<Poco::JSON::Object::Ptr> _waiting;
	bool _overflowed = false;
	Poco::Event _arrived;
	Server::SubscriptionHandle _subscription = 0;
	Id _requestId;
};


ServerTransport::Listening::Listening(Server& server):
	_server(server)
{
}


ServerTransport::Listening::~Listening()
{
	try
	{
		end();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void ServerTransport::Listening::begin(Server::SubscriptionHandle subscription, const Id& requestId)
{
	_subscription = subscription;
	_requestId = requestId;
}


void ServerTransport::Listening::end()
{
	if (_subscription == 0) return;
	_server.unsubscribe(_subscription);
	_subscription = 0;
}


void ServerTransport::Listening::push(const Poco::JSON::Object::Ptr& pMessage)
{
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (_waiting.size() >= MAX_WAITING)
		{
			_overflowed = true;
		}
		else
		{
			_waiting.push_back(pMessage);
		}
	}
	_arrived.set();
}


std::deque<Poco::JSON::Object::Ptr> ServerTransport::Listening::take()
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	std::deque<Poco::JSON::Object::Ptr> taken;
	taken.swap(_waiting);
	return taken;
}


void ServerTransport::Listening::awaitMessage()
{
	(void) _arrived.tryWait(SUBSCRIPTION_POLL_MILLISECONDS);
}


bool ServerTransport::Listening::overflow() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _overflowed;
}


Server::SubscriptionHandle ServerTransport::Listening::subscription() const
{
	return _subscription;
}


const Id& ServerTransport::Listening::requestId() const
{
	return _requestId;
}


ServerTransport::ServerTransport(const Params& params):
	_params(params)
{
	if (_params.keepAlive <= std::chrono::milliseconds::zero())
	{
		throw Poco::InvalidArgumentException("The keep-alive time of an MCP server transport must be above zero");
	}
}


ServerTransport::Reply ServerTransport::answer(Server& server, Poco::Net::HTTPServerRequest& request, const RequestContext& context) const
{
	return answerRequest(server, request, context, nullptr);
}


ServerTransport::Reply ServerTransport::answerRequest(Server& server, Poco::Net::HTTPServerRequest& request, const RequestContext& context, Listening* pListening) const
{
	try
	{
		if (request.getAutoDecode()) return closing(decodedHeaders());
		Reply reply;
		if (refuse(request, reply)) return closing(reply);
		if (request.hasContentLength() && std::cmp_greater(request.getContentLength64(), _params.maxMessageSize))
		{
			return closing(tooLarge());
		}
		std::string body;
		try
		{
			body = Impl::readBody(request.stream(), _params.maxMessageSize);
		}
		catch (const Poco::DataFormatException&)
		{
			return closing(tooLarge());
		}
		catch (const Poco::Exception& exc)
		{
			log(_params.loggerName, Poco::Message::PRIO_DEBUG, "Cannot read the body of an MCP request: %s", exc.displayText());
			return closing(errorReply(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST, Id(), ErrorCode::PARSE_ERROR, "Parse error: the body cannot be read"));
		}
		if (Impl::brokeOff(request, body.size()))
		{
			return closing(errorReply(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST, Id(), ErrorCode::PARSE_ERROR, "Parse error: the body broke off"));
		}
		return answerMessage(server, request, body, context, pListening);
	}
	catch (const Poco::Exception& exc)
	{
		return failed(exc.displayText());
	}
	catch (const std::exception& exc)
	{
		return failed(exc.what());
	}
	catch (...)
	{
		return failed("unknown exception");
	}
}


ServerTransport::Reply ServerTransport::answer(Server& server, const Poco::Net::HTTPServerRequest& request, const std::string& body, const RequestContext& context) const
{
	try
	{
		if (request.getAutoDecode()) return decodedHeaders();
		Reply reply;
		if (refuse(request, reply)) return reply;
		if (body.size() > _params.maxMessageSize) return tooLarge();
		return answerMessage(server, request, body, context, nullptr);
	}
	catch (const Poco::Exception& exc)
	{
		return failed(exc.displayText());
	}
	catch (const std::exception& exc)
	{
		return failed(exc.what());
	}
	catch (...)
	{
		return failed("unknown exception");
	}
}


void ServerTransport::send(const Reply& reply, Poco::Net::HTTPServerResponse& response) const
{
	Reply sent(reply);
	const std::string body = bodyOf(sent);
	response.setStatusAndReason(sent.status);
	for (const auto& header: sent.headers)
	{
		response.set(header.first, header.second);
	}
	if (sent.message.isNull())
	{
		response.setContentLength(0);
		response.send();
		return;
	}
	response.setContentType("application/json");
	response.sendBuffer(body.data(), body.size());
}


void ServerTransport::handle(Server& server, Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const RequestContext& context) const
{
	// The notifications of a handler open an event stream, which then
	// carries the reply as well, for a client that takes one. So do the
	// messages of a subscription, which has no reply while it lasts.
	EventStream stream(request, response, _params.loggerName);
	Listening listening(server);
	RequestContext streaming(context);
	const bool streams = acceptsEventStream(request);
	const bool subscribes = streams && _params.maxSubscriptions > 0;
	streaming.subscriptions = subscribes;
	if (streams && !streaming.notify)
	{
		streaming.notify = [&stream](const Poco::JSON::Object::Ptr& pNotification) { stream.send(pNotification); };
		// Over TLS nothing else shows that the client has gone.
		streaming.cancelled = [given = context.cancelled, &stream]() { return (given && given()) || stream.failed(); };
	}
	Reply reply = answerRequest(server, request, streaming, subscribes ? &listening : nullptr);
	if (listening.subscription() != 0)
	{
		serveSubscription(server, request, context, stream, listening);
		return;
	}
	if (stream.opened())
	{
		if (!reply.message.isNull()) stream.sendText(bodyOf(reply));
		return;
	}
	try
	{
		send(reply, response);
	}
	catch (const Poco::Exception& exc)
	{
		// The client has gone away; the connection ends with the request.
		log(_params.loggerName, Poco::Message::PRIO_DEBUG, "Cannot send the reply to an MCP request: %s", exc.displayText());
	}
}


void ServerTransport::serveSubscription(const Server& server, const Poco::Net::HTTPServerRequest& request, const RequestContext& context, EventStream& stream, Listening& listening) const
{
	const auto sendWaiting = [&listening, &stream]()
	{
		for (const Poco::JSON::Object::Ptr& pMessage: listening.take()) stream.send(pMessage);
	};
	std::optional<std::string> failure;
	try
	{
		const UnacknowledgedLimit limit(request, _params.keepAlive);
		const std::function<bool ()> gone = clientGone(request);
		Poco::Clock lastComment;
		sendWaiting();
		while (server.subscribed(listening.subscription()) && !listening.overflow() && !gone() && !context.isCancelled() && !stream.failed())
		{
			listening.awaitMessage();
			sendWaiting();
			if (MCP::Impl::elapsedSince(lastComment) >= _params.keepAlive)
			{
				stream.comment();
				lastComment.update();
			}
		}
	}
	catch (const Poco::Exception& exc)
	{
		// E.g. the cancellation callback of the host failed: the subscription
		// ends with the request.
		failure = exc.displayText();
	}
	catch (const std::exception& exc)
	{
		failure = exc.what();
	}
	catch (...)
	{
		failure = "unknown exception";
	}
	logEnd(listening, failure);
	// Nothing arrives after end(), so the last messages, such as the result
	// when the server ends its subscriptions, go out too.
	listening.end();
	try
	{
		sendWaiting();
	}
	catch (...)
	{
		// The client gets no more of the stream.
	}
}


void ServerTransport::logEnd(const Listening& listening, const std::optional<std::string>& failure) const
{
	if (failure)
	{
		log(_params.loggerName, Poco::Message::PRIO_ERROR, "MCP subscription of request %s ended because its request failed: %s", loggable(listening.requestId().toString()), *failure);
	}
	else if (listening.overflow())
	{
		log(_params.loggerName, Poco::Message::PRIO_WARNING, "MCP subscription of request %s ended: more than %z messages waited for the client", loggable(listening.requestId().toString()), Listening::MAX_WAITING);
	}
}


bool ServerTransport::allowsOrigin(const std::string& origin) const
{
	for (const std::string& allowed: _params.allowedOrigins)
	{
		if (allowed == "*" || Poco::icompare(allowed, origin) == 0) return true;
	}
	return false;
}


ServerTransport::Reply ServerTransport::unavailable()
{
	return errorReply(Poco::Net::HTTPResponse::HTTP_SERVICE_UNAVAILABLE, Id(), ErrorCode::INTERNAL_ERROR, "The MCP server is not available");
}


bool ServerTransport::refuse(const Poco::Net::HTTPServerRequest& request, Reply& reply) const
{
	std::string reason;
	std::string value;
	if (request.getMethod() != Poco::Net::HTTPRequest::HTTP_POST)
	{
		reply = refusal(Poco::Net::HTTPResponse::HTTP_METHOD_NOT_ALLOWED);
		reply.headers.set("Allow", Poco::Net::HTTPRequest::HTTP_POST);
		reason = "the method is not POST";
	}
	else if (header(request, "Origin", value) && !allowsOrigin(value))
	{
		reply = refusal(Poco::Net::HTTPResponse::HTTP_FORBIDDEN);
		reason = "the origin is not allowed";
	}
	else if (!isJSON(request.getContentType()))
	{
		reply = refusal(Poco::Net::HTTPResponse::HTTP_UNSUPPORTED_MEDIA_TYPE);
		reason = "the body is not JSON";
	}
	else if (acceptHeader(request, value) && !acceptsJSON(value))
	{
		reply = refusal(Poco::Net::HTTPResponse::HTTP_NOT_ACCEPTABLE);
		reason = "the client does not accept JSON";
	}
	else return false;

	log(_params.loggerName, Poco::Message::PRIO_DEBUG, "MCP request refused with %d: %s", static_cast<int>(reply.status), reason);
	return true;
}


ServerTransport::Reply ServerTransport::answerMessage(Server& server, const Poco::Net::HTTPServerRequest& request, const std::string& body, const RequestContext& context, Listening* pListening) const
{
	Poco::JSON::Object::Ptr pMessage;
	try
	{
		pMessage = parseMessage(body, _params.maxMessageValues);
	}
	catch (const MCPException& exc)
	{
		// Not JSON, or too many values, or a batch or another value that is
		// no message.
		const ErrorCode code = exc.code() == static_cast<int>(ErrorCode::PARSE_ERROR) ? ErrorCode::PARSE_ERROR : ErrorCode::INVALID_REQUEST;
		return errorReply(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST, Id(), code, exc.message());
	}

	const std::string mismatch = headerMismatch(server, request, pMessage);
	if (!mismatch.empty())
	{
		log(_params.loggerName, Poco::Message::PRIO_DEBUG, "MCP request refused: %s", loggable(mismatch));
		const Poco::Dynamic::Var id = pMessage->get("id");
		return errorReply(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST, isValidId(id) ? id : Id(), ErrorCode::HEADER_MISMATCH, "Header mismatch: " + mismatch);
	}
	return dispatchMessage(server, request, pMessage, context, pListening);
}


ServerTransport::Reply ServerTransport::dispatchMessage(Server& server, const Poco::Net::HTTPServerRequest& request, const Poco::JSON::Object::Ptr& pMessage, const RequestContext& context, Listening* pListening) const
{
	// A handler learns from isCancelled() that the client has gone, besides
	// what the context of the host tells.
	RequestContext handled(context);
	handled.cancelled = [given = context.cancelled, gone = clientGone(request)]() { return (given && given()) || gone(); };
	Reply reply;
	const Poco::Dynamic::Var method = pMessage->get("method");
	const Poco::Dynamic::Var requestId = pMessage->get("id");
	if (pListening != nullptr && isValidId(requestId) && method.isString() && method.extract<std::string>() == "subscriptions/listen")
	{
		// A request that stays open holds its thread: no more of them than
		// the host has threads to spare.
		const Server::ListenResult result = server.listen(pMessage, handled,
			[pListening](const Poco::JSON::Object::Ptr& pSubscriptionMessage) { pListening->push(pSubscriptionMessage); },
			_params.maxSubscriptions);
		reply.message = result.reply;
		if (result.subscription != 0)
		{
			// The subscription has begun: its stream is the answer.
			pListening->begin(result.subscription, requestId);
			return reply;
		}
		if (result.full)
		{
			// No room for the subscription now.
			reply.status = Poco::Net::HTTPResponse::HTTP_SERVICE_UNAVAILABLE;
			return reply;
		}
	}
	else
	{
		reply.message = server.handle(pMessage, handled);
	}
	if (reply.message.isNull())
	{
		reply.status = Poco::Net::HTTPResponse::HTTP_ACCEPTED;
		return reply;
	}
	reply.status = statusOf(reply.message, pMessage);
	return reply;
}


ServerTransport::Reply ServerTransport::tooLarge() const
{
	log(_params.loggerName, Poco::Message::PRIO_DEBUG, "MCP request refused with 413: the body is larger than %z bytes", _params.maxMessageSize);
	return refusal(Poco::Net::HTTPResponse::HTTP_REQUEST_ENTITY_TOO_LARGE);
}


ServerTransport::Reply ServerTransport::decodedHeaders() const
{
	const std::string reason("the HTTP server decodes RFC 2047 encoded words in request headers, "
		"so the MCP headers cannot be checked as they were sent; turn it off with "
		"Poco::Net::HTTPServerParams::setAutoDecodeHeaders(false)");
	log(_params.loggerName, Poco::Message::PRIO_ERROR, "MCP request refused: %s", reason);
	return errorReply(Poco::Net::HTTPResponse::HTTP_INTERNAL_SERVER_ERROR, Id(), ErrorCode::INTERNAL_ERROR, "Internal error");
}


ServerTransport::Reply ServerTransport::failed(const std::string& what, const Id& id) const
{
	log(_params.loggerName, Poco::Message::PRIO_ERROR, "MCP request failed: %s", what);
	return errorReply(Poco::Net::HTTPResponse::HTTP_INTERNAL_SERVER_ERROR, id, ErrorCode::INTERNAL_ERROR, "Internal error");
}


std::string ServerTransport::bodyOf(Reply& reply) const
{
	if (reply.message.isNull()) return std::string();
	std::string failure;
	std::optional<std::string> body = toJSON(reply.message, failure);
	if (body.has_value()) return std::move(*body);

	const Poco::Dynamic::Var id = reply.message->get("id");
	const Reply error = failed("the reply cannot be written as JSON: " + failure, isValidId(id) ? id : Id());
	reply.status = error.status;
	reply.message = error.message;
	return serialize(reply.message);
}


} // namespace Poco::AI::MCP::HTTP
