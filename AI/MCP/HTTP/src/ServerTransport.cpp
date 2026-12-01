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
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/MediaType.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/MessageHeader.h"
#include "Poco/NumberParser.h"
#include "Poco/String.h"
#include "Poco/Logger.h"
#include "Poco/Exception.h"
#include "Poco/Event.h"
#include "Poco/Mutex.h"
#include "Poco/Timestamp.h"
#include <functional>
#include <optional>
#include <deque>
#include <exception>
#include <ostream>
#include <set>
#include <typeinfo>


namespace Poco::AI::MCP::HTTP {


namespace
{
	const std::string PROTOCOL_VERSION_HEADER("MCP-Protocol-Version");
	const std::string METHOD_HEADER("Mcp-Method");
	const std::string NAME_HEADER("Mcp-Name");
	const std::string PARAM_HEADER_PREFIX("Mcp-Param-");

	constexpr long SUBSCRIPTION_POLL_MILLISECONDS = 100;
		/// How often the transport looks whether a subscription has ended.


	ServerTransport::Reply refusal(Poco::Net::HTTPResponse::HTTPStatus status)
		/// A refusal of the request as a whole, without a message.
	{
		ServerTransport::Reply reply;
		reply.status = status;
		return reply;
	}


	ServerTransport::Reply errorReply(Poco::Net::HTTPResponse::HTTPStatus status, const Id& id, ErrorCode code, const std::string& message)
	{
		ServerTransport::Reply reply;
		reply.status = status;
		reply.message = Response::error(id, code, message);
		return reply;
	}


	ServerTransport::Reply closing(ServerTransport::Reply reply)
		/// The reply to a request whose body is left unread: the connection
		/// cannot carry another request.
	{
		reply.headers.set("Connection", "close");
		return reply;
	}


	bool header(const Poco::Net::HTTPServerRequest& request, const std::string& name, std::string& value)
		/// Sets value to the header without the whitespace around it and
		/// returns true, if the request has the header.
	{
		const auto it = request.find(name);
		if (it == request.end()) return false;
		value = Poco::trim(it->second);
		return true;
	}


	std::function<bool ()> clientGone(const Poco::Net::HTTPServerRequest& request)
		/// Returns a function that tells, without waiting, whether the client
		/// of the request has closed its connection: whether its socket reads
		/// the end, or fails. A request sent behind this one is no end. Over
		/// TLS, where looking ahead may wait for a whole record, and for a
		/// request that does not give its socket, the function returns false.
	{
		if (request.secure()) return [] { return false; };
		try
		{
			// socket() is not const; the request the HTTP server made is not
			// either.
			Poco::Net::StreamSocket socket = const_cast<Poco::Net::HTTPServerRequestImpl&>(dynamic_cast<const Poco::Net::HTTPServerRequestImpl&>(request)).socket();
			return [socket]() mutable
			{
				try
				{
					if (!socket.poll(Poco::Timespan(), Poco::Net::Socket::SELECT_READ)) return false;
					char next = 0;
					return socket.receiveBytes(&next, 1, MSG_PEEK) <= 0;
				}
				catch (const Poco::Exception&)
				{
					return true;
				}
			};
		}
		catch (const std::bad_cast&)
		{
			return [] { return false; };
		}
	}


	std::string repeatedHeader(const Poco::Net::HTTPServerRequest& request)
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


	bool isJSON(const std::string& contentType)
	{
		return !contentType.empty() && Poco::Net::MediaType(contentType).matches("application", "json");
	}


	bool acceptsJSON(const std::string& accept)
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


	bool acceptsEventStream(const Poco::Net::HTTPServerRequest& request)
		/// Returns true if the Accept header of the request names
		/// text/event-stream with a quality above zero. A range such as */*
		/// does not count: only a client that asks for event streams is
		/// sent one.
	{
		try
		{
			std::string accept;
			if (!header(request, "Accept", accept)) return false;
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


	class EventStream
		/// The response of a request as an event stream, which carries the
		/// notifications of the handler and then the reply. The stream opens
		/// with its first message: a request whose handler sends no
		/// notification gets its reply as a JSON object.
	{
	public:
		EventStream(const Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const std::string& loggerName):
			_request(request),
			_response(response),
			_loggerName(loggerName)
		{
		}

		[[nodiscard]] bool opened() const
		{
			Poco::FastMutex::ScopedLock lock(_mutex);
			return _pStream != nullptr;
		}

		[[nodiscard]] bool failed() const
			/// Returns true once the stream has failed, because the client
			/// has gone away.
		{
			Poco::FastMutex::ScopedLock lock(_mutex);
			return _failed;
		}

		void send(const Poco::JSON::Object::Ptr& pMessage)
			/// Sends a message as an event, from any thread. Never throws:
			/// once the client has gone away, messages are dropped.
		{
			if (pMessage.isNull()) return;
			write("event: message\ndata: " + serialize(pMessage) + "\n\n");
		}

		void comment()
			/// Sends a comment line, which a client passes over.
		{
			write(":\n\n");
		}

	private:
		void write(const std::string& text)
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

		void open()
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

		void fail(const std::string& what)
		{
			_failed = true;
			Poco::Logger& logger = Poco::Logger::get(_loggerName);
			if (logger.debug())
			{
				logger.debug("Cannot send an event of an MCP response stream: %s", what);
			}
		}

		const Poco::Net::HTTPServerRequest& _request;
		Poco::Net::HTTPServerResponse& _response;
		std::string _loggerName;
		mutable Poco::FastMutex _mutex;
		std::ostream* _pStream = nullptr;
		bool _failed = false;
	};


	bool isDecimal(const std::string& text)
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


	bool sameParam(const Tool::HeaderAnnotation& annotation, const Poco::Dynamic::Var& value, const std::string& rendered, const std::string& received)
		/// Returns true if a header received carries the value of the
		/// parameter: an integer as the same number, 42.0 as well as 42, any
		/// other value as the same text.
	{
		if (annotation.type == "integer" && !value.isBoolean() && !value.isString() && value.isNumeric() && isDecimal(received))
		{
			double number = 0;
			return Poco::NumberParser::tryParseFloat(received, number) && number == value.convert<double>();
		}
		return received == rendered;
	}


	bool hasEnvelope(const Poco::JSON::Object::Ptr& pMessage)
		/// Returns true if the request carries the _meta object every request
		/// of the protocol needs, with a revision and the client capabilities.
	{
		if (!pMessage->isObject("params")) return false;
		const Poco::JSON::Object::Ptr pParams = pMessage->getObject("params");
		if (!pParams->isObject("_meta")) return false;
		const Poco::JSON::Object::Ptr pMeta = pParams->getObject("_meta");
		return pMeta->get(META_PROTOCOL_VERSION).isString() && pMeta->isObject(META_CLIENT_CAPABILITIES);
	}


	Poco::Net::HTTPResponse::HTTPStatus statusOf(const Poco::JSON::Object::Ptr& pReply, const Poco::JSON::Object::Ptr& pMessage)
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


	std::string nameMismatch(const Poco::Net::HTTPServerRequest& request, const std::string& method, const Poco::JSON::Object::Ptr& pParams)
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


	std::string paramMismatch(const Server& server, const Poco::Net::HTTPServerRequest& request, const Poco::JSON::Object::Ptr& pParams)
		/// Checks the Mcp-Param headers of a tool call against the arguments
		/// the input schema of the tool marks with x-mcp-header. A parameter
		/// without a value needs no header, and a header for it is checked
		/// for its characters only.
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
			std::string rendered;
			if (!renderParam(value, rendered)) continue;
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


	std::string headerMismatch(const Server& server, const Poco::Net::HTTPServerRequest& request, const Poco::JSON::Object::Ptr& pMessage)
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


struct ServerTransport::Listening
	/// What a subscription of a request that handle() serves needs: where
	/// its messages wait for the thread of the request to send them, and the
	/// subscription once it has begun. The messages of a subscription come
	/// from the threads that change what the server offers, which a client
	/// that is slow to read must not hold up: they leave a message here and
	/// go on.
{
	static constexpr std::size_t MAX_WAITING = 1024;
		/// The most messages that may wait. A client that falls further
		/// behind loses its subscription.

	void push(const Poco::JSON::Object::Ptr& pMessage)
	{
		{
			Poco::FastMutex::ScopedLock lock(mutex);
			if (waiting.size() >= MAX_WAITING)
			{
				overflowed = true;
			}
			else
			{
				waiting.push_back(pMessage);
			}
		}
		arrived.set();
	}

	[[nodiscard]] std::deque<Poco::JSON::Object::Ptr> take()
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		std::deque<Poco::JSON::Object::Ptr> taken;
		taken.swap(waiting);
		return taken;
	}

	[[nodiscard]] bool overflow() const
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		return overflowed;
	}

	mutable Poco::FastMutex mutex;
	std::deque<Poco::JSON::Object::Ptr> waiting;
	bool overflowed = false;
	Poco::Event arrived;
	Server::SubscriptionHandle subscription = 0;
};


ServerTransport::ServerTransport()
{
}


ServerTransport::ServerTransport(const Params& params):
	_params(params)
{
}


ServerTransport::~ServerTransport()
{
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
		if (request.hasContentLength() && request.getContentLength64() > static_cast<Poco::Int64>(_params.maxMessageSize))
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
			Poco::Logger& logger = Poco::Logger::get(_params.loggerName);
			if (logger.debug())
			{
				logger.debug("Cannot read the body of an MCP request: %s", exc.displayText());
			}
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
	response.setStatusAndReason(reply.status);
	for (const auto& header: reply.headers)
	{
		response.set(header.first, header.second);
	}
	if (reply.message.isNull())
	{
		response.setContentLength(0);
		response.send();
		return;
	}
	const std::string body = serialize(reply.message);
	response.setContentType("application/json");
	response.sendBuffer(body.data(), body.size());
}


void ServerTransport::handle(Server& server, Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const RequestContext& context) const
{
	// The notifications of a handler open an event stream, which then
	// carries the reply as well, for a client that takes one. So do the
	// messages of a subscription, which has no reply while it lasts.
	EventStream stream(request, response, _params.loggerName);
	Listening listening;
	RequestContext streaming(context);
	const bool streams = acceptsEventStream(request);
	if (streams)
	{
		streaming.subscriptions = true;
		if (!streaming.notify)
		{
			streaming.notify = [&stream](const Poco::JSON::Object::Ptr& pNotification) { stream.send(pNotification); };
		}
	}
	const Reply reply = answerRequest(server, request, streaming, streams ? &listening : nullptr);
	if (listening.subscription != 0)
	{
		// The subscription lasts until the client closes the stream, which
		// cancels the request, the host cancels it, the client falls too
		// far behind, or the server ends its subscriptions. This thread
		// sends what waits for the client; a comment line now and then shows
		// that the client is still there where its socket does not.
		const auto sendWaiting = [&listening, &stream]()
		{
			for (const Poco::JSON::Object::Ptr& pMessage: listening.take()) stream.send(pMessage);
		};
		try
		{
			const std::function<bool ()> gone = clientGone(request);
			Poco::Timestamp lastComment;
			sendWaiting();
			while (server.subscribed(listening.subscription) && !listening.overflow() && !gone() && !context.isCancelled() && !stream.failed())
			{
				(void) listening.arrived.tryWait(SUBSCRIPTION_POLL_MILLISECONDS);
				sendWaiting();
				if (lastComment.isElapsed(_params.keepAlive.totalMicroseconds()))
				{
					stream.comment();
					lastComment.update();
				}
			}
		}
		catch (...)
		{
			// What the host gave the request has failed, e.g. its
			// cancellation callback: the subscription ends with the request.
			// The server sends to the messages that wait here, so the
			// subscription must not outlive this call whatever ends it.
			Poco::Logger::get(_params.loggerName).error("An MCP subscription ends with a failure of its request");
		}
		// Nothing arrives once the subscription has ended; what the server
		// sent last, the result of the request when it ends its
		// subscriptions, goes out as well.
		server.unsubscribe(listening.subscription);
		try
		{
			sendWaiting();
		}
		catch (...)
		{
			// The client gets no more of the stream.
		}
		return;
	}
	if (stream.opened())
	{
		stream.send(reply.message);
		return;
	}
	try
	{
		send(reply, response);
	}
	catch (const Poco::Exception& exc)
	{
		// The client has gone away; the connection ends with the request.
		Poco::Logger& logger = Poco::Logger::get(_params.loggerName);
		if (logger.debug())
		{
			logger.debug("Cannot send the reply to an MCP request: %s", exc.displayText());
		}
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
	else if (header(request, "Accept", value) && !acceptsJSON(value))
	{
		reply = refusal(Poco::Net::HTTPResponse::HTTP_NOT_ACCEPTABLE);
		reason = "the client does not accept JSON";
	}
	else return false;

	Poco::Logger& logger = Poco::Logger::get(_params.loggerName);
	if (logger.debug())
	{
		logger.debug("MCP request refused with %d: %s", static_cast<int>(reply.status), reason);
	}
	return true;
}


ServerTransport::Reply ServerTransport::answerMessage(Server& server, const Poco::Net::HTTPServerRequest& request, const std::string& body, const RequestContext& context, Listening* pListening) const
{
	Poco::JSON::Object::Ptr pMessage;
	try
	{
		pMessage = parseMessage(body);
	}
	catch (const MCPException& exc)
	{
		// Not JSON, or a batch or another value that is no message.
		const ErrorCode code = exc.code() == static_cast<int>(ErrorCode::PARSE_ERROR) ? ErrorCode::PARSE_ERROR : ErrorCode::INVALID_REQUEST;
		return errorReply(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST, Id(), code, exc.message());
	}

	const std::string mismatch = headerMismatch(server, request, pMessage);
	if (!mismatch.empty())
	{
		Poco::Logger& logger = Poco::Logger::get(_params.loggerName);
		if (logger.debug())
		{
			logger.debug("MCP request refused: %s", mismatch);
		}
		const Poco::Dynamic::Var id = pMessage->get("id");
		return errorReply(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST, isValidId(id) ? id : Id(), ErrorCode::HEADER_MISMATCH, "Header mismatch: " + mismatch);
	}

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
		reply.message = server.listen(pMessage, handled,
			[pListening](const Poco::JSON::Object::Ptr& pSubscriptionMessage) { pListening->push(pSubscriptionMessage); },
			pListening->subscription, _params.maxSubscriptions);
		// The subscription has begun: its stream is the answer.
		if (pListening->subscription != 0) return reply;
		if (!reply.message.isNull() && reply.message->isObject("error")
			&& reply.message->getObject("error")->get("code") == static_cast<int>(ErrorCode::INTERNAL_ERROR))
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
	Poco::Logger& logger = Poco::Logger::get(_params.loggerName);
	if (logger.debug())
	{
		logger.debug("MCP request refused with 413: the body is larger than %z bytes", _params.maxMessageSize);
	}
	return refusal(Poco::Net::HTTPResponse::HTTP_REQUEST_ENTITY_TOO_LARGE);
}


ServerTransport::Reply ServerTransport::decodedHeaders() const
{
	Poco::Logger& logger = Poco::Logger::get(_params.loggerName);
	if (logger.error())
	{
		logger.error("MCP request refused: the HTTP server decodes RFC 2047 encoded words in request headers, "
			"so the MCP headers cannot be checked as they were sent; turn it off with "
			"Poco::Net::HTTPServerParams::setAutoDecodeHeaders(false)");
	}
	return errorReply(Poco::Net::HTTPResponse::HTTP_INTERNAL_SERVER_ERROR, Id(), ErrorCode::INTERNAL_ERROR, "Internal error");
}


ServerTransport::Reply ServerTransport::failed(const std::string& what) const
{
	Poco::Logger& logger = Poco::Logger::get(_params.loggerName);
	if (logger.error())
	{
		logger.error("MCP request failed: %s", what);
	}
	return errorReply(Poco::Net::HTTPResponse::HTTP_INTERNAL_SERVER_ERROR, Id(), ErrorCode::INTERNAL_ERROR, "Internal error");
}


} // namespace Poco::AI::MCP::HTTP
