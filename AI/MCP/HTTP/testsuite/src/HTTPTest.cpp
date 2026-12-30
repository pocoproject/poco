//
// HTTPTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "HTTPTest.h"
#include "TestHTTPHost.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Implementation.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/Timeout.h"
#include "Poco/AI/MCP/HTTP/HTTPClient.h"
#include "Poco/AI/MCP/HTTP/OAuthClient.h"
#include "Poco/AI/MCP/HTTP/EventStreamReader.h"
#include "Poco/AI/MCP/HTTP/Body.h"
#include "Poco/AI/MCP/HTTP/ServerTransport.h"
#include "Poco/Net/HTMLForm.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/MessageHeader.h"
#include "Poco/Net/NameValueCollection.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketStream.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/NetException.h"
#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
#include "TestTLS.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/HTTPSClientSession.h"
#include "Poco/Net/SecureServerSocket.h"
#include "Poco/Net/SecureStreamSocket.h"
#include "Poco/Bugcheck.h"
#include "Poco/Runnable.h"
#endif
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Base64Decoder.h"
#include "Poco/StreamCopier.h"
#include "Poco/URI.h"
#include "Poco/Exception.h"
#include "Poco/AutoPtr.h"
#include "Poco/Channel.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include "Poco/Mutex.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Thread.h"
#include "Poco/Event.h"
#include "Poco/Clock.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include <atomic>
#include <chrono>
#include <iostream>
#include <istream>
#include <limits>
#include <memory>
#include <functional>
#include <ios>
#include <ostream>
#include <sstream>
#include <streambuf>
#include <string>
#include <algorithm>
#include <typeinfo>
#include <vector>


using Poco::AI::MCP::Server;
using Poco::AI::MCP::ToolResult;
using Poco::AI::MCP::Tool;
using Poco::AI::MCP::MCPException;
using ErrorCode = Poco::AI::MCP::Response::ErrorCode;
using Poco::AI::MCP::RequestContext;
using Poco::AI::MCP::HTTP::HTTPClient;
using Poco::AI::MCP::HTTP::OAuthClient;
using Poco::AI::MCP::HTTP::EventStreamReader;
using Poco::AI::MCP::HTTP::ServerTransport;
using SessionFactory = Poco::AI::MCP::HTTP::HTTPClient::SessionFactory;
using Poco::JSON::Object;
using Poco::JSON::Array;
using namespace std::chrono_literals;


namespace
{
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
		info.name = "http-server";
		info.version = "1.0.0";
		server.setServerInfo(info);
		server.registerTool("echo", "Echo back the message.", nullptr, echo);
	}


	void registerTool(Server& server, const std::string& name, const std::string& schema)
	{
		server.registerTool(name, "", parse(schema), echo);
	}


	[[nodiscard]] std::string toolEntry(const std::string& name, const std::string& schema)
		/// A tools/list entry.
	{
		Object::Ptr pTool = new Object;
		pTool->set("name", name);
		pTool->set("inputSchema", parse(schema));
		std::ostringstream text;
		pTool->stringify(text);
		return text.str();
	}


	[[nodiscard]] std::string firstText(const ToolResult& result)
	{
		return result.content().getObject(0)->getValue<std::string>("text");
	}


	[[nodiscard]] std::string decoded(const std::string& received)
		/// Decodes the base64 form of a header value the host received; fails
		/// on a plain one.
	{
		const std::string prefix("=?base64?");
		if (!received.starts_with(prefix) || received.size() < prefix.size() + 2 || !received.ends_with("?="))
		{
			return "(not encoded) " + received;
		}
		std::istringstream encoded(received.substr(prefix.size(), received.size() - prefix.size() - 2));
		Poco::Base64Decoder decoder(encoded);
		std::string text;
		Poco::StreamCopier::copyToString(decoder, text);
		return text;
	}


	[[nodiscard]] Object::Ptr args(const std::string& json)
	{
		return parse(json);
	}


	class CapturingChannel: public Poco::Channel
		/// Keeps the text of the messages logged through it.
	{
	public:
		void log(const Poco::Message& message) override;

		[[nodiscard]] std::string text() const;

	private:
		mutable Poco::FastMutex _mutex;
		std::string _text;
	};


	void CapturingChannel::log(const Poco::Message& message)
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		_text += message.getText() + "\n";
	}


	std::string CapturingChannel::text() const
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		return _text;
	}


	class FailingChannel: public Poco::Channel
		/// A log that cannot be written.
	{
	public:
		void log(const Poco::Message& message) override;
	};


	void FailingChannel::log(const Poco::Message&)
	{
		throw Poco::WriteFileException("the log cannot be written");
	}


	class TrickleBuffer: public std::streambuf
		/// Hands out its text a few bytes at a time: what it has buffered, and
		/// so in_avail(), is never more.
	{
	public:
		TrickleBuffer() = delete;
		TrickleBuffer(const std::string& text, std::size_t piece);

	protected:
		[[nodiscard]] int_type underflow() override;

	private:
		std::string _text;
		std::size_t _piece;
		std::size_t _offset = 0;
	};


	TrickleBuffer::TrickleBuffer(const std::string& text, std::size_t piece):
		_text(text),
		_piece(piece)
	{
	}


	TrickleBuffer::int_type TrickleBuffer::underflow()
	{
		if (gptr() != nullptr && gptr() < egptr()) return traits_type::to_int_type(*gptr());
		if (_offset >= _text.size()) return traits_type::eof();
		const std::size_t n = std::min(_piece, _text.size() - _offset);
		char* pBegin = &_text[_offset];
		setg(pBegin, pBegin, pBegin + n);
		_offset += n;
		return traits_type::to_int_type(*gptr());
	}


	[[nodiscard]] std::vector<std::string> events(const std::string& stream, bool& cut, std::size_t piece = 0)
		/// The data of the events in stream, read as a whole, or in pieces of
		/// that many bytes.
	{
		std::istringstream whole(stream);
		TrickleBuffer trickle(stream, piece > 0 ? piece : 1);
		std::istream pieces(&trickle);
		EventStreamReader reader(piece > 0 ? pieces : static_cast<std::istream&>(whole), 64);
		std::vector<std::string> result;
		EventStreamReader::Event event;
		while (reader.next(event)) result.push_back(event.type + "|" + event.data);
		cut = reader.cut();
		return result;
	}


	constexpr std::chrono::seconds LONG_TIMEOUT{10};
		/// The timeout of a call that must not wait for it.
	constexpr std::chrono::milliseconds SHORT_TIMEOUT{300};
		/// The timeout of a call that has to end with it.
	constexpr std::chrono::milliseconds TRICKLE_TIMEOUT{600};
		/// The timeout of a call that has to end with it while its answer
		/// stalls or trickles in.
	constexpr Poco::Timespan::TimeDiff NEAR_TIMEOUT = 3*Poco::Timespan::SECONDS;
		/// The most that a call takes which ends near its timeout, in
		/// microseconds.
	constexpr long IDLE_MILLISECONDS = 300;
		/// How long a client sends nothing, so that the connection of its
		/// briefSession() is over.


	void sendObject(Poco::Net::HTTPServerResponse& response, Poco::Net::HTTPResponse::HTTPStatus status, const std::string& json)
	{
		response.setStatusAndReason(status);
		response.setContentType("application/json");
		response.sendBuffer(json.data(), json.size());
	}


	void answerAndReset(Poco::Net::HTTPServerRequest& request, const std::string& answer)
		/// Closes the connection after the answer, with a part of the request
		/// unread: what ends the answer is a reset.
	{
		Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
		socket.sendBytes(answer.data(), static_cast<int>(answer.size()));
		socket.poll(Poco::Timespan(1, 0), Poco::Net::Socket::SELECT_READ);
		socket.close();
	}


	[[nodiscard]] bool refuseExpiredToken(const std::string& base, bool withLength, Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
		/// Stands in for an endpoint that takes the token "good" only, and
		/// refuses a request with another one before it has read the body, and
		/// for its authorization server, which issues that token for the
		/// refresh token "r1". Returns false for a request with the token.
	{
		const std::string path = request.getURI();
		if (path == "/mcp")
		{
			if (request.get("Authorization", "") == "Bearer good") return false;
			if (withLength)
			{
				response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_UNAUTHORIZED);
				response.set("WWW-Authenticate", "Bearer error=\"invalid_token\"");
				response.setContentLength(0);
				response.send();
			}
			else answerAndReset(request, "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Bearer error=\"invalid_token\"\r\n\r\nThe token has expired");
		}
		else if (path == "/.well-known/oauth-protected-resource/mcp")
		{
			sendObject(response, Poco::Net::HTTPResponse::HTTP_OK, "{\"resource\":\"" + base + "/mcp\",\"authorization_servers\":[\"" + base + "\"]}");
		}
		else if (path == "/.well-known/oauth-authorization-server")
		{
			sendObject(response, Poco::Net::HTTPResponse::HTTP_OK, "{\"issuer\":\"" + base + "\",\"authorization_endpoint\":\"" + base + "/authorize\","
				"\"token_endpoint\":\"" + base + "/token\",\"response_types_supported\":[\"code\"],\"code_challenge_methods_supported\":[\"S256\"],"
				"\"token_endpoint_auth_methods_supported\":[\"none\"]}");
		}
		else if (path == "/token")
		{
			const Poco::Net::HTMLForm form(request, request.stream());
			if (form.get("grant_type", "") == "refresh_token" && form.get("refresh_token", "") == "r1" && form.get("client_id", "") == "client")
			{
				sendObject(response, Poco::Net::HTTPResponse::HTTP_OK, "{\"access_token\":\"good\",\"token_type\":\"Bearer\",\"expires_in\":3600}");
			}
			else sendObject(response, Poco::Net::HTTPResponse::HTTP_BAD_REQUEST, "{\"error\":\"invalid_grant\"}");
		}
		else
		{
			response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_NOT_FOUND);
			response.setContentLength(0);
			response.send();
		}
		return true;
	}


	[[nodiscard]] Poco::Net::StreamSocket refuseAndDetach(Poco::Net::HTTPServerRequest& request)
		/// Answers 401 to a request with an expired token, and returns its
		/// connection, on which the host then serves no other request.
	{
		Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
		const std::string answer("HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Bearer error=\"invalid_token\"\r\nContent-Length: 0\r\n\r\n");
		socket.sendBytes(answer.data(), static_cast<int>(answer.size()));
		return socket;
	}


	[[nodiscard]] std::shared_ptr<OAuthClient> withExpiredToken(const std::string& base, const SessionFactory& sessionFactory = SessionFactory())
		/// An OAuth client that has an expired token and a refresh token, and
		/// no user to ask.
	{
		OAuthClient::Params params;
		params.redirectURI = "http://127.0.0.1:9/callback";
		params.registrations.push_back({base, "client", "", ""});
		params.sessionFactory = sessionFactory;
		auto pOAuth = std::make_shared<OAuthClient>(Poco::URI(base + "/mcp"), params, [](const std::string&) -> std::string
		{
			throw Poco::IllegalStateException("nobody is there");
		});
		OAuthClient::Tokens tokens;
		tokens.accessToken = "expired";
		tokens.refreshToken = "r1";
		tokens.issuer = base;
		pOAuth->setTokens(tokens);
		return pOAuth;
	}


	[[nodiscard]] std::string refusalOf(HTTPClient& client, std::size_t size)
		/// The text of the HTTPException for a call with an argument of that size.
	{
		Object::Ptr pArgs = new Object;
		pArgs->set("message", std::string(size, 'x'));
		try
		{
			static_cast<void>(client.callTool("echo", pArgs));
		}
		catch (const Poco::Net::HTTPException& exc)
		{
			return exc.displayText();
		}
		return std::string();
	}


	constexpr long MAX_WAIT_MILLISECONDS = 10000;
		/// How long a host waits for the end of its test, at most.


	constexpr std::size_t LARGE_REQUEST_SIZE = 1000000;
	constexpr int SEND_BUFFER_SIZE = 65536;
		/// With a send buffer this small, a part of a large request stays
		/// with the client when the host does not read it.


	void answerInPart(Poco::Net::HTTPServerRequest& request, const std::string& answer, bool trickles = false)
		/// Reads the request, sends an answer without its end, and keeps the
		/// connection until the client ends it, for 10 seconds at most. If
		/// trickles is true, a letter follows every 20 ms.
	{
		std::string body;
		Poco::StreamCopier::copyToString(request.stream(), body);
		Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
		socket.sendBytes(answer.data(), static_cast<int>(answer.size()));
		constexpr char LETTER = 'x';
		for (int i = 0; i < 500 && !socket.poll(Poco::Timespan(0, 20000), Poco::Net::Socket::SELECT_READ); ++i)
		{
			if (trickles) socket.sendBytes(&LETTER, 1);
		}
	}


	class WaitingSession: public Poco::Net::HTTPClientSession
		/// A session that calls a hook when a part of the body of an answer
		/// has arrived and a read is about to wait for more. The body needs a
		/// Content-Length.
	{
	public:
		using Hook = std::function<void (Poco::Net::HTTPClientSession& session)>;
			/// Called on the thread that reads, before the read.

		WaitingSession() = delete;

		WaitingSession(const Poco::URI& uri, const Hook& hook);
			/// Creates a session to the host of uri.

	protected:
		int read(char* buffer, std::streamsize length) override;

	private:
		const Hook _hook;
		bool _hasRead = false;
	};


	WaitingSession::WaitingSession(const Poco::URI& uri, const Hook& hook):
		Poco::Net::HTTPClientSession(uri.getHost(), uri.getPort()),
		_hook(hook)
	{
	}


	int WaitingSession::read(char* buffer, std::streamsize length)
	{
		if (_hasRead && !dataPending()) _hook(*this);
		const int n = Poco::Net::HTTPClientSession::read(buffer, length);
		if (n > 0) _hasRead = true;
		return n;
	}


	[[nodiscard]] std::unique_ptr<Poco::Net::HTTPClientSession> timingOut(const Poco::URI& uri)
		/// A session whose read times out when the rest of a body does not
		/// come.
	{
		return std::make_unique<WaitingSession>(uri, [](Poco::Net::HTTPClientSession& session)
		{
			session.setReceiveTimeout(Poco::Timespan(0, 50000));
		});
	}


	[[nodiscard]] std::unique_ptr<Poco::Net::HTTPClientSession> breakingOff(const Poco::URI& uri)
		/// A session whose read throws what it throws on a connection that
		/// breaks when the rest of a body does not come.
	{
		return std::make_unique<WaitingSession>(uri, [](Poco::Net::HTTPClientSession&)
		{
			throw Poco::Net::ConnectionResetException();
		});
	}


	const std::string NOT_SENT("Cannot send tools/call to the MCP endpoint within the timeout");
	const std::string NO_REPLY("No reply from the MCP endpoint to tools/call within the timeout");
		/// The texts of the TimeoutException for a call that was not sent to
		/// its end, and for one that was.


	[[nodiscard]] std::string timeoutOf(HTTPClient& client, std::size_t size = 1)
		/// The text of the TimeoutException for a call with an argument of
		/// that size.
	{
		Object::Ptr pArgs = new Object;
		pArgs->set("message", std::string(size, 'x'));
		try
		{
			static_cast<void>(client.callTool("echo", pArgs));
		}
		catch (const Poco::TimeoutException& exc)
		{
			return exc.message();
		}
		return std::string();
	}


	const Poco::Timespan OWN_TIME(3, 0);
		/// The time that a session has to connect; the requests have less.


	template <class Session>
	class PatientSession: public Session
		/// A session that gives connecting, and the TLS handshake, a time of
		/// its own.
	{
	public:
		using Session::Session;

	protected:
		void connect(const Poco::Net::SocketAddress& address) override;
	};


	template <class Session>
	void PatientSession<Session>::connect(const Poco::Net::SocketAddress& address)
	{
		this->setTimeout(OWN_TIME);
		Session::connect(address);
	}


	class SlowSession: public Poco::Net::HTTPClientSession
		/// A session that finds its host when the time of the request is over.
	{
	public:
		SlowSession() = delete;

		SlowSession(const Poco::URI& uri, bool connects);
			/// If connects is false, the host does not answer the connect.

	protected:
		void connect(const Poco::Net::SocketAddress& address) override;

	private:
		const bool _connects;
	};


	SlowSession::SlowSession(const Poco::URI& uri, bool connects):
		Poco::Net::HTTPClientSession(uri.getHost(), uri.getPort()),
		_connects(connects)
	{
	}


	void SlowSession::connect(const Poco::Net::SocketAddress& address)
	{
		Poco::Thread::sleep(static_cast<long>(2*getTimeout().totalMilliseconds()));
		if (!_connects) throw Poco::TimeoutException("connect timed out", address.toString());
		Poco::Net::HTTPClientSession::connect(address);
	}


	class CancellingSession: public Poco::Net::HTTPClientSession
		/// A session whose call is cancelled when the head of the request is
		/// out.
	{
	public:
		CancellingSession() = delete;

		CancellingSession(const Poco::URI& uri, std::atomic<bool>& isCancelled);

		std::ostream& sendRequest(Poco::Net::HTTPRequest& request) override;

	private:
		std::atomic<bool>& _isCancelled;
	};


	CancellingSession::CancellingSession(const Poco::URI& uri, std::atomic<bool>& isCancelled):
		Poco::Net::HTTPClientSession(uri.getHost(), uri.getPort()),
		_isCancelled(isCancelled)
	{
	}


	std::ostream& CancellingSession::sendRequest(Poco::Net::HTTPRequest& request)
	{
		std::ostream& stream = Poco::Net::HTTPClientSession::sendRequest(request);
		_isCancelled = true;
		return stream;
	}


	class TunnelSession: public Poco::Net::HTTPClientSession
		/// A session that has another socket each time it has connected, as
		/// in a tunnel through a proxy. The kept tunnel is closed when the
		/// second request is on its way.
	{
	public:
		TunnelSession() = delete;

		explicit TunnelSession(const Poco::URI& uri);

		std::ostream& sendRequest(Poco::Net::HTTPRequest& request) override;

	protected:
		void connect(const Poco::Net::SocketAddress& address) override;

	private:
		int _requests = 0;
	};


	TunnelSession::TunnelSession(const Poco::URI& uri):
		Poco::Net::HTTPClientSession(uri.getHost(), uri.getPort())
	{
	}


	std::ostream& TunnelSession::sendRequest(Poco::Net::HTTPRequest& request)
	{
		std::ostream& stream = Poco::Net::HTTPClientSession::sendRequest(request);
		if (++_requests == 2) socket().shutdownSend();
		return stream;
	}


	void TunnelSession::connect(const Poco::Net::SocketAddress& address)
	{
		Poco::Net::HTTPClientSession::connect(address);
		Poco::Net::StreamSocket tunnel(address);
		tunnel.setReceiveTimeout(getTimeout());
		tunnel.setSendBufferSize(SEND_BUFFER_SIZE);
		attachSocket(tunnel);
	}


	[[nodiscard]] std::unique_ptr<Poco::Net::HTTPClientSession> briefSession(const Poco::URI& uri)
		/// A session that ends its connection by itself after 200 ms without a
		/// request.
	{
		auto pSession = std::make_unique<Poco::Net::HTTPClientSession>(uri.getHost(), uri.getPort());
		pSession->setKeepAliveTimeout(Poco::Timespan(0, 200000));
		return pSession;
	}


#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	[[nodiscard]] Poco::URI secureURL(const TestHTTPHost& host)
		/// The URL of a host that was started on a TLS socket.
	{
		return Poco::URI("https://127.0.0.1:" + std::to_string(host.port()) + "/mcp");
	}


	[[nodiscard]] std::unique_ptr<Poco::Net::HTTPClientSession> secureSession(const Poco::URI& uri)
		/// A session factory for hosts with the test certificate.
	{
		Poco::Net::Context::Ptr pContext = new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", Poco::Net::Context::VERIFY_NONE);
		return std::make_unique<Poco::Net::HTTPSClientSession>(uri.getHost(), uri.getPort(), pContext);
	}


	[[nodiscard]] bool endsByAlert(Poco::Net::StreamSocket& socket)
		/// Reads until the client ends its TLS connection. Returns true if it
		/// does so with a close_notify alert.
	{
		char buffer[1024];
		int n = 0;
		do
		{
			n = socket.receiveBytes(buffer, sizeof(buffer));
		}
		while (n > 0);
		// A TCP close also reads as 0; only a close_notify alert lets
		// shutdown() return 1.
		return socket.shutdown() == 1;
	}


	void streamToFirstRequest(TestHTTPHost& host, const std::string& stream, bool& endedByAlert)
		/// Has the host answer its first request with an event stream that it
		/// does not end, and note whether the client ends that connection with
		/// a close_notify alert, which would wait for the one of the host. The
		/// result is valid when the host has ended.
	{
		host.setInterceptor([&host, stream, &endedByAlert](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse&)
		{
			if (host.requests() > 1) return false;
			Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
			const std::string answer("HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nTransfer-Encoding: chunked\r\n\r\n" + stream);
			socket.sendBytes(answer.data(), static_cast<int>(answer.size()));
			endedByAlert = endsByAlert(socket);
			return true;
		});
	}


	class TrickleServer: public Poco::Runnable
		/// An https server for one request that sends the start of an answer
		/// and then trickles a line of it that never ends, and records how
		/// the client ends the connection.
	{
	public:
		TrickleServer() = delete;
		explicit TrickleServer(const std::string& start);
		~TrickleServer() override;

		TrickleServer(const TrickleServer&) = delete;
		TrickleServer(TrickleServer&&) = delete;
		TrickleServer& operator = (const TrickleServer&) = delete;
		TrickleServer& operator = (TrickleServer&&) = delete;

		[[nodiscard]] Poco::UInt16 port() const;

		void join();
			/// Waits until the server has ended.

		[[nodiscard]] bool closedByAlert() const;
			/// Returns true if the client ended the connection with a
			/// close_notify alert. Valid after join().

		void run() override;

	private:
		[[nodiscard]] static int trickle(Poco::Net::SecureStreamSocket& socket, const std::string& start);
			/// Sends the start and then a byte at a time and reads in between
			/// until the client ends the connection. Returns the result of that
			/// read, or -1 if the client did not end it within 3 seconds.

		const std::string _start;
		Poco::Net::SecureServerSocket _listener;
		Poco::Thread _thread;
		bool _joined = false;
		bool _closedByAlert = false;
	};


	TrickleServer::TrickleServer(const std::string& start):
		_start(start),
		_listener(Poco::Net::SocketAddress("127.0.0.1", 0), 64, serverContext())
	{
		_thread.start(*this);
	}


	TrickleServer::~TrickleServer()
	{
		try
		{
			join();
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	Poco::UInt16 TrickleServer::port() const
	{
		return _listener.address().port();
	}


	void TrickleServer::join()
	{
		if (!_joined)
		{
			_thread.join();
			_joined = true;
		}
	}


	bool TrickleServer::closedByAlert() const
	{
		return _closedByAlert;
	}


	void TrickleServer::run()
	{
		const Poco::Timespan maxWait(10, 0);
		try
		{
			if (!_listener.poll(maxWait, Poco::Net::Socket::SELECT_READ)) return;
			Poco::Net::SecureStreamSocket socket(_listener.acceptConnection());
			socket.setReceiveTimeout(maxWait);
			std::string head;
			char c = 0;
			while (head.find("\r\n\r\n") == std::string::npos && socket.receiveBytes(&c, 1) == 1)
			{
				head += c;
			}
			const int n = trickle(socket, _start);
			// A TCP close also reads as 0; only a close_notify alert lets
			// shutdown() return 1.
			_closedByAlert = (n == 0 && socket.shutdown() == 1);
		}
		catch (const Poco::Exception&)
		{
			// The client has ended the connection.
		}
	}


	int TrickleServer::trickle(Poco::Net::SecureStreamSocket& socket, const std::string& start)
	{
		socket.sendBytes(start.data(), static_cast<int>(start.size()));
		constexpr char VALUE = 'v';
		const Poco::Timespan interval(0, 50000);
		const Poco::Clock started;
		char buffer[256];
		while (!started.isElapsed(3 * Poco::Clock::resolution()))
		{
			socket.sendBytes(&VALUE, 1);
			if (socket.poll(interval, Poco::Net::Socket::SELECT_READ))
			{
				const int n = socket.receiveBytes(buffer, sizeof(buffer));
				if (n <= 0) return n;
			}
		}
		return -1;
	}
#endif
}


HTTPTest::HTTPTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


HTTPTest::~HTTPTest() = default;


void HTTPTest::testRoundTrip()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.start();

	HTTPClient client{Poco::URI(host.url())};
	assertEqual(std::string("http-server"), client.discover().serverInfo.name);
	std::vector<Tool> tools = client.listTools();
	assertEqual(1u, static_cast<unsigned>(tools.size()));
	assertEqual(std::string("hello"), firstText(client.callTool("echo", args("{\"message\":\"hello\"}"))));
	assertEqual(3, host.requests());
}


void HTTPTest::testStandardHeaders()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.start();
	HTTPClient client{Poco::URI(host.url())};

	static_cast<void>(client.listTools());
	Poco::Net::NameValueCollection headers = host.lastHeaders();
	assertEqual(std::string(Poco::AI::MCP::PROTOCOL_VERSION), headers.get("MCP-Protocol-Version"));
	assertEqual(std::string("tools/list"), headers.get("Mcp-Method"));
	assertTrue(!headers.has("Mcp-Name"));
	assertTrue(!headers.has("Mcp-Session-Id"));
	assertTrue(headers.get("Accept").find("application/json") != std::string::npos);
	assertTrue(headers.get("Accept").find("text/event-stream") != std::string::npos);

	static_cast<void>(client.callTool("echo", args("{\"message\":\"x\"}")));
	headers = host.lastHeaders();
	assertEqual(std::string("tools/call"), headers.get("Mcp-Method"));
	assertEqual(std::string("echo"), headers.get("Mcp-Name"));
}


void HTTPTest::testParamHeaders()
{
	Server server;
	buildServer(server);
	registerTool(server, "route",
		"{\"type\":\"object\",\"properties\":{"
		"\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"},"
		"\"count\":{\"type\":\"integer\",\"x-mcp-header\":\"Count\"},"
		"\"verbose\":{\"type\":\"boolean\",\"x-mcp-header\":\"Verbose\"},"
		"\"note\":{\"type\":\"string\",\"x-mcp-header\":\"Note\"},"
		"\"absent\":{\"type\":\"string\",\"x-mcp-header\":\"Absent\"},"
		"\"nested\":{\"type\":\"object\",\"properties\":{\"zone\":{\"type\":\"string\",\"x-mcp-header\":\"Zone\"}}}}}");
	TestHTTPHost host(server);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	assertEqual(2u, static_cast<unsigned>(client.listTools().size()));

	static_cast<void>(client.callTool("route", args("{\"region\":\"us-west1\",\"count\":42,\"verbose\":true,\"note\":null,\"nested\":{\"zone\":\"b\"}}")));
	Poco::Net::NameValueCollection headers = host.lastHeaders();
	assertEqual(std::string("us-west1"), headers.get("Mcp-Param-Region"));
	assertEqual(std::string("42"), headers.get("Mcp-Param-Count"));
	assertEqual(std::string("true"), headers.get("Mcp-Param-Verbose"));
	assertEqual(std::string("b"), headers.get("Mcp-Param-Zone"));
	// A null or missing value sends no header.
	assertTrue(!headers.has("Mcp-Param-Note"));
	assertTrue(!headers.has("Mcp-Param-Absent"));

	// The longest name an annotation can have is one that a server reads.
	const std::string longest(Tool::MAX_ANNOTATION_NAME, 'N');
	registerTool(server, "longest", "{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"" + longest + "\"}}}");
	assertEqual(static_cast<std::size_t>(3), client.listTools().size());
	static_cast<void>(client.callTool("longest", args("{\"region\":\"us-west1\"}")));
	assertEqual(std::string("us-west1"), host.lastHeaders().get("Mcp-Param-" + longest));
}


void HTTPTest::testUnsafeValuesEncoded()
{
	Server server;
	buildServer(server);
	registerTool(server, "m\xC3\xA9t\xC3\xA9o", "{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\",\"x-mcp-header\":\"Text\"}}}");
	TestHTTPHost host(server);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	static_cast<void>(client.listTools());

	// A name that is not ASCII travels in the base64 form; the host checks it against the body.
	assertEqual(std::string("ok"), firstText(client.callTool("m\xC3\xA9t\xC3\xA9o", args("{\"message\":\"ok\",\"text\":\" padded \"}"))));
	Poco::Net::NameValueCollection headers = host.lastHeaders();
	assertEqual(std::string("m\xC3\xA9t\xC3\xA9o"), decoded(headers.get("Mcp-Name")));
	assertEqual(std::string(" padded "), decoded(headers.get("Mcp-Param-Text")));

	static_cast<void>(client.callTool("m\xC3\xA9t\xC3\xA9o", args("{\"text\":\"line1\\nline2\"}")));
	assertEqual(std::string("line1\nline2"), decoded(host.lastHeaders().get("Mcp-Param-Text")));

	static_cast<void>(client.callTool("m\xC3\xA9t\xC3\xA9o", args("{\"text\":\"=?base64?literal?=\"}")));
	assertEqual(std::string("=?base64?literal?="), decoded(host.lastHeaders().get("Mcp-Param-Text")));

	// A value that is not well-formed UTF-8 is repaired in the header as in the
	// body, so that the two agree.
	Object::Ptr pIllFormed = args("{\"message\":\"ok\"}");
	pIllFormed->set("text", std::string("caf\xE9"));
	assertEqual(std::string("ok"), firstText(client.callTool("m\xC3\xA9t\xC3\xA9o", pIllFormed)));
	assertEqual(std::string("caf\xEF\xBF\xBD"), decoded(host.lastHeaders().get("Mcp-Param-Text")));

	// The shortest value that starts and ends like the base64 form, where the
	// two overlap, is encoded too.
	static_cast<void>(client.callTool("m\xC3\xA9t\xC3\xA9o", args("{\"text\":\"=?base64?=\"}")));
	assertEqual(std::string("=?base64?="), decoded(host.lastHeaders().get("Mcp-Param-Text")));

	static_cast<void>(client.callTool("m\xC3\xA9t\xC3\xA9o", args("{\"text\":\"plain value\"}")));
	assertEqual(std::string("plain value"), host.lastHeaders().get("Mcp-Param-Text"));

	// "=?" anywhere, where an RFC 2047 encoded word would start, and a value
	// that looks like the base64 form without its "=?", travel encoded and
	// arrive as they were.
	for (const std::string& text: {std::string("a=?b"), std::string("=?UTF-8?B?ZWNobw==?="), std::string("base64?aGVsbG8=?=")})
	{
		assertEqual(std::string("ok"), firstText(client.callTool("m\xC3\xA9t\xC3\xA9o", args("{\"message\":\"ok\",\"text\":\"" + text + "\"}"))));
		assertEqual(text, decoded(host.lastHeaders().get("Mcp-Param-Text")));
	}

	// A resource URI with "=?" in it.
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
	const std::vector<Poco::AI::MCP::ResourceContents> contents = client.readResource("db://t?filter=?x");
	assertEqual(static_cast<std::size_t>(1), contents.size());
	assertEqual(std::string("db://t?filter=?x"), decoded(host.lastHeaders().get("Mcp-Name")));
}


void HTTPTest::testLongParamValues()
{
	// A header value is at most as long as the HTTP server reads it. An
	// argument that needs a longer one goes without its header, and the
	// server says what is wrong.
	Server server;
	buildServer(server);
	registerTool(server, "search", "{\"type\":\"object\",\"properties\":{\"query\":{\"type\":\"string\",\"x-mcp-header\":\"Query\"}}}");
	TestHTTPHost host(server);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	static_cast<void>(client.listTools());
	const auto search = [&client](const std::string& query)
	{
		Object::Ptr pArguments = args("{\"message\":\"found\"}");
		pArguments->set("query", query);
		return client.callTool("search", pArguments);
	};

	const std::size_t limit = static_cast<std::size_t>(Poco::Net::MessageHeader().getValueLengthLimit());
	const std::string longest(limit, 'q');
	assertEqual(std::string("found"), firstText(search(longest)));
	assertEqual(longest, host.lastHeaders().get("Mcp-Param-Query"));

	// The base64 form has four characters for three bytes, besides its
	// beginning and its end.
	const std::size_t frame = std::string("=?base64?" "?=").size();
	const std::string longestLines((limit - frame)/4*3, '\n');
	assertEqual(std::string("found"), firstText(search(longestLines)));
	assertEqual(longestLines, decoded(host.lastHeaders().get("Mcp-Param-Query")));

	for (const std::string& query: {longest + "q", longestLines + "\n"})
	{
		try
		{
			search(query);
			fail("an argument that no header can carry must be refused");
		}
		catch (const MCPException& exc)
		{
			assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), exc.code());
			assertMessageEqual("Header mismatch: the Mcp-Param-Query header cannot carry the argument", exc.message());
		}
		assertTrue(!host.lastHeaders().has("Mcp-Param-Query"));
	}
}


void HTTPTest::testInvalidAnnotationsDropped()
{
	Server server;
	buildServer(server);
	registerTool(server, "good", "{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"A\"}}}");
	// Tools another server may list, which this one would not take.
	TestHTTPHost host(server);
	host.addListedTool(toolEntry("number", "{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"number\",\"x-mcp-header\":\"N\"}}}"));
	host.addListedTool(toolEntry("in-items", "{\"type\":\"object\",\"properties\":{\"list\":{\"type\":\"array\",\"items\":{\"type\":\"string\",\"x-mcp-header\":\"Item\"}}}}"));
	host.addListedTool(toolEntry("in-oneof", "{\"type\":\"object\",\"oneOf\":[{\"properties\":{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"A\"}}}]}"));
	host.addListedTool(toolEntry("twice", "{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"Name\"},\"b\":{\"type\":\"string\",\"x-mcp-header\":\"name\"}}}"));
	host.addListedTool(toolEntry("bad-name", "{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"Bad Name\"}}}"));
	host.addListedTool(toolEntry("long-name", "{\"type\":\"object\",\"properties\":{\"a\":{\"type\":\"string\",\"x-mcp-header\":\"" + std::string(Tool::MAX_ANNOTATION_NAME + 1, 'N') + "\"}}}"));
	host.addListedTool(toolEntry("at-root", "{\"type\":\"object\",\"x-mcp-header\":\"Root\"}"));
	host.start();
	HTTPClient client{Poco::URI(host.url())};

	std::vector<Tool> tools = client.listTools();
	assertEqual(2u, static_cast<unsigned>(tools.size()));
	assertEqual(std::string("echo"), tools[0].name);
	assertEqual(std::string("good"), tools[1].name);
}


void HTTPTest::testErrorReplies()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.start();
	HTTPClient client{Poco::URI(host.url())};

	// An unknown tool: a JSON-RPC error in a 200.
	try
	{
		static_cast<void>(client.callTool("missing"));
		fail("an unknown tool must throw");
	}
	catch (const MCPException& exc)
	{
		assertEqual(static_cast<int>(ErrorCode::INVALID_PARAMS), exc.code());
	}

	// An unknown method: a JSON-RPC error in a 404.
	try
	{
		static_cast<void>(client.call("subscriptions/listen"));
		fail("an unknown method must throw");
	}
	catch (const MCPException& exc)
	{
		assertEqual(static_cast<int>(ErrorCode::METHOD_NOT_FOUND), exc.code());
	}

	// The client still works.
	assertEqual(std::string("still"), firstText(client.callTool("echo", args("{\"message\":\"still\"}"))));
}


void HTTPTest::testHttpStatus()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_HTML_502);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	try
	{
		static_cast<void>(client.listTools());
		fail("an HTML 502 must throw");
	}
	catch (const Poco::Net::HTTPException& exc)
	{
		assertTrue(exc.displayText().find("502") != std::string::npos);
		assertTrue(exc.displayText().find("Bad Gateway") != std::string::npos);
	}
}


void HTTPTest::testForbiddenWithErrorBody()
{
	// A 403 without insufficient_scope gets no token, with or without an OAuth client.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_FORBIDDEN);
	host.start();
	int authorizations = 0;
	Poco::AI::MCP::HTTP::OAuthClient::Params params;
	params.redirectURI = "http://127.0.0.1:9/callback";
	const auto pOAuth = std::make_shared<Poco::AI::MCP::HTTP::OAuthClient>(Poco::URI(host.url()), params, [&authorizations](const std::string&)
	{
		++authorizations;
		return std::string();
	});
	for (const bool withOAuth: {false, true})
	{
		HTTPClient client{Poco::URI(host.url())};
		if (withOAuth) client.setOAuthClient(pOAuth);
		try
		{
			static_cast<void>(client.listTools());
			fail("a 403 must throw");
		}
		catch (const Poco::Net::HTTPException& exc)
		{
			assertTrue(exc.displayText().find("403") != std::string::npos);
			assertTrue(exc.displayText().find("Not for this client") != std::string::npos);
		}
	}
	assertEqual(0, authorizations);
	assertEqual(2, host.requests());
}


void HTTPTest::testLocalHostWithoutProxy()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.start();
	Poco::Net::ServerSocket proxy(Poco::Net::SocketAddress("127.0.0.1", 0));
	const Poco::UInt16 proxyPort = proxy.address().port();
	HTTPClient client(Poco::URI(host.url()),
		[proxyPort](const Poco::URI& uri)
		{
			auto pSession = std::make_unique<Poco::Net::HTTPClientSession>(uri.getHost(), uri.getPort());
			pSession->setProxy("127.0.0.1", proxyPort);
			return pSession;
		});
	client.setTimeout(2s);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	// A connection to the proxy would wait in its backlog.
	assertFalse(proxy.poll(Poco::Timespan(0), Poco::Net::Socket::SELECT_READ));
}


void HTTPTest::testEventStream()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server, TestHTTPHost::REPLY_EVENT_STREAM);
	host.start();
	HTTPClient client{Poco::URI(host.url())};

	// The stream carries a comment, a notification, another id and an event of
	// another type before the reply, whose data spans two lines.
	assertEqual(std::string("http-server"), client.discover().serverInfo.name);
	ToolResult result = client.callTool("echo", args("{\"message\":\"streamed\"}"));
	assertEqual(std::string("streamed"), firstText(result));
	assertEqual(1u, static_cast<unsigned>(client.listTools().size()));
}


void HTTPTest::testCutEventStream()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_CUT_STREAM);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	try
	{
		static_cast<void>(client.listTools());
		fail("a stream without the reply must throw");
	}
	catch (const Poco::IOException& exc)
	{
		// The end of the stream, not a failure of the connection or of HTTP.
		assertTrue(typeid(exc) == typeid(Poco::IOException));
		assertTrue(exc.message().find("ended before the reply to tools/list") != std::string::npos);
	}
	assertEqual(1, host.requests());
}


void HTTPTest::testBrokenEvent()
{
	// A message with a number beyond 64 bits cannot be parsed. It may be the
	// reply, so the call ends at once, though the stream stays open. Data
	// that is no object, which comes before it, is passed over.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_BROKEN_EVENT);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	client.setTimeout(2s);
	try
	{
		static_cast<void>(client.callTool("echo", args("{\"message\":\"x\"}")));
		fail("a message that cannot be parsed must throw");
	}
	catch (const Poco::ProtocolException& exc)
	{
		assertTrue(exc.displayText().find("25000000000000000000") != std::string::npos);
	}
	assertEqual(1, host.requests());
}


void HTTPTest::testBrokenEventOverTLS()
{
	// The call ends at once over TLS too, although the host keeps the stream
	// open.
#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	Server server;
	buildServer(server);
	bool endedByAlert = false;
	{
		TestHTTPHost host(server);
		streamToFirstRequest(host, "9\r\ndata: {\n\n\r\n", endedByAlert);
		host.start(Poco::Net::SecureServerSocket(Poco::Net::SocketAddress("127.0.0.1", 0), 64, serverContext()));
		HTTPClient client(secureURL(host), secureSession);
		client.setTimeout(LONG_TIMEOUT);
		try
		{
			static_cast<void>(client.callTool("echo", args("{\"message\":\"x\"}")));
			fail("a message that cannot be parsed must throw");
		}
		catch (const Poco::ProtocolException&)
		{
		}
	}
	assertFalse(endedByAlert);
#endif
}


void HTTPTest::testResponseLimit()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_OVERSIZED);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	client.setMaxResponseSize(16384);
	try
	{
		static_cast<void>(client.listTools());
		fail("a reply beyond the limit must throw");
	}
	catch (const Poco::DataFormatException&)
	{
	}

	TestHTTPHost streamHost(server, TestHTTPHost::REPLY_EVENT_STREAM);
	streamHost.setFault(TestHTTPHost::FAULT_OVERSIZED);
	streamHost.start();
	HTTPClient streamClient{Poco::URI(streamHost.url())};
	streamClient.setMaxResponseSize(16384);
	try
	{
		static_cast<void>(streamClient.listTools());
		fail("an event beyond the limit must throw");
	}
	catch (const Poco::DataFormatException&)
	{
	}

	// Within the limit all is well.
	HTTPClient bigClient{Poco::URI(host.url())};
	assertEqual(1u, static_cast<unsigned>(bigClient.listTools().size()));
}


void HTTPTest::testResponseValueLimit()
{
	// A reply with more values than the limit ends the request, which says
	// why, whether it is the body or comes on an event stream.
	Server server;
	buildServer(server);
	for (const auto reply: {TestHTTPHost::REPLY_JSON, TestHTTPHost::REPLY_EVENT_STREAM})
	{
		TestHTTPHost host(server, reply);
		host.start();
		HTTPClient client{Poco::URI(host.url())};
		assertEqual(Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES, client.getMaxResponseValues());
		client.setMaxResponseValues(10);
		assertEqual(static_cast<std::size_t>(10), client.getMaxResponseValues());
		try
		{
			static_cast<void>(client.listTools());
			fail("a reply with more values than the limit must throw");
		}
		catch (const Poco::ProtocolException& exc)
		{
			assertTrue(exc.message().find("Maximum number of values exceeded") != std::string::npos);
		}
		assertEqual(1, host.requests());

		client.setMaxResponseValues(0);
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	}
}


void HTTPTest::testEventAtResponseLimit()
{
	// A reply on one data line of an event stream is read when it is exactly
	// the limit, with the field name in the line, and refused when it is one
	// byte more. Each client sends the same request, which gets the same reply.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_ONE_LINE);
	host.start();
	HTTPClient sizer{Poco::URI(host.url())};
	static_cast<void>(sizer.listTools());
	const std::size_t size = host.replies().back().size();

	HTTPClient exact{Poco::URI(host.url())};
	exact.setMaxResponseSize(size);
	assertEqual(1u, static_cast<unsigned>(exact.listTools().size()));

	HTTPClient under{Poco::URI(host.url())};
	under.setMaxResponseSize(size - 1);
	try
	{
		static_cast<void>(under.listTools());
		fail("an event beyond the limit must throw");
	}
	catch (const Poco::DataFormatException&)
	{
	}
	const std::vector<std::string> replies = host.replies();
	assertEqual(3u, static_cast<unsigned>(replies.size()));
	assertTrue(replies[1] == replies[0] && replies[2] == replies[0]);
}


void HTTPTest::testTimeout()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_SLOW);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	client.setTimeout(SHORT_TIMEOUT);
	try
	{
		static_cast<void>(client.listTools());
		fail("a reply later than the timeout must throw");
	}
	catch (const Poco::TimeoutException&)
	{
	}
}


void HTTPTest::testTimeoutRange()
{
	// The longest timeout is the one that every socket takes; a longer one is
	// cut, on both sides of zero.
	using Poco::AI::MCP::Impl::timespanOf;
	constexpr std::chrono::milliseconds LONGEST(std::numeric_limits<int>::max());
	assertTrue(timespanOf(0ms) == Poco::Timespan());
	assertTrue(timespanOf(1ms) == Poco::Timespan(0, 1000));
	assertTrue(timespanOf(-1ms) == Poco::Timespan(0, -1000));
	assertTrue(timespanOf(60s) == Poco::Timespan(60, 0));
	assertTrue(timespanOf(LONGEST) == Poco::Timespan(LONGEST));
	assertTrue(timespanOf(LONGEST + 1ms) == Poco::Timespan(LONGEST));
	assertTrue(timespanOf(std::chrono::milliseconds::max()) == Poco::Timespan(LONGEST));
	assertTrue(timespanOf(std::chrono::milliseconds::min()) == Poco::Timespan(-LONGEST));
}


void HTTPTest::testLongestTimeout()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	client.setTimeout(std::chrono::milliseconds::max());
	assertTrue(client.getTimeout() == std::chrono::milliseconds::max());
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());

	// With zero or less a request is late at once.
	for (const std::chrono::milliseconds timeout: {0ms, -1ms, std::chrono::milliseconds::min()})
	{
		client.setTimeout(timeout);
		try
		{
			static_cast<void>(client.listTools());
			fail("a request without time must time out");
		}
		catch (const Poco::TimeoutException&)
		{
		}
	}
	assertEqual(1, host.requests());
}


void HTTPTest::testEventStreamDeadline()
{
	// Comments that keep coming do not keep a request alive past its timeout.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_TRICKLE);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	client.setTimeout(500ms);
	try
	{
		static_cast<void>(client.listTools());
		fail("a stream without the reply must end at the deadline");
	}
	catch (const Poco::TimeoutException&)
	{
	}
}


void HTTPTest::testCancelCall()
{
	// A cancelled call ends at once, whatever part of the answer it waits for,
	// and is not sent again. Its server sees that the client has gone.
	std::atomic<bool> isHeld{false};
	Poco::Event released;
	Server server;
	Poco::AI::MCP::Tool hold;
	hold.name = "hold";
	hold.handler = [&isHeld, &released](const Object::Ptr&, const Poco::AI::MCP::RequestContext& context)
	{
		isHeld = true;
		const Poco::Clock start;
		while (!context.isCancelled() && !start.isElapsed(10*Poco::Clock::resolution())) Poco::Thread::sleep(10);
		if (context.isCancelled()) released.set();
		return ToolResult();
	};
	server.registerTool(hold);
	server.registerTool("echo", "Echo.", nullptr, [](const Object::Ptr&) { return ToolResult().addText("x"); });

	const auto endsOnCancel = [](HTTPClient& client, const std::string& tool, const HTTPClient::CancelCheck& cancelled)
		/// Returns true if the call ends with the exception for a cancel, and
		/// soon.
	{
		const Poco::Clock start;
		try
		{
			static_cast<void>(client.callTool(tool, nullptr, cancelled));
			return false;
		}
		catch (const Poco::AI::MCP::CallCancelledException&)
		{
			return start.elapsed() < 5*Poco::Clock::resolution();
		}
	};
	{
		TestHTTPHost host(server);
		host.start();
		HTTPClient client{Poco::URI(host.url())};
		client.setTimeout(LONG_TIMEOUT);
		assertTrue(endsOnCancel(client, "hold", [&isHeld]() { return isHeld.load(); }));
		assertTrue(released.tryWait(5000));
		assertEqual(1, host.requests());
		assertEqual(1, static_cast<int>(client.callTool("echo", nullptr, []() { return false; }).content().size()));
		assertEqual(2, host.requests());
		// Cancelled before it goes out.
		assertTrue(endsOnCancel(client, "echo", []() { return true; }));
		assertEqual(2, host.requests());
	}
	// In the head of the answer, and in an event stream without an event.
	for (const TestHTTPHost::Fault fault: {TestHTTPHost::FAULT_TRICKLE_HEAD, TestHTTPHost::FAULT_TRICKLE})
	{
		TestHTTPHost host(server);
		host.setFault(fault);
		host.start();
		HTTPClient client{Poco::URI(host.url())};
		client.setTimeout(LONG_TIMEOUT);
		assertTrue(endsOnCancel(client, "echo", [&host]() { return host.requests() > 0; }));
		assertEqual(1, host.requests());
	}
}


void HTTPTest::testCancelBeforeSending()
{
	// The tool of a call that is cancelled before its request is complete does
	// not run: a cancel by the request hook or the session factory, which run
	// before the connection exists, or once the head of the request is out.
	enum class Step
	{
		HOOK,
		FACTORY,
		HEAD
	};
	std::atomic<int> runs{0};
	Server server;
	server.registerTool("count", "Counts its calls.", nullptr, [&runs](const Object::Ptr&)
	{
		++runs;
		return ToolResult();
	});
	for (const Step step: {Step::HOOK, Step::FACTORY, Step::HEAD})
	{
		TestHTTPHost host(server);
		host.start();
		std::atomic<bool> isCancelled{false};
		HTTPClient client(Poco::URI(host.url()), [step, &isCancelled](const Poco::URI& uri) -> std::unique_ptr<Poco::Net::HTTPClientSession>
		{
			if (step == Step::HEAD) return std::make_unique<CancellingSession>(uri, isCancelled);
			if (step == Step::FACTORY) isCancelled = true;
			return std::make_unique<Poco::Net::HTTPClientSession>(uri.getHost(), uri.getPort());
		});
		if (step == Step::HOOK) client.setRequestHook([&isCancelled](Poco::Net::HTTPRequest&) { isCancelled = true; });
		client.setTimeout(LONG_TIMEOUT);
		try
		{
			static_cast<void>(client.callTool("count", nullptr, [&isCancelled]() { return isCancelled.load(); }));
			fail("a cancelled call must throw");
		}
		catch (const Poco::AI::MCP::CallCancelledException&)
		{
		}
		// What the host has got, it has served by then.
		host.stop();
		assertEqual(0, runs.load());
		if (step != Step::HEAD) assertEqual(0, host.requests());
	}
}


void HTTPTest::testDeadlineOverTLS()
{
	// The deadline aborts the connection below TLS, without a close_notify
	// alert, in the head of the answer and in its body.
#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	const std::string starts[] = {
		"HTTP/1.1 200 OK\r\nX-Field: ",
		"HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nTransfer-Encoding: chunked\r\n\r\n5;"
	};
	for (const std::string& beginning: starts)
	{
		TrickleServer server(beginning);
		Poco::Net::Context::Ptr pContext = new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", Poco::Net::Context::VERIFY_NONE);
		HTTPClient client(Poco::URI("https://127.0.0.1:" + std::to_string(server.port()) + "/mcp"),
			[pContext](const Poco::URI& uri)
			{
				return std::make_unique<Poco::Net::HTTPSClientSession>(uri.getHost(), uri.getPort(), pContext);
			});
		client.setTimeout(SHORT_TIMEOUT);
		bool timedOut = false;
		const Poco::Clock start;
		try
		{
			static_cast<void>(client.callTool("echo", args("{\"message\":\"x\"}")));
		}
		catch (const Poco::TimeoutException&)
		{
			timedOut = true;
		}
		const Poco::Clock::ClockDiff elapsed = start.elapsed();
		server.join();

		assertTrue(timedOut);
		assertTrue(elapsed < 2 * Poco::Clock::resolution());
		assertFalse(server.closedByAlert());
	}
#endif
}


void HTTPTest::testKeptAfterEventStream()
{
	// An event stream that has ended with the reply, by its length or by its
	// last chunk, leaves the connection for the next request.
	for (const TestHTTPHost::Fault fault: {TestHTTPHost::FAULT_ONE_LINE, TestHTTPHost::FAULT_STREAM_ENDS})
	{
		Server server;
		buildServer(server);
		TestHTTPHost host(server);
		host.setFault(fault);
		host.start();
		HTTPClient client{Poco::URI(host.url())};
		for (int i = 0; i < 3; ++i)
		{
			assertEqual(std::string("x"), firstText(client.callTool("echo", args("{\"message\":\"x\"}"))));
		}
		assertEqual(3, host.requests());
		assertEqual(1, host.connections());
	}
}


void HTTPTest::testOpenEventStream()
{
	// The host keeps the stream open after the reply, or sends only half of
	// its end. The client returns the reply without waiting for more, and
	// takes another connection for the next request.
	for (const TestHTTPHost::Fault fault: {TestHTTPHost::FAULT_STREAM_STAYS, TestHTTPHost::FAULT_STREAM_HALF_ENDS})
	{
		Server server;
		buildServer(server);
		TestHTTPHost host(server);
		host.setFault(fault);
		host.start();
		HTTPClient client{Poco::URI(host.url())};
		client.setTimeout(LONG_TIMEOUT);
		const Poco::Clock start;
		assertEqual(std::string("one"), firstText(client.callTool("echo", args("{\"message\":\"one\"}"))));
		assertEqual(std::string("two"), firstText(client.callTool("echo", args("{\"message\":\"two\"}"))));
		assertTrue(std::chrono::microseconds(start.elapsed()) < LONG_TIMEOUT / 2);
		assertEqual(2, host.connections());
	}
}


void HTTPTest::testOpenEventStreamOverTLS()
{
	// Over TLS the client does not wait for the end of the connection either.
#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	const std::string event = "data: {\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"one\"}]}}\n\n";
	const std::string chunk = Poco::NumberFormatter::formatHex(static_cast<Poco::UInt64>(event.size())) + "\r\n" + event + "\r\n";
	for (const std::string& stream: {chunk, chunk + "0\r\n"})
	{
		Server server;
		buildServer(server);
		bool endedByAlert = false;
		{
			TestHTTPHost host(server);
			streamToFirstRequest(host, stream, endedByAlert);
			host.start(Poco::Net::SecureServerSocket(Poco::Net::SocketAddress("127.0.0.1", 0), 64, serverContext()));
			HTTPClient client(secureURL(host), secureSession);
			client.setTimeout(LONG_TIMEOUT);
			assertEqual(std::string("one"), firstText(client.callTool("echo", args("{\"message\":\"one\"}"))));
			assertEqual(std::string("two"), firstText(client.callTool("echo", args("{\"message\":\"two\"}"))));
			assertEqual(2, host.connections());
		}
		assertFalse(endedByAlert);
	}
#endif
}


void HTTPTest::testStaleKeepAlive()
{
	// The host promises to keep the connection and closes it: the client does
	// not use the closed connection again.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_STALE_KEEP_ALIVE);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	assertEqual(std::string("one"), firstText(client.callTool("echo", args("{\"message\":\"one\"}"))));
	assertEqual(1u, static_cast<unsigned>(client.listTools().size()));
	assertEqual(2, host.requests());
}


void HTTPTest::testLostAnswerNotRepeated()
{
	// The host reads the second request and closes the connection without
	// answering. A tool call may have run: it is not sent again.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_DROP_SECOND);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	assertEqual(std::string("one"), firstText(client.callTool("echo", args("{\"message\":\"one\"}"))));
	try
	{
		static_cast<void>(client.callTool("echo", args("{\"message\":\"two\"}")));
		fail("a tool call whose answer was lost must throw");
	}
	catch (const Poco::IOException&)
	{
	}
	assertEqual(2, host.requests());

	// A list changes nothing: it is sent again on a new connection.
	Server listServer;
	buildServer(listServer);
	TestHTTPHost listHost(listServer);
	listHost.setFault(TestHTTPHost::FAULT_DROP_SECOND);
	listHost.start();
	HTTPClient listClient{Poco::URI(listHost.url())};
	assertEqual(1u, static_cast<unsigned>(listClient.listTools().size()));
	assertEqual(1u, static_cast<unsigned>(listClient.listTools().size()));
	assertEqual(3, listHost.requests());
	// It goes again as a new request, with an id of its own.
	const std::vector<std::string> bodies = listHost.bodies();
	assertEqual(3u, static_cast<unsigned>(bodies.size()));
	const Object::Ptr pLost = parse(bodies[1]);
	const Object::Ptr pAgain = parse(bodies[2]);
	assertEqual(std::string("tools/list"), pAgain->getValue<std::string>("method"));
	assertTrue(pLost->get("id") != pAgain->get("id"));

	// Also when the time of the connection was over, and the lost list the
	// first request of the next one.
	Server idleServer;
	buildServer(idleServer);
	TestHTTPHost idleHost(idleServer);
	idleHost.setFault(TestHTTPHost::FAULT_DROP_SECOND);
	idleHost.start();
	HTTPClient idleClient(Poco::URI(idleHost.url()), briefSession);
	assertEqual(1u, static_cast<unsigned>(idleClient.listTools().size()));
	Poco::Thread::sleep(IDLE_MILLISECONDS);
	assertEqual(1u, static_cast<unsigned>(idleClient.listTools().size()));
	assertEqual(3, idleHost.requests());
}


void HTTPTest::testEarlyUnauthorized()
{
	// The host refuses an expired token before it has read the request, and
	// closes the connection. The client finds the 401 whether it has sent the
	// whole request or not, also one without a length, which ends with a
	// reset: it renews the token and sends the request again.
	// Not on Windows: there a reset discards what has not been read.
#if !defined(POCO_OS_FAMILY_WINDOWS)
	for (const std::size_t size: {static_cast<std::size_t>(100000), static_cast<std::size_t>(1000000)})
	{
		for (const bool withLength: {true, false})
		{
			Server server;
			buildServer(server);
			TestHTTPHost host(server);
			host.setInterceptor([&host, withLength](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
			{
				return refuseExpiredToken("http://127.0.0.1:" + std::to_string(host.port()), withLength, request, response);
			});
			host.start();
			const std::string text(size, 'x');
			Object::Ptr pArgs = new Object;
			pArgs->set("message", text);
			for (int i = 0; i < 5; ++i)
			{
				HTTPClient client{Poco::URI(host.url())};
				client.setOAuthClient(withExpiredToken("http://127.0.0.1:" + std::to_string(host.port())));
				assertTrue(firstText(client.callTool("echo", pArgs)) == text);
			}
			assertEqual(5u, static_cast<unsigned>(host.bodies().size()));
		}
	}
#endif
}


void HTTPTest::testRenewedOnAnotherConnection()
{
	// The host refuses an expired token and reads nothing more from the
	// connection, as a server that is about to close it: the request with the
	// renewed token goes out on another one.
	Server server;
	buildServer(server);
	Poco::Net::StreamSocket refused;
	TestHTTPHost host(server);
	host.setInterceptor([&host, &refused](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		if (request.getURI() != "/mcp" || request.get("Authorization", "") == "Bearer good")
		{
			return refuseExpiredToken("http://127.0.0.1:" + std::to_string(host.port()), true, request, response);
		}
		refused = refuseAndDetach(request);
		return true;
	});
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	client.setTimeout(LONG_TIMEOUT);
	client.setOAuthClient(withExpiredToken("http://127.0.0.1:" + std::to_string(host.port())));
	assertEqual(std::string("x"), firstText(client.callTool("echo", args("{\"message\":\"x\"}"))));
}


void HTTPTest::testRenewedOverTLS()
{
	// The client ends the refused connection without a close_notify alert: it
	// would wait for that of the host.
#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	Server server;
	buildServer(server);
	bool endedByAlert = false;
	{
		TestHTTPHost host(server);
		host.setInterceptor([&host, &endedByAlert](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
		{
			if (request.getURI() != "/mcp" || request.get("Authorization", "") == "Bearer good")
			{
				return refuseExpiredToken("https://127.0.0.1:" + std::to_string(host.port()), true, request, response);
			}
			Poco::Net::StreamSocket refused = refuseAndDetach(request);
			endedByAlert = endsByAlert(refused);
			return true;
		});
		host.start(Poco::Net::SecureServerSocket(Poco::Net::SocketAddress("127.0.0.1", 0), 64, serverContext()));
		HTTPClient client(secureURL(host), secureSession);
		client.setTimeout(LONG_TIMEOUT);
		client.setOAuthClient(withExpiredToken("https://127.0.0.1:" + std::to_string(host.port()), secureSession));
		assertEqual(std::string("x"), firstText(client.callTool("echo", args("{\"message\":\"x\"}"))));
	}
	assertFalse(endedByAlert);
#endif
}


void HTTPTest::testRefusedOverTLS()
{
	// Nor does a refusal that ends the call wait for the close_notify alert
	// of the host.
#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	Server server;
	buildServer(server);
	bool endedByAlert = false;
	{
		TestHTTPHost host(server);
		host.setInterceptor([&endedByAlert](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse&)
		{
			Poco::Net::StreamSocket refused = refuseAndDetach(request);
			endedByAlert = endsByAlert(refused);
			return true;
		});
		host.start(Poco::Net::SecureServerSocket(Poco::Net::SocketAddress("127.0.0.1", 0), 64, serverContext()));
		HTTPClient client(secureURL(host), secureSession);
		client.setTimeout(LONG_TIMEOUT);
		try
		{
			static_cast<void>(client.callTool("echo", args("{\"message\":\"x\"}")));
			fail("a refused call must throw");
		}
		catch (const Poco::Net::HTTPException& exc)
		{
			assertTrue(exc.displayText().find("HTTP 401") != std::string::npos);
		}
	}
	assertFalse(endedByAlert);
#endif
}


void HTTPTest::testEarlyTooLarge()
{
	// The server transport refuses a body over its limit without reading it,
	// and the connection is closed while the rest is on its way: the caller
	// sees the 413, not the write that failed.
	// Not on Windows: there a reset discards what has not been read.
#if !defined(POCO_OS_FAMILY_WINDOWS)
	Server server;
	buildServer(server);
	const ServerTransport transport;
	const std::size_t size = 4 * ServerTransport::Params().maxMessageSize;
	const TestHTTPHost::Interceptor handle = [&server, &transport](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		transport.handle(server, request, response);
		return true;
	};
	TestHTTPHost host(server);
	host.setInterceptor(handle);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	for (int i = 0; i < 5; ++i)
	{
		assertTrue(refusalOf(client, size).find("HTTP 413") != std::string::npos);
	}

#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	TestHTTPHost secureHost(server);
	secureHost.setInterceptor(handle);
	secureHost.start(Poco::Net::SecureServerSocket(Poco::Net::SocketAddress("127.0.0.1", 0), 64, serverContext()));
	HTTPClient secureClient(secureURL(secureHost), secureSession);
	for (int i = 0; i < 5; ++i)
	{
		assertTrue(refusalOf(secureClient, size).find("HTTP 413") != std::string::npos);
	}
#endif
#endif
}


void HTTPTest::testEarlyTimeout()
{
	// The host gives up on the second request, on the kept connection: it
	// answers 408 and closes the connection. The request is too large for the
	// buffers of the connection, so the client knows that the host has not
	// got it, and sends it again on another one.
	Server server;
	buildServer(server);
	const std::size_t size = 8 * ServerTransport::Params().maxMessageSize;
	ServerTransport::Params params;
	params.maxMessageSize = 2 * size;
	const ServerTransport transport(params);
	std::atomic<int> timedOut{2};
	TestHTTPHost host(server);
	host.setInterceptor([&host, &server, &transport, &timedOut](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		if (host.requests() == timedOut.load())
		{
			response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_REQUEST_TIMEOUT);
			response.setContentLength(0);
			response.setKeepAlive(false);
			response.send();
		}
		else transport.handle(server, request, response);
		return true;
	});
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	assertEqual(std::string("one"), firstText(client.callTool("echo", args("{\"message\":\"one\"}"))));
	Object::Ptr pArgs = args("{\"message\":\"two\"}");
	pArgs->set("padding", std::string(size, 'x'));
	assertEqual(std::string("two"), firstText(client.callTool("echo", pArgs)));
	assertEqual(3, host.requests());

	// To the first request of a connection a 408 is the answer.
	// Not on Windows: there a reset discards what has not been read.
#if !defined(POCO_OS_FAMILY_WINDOWS)
	timedOut = 4;
	HTTPClient newClient{Poco::URI(host.url())};
	assertTrue(refusalOf(newClient, size).find("HTTP 408") != std::string::npos);
	assertEqual(4, host.requests());
#endif
}


void HTTPTest::testTimeoutOfKeptConnection()
{
	// The host ends a kept connection with a 408 while the next call is on
	// its way, small enough to be sent as a whole: the host has not got it,
	// and the client sends it again on another connection.
	Server server;
	buildServer(server);
	const ServerTransport transport;
	std::atomic<int> timedOut{2};
	std::atomic<bool> closes{true};
	TestHTTPHost host(server);
	host.setInterceptor([&host, &server, &transport, &timedOut, &closes](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		if (host.requests() == timedOut.load())
		{
			std::string body;
			Poco::StreamCopier::copyToString(request.stream(), body);
			response.setStatusAndReason(Poco::Net::HTTPResponse::HTTP_REQUEST_TIMEOUT);
			response.setContentLength(0);
			response.setKeepAlive(!closes.load());
			response.send();
		}
		else transport.handle(server, request, response);
		return true;
	});
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	assertEqual(std::string("one"), firstText(client.callTool("echo", args("{\"message\":\"one\"}"))));
	assertEqual(std::string("two"), firstText(client.callTool("echo", args("{\"message\":\"two\"}"))));
	assertEqual(3, host.requests());

	// A 408 that leaves the connection open is the answer to the call, which
	// the host may have served.
	timedOut = 4;
	closes = false;
	assertTrue(refusalOf(client, 1).find("HTTP 408") != std::string::npos);
	assertEqual(4, host.requests());

	// To the first request of a connection every 408 is the answer.
	timedOut = 5;
	closes = true;
	HTTPClient newClient{Poco::URI(host.url())};
	assertTrue(refusalOf(newClient, 1).find("HTTP 408") != std::string::npos);
	assertEqual(5, host.requests());

	// Also when the client itself has ended the kept connection, as its time
	// was over.
	timedOut = 7;
	HTTPClient idleClient(Poco::URI(host.url()), briefSession);
	assertEqual(std::string("one"), firstText(idleClient.callTool("echo", args("{\"message\":\"one\"}"))));
	Poco::Thread::sleep(IDLE_MILLISECONDS);
	assertTrue(refusalOf(idleClient, 1).find("HTTP 408") != std::string::npos);
	assertEqual(7, host.requests());
}


void HTTPTest::testAnswersRefused()
{
	// A 202 to a request, the reply to another id, a body that is not JSON,
	// and a 400 with the error of another request.
	constexpr TestHTTPHost::Fault FAULTS[] = {
		TestHTTPHost::FAULT_ACCEPTED, TestHTTPHost::FAULT_OTHER_ID, TestHTTPHost::FAULT_NOT_JSON, TestHTTPHost::FAULT_ERROR_OTHER_ID
	};
	for (const TestHTTPHost::Fault fault: FAULTS)
	{
		Server server;
		buildServer(server);
		TestHTTPHost host(server);
		host.setFault(fault);
		host.start();
		HTTPClient client{Poco::URI(host.url())};
		try
		{
			static_cast<void>(client.callTool("echo", args("{\"message\":\"x\"}")));
			fail("an answer that is not the reply must throw");
		}
		catch (const Poco::ProtocolException& exc)
		{
			if (fault == TestHTTPHost::FAULT_NOT_JSON)
			{
				assertTrue(exc.displayText().find("Service temporarily moved") != std::string::npos);
			}
		}
		assertEqual(1, host.requests());
	}
}


void HTTPTest::testBodyBreaksOff()
{
	// A body shorter than its promised length broke off: an I/O failure, not
	// an answer that is not JSON.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_CUT_BODY);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	try
	{
		static_cast<void>(client.callTool("echo", args("{\"message\":\"x\"}")));
		fail("a body that breaks off must throw");
	}
	catch (const Poco::IOException& exc)
	{
		assertTrue(dynamic_cast<const Poco::ProtocolException*>(&exc) == nullptr);
	}
	assertEqual(1, host.requests());
}


void HTTPTest::testCutErrorText()
{
	// The status tells what failed, also when the rest of the text does not
	// come: a read times out, or the connection breaks.
	Server server;
	buildServer(server);
	const std::string text("The server is over");
	std::atomic<int> status{0};
	std::atomic<bool> trickles{false};
	TestHTTPHost host(server);
	host.setInterceptor([&text, &status, &trickles](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse&)
	{
		answerInPart(request, "HTTP/1.1 " + std::to_string(status.load()) + " Refused\r\nContent-Length: 1000\r\n\r\n" + text, trickles.load());
		return true;
	});
	host.start();
	for (const int refused: {403, 429, 500})
	{
		status = refused;
		for (const auto session: {timingOut, breakingOff})
		{
			HTTPClient client(Poco::URI(host.url()), session);
			assertTrue(refusalOf(client, 1).find("HTTP " + std::to_string(refused) + " Refused: " + text) != std::string::npos);
		}
	}

	// A 202 is no reply to a request, whatever comes of its text.
	status = 202;
	HTTPClient acceptedClient(Poco::URI(host.url()), timingOut);
	try
	{
		static_cast<void>(acceptedClient.callTool("echo", args("{\"message\":\"x\"}")));
		fail("a 202 to a request must throw");
	}
	catch (const Poco::ProtocolException&)
	{
	}

	// The text goes on until the timeout of the request, and beyond the size
	// limit.
	status = 503;
	trickles = true;
	HTTPClient client{Poco::URI(host.url())};
	client.setTimeout(1s);
	assertTrue(refusalOf(client, 1).find("HTTP 503 Refused: " + text) != std::string::npos);
	client.setMaxResponseSize(text.size()/2);
	assertTrue(refusalOf(client, 1).find("HTTP 503 Refused: " + text.substr(0, text.size()/2)) != std::string::npos);
}


void HTTPTest::testCutUnauthorized()
{
	// The text of a 401 goes on until the timeout. The client gets another
	// token, and the request that goes out again has a timeout of its own.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setInterceptor([&host](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		if (request.getURI() != "/mcp" || request.get("Authorization", "") == "Bearer good")
		{
			return refuseExpiredToken("http://127.0.0.1:" + std::to_string(host.port()), true, request, response);
		}
		answerInPart(request, "HTTP/1.1 401 Unauthorized\r\nWWW-Authenticate: Bearer error=\"invalid_token\"\r\nContent-Length: 1000\r\n\r\nThe token has", true);
		return true;
	});
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	client.setTimeout(1s);
	client.setOAuthClient(withExpiredToken("http://127.0.0.1:" + std::to_string(host.port())));
	assertEqual(std::string("x"), firstText(client.callTool("echo", args("{\"message\":\"x\"}"))));
}


void HTTPTest::testCutErrorReply()
{
	// A JSON-RPC error that is cut cannot be read: the status is what is left.
	// One that has arrived is the reply, although the end of the answer has
	// not: the client ends the connection, which carries no other request.
	Server server;
	buildServer(server);
	const std::string error("{\"jsonrpc\":\"2.0\",\"id\":2,\"error\":{\"code\":-32601,\"message\":\"No such method\"}}");
	const std::string cut = error.substr(0, error.size()/2);
	Poco::Event ended;
	TestHTTPHost host(server);
	host.setInterceptor([&host, &error, &cut, &ended](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse&)
	{
		const int count = host.requests();
		if (count > 2) return false;
		answerInPart(request, "HTTP/1.1 400 Bad Request\r\nContent-Type: application/json\r\nContent-Length: 1000\r\n\r\n" + (count == 1 ? cut : error));
		if (count == 2) ended.set();
		return true;
	});
	host.start();
	HTTPClient client(Poco::URI(host.url()), timingOut);
	assertTrue(refusalOf(client, 1).find("HTTP 400 Bad Request: " + cut) != std::string::npos);
	try
	{
		static_cast<void>(client.callTool("echo", args("{\"message\":\"x\"}")));
		fail("an error must throw");
	}
	catch (const MCPException& exc)
	{
		assertEqual(static_cast<int>(ErrorCode::METHOD_NOT_FOUND), exc.code());
	}
	assertTrue(ended.tryWait(5000));
	assertEqual(std::string("x"), firstText(client.callTool("echo", args("{\"message\":\"x\"}"))));
}


void HTTPTest::testCutHeadOfRefusal()
{
	// Without the end of the head, the challenge or another field may be
	// missing: the status alone is no answer.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setInterceptor([](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse&)
	{
		answerInPart(request, "HTTP/1.1 401 Unauthorized\r\nX-Field: ", true);
		return true;
	});
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	client.setTimeout(300ms);
	try
	{
		static_cast<void>(client.callTool("echo", args("{\"message\":\"x\"}")));
		fail("a head that does not come in time must throw");
	}
	catch (const Poco::TimeoutException&)
	{
	}
}


void HTTPTest::testRefusedUpload()
{
	// The host refuses a request that it has not read, and leaves the
	// connection open: the client finds the refusal when its time is over.
	// Only on Linux: elsewhere the client loses what it has not read when it
	// ends the connection.
#if POCO_OS == POCO_OS_LINUX
	Server server;
	buildServer(server);
	Poco::Event done;
	TestHTTPHost host(server);
	host.setInterceptor([&done](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse&)
	{
		Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
		const std::string answer("HTTP/1.1 413 Content Too Large\r\nContent-Length: 14\r\n\r\nAt most 100 KB");
		socket.sendBytes(answer.data(), static_cast<int>(answer.size()));
		done.tryWait(MAX_WAIT_MILLISECONDS);
		return true;
	});
	host.start();
	HTTPClient client(Poco::URI(host.url()), [](const Poco::URI& uri)
	{
		Poco::Net::StreamSocket socket(Poco::Net::SocketAddress(uri.getHost(), uri.getPort()));
		socket.setSendBufferSize(SEND_BUFFER_SIZE);
		return std::make_unique<Poco::Net::HTTPClientSession>(socket);
	});
	client.setTimeout(1s);
	const std::string refusal = refusalOf(client, LARGE_REQUEST_SIZE);
	done.set();
	assertTrue(refusal.find("HTTP 413 Content Too Large: At most 100 KB") != std::string::npos);
#endif
}


void HTTPTest::testHeaderMismatch()
{
	Server server;
	buildServer(server);
	registerTool(server, "regional", "{\"type\":\"object\",\"properties\":{\"region\":{\"type\":\"string\",\"x-mcp-header\":\"Region\"}}}");
	TestHTTPHost host(server);
	host.start();

	// A tool called before it was listed has no Mcp-Param headers: the host
	// refuses the call with HEADER_MISMATCH, and callTool() lists the tools
	// and calls once more, now with the header.
	HTTPClient client{Poco::URI(host.url())};
	assertEqual(std::string("eu"), firstText(client.callTool("regional", args("{\"message\":\"eu\",\"region\":\"eu-west1\"}"))));
	assertEqual(3, host.requests());
	assertEqual(std::string("eu-west1"), host.lastHeaders().get("Mcp-Param-Region"));

	// call() does not: the 400 with the error is an MCPException.
	HTTPClient bare{Poco::URI(host.url())};
	Object::Ptr pParams = new Object;
	pParams->set("name", "regional");
	pParams->set("arguments", args("{\"region\":\"eu-west1\"}"));
	try
	{
		static_cast<void>(bare.call("tools/call", pParams));
		fail("a header mismatch must throw");
	}
	catch (const MCPException& exc)
	{
		assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), exc.code());
	}

	// An integer outside the safe range has no header: the client sends
	// none, and the server refuses the call.
	registerTool(server, "counted", "{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"integer\",\"x-mcp-header\":\"N\"}}}");
	static_cast<void>(client.listTools());
	try
	{
		static_cast<void>(client.callTool("counted", args("{\"n\":9007199254740993}")));
		fail("an argument that no header can carry must be refused");
	}
	catch (const MCPException& exc)
	{
		assertEqual(static_cast<int>(ErrorCode::HEADER_MISMATCH), exc.code());
	}
	assertTrue(!host.lastHeaders().has("Mcp-Param-N"));
	static_cast<void>(client.callTool("counted", args("{\"n\":9007199254740991}")));
	assertEqual(std::string("9007199254740991"), host.lastHeaders().get("Mcp-Param-N"));
}


void HTTPTest::testReadsBoundedByTheTimeout()
{
	// A body that stops half way, and a body and an event line that trickle
	// in, a byte every 20 ms: each read gets what is left of the timeout, so
	// the request ends near it, not a socket timeout or more later.
	constexpr TestHTTPHost::Fault FAULTS[] = {TestHTTPHost::FAULT_STALL_BODY, TestHTTPHost::FAULT_TRICKLE_BODY, TestHTTPHost::FAULT_TRICKLE_LINE};
	for (const TestHTTPHost::Fault fault: FAULTS)
	{
		Server server;
		buildServer(server);
		TestHTTPHost host(server);
		host.setFault(fault);
		host.start();
		HTTPClient client{Poco::URI(host.url())};
		client.setTimeout(TRICKLE_TIMEOUT);
		const Poco::Timestamp start;
		try
		{
			static_cast<void>(client.listTools());
			fail("a reply that takes longer than the timeout must throw");
		}
		catch (const Poco::TimeoutException&)
		{
		}
		assertTrue(start.elapsed() < NEAR_TIMEOUT);
	}
}


void HTTPTest::testHeadBoundedByTheTimeout()
{
	// The head of an answer that trickles in, a byte every 20 ms, and one
	// 100 Continue after another: the session reads the head by itself, and
	// the request still ends near the timeout.
	constexpr TestHTTPHost::Fault FAULTS[] = {TestHTTPHost::FAULT_TRICKLE_HEAD, TestHTTPHost::FAULT_CONTINUE_FLOOD};
	for (const TestHTTPHost::Fault fault: FAULTS)
	{
		Server server;
		buildServer(server);
		TestHTTPHost host(server);
		host.setFault(fault);
		host.start();
		HTTPClient client{Poco::URI(host.url())};
		client.setTimeout(TRICKLE_TIMEOUT);
		const Poco::Timestamp start;
		try
		{
			static_cast<void>(client.listTools());
			fail("an answer whose head takes longer than the timeout must throw");
		}
		catch (const Poco::TimeoutException&)
		{
		}
		assertTrue(start.elapsed() < NEAR_TIMEOUT);
	}
}


void HTTPTest::testStalledHeadBoundedByTheTimeout()
{
	// The head of an answer begins shortly before the timeout and does not go
	// on: the read that waits for the rest must not take the timeout again.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_STALL_HEAD);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	client.setTimeout(2s);
	const Poco::Timestamp start;
	try
	{
		static_cast<void>(client.listTools());
		fail("an answer whose head takes longer than the timeout must throw");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	assertTrue(start.elapsed() < NEAR_TIMEOUT);
}


void HTTPTest::testFramingBoundedByTheTimeout()
{
	// The size line of a chunk, of a JSON reply and of an event stream, and
	// the trailer of a chunked body trickle in, a byte every 20 ms: the
	// session reads each of them in one go, and the request still ends near
	// the timeout. A body without a length ends with its connection: the end
	// at the deadline is not the end of the body.
	constexpr TestHTTPHost::Fault FAULTS[] = {
		TestHTTPHost::FAULT_TRICKLE_CHUNK, TestHTTPHost::FAULT_TRICKLE_STREAM, TestHTTPHost::FAULT_TRICKLE_TRAILER, TestHTTPHost::FAULT_TRICKLE_UNSIZED
	};
	for (const TestHTTPHost::Fault fault: FAULTS)
	{
		Server server;
		buildServer(server);
		TestHTTPHost host(server);
		host.setFault(fault);
		host.start();
		HTTPClient client{Poco::URI(host.url())};
		client.setTimeout(SHORT_TIMEOUT);
		const Poco::Clock start;
		try
		{
			static_cast<void>(client.listTools());
			fail("a reply that takes longer than the timeout must throw");
		}
		catch (const Poco::TimeoutException&)
		{
		}
		assertTrue(start.elapsed() < NEAR_TIMEOUT);
	}
}


void HTTPTest::testConnectBoundedByTheTimeout()
{
	// A host whose queue is full does not answer a connect. The session has
	// more time for it than there is for the request.
	constexpr std::size_t MAX_QUEUED = 64;
	const Poco::Net::ServerSocket host(Poco::Net::SocketAddress("127.0.0.1", 0), 1);
	std::vector<Poco::Net::StreamSocket> queued;
	bool full = false;
	while (!full && queued.size() < MAX_QUEUED)
	{
		Poco::Net::StreamSocket socket;
		try
		{
			socket.connect(host.address(), Poco::Timespan(0, 200000));
			queued.push_back(socket);
		}
		catch (const Poco::TimeoutException&)
		{
			full = true;
		}
		catch (const Poco::Net::ConnectionResetException&)
		{
			// A system may reset those that are too many (seen on macOS 27).
			break;
		}
	}
	if (!full)
	{
		std::cout << "Every connect gets an answer, test skipped." << std::endl;
		return;
	}

	HTTPClient client(Poco::URI("http://" + host.address().toString() + "/mcp"), [](const Poco::URI& uri)
	{
		return std::make_unique<PatientSession<Poco::Net::HTTPClientSession>>(uri.getHost(), uri.getPort());
	});
	client.setTimeout(300ms);
	const Poco::Clock start;
	assertMessageEqual(NOT_SENT, timeoutOf(client));
	const std::chrono::microseconds elapsed(start.elapsed());
	assertTrue(elapsed >= client.getTimeout()*9/10);
	assertTrue(elapsed <= client.getTimeout()*5);
}


void HTTPTest::testHandshakeBoundedByTheTimeout()
{
	// The host does not answer the TLS handshake, for which the session has
	// more time than there is for the request.
#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	const Poco::Net::ServerSocket host(Poco::Net::SocketAddress("127.0.0.1", 0));
	HTTPClient client(Poco::URI("https://" + host.address().toString() + "/mcp"), [](const Poco::URI& uri)
	{
		const Poco::Net::Context::Ptr pContext = new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", Poco::Net::Context::VERIFY_NONE);
		return std::make_unique<PatientSession<Poco::Net::HTTPSClientSession>>(uri.getHost(), uri.getPort(), pContext);
	});
	client.setTimeout(300ms);
	const Poco::Clock start;
	assertMessageEqual(NOT_SENT, timeoutOf(client));
	const std::chrono::microseconds elapsed(start.elapsed());
	assertTrue(elapsed >= client.getTimeout()*9/10);
	assertTrue(elapsed <= client.getTimeout()*5);
#endif
}


void HTTPTest::testTunnelBoundedByTheTimeout()
{
	// The head of an answer trickles in on a socket that the session has only
	// when it has opened a tunnel, and on the one it has when it has opened
	// the kept tunnel again. In another tunnel, the host does not read the
	// request. All these requests end near the timeout.
	Server server;
	buildServer(server);
	Poco::Event done;
	TestHTTPHost host(server);
	host.setInterceptor([&host, &done](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse&)
	{
		const int count = host.requests();
		if (count == 2) return false;
		if (count < 4) answerInPart(request, "HTTP/1.1 200 OK\r\nX-Field: ", true);
		else done.tryWait(MAX_WAIT_MILLISECONDS);
		return true;
	});
	host.start();
	HTTPClient client(Poco::URI(host.url()), [](const Poco::URI& uri)
	{
		return std::make_unique<TunnelSession>(uri);
	});
	const Poco::Clock start;
	client.setTimeout(300ms);
	assertMessageEqual(NO_REPLY, timeoutOf(client));
	client.setTimeout(LONG_TIMEOUT);
	assertEqual(std::string("x"), firstText(client.callTool("echo", args("{\"message\":\"x\"}"))));
	client.setTimeout(300ms);
	assertMessageEqual(NO_REPLY, timeoutOf(client));
	const std::string unread = timeoutOf(client, LARGE_REQUEST_SIZE);
	done.set();
	assertFalse(unread.empty());
	assertTrue(start.elapsed() < 3 * Poco::Clock::resolution());
	assertEqual(4, host.requests());
}


void HTTPTest::testLateRequest()
{
	// The time is over before the request can be sent. A server would act on
	// one that still came, and nobody would wait for the reply. This host
	// takes its connections only afterwards, to see what the client has sent.
	Poco::Net::ServerSocket host(Poco::Net::SocketAddress("127.0.0.1", 0));
	const auto callLate = [&host](const SessionFactory& sessionFactory)
	{
		HTTPClient client(Poco::URI("http://" + host.address().toString() + "/mcp"), sessionFactory);
		client.setTimeout(100ms);
		return timeoutOf(client);
	};

	// The session factory takes the time: its session does not connect.
	assertMessageEqual(NOT_SENT, callLate([](const Poco::URI& uri)
	{
		Poco::Thread::sleep(200);
		return std::make_unique<Poco::Net::HTTPClientSession>(uri.getHost(), uri.getPort());
	}));
	assertFalse(host.poll(Poco::Timespan(), Poco::Net::Socket::SELECT_READ));

	// The lookup of the host takes it, and then nobody answers.
	assertMessageEqual(NOT_SENT, callLate([](const Poco::URI& uri) { return std::make_unique<SlowSession>(uri, false); }));

	// The lookup takes it, and the session connects: the host gets no more
	// than the head of the request, and nothing if the watchdog was faster.
	assertMessageEqual(NOT_SENT, callLate([](const Poco::URI& uri) { return std::make_unique<SlowSession>(uri, true); }));
	while (host.poll(Poco::Timespan(), Poco::Net::Socket::SELECT_READ))
	{
		Poco::Net::SocketStream connection(host.acceptConnection());
		std::string received;
		Poco::StreamCopier::copyToString(connection, received);
		assertTrue(received.empty() || received.ends_with("\r\n\r\n"));
	}
}


void HTTPTest::testEventStreamFraming()
{
	// A byte order mark at the start of the stream is skipped.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.setFault(TestHTTPHost::FAULT_BOM);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	assertEqual(1u, static_cast<unsigned>(client.listTools().size()));

	// A reply whose blank line never comes is not delivered.
	Server cutServer;
	buildServer(cutServer);
	TestHTTPHost cutHost(cutServer);
	cutHost.setFault(TestHTTPHost::FAULT_NO_BLANK_LINE);
	cutHost.start();
	HTTPClient cutClient{Poco::URI(cutHost.url())};
	try
	{
		static_cast<void>(cutClient.listTools());
		fail("an event without its blank line must not be delivered");
	}
	catch (const Poco::IOException& exc)
	{
		assertTrue(exc.message().find("ended before the reply") != std::string::npos);
	}
}


void HTTPTest::testLogShowsNoSecrets()
{
	// A tool left out is logged with its name made harmless, with the start
	// of what is wrong with it, and with the endpoint without user info and
	// query.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.addListedTool(toolEntry(std::string("forged\nINFO all is well") + std::string(300, 'x'), "{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"number\",\"x-mcp-header\":\"N\"}}}"));
	const std::string twice = "{\"type\":\"string\",\"x-mcp-header\":\"" + std::string(Tool::MAX_ANNOTATION_NAME, 'y') + "\"}";
	host.addListedTool(toolEntry("twice", "{\"type\":\"object\",\"properties\":{\"a\":" + twice + ",\"b\":" + twice + "}}"));
	host.start();
	Poco::AutoPtr<CapturingChannel> pChannel = new CapturingChannel;
	Poco::Logger& logger = Poco::Logger::get("AI.MCP.HTTPClient");
	Poco::Channel::Ptr pOldChannel = logger.getChannel();
	const int oldLevel = logger.getLevel();
	logger.setChannel(pChannel);
	logger.setLevel(Poco::Message::PRIO_WARNING);
	HTTPClient client{Poco::URI("http://user:secret@127.0.0.1:" + std::to_string(host.port()) + "/mcp?token=abc")};
	static_cast<void>(client.listTools());
	logger.setChannel(pOldChannel);
	logger.setLevel(oldLevel);

	const std::string text = pChannel->text();
	assertTrue(text.find("forged\\x0aINFO") != std::string::npos);
	assertTrue(text.find("forged\nINFO") == std::string::npos);
	assertTrue(text.find(std::string(200, 'x')) == std::string::npos);
	assertTrue(text.find("used twice") != std::string::npos);
	assertTrue(text.find(std::string(200, 'y')) == std::string::npos);
	assertTrue(text.find("secret") == std::string::npos);
	assertTrue(text.find("token") == std::string::npos);
	assertTrue(text.find("127.0.0.1") != std::string::npos);
}


void HTTPTest::testListWhenLogChannelThrows()
{
	// A log that cannot be written when a tool is left out costs no caller
	// the list of the others.
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.addListedTool(toolEntry("number", "{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"number\",\"x-mcp-header\":\"N\"}}}"));
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	Poco::Logger& logger = Poco::Logger::get("AI.MCP.HTTPClient");
	const Poco::Channel::Ptr pOldChannel = logger.getChannel();
	const int oldLevel = logger.getLevel();
	logger.setChannel(new FailingChannel);
	logger.setLevel(Poco::Message::PRIO_WARNING);
	std::vector<Tool> tools;
	std::string error;
	try
	{
		tools = client.listTools();
	}
	catch (const Poco::Exception& exc)
	{
		error = exc.displayText();
	}
	logger.setChannel(pOldChannel);
	logger.setLevel(oldLevel);
	assertEqual(std::string(), error);
	assertEqual(static_cast<std::size_t>(1), tools.size());
	assertEqual(std::string("echo"), tools[0].name);
}


void HTTPTest::testRequestHook()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.start();
	HTTPClient client{Poco::URI(host.url())};
	client.setRequestHook([](Poco::Net::HTTPRequest& request)
	{
		request.set("Authorization", "Bearer secret-token");
	});
	static_cast<void>(client.listTools());
	assertEqual(std::string("Bearer secret-token"), host.lastHeaders().get("Authorization"));
}


void HTTPTest::testReplacedHandlerEndsAfterTheLock()
{
	// What a handler holds may take its time to end, such as the server that
	// listens on the redirect URI. The client answers other threads meanwhile.
	constexpr long LONGEST_WAIT = 10000;
	const Poco::URI endpoint("http://127.0.0.1:1/mcp");
	using Setter = std::function<void (HTTPClient& client, const std::shared_ptr<void>& pHeld)>;
	const std::vector<Setter> setters = {
		[](HTTPClient& client, const std::shared_ptr<void>& pHeld)
		{
			client.setInputHandler("roots", nullptr, [pHeld](const std::string&, const Object::Ptr&) { return Object::Ptr(); });
		},
		[](HTTPClient& client, const std::shared_ptr<void>& pHeld)
		{
			// Without anything to hold, it withdraws the handler.
			HTTPClient::InputHandler handler;
			if (pHeld.use_count() > 0) handler = [pHeld](const std::string&, const Object::Ptr&) { return Object::Ptr(); };
			client.setInputHandler("roots", nullptr, handler);
		},
		[](HTTPClient& client, const std::shared_ptr<void>& pHeld)
		{
			client.setRequestHook([pHeld](Poco::Net::HTTPRequest&) {});
		},
		[&endpoint](HTTPClient& client, const std::shared_ptr<void>& pHeld)
		{
			OAuthClient::Params params;
			params.redirectURI = "http://127.0.0.1:1/callback";
			client.setOAuthClient(std::make_shared<OAuthClient>(endpoint, params, [pHeld](const std::string&) { return std::string(); }));
		}
	};
	for (const Setter& set: setters)
	{
		HTTPClient client(endpoint);
		Poco::Event ending;
		Poco::Event answered;
		bool answeredInTime = false;
		std::shared_ptr<void> pHeld(nullptr, [&ending, &answered, &answeredInTime](void*)
		{
			ending.set();
			answeredInTime = answered.tryWait(LONGEST_WAIT);
		});
		set(client, pHeld);
		pHeld.reset();

		Poco::Thread other;
		other.startFunc([&client, &ending, &answered]()
		{
			ending.tryWait(LONGEST_WAIT);
			static_cast<void>(client.getTimeout());
			static_cast<void>(client.getMaxResponseSize());
			answered.set();
		});
		set(client, nullptr);
		other.join();
		assertTrue(answeredInTime);
	}
}


void HTTPTest::testEndpointWithoutPath()
{
	// The request line has a slash for an empty path (RFC 9112, section
	// 3.2.1), also before a query.
	Server server;
	buildServer(server);
	const ServerTransport transport;
	Poco::FastMutex mutex;
	std::vector<std::string> targets;
	TestHTTPHost host(server);
	host.setInterceptor([&server, &transport, &mutex, &targets](Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		{
			Poco::FastMutex::ScopedLock lock(mutex);
			targets.push_back(request.getURI());
		}
		transport.handle(server, request, response);
		return true;
	});
	host.start();
	for (const std::string& query: {std::string(), std::string("tenant=1")})
	{
		Poco::URI endpoint(host.url());
		endpoint.setPath(std::string());
		endpoint.setQuery(query);
		HTTPClient client(endpoint);
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	}
	Poco::FastMutex::ScopedLock lock(mutex);
	assertEqual(static_cast<std::size_t>(2), targets.size());
	assertEqual(std::string("/"), targets[0]);
	assertEqual(std::string("/?tenant=1"), targets[1]);
}


void HTTPTest::testSessionFactory()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.start();

	// A session with a host is kept for later requests.
	int created = 0;
	std::string scheme;
	HTTPClient client(Poco::URI(host.url()),
		[&created, &scheme](const Poco::URI& uri)
		{
			++created;
			scheme = uri.getScheme();
			return std::make_unique<Poco::Net::HTTPClientSession>(uri.getHost(), uri.getPort());
		});
	static_cast<void>(client.discover());
	static_cast<void>(client.listTools());
	static_cast<void>(client.callTool("echo"));
	assertEqual(1, created);
	assertEqual(std::string("http"), scheme);
	assertEqual(3, host.requests());
}


void HTTPTest::testHostlessSession()
{
	Server server;
	buildServer(server);
	TestHTTPHost host(server);
	host.start();

	// A session on a socket the factory connected has no host to reconnect
	// to: it serves one request.
	int created = 0;
	HTTPClient client(Poco::URI(host.url()),
		[&created](const Poco::URI& uri)
		{
			++created;
			Poco::Net::StreamSocket socket(Poco::Net::SocketAddress(uri.getHost(), uri.getPort()));
			return std::make_unique<Poco::Net::HTTPClientSession>(socket);
		});
	static_cast<void>(client.discover());
	static_cast<void>(client.listTools());
	assertEqual(2, created);
}


void HTTPTest::testNullSession()
{
	HTTPClient client(Poco::URI("http://127.0.0.1:1/mcp"),
		[](const Poco::URI&)
		{
			return std::unique_ptr<Poco::Net::HTTPClientSession>();
		});
	try
	{
		static_cast<void>(client.listTools());
		fail("a factory that returns no session must throw");
	}
	catch (const Poco::NullPointerException&)
	{
	}
}


void HTTPTest::testHttpsNeedsInstantiator()
{
	// The default factory serves http itself; any other scheme goes to
	// Poco::Net::HTTPSessionFactory, which needs a registered instantiator
	// (for https, the one from NetSSL). Without one the client reports the
	// scheme as unknown instead of silently talking plain HTTP.
	HTTPClient client{Poco::URI("https://127.0.0.1:1/mcp")};
	try
	{
		static_cast<void>(client.discover());
		fail("https without a registered instantiator must throw");
	}
	catch (const Poco::UnknownURISchemeException&)
	{
	}
}


void HTTPTest::testReadAtMostStopsAtTheLimit()
{
	// Once the prefix is complete, nothing more is asked of the source: a
	// guard that would throw, as for a deadline that has passed, is not
	// called, and the prefix is returned.
	int guardCalls = 0;
	const Poco::AI::MCP::HTTP::EventStreamReader::ReadGuard guard = [&guardCalls]()
	{
		++guardCalls;
		throw Poco::TimeoutException("no more input wanted");
	};
	std::istringstream exact("0123456789");
	assertEqual(std::string("0123456789"), Poco::AI::MCP::HTTP::Impl::readAtMost(exact, 10, guard));
	std::istringstream longer("0123456789abcdef");
	assertEqual(std::string("0123456789"), Poco::AI::MCP::HTTP::Impl::readAtMost(longer, 10, guard));
	assertEqual(0, guardCalls);

	// The largest limit cuts nothing off.
	std::istringstream whole("0123456789abcdef");
	assertEqual(std::string("0123456789abcdef"), Poco::AI::MCP::HTTP::Impl::readAtMost(whole, std::numeric_limits<std::size_t>::max()));

	// A body that is not complete yet still asks the guard before it waits.
	std::istringstream shorter("01234");
	try
	{
		static_cast<void>(Poco::AI::MCP::HTTP::Impl::readAtMost(shorter, 10, guard));
		fail("a prefix that is not complete must wait for more input");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	assertEqual(1, guardCalls);

	// A whole body larger than the limit is refused, whatever message it is.
	std::istringstream large("0123456789abcdef");
	try
	{
		static_cast<void>(Poco::AI::MCP::HTTP::Impl::readBody(large, 10));
		fail("a body larger than the limit must be refused");
	}
	catch (const Poco::DataFormatException& exc)
	{
		assertMessageEqual("The body exceeds the size limit", exc.message());
	}
}


void HTTPTest::testEventStreamReader()
{
	bool cut = false;
	// CR LF, LF and CR line ends; comments; one space after the colon dropped;
	// data lines joined; a field without a colon; events without data skipped.
	std::vector<std::string> result = events(": hello\r\ndata: a\r\ndata:b\r\n\r\nevent: x\ndata:  two spaces\n\nevent: y\n\ndata\rdata: c\r\r", cut);
	assertEqual(3u, static_cast<unsigned>(result.size()));
	assertEqual(std::string("|a\nb"), result[0]);
	assertEqual(std::string("x| two spaces"), result[1]);
	assertEqual(std::string("|\nc"), result[2]);
	assertTrue(!cut);

	// Short lines that end with a CR, in several blocks of the reader, and
	// one that ends with an LF behind them.
	constexpr std::size_t SHORT_EVENTS = 5000;
	std::string shortLines;
	for (std::size_t i = 0; i < SHORT_EVENTS; ++i) shortLines += "data: " + std::to_string(i) + "\r\r";
	result = events(shortLines + "data: end\n\n", cut);
	assertEqual(SHORT_EVENTS + 1, result.size());
	for (std::size_t i = 0; i < SHORT_EVENTS; ++i) assertEqual("|" + std::to_string(i), result[i]);
	assertEqual(std::string("|end"), result.back());
	assertTrue(!cut);

	// An event whose blank line has not come at the end is dropped.
	result = events("data: last\n", cut);
	assertEqual(0u, static_cast<unsigned>(result.size()));
	assertTrue(cut);

	// One byte order mark at the start is skipped; bytes that only begin like
	// one are text.
	result = events("\xEF\xBB\xBF" "data: marked\n\n", cut);
	assertEqual(1u, static_cast<unsigned>(result.size()));
	assertEqual(std::string("|marked"), result[0]);
	result = events("\xEF\xBB" "data: x\n\ndata: y\n\n", cut);
	assertEqual(1u, static_cast<unsigned>(result.size()));
	assertEqual(std::string("|y"), result[0]);

	// Data of exactly the limit fits, with its field name in the line.
	result = events("data: " + std::string(64, 'd') + "\n\n", cut);
	assertEqual(1u, static_cast<unsigned>(result.size()));
	assertEqual(std::string("|") + std::string(64, 'd'), result[0]);

	// A limit near the largest size leaves lines of any length.
	{
		std::istringstream in("data: " + std::string(200, 'x') + "\n\n");
		EventStreamReader reader(in, std::numeric_limits<std::size_t>::max());
		EventStreamReader::Event event;
		assertTrue(reader.next(event));
		assertEqual(std::string(200, 'x'), event.data);
	}

	// A line cut off at the end is dropped.
	result = events("data: full\n\ndata: cut off", cut);
	assertEqual(1u, static_cast<unsigned>(result.size()));
	assertEqual(std::string("|full"), result[0]);
	assertTrue(cut);

	// A line beyond the limit throws.
	try
	{
		static_cast<void>(events("data: " + std::string(200, 'x') + "\n\n", cut));
		fail("a line beyond the limit must throw");
	}
	catch (const Poco::DataFormatException&)
	{
	}
	try
	{
		static_cast<void>(events("data: " + std::string(40, 'x') + "\ndata: " + std::string(40, 'x') + "\n\n", cut));
		fail("an event beyond the limit must throw");
	}
	catch (const Poco::DataFormatException&)
	{
	}

	// Read in pieces of a few bytes, as a network may deliver them, the
	// streams give the same events: a CR and its LF, a byte order mark and a
	// line may be split between two reads.
	const std::string streams[] = {
		": hello\r\ndata: a\r\ndata:b\r\n\r\nevent: x\ndata:  two spaces\n\nevent: y\n\ndata\rdata: c\r\r",
		"\xEF\xBB\xBF" "data: marked\n\n",
		"\xEF\xBB" "data: x\n\ndata: y\n\n",
		"data: " + std::string(64, 'd') + "\n\n",
		"data: full\n\ndata: cut off",
		"data: last\n"
	};
	for (const std::string& text: streams)
	{
		bool wholeCut = false;
		const std::vector<std::string> whole = events(text, wholeCut);
		for (const std::size_t piece: std::initializer_list<std::size_t>{1, 2, 3, 5})
		{
			bool pieceCut = false;
			assertTrue(events(text, pieceCut, piece) == whole);
			assertEqual(wholeCut, pieceCut);
		}
	}
	try
	{
		static_cast<void>(events("data: " + std::string(200, 'x') + "\n\n", cut, 3));
		fail("a line beyond the limit must throw, also in pieces");
	}
	catch (const Poco::DataFormatException&)
	{
	}

	// A line longer than what the reader takes from the stream at once.
	std::istringstream longStream("data: " + std::string(20000, 'L') + "\r\n\r\ndata: next\n\n");
	EventStreamReader longReader(longStream, 30000);
	EventStreamReader::Event longEvent;
	assertTrue(longReader.next(longEvent));
	assertEqual(std::string(20000, 'L'), longEvent.data);
	assertTrue(longReader.next(longEvent));
	assertEqual(std::string("next"), longEvent.data);
	assertTrue(!longReader.next(longEvent));
	assertTrue(!longReader.cut());
}


void HTTPTest::setUp()
{
}


void HTTPTest::tearDown()
{
}


CppUnit::Test* HTTPTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HTTPTest");

	CppUnit_addTest(pSuite, HTTPTest, testRoundTrip);
	CppUnit_addTest(pSuite, HTTPTest, testStandardHeaders);
	CppUnit_addTest(pSuite, HTTPTest, testParamHeaders);
	CppUnit_addTest(pSuite, HTTPTest, testUnsafeValuesEncoded);
	CppUnit_addTest(pSuite, HTTPTest, testLongParamValues);
	CppUnit_addTest(pSuite, HTTPTest, testInvalidAnnotationsDropped);
	CppUnit_addTest(pSuite, HTTPTest, testErrorReplies);
	CppUnit_addTest(pSuite, HTTPTest, testHttpStatus);
	CppUnit_addTest(pSuite, HTTPTest, testForbiddenWithErrorBody);
	CppUnit_addTest(pSuite, HTTPTest, testLocalHostWithoutProxy);
	CppUnit_addTest(pSuite, HTTPTest, testEventStream);
	CppUnit_addTest(pSuite, HTTPTest, testCutEventStream);
	CppUnit_addTest(pSuite, HTTPTest, testBrokenEvent);
	CppUnit_addTest(pSuite, HTTPTest, testBrokenEventOverTLS);
	CppUnit_addTest(pSuite, HTTPTest, testResponseLimit);
	CppUnit_addTest(pSuite, HTTPTest, testResponseValueLimit);
	CppUnit_addTest(pSuite, HTTPTest, testEventAtResponseLimit);
	CppUnit_addTest(pSuite, HTTPTest, testTimeout);
	CppUnit_addTest(pSuite, HTTPTest, testTimeoutRange);
	CppUnit_addTest(pSuite, HTTPTest, testLongestTimeout);
	CppUnit_addTest(pSuite, HTTPTest, testEventStreamDeadline);
	CppUnit_addTest(pSuite, HTTPTest, testCancelCall);
	CppUnit_addTest(pSuite, HTTPTest, testCancelBeforeSending);
	CppUnit_addTest(pSuite, HTTPTest, testDeadlineOverTLS);
	CppUnit_addTest(pSuite, HTTPTest, testKeptAfterEventStream);
	CppUnit_addTest(pSuite, HTTPTest, testOpenEventStream);
	CppUnit_addTest(pSuite, HTTPTest, testOpenEventStreamOverTLS);
	CppUnit_addTest(pSuite, HTTPTest, testStaleKeepAlive);
	CppUnit_addTest(pSuite, HTTPTest, testLostAnswerNotRepeated);
	CppUnit_addTest(pSuite, HTTPTest, testEarlyUnauthorized);
	CppUnit_addTest(pSuite, HTTPTest, testRenewedOnAnotherConnection);
	CppUnit_addTest(pSuite, HTTPTest, testRenewedOverTLS);
	CppUnit_addTest(pSuite, HTTPTest, testRefusedOverTLS);
	CppUnit_addTest(pSuite, HTTPTest, testEarlyTooLarge);
	CppUnit_addTest(pSuite, HTTPTest, testEarlyTimeout);
	CppUnit_addTest(pSuite, HTTPTest, testTimeoutOfKeptConnection);
	CppUnit_addTest(pSuite, HTTPTest, testAnswersRefused);
	CppUnit_addTest(pSuite, HTTPTest, testBodyBreaksOff);
	CppUnit_addTest(pSuite, HTTPTest, testCutErrorText);
	CppUnit_addTest(pSuite, HTTPTest, testCutUnauthorized);
	CppUnit_addTest(pSuite, HTTPTest, testCutErrorReply);
	CppUnit_addTest(pSuite, HTTPTest, testCutHeadOfRefusal);
	CppUnit_addTest(pSuite, HTTPTest, testRefusedUpload);
	CppUnit_addTest(pSuite, HTTPTest, testHeaderMismatch);
	CppUnit_addTest(pSuite, HTTPTest, testReadsBoundedByTheTimeout);
	CppUnit_addTest(pSuite, HTTPTest, testHeadBoundedByTheTimeout);
	CppUnit_addTest(pSuite, HTTPTest, testStalledHeadBoundedByTheTimeout);
	CppUnit_addTest(pSuite, HTTPTest, testFramingBoundedByTheTimeout);
	CppUnit_addTest(pSuite, HTTPTest, testConnectBoundedByTheTimeout);
	CppUnit_addTest(pSuite, HTTPTest, testHandshakeBoundedByTheTimeout);
	CppUnit_addTest(pSuite, HTTPTest, testTunnelBoundedByTheTimeout);
	CppUnit_addTest(pSuite, HTTPTest, testLateRequest);
	CppUnit_addTest(pSuite, HTTPTest, testEventStreamFraming);
	CppUnit_addTest(pSuite, HTTPTest, testLogShowsNoSecrets);
	CppUnit_addTest(pSuite, HTTPTest, testListWhenLogChannelThrows);
	CppUnit_addTest(pSuite, HTTPTest, testRequestHook);
	CppUnit_addTest(pSuite, HTTPTest, testReplacedHandlerEndsAfterTheLock);
	CppUnit_addTest(pSuite, HTTPTest, testEndpointWithoutPath);
	CppUnit_addTest(pSuite, HTTPTest, testSessionFactory);
	CppUnit_addTest(pSuite, HTTPTest, testHostlessSession);
	CppUnit_addTest(pSuite, HTTPTest, testNullSession);
	CppUnit_addTest(pSuite, HTTPTest, testHttpsNeedsInstantiator);
	CppUnit_addTest(pSuite, HTTPTest, testEventStreamReader);
	CppUnit_addTest(pSuite, HTTPTest, testReadAtMostStopsAtTheLimit);

	return pSuite;
}
