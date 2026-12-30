//
// ServerTransportTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ServerTransportTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Implementation.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/HTTP/ServerTransport.h"
#include "Poco/AI/MCP/HTTP/ServerRequestHandler.h"
#include "Poco/AI/MCP/HTTP/HTTPClient.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/MessageHeader.h"
#include "Poco/Net/NameValueCollection.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/SocketStream.h"
#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
#include "TestTLS.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/SecureServerSocket.h"
#include "Poco/Net/SecureStreamSocket.h"
#endif
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/StreamCopier.h"
#include "Poco/Event.h"
#include "Poco/Clock.h"
#include "Poco/Timestamp.h"
#include "Poco/Timespan.h"
#include "Poco/Thread.h"
#include "Poco/ThreadPool.h"
#include "Poco/Runnable.h"
#include "Poco/URI.h"
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include "Poco/Bugcheck.h"
#include "Poco/AutoPtr.h"
#include "Poco/Channel.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include "Poco/Mutex.h"
#include "Poco/NumberFormatter.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <istream>
#include <limits>
#include <memory>
#include <optional>
#include <ostream>
#include <sstream>
#include <streambuf>
#include <string>
#include <thread>
#include <utility>
#include <vector>


#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_ANDROID || POCO_OS == POCO_OS_MAC_OS_X || defined(POCO_OS_FAMILY_WINDOWS)
// Here the system tells the transport that a connection has ended, whatever
// waits in its socket and also over TLS.
#define TEST_CONNECTION_STATE
#endif


using Poco::AI::MCP::Server;
using Poco::AI::MCP::Tool;
using Poco::AI::MCP::ToolResult;
using Poco::AI::MCP::RequestContext;
using ErrorCode = Poco::AI::MCP::Response::ErrorCode;
using Id = Poco::AI::MCP::Request::Id;
using Poco::AI::MCP::HTTP::ServerTransport;
using Poco::AI::MCP::HTTP::ServerRequestHandlerFactory;
using Poco::AI::MCP::HTTP::HTTPClient;
using Poco::Net::HTTPRequest;
using Poco::Net::HTTPResponse;
using Poco::Net::NameValueCollection;
using Poco::JSON::Object;
using Poco::JSON::Array;
using namespace std::chrono_literals;


namespace
{
	constexpr long MAX_WAIT_MILLISECONDS = 10000;
		/// The most a test waits for what comes soon if all is well.
	constexpr Poco::Timespan::TimeDiff MAX_WAIT = MAX_WAIT_MILLISECONDS*Poco::Timespan::MILLISECONDS;
		/// The same in microseconds.
	constexpr long HALF_CLOSED_MILLISECONDS = 400;
		/// How long a test waits for what must not happen after its client
		/// has finished sending.
	constexpr long POLL_MILLISECONDS = 10;
		/// How often a handler looks whether its request is cancelled.


	class MessageCollector: public Poco::Channel
		/// Keeps the texts of the messages logged to it.
	{
	public:
		void log(const Poco::Message& msg) override;

		[[nodiscard]] std::vector<std::string> texts() const;

	private:
		mutable Poco::FastMutex _mutex;
		std::vector<std::string> _texts;
	};


	void MessageCollector::log(const Poco::Message& msg)
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		_texts.push_back(msg.getText());
	}


	std::vector<std::string> MessageCollector::texts() const
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		return _texts;
	}


	class ThrowingChannel: public Poco::Channel
		/// A channel that cannot write, as one on a full disk.
	{
	public:
		void log(const Poco::Message&) override;

		[[nodiscard]] int refused() const;
			/// Returns the number of messages it could not write.

	private:
		std::atomic<int> _refused{0};
	};


	void ThrowingChannel::log(const Poco::Message&)
	{
		++_refused;
		throw Poco::WriteFileException("the log cannot be written");
	}


	int ThrowingChannel::refused() const
	{
		return _refused;
	}


	class Release
		/// Sets an event on scope exit, so that a waiting handler ends also
		/// when an assertion fails.
	{
	public:
		Release() = delete;
		POCO_NODISCARD_CTOR explicit Release(Poco::Event& event);

		Release(const Release&) = delete;
		Release(Release&&) = delete;
		Release& operator = (const Release&) = delete;
		Release& operator = (Release&&) = delete;

		~Release();

	private:
		Poco::Event& _event;
	};


	Release::Release(Poco::Event& event):
		_event(event)
	{
	}


	Release::~Release()
	{
		try
		{
			_event.set();
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	class LogTo
		/// Gives a logger another channel and level, and restores both on
		/// scope exit.
	{
	public:
		LogTo() = delete;
		POCO_NODISCARD_CTOR LogTo(Poco::Logger& logger, const Poco::Channel::Ptr& pChannel, int level);

		LogTo(const LogTo&) = delete;
		LogTo(LogTo&&) = delete;
		LogTo& operator = (const LogTo&) = delete;
		LogTo& operator = (LogTo&&) = delete;

		~LogTo();

	private:
		Poco::Logger& _logger;
		const Poco::Channel::Ptr _pChannel;
		const int _level;
	};


	LogTo::LogTo(Poco::Logger& logger, const Poco::Channel::Ptr& pChannel, int level):
		_logger(logger),
		_pChannel(logger.getChannel()),
		_level(logger.getLevel())
	{
		_logger.setChannel(pChannel);
		_logger.setLevel(level);
	}


	LogTo::~LogTo()
	{
		_logger.setChannel(_pChannel);
		_logger.setLevel(_level);
	}


	class HostRequest: public Poco::Net::HTTPServerRequest
		/// A request a host builds for ServerTransport::answer(): a method and
		/// headers only, which may hold what Poco::Net::MessageHeader refuses.
	{
	public:
		HostRequest();

		[[nodiscard]] std::istream& stream() override;

		[[nodiscard]] const Poco::Net::SocketAddress& clientAddress() const override;

		[[nodiscard]] const Poco::Net::SocketAddress& serverAddress() const override;

		[[nodiscard]] const Poco::Net::HTTPServerParams& serverParams() const override;

		[[nodiscard]] Poco::Net::HTTPServerResponse& response() const override;

		[[nodiscard]] bool secure() const override;
	};


	HostRequest::HostRequest()
	{
		// The transport refuses a request whose headers were decoded.
		setAutoDecode(false);
	}


	std::istream& HostRequest::stream()
	{
		throw Poco::NotImplementedException("stream");
	}


	const Poco::Net::SocketAddress& HostRequest::clientAddress() const
	{
		throw Poco::NotImplementedException("clientAddress");
	}


	const Poco::Net::SocketAddress& HostRequest::serverAddress() const
	{
		throw Poco::NotImplementedException("serverAddress");
	}


	const Poco::Net::HTTPServerParams& HostRequest::serverParams() const
	{
		throw Poco::NotImplementedException("serverParams");
	}


	Poco::Net::HTTPServerResponse& HostRequest::response() const
	{
		throw Poco::NotImplementedException("response");
	}


	bool HostRequest::secure() const
	{
		throw Poco::NotImplementedException("secure");
	}


	[[nodiscard]] Object::Ptr parse(const std::string& json)
	{
		Poco::JSON::Parser parser;
		return parser.parse(json).extract<Object::Ptr>();
	}


	[[nodiscard]] ToolResult echo(const Object::Ptr& pArgs)
	{
		ToolResult result;
		result.addText(pArgs->optValue<std::string>("message", ""));
		return result;
	}


	void buildServer(Server& server)
	{
		Poco::AI::MCP::Implementation info;
		info.name = "transport-server";
		info.version = "1.0.0";
		server.setServerInfo(info);
		server.registerTool("echo", "Echo back the message.", nullptr, echo);
	}


	[[nodiscard]] Object::Ptr meta(const std::string& revision = Poco::AI::MCP::PROTOCOL_VERSION)
	{
		Object::Ptr pMeta = new Object;
		pMeta->set(Poco::AI::MCP::META_PROTOCOL_VERSION, revision);
		pMeta->set(Poco::AI::MCP::META_CLIENT_CAPABILITIES, Object::Ptr(new Object));
		return pMeta;
	}


	[[nodiscard]] std::string request(const Id& id, const std::string& method, const std::string& params = "{}")
		/// A request of this revision: the params with the _meta object.
	{
		Object::Ptr pParams = parse(params);
		pParams->set("_meta", meta());
		return Poco::AI::MCP::serialize(Poco::AI::MCP::Request::make(id, method, pParams));
	}


	[[nodiscard]] NameValueCollection headersOf(const std::string& method, const std::string& name = std::string())
		/// The headers a client of this revision sends with a request.
	{
		NameValueCollection headers;
		headers.set("Content-Type", "application/json");
		headers.set("Accept", "application/json, text/event-stream");
		headers.set("MCP-Protocol-Version", Poco::AI::MCP::PROTOCOL_VERSION);
		headers.set("Mcp-Method", method);
		if (!name.empty()) headers.set("Mcp-Name", name);
		return headers;
	}


	[[nodiscard]] std::string bytesOf(const std::string& body, const NameValueCollection& headers)
		/// A POST of the body to the endpoint as it goes over the wire.
	{
		std::ostringstream text;
		text << "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n";
		for (const auto& header: headers) text << header.first << ": " << header.second << "\r\n";
		text << "Content-Length: " << body.size() << "\r\n\r\n" << body;
		return text.str();
	}


	struct Answer
		/// The answer to a request, as it came.
	{
		int status = 0;
		NameValueCollection headers;
		std::string body;

		[[nodiscard]] Object::Ptr message() const;

		[[nodiscard]] int code() const;
			/// The code of the JSON-RPC error in the body, or 0.
	};


	Object::Ptr Answer::message() const
	{
		return parse(body);
	}


	int Answer::code() const
	{
		if (body.empty()) return 0;
		const Object::Ptr pMessage = message();
		return pMessage->isObject("error") ? pMessage->getObject("error")->getValue<int>("code") : 0;
	}


	class FunctionHandler: public Poco::Net::HTTPRequestHandler
	{
	public:
		using Function = std::function<void (Poco::Net::HTTPServerRequest&, Poco::Net::HTTPServerResponse&)>;

		FunctionHandler() = delete;
		explicit FunctionHandler(const Function& function);

		void handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response) override;

	private:
		Function _function;
	};


	FunctionHandler::FunctionHandler(const Function& function):
		_function(function)
	{
	}


	void FunctionHandler::handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		_function(request, response);
	}


	class FunctionFactory: public Poco::Net::HTTPRequestHandlerFactory
		/// Serves every request with a function: a host of its own.
	{
	public:
		FunctionFactory() = delete;
		explicit FunctionFactory(const FunctionHandler::Function& function);

		[[nodiscard]] Poco::Net::HTTPRequestHandler* createRequestHandler(const Poco::Net::HTTPServerRequest&) override;

	private:
		FunctionHandler::Function _function;
	};


	FunctionFactory::FunctionFactory(const FunctionHandler::Function& function):
		_function(function)
	{
	}


	Poco::Net::HTTPRequestHandler* FunctionFactory::createRequestHandler(const Poco::Net::HTTPServerRequest&)
	{
		return new FunctionHandler(_function);
	}


	class Endpoint
		/// An HTTP server on an ephemeral 127.0.0.1 port: by default the
		/// request handler factory of the library, serving /mcp.
	{
	public:
		Endpoint() = delete;

		explicit Endpoint(Server& server, const ServerTransport::Params& params = ServerTransport::Params(), bool autoDecodeHeaders = false);

		Endpoint(Server& server, const Poco::Timespan& timeout);
			/// An endpoint whose HTTP server waits for a read at most timeout.

		explicit Endpoint(const FunctionHandler::Function& function, bool autoDecodeHeaders = false);

#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
		Endpoint(Server& server, const Poco::Net::ServerSocket& socket, const ServerTransport::Params& params = ServerTransport::Params());
			/// An endpoint on a listening socket of the caller, e.g. one for TLS.

		Endpoint(const FunctionHandler::Function& function, const Poco::Net::ServerSocket& socket);
#endif

		Endpoint(const Endpoint&) = delete;
		Endpoint(Endpoint&&) = delete;
		Endpoint& operator = (const Endpoint&) = delete;
		Endpoint& operator = (Endpoint&&) = delete;

		~Endpoint();

		[[nodiscard]] std::string url() const;

		[[nodiscard]] Answer send(const std::string& method, const NameValueCollection& headers, const std::string& body, const std::string& path = "/mcp", bool chunked = false) const;

		[[nodiscard]] Answer post(const std::string& body, const NameValueCollection& headers) const;

		[[nodiscard]] Answer postBytes(const std::string& body, const NameValueCollection& headers) const;
			/// Posts the request as it is written here, without the checks of
			/// Poco::Net::MessageHeader, e.g. with a character it refuses to write.

		[[nodiscard]] Answer exchange(const std::string& bytes) const;
			/// Sends the bytes of a request at once, and returns the answer up
			/// to the end of the connection. For a request that the server does
			/// not read to its end: what comes after the server has closed the
			/// connection resets it, and on Windows the client then loses the
			/// answer.

	private:
		void start(const Poco::Net::HTTPRequestHandlerFactory::Ptr& pFactory, bool autoDecodeHeaders = false, const Poco::Timespan& timeout = Poco::Timespan(),
			const Poco::Net::ServerSocket& socket = Poco::Net::ServerSocket(Poco::Net::SocketAddress("127.0.0.1", 0)));

		Poco::UInt16 _port = 0;
		Poco::ThreadPool _pool;
		std::unique_ptr<Poco::Net::HTTPServer> _pServer;
	};


	Endpoint::Endpoint(Server& server, const ServerTransport::Params& params, bool autoDecodeHeaders)
	{
		start(new ServerRequestHandlerFactory(server, "/mcp", params), autoDecodeHeaders);
	}


	Endpoint::Endpoint(Server& server, const Poco::Timespan& timeout)
	{
		start(new ServerRequestHandlerFactory(server, "/mcp", ServerTransport::Params()), false, timeout);
	}


	Endpoint::Endpoint(const FunctionHandler::Function& function, bool autoDecodeHeaders)
	{
		start(new FunctionFactory(function), autoDecodeHeaders);
	}


#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	Endpoint::Endpoint(Server& server, const Poco::Net::ServerSocket& socket, const ServerTransport::Params& params)
	{
		start(new ServerRequestHandlerFactory(server, "/mcp", params), false, Poco::Timespan(), socket);
	}


	Endpoint::Endpoint(const FunctionHandler::Function& function, const Poco::Net::ServerSocket& socket)
	{
		start(new FunctionFactory(function), false, Poco::Timespan(), socket);
	}
#endif


	Endpoint::~Endpoint()
	{
		// The handlers use what the test owns: none may outlive it.
		_pServer->stopAll(true);
		_pool.joinAll();
	}


	std::string Endpoint::url() const
	{
		return "http://127.0.0.1:" + std::to_string(_port) + "/mcp";
	}


	Answer Endpoint::send(const std::string& method, const NameValueCollection& headers, const std::string& body, const std::string& path, bool chunked) const
	{
		Poco::Net::HTTPClientSession session("127.0.0.1", _port);
		session.setTimeout(MAX_WAIT);
		HTTPRequest httpRequest(method, path, Poco::Net::HTTPMessage::HTTP_1_1);
		for (const auto& header: headers) httpRequest.add(header.first, header.second);
		if (chunked) httpRequest.setChunkedTransferEncoding(true);
		else httpRequest.setContentLength(static_cast<std::streamsize>(body.size()));
		std::ostream& out = session.sendRequest(httpRequest);
		out << body;
		out.flush();
		HTTPResponse response;
		std::istream& in = session.receiveResponse(response);
		Answer answer;
		answer.status = static_cast<int>(response.getStatus());
		for (const auto& header: response) answer.headers.add(header.first, header.second);
		Poco::StreamCopier::copyToString(in, answer.body);
		return answer;
	}


	Answer Endpoint::post(const std::string& body, const NameValueCollection& headers) const
	{
		return send(HTTPRequest::HTTP_POST, headers, body);
	}


	Answer Endpoint::postBytes(const std::string& body, const NameValueCollection& headers) const
	{
		std::ostringstream text;
		text << "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nConnection: close\r\n";
		for (const auto& header: headers) text << header.first << ": " << header.second << "\r\n";
		text << "Content-Length: " << body.size() << "\r\n\r\n" << body;
		return exchange(text.str());
	}


	Answer Endpoint::exchange(const std::string& bytes) const
	{
		Poco::Net::StreamSocket socket(Poco::Net::SocketAddress("127.0.0.1", _port));
		socket.setReceiveTimeout(MAX_WAIT);
		socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
		Poco::Net::SocketStream stream(socket);
		HTTPResponse response;
		response.read(stream);
		Answer answer;
		answer.status = static_cast<int>(response.getStatus());
		for (const auto& header: response) answer.headers.add(header.first, header.second);
		Poco::StreamCopier::copyToString(stream, answer.body);
		return answer;
	}


	void Endpoint::start(const Poco::Net::HTTPRequestHandlerFactory::Ptr& pFactory, bool autoDecodeHeaders, const Poco::Timespan& timeout, const Poco::Net::ServerSocket& socket)
	{
		_port = socket.address().port();
		Poco::Net::HTTPServerParams::Ptr pParams = new Poco::Net::HTTPServerParams;
		pParams->setAutoDecodeHeaders(autoDecodeHeaders);
		if (timeout.totalMicroseconds() > 0) pParams->setTimeout(timeout);
		_pServer = std::make_unique<Poco::Net::HTTPServer>(pFactory, _pool, socket, pParams);
		_pServer->start();
	}


	[[nodiscard]] std::string firstText(const Object::Ptr& pReply)
	{
		return pReply->getObject("result")->getArray("content")->getObject(0)->getValue<std::string>("text");
	}


	[[nodiscard]] std::string errorText(const Object::Ptr& pReply)
		/// The text of the error that a reply carries.
	{
		return pReply->getObject("error")->getValue<std::string>("message");
	}


	void addWork(Server& server)
		/// Adds a tool that reports its progress twice, and then fails if it
		/// is told to.
	{
		Tool work;
		work.name = "work";
		work.handler = [](const Object::Ptr& pArgs, const RequestContext& context)
		{
			context.progress(1, 2, "half");
			context.progress(2, 2);
			if (pArgs->optValue<bool>("refuse", false))
			{
				throw Poco::AI::MCP::RequestRefusedException("Refused after all", static_cast<int>(ErrorCode::INVALID_PARAMS));
			}
			ToolResult result;
			result.addText("done");
			return result;
		};
		server.registerTool(work);
	}


	[[nodiscard]] std::string workRequest(const Id& id, const Poco::Dynamic::Var& progressToken, const std::string& params = "{\"name\":\"work\"}")
		/// A call of the work tool; with a progress token unless it is empty.
	{
		Object::Ptr pParams = parse(params);
		Object::Ptr pMeta = meta();
		if (!progressToken.isEmpty()) pMeta->set("progressToken", progressToken);
		pParams->set("_meta", pMeta);
		return Poco::AI::MCP::serialize(Poco::AI::MCP::Request::make(id, "tools/call", pParams));
	}


	[[nodiscard]] Object::Ptr withoutJSONForm()
		/// An object that cannot be written as JSON: its member has a type
		/// that is no JSON value.
	{
		Object::Ptr pObject = new Object;
		pObject->set("duration", Poco::Timespan(1, 0));
		return pObject;
	}


	void addUnwritable(Server& server)
		/// Adds a tool that reports its progress once and then returns a
		/// result that cannot be written as JSON.
	{
		Tool unwritable;
		unwritable.name = "unwritable";
		unwritable.handler = [](const Object::Ptr&, const RequestContext& context)
		{
			context.progress(1);
			ToolResult result;
			result.setStructuredContent(withoutJSONForm());
			return result;
		};
		server.registerTool(unwritable);
	}


	class Listener
		/// A client with a subscriptions/listen request that stays open,
		/// which reads the stream of the subscription line by line.
	{
	public:
		Listener() = delete;
		Listener(const Endpoint& endpoint, const Id& id, const std::string& filter);

		[[nodiscard]] const HTTPResponse& response() const;

		[[nodiscard]] std::string line();
			/// The next line of the stream that is not empty; an empty
			/// string at the end of the stream.

		[[nodiscard]] Object::Ptr message();
			/// The message of the next event; null at the end of the stream.

		void close();
			/// Closes the connection, which cancels the request.

	private:
		Poco::Net::HTTPClientSession _session;
		HTTPResponse _response;
		std::istream* _pIn = nullptr;
	};


	Listener::Listener(const Endpoint& endpoint, const Id& id, const std::string& filter):
		_session("127.0.0.1", Poco::URI(endpoint.url()).getPort())
	{
		_session.setTimeout(MAX_WAIT);
		const std::string body = request(id, "subscriptions/listen", "{\"notifications\":" + filter + "}");
		HTTPRequest httpRequest(HTTPRequest::HTTP_POST, "/mcp", Poco::Net::HTTPMessage::HTTP_1_1);
		for (const auto& header: headersOf("subscriptions/listen")) httpRequest.add(header.first, header.second);
		httpRequest.setContentLength(static_cast<std::streamsize>(body.size()));
		_session.sendRequest(httpRequest) << body << std::flush;
		_pIn = &_session.receiveResponse(_response);
	}


	const HTTPResponse& Listener::response() const
	{
		return _response;
	}


	std::string Listener::line()
	{
		std::string text;
		while (std::getline(*_pIn, text))
		{
			if (!text.empty()) return text;
		}
		return std::string();
	}


	Object::Ptr Listener::message()
	{
		for (;;)
		{
			const std::string text = line();
			if (text.empty()) return Object::Ptr();
			const std::string prefix("data: ");
			if (text.starts_with(prefix)) return parse(text.substr(prefix.size()));
		}
	}


	void Listener::close()
	{
		_session.reset();
	}


	[[nodiscard]] bool waitForSubscriptions(const Server& server, std::size_t count)
		/// Returns true once the server has that many subscriptions; false
		/// after ten seconds without.
	{
		const Poco::Timestamp start;
		while (server.subscriptionCount() != count)
		{
			if (start.isElapsed(MAX_WAIT)) return false;
			Poco::Thread::yield();
		}
		return true;
	}


	[[nodiscard]] bool staysSubscribed(Server& server, Poco::Net::StreamSocket& socket)
		/// Returns true if the client of the only subscription, which has
		/// finished sending, still gets its messages, and frees its slot after
		/// it has closed the connection.
	{
		// The transport looks at the connection a few times.
		Poco::Thread::sleep(HALF_CLOSED_MILLISECONDS);
		if (server.subscriptionCount() != 1) return false;
		Tool late;
		late.name = "late";
		late.handler = [](const Object::Ptr&, const RequestContext&) { return ToolResult(); };
		server.registerTool(late);
		std::string text;
		char buffer[1024];
		while (text.find("notifications/tools/list_changed") == std::string::npos)
		{
			const int received = socket.receiveBytes(buffer, sizeof(buffer));
			if (received <= 0) return false;
			text.append(buffer, static_cast<std::string::size_type>(received));
		}
		socket.close();
		return waitForSubscriptions(server, 0);
	}


#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_ANDROID
	[[nodiscard]] int userTimeout(Poco::Net::HTTPServerRequest& request)
		/// Returns how many milliseconds the client of the request may leave
		/// data unacknowledged before the system closes the connection; zero
		/// for the default of the system.
	{
		int milliseconds = 0;
		dynamic_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket().getOption(IPPROTO_TCP, TCP_USER_TIMEOUT, milliseconds);
		return milliseconds;
	}
#endif


	[[nodiscard]] std::vector<Object::Ptr> eventsOf(const std::string& body)
		/// The messages of an event stream: of every event, the data of an
		/// event of the type message.
	{
		std::vector<Object::Ptr> messages;
		std::string::size_type pos = 0;
		while (pos < body.size())
		{
			std::string::size_type end = body.find("\n\n", pos);
			if (end == std::string::npos) end = body.size();
			const std::string event = body.substr(pos, end - pos);
			const std::string prefix("event: message\ndata: ");
			if (!event.starts_with(prefix) || event.find('\n', prefix.size()) != std::string::npos)
			{
				throw Poco::DataFormatException("Not a message event", event);
			}
			messages.push_back(parse(event.substr(prefix.size())));
			pos = end + 2;
		}
		return messages;
	}


#if POCO_OS == POCO_OS_MAC_OS_X || defined(POCO_OS_FAMILY_WINDOWS)
#if defined(POCO_OS_FAMILY_WINDOWS)
	constexpr int USER_TIMEOUT = TCP_MAXRT;
#else
	constexpr int USER_TIMEOUT = TCP_RXT_CONNDROPTIME;
#endif
		/// The option for the seconds after which the system closes the
		/// connection of a client that acknowledges nothing.


	[[nodiscard]] int userTimeoutSeconds(Poco::Net::HTTPServerRequest& request)
		/// Returns after how many seconds the system closes the connection of
		/// a client that acknowledges nothing; zero for its default.
	{
		int seconds = 0;
		dynamic_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket().getOption(IPPROTO_TCP, USER_TIMEOUT, seconds);
		return seconds;
	}
#endif


#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	[[nodiscard]] Poco::Net::SecureServerSocket secureListener()
		/// A listening socket for an endpoint over TLS.
	{
		return Poco::Net::SecureServerSocket(Poco::Net::SocketAddress("127.0.0.1", 0), 64, serverContext());
	}


	class SecureClient
		/// A TLS connection to an endpoint, with the TCP socket below it.
	{
	public:
		SecureClient() = delete;
		explicit SecureClient(const Endpoint& endpoint);

		void send(const std::string& bytes);

		[[nodiscard]] Poco::Net::SecureStreamSocket& socket();

		void finishSending();
			/// Shuts down the sending side of the TCP connection. The client
			/// can still read. The shutdown of the TLS socket would wait for
			/// the closing message of the server, and take no more data.

		void reset();
			/// Resets the TCP connection: the server gets no closing message
			/// and no end of the stream, but an error.

	private:
		Poco::Net::StreamSocket _tcp;
		Poco::Net::SecureStreamSocket _socket;
	};


	SecureClient::SecureClient(const Endpoint& endpoint):
		_tcp(Poco::Net::SocketAddress("127.0.0.1", Poco::URI(endpoint.url()).getPort())),
		_socket(Poco::Net::SecureStreamSocket::attach(_tcp, new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", Poco::Net::Context::VERIFY_NONE)))
	{
		_socket.setReceiveTimeout(MAX_WAIT);
	}


	void SecureClient::send(const std::string& bytes)
	{
		_socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
	}


	Poco::Net::SecureStreamSocket& SecureClient::socket()
	{
		return _socket;
	}


	void SecureClient::finishSending()
	{
		_tcp.shutdownSend();
	}


	void SecureClient::reset()
	{
		_tcp.setLinger(true, 0);
		_tcp.close();
	}


	class BreakableStreamBuf: public std::streambuf
		/// Passes what is written on to another buffer. Once it is broken,
		/// every write fails, and is counted.
	{
	public:
		BreakableStreamBuf() = default;

		void open(std::streambuf* pTarget);
		void breakOff();
		[[nodiscard]] int failures() const;

	protected:
		int_type overflow(int_type c) override;
		std::streamsize xsputn(const char* data, std::streamsize length) override;
		int sync() override;

	private:
		std::streambuf* _pTarget = nullptr;
		std::atomic<bool> _isBroken{false};
		std::atomic<int> _failures{0};
	};


	void BreakableStreamBuf::open(std::streambuf* pTarget)
	{
		_pTarget = pTarget;
	}


	void BreakableStreamBuf::breakOff()
	{
		_isBroken = true;
	}


	int BreakableStreamBuf::failures() const
	{
		return _failures;
	}


	BreakableStreamBuf::int_type BreakableStreamBuf::overflow(int_type c)
	{
		const char next = traits_type::to_char_type(c);
		return xsputn(&next, 1) == 1 ? traits_type::not_eof(c) : traits_type::eof();
	}


	std::streamsize BreakableStreamBuf::xsputn(const char* data, std::streamsize length)
	{
		if (!_isBroken) return _pTarget->sputn(data, length);
		++_failures;
		return 0;
	}


	int BreakableStreamBuf::sync()
	{
		return _isBroken ? -1 : _pTarget->pubsync();
	}


	class BreakableResponse: public Poco::Net::HTTPServerResponse
		/// The response of a request, sent through a buffer that the test
		/// breaks while the connection stays open.
	{
	public:
		BreakableResponse() = delete;
		BreakableResponse(Poco::Net::HTTPServerResponse& response, BreakableStreamBuf& buffer);

		void sendContinue() override;
		std::ostream& send() override;
		void sendFile(const std::string& path, const std::string& mediaType) override;
		void sendBuffer(const void* pBuffer, std::size_t length) override;
		void redirect(const std::string& uri, HTTPStatus status) override;
		void requireAuthentication(const std::string& realm) override;
		[[nodiscard]] bool sent() const override;

	private:
		Poco::Net::HTTPServerResponse& _response;
		BreakableStreamBuf& _buffer;
		std::ostream _stream;
	};


	BreakableResponse::BreakableResponse(Poco::Net::HTTPServerResponse& response, BreakableStreamBuf& buffer):
		_response(response),
		_buffer(buffer),
		_stream(&buffer)
	{
	}


	void BreakableResponse::sendContinue()
	{
		_response.sendContinue();
	}


	std::ostream& BreakableResponse::send()
	{
		static_cast<HTTPResponse&>(_response) = *this;
		_buffer.open(_response.send().rdbuf());
		return _stream;
	}


	void BreakableResponse::sendFile(const std::string& path, const std::string& mediaType)
	{
		_response.sendFile(path, mediaType);
	}


	void BreakableResponse::sendBuffer(const void* pBuffer, std::size_t length)
	{
		_response.sendBuffer(pBuffer, length);
	}


	void BreakableResponse::redirect(const std::string& uri, HTTPStatus status)
	{
		_response.redirect(uri, status);
	}


	void BreakableResponse::requireAuthentication(const std::string& realm)
	{
		_response.requireAuthentication(realm);
	}


	bool BreakableResponse::sent() const
	{
		return _response.sent();
	}
#endif


	class WaitingTool
		/// A tool of a server that runs until its request is cancelled, or
		/// until the test has waited long enough.
	{
	public:
		WaitingTool() = delete;
		explicit WaitingTool(Server& server);

		[[nodiscard]] bool started();
			/// Waits until the tool runs. Returns true if it does, and its
			/// request was not cancelled then.

		[[nodiscard]] bool goesOn(long milliseconds);
			/// Returns true if the tool does not end during that time.

		[[nodiscard]] bool cancelled();
			/// Waits until the tool has ended. Returns true if its request
			/// was cancelled.

	private:
		void run(const RequestContext& context);

		Poco::Event _started;
		Poco::Event _ended;
		std::atomic<bool> _cancelledBefore{false};
		std::atomic<bool> _cancelled{false};
	};


	WaitingTool::WaitingTool(Server& server)
	{
		Tool waiting;
		waiting.name = "wait";
		waiting.handler = [this](const Object::Ptr&, const RequestContext& context)
		{
			run(context);
			return ToolResult();
		};
		server.registerTool(waiting);
	}


	bool WaitingTool::started()
	{
		return _started.tryWait(MAX_WAIT_MILLISECONDS) && !_cancelledBefore;
	}


	bool WaitingTool::goesOn(long milliseconds)
	{
		return !_ended.tryWait(milliseconds);
	}


	bool WaitingTool::cancelled()
	{
		return _ended.tryWait(2*MAX_WAIT_MILLISECONDS) && _cancelled;
	}


	void WaitingTool::run(const RequestContext& context)
	{
		_cancelledBefore = context.isCancelled();
		_started.set();
		const Poco::Clock since;
		while (!context.isCancelled() && !since.isElapsed(MAX_WAIT))
		{
			Poco::Thread::sleep(POLL_MILLISECONDS);
		}
		_cancelled = context.isCancelled();
		_ended.set();
	}


	class Caller: public Poco::Runnable
		/// Lists the tools of a server, calls one of them several times and
		/// counts the calls that fail.
	{
	public:
		Caller() = delete;
		Caller(const std::string& url, int index, std::atomic<int>& failures);

		void run() override;

	private:
		std::string _url;
		int _index;
		std::atomic<int>& _failures;
	};


	Caller::Caller(const std::string& url, int index, std::atomic<int>& failures):
		_url(url),
		_index(index),
		_failures(failures)
	{
	}


	void Caller::run()
	{
		try
		{
			HTTPClient client{Poco::URI(_url)};
			static_cast<void>(client.listTools());
			for (int i = 0; i < 20; ++i)
			{
				const std::string message = std::to_string(_index) + "-" + std::to_string(i);
				Object::Ptr pArgs = new Object;
				pArgs->set("message", message);
				pArgs->set("region", "r" + std::to_string(_index));
				const ToolResult result = client.callTool("route", pArgs);
				if (result.content().getObject(0)->getValue<std::string>("text") != message) ++_failures;
			}
		}
		catch (const Poco::Exception&)
		{
			++_failures;
		}
	}
}


ServerTransportTest::ServerTransportTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


ServerTransportTest::~ServerTransportTest() = default;


void ServerTransportTest::testMethods()
{
	Server server;
	buildServer(server);
	Endpoint endpoint(server);

	// The transport is stateless: no stream to GET, no session to DELETE.
	for (const std::string& method: {HTTPRequest::HTTP_GET, HTTPRequest::HTTP_DELETE, HTTPRequest::HTTP_PUT, HTTPRequest::HTTP_OPTIONS})
	{
		const Answer answer = endpoint.send(method, NameValueCollection(), "");
		assertEqual(405, answer.status);
		assertEqual(std::string("POST"), answer.headers.get("Allow"));
		assertTrue(answer.body.empty());
	}
	assertEqual(200, endpoint.post(request(Id(1), "tools/list"), headersOf("tools/list")).status);
}


void ServerTransportTest::testOrigin()
{
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.allowedOrigins.push_back("http://localhost:3000");
	Endpoint endpoint(server, params);
	const std::string body = request(Id(1), "tools/list");
	NameValueCollection headers = headersOf("tools/list");

	// A client that is no browser sends no Origin.
	assertEqual(200, endpoint.post(body, headers).status);
	headers.set("Origin", "http://localhost:3000");
	assertEqual(200, endpoint.post(body, headers).status);
	headers.set("Origin", "HTTP://LOCALHOST:3000");
	assertEqual(200, endpoint.post(body, headers).status);

	const std::string refused[] = {"http://evil.example", "http://localhost:3001", "null"};
	for (const std::string& origin: refused)
	{
		headers.set("Origin", origin);
		const Answer answer = endpoint.post(body, headers);
		assertEqual(403, answer.status);
		assertTrue(answer.body.empty());
		assertEqual(std::string("close"), answer.headers.get("Connection"));
	}

	// "*" allows every origin; no allowed origin refuses every browser.
	ServerTransport::Params any;
	any.allowedOrigins.push_back("*");
	Endpoint anyEndpoint(server, any);
	headers.set("Origin", "http://evil.example");
	assertEqual(200, anyEndpoint.post(body, headers).status);
	Endpoint noneEndpoint(server);
	headers.set("Origin", "http://localhost:3000");
	assertEqual(403, noneEndpoint.post(body, headers).status);

	assertTrue(ServerTransport(params).allowsOrigin("http://localhost:3000"));
	assertTrue(!ServerTransport().allowsOrigin("http://localhost:3000"));
}


void ServerTransportTest::testContentType()
{
	Server server;
	buildServer(server);
	Endpoint endpoint(server);
	const std::string body = request(Id(1), "tools/list");
	NameValueCollection headers = headersOf("tools/list");

	headers.erase("Content-Type");
	assertEqual(415, endpoint.post(body, headers).status);
	const std::string refused[] = {"text/plain", "application/jsonp", "application/x-www-form-urlencoded"};
	for (const std::string& type: refused)
	{
		headers.set("Content-Type", type);
		assertEqual(415, endpoint.post(body, headers).status);
	}
	const std::string accepted[] = {"application/json; charset=utf-8", "Application/JSON"};
	for (const std::string& type: accepted)
	{
		headers.set("Content-Type", type);
		assertEqual(200, endpoint.post(body, headers).status);
	}
}


void ServerTransportTest::testAccept()
{
	Server server;
	buildServer(server);
	Endpoint endpoint(server);
	const std::string body = request(Id(1), "tools/list");
	NameValueCollection headers = headersOf("tools/list");

	const std::string refused[] = {"text/html", "text/event-stream", "application/json;q=0", "application/json;q=0.0, text/event-stream"};
	for (const std::string& accept: refused)
	{
		headers.set("Accept", accept);
		assertEqual(406, endpoint.post(body, headers).status);
	}
	const std::string accepted[] = {"*/*", "application/*", "text/event-stream, application/json", "application/json;q=0.5", "text/html;q=0.9, */*;q=0.1"};
	for (const std::string& accept: accepted)
	{
		headers.set("Accept", accept);
		assertEqual(200, endpoint.post(body, headers).status);
	}
	headers.erase("Accept");
	assertEqual(200, endpoint.post(body, headers).status);
}


void ServerTransportTest::testAcceptOnSeveralLines()
{
	// The Accept header is a list: its lines count as one, in any order.
	Server server;
	buildServer(server);
	addWork(server);
	Endpoint endpoint(server);
	const std::string body = workRequest(Id(1), std::string("token"));
	const std::pair<std::string, std::string> accepted[] = {{"application/json", "text/event-stream"}, {"text/event-stream", "application/json"}};
	for (const auto& lines: accepted)
	{
		NameValueCollection headers = headersOf("tools/call", "work");
		headers.set("Accept", lines.first);
		headers.add("Accept", lines.second);
		const Answer answer = endpoint.post(body, headers);
		assertEqual(200, answer.status);
		assertEqual(std::string("text/event-stream"), answer.headers.get("Content-Type"));
		assertEqual(static_cast<std::size_t>(3), eventsOf(answer.body).size());
	}

	NameValueCollection headers = headersOf("tools/call", "work");
	headers.set("Accept", "text/html");
	headers.add("Accept", "text/event-stream");
	assertEqual(406, endpoint.post(body, headers).status);
}


void ServerTransportTest::testBodyLimit()
{
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.maxMessageSize = 300;
	Endpoint endpoint(server, params);
	const NameValueCollection headers = headersOf("tools/list");

	// A body of exactly the limit passes; one byte more does not, whether
	// its length is announced or it comes in chunks.
	const std::string base = request(Id(1), "tools/list", "{\"padding\":\"\"}");
	assertTrue(base.size() < params.maxMessageSize);
	const std::string padding(params.maxMessageSize - base.size(), 'x');
	const std::string atLimit = request(Id(1), "tools/list", "{\"padding\":\"" + padding + "\"}");
	assertEqual(params.maxMessageSize, atLimit.size());
	assertEqual(200, endpoint.post(atLimit, headers).status);
	assertEqual(200, endpoint.send(HTTPRequest::HTTP_POST, headers, atLimit, "/mcp", true).status);

	const std::string overLimit = request(Id(1), "tools/list", "{\"padding\":\"" + padding + "x\"}");
	std::ostringstream head;
	head << "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n";
	for (const auto& header: headers) head << header.first << ": " << header.second << "\r\n";
	Answer answer = endpoint.exchange(head.str() + "Content-Length: " + std::to_string(overLimit.size()) + "\r\n\r\n" + overLimit);
	assertEqual(413, answer.status);
	assertTrue(answer.body.empty());
	assertEqual(std::string("close"), answer.headers.get("Connection"));
	const std::string size = Poco::NumberFormatter::formatHex(static_cast<Poco::UInt64>(overLimit.size()));
	answer = endpoint.exchange(head.str() + "Transfer-Encoding: chunked\r\n\r\n" + size + "\r\n" + overLimit + "\r\n0\r\n\r\n");
	assertEqual(413, answer.status);
	assertEqual(std::string("close"), answer.headers.get("Connection"));

	// By default a request may have 1 MiB, less than a message of the stdio
	// transport. A longer one is refused once its length is announced, before
	// its body, which this client therefore does not send.
	assertEqual(ServerTransport::DEFAULT_MAX_REQUEST_SIZE, ServerTransport::Params().maxMessageSize);
	assertTrue(ServerTransport::DEFAULT_MAX_REQUEST_SIZE < Poco::AI::MCP::DEFAULT_MAX_MESSAGE_SIZE);
	Endpoint defaults(server);
	Poco::Net::HTTPClientSession session("127.0.0.1", Poco::URI(defaults.url()).getPort());
	session.setTimeout(MAX_WAIT);
	HTTPRequest large(HTTPRequest::HTTP_POST, "/mcp", Poco::Net::HTTPMessage::HTTP_1_1);
	for (const auto& header: headers) large.set(header.first, header.second);
	large.setContentLength(static_cast<std::streamsize>(ServerTransport::DEFAULT_MAX_REQUEST_SIZE + 1));
	session.sendRequest(large);
	HTTPResponse response;
	session.receiveResponse(response);
	assertEqual(413, static_cast<int>(response.getStatus()));
}


void ServerTransportTest::testLargestBodyLimit()
{
	// The largest value the limit can have lets every body pass, whether its
	// length is announced or it comes in chunks.
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.maxMessageSize = std::numeric_limits<std::size_t>::max();
	Endpoint endpoint(server, params);
	const NameValueCollection headers = headersOf("tools/list");
	const std::string body = request(Id(1), "tools/list");
	assertEqual(200, endpoint.post(body, headers).status);
	assertEqual(200, endpoint.send(HTTPRequest::HTTP_POST, headers, body, "/mcp", true).status);
}


void ServerTransportTest::testValueLimit()
{
	Server server;
	buildServer(server);
	const NameValueCollection headers = headersOf("tools/list");
	const auto listOf = [](std::size_t zeros)
	{
		std::string list("{\"list\":[0");
		for (std::size_t i = 1; i < zeros; ++i) list += ",0";
		return request(Id(1), "tools/list", list + "]}");
	};

	// Such a request has nine values besides the zeros. One with exactly as
	// many as the limit passes; one with one more does not.
	ServerTransport::Params params;
	params.maxMessageValues = 30;
	Endpoint endpoint(server, params);
	assertEqual(200, endpoint.post(listOf(21), headers).status);
	const Answer answer = endpoint.post(listOf(22), headers);
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::PARSE_ERROR), answer.code());
	assertTrue(!answer.message()->has("id"));
	assertTrue(answer.body.find("Maximum number of values exceeded") != std::string::npos);

	// By default a request may have fewer values than a message of the stdio
	// transport, and fewer than its size allows.
	assertEqual(ServerTransport::DEFAULT_MAX_REQUEST_VALUES, ServerTransport::Params().maxMessageValues);
	assertTrue(ServerTransport::DEFAULT_MAX_REQUEST_VALUES < Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES);
	const std::string many = listOf(ServerTransport::DEFAULT_MAX_REQUEST_VALUES);
	assertTrue(many.size() < ServerTransport::DEFAULT_MAX_REQUEST_SIZE);
	Endpoint defaults(server);
	assertEqual(400, defaults.post(many, headers).status);
	params.maxMessageValues = 0;
	Endpoint unlimited(server, params);
	assertEqual(200, unlimited.post(many, headers).status);
}


void ServerTransportTest::testMalformedBodies()
{
	Server server;
	buildServer(server);
	Endpoint endpoint(server);
	const NameValueCollection headers = headersOf("tools/list");

	const std::string notJSON[] = {"", "not json", "{\"jsonrpc\":"};
	for (const std::string& body: notJSON)
	{
		const Answer answer = endpoint.post(body, headers);
		assertEqual(400, answer.status);
		assertEqual(static_cast<int>(ErrorCode::PARSE_ERROR), answer.code());
		assertTrue(!answer.message()->has("id"));
	}

	// One message per request: no batch, no value that is no message.
	const std::string notMessage[] = {"[" + request(Id(1), "tools/list") + "]", "42", "\"text\"", "null"};
	for (const std::string& body: notMessage)
	{
		const Answer answer = endpoint.post(body, headers);
		assertEqual(400, answer.status);
		assertEqual(static_cast<int>(ErrorCode::INVALID_REQUEST), answer.code());
	}

	// What is no request, the server refuses: an id that is null, no
	// jsonrpc member, a response.
	const std::string invalid[] = {
		"{\"jsonrpc\":\"2.0\",\"id\":null,\"method\":\"tools/list\"}",
		"{\"id\":1,\"method\":\"tools/list\"}",
		"{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{}}"
	};
	for (const std::string& body: invalid)
	{
		const Answer answer = endpoint.post(body, headers);
		assertEqual(400, answer.status);
		assertEqual(static_cast<int>(ErrorCode::INVALID_REQUEST), answer.code());
	}
}


void ServerTransportTest::testNotifications()
{
	Server server;
	buildServer(server);
	Endpoint endpoint(server);
	const std::string body = Poco::AI::MCP::serialize(Poco::AI::MCP::Request::makeNotification("notifications/cancelled", parse("{\"requestId\":1}")));

	NameValueCollection headers = headersOf("notifications/cancelled");
	Answer answer = endpoint.post(body, headers);
	assertEqual(202, answer.status);
	assertTrue(answer.body.empty());

	// The headers a notification carries match it too.
	headers.set("Mcp-Method", "tools/list");
	answer = endpoint.post(body, headers);
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());
	assertTrue(!answer.message()->has("id"));

	// A notification needs none of them.
	headers.erase("Mcp-Method");
	headers.erase("MCP-Protocol-Version");
	assertEqual(202, endpoint.post(body, headers).status);
}


void ServerTransportTest::testStandardHeaders()
{
	Server server;
	buildServer(server);
	Endpoint endpoint(server);
	const std::string body = request(Id(7), "tools/list");

	Answer answer = endpoint.post(body, headersOf("tools/list"));
	assertEqual(200, answer.status);
	assertEqual(std::string("application/json"), answer.headers.get("Content-Type"));
	assertTrue(answer.message()->isObject("result"));

	const auto refused = [&endpoint, &body](NameValueCollection headers)
	{
		const Answer reply = endpoint.post(body, headers);
		return reply.status == 400 && reply.code() == static_cast<int>(ErrorCode::HEADER_MISMATCH) && reply.message()->getValue<int>("id") == 7;
	};
	NameValueCollection headers = headersOf("tools/list");
	headers.erase("MCP-Protocol-Version");
	assertTrue(refused(headers));
	headers = headersOf("tools/list");
	headers.set("MCP-Protocol-Version", "2025-06-18");
	assertTrue(refused(headers));
	headers = headersOf("tools/list");
	headers.erase("Mcp-Method");
	assertTrue(refused(headers));
	headers = headersOf("tools/list");
	headers.set("Mcp-Method", "tools/call");
	assertTrue(refused(headers));

	// A string id comes back with the refusal.
	answer = endpoint.post(request(Id(std::string("abc")), "tools/list"), headersOf("tools/call"));
	assertEqual(400, answer.status);
	assertEqual(std::string("abc"), answer.message()->getValue<std::string>("id"));
}


void ServerTransportTest::testRepeatedHeaders()
{
	// An MCP header that comes more than once is refused, whatever its
	// values: an intermediary may take another of the fields than the server.
	Server server;
	buildServer(server);
	Endpoint endpoint(server);
	const auto refused = [&endpoint](const std::string& body, const NameValueCollection& headers)
	{
		const Answer reply = endpoint.post(body, headers);
		return reply.status == 400 && reply.code() == static_cast<int>(ErrorCode::HEADER_MISMATCH);
	};
	const std::string list = request(Id(7), "tools/list");
	NameValueCollection headers = headersOf("tools/list");
	headers.add("Mcp-Method", "tools/call");
	assertTrue(refused(list, headers));
	headers = headersOf("tools/list");
	headers.add("Mcp-Method", "tools/list");
	assertTrue(refused(list, headers));
	headers = headersOf("tools/list");
	headers.add("mcp-protocol-version", Poco::AI::MCP::PROTOCOL_VERSION);
	assertTrue(refused(list, headers));
	headers = headersOf("tools/list");
	headers.add("Mcp-Param-Region", "a");
	headers.add("MCP-PARAM-REGION", "b");
	assertTrue(refused(list, headers));
	const std::string call = request(Id(8), "tools/call", "{\"name\":\"echo\",\"arguments\":{\"message\":\"hi\"}}");
	headers = headersOf("tools/call", "echo");
	headers.add("Mcp-Name", "other");
	assertTrue(refused(call, headers));
	assertEqual(200, endpoint.post(call, headersOf("tools/call", "echo")).status);
}


void ServerTransportTest::testBodyBrokeOff()
{
	// A body that ends before its Content-Length is refused, even when what
	// came is a whole message.
	Server server;
	buildServer(server);
	Endpoint endpoint(server);
	const std::string body = request(Id(1), "tools/list");
	std::ostringstream text;
	text << "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n";
	for (const auto& header: headersOf("tools/list")) text << header.first << ": " << header.second << "\r\n";
	text << "Content-Length: " << body.size() + 50 << "\r\n\r\n" << body;
	const std::string bytes = text.str();
	Poco::Net::StreamSocket socket(Poco::Net::SocketAddress("127.0.0.1", Poco::URI(endpoint.url()).getPort()));
	socket.setReceiveTimeout(MAX_WAIT);
	socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
	socket.shutdownSend();
	Poco::Net::SocketStream stream(socket);
	Poco::Net::HTTPResponse response;
	response.read(stream);
	assertEqual(400, static_cast<int>(response.getStatus()));
}


void ServerTransportTest::testBodyCannotBeRead()
{
	// A body that does not come within the timeout of the HTTP server gets
	// 400, and the connection, whose request was not read whole, ends.
	Server server;
	buildServer(server);
	Endpoint endpoint(server, Poco::Timespan(0, 500000));
	const std::string body = request(Id(1), "tools/list");
	std::ostringstream text;
	text << "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n";
	for (const auto& header: headersOf("tools/list")) text << header.first << ": " << header.second << "\r\n";
	text << "Content-Length: " << body.size() + 50 << "\r\n\r\n" << body;
	const std::string bytes = text.str();
	Poco::Net::StreamSocket socket(Poco::Net::SocketAddress("127.0.0.1", Poco::URI(endpoint.url()).getPort()));
	socket.setReceiveTimeout(MAX_WAIT);
	socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
	// The rest of the body does not come, and the connection stays open.
	Poco::Net::SocketStream stream(socket);
	Poco::Net::HTTPResponse response;
	response.read(stream);
	assertEqual(400, static_cast<int>(response.getStatus()));
	assertEqual(std::string("close"), response.get("Connection", ""));
}


void ServerTransportTest::testClientGoneCancels()
{
	// A handler that runs long learns from isCancelled() that the client has
	// closed its connection.
	Server server;
	buildServer(server);
	Poco::Event started;
	Poco::Event cancelled;
	Poco::AI::MCP::Tool waiting;
	waiting.name = "wait";
	waiting.handler = [&started, &cancelled](const Object::Ptr&, const Poco::AI::MCP::RequestContext& context)
	{
		started.set();
		const Poco::Timestamp waitingSince;
		while (!context.isCancelled() && waitingSince.elapsed() < MAX_WAIT)
		{
			Poco::Thread::sleep(POLL_MILLISECONDS);
		}
		if (context.isCancelled()) cancelled.set();
		return Poco::AI::MCP::ToolResult();
	};
	server.registerTool(waiting);
	Endpoint endpoint(server);
	{
		const std::string body = request(Id(1), "tools/call", "{\"name\":\"wait\"}");
		std::ostringstream text;
		text << "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n";
		for (const auto& header: headersOf("tools/call", "wait")) text << header.first << ": " << header.second << "\r\n";
		text << "Content-Length: " << body.size() << "\r\n\r\n" << body;
		const std::string bytes = text.str();
		Poco::Net::StreamSocket socket(Poco::Net::SocketAddress("127.0.0.1", Poco::URI(endpoint.url()).getPort()));
		socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
		assertTrue(started.tryWait(MAX_WAIT_MILLISECONDS));
		socket.close();
	}
	assertTrue(cancelled.tryWait(MAX_WAIT_MILLISECONDS));
}


void ServerTransportTest::testStopCancels()
{
	// A handler that runs long learns from isCancelled() that the HTTP server
	// was stopped with stopAll(true), while its client still waits, also when
	// the client has sent another request behind the one that runs.
	const std::string bytes = bytesOf(request(Id(1), "tools/call", "{\"name\":\"wait\"}"), headersOf("tools/call", "wait"));
	for (const std::string& behind: {std::string(), bytes})
	{
		Server server;
		buildServer(server);
		const ServerTransport transport;
		Poco::Net::StreamSocket accepted;
		Poco::Event started;
		Poco::Event looked;
		std::atomic<bool> cancelledBefore{false};
		std::atomic<bool> cancelled{false};
		Tool waiting;
		waiting.name = "wait";
		waiting.handler = [&behind, &accepted, &started, &looked, &cancelledBefore, &cancelled](const Object::Ptr&, const RequestContext& context)
		{
			started.set();
			// The server has read the request, and reads no more while it runs:
			// what the client sends behind it waits in the socket.
			if (!behind.empty() && !accepted.poll(MAX_WAIT, Poco::Net::Socket::SELECT_READ)) return ToolResult();
			cancelledBefore = context.isCancelled();
			looked.set();
			const Poco::Clock since;
			while (!context.isCancelled() && !since.isElapsed(MAX_WAIT))
			{
				Poco::Thread::sleep(POLL_MILLISECONDS);
			}
			cancelled = context.isCancelled();
			return ToolResult();
		};
		server.registerTool(waiting);
		Poco::Net::StreamSocket socket;
		{
			// Its destructor stops the HTTP server and waits for the handler.
			const Endpoint endpoint([&server, &transport, &accepted](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
				{
					accepted = dynamic_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket();
					transport.handle(server, request, response);
				});
			socket.connect(Poco::Net::SocketAddress("127.0.0.1", Poco::URI(endpoint.url()).getPort()));
			socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
			assertTrue(started.tryWait(MAX_WAIT_MILLISECONDS));
			if (!behind.empty()) socket.sendBytes(behind.data(), static_cast<int>(behind.size()));
			assertTrue(looked.tryWait(MAX_WAIT_MILLISECONDS));
		}
		assertFalse(cancelledBefore);
		assertTrue(cancelled);
	}
}


void ServerTransportTest::testClientGoneBehindRequest()
{
	// A request that the client has sent behind the one that runs does not
	// hide that it has closed the connection.
#if defined(TEST_CONNECTION_STATE)
	const std::string bytes = bytesOf(request(Id(1), "tools/call", "{\"name\":\"wait\"}"), headersOf("tools/call", "wait"));
	Server server;
	buildServer(server);
	WaitingTool tool(server);
	const Endpoint endpoint(server);
	Poco::Net::StreamSocket socket(Poco::Net::SocketAddress("127.0.0.1", Poco::URI(endpoint.url()).getPort()));
	socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
	assertTrue(tool.started());
	socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
	socket.close();
	assertTrue(tool.cancelled());
#endif
}


void ServerTransportTest::testClientGoneCancelsOverTLS()
{
	// Over TLS, too, a handler that sends nothing learns that its client has
	// gone, whether the client closes the connection or resets it, and also
	// when it has sent another request behind the one that runs.
#if defined(TEST_CONNECTION_STATE) && defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	const std::string bytes = bytesOf(request(Id(1), "tools/call", "{\"name\":\"wait\"}"), headersOf("tools/call", "wait"));
	for (const bool isReset: {false, true})
	{
		for (const bool hasSentMore: {false, true})
		{
			Server server;
			buildServer(server);
			WaitingTool tool(server);
			const Endpoint endpoint(server, secureListener());
			SecureClient client(endpoint);
			client.send(bytes);
			assertTrue(tool.started());
			if (hasSentMore) client.send(bytes);
			if (isReset) client.reset();
			else client.socket().close();
			assertTrue(tool.cancelled());
		}
	}
#endif
}


void ServerTransportTest::testStopCancelsOverTLS()
{
	// Over TLS, too, a handler that sends nothing learns that the HTTP server
	// was stopped with stopAll(true), also when its client neither reads nor
	// closes the connection.
#if defined(TEST_CONNECTION_STATE) && defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	const std::string bytes = bytesOf(request(Id(1), "tools/call", "{\"name\":\"wait\"}"), headersOf("tools/call", "wait"));
	Server server;
	buildServer(server);
	WaitingTool tool(server);
	std::optional<SecureClient> client;
	{
		// Its destructor stops the HTTP server and waits for the handler.
		const Endpoint endpoint(server, secureListener());
		client.emplace(endpoint);
		client->send(bytes);
		assertTrue(tool.started());
	}
	assertTrue(tool.cancelled());
#endif
}


void ServerTransportTest::testNameHeader()
{
	Server server;
	buildServer(server);
	Poco::AI::MCP::Resource resource;
	resource.uri = "mem://notes/today";
	resource.name = "today";
	server.registerResource(resource, [](const std::string& uri, const RequestContext&)
		{
			Poco::AI::MCP::ResourceContents contents;
			contents.uri = uri;
			contents.text = "notes";
			return contents;
		});
	Poco::AI::MCP::Prompt prompt;
	prompt.name = "greet";
	server.registerPrompt(prompt, [](const Object::Ptr&, const RequestContext&)
		{
			return Array::Ptr(new Array);
		});
	Endpoint endpoint(server);

	const std::string call = request(Id(1), "tools/call", "{\"name\":\"echo\",\"arguments\":{\"message\":\"hi\"}}");
	Answer answer = endpoint.post(call, headersOf("tools/call", "echo"));
	assertEqual(200, answer.status);
	assertEqual(std::string("hi"), firstText(answer.message()));
	// The base64 form of the name, ZWNobw== for "echo".
	assertEqual(200, endpoint.post(call, headersOf("tools/call", "=?base64?ZWNobw==?=")).status);

	const std::string wrong[] = {"", "other", "=?base64?ZWNobw?=", "=?base64?ZW Nobw==?=", "=?base64?/w==?="};
	for (const std::string& name: wrong)
	{
		NameValueCollection headers = headersOf("tools/call", name);
		if (name.empty()) headers.erase("Mcp-Name");
		answer = endpoint.post(call, headers);
		assertEqual(400, answer.status);
		assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());
	}

	const std::string read = request(Id(2), "resources/read", "{\"uri\":\"mem://notes/today\"}");
	assertEqual(200, endpoint.post(read, headersOf("resources/read", "mem://notes/today")).status);
	assertEqual(400, endpoint.post(read, headersOf("resources/read", "today")).status);
	const std::string get = request(Id(3), "prompts/get", "{\"name\":\"greet\"}");
	assertEqual(200, endpoint.post(get, headersOf("prompts/get", "greet")).status);
	assertEqual(400, endpoint.post(get, headersOf("prompts/get", "echo")).status);

	// A name that is no string needs no header: the server answers.
	answer = endpoint.post(request(Id(4), "tools/call", "{\"name\":42}"), headersOf("tools/call"));
	assertEqual(200, answer.status);
	assertEqual(static_cast<int>(ErrorCode::INVALID_PARAMS), answer.code());

	// A name that is not ASCII goes in the base64 form, not as raw UTF-8.
	answer = endpoint.post(request(Id(5), "tools/call", "{\"name\":\"\xC3\xA9" "cho\"}"), headersOf("tools/call", "\xC3\xA9" "cho"));
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());
}


void ServerTransportTest::testParamHeaders()
{
	Server server;
	buildServer(server);
	server.registerTool("route", "", parse(
		"{\"type\":\"object\",\"properties\":{"
		"\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"},"
		"\"count\":{\"type\":\"integer\",\"x-mcp-header\":\"Count\"},"
		"\"verbose\":{\"type\":\"boolean\",\"x-mcp-header\":\"Verbose\"},"
		"\"nested\":{\"type\":\"object\",\"properties\":{\"zone\":{\"type\":\"string\",\"x-mcp-header\":\"Zone\"}}}}}"), echo);
	Endpoint endpoint(server);

	const std::string call = request(Id(1), "tools/call", "{\"name\":\"route\",\"arguments\":{\"message\":\"ok\",\"region\":\"eu\",\"count\":42,\"verbose\":true,\"nested\":{\"zone\":\"b\"}}}");
	const auto withParams = []()
	{
		NameValueCollection headers = headersOf("tools/call", "route");
		headers.set("Mcp-Param-Region", "eu");
		headers.set("Mcp-Param-Count", "42");
		headers.set("Mcp-Param-Verbose", "true");
		headers.set("Mcp-Param-Zone", "b");
		return headers;
	};
	Answer answer = endpoint.post(call, withParams());
	assertEqual(200, answer.status);
	assertEqual(std::string("ok"), firstText(answer.message()));

	// An integer is compared as a number; the base64 form is decoded.
	const std::pair<std::string, std::string> accepted[] = {{"Mcp-Param-Count", "42.0"}, {"Mcp-Param-Count", "042"}, {"Mcp-Param-Region", "=?base64?ZXU=?="}};
	for (const auto& header: accepted)
	{
		NameValueCollection headers = withParams();
		headers.set(header.first, header.second);
		assertEqual(200, endpoint.post(call, headers).status);
	}
	const std::pair<std::string, std::string> refused[] = {
		{"Mcp-Param-Region", ""}, {"Mcp-Param-Zone", ""}, {"Mcp-Param-Region", "us"}, {"Mcp-Param-Count", "43"},
		{"Mcp-Param-Count", "4.2e1"}, {"Mcp-Param-Verbose", "TRUE"}, {"Mcp-Param-Region", "=?base64?ZXU?="}
	};
	for (const auto& header: refused)
	{
		NameValueCollection headers = withParams();
		if (header.second.empty()) headers.erase(header.first);
		else headers.set(header.first, header.second);
		answer = endpoint.post(call, headers);
		assertEqual(400, answer.status);
		assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());
	}

	// A parameter without a value, absent or null, has no header: a gateway
	// that reads the headers would see a value that the tool does not get.
	const std::string sparse = request(Id(2), "tools/call", "{\"name\":\"route\",\"arguments\":{\"message\":\"ok\",\"count\":null}}");
	const std::string bare = request(Id(3), "tools/call", "{\"name\":\"route\"}");
	const std::pair<std::string, std::string> unmatched[] = {{"Mcp-Param-Region", "eu"}, {"Mcp-Param-Count", "42"}, {"Mcp-Param-Count", "null"}, {"Mcp-Param-Zone", "b"}};
	for (const std::string& body: {sparse, bare})
	{
		assertEqual(200, endpoint.post(body, headersOf("tools/call", "route")).status);
		for (const auto& header: unmatched)
		{
			NameValueCollection headers = headersOf("tools/call", "route");
			headers.set(header.first, header.second);
			answer = endpoint.post(body, headers);
			assertEqual(400, answer.status);
			assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());
			assertEqual("Header mismatch: the " + header.first + " header has no argument to match", errorText(answer.message()));
		}
	}
	// A header that no parameter of the tool asks for is ignored.
	NameValueCollection headers = headersOf("tools/call", "route");
	headers.set("Mcp-Param-Tenant", "7");
	assertEqual(200, endpoint.post(sparse, headers).status);
	headers.set("Mcp-Param-Region", "e\xC3\xBC");
	answer = endpoint.post(sparse, headers);
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());

	// A control character is refused by the HTTP server, before the transport.
	headers.set("Mcp-Param-Region", "a\x01" "b");
	answer = endpoint.postBytes(sparse, headers);
	assertEqual(400, answer.status);
	assertEqual(std::string(), answer.body);

	// A plain value holds printable ASCII and tabs only.
	NameValueCollection tabbed = withParams();
	const std::string tabCall = request(Id(4), "tools/call", "{\"name\":\"route\",\"arguments\":{\"message\":\"ok\",\"region\":\"e\\tu\",\"count\":42,\"verbose\":true,\"nested\":{\"zone\":\"b\"}}}");
	tabbed.set("Mcp-Param-Region", "e\tu");
	assertEqual(200, endpoint.post(tabCall, tabbed).status);
	NameValueCollection raw = withParams();
	raw.set("Mcp-Param-Region", "e\xC3\xBC");
	answer = endpoint.post(request(Id(5), "tools/call", "{\"name\":\"route\",\"arguments\":{\"message\":\"ok\",\"region\":\"e\xC3\xBC\",\"count\":42,\"verbose\":true,\"nested\":{\"zone\":\"b\"}}}"), raw);
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());

	// A tool whose annotations are not valid is not taken.
	try
	{
		server.registerTool("invalid", "", parse("{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"number\",\"x-mcp-header\":\"N\"}}}"), echo);
		fail("a tool whose annotations are not valid must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
}


void ServerTransportTest::testParamWithoutHeaderForm()
{
	// No header can carry these values: the tool does not run, whether one is
	// sent or not. An argument without a value needs none.
	Server server;
	buildServer(server);
	std::atomic<int> calls{0};
	const auto count = [&calls](const Object::Ptr&)
	{
		++calls;
		return ToolResult();
	};
	server.registerTool("limit", "", parse("{\"type\":\"object\",\"properties\":{\"rows\":{\"type\":\"integer\",\"x-mcp-header\":\"Rows\"}}}"), count);
	Endpoint endpoint(server);

	const std::string values[] = {"1.5", "9007199254740992", "-9007199254740992", "18446744073709551615", "1e300", "[1]", "{\"a\":1}"};
	for (const std::string& value: values)
	{
		const std::string call = request(Id(1), "tools/call", "{\"name\":\"limit\",\"arguments\":{\"rows\":" + value + "}}");
		for (const std::string& sent: {std::string(), value, std::string("1")})
		{
			NameValueCollection headers = headersOf("tools/call", "limit");
			if (!sent.empty()) headers.set("Mcp-Param-Rows", sent);
			const Answer answer = endpoint.post(call, headers);
			assertEqual(400, answer.status);
			assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());
			assertEqual(1, answer.message()->getValue<int>("id"));
			assertEqual(0, calls.load());
		}
	}
	for (const std::string& arguments: {std::string("{\"rows\":null}"), std::string("{}")})
	{
		const std::string call = request(Id(1), "tools/call", "{\"name\":\"limit\",\"arguments\":" + arguments + "}");
		assertEqual(200, endpoint.post(call, headersOf("tools/call", "limit")).status);
	}
	assertEqual(2, calls.load());
}


void ServerTransportTest::testLongParamValues()
{
	Server server;
	buildServer(server);
	server.registerTool("search", "", parse("{\"type\":\"object\",\"properties\":{\"query\":{\"type\":\"string\",\"x-mcp-header\":\"Query\"}}}"), echo);
	Endpoint endpoint(server);
	const auto search = [&endpoint](const std::string& query, const std::string& header)
	{
		NameValueCollection headers = headersOf("tools/call", "search");
		if (!header.empty()) headers.set("Mcp-Param-Query", header);
		return endpoint.post(request(Id(1), "tools/call", "{\"name\":\"search\",\"arguments\":{\"query\":\"" + query + "\"}}"), headers);
	};

	// The longest value that the HTTP server reads needs its header.
	const std::size_t limit = static_cast<std::size_t>(Poco::Net::MessageHeader().getValueLengthLimit());
	const std::string longest(limit, 'q');
	assertEqual(200, search(longest, longest).status);
	Answer answer = search(longest, "");
	assertEqual(400, answer.status);
	assertEqual(std::string("Header mismatch: the request has no Mcp-Param-Query header"), errorText(answer.message()));

	// No header can carry a longer one, whole or cut.
	answer = search(longest + "q", "");
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());
	assertEqual(std::string("Header mismatch: the Mcp-Param-Query header cannot carry the argument"), errorText(answer.message()));
	answer = search(longest + "q", longest);
	assertEqual(400, answer.status);
	assertEqual(std::string("Header mismatch: the Mcp-Param-Query header does not match the argument"), errorText(answer.message()));
	answer = endpoint.exchange("POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\nMcp-Param-Query: " + longest + "q\r\n");
	assertEqual(400, answer.status);
	assertEqual(std::string(), answer.body);

	// A header that carries the value as it is counts, though the base64 form
	// of the value would be too long.
	const std::string half(limit/2 - 1, 'q');
	assertEqual(200, search(half + "\\t" + half, half + "\t" + half).status);
}


void ServerTransportTest::testEncodedWords()
{
	Server server;
	buildServer(server);
	server.registerTool("route", "", parse("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"}}}"), echo);
	Poco::AI::MCP::Resource resource;
	resource.uri = "db://t?filter=?x";
	resource.name = "filtered";
	server.registerResource(resource, [](const std::string& uri, const RequestContext&)
		{
			Poco::AI::MCP::ResourceContents contents;
			contents.uri = uri;
			contents.text = "rows";
			return contents;
		});
	Endpoint endpoint(server);

	// An RFC 2047 encoded word, or "=?" anywhere, is checked as it was sent:
	// =?UTF-8?B?ZWNobw==?= does not name "echo".
	const std::string call = request(Id(1), "tools/call", "{\"name\":\"echo\",\"arguments\":{\"message\":\"hi\"}}");
	for (const std::string& name: {std::string("=?UTF-8?B?ZWNobw==?="), std::string("ec=?ho")})
	{
		const Answer answer = endpoint.post(call, headersOf("tools/call", name));
		assertEqual(400, answer.status);
		assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());
	}
	NameValueCollection headers = headersOf("tools/call", "echo");
	headers.set("MCP-Protocol-Version", "2026-=?07-28");
	Answer answer = endpoint.post(call, headers);
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());

	const std::string route = request(Id(2), "tools/call", "{\"name\":\"route\",\"arguments\":{\"message\":\"ok\",\"region\":\"eu\"}}");
	headers = headersOf("tools/call", "route");
	headers.set("Mcp-Param-Region", "=?UTF-8?B?ZXU=?=");
	answer = endpoint.post(route, headers);
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());

	// A value with "=?" in it matches as it is, and in the base64 form.
	const std::string read = request(Id(3), "resources/read", "{\"uri\":\"db://t?filter=?x\"}");
	assertEqual(200, endpoint.post(read, headersOf("resources/read", "db://t?filter=?x")).status);
	assertEqual(200, endpoint.post(read, headersOf("resources/read", "=?base64?ZGI6Ly90P2ZpbHRlcj0/eA==?=")).status);

	// Without its "=?", a value that looks like the base64 form is plain text.
	const std::string lookalike = request(Id(4), "tools/call", "{\"name\":\"route\",\"arguments\":{\"message\":\"ok\",\"region\":\"base64?aGVsbG8=?=\"}}");
	headers = headersOf("tools/call", "route");
	headers.set("Mcp-Param-Region", "base64?aGVsbG8=?=");
	assertEqual(200, endpoint.post(lookalike, headers).status);
}


void ServerTransportTest::testDecodedHeadersRefused()
{
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.loggerName = "ServerTransportTest.DecodedHeaders";
	Poco::Logger& logger = Poco::Logger::get(params.loggerName);
	const Poco::Channel::Ptr pChannel = logger.getChannel();
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	logger.setChannel(pCollector);
	logger.setLevel(Poco::Message::PRIO_ERROR);

	// A server that decodes encoded words in its request headers gets 500
	// for every request, and the log says how to turn the decoding off.
	{
		Endpoint endpoint(server, params, true);
		const Answer answer = endpoint.post(request(Id(1), "tools/list"), headersOf("tools/list"));
		assertEqual(500, answer.status);
		assertEqual(static_cast<int>(ErrorCode::INTERNAL_ERROR), answer.code());
		assertEqual(std::string("close"), answer.headers.get("Connection", ""));
	}

	// Also when the host has read the body itself.
	const ServerTransport transport(params);
	{
		Endpoint endpoint([&server, &transport](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
			{
				std::string body;
				Poco::StreamCopier::copyToString(request.stream(), body);
				transport.send(transport.answer(server, request, body), response);
			}, true);
		const Answer answer = endpoint.post(request(Id(2), "tools/list"), headersOf("tools/list"));
		assertEqual(500, answer.status);
		assertEqual(static_cast<int>(ErrorCode::INTERNAL_ERROR), answer.code());
	}

	const std::vector<std::string> texts = pCollector->texts();
	logger.setChannel(pChannel);
	assertEqual(static_cast<std::size_t>(2), texts.size());
	assertTrue(texts[0].find("setAutoDecodeHeaders(false)") != std::string::npos);
}


void ServerTransportTest::testMismatchLogEscapesHeaderName()
{
	// A host that builds the request itself may pass control bytes in a header name.
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.loggerName = "ServerTransportTest.MismatchLog";
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	const LogTo logTo(Poco::Logger::get(params.loggerName), pCollector, Poco::Message::PRIO_DEBUG);
	const ServerTransport transport(params);

	HostRequest hostRequest;
	hostRequest.setMethod(HTTPRequest::HTTP_POST);
	for (const auto& header: headersOf("tools/list")) hostRequest.set(header.first, header.second);
	hostRequest.add("Mcp-Param-A\x01\nB", "x");
	hostRequest.add("Mcp-Param-A\x01\nB", "x");
	const ServerTransport::Reply reply = transport.answer(server, hostRequest, request(Id(1), "tools/list"));
	assertEqual(static_cast<int>(HTTPResponse::HTTP_BAD_REQUEST), static_cast<int>(reply.status));

	const std::vector<std::string> texts = pCollector->texts();
	assertEqual(static_cast<std::size_t>(1), texts.size());
	assertTrue(texts[0].find("Mcp-Param-A\\x01\\x0aB") != std::string::npos);
	assertTrue(texts[0].find('\x01') == std::string::npos);
	assertTrue(texts[0].find('\n') == std::string::npos);
}


void ServerTransportTest::testOtherRevisions()
{
	Server server;
	buildServer(server);
	Endpoint endpoint(server);
	NameValueCollection plain;
	plain.set("Content-Type", "application/json");

	// A request without the _meta object gets the answer of the server,
	// with or without the headers.
	const std::string bare = Poco::AI::MCP::serialize(Poco::AI::MCP::Request::make(Id(1), "tools/list"));
	Answer answer = endpoint.post(bare, plain);
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::INVALID_PARAMS), answer.code());
	answer = endpoint.post(bare, headersOf("tools/list"));
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::INVALID_PARAMS), answer.code());

	// A request of another revision, whose header agrees, learns which one
	// the server implements; a header that disagrees is a mismatch.
	Object::Ptr pParams = new Object;
	pParams->set("_meta", meta("2025-06-18"));
	const std::string older = Poco::AI::MCP::serialize(Poco::AI::MCP::Request::make(Id(2), "tools/list", pParams));
	NameValueCollection headers = headersOf("tools/list");
	headers.set("MCP-Protocol-Version", "2025-06-18");
	answer = endpoint.post(older, headers);
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::UNSUPPORTED_PROTOCOL_VERSION), answer.code());
	assertEqual(std::string(Poco::AI::MCP::PROTOCOL_VERSION), answer.message()->getObject("error")->getObject("data")->getArray("supported")->getElement<std::string>(0));
	answer = endpoint.post(older, headersOf("tools/list"));
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());

	// The initialize request of an earlier revision as well.
	const std::string initialize = Poco::AI::MCP::serialize(Poco::AI::MCP::Request::make(Id(3), "initialize",
		parse("{\"protocolVersion\":\"2025-06-18\",\"capabilities\":{},\"clientInfo\":{\"name\":\"old\",\"version\":\"1\"}}")));
	plain.set("Accept", "application/json, text/event-stream");
	answer = endpoint.post(initialize, plain);
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::UNSUPPORTED_PROTOCOL_VERSION), answer.code());
	assertEqual(3, answer.message()->getValue<int>("id"));
}


void ServerTransportTest::testReplyStatus()
{
	Server server;
	buildServer(server);
	server.registerTool("broken", "", nullptr, [](const Object::Ptr&) -> ToolResult
		{
			throw Poco::IllegalStateException("out of order");
		});
	Endpoint endpoint(server);

	// A method the server does not know: 404.
	Answer answer = endpoint.post(request(Id(1), "logging/setLevel"), headersOf("logging/setLevel"));
	assertEqual(404, answer.status);
	assertEqual(static_cast<int>(ErrorCode::METHOD_NOT_FOUND), answer.code());

	// The errors of a method are its answer: 200.
	answer = endpoint.post(request(Id(2), "tools/call", "{\"name\":\"missing\"}"), headersOf("tools/call", "missing"));
	assertEqual(200, answer.status);
	assertEqual(static_cast<int>(ErrorCode::INVALID_PARAMS), answer.code());
	answer = endpoint.post(request(Id(3), "tools/list", "{\"cursor\":\"next\"}"), headersOf("tools/list"));
	assertEqual(200, answer.status);
	assertEqual(static_cast<int>(ErrorCode::INVALID_PARAMS), answer.code());
	answer = endpoint.post(request(Id(4), "tools/call", "{\"name\":\"broken\"}"), headersOf("tools/call", "broken"));
	assertEqual(200, answer.status);
	assertTrue(answer.message()->getObject("result")->getValue<bool>("isError"));

	// An incomplete _meta object refuses the request: 400.
	Object::Ptr pMeta = new Object;
	pMeta->set(Poco::AI::MCP::META_PROTOCOL_VERSION, Poco::AI::MCP::PROTOCOL_VERSION);
	Object::Ptr pParams = new Object;
	pParams->set("_meta", pMeta);
	answer = endpoint.post(Poco::AI::MCP::serialize(Poco::AI::MCP::Request::make(Id(5), "tools/list", pParams)), headersOf("tools/list"));
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::INVALID_PARAMS), answer.code());
}


void ServerTransportTest::testErrorTexts()
{
	// A client reads what an exception says, and no stack trace: neither the
	// one that Poco::Exception appends in a build with POCO_ENABLE_TRACE, nor
	// one that is part of the text.
	Server server;
	buildServer(server);
	addUnwritable(server);
	Tool failing;
	failing.name = "failing";
	failing.handler = [](const Object::Ptr& pArgs, const RequestContext& context) -> ToolResult
	{
		context.progress(1);
		const std::string text = pArgs->getValue<std::string>("text");
		if (pArgs->optValue<bool>("refuse", false))
		{
			throw Poco::AI::MCP::RequestRefusedException(text, static_cast<int>(ErrorCode::INVALID_PARAMS));
		}
		throw Poco::IllegalStateException(text);
	};
	server.registerTool(failing);
	Endpoint endpoint(server);

	// A body that is no JSON, or no message.
	const std::pair<std::string, std::string> bodies[] = {
		{"{} {}", "Parse error: Excess characters found after JSON end."},
		{"{\"jsonrpc\":\"2.0\"} {}", "Parse error: Excess characters found after JSON end."},
		{"42", "Message is not a JSON object"}
	};
	for (const auto& [body, expected]: bodies)
	{
		const Answer answer = endpoint.post(body, headersOf("tools/list"));
		assertEqual(400, answer.status);
		assertEqual(expected, errorText(answer.message()));
	}

	// What a handler throws: the error of its request, as a JSON object and as
	// the last event of a stream, and the result of a tool that failed.
	const std::string texts[] = {
		"note 7 is locked",
		"note 7 is locked\\nStack trace (most recent call first):\\n#0 0x00000000004005a0 in handler() at /srv/build/Handler.cpp:42:7\\n"
	};
	for (const std::string& text: texts)
	{
		const std::string refused = "{\"name\":\"failing\",\"arguments\":{\"refuse\":true,\"text\":\"" + text + "\"}}";
		Answer answer = endpoint.post(request(Id(1), "tools/call", refused), headersOf("tools/call", "failing"));
		assertEqual(std::string("note 7 is locked"), errorText(answer.message()));
		answer = endpoint.post(workRequest(Id(2), std::string("token"), refused), headersOf("tools/call", "failing"));
		const std::vector<Object::Ptr> messages = eventsOf(answer.body);
		assertEqual(static_cast<std::size_t>(2), messages.size());
		assertEqual(std::string("note 7 is locked"), errorText(messages[1]));
		answer = endpoint.post(request(Id(3), "tools/call", "{\"name\":\"failing\",\"arguments\":{\"text\":\"" + text + "\"}}"), headersOf("tools/call", "failing"));
		assertEqual(std::string("Illegal state: note 7 is locked"), firstText(answer.message()));
	}

	// Why the server could not answer is for its log only.
	const Answer answer = endpoint.post(request(Id(4), "tools/call", "{\"name\":\"unwritable\"}"), headersOf("tools/call", "unwritable"));
	assertEqual(500, answer.status);
	assertEqual(std::string("Internal error"), errorText(answer.message()));
}


void ServerTransportTest::testEventStream()
{
	Server server;
	buildServer(server);
	addWork(server);
	Endpoint endpoint(server);

	// The notifications of the handler open an event stream, which carries
	// them and then the reply.
	const Answer answer = endpoint.post(workRequest(Id(7), std::string("token")), headersOf("tools/call", "work"));
	assertEqual(200, answer.status);
	assertEqual(std::string("text/event-stream"), answer.headers.get("Content-Type"));
	assertEqual(std::string("no-cache"), answer.headers.get("Cache-Control"));
	assertEqual(std::string("no"), answer.headers.get("X-Accel-Buffering"));
	const std::vector<Object::Ptr> messages = eventsOf(answer.body);
	assertEqual(static_cast<std::size_t>(3), messages.size());
	assertEqual(std::string("notifications/progress"), messages[0]->getValue<std::string>("method"));
	assertEqual(std::string("token"), messages[0]->getObject("params")->getValue<std::string>("progressToken"));
	assertEqual(1.0, messages[0]->getObject("params")->getValue<double>("progress"));
	assertEqual(std::string("half"), messages[0]->getObject("params")->getValue<std::string>("message"));
	assertEqual(std::string("notifications/progress"), messages[1]->getValue<std::string>("method"));
	assertEqual(2.0, messages[1]->getObject("params")->getValue<double>("progress"));
	assertEqual(7, messages[2]->getValue<int>("id"));
	assertEqual(std::string("done"), firstText(messages[2]));

	// A client of HTTP/1.0 gets the stream to the end of its connection.
	Poco::Net::HTTPClientSession session("127.0.0.1", Poco::URI(endpoint.url()).getPort());
	session.setTimeout(MAX_WAIT);
	const std::string body = workRequest(Id(8), 5);
	HTTPRequest oldRequest(HTTPRequest::HTTP_POST, "/mcp", Poco::Net::HTTPMessage::HTTP_1_0);
	for (const auto& header: headersOf("tools/call", "work")) oldRequest.add(header.first, header.second);
	oldRequest.setContentLength(static_cast<std::streamsize>(body.size()));
	session.sendRequest(oldRequest) << body << std::flush;
	HTTPResponse oldResponse;
	std::istream& in = session.receiveResponse(oldResponse);
	std::string oldBody;
	Poco::StreamCopier::copyToString(in, oldBody);
	assertEqual(std::string("text/event-stream"), oldResponse.getContentType());
	assertTrue(!oldResponse.getChunkedTransferEncoding());
	assertEqual(static_cast<std::size_t>(3), eventsOf(oldBody).size());

	// The client of the library reads the reply behind the notifications.
	HTTPClient client{Poco::URI(endpoint.url())};
	Object::Ptr pParams = parse("{\"name\":\"work\",\"_meta\":{\"progressToken\":\"t\"}}");
	const Object::Ptr pResult = client.call("tools/call", pParams);
	assertEqual(std::string("done"), pResult->getArray("content")->getObject(0)->getValue<std::string>("text"));
}


void ServerTransportTest::testEventStreamNotOpened()
{
	Server server;
	buildServer(server);
	addWork(server);
	Endpoint endpoint(server);

	// A handler that sends nothing, because the client asked for no progress:
	// the reply is a JSON object.
	Answer answer = endpoint.post(workRequest(Id(1), Poco::Dynamic::Var()), headersOf("tools/call", "work"));
	assertEqual(200, answer.status);
	assertEqual(std::string("application/json"), answer.headers.get("Content-Type"));
	assertEqual(std::string("done"), firstText(answer.message()));

	// A client that does not ask for event streams gets none: the
	// notifications are dropped.
	const std::string accepts[] = {"application/json", "*/*", "text/*, application/json", "application/json, text/event-stream;q=0"};
	NameValueCollection headers = headersOf("tools/call", "work");
	for (const std::string& accept: accepts)
	{
		headers.set("Accept", accept);
		answer = endpoint.post(workRequest(Id(2), std::string("token")), headers);
		assertEqual(200, answer.status);
		assertEqual(std::string("application/json"), answer.headers.get("Content-Type"));
		assertEqual(std::string("done"), firstText(answer.message()));
	}
	headers.erase("Accept");
	answer = endpoint.post(workRequest(Id(3), std::string("token")), headers);
	assertEqual(std::string("application/json"), answer.headers.get("Content-Type"));
	assertEqual(std::string("done"), firstText(answer.message()));
}


void ServerTransportTest::testEventStreamCarriesErrors()
{
	Server server;
	buildServer(server);
	addWork(server);
	Tool needy;
	needy.name = "needy";
	needy.handler = [](const Object::Ptr&, const RequestContext& context)
	{
		context.requireCapability("sampling");
		return ToolResult();
	};
	server.registerTool(needy);
	Endpoint endpoint(server);

	// An error of a handler that has sent notifications ends its stream,
	// which began with 200.
	Answer answer = endpoint.post(workRequest(Id(4), std::string("token"), "{\"name\":\"work\",\"arguments\":{\"refuse\":true}}"), headersOf("tools/call", "work"));
	assertEqual(200, answer.status);
	assertEqual(std::string("text/event-stream"), answer.headers.get("Content-Type"));
	const std::vector<Object::Ptr> messages = eventsOf(answer.body);
	assertEqual(static_cast<std::size_t>(3), messages.size());
	assertEqual(4, messages[2]->getValue<int>("id"));
	assertEqual(static_cast<int>(ErrorCode::INVALID_PARAMS), messages[2]->getObject("error")->getValue<int>("code"));

	// A request refused for a capability its client did not declare: 400.
	answer = endpoint.post(request(Id(5), "tools/call", "{\"name\":\"needy\"}"), headersOf("tools/call", "needy"));
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::MISSING_REQUIRED_CLIENT_CAPABILITY), answer.code());
	assertTrue(answer.message()->getObject("error")->getObject("data")->getObject("requiredCapabilities")->isObject("sampling"));

	// The initialize request of a client of this revision is a method the
	// server does not have: 404.
	answer = endpoint.post(request(Id(6), "initialize"), headersOf("initialize"));
	assertEqual(404, answer.status);
	assertEqual(static_cast<int>(ErrorCode::METHOD_NOT_FOUND), answer.code());
}


void ServerTransportTest::testReplyWithoutJSONForm()
{
	// The client learns that its request failed, and the log says why.
	Server server;
	buildServer(server);
	addUnwritable(server);
	ServerTransport::Params params;
	params.loggerName = "ServerTransportTest.ReplyWithoutJSONForm";
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	const LogTo logTo(Poco::Logger::get(params.loggerName), pCollector, Poco::Message::PRIO_ERROR);
	const std::string call = "{\"name\":\"unwritable\"}";
	{
		Endpoint endpoint(server, params);
		const Answer answer = endpoint.post(request(Id(std::string("abc")), "tools/call", call), headersOf("tools/call", "unwritable"));
		assertEqual(500, answer.status);
		assertEqual(std::string("application/json"), answer.headers.get("Content-Type"));
		assertEqual(static_cast<int>(ErrorCode::INTERNAL_ERROR), answer.code());
		assertEqual(std::string("abc"), answer.message()->getValue<std::string>("id"));
		assertEqual(200, endpoint.post(request(Id(2), "tools/list"), headersOf("tools/list")).status);
	}

	// Also when the host sends the reply itself, whose headers go out too.
	const ServerTransport transport(params);
	Endpoint host([&server, &transport](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
		{
			ServerTransport::Reply reply = transport.answer(server, request);
			reply.headers.set("X-Host", "yes");
			transport.send(reply, response);
		});
	const Answer answer = host.post(request(Id(3), "tools/call", call), headersOf("tools/call", "unwritable"));
	assertEqual(500, answer.status);
	assertEqual(static_cast<int>(ErrorCode::INTERNAL_ERROR), answer.code());
	assertEqual(3, answer.message()->getValue<int>("id"));
	assertEqual(std::string("yes"), answer.headers.get("X-Host", ""));

	const std::vector<std::string> texts = pCollector->texts();
	assertEqual(static_cast<std::size_t>(2), texts.size());
	for (const std::string& text: texts) assertTrue(text.find("cannot be written as JSON") != std::string::npos);
}


void ServerTransportTest::testEventStreamReplyWithoutJSONForm()
{
	// An event stream that has begun with 200 ends with the error.
	Server server;
	buildServer(server);
	addUnwritable(server);
	ServerTransport::Params params;
	params.loggerName = "ServerTransportTest.EventStreamReplyWithoutJSONForm";
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	const LogTo logTo(Poco::Logger::get(params.loggerName), pCollector, Poco::Message::PRIO_ERROR);
	Endpoint endpoint(server, params);
	const Answer answer = endpoint.post(workRequest(Id(4), std::string("token"), "{\"name\":\"unwritable\"}"), headersOf("tools/call", "unwritable"));
	assertEqual(200, answer.status);
	assertEqual(std::string("text/event-stream"), answer.headers.get("Content-Type"));
	const std::vector<Object::Ptr> messages = eventsOf(answer.body);
	assertEqual(static_cast<std::size_t>(2), messages.size());
	assertEqual(std::string("notifications/progress"), messages[0]->getValue<std::string>("method"));
	assertEqual(4, messages[1]->getValue<int>("id"));
	assertEqual(static_cast<int>(ErrorCode::INTERNAL_ERROR), messages[1]->getObject("error")->getValue<int>("code"));

	const std::vector<std::string> texts = pCollector->texts();
	assertEqual(static_cast<std::size_t>(1), texts.size());
	assertTrue(texts[0].find("cannot be written as JSON") != std::string::npos);
}


void ServerTransportTest::testNotificationWithoutJSONForm()
{
	// A notification that cannot be written is dropped: its handler goes on,
	// and the messages after it arrive.
	Server server;
	buildServer(server);
	Tool telling;
	telling.name = "telling";
	telling.handler = [](const Object::Ptr&, const RequestContext& context)
	{
		context.notify(Poco::AI::MCP::Request::makeNotification("notifications/message", withoutJSONForm()));
		context.progress(1);
		ToolResult result;
		result.addText("done");
		return result;
	};
	server.registerTool(telling);
	ServerTransport::Params params;
	params.loggerName = "ServerTransportTest.NotificationWithoutJSONForm";
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	const LogTo logTo(Poco::Logger::get(params.loggerName), pCollector, Poco::Message::PRIO_WARNING);
	Endpoint endpoint(server, params);
	const Answer answer = endpoint.post(workRequest(Id(5), std::string("token"), "{\"name\":\"telling\"}"), headersOf("tools/call", "telling"));
	assertEqual(200, answer.status);
	const std::vector<Object::Ptr> messages = eventsOf(answer.body);
	assertEqual(static_cast<std::size_t>(2), messages.size());
	assertEqual(std::string("notifications/progress"), messages[0]->getValue<std::string>("method"));
	assertEqual(std::string("done"), firstText(messages[1]));

	const std::vector<std::string> texts = pCollector->texts();
	assertEqual(static_cast<std::size_t>(1), texts.size());
	assertTrue(texts[0].find("cannot be written as JSON") != std::string::npos);
}


void ServerTransportTest::testNotificationsOfTheHost()
{
	Server server;
	buildServer(server);
	addWork(server);
	const ServerTransport transport;
	Poco::FastMutex mutex;
	std::vector<std::string> methods;

	// A host that sends the reply itself gets the reply alone, and the
	// notifications if its context takes them.
	Endpoint endpoint([&](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
		{
			RequestContext context;
			if (request.has("X-Notify"))
			{
				context.notify = [&mutex, &methods](const Object::Ptr& pNotification)
				{
					Poco::FastMutex::ScopedLock lock(mutex);
					methods.push_back(pNotification->getValue<std::string>("method"));
				};
			}
			if (request.has("X-Handle")) transport.handle(server, request, response, context);
			else transport.send(transport.answer(server, request, context), response);
		});

	NameValueCollection headers = headersOf("tools/call", "work");
	Answer answer = endpoint.post(workRequest(Id(1), std::string("token")), headers);
	assertEqual(200, answer.status);
	assertEqual(std::string("application/json"), answer.headers.get("Content-Type"));
	assertEqual(std::string("done"), firstText(answer.message()));
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		assertTrue(methods.empty());
	}

	headers.set("X-Notify", "yes");
	answer = endpoint.post(workRequest(Id(2), std::string("token")), headers);
	assertEqual(std::string("application/json"), answer.headers.get("Content-Type"));
	assertEqual(std::string("done"), firstText(answer.message()));
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		assertEqual(static_cast<std::size_t>(2), methods.size());
		assertEqual(std::string("notifications/progress"), methods[0]);
	}

	// A host that takes the notifications keeps them when the transport
	// sends the reply: no event stream is opened beside it.
	headers.set("X-Handle", "yes");
	answer = endpoint.post(workRequest(Id(3), std::string("token")), headers);
	assertEqual(std::string("application/json"), answer.headers.get("Content-Type"));
	assertEqual(std::string("done"), firstText(answer.message()));
	Poco::FastMutex::ScopedLock lock(mutex);
	assertEqual(static_cast<std::size_t>(4), methods.size());
}


void ServerTransportTest::testSubscription()
{
	Server server;
	buildServer(server);
	Endpoint endpoint(server);

	// The server tells a client that takes event streams of changes.
	Answer answer = endpoint.post(request(Id(1), "server/discover"), headersOf("server/discover"));
	assertTrue(answer.message()->getObject("result")->getObject("capabilities")->getObject("tools")->getValue<bool>("listChanged"));

	// The request stays open: an event stream with the acknowledgement,
	// and then the notifications the client asked for.
	Listener listener(endpoint, Id(std::string("sub-1")), "{\"toolsListChanged\":true}");
	assertEqual(200, static_cast<int>(listener.response().getStatus()));
	assertEqual(std::string("text/event-stream"), listener.response().getContentType());
	Object::Ptr pMessage = listener.message();
	assertEqual(std::string("notifications/subscriptions/acknowledged"), pMessage->getValue<std::string>("method"));
	assertEqual(std::string("sub-1"), pMessage->getObject("params")->getObject("_meta")->getValue<std::string>(Poco::AI::MCP::META_SUBSCRIPTION_ID));
	assertTrue(pMessage->getObject("params")->getObject("notifications")->getValue<bool>("toolsListChanged"));
	assertTrue(waitForSubscriptions(server, 1));

	// Other requests go on meanwhile, and one that changes the tools tells
	// the subscription.
	answer = endpoint.post(request(Id(2), "tools/call", "{\"name\":\"echo\",\"arguments\":{\"message\":\"hi\"}}"), headersOf("tools/call", "echo"));
	assertEqual(std::string("hi"), firstText(answer.message()));
	server.registerTool("second", "", nullptr, echo);
	pMessage = listener.message();
	assertEqual(std::string("notifications/tools/list_changed"), pMessage->getValue<std::string>("method"));
	assertEqual(std::string("sub-1"), pMessage->getObject("params")->getObject("_meta")->getValue<std::string>(Poco::AI::MCP::META_SUBSCRIPTION_ID));

	// The client closes the stream, which cancels the request: the
	// subscription ends.
	listener.close();
	assertTrue(waitForSubscriptions(server, 0));
	server.registerTool("third", "", nullptr, echo);
}


void ServerTransportTest::testSubscriptionClosedByServer()
{
	Server server;
	buildServer(server);
	Endpoint endpoint(server);
	Listener listener(endpoint, Id(5), "{}");
	assertEqual(std::string("notifications/subscriptions/acknowledged"), listener.message()->getValue<std::string>("method"));
	assertTrue(waitForSubscriptions(server, 1));

	// The server ends its subscriptions: the request gets its result, and
	// the stream ends.
	server.closeSubscriptions();
	const Object::Ptr pMessage = listener.message();
	assertEqual(5, pMessage->getValue<int>("id"));
	assertEqual(std::string("complete"), pMessage->getObject("result")->getValue<std::string>("resultType"));
	assertEqual(5, pMessage->getObject("result")->getObject("_meta")->getValue<int>(Poco::AI::MCP::META_SUBSCRIPTION_ID));
	assertTrue(listener.message() == nullptr);
}


void ServerTransportTest::testSubscriptionKeepAlive()
{
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.keepAlive = 50ms;
	Endpoint endpoint(server, params);
	Listener listener(endpoint, Id(1), "{}");

	// A stream with nothing to tell carries a comment line now and then.
	assertEqual(std::string("event: message"), listener.line());
	assertTrue(listener.line().starts_with("data: "));
	assertEqual(std::string(":"), listener.line());
	assertEqual(std::string(":"), listener.line());
	listener.close();
	assertTrue(waitForSubscriptions(server, 0));
}


void ServerTransportTest::testLongestKeepAlive()
{
	// A stream gets no comment line before the keep-alive time is over, however
	// long it is.
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.keepAlive = std::chrono::milliseconds::max();
	const ServerTransport transport(params);
	std::atomic<int> looks{0};
	Poco::Event waited;
	Endpoint endpoint([&server, &transport, &looks, &waited](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
		{
			RequestContext context;
			context.cancelled = [&looks, &waited]()
			{
				// The transport asks before each wait for a message.
				if (++looks == 3) waited.set();
				return false;
			};
			transport.handle(server, request, response, context);
		});
	Listener listener(endpoint, Id(1), "{}");
	assertTrue(waited.tryWait(MAX_WAIT_MILLISECONDS));
	server.closeSubscriptions();
	int messages = 0;
	for (std::string line = listener.line(); !line.empty(); line = listener.line())
	{
		assertTrue(line != ":");
		if (line == "event: message") ++messages;
	}
	assertEqual(2, messages);
}


void ServerTransportTest::testSubscriberMustAcknowledge()
{
	// The system closes the connection of a subscriber that acknowledges
	// nothing, so that one whose network has vanished holds no thread. No
	// peer in this process can stop acknowledging: the test looks at the
	// option of the socket.
#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_ANDROID
	struct Case
	{
		std::chrono::milliseconds keepAlive;
		int before;
			/// The option as the host has set it, which is also its value
			/// once the subscription has ended.
		int during;
	};
	constexpr Case CASES[] = {
		{20s, 0, 10000},
		{50ms, 0, 1000},
		{std::chrono::milliseconds::max(), 0, std::numeric_limits<int>::max()},
		{20s, 3000, 3000}
	};
	for (const Case& expected: CASES)
	{
		Server server;
		buildServer(server);
		ServerTransport::Params params;
		params.keepAlive = expected.keepAlive;
		const ServerTransport transport(params);
		std::atomic<int> during{-1};
		std::atomic<int> after{-1};
		Poco::Event looked;
		Poco::Event ended;
		Endpoint endpoint([&expected, &server, &transport, &during, &after, &looked, &ended](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
			{
				if (expected.before != 0)
				{
					dynamic_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket().setOption(IPPROTO_TCP, TCP_USER_TIMEOUT, expected.before);
				}
				RequestContext context;
				context.cancelled = [&request, &during, &looked]()
				{
					during = userTimeout(request);
					looked.set();
					return false;
				};
				transport.handle(server, request, response, context);
				after = userTimeout(request);
				ended.set();
			});
		const Listener listener(endpoint, Id(1), "{}");
		assertTrue(looked.tryWait(MAX_WAIT_MILLISECONDS));
		server.closeSubscriptions();
		assertTrue(ended.tryWait(MAX_WAIT_MILLISECONDS));
		assertEqual(expected.during, during.load());
		assertEqual(expected.before, after.load());
	}
#endif
}


void ServerTransportTest::testSubscriberMustAcknowledgeInSeconds()
{
	// Where the option of the system counts seconds (see
	// testSubscriberMustAcknowledge()).
#if POCO_OS == POCO_OS_MAC_OS_X || defined(POCO_OS_FAMILY_WINDOWS)
	struct Case
	{
		std::chrono::milliseconds keepAlive;
		int before;
			/// The option as the host has set it, which is also its value
			/// once the subscription has ended.
		int during;
	};
	constexpr Case CASES[] = {
		{20s, 0, 10},
		{50ms, 0, 1},
		{3s, 0, 2},
		{std::chrono::milliseconds::max(), 0, 2147484},
		{20s, 3, 3},
#if defined(POCO_OS_FAMILY_WINDOWS)
		{20s, 15, 10}
#else
		{20s, 15, 15}
#endif
	};
	for (const Case& expected: CASES)
	{
		Server server;
		buildServer(server);
		ServerTransport::Params params;
		params.keepAlive = expected.keepAlive;
		const ServerTransport transport(params);
		std::atomic<int> unset{-1};
		std::atomic<int> during{-1};
		std::atomic<int> after{-1};
		Poco::Event looked;
		Poco::Event ended;
		Endpoint endpoint([&expected, &server, &transport, &unset, &during, &after, &looked, &ended](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
			{
				unset = userTimeoutSeconds(request);
				if (expected.before != 0)
				{
					dynamic_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket().setOption(IPPROTO_TCP, USER_TIMEOUT, expected.before);
				}
				RequestContext context;
				context.cancelled = [&request, &during, &looked]()
				{
					during = userTimeoutSeconds(request);
					looked.set();
					return false;
				};
				transport.handle(server, request, response, context);
				after = userTimeoutSeconds(request);
				ended.set();
			});
		const Listener listener(endpoint, Id(1), "{}");
		assertTrue(looked.tryWait(MAX_WAIT_MILLISECONDS));
		server.closeSubscriptions();
		assertTrue(ended.tryWait(MAX_WAIT_MILLISECONDS));
		// The default of the system can read as a time, too. A shorter one
		// stays.
		const int former = expected.before != 0 ? expected.before : unset.load();
		const int limit = expected.before == 0 && former > 0 ? std::min(former, expected.during) : expected.during;
		assertEqual(Poco::format("%d, %d, %d", former, limit, former), Poco::format("%d, %d, %d", former, during.load(), after.load()));
	}
#endif
}


void ServerTransportTest::testSubscriberGoneOverTLS()
{
	// Over TLS, too, a client that closes its connection frees the slot of its
	// subscription at once, not with the next comment line.
#if defined(TEST_CONNECTION_STATE) && defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	const std::string bytes = bytesOf(request(Id(1), "subscriptions/listen", "{\"notifications\":{}}"), headersOf("subscriptions/listen"));
	Server server;
	buildServer(server);
	const Endpoint endpoint(server, secureListener());
	SecureClient client(endpoint);
	client.send(bytes);
	assertTrue(waitForSubscriptions(server, 1));
	const Poco::Clock closing;
	client.socket().close();
	assertTrue(waitForSubscriptions(server, 0));
	assertTrue(closing.elapsed() < MAX_WAIT);
#endif
}


void ServerTransportTest::testHalfCloseOfSubscriber()
{
	// A client that has finished sending may still read. By default it counts
	// as gone; if the host does not want that, it keeps its subscription until
	// a write to it fails.
	const std::string bytes = bytesOf(request(Id(1), "subscriptions/listen", "{\"notifications\":{\"toolsListChanged\":true}}"), headersOf("subscriptions/listen"));
	for (const bool cancels: {true, false})
	{
		Server server;
		buildServer(server);
		ServerTransport::Params params;
		params.cancelOnHalfClose = cancels;
		params.keepAlive = 500ms;
		const Endpoint endpoint(server, params);
		Poco::Net::StreamSocket socket(Poco::Net::SocketAddress("127.0.0.1", Poco::URI(endpoint.url()).getPort()));
		socket.setReceiveTimeout(MAX_WAIT);
		socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
		assertTrue(waitForSubscriptions(server, 1));
		socket.shutdownSend();
		assertTrue(cancels ? waitForSubscriptions(server, 0) : staysSubscribed(server, socket));
	}
}


void ServerTransportTest::testHalfCloseOfSubscriberOverTLS()
{
#if defined(TEST_CONNECTION_STATE) && defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	const std::string bytes = bytesOf(request(Id(1), "subscriptions/listen", "{\"notifications\":{\"toolsListChanged\":true}}"), headersOf("subscriptions/listen"));
	for (const bool cancels: {true, false})
	{
		Server server;
		buildServer(server);
		ServerTransport::Params params;
		params.cancelOnHalfClose = cancels;
		params.keepAlive = 500ms;
		const Endpoint endpoint(server, secureListener(), params);
		SecureClient client(endpoint);
		client.send(bytes);
		assertTrue(waitForSubscriptions(server, 1));
		client.finishSending();
		assertTrue(cancels ? waitForSubscriptions(server, 0) : staysSubscribed(server, client.socket()));
	}
#endif
}


void ServerTransportTest::testHalfCloseOfCallerOverTLS()
{
	// With cancelOnHalfClose switched off, a handler that sends nothing goes on
	// when its client has finished sending, and still learns that the HTTP
	// server is stopped or that a client resets the connection. On Windows, a
	// client that has finished sending resets nothing any more.
#if defined(TEST_CONNECTION_STATE) && defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	const std::string bytes = bytesOf(request(Id(1), "tools/call", "{\"name\":\"wait\"}"), headersOf("tools/call", "wait"));
	for (const bool isStopped: {false, true})
	{
		Server server;
		buildServer(server);
		WaitingTool tool(server);
		ServerTransport::Params params;
		params.cancelOnHalfClose = false;
		std::optional<SecureClient> client;
		{
			// Its destructor stops the HTTP server and waits for the handler.
			const Endpoint endpoint(server, secureListener(), params);
			client.emplace(endpoint);
			client->send(bytes);
			assertTrue(tool.started());
			if (isStopped)
			{
				client->finishSending();
				assertTrue(tool.goesOn(HALF_CLOSED_MILLISECONDS));
			}
			else
			{
				client->reset();
				assertTrue(tool.cancelled());
			}
		}
		if (isStopped) assertTrue(tool.cancelled());
	}
#endif
}


void ServerTransportTest::testSubscriptionRefused()
{
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.maxSubscriptions = 1;
	Endpoint endpoint(server, params);
	const std::string body = request(Id(1), "subscriptions/listen", "{\"notifications\":{}}");

	// A client that takes no event stream cannot keep a request open: the
	// server has no such method for it, and tells it of no changes.
	NameValueCollection headers = headersOf("subscriptions/listen");
	headers.set("Accept", "application/json");
	Answer answer = endpoint.post(body, headers);
	assertEqual(404, answer.status);
	assertEqual(static_cast<int>(ErrorCode::METHOD_NOT_FOUND), answer.code());
	headers = headersOf("server/discover");
	headers.set("Accept", "application/json");
	answer = endpoint.post(request(Id(2), "server/discover"), headers);
	assertEqual(static_cast<std::size_t>(0), answer.message()->getObject("result")->getObject("capabilities")->getObject("tools")->size());

	// A request the server refuses gets its error as a JSON object.
	answer = endpoint.post(request(Id(3), "subscriptions/listen"), headersOf("subscriptions/listen"));
	assertEqual(200, answer.status);
	assertEqual(std::string("application/json"), answer.headers.get("Content-Type"));
	assertEqual(static_cast<int>(ErrorCode::INVALID_PARAMS), answer.code());
	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());

	// No more subscriptions than the transport allows.
	Listener listener(endpoint, Id(4), "{}");
	assertEqual(std::string("notifications/subscriptions/acknowledged"), listener.message()->getValue<std::string>("method"));
	assertTrue(waitForSubscriptions(server, 1));
	answer = endpoint.post(body, headersOf("subscriptions/listen"));
	assertEqual(503, answer.status);
	assertEqual(1, answer.message()->getValue<int>("id"));
	assertEqual(static_cast<std::size_t>(1), server.subscriptionCount());

	// One that ends makes room for another.
	listener.close();
	assertTrue(waitForSubscriptions(server, 0));
	Listener next(endpoint, Id(5), "{}");
	assertEqual(std::string("notifications/subscriptions/acknowledged"), next.message()->getValue<std::string>("method"));
	next.close();
	assertTrue(waitForSubscriptions(server, 0));
}


void ServerTransportTest::testSubscriptionsSwitchedOff()
{
	// A transport with room for no subscription offers none and takes none.
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.maxSubscriptions = 0;
	Endpoint endpoint(server, params);
	const Answer answer = endpoint.post(request(Id(1), "server/discover"), headersOf("server/discover"));
	assertEqual(200, answer.status);
	assertEqual(static_cast<std::size_t>(0), answer.message()->getObject("result")->getObject("capabilities")->getObject("tools")->size());

	Listener listener(endpoint, Id(2), "{\"toolsListChanged\":true}");
	assertEqual(404, static_cast<int>(listener.response().getStatus()));
	assertEqual(static_cast<int>(ErrorCode::METHOD_NOT_FOUND), parse(listener.line())->getObject("error")->getValue<int>("code"));
	assertEqual(static_cast<std::size_t>(0), server.subscriptionCount());
}


void ServerTransportTest::testSubscriptionOfFailingHost()
{
	// A host whose cancellation callback throws while a subscription lasts:
	// the request ends, and its subscription with it. The server then
	// sends its changes to nobody, and goes on serving.
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.loggerName = "ServerTransportTest.FailingHost";
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	const LogTo logTo(Poco::Logger::get(params.loggerName), pCollector, Poco::Message::PRIO_ERROR);
	const ServerTransport transport(params);
	std::atomic<bool> failing{false};
	Endpoint endpoint([&server, &transport, &failing](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
		{
			RequestContext context;
			context.cancelled = [&failing]() -> bool
			{
				if (failing) throw Poco::IllegalStateException("the host fails");
				return false;
			};
			transport.handle(server, request, response, context);
		});
	Listener listener(endpoint, Id(std::string("a\nb")), "{\"toolsListChanged\":true}");
	assertEqual(std::string("notifications/subscriptions/acknowledged"), listener.message()->getValue<std::string>("method"));
	assertTrue(waitForSubscriptions(server, 1));
	failing = true;
	assertTrue(waitForSubscriptions(server, 0));
	failing = false;
	server.registerTool("second", "", nullptr, echo);
	assertEqual(200, endpoint.post(request(Id(2), "tools/list"), headersOf("tools/list")).status);

	// Only the part before the failure is checked for line breaks: with ENABLE_TRACE the
	// exception text of the host carries a stack trace.
	const std::vector<std::string> texts = pCollector->texts();
	assertEqual(static_cast<std::size_t>(1), texts.size());
	const std::size_t failure = texts[0].find("the host fails");
	assertTrue(failure != std::string::npos);
	assertTrue(texts[0].find("request a\\x0ab") != std::string::npos);
	assertTrue(texts[0].rfind('\n', failure) == std::string::npos);
}


void ServerTransportTest::testSubscriptionEndsWhenLogChannelThrows()
{
	// The failing cancellation callback makes the transport log an error.
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.loggerName = "ServerTransportTest.ThrowingChannel";
	const LogTo logTo(Poco::Logger::get(params.loggerName), new ThrowingChannel, Poco::Message::PRIO_ERROR);
	const ServerTransport transport(params);
	std::atomic<bool> failing{false};
	Endpoint endpoint([&server, &transport, &failing](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
		{
			RequestContext context;
			context.cancelled = [&failing]() -> bool
			{
				if (failing) throw Poco::IllegalStateException("the host fails");
				return false;
			};
			transport.handle(server, request, response, context);
		});
	Listener listener(endpoint, Id(1), "{\"toolsListChanged\":true}");
	assertEqual(std::string("notifications/subscriptions/acknowledged"), listener.message()->getValue<std::string>("method"));
	assertTrue(waitForSubscriptions(server, 1));
	failing = true;
	assertTrue(waitForSubscriptions(server, 0));
	failing = false;
	server.registerTool("second", "", nullptr, echo);
	assertEqual(200, endpoint.post(request(Id(2), "tools/list"), headersOf("tools/list")).status);
}


void ServerTransportTest::testSubscriptionOfSlowClient()
{
	// The thread of a subscription is held up, here by the host, as it is
	// by a client that does not read: the threads that change what the
	// server offers are not, and the messages that wait are bounded. A
	// subscription that falls further behind ends, and makes room.
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.maxSubscriptions = 1;
	params.loggerName = "ServerTransportTest.SlowClient";
	Poco::AutoPtr<MessageCollector> pCollector = new MessageCollector;
	const LogTo logTo(Poco::Logger::get(params.loggerName), pCollector, Poco::Message::PRIO_WARNING);
	const ServerTransport transport(params);
	Poco::Event held;
	Poco::Event release(Poco::Event::EVENT_MANUALRESET);
	std::atomic<bool> holding{true};
	Endpoint endpoint([&server, &transport, &held, &release, &holding](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
		{
			RequestContext context;
			context.cancelled = [&held, &release, &holding]() -> bool
			{
				if (holding)
				{
					held.set();
					release.wait();
				}
				return false;
			};
			transport.handle(server, request, response, context);
		});
	const Release releaseAtExit(release);
	Listener listener(endpoint, Id(1), "{\"toolsListChanged\":true}");
	assertEqual(std::string("notifications/subscriptions/acknowledged"), listener.message()->getValue<std::string>("method"));
	assertTrue(held.tryWait(MAX_WAIT_MILLISECONDS));

	// More changes than may wait: none of them waits for the subscription.
	constexpr int CHANGES = 1200;
	const Poco::Timestamp start;
	for (int i = 0; i < CHANGES; ++i)
	{
		server.registerTool("tool-" + std::to_string(i), "", nullptr, echo);
	}
	assertTrue(start.elapsed() < MAX_WAIT);
	assertEqual(200, endpoint.post(request(Id(2), "tools/list"), headersOf("tools/list")).status);

	// The subscription ends once its thread goes on: the client gets what
	// waited, which is not all, and then the end of the stream.
	holding = false;
	release.set();
	assertTrue(waitForSubscriptions(server, 0));
	int received = 0;
	while (listener.message() != nullptr) ++received;
	assertTrue(received > 0);
	assertTrue(received < CHANGES);

	// The log names the subscription that ended.
	const std::vector<std::string> texts = pCollector->texts();
	assertEqual(static_cast<std::size_t>(1), texts.size());
	assertTrue(texts[0].find("request 1") != std::string::npos);

	// There is room for another subscription, which gets the changes.
	Listener next(endpoint, Id(3), "{\"toolsListChanged\":true}");
	assertEqual(std::string("notifications/subscriptions/acknowledged"), next.message()->getValue<std::string>("method"));
	assertTrue(waitForSubscriptions(server, 1));
	server.registerTool("another", "", nullptr, echo);
	assertEqual(std::string("notifications/tools/list_changed"), next.message()->getValue<std::string>("method"));
	next.close();
	assertTrue(waitForSubscriptions(server, 0));
}


void ServerTransportTest::testKeepAliveRefused()
{
	// A stream of a subscription needs time between its comment lines.
	ServerTransport::Params params;
	for (const std::chrono::milliseconds keepAlive: {0ms, -1ms, std::chrono::milliseconds::min()})
	{
		params.keepAlive = keepAlive;
		try
		{
			const ServerTransport transport(params);
			fail("a keep-alive time that is not positive must be refused");
		}
		catch (const Poco::InvalidArgumentException&)
		{
		}
	}
}


void ServerTransportTest::testOtherListenErrorIsNot503()
{
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.maxSubscriptions = 1;
	Endpoint endpoint(server, params);
	Listener listener(endpoint, Id(1), "{}");
	assertEqual(std::string("notifications/subscriptions/acknowledged"), listener.message()->getValue<std::string>("method"));
	assertTrue(waitForSubscriptions(server, 1));

	// With no room left, an invalid request still gets its own error.
	Answer answer = endpoint.post(request(Id(2), "subscriptions/listen", "{\"notifications\":{\"toolsListChanged\":1}}"), headersOf("subscriptions/listen"));
	assertEqual(200, answer.status);
	assertEqual(static_cast<int>(ErrorCode::INVALID_PARAMS), answer.code());
	answer = endpoint.post(request(Id(3), "subscriptions/listen", "{\"notifications\":{}}"), headersOf("subscriptions/listen"));
	assertEqual(503, answer.status);
	assertEqual(static_cast<int>(ErrorCode::INTERNAL_ERROR), answer.code());
	listener.close();
	assertTrue(waitForSubscriptions(server, 0));
}


void ServerTransportTest::testClientLeavesDuringProgress()
{
	// The handler sees isCancelled(), its progress does not throw, and the server goes on serving.
	Server server;
	buildServer(server);
	Poco::Event left;
	Poco::Event ended;
	std::atomic<bool> threw{false};
	std::atomic<bool> cancelled{false};
	Tool steps;
	steps.name = "steps";
	steps.handler = [&left, &ended, &threw, &cancelled](const Object::Ptr&, const RequestContext& context)
	{
		try
		{
			context.progress(1);
			if (left.tryWait(MAX_WAIT_MILLISECONDS))
			{
				const Poco::Clock since;
				double step = 1;
				while (!context.isCancelled() && !since.isElapsed(MAX_WAIT))
				{
					context.progress(++step);
					Poco::Thread::sleep(POLL_MILLISECONDS);
				}
				cancelled = context.isCancelled();
			}
		}
		catch (...)
		{
			threw = true;
		}
		ended.set();
		return ToolResult();
	};
	server.registerTool(steps);
	Endpoint endpoint(server);
	{
		const Release leaving(left);
		const std::string body = workRequest(Id(1), std::string("token"), "{\"name\":\"steps\"}");
		std::ostringstream text;
		text << "POST /mcp HTTP/1.1\r\nHost: 127.0.0.1\r\n";
		for (const auto& header: headersOf("tools/call", "steps")) text << header.first << ": " << header.second << "\r\n";
		text << "Content-Length: " << body.size() << "\r\n\r\n" << body;
		const std::string bytes = text.str();
		Poco::Net::StreamSocket socket(Poco::Net::SocketAddress("127.0.0.1", Poco::URI(endpoint.url()).getPort()));
		socket.setReceiveTimeout(MAX_WAIT);
		socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
		Poco::Net::SocketStream stream(socket);
		std::string line;
		while (std::getline(stream, line) && !line.starts_with("data: "))
		{
		}
		assertTrue(line.starts_with("data: "));
		socket.close();
	}
	assertTrue(ended.tryWait(MAX_WAIT_MILLISECONDS));
	assertTrue(!threw);
	assertTrue(cancelled);
	assertEqual(200, endpoint.post(request(Id(2), "tools/list"), headersOf("tools/list")).status);
}


void ServerTransportTest::testFailedWriteCancelsOverTLS()
{
	// A write that fails tells the handler that its client has gone, also
	// while the connection shows nothing of it.
#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	Server server;
	buildServer(server);
	const ServerTransport transport;
	BreakableStreamBuf buffer;
	Poco::Event ended;
	std::atomic<bool> cancelledBefore{false};
	std::atomic<bool> cancelledWhileBroken{false};
	std::atomic<bool> cancelledAfter{false};
	Tool steps;
	steps.name = "steps";
	steps.handler = [&buffer, &cancelledBefore, &cancelledWhileBroken, &cancelledAfter](const Object::Ptr&, const RequestContext& context)
	{
		context.progress(1);
		cancelledBefore = context.isCancelled();
		buffer.breakOff();
		cancelledWhileBroken = context.isCancelled();
		context.progress(2);
		cancelledAfter = context.isCancelled();
		return ToolResult();
	};
	server.registerTool(steps);
	const Endpoint endpoint([&server, &transport, &buffer, &ended](Poco::Net::HTTPServerRequest& httpRequest, Poco::Net::HTTPServerResponse& httpResponse)
	{
		BreakableResponse response(httpResponse, buffer);
		transport.handle(server, httpRequest, response);
		ended.set();
	}, secureListener());
	SecureClient client(endpoint);
	client.send(bytesOf(workRequest(Id(1), std::string("token"), "{\"name\":\"steps\"}"), headersOf("tools/call", "steps")));
	assertTrue(ended.tryWait(MAX_WAIT_MILLISECONDS));
	assertFalse(cancelledBefore);
	assertFalse(cancelledWhileBroken);
	assertTrue(buffer.failures() > 0);
	assertTrue(cancelledAfter);
#endif
}


void ServerTransportTest::testRepliesWhenLogChannelThrows()
{
	// Each of these requests makes the transport log, and gets its reply.
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.maxMessageSize = 300;
	params.loggerName = "ServerTransportTest.RepliesWhenLogChannelThrows";
	const Poco::AutoPtr<ThrowingChannel> pChannel = new ThrowingChannel;
	const LogTo logTo(Poco::Logger::get(params.loggerName), pChannel, Poco::Message::PRIO_DEBUG);
	Endpoint endpoint(server, params);
	const std::string list = request(Id(1), "tools/list");
	assertEqual(405, endpoint.send(HTTPRequest::HTTP_GET, NameValueCollection(), "").status);
	Answer answer = endpoint.post(list, headersOf("tools/call"));
	assertEqual(400, answer.status);
	assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), answer.code());
	assertEqual(413, endpoint.postBytes(list + std::string(params.maxMessageSize, ' '), headersOf("tools/list")).status);

	Endpoint decoding(server, params, true);
	answer = decoding.post(list, headersOf("tools/list"));
	assertEqual(500, answer.status);
	assertEqual(static_cast<int>(ErrorCode::INTERNAL_ERROR), answer.code());
	assertEqual(4, pChannel->refused());
}


void ServerTransportTest::testProgressWhenLogChannelThrows()
{
	// The transport logs that it cannot write to a client that has gone: the
	// handler that reports its progress meanwhile goes on.
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.loggerName = "ServerTransportTest.ProgressWhenLogChannelThrows";
	const Poco::AutoPtr<ThrowingChannel> pChannel = new ThrowingChannel;
	const LogTo logTo(Poco::Logger::get(params.loggerName), pChannel, Poco::Message::PRIO_DEBUG);
	Poco::Event started;
	Poco::Event ended;
	std::atomic<bool> threw{false};
	Tool steps;
	steps.name = "steps";
	steps.handler = [&pChannel, &started, &ended, &threw](const Object::Ptr&, const RequestContext& context)
	{
		started.set();
		try
		{
			const Poco::Clock since;
			double step = 0;
			while (pChannel->refused() == 0 && !since.isElapsed(MAX_WAIT))
			{
				context.progress(++step);
				Poco::Thread::yield();
			}
		}
		catch (...)
		{
			threw = true;
		}
		ended.set();
		return ToolResult();
	};
	server.registerTool(steps);
	Endpoint endpoint(server, params);
	{
		const std::string bytes = bytesOf(workRequest(Id(1), std::string("token"), "{\"name\":\"steps\"}"), headersOf("tools/call", "steps"));
		Poco::Net::StreamSocket socket(Poco::Net::SocketAddress("127.0.0.1", Poco::URI(endpoint.url()).getPort()));
		socket.sendBytes(bytes.data(), static_cast<int>(bytes.size()));
		assertTrue(started.tryWait(MAX_WAIT_MILLISECONDS));
		socket.close();
	}
	assertTrue(ended.tryWait(15000));
	assertTrue(!threw);
	assertTrue(pChannel->refused() > 0);
}


void ServerTransportTest::testContext()
{
	Server server;
	buildServer(server);
	Tool whoami;
	whoami.name = "whoami";
	whoami.handler = [](const Object::Ptr&, const RequestContext& context)
	{
		ToolResult result;
		result.addText(context.identity.principal + "/" + context.clientInfo.name);
		return result;
	};
	server.registerTool(whoami);
	const ServerTransport transport;
	// A host that signs its callers in passes their identity.
	Endpoint endpoint([&server, &transport](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
		{
			RequestContext context;
			context.identity.principal = request.get("X-User", "");
			context.identity.authenticated = true;
			transport.handle(server, request, response, context);
		});

	Object::Ptr pParams = parse("{\"name\":\"whoami\"}");
	Object::Ptr pMeta = meta();
	pMeta->set(Poco::AI::MCP::META_CLIENT_INFO, parse("{\"name\":\"tester\",\"version\":\"1\"}"));
	pParams->set("_meta", pMeta);
	NameValueCollection headers = headersOf("tools/call", "whoami");
	headers.set("X-User", "alice");
	const Answer answer = endpoint.post(Poco::AI::MCP::serialize(Poco::AI::MCP::Request::make(Id(1), "tools/call", pParams)), headers);
	assertEqual(200, answer.status);
	assertEqual(std::string("alice/tester"), firstText(answer.message()));
}


void ServerTransportTest::testBodyReadByHost()
{
	Server server;
	buildServer(server);
	ServerTransport::Params params;
	params.maxMessageSize = 200;
	const ServerTransport transport(params);
	Endpoint endpoint([&server, &transport](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
		{
			std::string body;
			Poco::StreamCopier::copyToString(request.stream(), body);
			transport.send(transport.answer(server, request, body), response);
		});

	assertEqual(200, endpoint.post(request(Id(1), "tools/list"), headersOf("tools/list")).status);
	// The host has read the body: the connection can go on.
	const Answer answer = endpoint.post(request(Id(1), "tools/list", "{\"padding\":\"" + std::string(200, 'x') + "\"}"), headersOf("tools/list"));
	assertEqual(413, answer.status);
	assertTrue(!answer.headers.has("Connection") || answer.headers.get("Connection") != "close");
}


void ServerTransportTest::testUnavailable()
{
	const ServerTransport::Reply reply = ServerTransport::unavailable();
	assertEqual(static_cast<int>(HTTPResponse::HTTP_SERVICE_UNAVAILABLE), static_cast<int>(reply.status));
	assertEqual(static_cast<int>(ErrorCode::INTERNAL_ERROR), reply.message->getObject("error")->getValue<int>("code"));
	assertTrue(!reply.message->has("id"));

	const ServerTransport transport;
	Endpoint endpoint([&transport](Poco::Net::HTTPServerRequest&, Poco::Net::HTTPServerResponse& response)
		{
			transport.send(ServerTransport::unavailable(), response);
		});
	const Answer answer = endpoint.post(request(Id(1), "tools/list"), headersOf("tools/list"));
	assertEqual(503, answer.status);
	assertEqual(std::string("application/json"), answer.headers.get("Content-Type"));
	assertEqual(static_cast<int>(ErrorCode::INTERNAL_ERROR), answer.code());
}


void ServerTransportTest::testEndpointPath()
{
	Server server;
	buildServer(server);
	Endpoint endpoint(server);
	const std::string body = request(Id(1), "tools/list");
	const NameValueCollection headers = headersOf("tools/list");

	assertEqual(200, endpoint.send(HTTPRequest::HTTP_POST, headers, body, "/mcp").status);
	assertEqual(200, endpoint.send(HTTPRequest::HTTP_POST, headers, body, "/mcp?session=none").status);
	assertEqual(404, endpoint.send(HTTPRequest::HTTP_POST, headers, body, "/mcp/").status);
	assertEqual(404, endpoint.send(HTTPRequest::HTTP_POST, headers, body, "/other").status);
	assertEqual(404, endpoint.send(HTTPRequest::HTTP_GET, NameValueCollection(), "", "/").status);
}


void ServerTransportTest::testClientRoundTrip()
{
	Server server;
	buildServer(server);
	server.registerTool("m\xC3\xA9t\xC3\xA9o", "", parse(
		"{\"type\":\"object\",\"properties\":{"
		"\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"},"
		"\"count\":{\"type\":\"integer\",\"x-mcp-header\":\"Count\"},"
		"\"nested\":{\"type\":\"object\",\"properties\":{\"zone\":{\"type\":\"string\",\"x-mcp-header\":\"Zone\"}}}}}"), echo);
	Endpoint endpoint(server);

	// The headers the client sends are the ones the transport checks: a name
	// and values in the base64 form among them.
	HTTPClient client{Poco::URI(endpoint.url())};
	assertEqual(std::string("transport-server"), client.discover().serverInfo.name);
	assertEqual(2u, static_cast<unsigned>(client.listTools().size()));
	const Object::Ptr pArgs = parse("{\"message\":\"sunny\",\"region\":\" padded \",\"count\":7,\"nested\":{\"zone\":\"z\\u00fcrich\\nnorth\"}}");
	ToolResult result = client.callTool("m\xC3\xA9t\xC3\xA9o", pArgs);
	assertEqual(std::string("sunny"), result.content().getObject(0)->getValue<std::string>("text"));
	// So are those of an object in the arguments that is held by value.
	Object::Ptr pByValue = new Object(*pArgs);
	pByValue->set("nested", *pArgs->getObject("nested"));
	result = client.callTool("m\xC3\xA9t\xC3\xA9o", pByValue);
	assertEqual(std::string("sunny"), result.content().getObject(0)->getValue<std::string>("text"));
	Object::Ptr pParams = new Object;
	pParams->set("name", "m\xC3\xA9t\xC3\xA9o");
	pParams->set("arguments", *pArgs);
	result = ToolResult::fromObject(client.call("tools/call", pParams));
	assertEqual(std::string("sunny"), result.content().getObject(0)->getValue<std::string>("text"));
	try
	{
		static_cast<void>(client.call("logging/setLevel"));
		fail("an unknown method must throw");
	}
	catch (const Poco::AI::MCP::MCPException& exc)
	{
		assertEqual(static_cast<int>(ErrorCode::METHOD_NOT_FOUND), exc.code());
	}
}


void ServerTransportTest::testConcurrentRequests()
{
	Server server;
	buildServer(server);
	server.registerTool("route", "", parse("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"}}}"), echo);
	Endpoint endpoint(server);
	const std::string url = endpoint.url();

	// Tools are registered while the calls run, so that the locks of the
	// server are exercised under TSan too.
	std::atomic<bool> calling{true};
	std::thread registrar([&server, &calling]()
	{
		int round = 0;
		while (calling.load())
		{
			server.registerTool("route", "", parse("{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"}}}"), echo);
			server.registerTool("extra-" + std::to_string(round++ % 10), "", nullptr, echo);
			Poco::Thread::yield();
		}
	});
	std::atomic<int> failures{0};
	std::vector<std::unique_ptr<Caller>> callers;
	std::vector<std::unique_ptr<Poco::Thread>> threads;
	for (int i = 0; i < 8; ++i)
	{
		callers.push_back(std::make_unique<Caller>(url, i, failures));
		threads.push_back(std::make_unique<Poco::Thread>());
		threads.back()->start(*callers.back());
	}
	for (const auto& pThread: threads) pThread->join();
	calling = false;
	registrar.join();
	assertEqual(0, failures.load());
}


void ServerTransportTest::setUp()
{
}


void ServerTransportTest::tearDown()
{
}


CppUnit::Test* ServerTransportTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ServerTransportTest");

	CppUnit_addTest(pSuite, ServerTransportTest, testMethods);
	CppUnit_addTest(pSuite, ServerTransportTest, testOrigin);
	CppUnit_addTest(pSuite, ServerTransportTest, testContentType);
	CppUnit_addTest(pSuite, ServerTransportTest, testAccept);
	CppUnit_addTest(pSuite, ServerTransportTest, testAcceptOnSeveralLines);
	CppUnit_addTest(pSuite, ServerTransportTest, testBodyLimit);
	CppUnit_addTest(pSuite, ServerTransportTest, testLargestBodyLimit);
	CppUnit_addTest(pSuite, ServerTransportTest, testValueLimit);
	CppUnit_addTest(pSuite, ServerTransportTest, testMalformedBodies);
	CppUnit_addTest(pSuite, ServerTransportTest, testNotifications);
	CppUnit_addTest(pSuite, ServerTransportTest, testStandardHeaders);
	CppUnit_addTest(pSuite, ServerTransportTest, testNameHeader);
	CppUnit_addTest(pSuite, ServerTransportTest, testRepeatedHeaders);
	CppUnit_addTest(pSuite, ServerTransportTest, testClientGoneCancels);
	CppUnit_addTest(pSuite, ServerTransportTest, testStopCancels);
	CppUnit_addTest(pSuite, ServerTransportTest, testClientGoneBehindRequest);
	CppUnit_addTest(pSuite, ServerTransportTest, testClientGoneCancelsOverTLS);
	CppUnit_addTest(pSuite, ServerTransportTest, testStopCancelsOverTLS);
	CppUnit_addTest(pSuite, ServerTransportTest, testBodyBrokeOff);
	CppUnit_addTest(pSuite, ServerTransportTest, testBodyCannotBeRead);
	CppUnit_addTest(pSuite, ServerTransportTest, testParamHeaders);
	CppUnit_addTest(pSuite, ServerTransportTest, testParamWithoutHeaderForm);
	CppUnit_addTest(pSuite, ServerTransportTest, testLongParamValues);
	CppUnit_addTest(pSuite, ServerTransportTest, testEncodedWords);
	CppUnit_addTest(pSuite, ServerTransportTest, testDecodedHeadersRefused);
	CppUnit_addTest(pSuite, ServerTransportTest, testMismatchLogEscapesHeaderName);
	CppUnit_addTest(pSuite, ServerTransportTest, testOtherRevisions);
	CppUnit_addTest(pSuite, ServerTransportTest, testReplyStatus);
	CppUnit_addTest(pSuite, ServerTransportTest, testErrorTexts);
	CppUnit_addTest(pSuite, ServerTransportTest, testEventStream);
	CppUnit_addTest(pSuite, ServerTransportTest, testEventStreamNotOpened);
	CppUnit_addTest(pSuite, ServerTransportTest, testEventStreamCarriesErrors);
	CppUnit_addTest(pSuite, ServerTransportTest, testReplyWithoutJSONForm);
	CppUnit_addTest(pSuite, ServerTransportTest, testEventStreamReplyWithoutJSONForm);
	CppUnit_addTest(pSuite, ServerTransportTest, testNotificationWithoutJSONForm);
	CppUnit_addTest(pSuite, ServerTransportTest, testNotificationsOfTheHost);
	CppUnit_addTest(pSuite, ServerTransportTest, testSubscription);
	CppUnit_addTest(pSuite, ServerTransportTest, testSubscriptionClosedByServer);
	CppUnit_addTest(pSuite, ServerTransportTest, testSubscriptionKeepAlive);
	CppUnit_addTest(pSuite, ServerTransportTest, testLongestKeepAlive);
	CppUnit_addTest(pSuite, ServerTransportTest, testSubscriberMustAcknowledge);
	CppUnit_addTest(pSuite, ServerTransportTest, testSubscriberMustAcknowledgeInSeconds);
	CppUnit_addTest(pSuite, ServerTransportTest, testSubscriberGoneOverTLS);
	CppUnit_addTest(pSuite, ServerTransportTest, testHalfCloseOfSubscriber);
	CppUnit_addTest(pSuite, ServerTransportTest, testHalfCloseOfSubscriberOverTLS);
	CppUnit_addTest(pSuite, ServerTransportTest, testHalfCloseOfCallerOverTLS);
	CppUnit_addTest(pSuite, ServerTransportTest, testSubscriptionRefused);
	CppUnit_addTest(pSuite, ServerTransportTest, testSubscriptionsSwitchedOff);
	CppUnit_addTest(pSuite, ServerTransportTest, testSubscriptionOfFailingHost);
	CppUnit_addTest(pSuite, ServerTransportTest, testSubscriptionOfSlowClient);
	CppUnit_addTest(pSuite, ServerTransportTest, testSubscriptionEndsWhenLogChannelThrows);
	CppUnit_addTest(pSuite, ServerTransportTest, testKeepAliveRefused);
	CppUnit_addTest(pSuite, ServerTransportTest, testOtherListenErrorIsNot503);
	CppUnit_addTest(pSuite, ServerTransportTest, testClientLeavesDuringProgress);
	CppUnit_addTest(pSuite, ServerTransportTest, testFailedWriteCancelsOverTLS);
	CppUnit_addTest(pSuite, ServerTransportTest, testRepliesWhenLogChannelThrows);
	CppUnit_addTest(pSuite, ServerTransportTest, testProgressWhenLogChannelThrows);
	CppUnit_addTest(pSuite, ServerTransportTest, testContext);
	CppUnit_addTest(pSuite, ServerTransportTest, testBodyReadByHost);
	CppUnit_addTest(pSuite, ServerTransportTest, testUnavailable);
	CppUnit_addTest(pSuite, ServerTransportTest, testEndpointPath);
	CppUnit_addTest(pSuite, ServerTransportTest, testClientRoundTrip);
	CppUnit_addTest(pSuite, ServerTransportTest, testConcurrentRequests);

	return pSuite;
}
