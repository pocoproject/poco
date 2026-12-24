//
// TestHTTPHost.h
//
// A minimal in-test Streamable HTTP host of MCP protocol revision 2026-07-28
// for a Poco::AI::MCP::Server, the server-side peer of the tests of the HTTP
// client (shared by the AIMCPHTTP and AI test suites). The transport of the
// library answers the requests; faults can be switched on to test the
// client's handling of them.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TestHTTPHost_INCLUDED
#define TestHTTPHost_INCLUDED


#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/HTTP/ServerTransport.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/NameValueCollection.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/NumberFormatter.h"
#include "Poco/StreamCopier.h"
#include "Poco/ThreadPool.h"
#include "Poco/Event.h"
#include "Poco/Exception.h"
#include "Poco/Mutex.h"
#include "Poco/SharedPtr.h"
#include <atomic>
#include <functional>
#include <ostream>
#include <string>
#include <vector>


class TestHTTPHost
	/// Serves a Poco::AI::MCP::Server over HTTP on an ephemeral 127.0.0.1 port.
{
public:
	enum class ReplyMode
	{
		REPLY_JSON,         /// One JSON object per request
		REPLY_EVENT_STREAM  /// An event stream per request
	};

	using enum ReplyMode;

	enum class Fault
	{
		FAULT_NONE,
		FAULT_CUT_STREAM,       /// An event stream that ends before the reply
		FAULT_HTML_502,         /// A 502 with an HTML page
		FAULT_OVERSIZED,        /// A reply with 64 KB of padding
		FAULT_SLOW,             /// The reply comes after 2 seconds
		FAULT_TRICKLE,          /// An event stream of comments, one every 50 ms, for 5 seconds
		FAULT_STALE_KEEP_ALIVE, /// Promises to keep the connection, and closes it
		FAULT_DROP_SECOND,      /// Reads the second request, and closes the connection without an answer
		FAULT_ACCEPTED,         /// Answers a request with 202 Accepted
		FAULT_OTHER_ID,         /// Answers with the reply to another id
		FAULT_ERROR_OTHER_ID,   /// Answers 400 with an error for another id
		FAULT_NOT_JSON,         /// Answers 200 with a body that is not JSON
		FAULT_STALL_BODY,       /// Sends the head and half of the body, then nothing
		FAULT_TRICKLE_BODY,     /// Sends the body one byte every 20 ms
		FAULT_TRICKLE_LINE,     /// Sends the event stream one byte every 20 ms
		FAULT_BOM,              /// Starts the event stream with a byte order mark
		FAULT_NO_BLANK_LINE,    /// Ends the event stream without the blank line after the reply
		FAULT_CUT_BODY,         /// Sends half of the body, and closes the connection
		FAULT_ONE_LINE,         /// Sends the reply as the one event of a stream, on one data line
		FAULT_STREAM_ENDS,      /// Sends the reply on an event stream, together with the end of the stream
		FAULT_STREAM_STAYS,     /// Sends the reply on an event stream, and keeps the stream open
		FAULT_STREAM_HALF_ENDS, /// Sends the reply on an event stream and half of the end of the stream, and keeps it open
		FAULT_TRICKLE_HEAD,     /// Sends the head of an answer one byte every 20 ms
		FAULT_STALL_HEAD,       /// Sends the beginning of a head after 1.6 seconds, then nothing
		FAULT_CONTINUE_FLOOD,   /// Sends a 100 Continue every 100 ms, and no answer
		FAULT_TRICKLE_CHUNK,    /// Sends the size line of the first chunk one byte every 20 ms
		FAULT_TRICKLE_STREAM,   /// Sends an event stream, and the size line of its second chunk one byte every 20 ms
		FAULT_TRICKLE_TRAILER,  /// Sends a chunked body, and its trailer one byte every 20 ms
		FAULT_TRICKLE_UNSIZED,  /// Sends a body that ends with the connection one byte every 20 ms
		FAULT_BROKEN_EVENT,     /// Sends an event stream with a message that cannot be parsed, and keeps it open
		FAULT_FORBIDDEN         /// Answers 403 with an error for the request, and no challenge
	};

	using enum Fault;

	using Interceptor = std::function<bool (Poco::Net::HTTPServerRequest&, Poco::Net::HTTPServerResponse&)>;
		/// Gets a request before its body is read. Returns true if it has
		/// answered the request.

	TestHTTPHost() = delete;

	explicit TestHTTPHost(Poco::AI::MCP::Server& server, ReplyMode replyMode = REPLY_JSON);

	TestHTTPHost(const TestHTTPHost&) = delete;
	TestHTTPHost(TestHTTPHost&&) = delete;
	TestHTTPHost& operator = (const TestHTTPHost&) = delete;
	TestHTTPHost& operator = (TestHTTPHost&&) = delete;

	~TestHTTPHost();

	void start(const Poco::Net::ServerSocket& socket = Poco::Net::ServerSocket(Poco::Net::SocketAddress("127.0.0.1", 0)));
		/// Starts the host, on a listening socket of its own if the caller
		/// brings none, e.g. one for TLS.

	void stop();
		/// Stops the server and waits for its threads, so that none outlives
		/// the host and the server it serves.

	void setFault(Fault fault);
		/// Sets the fault; call before start().

	void setInterceptor(const Interceptor& interceptor);
		/// Sets a function that gets each request before the host does; call
		/// before start().

	[[nodiscard]] Poco::UInt16 port() const;

	[[nodiscard]] std::string url() const;

	[[nodiscard]] int connections() const;
		/// The number of connections the host has served.

	[[nodiscard]] int requests() const;
		/// The number of requests the host has read.

	void addListedTool(const std::string& entry);
		/// Lists the tools/list entry, JSON text, after the tools of the
		/// server, e.g. one the server would not take; call before start().

	[[nodiscard]] std::vector<std::string> bodies() const;
		/// The bodies of the requests the host has read, in order.

	[[nodiscard]] std::vector<std::string> replies() const;
		/// The serialized replies to requests, in order.

	[[nodiscard]] Poco::Net::NameValueCollection lastHeaders() const;
		/// The headers of the last request.

private:
	static constexpr long STALL_MILLISECONDS = 10000;
		/// How long a stalled answer keeps its connection at most.
	static constexpr long TRICKLE_MILLISECONDS = 20;
		/// The time between two bytes of an answer that trickles.

	struct State
	{
		State() = delete;
		State(Poco::AI::MCP::Server& mcpServer, ReplyMode mode);

		Poco::AI::MCP::Server& server;
		Poco::AI::MCP::HTTP::ServerTransport transport;
		ReplyMode replyMode;
		Fault fault = FAULT_NONE;
		Interceptor interceptor;
		std::atomic<int> requests{0};
		mutable Poco::FastMutex mutex;
		Poco::Net::NameValueCollection lastHeaders;
		std::vector<std::string> listedTools;
		std::vector<std::string> bodies;
		std::vector<std::string> replies;
		Poco::Event stopping{Poco::Event::EVENT_MANUALRESET};
	};

	class Handler: public Poco::Net::HTTPRequestHandler
	{
	public:
		Handler() = delete;
		explicit Handler(State& state);

		void handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response) override;

	private:
		static void sendText(Poco::Net::HTTPServerResponse& response, Poco::Net::HTTPResponse::HTTPStatus status, const std::string& type, const std::string& text);

		static void sendJson(Poco::Net::HTTPServerResponse& response, Poco::Net::HTTPResponse::HTTPStatus status, const Poco::JSON::Object::Ptr& pBody);

		static void sendEventStream(Poco::Net::HTTPServerResponse& response, const Poco::JSON::Object::Ptr& pReply);
			/// Sends the reply the way a streaming server may: a comment, a
			/// notification, a response to some other request, an event of
			/// another type, and then the reply itself with its JSON spread
			/// over two data lines, the first ended by a CR alone.

		static void cutStream(Poco::Net::HTTPServerResponse& response);
			/// An event stream that ends after a notification, without the reply.

		static void stallBody(Poco::Net::HTTPServerResponse& response, const std::string& text, Poco::Event& stopping);
			/// Promises the whole body and sends half of it.

		static void cutBody(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const std::string& text);
			/// Promises the whole body, sends half of it and closes the connection.

		static void trickleBody(Poco::Net::HTTPServerResponse& response, const std::string& type, const std::string& text, Poco::Event& stopping);
			/// Sends the body one byte every 20 ms.

		static void trickleHead(Poco::Net::HTTPServerRequest& request, Poco::Event& stopping);
			/// Sends the head of an answer, a status line and 40 header fields,
			/// one byte every 20 ms, which takes some 20 seconds.

		static void floodContinue(Poco::Net::HTTPServerRequest& request, Poco::Event& stopping);
			/// Sends a 100 Continue every 100 ms, for 20 seconds, and no answer.

		static void stallHead(Poco::Net::HTTPServerRequest& request, Poco::Event& stopping);
			/// Sends the beginning of a head after 1.6 seconds, and keeps the
			/// connection without the rest, for 10 seconds at most.

		static void sendEventChunk(Poco::Net::HTTPServerRequest& request, const std::string& message, const std::string& end);
			/// Sends an event stream with the message in one chunk, and what
			/// end holds after it, in one write. The server keeps the connection.

		static void trickleAfter(Poco::Net::HTTPServerRequest& request, const std::string& start, Poco::Event& stopping);
			/// Sends the status line of an answer and what start holds, and
			/// then the same letter every 20 ms, for 20 seconds.

		static void streamAndStay(Poco::Net::HTTPServerResponse& response, const std::string& events, Poco::Event& stopping);
			/// Sends the events of a stream and keeps it open, for 10 seconds
			/// at most.

		static void trickle(Poco::Net::HTTPServerResponse& response, Poco::Event& stopping);
			/// An event stream of keep-alive comments without any event.

		State& _state;
	};

	class Factory: public Poco::Net::HTTPRequestHandlerFactory
	{
	public:
		Factory() = delete;
		explicit Factory(State& state);

		[[nodiscard]] Poco::Net::HTTPRequestHandler* createRequestHandler(const Poco::Net::HTTPServerRequest&) override;

	private:
		State& _state;
	};

	State _state;
	Poco::UInt16 _port = 0;
	Poco::ThreadPool _threadPool;
		/// Its threads end with the host: OpenSSL frees what it keeps for a
		/// thread when the thread ends.
	Poco::SharedPtr<Poco::Net::HTTPServer> _pHttpServer;
};


//
// inlines
//
inline TestHTTPHost::TestHTTPHost(Poco::AI::MCP::Server& server, ReplyMode replyMode):
	_state(server, replyMode)
{
}


inline TestHTTPHost::~TestHTTPHost()
{
	stop();
}


inline void TestHTTPHost::start(const Poco::Net::ServerSocket& socket)
{
	if (_pHttpServer != nullptr) return;
	Poco::Net::HTTPServerParams::Ptr pParams = new Poco::Net::HTTPServerParams;
	pParams->setAutoDecodeHeaders(false);
	if (_state.fault == FAULT_STALE_KEEP_ALIVE) pParams->setKeepAlive(false);
	_port = socket.address().port();
	_pHttpServer = new Poco::Net::HTTPServer(new Factory(_state), _threadPool, socket, pParams);
	_pHttpServer->start();
}


inline void TestHTTPHost::stop()
{
	if (_pHttpServer != nullptr)
	{
		_state.stopping.set();
		_pHttpServer->stopAll(true);
		_threadPool.joinAll();
		_pHttpServer = nullptr;
	}
}


inline void TestHTTPHost::setFault(Fault fault)
{
	_state.fault = fault;
}


inline void TestHTTPHost::setInterceptor(const Interceptor& interceptor)
{
	_state.interceptor = interceptor;
}


inline Poco::UInt16 TestHTTPHost::port() const
{
	return _port;
}


inline std::string TestHTTPHost::url() const
{
	return "http://127.0.0.1:" + std::to_string(_port) + "/mcp";
}


inline int TestHTTPHost::connections() const
{
	return static_cast<int>(_pHttpServer->totalConnections());
}


inline int TestHTTPHost::requests() const
{
	return _state.requests.load();
}


inline void TestHTTPHost::addListedTool(const std::string& entry)
{
	Poco::FastMutex::ScopedLock lock(_state.mutex);
	_state.listedTools.push_back(entry);
}


inline std::vector<std::string> TestHTTPHost::bodies() const
{
	Poco::FastMutex::ScopedLock lock(_state.mutex);
	return _state.bodies;
}


inline std::vector<std::string> TestHTTPHost::replies() const
{
	Poco::FastMutex::ScopedLock lock(_state.mutex);
	return _state.replies;
}


inline Poco::Net::NameValueCollection TestHTTPHost::lastHeaders() const
{
	Poco::FastMutex::ScopedLock lock(_state.mutex);
	return _state.lastHeaders;
}


inline TestHTTPHost::State::State(Poco::AI::MCP::Server& mcpServer, ReplyMode mode):
	server(mcpServer),
	replyMode(mode)
{
}


inline TestHTTPHost::Handler::Handler(State& state):
	_state(state)
{
}


inline void TestHTTPHost::Handler::handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
{
	++_state.requests;
	{
		Poco::FastMutex::ScopedLock lock(_state.mutex);
		_state.lastHeaders.clear();
		for (const auto& header: request) _state.lastHeaders.add(header.first, header.second);
	}
	if (_state.interceptor && _state.interceptor(request, response)) return;

	std::string body;
	Poco::StreamCopier::copyToString(request.stream(), body);
	{
		Poco::FastMutex::ScopedLock lock(_state.mutex);
		_state.bodies.push_back(body);
	}

	if (_state.fault == FAULT_DROP_SECOND && _state.requests.load() == 2)
	{
		Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
		socket.close();
		return;
	}
	switch (_state.fault)
	{
	case FAULT_HTML_502:
		sendText(response, Poco::Net::HTTPResponse::HTTP_BAD_GATEWAY, "text/html", "<html><body><h1>502 Bad Gateway</h1></body></html>");
		return;
	case FAULT_SLOW:
		if (_state.stopping.tryWait(2000)) return;
		break;
	case FAULT_TRICKLE:
		trickle(response, _state.stopping);
		return;
	case FAULT_TRICKLE_HEAD:
		trickleHead(request, _state.stopping);
		return;
	case FAULT_STALL_HEAD:
		stallHead(request, _state.stopping);
		return;
	case FAULT_CONTINUE_FLOOD:
		floodContinue(request, _state.stopping);
		return;
	case FAULT_TRICKLE_CHUNK:
		trickleAfter(request, "Content-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n5;", _state.stopping);
		return;
	case FAULT_TRICKLE_STREAM:
		trickleAfter(request, "Content-Type: text/event-stream\r\nTransfer-Encoding: chunked\r\n\r\n3\r\n:\n\n\r\n5;", _state.stopping);
		return;
	case FAULT_TRICKLE_TRAILER:
		trickleAfter(request, "Content-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n2\r\n{}\r\n0\r\nX: ", _state.stopping);
		return;
	case FAULT_TRICKLE_UNSIZED:
		trickleAfter(request, "Content-Type: application/json\r\nConnection: close\r\n\r\n{", _state.stopping);
		return;
	case FAULT_BROKEN_EVENT:
		streamAndStay(response, "data: ping\n\ndata: {\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"value\":25000000000000000000}}\n\n", _state.stopping);
		return;
	case FAULT_STALE_KEEP_ALIVE:
		// The server parameters close every connection after its response.
		response.setKeepAlive(true);
		break;
	default:
		break;
	}

	Poco::AI::MCP::HTTP::ServerTransport::Reply reply = _state.transport.answer(_state.server, request, body);
	if (reply.message != nullptr && reply.message->isObject("result") && reply.message->getObject("result")->isArray("tools"))
	{
		// Each reply gets entries of its own.
		Poco::JSON::Array::Ptr pTools = reply.message->getObject("result")->getArray("tools");
		Poco::FastMutex::ScopedLock lock(_state.mutex);
		for (const std::string& entry: _state.listedTools)
		{
			Poco::JSON::Parser parser;
			pTools->add(parser.parse(entry));
		}
	}
	// The faults below change the reply to a request.
	if (reply.message == nullptr || !reply.message->has("id"))
	{
		_state.transport.send(reply, response);
		return;
	}
	switch (_state.fault)
	{
	case FAULT_ACCEPTED:
		response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_ACCEPTED);
		response.setContentLength(0);
		response.send();
		return;
	case FAULT_NOT_JSON:
		sendText(response, Poco::Net::HTTPResponse::HTTP_OK, "application/json", "Service temporarily moved: try again later");
		return;
	case FAULT_ERROR_OTHER_ID:
		sendJson(response, Poco::Net::HTTPResponse::HTTP_BAD_REQUEST,
			Poco::AI::MCP::Response::error(Poco::AI::MCP::Request::Id(std::string("someone-else")), Poco::AI::MCP::Response::ErrorCode::INVALID_PARAMS, "Not yours"));
		return;
	case FAULT_FORBIDDEN:
		sendJson(response, Poco::Net::HTTPResponse::HTTP_FORBIDDEN,
			Poco::AI::MCP::Response::error(reply.message->get("id"), Poco::AI::MCP::Response::ErrorCode::INVALID_REQUEST, "Not for this client"));
		return;
	case FAULT_OVERSIZED:
		if (reply.message->isObject("result"))
		{
			reply.message->getObject("result")->set("padding", std::string(65536, 'p'));
		}
		break;
	case FAULT_OTHER_ID:
		reply.message->set("id", std::string("someone-else"));
		break;
	case FAULT_CUT_STREAM:
		cutStream(response);
		return;
	default:
		break;
	}
	const std::string text = Poco::AI::MCP::serialize(reply.message);
	{
		Poco::FastMutex::ScopedLock lock(_state.mutex);
		_state.replies.push_back(text);
	}
	switch (_state.fault)
	{
	case FAULT_STALL_BODY:
		stallBody(response, text, _state.stopping);
		return;
	case FAULT_CUT_BODY:
		cutBody(request, response, text);
		return;
	case FAULT_TRICKLE_BODY:
		trickleBody(response, "application/json", text, _state.stopping);
		return;
	case FAULT_TRICKLE_LINE:
		trickleBody(response, "text/event-stream", "data: " + text + "\n\n", _state.stopping);
		return;
	case FAULT_BOM:
		sendText(response, Poco::Net::HTTPResponse::HTTP_OK, "text/event-stream", "\xEF\xBB\xBF" "data: " + text + "\n\n");
		return;
	case FAULT_NO_BLANK_LINE:
		sendText(response, Poco::Net::HTTPResponse::HTTP_OK, "text/event-stream", ": a notification first\n\ndata: " + text + "\n");
		return;
	case FAULT_ONE_LINE:
		sendText(response, Poco::Net::HTTPResponse::HTTP_OK, "text/event-stream", "data: " + text + "\n\n");
		return;
	case FAULT_STREAM_ENDS:
		sendEventChunk(request, text, "0\r\n\r\n");
		return;
	case FAULT_STREAM_STAYS:
		sendEventChunk(request, text, "");
		(void) _state.stopping.tryWait(STALL_MILLISECONDS);
		return;
	case FAULT_STREAM_HALF_ENDS:
		sendEventChunk(request, text, "0\r\n");
		(void) _state.stopping.tryWait(STALL_MILLISECONDS);
		return;
	default:
		break;
	}
	if (_state.replyMode == REPLY_EVENT_STREAM && reply.status == Poco::Net::HTTPResponse::HTTP_OK)
	{
		sendEventStream(response, reply.message);
		return;
	}
	_state.transport.send(reply, response);
}


inline void TestHTTPHost::Handler::sendText(Poco::Net::HTTPServerResponse& response, Poco::Net::HTTPResponse::HTTPStatus status, const std::string& type, const std::string& text)
{
	response.setStatusAndReason(status);
	response.setContentType(type);
	response.setContentLength(static_cast<std::streamsize>(text.size()));
	response.send() << text;
}


inline void TestHTTPHost::Handler::sendJson(Poco::Net::HTTPServerResponse& response, Poco::Net::HTTPResponse::HTTPStatus status, const Poco::JSON::Object::Ptr& pBody)
{
	sendText(response, status, "application/json", Poco::AI::MCP::serialize(pBody));
}


inline void TestHTTPHost::Handler::sendEventStream(Poco::Net::HTTPServerResponse& response, const Poco::JSON::Object::Ptr& pReply)
{
	response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_OK);
	response.setContentType("text/event-stream");
	response.setChunkedTransferEncoding(true);
	std::ostream& out = response.send();

	out << ": stream open\r\n\r\n";
	out << "event: message\r\ndata: " << Poco::AI::MCP::serialize(Poco::AI::MCP::Request::makeNotification("notifications/progress")) << "\r\n\r\n";
	out << "data: " << Poco::AI::MCP::serialize(Poco::AI::MCP::Response::result(Poco::AI::MCP::Request::Id(-1), Poco::JSON::Object::Ptr(new Poco::JSON::Object))) << "\n\n";
	// An event of another type is not a message, even with the right id.
	Poco::JSON::Object::Ptr pDecoy = new Poco::JSON::Object;
	pDecoy->set("decoy", true);
	out << "event: other\ndata: " << Poco::AI::MCP::serialize(Poco::AI::MCP::Response::result(pReply->get("id"), pDecoy)) << "\n\n";

	// A serialized message has no newline of its own; the break is put
	// after the first comma, where JSON takes whitespace.
	const std::string text = Poco::AI::MCP::serialize(pReply);
	const std::size_t comma = text.find(',');
	out << "event: message\nid: 1\n";
	if (comma == std::string::npos)
	{
		out << "data: " << text << "\n\n";
	}
	else
	{
		out << "data: " << text.substr(0, comma + 1) << "\r";
		out << "data:" << text.substr(comma + 1) << "\r\n\r\n";
	}
	out.flush();
}


inline void TestHTTPHost::Handler::cutStream(Poco::Net::HTTPServerResponse& response)
{
	response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_OK);
	response.setContentType("text/event-stream");
	response.setChunkedTransferEncoding(true);
	std::ostream& out = response.send();
	out << "data: " << Poco::AI::MCP::serialize(Poco::AI::MCP::Request::makeNotification("notifications/progress")) << "\n\n";
	out.flush();
}


inline void TestHTTPHost::Handler::stallBody(Poco::Net::HTTPServerResponse& response, const std::string& text, Poco::Event& stopping)
{
	response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_OK);
	response.setContentType("application/json");
	response.setContentLength(static_cast<std::streamsize>(text.size()));
	std::ostream& out = response.send();
	out << text.substr(0, text.size() / 2);
	out.flush();
	(void) stopping.tryWait(STALL_MILLISECONDS);
}


inline void TestHTTPHost::Handler::cutBody(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const std::string& text)
{
	response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_OK);
	response.setContentType("application/json");
	response.setContentLength(static_cast<std::streamsize>(text.size()));
	std::ostream& out = response.send();
	out << text.substr(0, text.size() / 2);
	out.flush();
	Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
	socket.close();
}


inline void TestHTTPHost::Handler::trickleBody(Poco::Net::HTTPServerResponse& response, const std::string& type, const std::string& text, Poco::Event& stopping)
{
	response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_OK);
	response.setContentType(type);
	response.setContentLength(static_cast<std::streamsize>(text.size()));
	std::ostream& out = response.send();
	for (const char c: text)
	{
		out.put(c);
		out.flush();
		if (!out.good() || stopping.tryWait(TRICKLE_MILLISECONDS)) break;
	}
}


inline void TestHTTPHost::Handler::trickleHead(Poco::Net::HTTPServerRequest& request, Poco::Event& stopping)
{
	Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
	std::string head("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n");
	for (int i = 0; i < 40; ++i) head += "X-Field-" + std::to_string(i) + ": value\r\n";
	head += "Content-Length: 2\r\n\r\n{}";
	for (const char c: head)
	{
		if (stopping.tryWait(TRICKLE_MILLISECONDS)) return;
		try
		{
			if (socket.sendBytes(&c, 1) != 1) return;
		}
		catch (const Poco::Exception&)
		{
			return;
		}
	}
}


inline void TestHTTPHost::Handler::floodContinue(Poco::Net::HTTPServerRequest& request, Poco::Event& stopping)
{
	Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
	const std::string interim("HTTP/1.1 100 Continue\r\n\r\n");
	for (int i = 0; i < 200; ++i)
	{
		if (stopping.tryWait(100)) return;
		try
		{
			if (socket.sendBytes(interim.data(), static_cast<int>(interim.size())) != static_cast<int>(interim.size())) return;
		}
		catch (const Poco::Exception&)
		{
			return;
		}
	}
}


inline void TestHTTPHost::Handler::stallHead(Poco::Net::HTTPServerRequest& request, Poco::Event& stopping)
{
	constexpr long BEFORE_HEAD = 1600;
	Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
	if (stopping.tryWait(BEFORE_HEAD)) return;
	const std::string begin("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n");
	try
	{
		socket.sendBytes(begin.data(), static_cast<int>(begin.size()));
		(void) stopping.tryWait(STALL_MILLISECONDS);
	}
	catch (const Poco::Exception&)
	{
		// The client has ended the connection.
	}
}


inline void TestHTTPHost::Handler::sendEventChunk(Poco::Net::HTTPServerRequest& request, const std::string& message, const std::string& end)
{
	const std::string event = "data: " + message + "\n\n";
	const std::string text = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nTransfer-Encoding: chunked\r\n\r\n"
		+ Poco::NumberFormatter::formatHex(static_cast<Poco::UInt64>(event.size())) + "\r\n" + event + "\r\n" + end;
	static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket().sendBytes(text.data(), static_cast<int>(text.size()));
}


inline void TestHTTPHost::Handler::trickleAfter(Poco::Net::HTTPServerRequest& request, const std::string& start, Poco::Event& stopping)
{
	Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
	const std::string text = "HTTP/1.1 200 OK\r\n" + start;
	try
	{
		socket.sendBytes(text.data(), static_cast<int>(text.size()));
		constexpr char NEXT = 'x';
		for (int i = 0; i < 1000 && !stopping.tryWait(TRICKLE_MILLISECONDS); ++i)
		{
			socket.sendBytes(&NEXT, 1);
		}
	}
	catch (const Poco::Exception&)
	{
		// The client has ended the connection.
	}
}


inline void TestHTTPHost::Handler::streamAndStay(Poco::Net::HTTPServerResponse& response, const std::string& events, Poco::Event& stopping)
{
	response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_OK);
	response.setContentType("text/event-stream");
	response.setChunkedTransferEncoding(true);
	std::ostream& out = response.send();
	out << events;
	out.flush();
	(void) stopping.tryWait(STALL_MILLISECONDS);
}


inline void TestHTTPHost::Handler::trickle(Poco::Net::HTTPServerResponse& response, Poco::Event& stopping)
{
	response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_OK);
	response.setContentType("text/event-stream");
	response.setChunkedTransferEncoding(true);
	std::ostream& out = response.send();
	for (int i = 0; i < 100 && out.good(); ++i)
	{
		out << ":\r\n";
		out.flush();
		if (stopping.tryWait(50)) break;
	}
}


inline TestHTTPHost::Factory::Factory(State& state):
	_state(state)
{
}


inline Poco::Net::HTTPRequestHandler* TestHTTPHost::Factory::createRequestHandler(const Poco::Net::HTTPServerRequest&)
{
	return new Handler(_state);
}


#endif // TestHTTPHost_INCLUDED
