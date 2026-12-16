#include "HTTPReactorServerTest.h"
#include "SendAll.h"
#include "Poco/Net/HTTPReactorServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketReactor.h"
#include "Poco/Net/TCPReactorServerConnection.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/WebSocket.h"
#include "Poco/StreamCopier.h"
#include "Poco/Event.h"
#include "Poco/Thread.h"
#include "Poco/Timespan.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "Poco/SharedPtr.h"
#include "CppUnit/TestSuite.h"
#include "CppUnit/TestCaller.h"
#include <atomic>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>


using Poco::Net::HTTPServerParams;
using Poco::Net::HTTPRequestHandler;
using Poco::Net::HTTPRequestHandlerFactory;
using Poco::Net::HTTPClientSession;
using Poco::Net::HTTPRequest;
using Poco::Net::HTTPResponse;
using Poco::Net::HTTPMessage;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;
using Poco::StreamCopier;

namespace
{
	class EchoBodyRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			if (request.getChunkedTransferEncoding())
				response.setChunkedTransferEncoding(true);
			else if (request.getContentLength() != HTTPMessage::UNKNOWN_CONTENT_LENGTH && request.getContentLength() > 0)
				response.setContentLength(request.getContentLength());
			else if (request.getContentLength() == 0)
				response.setContentLength(0);
			response.setContentType(request.getContentType());
			
			if (request.getContentLength() > 0 || request.getChunkedTransferEncoding())
			{
				std::istream& istr = request.stream();
				std::ostream& ostr = response.send();
				StreamCopier::copyStream(istr, ostr);
				ostr.flush();
			}
			else
			{
				response.send();
			}
		}
	};

	// Throws a Poco exception from the handler. HTTPReactorServer sends a 500
	// then re-throws; the exception propagates out to onRead, which must catch
	// it and close the connection instead of leaking it.
	class ThrowPocoRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest&, HTTPServerResponse&) override
		{
			throw Poco::ApplicationException("intentional handler failure (poco)");
		}
	};

	// Throws a non-Poco exception; HTTPReactorServer does not catch std::
	// exceptions, so this escapes all the way to onRead's std::exception guard.
	class ThrowStdRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest&, HTTPServerResponse&) override
		{
			throw std::runtime_error("intentional handler failure (std)");
		}
	};

	// Sends a large fixed-length body. Used to exercise the send timeout: a
	// client that stops reading makes the server block in send until the
	// timeout fires.
	class BigBodyRequestHandler: public HTTPRequestHandler
	{
	public:
		BigBodyRequestHandler(bool& failed, Poco::Event& stopped, Poco::Event& entered):
			_failed(failed),
			_stopped(stopped),
			_entered(entered)
		{
		}

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			_entered.set();
			static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket().setSendBufferSize(8192);
			const std::size_t chunk = 64 * 1024;
			const int chunks = 512;                 // 32 MiB total
			response.setContentLength(static_cast<Poco::Int64>(chunk) * chunks);
			std::string data(chunk, 'A');
			std::ostream& ostr = response.send();
			for (int i = 0; i < chunks; ++i) ostr.write(data.data(), data.size());
			ostr.flush();
			_failed = ostr.bad();
			_stopped.set();
		}

	private:
		bool& _failed;
		Poco::Event& _stopped;
		Poco::Event& _entered;
	};

	// Writes a chunked body until a write fails, then waits until the client has
	// received everything sent, so that a write after the handler returns would
	// reach the client.
	class StalledChunkedRequestHandler: public HTTPRequestHandler
	{
	public:
		StalledChunkedRequestHandler(bool& failed, Poco::Event& stopped, Poco::Event& drained):
			_failed(failed),
			_stopped(stopped),
			_drained(drained)
		{
		}

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override
		{
			response.setChunkedTransferEncoding(true);
			std::ostream& ostr = response.send();
			const std::string data(64 * 1024, 'A');
			for (int i = 0; i < 1024 && ostr.good(); ++i) ostr.write(data.data(), data.size());
			_failed = ostr.bad();
			_stopped.set();
			_drained.tryWait(10000);
		}

	private:
		bool& _failed;
		Poco::Event& _stopped;
		Poco::Event& _drained;
	};

	class StalledChunkedHandlerFactory: public HTTPRequestHandlerFactory
	{
	public:
		HTTPRequestHandler* createRequestHandler(const HTTPServerRequest&) override
		{
			return new StalledChunkedRequestHandler(failed, stopped, drained);
		}

		bool failed = false;
		Poco::Event stopped;
		Poco::Event drained;
	};

	// Sends a body without a length and without chunked encoding: the end of
	// the connection ends the body.
	class NoLengthRequestHandler: public HTTPRequestHandler
	{
	public:
		static constexpr std::string_view BODY {"no length"};

		NoLengthRequestHandler() = default;
		~NoLengthRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override
		{
			response.send() << BODY;
		}
	};

	class CloseRequestHandler: public HTTPRequestHandler
	{
	public:
		CloseRequestHandler() = default;
		~CloseRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override
		{
			const std::string body("close");
			response.setKeepAlive(false);
			response.sendBuffer(body.data(), body.size());
		}
	};

	class KeepAliveRequestHandler: public HTTPRequestHandler
	{
	public:
		KeepAliveRequestHandler() = default;
		~KeepAliveRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override
		{
			const std::string body("keep-alive");
			response.setKeepAlive(true);
			response.sendBuffer(body.data(), body.size());
		}
	};

	// Accepts a WebSocket, echoes one frame and hands the WebSocket over to
	// the test, which sends on it after the handler has returned.
	class WebSocketHandoffRequestHandler: public HTTPRequestHandler
	{
	public:
		WebSocketHandoffRequestHandler() = delete;

		WebSocketHandoffRequestHandler(std::unique_ptr<Poco::Net::WebSocket>& pWebSocket, Poco::Event& handed):
			_pWebSocket(pWebSocket),
			_handed(handed)
		{
		}

		~WebSocketHandoffRequestHandler() override
		{
			_handed.set();
		}

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			Poco::Net::WebSocket ws(request, response);
			char buffer[256];
			int flags = 0;
			const int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
			ws.sendFrame(buffer, n, flags);
			_pWebSocket = std::make_unique<Poco::Net::WebSocket>(std::move(ws));
		}

	private:
		std::unique_ptr<Poco::Net::WebSocket>& _pWebSocket;
		Poco::Event& _handed;
	};

	class WebSocketHandoffFactory: public HTTPRequestHandlerFactory
	{
	public:
		WebSocketHandoffFactory() = delete;

		WebSocketHandoffFactory(std::unique_ptr<Poco::Net::WebSocket>& pWebSocket, Poco::Event& handed):
			_pWebSocket(pWebSocket),
			_handed(handed)
		{
		}

		~WebSocketHandoffFactory() override = default;

		HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override
		{
			if (request.getURI() == "/ws") return new WebSocketHandoffRequestHandler(_pWebSocket, _handed);
			return new EchoBodyRequestHandler;
		}

	private:
		std::unique_ptr<Poco::Net::WebSocket>& _pWebSocket;
		Poco::Event& _handed;
	};

	// Answers with the client address and the server address of the request.
	class AddressRequestHandler: public HTTPRequestHandler
	{
	public:
		AddressRequestHandler() = default;
		~AddressRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			const std::string body = request.clientAddress().toString() + " " + request.serverAddress().toString();
			response.sendBuffer(body.data(), body.size());
		}
	};

	class RequestHandlerFactory: public HTTPRequestHandlerFactory
	{
	public:
		HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override
		{
			if (request.getURI() == "/unimpl")
			{
				return nullptr;
			}
			if (request.getURI() == "/throw-poco") return new ThrowPocoRequestHandler;
			if (request.getURI() == "/throw-std")  return new ThrowStdRequestHandler;
			if (request.getURI() == "/big")        return new BigBodyRequestHandler(_failed, _stopped, _entered);
			if (request.getURI() == "/nolength")   return new NoLengthRequestHandler;
			if (request.getURI() == "/close")      return new CloseRequestHandler;
			if (request.getURI() == "/keepalive")  return new KeepAliveRequestHandler;
			if (request.getURI() == "/address")    return new AddressRequestHandler;
			return new EchoBodyRequestHandler;
		}

		bool failed() const
		{
			return _failed;
		}

		Poco::Event& stopped()
		{
			return _stopped;
		}

		[[nodiscard]] Poco::Event& entered()
		{
			return _entered;
		}

	private:
		bool _failed = false;
		Poco::Event _stopped;
		Poco::Event _entered;
	};


	// Returns a body of the given size that begins with the URI.
	[[nodiscard]] std::string smallBody(const std::string& uri, std::size_t size)
	{
		std::string body(uri);
		body.resize(size, '.');
		return body;
	}


	// Answers with smallBody() and counts the requests answered. The send buffer
	// of the connection is set to 8 KB, so that a few responses that are not read
	// fill it; a fixed size also keeps Linux from growing it.
	class SmallBodyRequestHandler: public HTTPRequestHandler
	{
	public:
		SmallBodyRequestHandler() = delete;

		SmallBodyRequestHandler(std::atomic<int>& handled, std::size_t bodySize):
			_handled(handled),
			_bodySize(bodySize)
		{
		}

		~SmallBodyRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket().setSendBufferSize(8192);
			const std::string body = smallBody(request.getURI(), _bodySize);
			response.sendBuffer(body.data(), body.size());
			++_handled;
		}

	private:
		std::atomic<int>& _handled;
		std::size_t _bodySize;
	};


	class SmallBodyHandlerFactory: public HTTPRequestHandlerFactory
	{
	public:
		SmallBodyHandlerFactory() = delete;

		explicit SmallBodyHandlerFactory(std::size_t bodySize): _bodySize(bodySize)
		{
		}

		~SmallBodyHandlerFactory() override = default;

		HTTPRequestHandler* createRequestHandler(const HTTPServerRequest&) override
		{
			return new SmallBodyRequestHandler(_handled, _bodySize);
		}

		[[nodiscard]] const std::atomic<int>& handled() const
			/// Returns the number of requests answered.
		{
			return _handled;
		}

	private:
		std::atomic<int> _handled {0};
		std::size_t _bodySize;
	};


	// A client that does not read the responses until the test does. The
	// destructor releases it: it shuts the connection down, which ends a send of
	// its own that waits, and resets it, which ends a send of the server that
	// waits, so that the server can stop.
	class UnreadClient
	{
	public:
		UnreadClient() = delete;
		UnreadClient(const UnreadClient&) = delete;
		UnreadClient& operator = (const UnreadClient&) = delete;

		explicit UnreadClient(int port)
		{
			_socket.setReceiveBufferSize(8192);
			_socket.connect(Poco::Net::SocketAddress("127.0.0.1", port));
			_socket.setReceiveTimeout(Poco::Timespan(10, 0));
		}

		~UnreadClient()
		{
			release();
		}

		void send(const std::string& requests)
			/// Sends the requests in a thread of its own.
		{
			_sender.startFunc([this, requests]
			{
				try
				{
					sendAll(_socket, requests);
					_sent = true;
				}
				catch (const Poco::Exception&)
				{
				}
			});
		}

		[[nodiscard]] bool sent()
			/// Waits, at most 10 s, until send() has ended; returns true if every request was sent.
		{
			return _sender.tryJoin(10000) && _sent;
		}

		[[nodiscard]] Poco::Net::StreamSocket& socket()
		{
			return _socket;
		}

		void release() noexcept
		{
			try
			{
				_socket.shutdown();
			}
			catch (...)
			{
			}
			try
			{
				_sender.join();
				_socket.setLinger(true, 0);
				_socket.close();
			}
			catch (...)
			{
			}
		}

	private:
		Poco::Net::StreamSocket _socket {Poco::Net::IPAddress::IPv4};
		Poco::Thread _sender;
		std::atomic<bool> _sent {false};
	};


	// One reactor serves every connection, so that a connection that holds it
	// holds the others.
	[[nodiscard]] HTTPServerParams::Ptr oneReactorParams()
	{
		HTTPServerParams::Ptr pParams = new HTTPServerParams;
		pParams->setReactorMode(true);
		pParams->setAcceptorNum(1);
		pParams->setUseSelfReactor(true);
		return pParams;
	}


	// Returns the given number of pipelined requests, and the bodies of the
	// responses in order.
	[[nodiscard]] std::string smallBodyRequests(int count, std::size_t bodySize, std::vector<std::string>& bodies)
	{
		std::string requests;
		for (int i = 0; i < count; ++i)
		{
			const std::string uri = "/small/" + Poco::NumberFormatter::format0(i, 5);
			bodies.push_back(smallBody(uri, bodySize));
			requests += "GET " + uri + " HTTP/1.1\r\nHost: x\r\n\r\n";
		}
		return requests;
	}


	// Waits, at most 30 s, until a count above 0 has not changed for 500 ms.
	// Returns false if it reaches limit or does not settle.
	[[nodiscard]] bool settles(const std::atomic<int>& count, int limit)
	{
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		int last = count;
		while (std::chrono::steady_clock::now() < end)
		{
			Poco::Thread::sleep(500);
			const int current = count;
			if (current >= limit) return false;
			if (current == last && current > 0) return true;
			last = current;
		}
		return false;
	}


	[[nodiscard]] Poco::Net::StreamSocket connectClient(int port)
	{
		Poco::Net::StreamSocket s;
		s.connect(Poco::Net::SocketAddress("127.0.0.1", port));
		s.setReceiveTimeout(Poco::Timespan(5, 0));
		return s;
	}


	// Completes the WebSocket handshake for /ws.
	[[nodiscard]] Poco::Net::WebSocket openWebSocket(int port, const Poco::Timespan& receiveTimeout = Poco::Timespan(5, 0))
	{
		HTTPClientSession cs("127.0.0.1", static_cast<Poco::UInt16>(port));
		HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPMessage::HTTP_1_1);
		HTTPResponse response;
		Poco::Net::WebSocket ws(cs, request, response);
		ws.setReceiveTimeout(receiveTimeout);
		return ws;
	}


	// Opens a raw keep-alive connection and completes the given number of
	// request/response round trips, proving the connection is open and
	// reusable when the caller proceeds (e.g. to stop the server).
	Poco::Net::StreamSocket openKeepAliveConnection(int port, int roundTrips)
	{
		Poco::Net::StreamSocket s = connectClient(port);
		for (int i = 0; i < roundTrips; ++i)
		{
			std::string req("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 4\r\n\r\nping");
			s.sendBytes(req.data(), static_cast<int>(req.size()));
			std::string resp;
			char buf[4096];
			while (resp.find("ping") == std::string::npos)
			{
				int n = s.receiveBytes(buf, sizeof(buf));
				if (n <= 0) throw Poco::IOException("connection closed before stop");
				resp.append(buf, n);
			}
		}
		return s;
	}

	// True if the connection is closed (EOF or reset), false on a receive
	// timeout, i.e. a connection left open.
	bool connectionClosed(Poco::Net::StreamSocket& s)
	{
		char buf[256];
		try
		{
			return s.receiveBytes(buf, sizeof(buf)) == 0;
		}
		catch (const Poco::TimeoutException&)
		{
			return false;
		}
		catch (const Poco::Net::NetException&)
		{
			return true;
		}
	}


	[[nodiscard]] std::string postRequest(const std::string& body, const std::string& headers = "")
	{
		return "POST / HTTP/1.1\r\nHost: x\r\nContent-Length: " + Poco::NumberFormatter::format(body.size()) + "\r\n" + headers + "\r\n" + body;
	}


	// Appends what is received until the peer closes the connection. Returns
	// false on a receive timeout; a reset propagates as NetException.
	[[nodiscard]] bool readToEnd(Poco::Net::StreamSocket& s, std::string& data)
	{
		char buf[4096];
		try
		{
			int n = s.receiveBytes(buf, sizeof(buf));
			while (n > 0)
			{
				data.append(buf, n);
				n = s.receiveBytes(buf, sizeof(buf));
			}
			return true;
		}
		catch (const Poco::TimeoutException&)
		{
			return false;
		}
	}


	// Sends the requests on a new connection and appends what is received
	// until the server closes it. Returns false on a receive timeout.
	[[nodiscard]] bool exchange(int port, const std::string& requests, std::string& data)
	{
		Poco::Net::StreamSocket s = connectClient(port);
		sendAll(s, requests);
		return readToEnd(s, data);
	}


	// Opens a connection with the given receive timeout, sends the request and
	// appends what is received until the server closes the connection. Returns
	// false on a receive timeout.
	[[nodiscard]] bool exchangeWithin(int port, const std::string& request, const Poco::Timespan& timeout, std::string& data)
	{
		Poco::Net::StreamSocket s;
		s.connect(Poco::Net::SocketAddress("127.0.0.1", port));
		s.setReceiveTimeout(timeout);
		sendAll(s, request);
		return readToEnd(s, data);
	}


	// Receives until the parts have arrived in the given order and appends what
	// is received. Returns false on a receive timeout or if the peer closes before.
	[[nodiscard]] bool receiveInOrder(Poco::Net::StreamSocket& s, const std::vector<std::string>& parts, std::string& data)
	{
		char buf[16384];
		std::size_t pos = 0;
		std::size_t next = 0;
		try
		{
			while (next < parts.size())
			{
				const int n = s.receiveBytes(buf, sizeof(buf));
				if (n <= 0) return false;
				data.append(buf, n);
				for (std::size_t found = data.find(parts[next], pos); found != std::string::npos; found = data.find(parts[next], pos))
				{
					pos = found + parts[next].size();
					if (++next == parts.size()) break;
				}
			}
			return true;
		}
		catch (const Poco::TimeoutException&)
		{
			return false;
		}
	}


	// True if data contains the parts in the given order, without overlap.
	[[nodiscard]] bool inOrder(const std::string& data, const std::vector<std::string>& parts)
	{
		std::size_t pos = 0;
		for (const std::string& part: parts)
		{
			pos = data.find(part, pos);
			if (pos == std::string::npos) return false;
			pos += part.size();
		}
		return true;
	}


	// Number of non-overlapping occurrences of what in data.
	[[nodiscard]] std::size_t countOf(const std::string& data, const std::string& what)
	{
		std::size_t count = 0;
		for (std::size_t pos = data.find(what); pos != std::string::npos; pos = data.find(what, pos + what.size()))
		{
			++count;
		}
		return count;
	}


	// Returns the payload of one received frame.
	[[nodiscard]] std::string receivedText(Poco::Net::WebSocket& ws)
	{
		char buffer[256];
		int flags = 0;
		const int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
		return n > 0 ? std::string(buffer, n) : std::string();
	}
}

HTTPReactorServerTest::HTTPReactorServerTest(const std::string& name): CppUnit::TestCase(name)
{
}

HTTPReactorServerTest::~HTTPReactorServerTest()
{
}

void HTTPReactorServerTest::testBodyWithContentLength()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	std::string body("Hello World");
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setContentLength((int) body.length());
	request.setContentType("text/plain");
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& responseStream = cs.receiveResponse(response);
	rbody.assign((std::istreambuf_iterator<char>(responseStream)), std::istreambuf_iterator<char>());
	
	assertTrue(response.getContentLength() == body.size());
	assertTrue(rbody == body);

	srv.stop();
}

void HTTPReactorServerTest::testBodyWithChunkedTransferEncoding()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	std::string body("Testing chunked");
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setContentType("text/plain");
	request.setChunkedTransferEncoding(true);
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response); rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());

	assertTrue(response.getChunkedTransferEncoding());
	assertTrue(rbody == body);
	srv.stop();
}

void HTTPReactorServerTest::testBodyReadTwice()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	std::string body("Testing body twice");
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setContentLength((int) body.length());
	request.setContentType("text/plain");
	cs.sendRequest(request) << body;
	HTTPResponse response;

	std::istream& istr = cs.receiveResponse(response);

	char buffer1[32];
	istr.read(buffer1, 10);
	int n1 = istr.gcount();
	char buffer2[32];
	istr.read(buffer2, sizeof(buffer2));
	int n2 = istr.gcount();

	std::string fullBody = std::string(buffer1, n1) + std::string(buffer2, n2);

	assertTrue(fullBody == body);
	srv.stop();
}

void HTTPReactorServerTest::testMultipleRequests()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	for (int i = 0; i < 3; ++i)
	{
		HTTPClientSession cs("127.0.0.1", port);
		std::string body("Request " + std::to_string(i + 1));
		HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
		request.setContentLength((int) body.length());
		cs.sendRequest(request) << body;
		HTTPResponse response;
		std::string rbody;
		std::istream& rs = cs.receiveResponse(response); rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());
		assertTrue(rbody == body);
	}
	srv.stop();
}

void HTTPReactorServerTest::testKeepAliveRequests()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	cs.setKeepAlive(true);

	for (int i = 0; i < 2; ++i)
	{
		std::string body("KA " + std::to_string(i + 1));
		HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
		request.setContentLength((int) body.length());
		cs.sendRequest(request) << body;
		HTTPResponse response;
		std::string rbody;
		std::istream& rs = cs.receiveResponse(response); rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());
		assertTrue(response.getKeepAlive());
		assertTrue(rbody == body);
	}

	cs.setKeepAlive(false);
	std::string body("Final");
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setContentLength((int) body.length());
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response); rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());
	assertTrue(!response.getKeepAlive());
	assertTrue(rbody == body);
	srv.stop();
}

void HTTPReactorServerTest::testStickyBufferWithBody()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	std::string body(5000, 'x');
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setContentLength((int) body.length());
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response); rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());

	assertTrue(rbody == body);
	srv.stop();
}

void HTTPReactorServerTest::testEmptyBody()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	std::string body = "";
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setContentLength(0);
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response); rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());

	assertTrue(rbody.empty());
	srv.stop();
}

void HTTPReactorServerTest::testLargeBody()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	std::string body(50000, 'A');
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setContentLength((int) body.length());
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response); rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());

	assertTrue(rbody == body);
	srv.stop();
}

void HTTPReactorServerTest::testChunkedMultipleChunks()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	std::string body(20000, 'B');
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setChunkedTransferEncoding(true);
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response); rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());

	assertTrue(response.getChunkedTransferEncoding());
	assertTrue(rbody == body);
	srv.stop();
}

void HTTPReactorServerTest::testMixedRequests()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	cs.setKeepAlive(true);

	std::string body1("First");
	HTTPRequest request1("POST", "/", HTTPMessage::HTTP_1_1);
	request1.setContentLength((int) body1.length());
	cs.sendRequest(request1) << body1;
	HTTPResponse response1;
	std::string rbody1;
	cs.receiveResponse(response1) >> rbody1;
	assertTrue(rbody1 == body1);

	HTTPRequest request2("POST", "/", HTTPMessage::HTTP_1_1);
	request2.setChunkedTransferEncoding(true);
	std::string body2("Second");
	cs.sendRequest(request2) << body2;
	HTTPResponse response2;
	std::string rbody2;
	cs.receiveResponse(response2) >> rbody2;
	assertTrue(response2.getChunkedTransferEncoding());
	assertTrue(rbody2 == body2);
	srv.stop();
}

void HTTPReactorServerTest::testContentLengthZero()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	HTTPRequest request("GET", "/");
	request.setContentLength(0);
	cs.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = cs.receiveResponse(response);
	std::string rbody;
	
	rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());
	
	assertTrue(rbody.empty());
	srv.stop();
}

void HTTPReactorServerTest::testChunkedWithEmptyChunks()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setChunkedTransferEncoding(true);
	std::string body = "";
	cs.sendRequest(request) << body;

	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response);
	rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());

	assertTrue(response.getChunkedTransferEncoding());
	assertTrue(rbody.empty());
	srv.stop();
}

void HTTPReactorServerTest::testConcurrentRequests()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	for (int i = 0; i < 5; ++i)
	{
		HTTPClientSession cs("127.0.0.1", port);
		std::string body("Req " + std::to_string(i));
		HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
		request.setContentLength((int) body.length());
		cs.sendRequest(request) << body;
		HTTPResponse response;
		std::string rbody;
		std::istream& rs = cs.receiveResponse(response);
		rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());
		assertTrue(rbody == body);
	}
	srv.stop();
}

void HTTPReactorServerTest::testUseSelfReactor()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setReactorMode(true);
	pParams->setUseSelfReactor(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	std::string body("Test SelfReactor");
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setContentLength((int) body.length());
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response);
	rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());
	assertTrue(response.getContentLength() == body.size());
	assertTrue(rbody == body);
	srv.stop();
}

void HTTPReactorServerTest::testNotImplementedResponseWithKeepAlive()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	cs.setKeepAlive(true);
	HTTPRequest request("GET", "/unimpl", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	HTTPResponse response;
	cs.receiveResponse(response);
	assertTrue(response.getStatus() == Poco::Net::HTTPResponse::HTTP_NOT_IMPLEMENTED);
	assertTrue(!response.getKeepAlive());
	assertTrue(cs.getKeepAlive());

	HTTPRequest request2("GET", "/", HTTPMessage::HTTP_1_1);
	request2.setContentLength(0);
	cs.sendRequest(request2);
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response);
	rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());
	assertTrue(response.getStatus() == Poco::Net::HTTPResponse::HTTP_OK);
	assertTrue(response.getKeepAlive());
	assertTrue(rbody.empty());
	srv.stop();
}


void HTTPReactorServerTest::testSendTimeoutParam()
{
	// The new opt-in param defaults to disabled (0) so existing TCPServer users
	// are unaffected, and round-trips when set.
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	assertTrue(pParams->getSendTimeout().totalMicroseconds() == 0);
	pParams->setSendTimeout(Poco::Timespan(5, 0));
	assertTrue(pParams->getSendTimeout() == Poco::Timespan(5, 0));
}

void HTTPReactorServerTest::testClientAbortKeepsServerAlive()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(2);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();
	int port = srv.port();

	// Liveness guard for the new error-close path: abusively abort many
	// connections (connect, send a partial request, close with linger 0 so the
	// OS sends a RST). On a blocking accepted socket the reset makes
	// receiveBytes throw out of onRead, which must run handleClose and leave the
	// server serving. This is a crash/hang/deadlock smoke test - it does not by
	// itself prove the fd-leak/hot-spin is gone (the reactor thread survives a
	// swallowed exception even unpatched). testSendTimeoutClosesStalledClient is
	// the behavioral guard for the fix.
	for (int i = 0; i < 50; ++i)
	{
		Poco::Net::StreamSocket s;
		s.connect(Poco::Net::SocketAddress("127.0.0.1", port));
		s.setLinger(true, 0);                       // close -> RST
		std::string partial("GET / HTTP/1.1\r\nHost: x\r\n");  // no terminating blank line
		s.sendBytes(partial.data(), static_cast<int>(partial.size()));
		s.close();                                  // abortive
	}

	HTTPClientSession cs("127.0.0.1", port);
	cs.setTimeout(Poco::Timespan(10, 0));   // fail fast if a regression wedges the server
	std::string body("still alive");
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setContentLength((int) body.length());
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response);
	rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());
	assertTrue(rbody == body);
	srv.stop();
}

void HTTPReactorServerTest::testHandlerExceptionKeepsServerAlive()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(2);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();
	int port = srv.port();

	// Liveness guard: fire requests at handlers that throw a Poco and a non-Poco
	// exception. onRead must catch both and close cleanly, leaving the server
	// serving. Short client timeouts so a regression that fails to close (the
	// pre-fix behavior on the std path, where the socket is never shut) fails
	// this test in seconds instead of stalling on the 60 s default timeout.
	const char* uris[] = { "/throw-poco", "/throw-std" };
	for (const char* uri : uris)
	{
		try
		{
			HTTPClientSession cs("127.0.0.1", port);
			cs.setTimeout(Poco::Timespan(10, 0));
			HTTPRequest request("GET", uri, HTTPMessage::HTTP_1_1);
			request.setContentLength(0);
			cs.sendRequest(request);
			HTTPResponse response;
			std::string rbody;
			std::istream& rs = cs.receiveResponse(response);
			rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());
			// A 500 (poco path) or a reset (std path) are both acceptable; we
			// only care that the server survives, asserted by the request below.
		}
		catch (const Poco::Exception&)
		{
		}
	}

	HTTPClientSession cs("127.0.0.1", port);
	cs.setTimeout(Poco::Timespan(10, 0));
	std::string body("still serving");
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setContentLength((int) body.length());
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response);
	rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());
	assertTrue(rbody == body);
	srv.stop();
}

void HTTPReactorServerTest::testOnErrorPreservesExceptionType()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setReactorMode(true);
	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);

	// onError() rethrows the exception it is handed. It MUST preserve the dynamic
	// type: onRead classifies failures with dynamic_cast to keep routine client
	// churn (reset/abort/timeout) at debug and only log genuine faults at error.
	// `throw ex` on a Poco::Exception& slices to the base class, so every such
	// disconnect would be misreported as an error — silently defeating the
	// classification while everything still "works". Assert the derived type
	// survives, for a Net exception and for a Foundation one.
	try
	{
		srv.onError(Poco::Net::ConnectionResetException("reset"));
		fail("onError must rethrow");
	}
	catch (const Poco::Net::ConnectionResetException&) { }
	catch (const Poco::Exception&)
	{
		fail("ConnectionResetException was sliced to Poco::Exception");
	}

	try
	{
		srv.onError(Poco::TimeoutException("timeout"));
		fail("onError must rethrow");
	}
	catch (const Poco::TimeoutException&) { }
	catch (const Poco::Exception&)
	{
		fail("TimeoutException was sliced to Poco::Exception");
	}

	// A plain Poco::Exception must still round-trip with its payload intact.
	// Prefix, NOT equality: under ENABLE_TRACE (which every CI job sets) the
	// Exception constructor APPENDS a captured stack trace to _msg — see
	// Foundation/src/Exception.cpp — so message() is "plain\n<trace>" there and
	// exactly "plain" in a default build. Asserting the prefix holds in both.
	try
	{
		srv.onError(Poco::Exception("plain"));
		fail("onError must rethrow");
	}
	catch (const Poco::Exception& e)
	{
		assertTrue(std::string(e.message()).rfind("plain", 0) == 0);
	}
}


void HTTPReactorServerTest::testSendTimeoutClosesStalledClient()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(2);
	pParams->setReactorMode(true);
	pParams->setSendTimeout(Poco::Timespan(1, 0));   // 1 s

	RequestHandlerFactory* factory = new RequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, pParams, factory);
	srv.start();
	int port = srv.port();

	// Request a 32 MiB body, then STOP reading. The server fills the socket
	// buffers and blocks in send; the send timeout turns that into a bounded
	// wait instead of wedging the worker reactor forever. After the timeout
	// fires the response is abandoned, so when we finally drain we hit EOF
	// quickly having received far less than the full body. Without the timeout
	// (or without a client that eventually reads) the send would block forever.
	Poco::Net::StreamSocket s(Poco::Net::IPAddress::IPv4);
	try
	{
		s.setReceiveBufferSize(8192);
		s.connect(Poco::Net::SocketAddress("127.0.0.1", port));
		std::string req("GET /big HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
		s.sendBytes(req.data(), static_cast<int>(req.size()));

		// Give the server's send time to stall and time out (timeout is 1 s).
		assertTrue(factory->stopped().tryWait(15000));
		assertTrue(factory->failed());

		s.setReceiveTimeout(Poco::Timespan(5, 0));
		std::size_t total = 0;
		bool closed = false;
		char buf[16 * 1024];
		try
		{
			while (true)
			{
				int n = s.receiveBytes(buf, sizeof(buf));
				if (n <= 0) { closed = true; break; }
				total += static_cast<std::size_t>(n);
				if (total > 48u * 1024 * 1024) break;    // safety bound
			}
		}
		catch (const Poco::TimeoutException&)
		{
			fail("Connection remained open after the send timeout");
		}
		catch (const Poco::Net::NetException&)
		{
			closed = true;                               // reset also means closed
		}
		s.close();

		assertTrue(closed);
		// Truncated well below the 32 MiB body: the stalled send was aborted rather
		// than run to completion once we started reading.
		assertTrue(total < 16u * 1024 * 1024);
	}
	catch (...)
	{
		s.close();
		srv.stop();
		throw;
	}
	srv.stop();
}

void HTTPReactorServerTest::testStopClosesConnections()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();
	int port = srv.port();

	// Two round trips prove the keep-alive connection is open and reusable
	// at the moment the server stops, so the EOF below can only come from
	// the shutdown path.
	Poco::Net::StreamSocket s = openKeepAliveConnection(port, 2);

	// stop() joins the reactor threads, so the ShutdownNotification has been
	// dispatched by the time it returns. The connection must be closed then:
	// expect EOF (or a reset), not a receive timeout, while the server object
	// is still alive.
	srv.stop();
	assertTrue(connectionClosed(s));
}

void HTTPReactorServerTest::testStopClosesMultipleConnections()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(2);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();
	int port = srv.port();

	// The shutdown broadcast iterates the notifier list while each closing
	// connection removes itself from it; several connections make that
	// erase-while-dispatching path observable.
	std::vector<Poco::Net::StreamSocket> sockets;
	for (int i = 0; i < 4; ++i)
	{
		sockets.push_back(openKeepAliveConnection(port, 1));
	}

	srv.stop();
	for (auto& s : sockets)
	{
		assertTrue(connectionClosed(s));
	}
}

void HTTPReactorServerTest::testStopClosesConnectionsSelfReactor()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setReactorMode(true);
	pParams->setUseSelfReactor(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();
	int port = srv.port();

	// In self-reactor mode the connections share the acceptor's reactor, so
	// the shutdown broadcast also visits the acceptor's own notifier.
	std::vector<Poco::Net::StreamSocket> sockets;
	for (int i = 0; i < 2; ++i)
	{
		sockets.push_back(openKeepAliveConnection(port, 1));
	}

	srv.stop();
	for (auto& s : sockets)
	{
		assertTrue(connectionClosed(s));
	}
}

namespace
{
	// Exposes the protected error broadcast, standing in for an exception
	// escaping a handler on the reactor.
	class ErrorBroadcastReactor: public Poco::Net::SocketReactor
	{
	public:
		using Poco::Net::SocketReactor::onError;
	};
}

void HTTPReactorServerTest::testReactorErrorClosesConnection()
{
	ErrorBroadcastReactor reactor;
	Poco::Thread thread;
	thread.start(reactor);

	Poco::Net::ServerSocket ss(Poco::Net::SocketAddress("127.0.0.1", 0));
	Poco::Net::StreamSocket client;
	client.connect(ss.address());
	client.setReceiveTimeout(Poco::Timespan(5, 0));
	Poco::Net::StreamSocket accepted = ss.acceptConnection();

	auto conn = std::make_shared<Poco::Net::TCPReactorServerConnection>(accepted, reactor);
	conn->initialize();
	// Drop the local socket and connection references: only the reactor's
	// observers keep the connection (and its fd) alive, as in the server.
	accepted = Poco::Net::StreamSocket();
	conn.reset();

	// The error broadcast must reach the connection through the registered
	// ErrorNotification observer and close it.
	reactor.onError(0, "simulated reactor error");
	assertTrue(connectionClosed(client));

	reactor.stop();
	thread.join();
}
void HTTPReactorServerTest::testIncompleteRequestSizeLimit()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);
	pParams->setMaxPendingRequestSize(64*1024);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// A header that never terminates must not grow the connection buffer
	// indefinitely: the server closes the connection once the limit is passed.
	Poco::Net::StreamSocket ss(Poco::Net::SocketAddress("127.0.0.1", srv.port()));
	const std::string header("GET / HTTP/1.1\r\nHost: test\r\nX-Padding: ");
	ss.sendBytes(header.data(), static_cast<int>(header.size()));
	const std::string chunk(8*1024, 'A');
	// The server must drop the connection close to the limit, not merely at some
	// point: a bound well above it still catches a server that buffers everything.
	const std::size_t bound = 256*1024;
	std::size_t sent = header.size();
	bool closed = false;
	try
	{
		while (!closed && sent < bound)
		{
			ss.sendBytes(chunk.data(), static_cast<int>(chunk.size()));
			sent += chunk.size();
			char discard[256];
			if (ss.poll(Poco::Timespan(0, 100*1000), Poco::Net::Socket::SELECT_READ))
			{
				if (ss.receiveBytes(discard, sizeof(discard)) == 0) closed = true;
			}
		}
	}
	catch (Poco::Exception&)
	{
		closed = true; // peer reset while sending
	}
	ss.close();
	assertTrue (closed);
	assertTrue (sent < bound);

	// A well-formed request on a fresh connection must still be served.
	HTTPClientSession cs("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_POST, "/echo", HTTPMessage::HTTP_1_1);
	std::string body("hello");
	request.setContentLength(static_cast<int>(body.length()));
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response);
	StreamCopier::copyToString(rs, rbody);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (rbody == body);

	srv.stop();
}


void HTTPReactorServerTest::testNonBlockingRejected()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setReactorMode(true);
	pParams->setNonBlocking(true);
	try
	{
		Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
		fail("must throw InvalidArgumentException");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	try
	{
		Poco::Net::HTTPReactorServer srv(Poco::Net::SocketAddress("127.0.0.1", 0), pParams, new RequestHandlerFactory);
		fail("must throw InvalidArgumentException");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
}

void HTTPReactorServerTest::testChunkedSendTimeoutNoLastChunk()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setReactorMode(true);
	pParams->setSendTimeout(Poco::Timespan(0, 200000));
	auto* pFactory = new StalledChunkedHandlerFactory;

	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	srv.start();

	// The client reads only after a write of the handler has timed out.
	Poco::Net::StreamSocket s;
	s.connect(Poco::Net::SocketAddress("127.0.0.1", srv.port()));
	std::string req("GET / HTTP/1.1\r\nHost: x\r\n\r\n");
	s.sendBytes(req.data(), static_cast<int>(req.size()));
	assertTrue (pFactory->stopped.tryWait(10000));
	assertTrue (pFactory->failed);

	// The first receive timeout means that everything sent so far has been
	// received; the handler then returns into an empty send buffer.
	s.setReceiveTimeout(Poco::Timespan(1, 0));
	std::string raw;
	char buf[16 * 1024];
	bool drained = false;
	try
	{
		for (;;)
		{
			try
			{
				const int n = s.receiveBytes(buf, sizeof(buf));
				if (n <= 0) break;
				raw.append(buf, n);
			}
			catch (const Poco::TimeoutException&)
			{
				if (drained) break;
				drained = true;
				pFactory->drained.set();
			}
		}
	}
	catch (const Poco::Net::NetException&)
	{
		// A timed-out send may reset the connection.
	}
	pFactory->drained.set();
	assertTrue (raw.find("\r\n0\r\n\r\n") == std::string::npos);

	srv.stop();
}


void HTTPReactorServerTest::testPipelinedRequestsAnsweredInOrder()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, postRequest("req-1") + postRequest("req-2") + postRequest("req-3"));
	s.shutdownSend();
	std::string data;
	assertTrue (readToEnd(s, data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 3);
	assertTrue (inOrder(data, {"req-1", "req-2", "req-3"}));

	// More than one read of the server, with a request split between two reads.
	constexpr std::size_t REQUEST_COUNT = 100;
	std::vector<std::string> bodies;
	std::string requests100;
	for (std::size_t i = 0; i < REQUEST_COUNT; ++i)
	{
		bodies.push_back("req-" + Poco::NumberFormatter::format0(i + 1, 3));
		requests100 += postRequest(bodies.back());
	}
	Poco::Net::StreamSocket s100 = connectClient(srv.port());
	sendAll(s100, requests100);
	s100.shutdownSend();
	std::string data100;
	assertTrue (readToEnd(s100, data100));
	assertTrue (countOf(data100, "HTTP/1.1 200") == REQUEST_COUNT);
	assertTrue (inOrder(data100, bodies));

	const std::string largeBody(10000, 'b');
	Poco::Net::StreamSocket sLarge = connectClient(srv.port());
	sendAll(sLarge, postRequest(largeBody) + postRequest("req-2"));
	sLarge.shutdownSend();
	std::string dataLarge;
	assertTrue (readToEnd(sLarge, dataLarge));
	assertTrue (countOf(dataLarge, "HTTP/1.1 200") == 2);
	assertTrue (inOrder(dataLarge, {largeBody, "req-2"}));

	srv.stop();
}


void HTTPReactorServerTest::testPipelinedRequestsSplitOverReads()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// The end of the first request and the whole second request arrive in one read.
	// The round trips on another connection, served by the same reactor thread,
	// make sure that the head of the first request has been read before.
	const std::string first = postRequest("req-1");
	const std::string headEnd("\r\n\r\n");
	const std::size_t headSize = first.find(headEnd) + headEnd.size();
	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, first.substr(0, headSize));
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 2);
	sendAll(s, first.substr(headSize) + postRequest("req-2"));
	s.shutdownSend();
	std::string data;
	assertTrue (readToEnd(s, data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 2);
	assertTrue (inOrder(data, {"req-1", "req-2"}));

	// The first request and the beginning of the second one arrive in one read.
	const std::string second = postRequest("req-2");
	constexpr std::size_t SECOND_PART_SIZE = 10;
	Poco::Net::StreamSocket s2 = connectClient(srv.port());
	sendAll(s2, first + second.substr(0, SECOND_PART_SIZE));
	Poco::Net::StreamSocket other2 = openKeepAliveConnection(srv.port(), 2);
	sendAll(s2, second.substr(SECOND_PART_SIZE));
	s2.shutdownSend();
	std::string data2;
	assertTrue (readToEnd(s2, data2));
	assertTrue (countOf(data2, "HTTP/1.1 200") == 2);
	assertTrue (inOrder(data2, {"req-1", "req-2"}));

	other.close();
	other2.close();
	srv.stop();
}


void HTTPReactorServerTest::testMalformedRequestBehindValidOneCloses()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// The client does not close: the server closes after the error. A reset fails the test.
	std::string data;
	assertTrue (exchange(srv.port(), postRequest("req-1") + "GARBAGE\r\n\r\n", data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 1);
	assertTrue (data.find("req-1") != std::string::npos);

	// The server still serves other connections.
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 1);

	other.close();
	srv.stop();
}


void HTTPReactorServerTest::testNoRequestHandledAfterConnectionClose()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// The client does not close: the server ends the stream.
	std::string data;
	assertTrue (exchange(srv.port(), postRequest("req-1") + postRequest("req-2", "Connection: close\r\n") + postRequest("req-3"), data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 2);
	assertTrue (data.find("req-2") != std::string::npos);
	assertTrue (data.find("req-3") == std::string::npos);
	assertTrue (countOf(data, "Connection: Close\r\n") == 1);

	srv.stop();
}


void HTTPReactorServerTest::testDataAfterConnectionCloseDiscarded()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// Data that is still unread when the response is sent: a full close would
	// reset the connection.
	const std::string unread(64 * 1024, 'x');
	std::string data;
	assertTrue (exchange(srv.port(), postRequest("req-1", "Connection: close\r\n") + unread, data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 1);
	assertTrue (data.find("req-1") != std::string::npos);

	srv.stop();
}


void HTTPReactorServerTest::testKeepAliveDisabledEndsConnection()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// An HTTP/1.1 request without a Connection header.
	std::string data;
	assertTrue (exchange(srv.port(), postRequest("req-1"), data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 1);
	assertTrue (data.find("Connection: Close\r\n") != std::string::npos);

	srv.stop();
}


void HTTPReactorServerTest::testResponseWithoutKeepAliveEndsConnection()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// The response stream of a body without a length shuts down the sending side.
	std::string data;
	assertTrue (exchange(srv.port(), "GET /nolength HTTP/1.1\r\nHost: x\r\n\r\n", data));
	assertTrue (data.find("Connection: Close\r\n") != std::string::npos);
	assertTrue (data.ends_with(NoLengthRequestHandler::BODY));

	// The handler ends the connection.
	std::string data2;
	assertTrue (exchange(srv.port(), "GET /close HTTP/1.1\r\nHost: x\r\n\r\n", data2));
	assertTrue (countOf(data2, "HTTP/1.1 200") == 1);
	assertTrue (data2.find("Connection: Close\r\n") != std::string::npos);

	// The error response for a missing handler ends the connection.
	std::string data3;
	assertTrue (exchange(srv.port(), "GET /unimpl HTTP/1.1\r\nHost: x\r\n\r\n", data3));
	assertTrue (countOf(data3, "HTTP/1.1 501") == 1);

	srv.stop();
}


void HTTPReactorServerTest::testHTTP10RequestEndsConnection()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	const std::string body("req-1");
	std::string data;
	assertTrue (exchange(srv.port(), "POST / HTTP/1.0\r\nContent-Length: " + Poco::NumberFormatter::format(body.size()) + "\r\n\r\n" + body, data));
	assertTrue (countOf(data, "HTTP/1.0 200") == 1);
	assertTrue (data.find(body) != std::string::npos);

	srv.stop();
}


void HTTPReactorServerTest::testUpgradedSocketSendsAfterHandler()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);
	std::unique_ptr<Poco::Net::WebSocket> pWebSocket;
	Poco::Event handed;
	Poco::SharedPtr<WebSocketHandoffFactory> pFactory = new WebSocketHandoffFactory(pWebSocket, handed);

	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	srv.start();

	Poco::Net::WebSocket client = openWebSocket(srv.port());
	const std::string first("first");
	client.sendFrame(first.data(), static_cast<int>(first.size()));
	assertTrue (receivedText(client) == first);
	assertTrue (handed.tryWait(5000));
	assertTrue (pWebSocket != nullptr);
	// One round trip on a second connection: the reactor thread has left the
	// request of the WebSocket, including what follows the handler.
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 1);
	// Sent by the test thread, not by the reactor thread.
	const std::string second("second");
	const int secondSize = static_cast<int>(second.size());
	assertTrue (pWebSocket->sendFrame(second.data(), secondSize) == secondSize);
	assertTrue (receivedText(client) == second);

	// No close frame: the reactor would read it as a request.
	client.close();
	other.close();
	pWebSocket.reset();
	srv.stop();
}


void HTTPReactorServerTest::testHandlerKeepAliveDoesNotOverrideClose()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// The client does not close: the server ends the stream.
	std::string data;
	assertTrue (exchange(srv.port(), "GET /keepalive HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n" + postRequest("req-2"), data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 1);
	assertTrue (data.find("req-2") == std::string::npos);

	srv.stop();
}


void HTTPReactorServerTest::unreadResponsesDoNotHoldReactor(int requestCount, std::size_t bodySize)
{
	Poco::SharedPtr<SmallBodyHandlerFactory> pFactory = new SmallBodyHandlerFactory(bodySize);
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	std::vector<std::string> bodies;
	client.send(smallBodyRequests(requestCount, bodySize, bodies));
	if (!settles(pFactory->handled(), requestCount)) fail("no stall reached");

	// served by the same reactor while the first client does not read
	std::string answer;
	if (!exchangeWithin(srv.port(), "GET /small/second HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n", Poco::Timespan(10, 0), answer))
		fail("second client not answered while the first one does not read");
	assertTrue (answer.find(smallBody("/small/second", bodySize)) != std::string::npos);

	std::string data;
	if (!receiveInOrder(client.socket(), bodies, data)) fail("responses to the first client incomplete or out of order");
	assertTrue (countOf(data, "HTTP/1.1 200") == static_cast<std::size_t>(requestCount));
	assertTrue (client.sent());
}


void HTTPReactorServerTest::testUnreadResponsesDoNotHoldReactor()
{
	unreadResponsesDoNotHoldReactor(4000, 1024);
}


void HTTPReactorServerTest::testUnreadSmallResponsesDoNotHoldReactor()
{
	// most requests are handled without a poll of the socket
	unreadResponsesDoNotHoldReactor(20000, 100);
}


void HTTPReactorServerTest::testStopWithUnreadResponses()
{
	constexpr int REQUEST_COUNT = 4000;
	constexpr std::size_t BODY_SIZE = 1024;
	Poco::SharedPtr<SmallBodyHandlerFactory> pFactory = new SmallBodyHandlerFactory(BODY_SIZE);
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	std::vector<std::string> bodies;
	client.send(smallBodyRequests(REQUEST_COUNT, BODY_SIZE, bodies));
	if (!settles(pFactory->handled(), REQUEST_COUNT)) fail("no stall reached");

	Poco::Event stopped;
	Poco::Thread stopper;
	stopper.startFunc([&srv, &stopped]
	{
		srv.stop();
		stopped.set();
	});
	const bool stoppedInTime = stopped.tryWait(10000);
	// lets a server send that waits for the client fail, so that stop() returns
	client.release();
	stopper.join();
	if (!stoppedInTime) fail("server not stopped while a client does not read");
}


void HTTPReactorServerTest::testDefaultSendTimeoutFreesReactor()
{
	HTTPServerParams::Ptr pParams = oneReactorParams();
	pParams->setTimeout(Poco::Timespan(1, 0));
	Poco::SharedPtr<RequestHandlerFactory> pFactory = new RequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	srv.start();

	// The response of 32 MB is not read: the send waits until the timeout of
	// the parameters ends it.
	UnreadClient client(srv.port());
	sendAll(client.socket(), "GET /big HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
	if (!pFactory->entered().tryWait(10000)) fail("request of the first client not handled");

	std::string answer;
	if (!exchangeWithin(srv.port(), "GET / HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n", Poco::Timespan(15, 0), answer))
		fail("second client not answered while a send to the first one waits");
	assertTrue (answer.find("HTTP/1.1 200") == 0);

	bool closed = false;
	try
	{
		std::string received;
		closed = readToEnd(client.socket(), received);
	}
	catch (const Poco::Net::NetException&)
	{
		closed = true;
	}
	if (!closed) fail("connection of the first client not closed");
}


void HTTPReactorServerTest::testAddressesOfPipelinedRequests()
{
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(), new RequestHandlerFactory);
	srv.start();

	Poco::Net::StreamSocket s = connectClient(srv.port());
	const std::string expected = s.address().toString() + " " + s.peerAddress().toString();
	sendAll(s, "GET /address HTTP/1.1\r\nHost: x\r\n\r\nGET /address HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n");
	std::string data;
	assertTrue (readToEnd(s, data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 2);
	assertTrue (countOf(data, expected) == 2);

	srv.stop();
}


void HTTPReactorServerTest::setUp()
{
}

void HTTPReactorServerTest::tearDown()
{
}

CppUnit::Test* HTTPReactorServerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HTTPReactorServerTest");

	CppUnit_addTest(pSuite, HTTPReactorServerTest, testBodyWithContentLength);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testBodyWithChunkedTransferEncoding);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testBodyReadTwice);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testMultipleRequests);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testKeepAliveRequests);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStickyBufferWithBody);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testEmptyBody);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testLargeBody);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testChunkedMultipleChunks);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testMixedRequests);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testContentLengthZero);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testChunkedWithEmptyChunks);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testConcurrentRequests);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testUseSelfReactor);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testNotImplementedResponseWithKeepAlive);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testSendTimeoutParam);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testClientAbortKeepsServerAlive);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHandlerExceptionKeepsServerAlive);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testOnErrorPreservesExceptionType);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testSendTimeoutClosesStalledClient);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopClosesConnections);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopClosesMultipleConnections);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopClosesConnectionsSelfReactor);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testReactorErrorClosesConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testIncompleteRequestSizeLimit);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testNonBlockingRejected);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testChunkedSendTimeoutNoLastChunk);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testPipelinedRequestsAnsweredInOrder);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testPipelinedRequestsSplitOverReads);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testMalformedRequestBehindValidOneCloses);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testNoRequestHandledAfterConnectionClose);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testDataAfterConnectionCloseDiscarded);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testKeepAliveDisabledEndsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testResponseWithoutKeepAliveEndsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHTTP10RequestEndsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testUpgradedSocketSendsAfterHandler);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHandlerKeepAliveDoesNotOverrideClose);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testUnreadResponsesDoNotHoldReactor);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testUnreadSmallResponsesDoNotHoldReactor);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopWithUnreadResponses);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testDefaultSendTimeoutFreesReactor);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testAddressesOfPipelinedRequests);

	return pSuite;
}
