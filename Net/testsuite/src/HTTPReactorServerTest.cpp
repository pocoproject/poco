#include "HTTPReactorServerTest.h"
#include "CollectingChannel.h"
#include "CountingErrorHandler.h"
#include "ErrorHandlerGuard.h"
#include "FillFull.h"
#include "GateGuard.h"
#include "JoinGuard.h"
#include "LoggerGuard.h"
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
#include "Poco/AutoPtr.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include "Poco/StreamCopier.h"
#include "Poco/FileStream.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Event.h"
#include "Poco/Thread.h"
#include "Poco/Timespan.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "Poco/NumberParser.h"
#include "Poco/Clock.h"
#include "Poco/SharedPtr.h"
#include "CppUnit/TestSuite.h"
#include "CppUnit/TestCaller.h"
#include <atomic>
#include <chrono>
#include <ios>
#include <iterator>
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
using CppUnit::waitForCondition;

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

	// Throws a Poco exception with a code that is also an HTTP status.
	// HTTPReactorServer sends a 500 and ends the connection.
	class ThrowPocoRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest&, HTTPServerResponse&) override
		{
			throw Poco::ApplicationException("intentional handler failure (poco)", HTTPResponse::HTTP_NOT_FOUND);
		}
	};

	// Throws a non-Poco exception, which HTTPReactorServer handles in the same way.
	class ThrowStdRequestHandler: public HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest&, HTTPServerResponse&) override
		{
			throw std::runtime_error("intentional handler failure (std)");
		}
	};

	class ThrowTimeoutRequestHandler: public HTTPRequestHandler
	{
	public:
		ThrowTimeoutRequestHandler() = default;
		~ThrowTimeoutRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse&) override
		{
			throw Poco::TimeoutException("the database did not answer");
		}
	};

	// Throws the exception that a request that cannot be read causes.
	class ThrowMessageRequestHandler: public HTTPRequestHandler
	{
	public:
		ThrowMessageRequestHandler() = default;
		~ThrowMessageRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse&) override;
	};


	void ThrowMessageRequestHandler::handleRequest(HTTPServerRequest&, HTTPServerResponse&)
	{
		throw Poco::Net::MessageException("intentional handler failure (message)");
	}


	// Sends a large fixed-length body. A client that stops reading makes the
	// send wait, on a blocking socket or above the maximum pending output size,
	// until the send timeout fires.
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

	// Accepts a WebSocket, echoes one frame if echo is set, and hands the
	// WebSocket over to the test, which uses it after the handler has returned.
	class WebSocketHandoffRequestHandler: public HTTPRequestHandler
	{
	public:
		WebSocketHandoffRequestHandler() = delete;

		WebSocketHandoffRequestHandler(std::unique_ptr<Poco::Net::WebSocket>& pWebSocket, Poco::Event& handed, bool echo):
			_pWebSocket(pWebSocket),
			_handed(handed),
			_echo(echo)
		{
		}

		~WebSocketHandoffRequestHandler() override
		{
			_handed.set();
		}

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			Poco::Net::WebSocket ws(request, response);
			if (_echo)
			{
				char buffer[256];
				int flags = 0;
				const int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
				ws.sendFrame(buffer, n, flags);
			}
			_pWebSocket = std::make_unique<Poco::Net::WebSocket>(std::move(ws));
		}

	private:
		std::unique_ptr<Poco::Net::WebSocket>& _pWebSocket;
		Poco::Event& _handed;
		bool _echo;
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
			if (request.getURI() == "/ws") return new WebSocketHandoffRequestHandler(_pWebSocket, _handed, true);
			if (request.getURI() == "/ws-takeover") return new WebSocketHandoffRequestHandler(_pWebSocket, _handed, false);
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

	// Sends the header and 10 of 100 bytes of the body, then throws.
	class PartialResponseRequestHandler: public HTTPRequestHandler
	{
	public:
		static constexpr std::streamsize CONTENT_LENGTH {100};
		static constexpr std::size_t SENT_SIZE {10};

		PartialResponseRequestHandler() = default;
		~PartialResponseRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override
		{
			response.setContentLength(CONTENT_LENGTH);
			std::ostream& ostr = response.send();
			ostr << std::string(SENT_SIZE, 'p');
			ostr.flush();
			throw Poco::Exception("handler failure after a partial response");
		}
	};

	// Sends one chunk, leaves data in the buffer of the stream and throws.
	class ChunkedThrowingRequestHandler: public HTTPRequestHandler
	{
	public:
		ChunkedThrowingRequestHandler() = default;
		~ChunkedThrowingRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override;
	};


	void ChunkedThrowingRequestHandler::handleRequest(HTTPServerRequest&, HTTPServerResponse& response)
	{
		response.setChunkedTransferEncoding(true);
		std::ostream& ostr = response.send();
		ostr << "sent";
		ostr.flush();
		ostr << "buffered";
		throw Poco::Exception("handler failure within a chunked response");
	}


	// Takes the socket of the request, sends nothing and throws.
	class SocketDetachedThrowingRequestHandler: public HTTPRequestHandler
	{
	public:
		SocketDetachedThrowingRequestHandler() = default;
		~SocketDetachedThrowingRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse&) override
		{
			const Poco::Net::StreamSocket socket(static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket());
			throw Poco::Exception("handler failure after the socket is taken");
		}
	};

	// Answers with 101 for a protocol other than WebSocket and leaves the socket to the server.
	class SwitchingRequestHandler: public HTTPRequestHandler
	{
	public:
		SwitchingRequestHandler() = default;
		~SwitchingRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override
		{
			response.setStatusAndReason(HTTPResponse::HTTP_SWITCHING_PROTOCOLS);
			response.set("Connection", "Upgrade");
			response.set("Upgrade", "other");
			response.send();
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
			if (request.getURI() == "/throw-timeout") return new ThrowTimeoutRequestHandler;
			if (request.getURI() == "/throw-message") return new ThrowMessageRequestHandler;
			if (request.getURI() == "/throw-factory") throw std::runtime_error("intentional factory failure");
			if (request.getURI() == "/big")        return new BigBodyRequestHandler(_failed, _stopped, _entered);
			if (request.getURI() == "/nolength")   return new NoLengthRequestHandler;
			if (request.getURI() == "/close")      return new CloseRequestHandler;
			if (request.getURI() == "/keepalive")  return new KeepAliveRequestHandler;
			if (request.getURI() == "/address")    return new AddressRequestHandler;
			if (request.getURI() == "/partial")    return new PartialResponseRequestHandler;
			if (request.getURI() == "/chunked")    return new ChunkedThrowingRequestHandler;
			if (request.getURI() == "/detached")   return new SocketDetachedThrowingRequestHandler;
			if (request.getURI() == "/switch")     return new SwitchingRequestHandler;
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


	// Answers with a file, which fills the small send buffer if it is not read.
	class FileRequestHandler: public HTTPRequestHandler
	{
	public:
		FileRequestHandler() = delete;

		FileRequestHandler(std::atomic<int>& entered, const std::string& path):
			_entered(entered),
			_path(path)
		{
		}

		~FileRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			++_entered;
			static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket().setSendBufferSize(8192);
			response.sendFile(_path, "application/octet-stream");
		}

	private:
		std::atomic<int>& _entered;
		std::string _path;
	};


	class FileHandlerFactory: public HTTPRequestHandlerFactory
	{
	public:
		FileHandlerFactory()
		{
			constexpr std::size_t FILE_SIZE = 4 * 1024 * 1024;
			Poco::FileOutputStream ostr(_file.path());
			ostr << std::string(FILE_SIZE, 'f');
		}

		~FileHandlerFactory() override = default;

		HTTPRequestHandler* createRequestHandler(const HTTPServerRequest&) override
		{
			return new FileRequestHandler(_entered, _file.path());
		}

		[[nodiscard]] const std::atomic<int>& entered() const
		{
			return _entered;
		}

	private:
		std::atomic<int> _entered {0};
		Poco::TemporaryFile _file;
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


	// Returns true if stop() returns within 10 s although the client does not read.
	[[nodiscard]] bool stopsInTime(Poco::Net::HTTPReactorServer& srv, UnreadClient& client)
	{
		Poco::Thread stopper;
		stopper.startFunc([&srv] { srv.stop(); });
		const bool stopped = stopper.tryJoin(10000);
		// lets a server send that waits for the client fail, so that stop() returns
		client.release();
		stopper.join();
		return stopped;
	}


	// One reactor serves every connection, so that a connection that holds it
	// holds the others.
	[[nodiscard]] HTTPServerParams::Ptr oneReactorParams(int handlerThreads)
	{
		HTTPServerParams::Ptr pParams = new HTTPServerParams;
		pParams->setReactorMode(true);
		pParams->setAcceptorNum(1);
		pParams->setUseSelfReactor(true);
		pParams->setHandlerThreads(handlerThreads);
		return pParams;
	}


	// An acceptor and one worker reactor that serves every connection.
	[[nodiscard]] HTTPServerParams::Ptr workerReactorParams(int handlerThreads)
	{
		HTTPServerParams::Ptr pParams = new HTTPServerParams;
		pParams->setReactorMode(true);
		pParams->setMaxThreads(1);
		pParams->setHandlerThreads(handlerThreads);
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
	// Two round trips: the second one is read after everything that was sent before the first.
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


	[[nodiscard]] std::string postRequest(const std::string& body, const std::string& headers = "", const std::string& uri = "/")
	{
		return "POST " + uri + " HTTP/1.1\r\nHost: x\r\nContent-Length: " + Poco::NumberFormatter::format(body.size()) + "\r\n" + headers + "\r\n" + body;
	}


	constexpr std::size_t SLOW_READ_PART = 64 * 1024;
	const Poco::Timespan SLOW_READ_PAUSE(0, 10000);


	// Appends what is received until the peer closes the connection. Returns
	// false on a receive timeout; a reset propagates as NetException. With
	// pauseAfter, reads as a slow client: pauses for SLOW_READ_PAUSE after each pauseAfter bytes.
	[[nodiscard]] bool readToEnd(Poco::Net::StreamSocket& s, std::string& data, std::size_t pauseAfter = 0)
	{
		char buf[4096];
		try
		{
			std::size_t sincePause = 0;
			int n = s.receiveBytes(buf, sizeof(buf));
			while (n > 0)
			{
				data.append(buf, n);
				sincePause += static_cast<std::size_t>(n);
				if (pauseAfter != 0 && sincePause >= pauseAfter)
				{
					sincePause = 0;
					Poco::Thread::sleep(static_cast<long>(SLOW_READ_PAUSE.totalMilliseconds()));
				}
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


	// Holds the handlers of a test until the test opens it.
	struct Gate
	{
		Poco::Event open {Poco::Event::EVENT_MANUALRESET};
		std::atomic<int> entered {0};
		std::atomic<int> returned {0};
		std::atomic<int> running {0};
		std::atomic<bool> overlapped {false};
			/// Two handlers ran at the same time.
	};


	// Waits until the gate is open, then echoes the request body.
	class GatedRequestHandler: public HTTPRequestHandler
	{
	public:
		GatedRequestHandler() = delete;

		explicit GatedRequestHandler(Gate& gate):
			_gate(gate)
		{
		}

		~GatedRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			if (++_gate.running > 1) _gate.overlapped = true;
			++_gate.entered;
			_gate.open.wait();
			EchoBodyRequestHandler().handleRequest(request, response);
			--_gate.running;
			++_gate.returned;
		}

	private:
		Gate& _gate;
	};


	// A request for /wait waits for the gate; others are echoed at once.
	class GatedRequestHandlerFactory: public HTTPRequestHandlerFactory
	{
	public:
		GatedRequestHandlerFactory() = default;
		~GatedRequestHandlerFactory() override = default;

		HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override
		{
			if (request.getURI() == "/wait") return new GatedRequestHandler(_gate);
			return new EchoBodyRequestHandler;
		}

		[[nodiscard]] Gate& gate()
		{
			return _gate;
		}

	private:
		Gate _gate;
	};


	// Answers a small response and hands a copy of the socket over to the test.
	class SocketSharingRequestHandler: public HTTPRequestHandler
	{
	public:
		SocketSharingRequestHandler() = delete;

		explicit SocketSharingRequestHandler(Poco::Net::StreamSocket& socket):
			_socket(socket)
		{
		}

		~SocketSharingRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			_socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket();
			// A fixed size keeps Linux from growing the buffer.
			_socket.setSendBufferSize(8192);
			const std::string body("shared");
			response.sendBuffer(body.data(), body.size());
		}

	private:
		Poco::Net::StreamSocket& _socket;
	};


	// Takes the socket of the request, hands it over to the test and throws.
	class DetachedSocketHandoffRequestHandler: public HTTPRequestHandler
	{
	public:
		DetachedSocketHandoffRequestHandler() = delete;

		explicit DetachedSocketHandoffRequestHandler(Poco::Net::StreamSocket& socket);

		~DetachedSocketHandoffRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse&) override;

	private:
		Poco::Net::StreamSocket& _socket;
	};


	DetachedSocketHandoffRequestHandler::DetachedSocketHandoffRequestHandler(Poco::Net::StreamSocket& socket):
		_socket(socket)
	{
	}


	void DetachedSocketHandoffRequestHandler::handleRequest(HTTPServerRequest& request, HTTPServerResponse&)
	{
		_socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
		throw Poco::Exception("handler failure after the socket is handed over");
	}


	// A request for /share hands a copy of its socket over, one for /detach the
	// socket itself; others are handled as by GatedRequestHandlerFactory.
	class SocketSharingHandlerFactory: public GatedRequestHandlerFactory
	{
	public:
		SocketSharingHandlerFactory() = default;
		~SocketSharingHandlerFactory() override = default;

		HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override
		{
			if (request.getURI() == "/share") return new SocketSharingRequestHandler(_socket);
			if (request.getURI() == "/detach") return new DetachedSocketHandoffRequestHandler(_socket);
			return GatedRequestHandlerFactory::createRequestHandler(request);
		}

		[[nodiscard]] Poco::Net::StreamSocket takeSocket()
			/// Called once, after the handler for /share or /detach has ended.
		{
			return std::move(_socket);
		}

	private:
		Poco::Net::StreamSocket _socket;
	};


	// Accepts a WebSocket and echoes its frames until the client closes it.
	class WebSocketEchoRequestHandler: public HTTPRequestHandler
	{
	public:
		WebSocketEchoRequestHandler() = default;
		~WebSocketEchoRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			Poco::Net::WebSocket ws(request, response);
			char buffer[256];
			int flags = 0;
			int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
			while (n > 0 && (flags & Poco::Net::WebSocket::FRAME_OP_BITMASK) != Poco::Net::WebSocket::FRAME_OP_CLOSE)
			{
				ws.sendFrame(buffer, n, flags);
				n = ws.receiveFrame(buffer, sizeof(buffer), flags);
			}
		}
	};


	// Refuses a protocol upgrade.
	class RefusingRequestHandler: public HTTPRequestHandler
	{
	public:
		RefusingRequestHandler() = default;
		~RefusingRequestHandler() override = default;

		void handleRequest(HTTPServerRequest&, HTTPServerResponse& response) override
		{
			response.setStatusAndReason(HTTPResponse::HTTP_BAD_REQUEST);
			response.setContentLength(0);
			response.send();
		}
	};


	// /ws gets a WebSocket that echoes frames, /refuse is refused.
	class WebSocketEchoFactory: public HTTPRequestHandlerFactory
	{
	public:
		WebSocketEchoFactory() = default;
		~WebSocketEchoFactory() override = default;

		HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override
		{
			if (request.getURI() == "/ws") return new WebSocketEchoRequestHandler;
			if (request.getURI() == "/refuse") return new RefusingRequestHandler;
			return new EchoBodyRequestHandler;
		}
	};


	constexpr std::string_view OK_STATUS("HTTP/1.1 200");
	constexpr std::string_view HEAD_END("\r\n\r\n");
	constexpr std::size_t PATTERN_BODY_SIZE = 4 * 1024 * 1024;
	constexpr std::size_t PATTERN_WRITE_SIZE = 64 * 1024;
	// More than macOS buffers for a client that does not read.
	constexpr std::size_t BYTE_WRITES_BODY_SIZE = 1024 * 1024;
	constexpr std::size_t PATTERN_PERIOD = 251;


	// The body of response index of a connection: the byte at offset o is
	// (o + index) % PATTERN_PERIOD, so that consecutive writes and responses differ.
	[[nodiscard]] std::string patternBody(std::size_t size, int index)
	{
		std::string body(size, '\0');
		for (std::size_t o = 0; o < size; ++o)
		{
			body[o] = static_cast<char>((o + static_cast<std::size_t>(index)) % PATTERN_PERIOD);
		}
		return body;
	}


	// Returns the position after the response at pos in data if it is a 200
	// response with a body of patternBody(size, index) and, where it has one,
	// a Content-Length of size; otherwise npos.
	[[nodiscard]] std::size_t patternResponseEnd(const std::string& data, std::size_t pos, std::size_t size, int index)
	{
		if (pos >= data.size() || !std::string_view(data).substr(pos).starts_with(OK_STATUS)) return std::string::npos;
		const std::size_t headEnd = data.find(HEAD_END, pos);
		if (headEnd == std::string::npos) return std::string::npos;
		constexpr std::string_view LENGTH_FIELD("\r\nContent-Length: ");
		const std::string_view head = std::string_view(data).substr(pos, headEnd - pos);
		const std::size_t field = head.find(LENGTH_FIELD);
		if (field != std::string_view::npos)
		{
			const std::string_view value = head.substr(field + LENGTH_FIELD.size());
			if (value.substr(0, value.find("\r\n")) != std::to_string(size)) return std::string::npos;
		}
		const std::size_t bodyStart = headEnd + HEAD_END.size();
		if (data.size() - bodyStart < size || data.compare(bodyStart, size, patternBody(size, index)) != 0) return std::string::npos;
		return bodyStart + size;
	}


	// Writes the body that patternResponseEnd() expects for index 0.
	void writePatternFile(const std::string& path)
	{
		const std::string body = patternBody(PATTERN_BODY_SIZE, 0);
		Poco::FileOutputStream ostr(path);
		ostr.write(body.data(), static_cast<std::streamsize>(body.size()));
	}


	// What the handlers of a slow client test record.
	struct ResponseProbe
	{
		Poco::Event entered;
		Poco::Event written;
			/// Set after the last write and flush, before the handler returns or throws.
		std::atomic<bool> good {false};
			/// The response stream was good after the last write.
		std::atomic<int> calls {0};
		std::atomic<bool> blocking {false};
			/// The socket was blocking in a call.
	};


	// Answers /<kind>/<index> with patternBody() of index: length and
	// nolength send 4 MB in writes of 64 KB, with and without a length;
	// throw and nolength-throw then throw; nolength-keepalive then sets
	// keep-alive again; bytes sends 1 MB with a length, one byte per write
	// and flush; file sends the file of the factory; small sends a few bytes.
	// readbody reads the request body, then answers as length; wait-file waits
	// until the client has reset the connection, then answers as file.
	class PatternRequestHandler: public HTTPRequestHandler
	{
	public:
		PatternRequestHandler() = delete;

		PatternRequestHandler(ResponseProbe& probe, const std::string& path):
			_probe(probe),
			_path(path)
		{
		}

		~PatternRequestHandler() override = default;

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			Poco::Net::StreamSocket& socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).socket();
			if (socket.getBlocking()) _probe.blocking = true;
			++_probe.calls;
			socket.setSendBufferSize(8192);
			const std::string& uri = request.getURI();
			const std::size_t slash = uri.rfind('/');
			const std::string kind = uri.substr(1, slash - 1);
			if (kind == "small")
			{
				response.sendBuffer(kind.data(), kind.size());
				return;
			}
			if (kind == "file" || kind == "wait-file")
			{
				_probe.entered.set();
				// poll() leaves the error to the send that follows
				if (kind == "wait-file" && !socket.poll(Poco::Timespan(10, 0), Poco::Net::Socket::SELECT_READ))
				{
					throw Poco::TimeoutException("the client did not reset the connection");
				}
				response.sendFile(_path, "application/octet-stream");
				_probe.good = true;
				_probe.written.set();
				return;
			}
			if (kind == "readbody")
			{
				std::string requestBody;
				StreamCopier::copyToString(request.stream(), requestBody);
			}
			const bool byteWrites = (kind == "bytes");
			// generated before the start that the probe counts from
			const std::string body = patternBody(byteWrites ? BYTE_WRITES_BODY_SIZE : PATTERN_BODY_SIZE, Poco::NumberParser::parse(uri.substr(slash + 1)));
			_probe.entered.set();
			if (byteWrites || kind == "length" || kind == "throw" || kind == "readbody") response.setContentLength(static_cast<std::streamsize>(body.size()));
			std::ostream& ostr = response.send();
			if (byteWrites)
			{
				for (const char c: body)
				{
					ostr.put(c);
					ostr.flush();
				}
			}
			else
			{
				for (std::size_t offset = 0; offset < body.size(); offset += PATTERN_WRITE_SIZE)
				{
					ostr.write(body.data() + offset, static_cast<std::streamsize>(PATTERN_WRITE_SIZE));
				}
			}
			ostr.flush();
			_probe.good = !ostr.bad();
			_probe.written.set();
			if (kind == "throw" || kind == "nolength-throw") throw Poco::Exception("handler failure after the response");
			if (kind == "nolength-keepalive") response.setKeepAlive(true);
		}

	private:
		ResponseProbe& _probe;
		std::string _path;
	};


	// / is echoed, for a further client; other URIs go to PatternRequestHandler.
	class PatternHandlerFactory: public HTTPRequestHandlerFactory
	{
	public:
		explicit PatternHandlerFactory(ResponseProbe& probe, const std::string& path = std::string()):
			_probe(probe),
			_path(path)
		{
		}

		~PatternHandlerFactory() override = default;

		HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override
		{
			if (request.getURI() == "/") return new EchoBodyRequestHandler;
			return new PatternRequestHandler(_probe, _path);
		}

	private:
		ResponseProbe& _probe;
		std::string _path;
	};


	// One reactor, the given maximum pending output size and send timeout.
	[[nodiscard]] HTTPServerParams::Ptr slowClientParams(int handlerThreads, std::size_t maxPendingOutputSize, const Poco::Timespan& sendTimeout = Poco::Timespan(10, 0))
	{
		HTTPServerParams::Ptr pParams = oneReactorParams(handlerThreads);
		pParams->setMaxPendingOutputSize(maxPendingOutputSize);
		pParams->setSendTimeout(sendTimeout);
		return pParams;
	}


	[[nodiscard]] std::string getRequest(const std::string& uri, bool close = false)
	{
		return "GET " + uri + " HTTP/1.1\r\nHost: x\r\n" + (close ? "Connection: close\r\n" : "") + "\r\n";
	}


	[[nodiscard]] std::string upgradeRequest(const std::string& uri, const std::string& protocol = "websocket")
	{
		return "GET " + uri + " HTTP/1.1\r\nHost: x\r\nConnection: Upgrade\r\nUpgrade: " + protocol + "\r\n\r\n";
	}


	// Reads what the client has not read yet. True if a reset ends the connection.
	[[nodiscard]] bool endsWithReset(UnreadClient& client)
	{
		client.socket().setReceiveTimeout(Poco::Timespan(1, 0));
		try
		{
			std::string data;
			if (readToEnd(client.socket(), data)) return false;
			// macOS drops a reset that arrives while the client's window is closed;
			// a segment of the client gets it again.
			sendAll(client.socket(), "x");
			client.socket().setReceiveTimeout(Poco::Timespan(10, 0));
			static_cast<void>(readToEnd(client.socket(), data));
			return false;
		}
		catch (const Poco::Net::ConnectionResetException&)
		{
			return true;
		}
	}


	const Poco::Timespan HANDLER_ENTERED_WITHIN(10, 0);


	// True if the handler has started and, without handler threads, has written
	// its response within 5 s of its start, with its stream good, while the
	// client does not read. Handler threads write blocking: only the start is checked.
	[[nodiscard]] bool writtenWithoutReading(ResponseProbe& probe, int handlerThreads)
	{
		if (!probe.entered.tryWait(static_cast<long>(HANDLER_ENTERED_WITHIN.totalMilliseconds()))) return false;
		if (handlerThreads > 0) return true;
		return probe.written.tryWait(5000) && probe.good;
	}


	// True if a further client is answered within 5 s: less than the send timeout
	// of slowClientParams(), for which a blocking send would hold the reactor.
	[[nodiscard]] bool otherClientAnswered(int port)
	{
		const Poco::Timespan limit(5, 0);
		const Poco::Clock clock;
		std::string answer;
		return exchangeWithin(port, getRequest("/", true), limit, answer) &&
			answer.starts_with(OK_STATUS) && !clock.isElapsed(limit.totalMicroseconds());
	}


	// Sleeps until duration has elapsed since start; a sleep can end early on Windows.
	void sleepUntilElapsed(const Poco::Clock& start, const Poco::Timespan& duration)
	{
		Poco::Clock::ClockDiff left = duration.totalMicroseconds() - start.elapsed();
		while (left > 0)
		{
			Poco::Thread::sleep(static_cast<long>(left / Poco::Timespan::MILLISECONDS) + 1);
			left = duration.totalMicroseconds() - start.elapsed();
		}
	}
}

HTTPReactorServerTest::HTTPReactorServerTest(const std::string& name, int handlerThreads):
	CppUnit::TestCase(name),
	_handlerThreads(handlerThreads)
{
}

HTTPReactorServerTest::~HTTPReactorServerTest() = default;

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
	request.setContentLength(static_cast<int>(body.length()));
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
	request.setContentLength(static_cast<int>(body.length()));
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
		request.setContentLength(static_cast<int>(body.length()));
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
	pParams->setHandlerThreads(_handlerThreads);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	int port = srv.port();

	HTTPClientSession cs("127.0.0.1", port);
	cs.setKeepAlive(true);

	for (int i = 0; i < 2; ++i)
	{
		std::string body("KA " + std::to_string(i + 1));
		HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
		request.setContentLength(static_cast<int>(body.length()));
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
	request.setContentLength(static_cast<int>(body.length()));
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
	request.setContentLength(static_cast<int>(body.length()));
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
	request.setContentLength(static_cast<int>(body.length()));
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
	request1.setContentLength(static_cast<int>(body1.length()));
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
		request.setContentLength(static_cast<int>(body.length()));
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
	request.setContentLength(static_cast<int>(body.length()));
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
	pParams->setHandlerThreads(_handlerThreads);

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
	// OS sends a RST). On an accepted socket the reset makes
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
	request.setContentLength(static_cast<int>(body.length()));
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
	pParams->setHandlerThreads(_handlerThreads);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();
	int port = srv.port();

	// Liveness guard: fire requests at handlers that throw a Poco and a non-Poco
	// exception. The server must catch both and close cleanly, leaving the server
	// serving. Short client timeouts so a regression that fails to close fails
	// this test in seconds instead of stalling on the 60 s default timeout.
	const char* uris[] = { "/throw-poco", "/throw-std" };
	for (const char* uri : uris)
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
		assertTrue(response.getStatus() == HTTPResponse::HTTP_INTERNAL_SERVER_ERROR);
	}

	HTTPClientSession cs("127.0.0.1", port);
	cs.setTimeout(Poco::Timespan(10, 0));
	std::string body("still serving");
	HTTPRequest request("POST", "/", HTTPMessage::HTTP_1_1);
	request.setContentLength(static_cast<int>(body.length()));
	cs.sendRequest(request) << body;
	HTTPResponse response;
	std::string rbody;
	std::istream& rs = cs.receiveResponse(response);
	rbody.assign((std::istreambuf_iterator<char>(rs)), std::istreambuf_iterator<char>());
	assertTrue(rbody == body);
	srv.stop();
}


void HTTPReactorServerTest::testHandlerExceptionIsAnsweredWith500()
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), new RequestHandlerFactory);
	srv.start();

	const std::string uris[] = {"/throw-poco", "/throw-std", "/throw-message", "/throw-factory"};
	for (const std::string& uri: uris)
	{
		// The request behind the failing one is not handled.
		std::string data;
		if (!exchange(srv.port(), getRequest(uri) + postRequest("req-2"), data)) fail("connection left open: " + uri, __LINE__, __FILE__);
		if (!data.starts_with("HTTP/1.1 500")) fail("no 500: " + uri, __LINE__, __FILE__);
		assertTrue (countOf(data, "HTTP/1.1 ") == 1);
		assertTrue (data.find("Connection: Close\r\n") != std::string::npos);
	}

	const bool logged = pChannel->waitFor(std::size(uris));
	srv.stop();
	assertTrue (logged);
	assertEqual (std::size(uris), pChannel->messages().size());
	assertEqual (std::size(uris), pChannel->count(Poco::Message::PRIO_ERROR, "intentional "));
}


void HTTPReactorServerTest::testSendTimeoutClosesStalledClient()
{
	HTTPServerParams* pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(2);
	pParams->setReactorMode(true);
	pParams->setHandlerThreads(_handlerThreads);
	pParams->setSendTimeout(Poco::Timespan(1, 0));   // 1 s
	pParams->setMaxPendingOutputSize(64 * 1024);

	RequestHandlerFactory* factory = new RequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, pParams, factory);
	srv.start();
	int port = srv.port();

	// Request a 32 MiB body, then STOP reading. The server fills the socket
	// buffers, keeps output up to the limit without handler threads, and waits
	// in send; the send timeout turns that into a bounded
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
	pParams->setMaxPendingOutputSize(64 * 1024);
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
	pParams->setHandlerThreads(_handlerThreads);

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
	pParams->setHandlerThreads(_handlerThreads);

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
	pParams->setHandlerThreads(_handlerThreads);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// The client does not close: the server closes after the error. A reset fails the test.
	std::string data;
	assertTrue (exchange(srv.port(), postRequest("req-1") + "GARBAGE\r\n\r\n", data));
	assertTrue (countOf(data, "HTTP/1.1 ") == 2);
	assertTrue (inOrder(data, {"HTTP/1.1 200", "req-1", "HTTP/1.1 400"}));

	// The server still serves other connections.
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 1);

	other.close();
	srv.stop();
}


void HTTPReactorServerTest::testMalformedFramingEndsConnection()
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), new RequestHandlerFactory);
	srv.start();

	const std::string requests[] = {
		// The framing of the first one is valid.
		"GARBAGE\r\n\r\n",
		"POST / HTTP/1.1\r\nHost: x\r\n\rX: y\r\n\r\n",
		"POST / HTTP/1.1\r\nContent-Length: 5x\r\n\r\n",
		"POST / HTTP/1.1\r\nTransfer-Encoding: gzip\r\n\r\n",
		"POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\nx\r\n",
		"GET / HTTP/1.1\r\nX-Padding: " + std::string(10000, 'x') + "\r\n\r\n"};
	// Data that is still unread when the response is sent: a full close would
	// reset the connection.
	const std::string unread(64 * 1024, 'x');
	for (const std::string& request: requests)
	{
		// The client does not close: the receive timeout fails the test.
		std::string data;
		if (!exchange(srv.port(), request + unread, data))
			fail("connection left open: " + request, __LINE__, __FILE__);
		if (!data.starts_with("HTTP/1.1 400")) fail("no 400: " + request, __LINE__, __FILE__);
		assertTrue (countOf(data, "HTTP/1.1 ") == 1);
		assertTrue (data.find("Connection: Close\r\n") != std::string::npos);
	}

	srv.stop();
	assertTrue (pChannel->messages().empty());
}


void HTTPReactorServerTest::testBodyInOneByteChunks()
{
	// Below the maximum pending request size. The time limit requires that the
	// check of the request continues after each read where it stopped.
	constexpr std::size_t REQUEST_SIZE = 8 * 1024 * 1024;
	const Poco::Timespan limit(10, 0);
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), new RequestHandlerFactory);
	srv.start();

	std::string request("POST /keepalive HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n");
	while (request.size() < REQUEST_SIZE) request += "1\r\nA\r\n";
	request += "0\r\n\r\n";
	Poco::Net::StreamSocket s = connectClient(srv.port());
	s.setReceiveTimeout(limit);
	const Poco::Clock start;
	sendAll(s, request);
	std::string data;
	assertTrue (receiveInOrder(s, {"HTTP/1.1 200", "keep-alive"}, data));
	assertTrue (start.elapsed() < limit.totalMicroseconds());

	s.close();
	srv.stop();
}


void HTTPReactorServerTest::testNoRequestHandledAfterConnectionClose()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);
	pParams->setHandlerThreads(_handlerThreads);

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
	pParams->setHandlerThreads(_handlerThreads);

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
	pParams->setHandlerThreads(_handlerThreads);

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
	pParams->setHandlerThreads(_handlerThreads);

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
	pParams->setHandlerThreads(_handlerThreads);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	const std::string body("req-1");
	std::string data;
	assertTrue (exchange(srv.port(), "POST / HTTP/1.0\r\nContent-Length: " + Poco::NumberFormatter::format(body.size()) + "\r\n\r\n" + body, data));
	assertTrue (countOf(data, "HTTP/1.0 200") == 1);
	assertTrue (data.find(body) != std::string::npos);

	srv.stop();
}


void HTTPReactorServerTest::upgradedSocketSendsAfterHandler(int handlerThreads)
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(false);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);
	pParams->setHandlerThreads(handlerThreads);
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
	// After this round trip the server has left the request of the WebSocket.
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 1);
	// Sent by the test thread, not by the reactor thread.
	const std::string second("second");
	const int secondSize = static_cast<int>(second.size());
	assertTrue (pWebSocket->sendFrame(second.data(), secondSize) == secondSize);
	assertTrue (receivedText(client) == second);

	client.close();
	other.close();
	pWebSocket.reset();
	srv.stop();
}


void HTTPReactorServerTest::testUpgradedSocketSendsAfterHandler()
{
	upgradedSocketSendsAfterHandler(0);
}


void HTTPReactorServerTest::testUpgradedSocketSendsAfterHandlerWithHandlerThreads()
{
	upgradedSocketSendsAfterHandler(1);
}


void HTTPReactorServerTest::testHandlerKeepAliveDoesNotOverrideClose()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	pParams->setKeepAlive(true);
	pParams->setMaxThreads(1);
	pParams->setReactorMode(true);
	pParams->setHandlerThreads(_handlerThreads);

	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// The client does not close: the server ends the stream.
	std::string data;
	assertTrue (exchange(srv.port(), "GET /keepalive HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n" + postRequest("req-2"), data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 1);
	assertTrue (data.find("req-2") == std::string::npos);

	srv.stop();
}


void HTTPReactorServerTest::unreadResponsesDoNotHoldReactor(int requestCount, std::size_t bodySize, int handlerThreads)
{
	Poco::SharedPtr<SmallBodyHandlerFactory> pFactory = new SmallBodyHandlerFactory(bodySize);
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(handlerThreads), pFactory);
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
	unreadResponsesDoNotHoldReactor(4000, 1024, 0);
}


void HTTPReactorServerTest::testUnreadResponsesDoNotHoldReactorWithHandlerThreads()
{
	unreadResponsesDoNotHoldReactor(4000, 1024, 2);
}


void HTTPReactorServerTest::testUnreadSmallResponsesDoNotHoldReactor()
{
	// many responses fit in the socket buffers before output is kept
	unreadResponsesDoNotHoldReactor(20000, 100, 0);
}


void HTTPReactorServerTest::stopWithUnreadResponses(int handlerThreads, bool closeSendingSide)
{
	constexpr int REQUEST_COUNT = 4000;
	constexpr std::size_t BODY_SIZE = 1024;
	Poco::SharedPtr<SmallBodyHandlerFactory> pFactory = new SmallBodyHandlerFactory(BODY_SIZE);
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(handlerThreads), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	std::vector<std::string> bodies;
	client.send(smallBodyRequests(REQUEST_COUNT, BODY_SIZE, bodies));
	if (closeSendingSide)
	{
		// settles() gives the reactor thread time to read the end of the stream.
		assertTrue (client.sent());
		client.socket().shutdownSend();
	}
	if (!settles(pFactory->handled(), REQUEST_COUNT)) fail("no stall reached");

	if (!stopsInTime(srv, client)) fail("server not stopped while a client does not read");
}


void HTTPReactorServerTest::testStopWithUnreadResponses()
{
	stopWithUnreadResponses(0, false);
}


void HTTPReactorServerTest::testStopWithUnreadResponsesWithHandlerThreads()
{
	// The send timeout is 60 s.
	stopWithUnreadResponses(1, false);
}


void HTTPReactorServerTest::testStopWithUnreadResponsesAfterSendingSideClosed()
{
	stopWithUnreadResponses(1, true);
}


void HTTPReactorServerTest::testStopWithUnreadResponsesWithTwoHandlerThreads()
{
	stopWithUnreadResponses(2, false);
}


void HTTPReactorServerTest::testStopWithUnreadFileResponse()
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Poco::SharedPtr<FileHandlerFactory> pFactory = new FileHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(1), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), "GET /file HTTP/1.1\r\nHost: x\r\n\r\n");
	assertTrue (waitForCondition([&] { return pFactory->entered() == 1; }, 5000));

	// stop() ends the send; the exception is not reported.
	if (!stopsInTime(srv, client)) fail("server not stopped while a client does not read a file");
	assertTrue (!pChannel->containsErrors());
}


void HTTPReactorServerTest::resetWhileFileSent(int handlerThreads)
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Poco::SharedPtr<FileHandlerFactory> pFactory = new FileHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(handlerThreads), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), "GET /file HTTP/1.1\r\nHost: x\r\n\r\n");
	assertTrue (waitForCondition([&] { return pFactory->entered() == 1; }, 5000));
	char buf[256];
	assertTrue (client.socket().receiveBytes(buf, sizeof(buf)) > 0);
	client.release();
	// Answered after the send of the file has ended.
	std::string data;
	assertTrue (exchange(srv.port(), "HEAD /file HTTP/1.1\r\nHost: x\r\nConnection: close\r\n\r\n", data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 1);

	srv.stop();
	assertTrue (!pChannel->containsErrors());
}


void HTTPReactorServerTest::testResetWhileFileSent()
{
	resetWhileFileSent(0);
}


void HTTPReactorServerTest::testResetWhileFileSentWithHandlerThreads()
{
	resetWhileFileSent(1);
}


void HTTPReactorServerTest::testFileSendTimeoutLogsNoErrorWithHandlerThreads()
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	HTTPServerParams::Ptr pParams = oneReactorParams(1);
	pParams->setSendTimeout(Poco::Timespan(0, 200000));
	Poco::SharedPtr<FileHandlerFactory> pFactory = new FileHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), "GET /file HTTP/1.1\r\nHost: x\r\n\r\n");
	const bool logged = pChannel->waitFor(1);
	client.release();
	srv.stop();

	if (!logged) fail("closed connection not logged");
	assertTrue (pChannel->count(Poco::Message::PRIO_DEBUG, "connection closed: Timeout") == 1);
	assertTrue (!pChannel->containsErrors());
}


void HTTPReactorServerTest::defaultSendTimeoutFreesReactor(int handlerThreads)
{
	HTTPServerParams::Ptr pParams = oneReactorParams(handlerThreads);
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
	assertTrue (answer.starts_with("HTTP/1.1 200"));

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


void HTTPReactorServerTest::testDefaultSendTimeoutFreesReactor()
{
	defaultSendTimeoutFreesReactor(0);
}


void HTTPReactorServerTest::testDefaultSendTimeoutFreesReactorWithHandlerThreads()
{
	// The send to the first client holds the only handler thread.
	defaultSendTimeoutFreesReactor(1);
}


void HTTPReactorServerTest::testAddressesOfPipelinedRequests()
{
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), new RequestHandlerFactory);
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


void HTTPReactorServerTest::testHandlersRunConcurrently()
{
	Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(2), pFactory);
	GateGuard gateGuard(pFactory->gate().open);
	srv.start();

	Poco::Net::StreamSocket s1 = connectClient(srv.port());
	Poco::Net::StreamSocket s2 = connectClient(srv.port());
	sendAll(s1, postRequest("req-1", "", "/wait"));
	sendAll(s2, postRequest("req-2", "", "/wait"));
	assertTrue (waitForCondition([&] { return pFactory->gate().entered == 2; }, 5000));

	pFactory->gate().open.set();
	s1.shutdownSend();
	s2.shutdownSend();
	std::string data1;
	std::string data2;
	assertTrue (readToEnd(s1, data1));
	assertTrue (readToEnd(s2, data2));
	assertTrue (countOf(data1, "HTTP/1.1 200") == 1);
	assertTrue (data1.ends_with("req-1"));
	assertTrue (countOf(data2, "HTTP/1.1 200") == 1);
	assertTrue (data2.ends_with("req-2"));

	srv.stop();
}


void HTTPReactorServerTest::testOneHandlerThreadServesEveryConnection()
{
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(1), new RequestHandlerFactory);
	srv.start();

	constexpr std::size_t CONNECTION_COUNT = 10;
	std::vector<Poco::Net::StreamSocket> clients;
	for (std::size_t i = 0; i < CONNECTION_COUNT; ++i)
	{
		clients.push_back(connectClient(srv.port()));
		sendAll(clients.back(), postRequest("req-" + std::to_string(i)));
	}
	for (std::size_t i = 0; i < CONNECTION_COUNT; ++i)
	{
		clients[i].shutdownSend();
		std::string data;
		assertTrue (readToEnd(clients[i], data));
		assertTrue (countOf(data, "HTTP/1.1 200") == 1);
		assertTrue (data.ends_with("req-" + std::to_string(i)));
	}

	srv.stop();
}


void HTTPReactorServerTest::testPipelinedRequestsWithHandlerThreads()
{
	Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(4), pFactory);
	GateGuard gateGuard(pFactory->gate().open);
	srv.start();

	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, postRequest("req-1", "", "/wait") + postRequest("req-2", "", "/wait") + postRequest("req-3", "", "/wait"));
	assertTrue (waitForCondition([&] { return pFactory->gate().entered == 1; }, 5000));
	// After these round trips the reactor thread has read every request.
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 2);
	assertTrue (pFactory->gate().entered == 1);

	pFactory->gate().open.set();
	s.shutdownSend();
	std::string data;
	assertTrue (readToEnd(s, data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 3);
	assertTrue (inOrder(data, {"req-1", "req-2", "req-3"}));
	assertTrue (!pFactory->gate().overlapped);

	other.close();
	srv.stop();
}


void HTTPReactorServerTest::testRequestReceivedWhileHandled()
{
	Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(3), pFactory);
	GateGuard gateGuard(pFactory->gate().open);
	srv.start();

	Poco::Net::StreamSocket s = connectClient(srv.port());
	Poco::Net::StreamSocket sParts = connectClient(srv.port());
	sendAll(s, postRequest("req-1", "", "/wait"));
	sendAll(sParts, postRequest("req-a", "", "/wait"));
	assertTrue (waitForCondition([&] { return pFactory->gate().entered == 2; }, 5000));

	// The round trips make sure that each part is read before the next is sent.
	const std::string second = postRequest("req-b");
	constexpr std::size_t FIRST_PART_SIZE = 10;
	sendAll(s, postRequest("req-2"));
	sendAll(sParts, second.substr(0, FIRST_PART_SIZE));
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 2);
	sendAll(sParts, second.substr(FIRST_PART_SIZE));
	Poco::Net::StreamSocket other2 = openKeepAliveConnection(srv.port(), 2);

	pFactory->gate().open.set();
	s.shutdownSend();
	sParts.shutdownSend();
	std::string data;
	std::string dataParts;
	assertTrue (readToEnd(s, data));
	assertTrue (readToEnd(sParts, dataParts));
	assertTrue (countOf(data, "HTTP/1.1 200") == 2);
	assertTrue (inOrder(data, {"req-1", "req-2"}));
	assertTrue (countOf(dataParts, "HTTP/1.1 200") == 2);
	assertTrue (inOrder(dataParts, {"req-a", "req-b"}));

	other.close();
	other2.close();
	srv.stop();
}


void HTTPReactorServerTest::testRequestReceivedInPartWhileHandled()
{
	Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
	Gate& gate = pFactory->gate();
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), pFactory);
	GateGuard gateGuard(gate.open);
	srv.start();

	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, postRequest("req-1", "", "/wait"));
	assertTrue (waitForCondition([&] { return gate.entered == 1; }, 5000));
	sendAll(s, "POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nre");
	// After these round trips the part is read.
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 2);

	gate.open.set();
	assertTrue (waitForCondition([&] { return gate.returned == 1; }, 5000));
	std::string data;
	assertTrue (receiveInOrder(s, {"HTTP/1.1 200", "req-1"}, data));
	gate.open.reset();
	// Requests that hold every handler thread: none is left that uses the
	// buffer of the first connection, so the reactor thread has it again.
	std::vector<Poco::Net::StreamSocket> waiting;
	for (int i = 0; i < _handlerThreads; ++i)
	{
		waiting.push_back(connectClient(srv.port()));
		sendAll(waiting.back(), postRequest("wait", "", "/wait"));
	}
	assertTrue (waitForCondition([&] { return gate.entered == 1 + _handlerThreads; }, 5000));

	sendAll(s, "q-2\r\n0\r\n\r\n" + postRequest("req-3"));
	assertTrue (waitForCondition([&] { return srv.queuedRequests() == 1; }, 5000));
	gate.open.set();
	s.shutdownSend();
	assertTrue (readToEnd(s, data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 3);
	assertTrue (inOrder(data, {"req-1", "req-2", "req-3"}));

	other.close();
	srv.stop();
}


void HTTPReactorServerTest::testRequestsThenSendingSideClosed()
{
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), new RequestHandlerFactory);
	srv.start();

	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, postRequest("req-1"));
	sendAll(s, postRequest("req-2"));
	s.shutdownSend();
	std::string data;
	assertTrue (readToEnd(s, data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 2);
	assertTrue (inOrder(data, {"req-1", "req-2"}));

	srv.stop();
}


void HTTPReactorServerTest::testClientLeavesDuringHandler()
{
	// The client closes the connection.
	{
		Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
		Poco::Net::HTTPReactorServer srv(0, oneReactorParams(1), pFactory);
		GateGuard gateGuard(pFactory->gate().open);
		srv.start();

		Poco::Net::StreamSocket s = connectClient(srv.port());
		sendAll(s, postRequest("req-1", "", "/wait"));
		assertTrue (waitForCondition([&] { return pFactory->gate().entered == 1; }, 5000));
		s.close();
		pFactory->gate().open.set();
		Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 1);

		other.close();
		srv.stop();
	}
	// The client and that of a waiting request reset their connections: no error.
	{
		Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
		LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
		Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
		Poco::Net::HTTPReactorServer srv(0, oneReactorParams(1), pFactory);
		GateGuard gateGuard(pFactory->gate().open);
		srv.start();

		Poco::Net::StreamSocket s = connectClient(srv.port());
		sendAll(s, postRequest("req-1", "", "/wait"));
		assertTrue (waitForCondition([&] { return pFactory->gate().entered == 1; }, 5000));
		Poco::Net::StreamSocket queued = connectClient(srv.port());
		sendAll(queued, postRequest("req-2"));
		assertTrue (waitForCondition([&] { return srv.queuedRequests() == 1; }, 5000));
		s.setLinger(true, 0);
		s.close();
		queued.setLinger(true, 0);
		queued.close();
		// The server has seen both resets.
		assertTrue (waitForCondition([&] { return pChannel->count(Poco::Message::PRIO_DEBUG, "connection closed") >= 2; }, 5000));
		pFactory->gate().open.set();
		Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 1);

		other.close();
		srv.stop();
#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_MAC_OS_X
		// Elsewhere getpeername() can report the reset itself, or still the address.
		assertTrue (pChannel->count(Poco::Message::PRIO_DEBUG, "Socket is not connected") == 1);
#endif
		assertTrue (!pChannel->containsErrors());
	}
}


void HTTPReactorServerTest::testConnectionReleasedAfterHandler()
{
	Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(2), pFactory);
	GateGuard gateGuard(pFactory->gate().open);
	srv.start();

	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, postRequest("req-1", "", "/wait"));
	assertTrue (waitForCondition([&] { return pFactory->gate().entered == 1; }, 5000));
	s.shutdownSend();
	// After these round trips the server has read the end of the stream.
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 2);

	pFactory->gate().open.set();
	std::string data;
	assertTrue (readToEnd(s, data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 1);
	assertTrue (data.ends_with("req-1"));

	other.close();
	srv.stop();
}


void HTTPReactorServerTest::testRequestAboveQueueLimitIsRefused()
{
	HTTPServerParams::Ptr pParams = oneReactorParams(1);
	pParams->setMaxQueuedRequests(1);
	Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	GateGuard gateGuard(pFactory->gate().open);
	srv.start();

	Poco::Net::StreamSocket running = connectClient(srv.port());
	sendAll(running, postRequest("req-1", "", "/wait"));
	assertTrue (waitForCondition([&] { return pFactory->gate().entered == 1; }, 5000));
	Poco::Net::StreamSocket queued = connectClient(srv.port());
	sendAll(queued, postRequest("req-2"));
	assertTrue (waitForCondition([&] { return srv.queuedRequests() == 1; }, 5000));

	// The client does not close: the server ends the stream.
	std::string refused;
	if (!exchange(srv.port(), postRequest("req-3"), refused)) fail("request above the limit not refused");
	assertTrue (refused.starts_with("HTTP/1.1 503"));
	assertTrue (srv.queuedRequests() == 1);

	pFactory->gate().open.set();
	running.shutdownSend();
	queued.shutdownSend();
	std::string data1;
	std::string data2;
	assertTrue (readToEnd(running, data1));
	assertTrue (readToEnd(queued, data2));
	assertTrue (data1.starts_with(OK_STATUS));
	assertTrue (data1.ends_with("req-1"));
	assertTrue (data2.starts_with(OK_STATUS));
	assertTrue (data2.ends_with("req-2"));

	srv.stop();
}


void HTTPReactorServerTest::testRefusedClientThatDoesNotRead()
{
	constexpr std::size_t FILL_LIMIT = std::size_t {64} * 1024 * 1024;
	HTTPServerParams::Ptr pParams = oneReactorParams(1);
	pParams->setMaxQueuedRequests(1);
	Poco::SharedPtr<SocketSharingHandlerFactory> pFactory = new SocketSharingHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	GateGuard gateGuard(pFactory->gate().open);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/share"));
	assertTrue (client.socket().poll(Poco::Timespan(5, 0), Poco::Net::Socket::SELECT_READ));
	// The only handler thread enters this handler after it has left the first one.
	Poco::Net::StreamSocket running = connectClient(srv.port());
	sendAll(running, postRequest("req-1", "", "/wait"));
	assertTrue (waitForCondition([&] { return pFactory->gate().entered == 1; }, 5000));
	Poco::Net::StreamSocket queued = connectClient(srv.port());
	sendAll(queued, postRequest("req-2"));
	assertTrue (waitForCondition([&] { return srv.queuedRequests() == 1; }, 5000));
	{
		// Released before the refusal, so that the server closes the last copy.
		Poco::Net::StreamSocket socket = pFactory->takeSocket();
		socket.setBlocking(false);
		assertTrue (fillFull(socket, FILL_LIMIT) <= FILL_LIMIT);
		socket.setBlocking(true);
	}

	sendAll(client.socket(), getRequest("/"));
	// The reactor thread serves this client after the refusal of the first one.
	std::string refused;
	if (!exchangeWithin(srv.port(), postRequest("req-3"), Poco::Timespan(10, 0), refused))
		fail("client not answered after the refusal of one that does not read");
	assertTrue (refused.starts_with("HTTP/1.1 503"));

	std::string data;
	if (!readToEnd(client.socket(), data)) fail("connection of the client that does not read not closed");
	assertTrue (countOf(data, "HTTP/1.1") == 1);
	assertTrue (data.starts_with(OK_STATUS));

	pFactory->gate().open.set();
	srv.stop();
}


void HTTPReactorServerTest::dataLimitWhileRequestHandled(std::size_t excess)
{
	constexpr std::size_t LIMIT = 1024;
	const std::size_t responses = (excess > 0) ? 1 : 2;
	const int reports = (excess > 0) ? 1 : 0;
	CountingErrorHandler handler;
	ErrorHandlerGuard errorHandlerGuard(handler);
	HTTPServerParams::Ptr pParams = oneReactorParams(2);
	pParams->setMaxPendingRequestSize(LIMIT);
	Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	GateGuard gateGuard(pFactory->gate().open);
	srv.start();

	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, postRequest("req-1", "", "/wait"));
	assertTrue (waitForCondition([&] { return pFactory->gate().entered == 1; }, 5000));
	const std::string second = postRequest("req-2");
	std::string rest("POST / HTTP/1.1\r\nHost: x\r\nX-Padding: ");
	rest.resize(LIMIT + excess - second.size(), 'x');
	// The round trips make sure that each part is read before the next step.
	sendAll(s, second);
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 2);
	sendAll(s, rest);
	// Above the limit the server ends the connection itself.
	if (excess == 0) s.shutdownSend();
	Poco::Net::StreamSocket other2 = openKeepAliveConnection(srv.port(), 2);
	assertTrue (handler.reports() == reports);

	pFactory->gate().open.set();
	std::string data;
	assertTrue (readToEnd(s, data));
	assertTrue (countOf(data, "HTTP/1.1 200") == responses);
	assertTrue (data.ends_with("req-" + std::to_string(responses)));

	other.close();
	other2.close();
	srv.stop();
	assertTrue (handler.reports() == reports);
}


void HTTPReactorServerTest::testDataLimitWhileRequestHandled()
{
	dataLimitWhileRequestHandled(0);
	dataLimitWhileRequestHandled(1);
}


void HTTPReactorServerTest::testWebSocketWithHandlerThreads()
{
	Poco::SharedPtr<WebSocketEchoFactory> pFactory = new WebSocketEchoFactory;
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(2), pFactory);
	srv.start();

	Poco::Net::WebSocket client = openWebSocket(srv.port());
	const std::vector<std::string> frames {"frame-1", "frame-2", "frame-3"};
	for (const std::string& frame: frames)
	{
		client.sendFrame(frame.data(), static_cast<int>(frame.size()));
	}
	for (const std::string& frame: frames)
	{
		assertTrue (receivedText(client) == frame);
	}
	// Served while the WebSocket is open.
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 1);
	const std::string last("last");
	client.sendFrame(last.data(), static_cast<int>(last.size()));
	assertTrue (receivedText(client) == last);

	client.close();
	other.close();
	srv.stop();
}


void HTTPReactorServerTest::testRefusedUpgradeEndsConnection()
{
	Poco::SharedPtr<WebSocketEchoFactory> pFactory = new WebSocketEchoFactory;
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(2), pFactory);
	srv.start();

	// The client does not close: the server ends the stream.
	std::string data;
	assertTrue (exchange(srv.port(), upgradeRequest("/refuse"), data));
	assertTrue (countOf(data, "HTTP/1.1 400") == 1);
	assertTrue (data.find("Connection: Close\r\n") != std::string::npos);

	srv.stop();

	Poco::Net::HTTPReactorServer srvKeepAlive(0, oneReactorParams(2), new RequestHandlerFactory);
	srvKeepAlive.start();
	std::string dataKeepAlive;
	assertTrue (exchange(srvKeepAlive.port(), "GET /keepalive HTTP/1.1\r\nHost: x\r\nConnection: Upgrade, keep-alive\r\nUpgrade: websocket\r\n\r\n" + postRequest("req-2"), dataKeepAlive));
	assertTrue (countOf(dataKeepAlive, "HTTP/1.1 200") == 1);
	assertTrue (dataKeepAlive.find("req-2") == std::string::npos);

	srvKeepAlive.stop();
}


void HTTPReactorServerTest::testReceiveTimeoutOfUpgradedSocketWithHandlerThreads()
{
	HTTPServerParams::Ptr pParams = oneReactorParams(1);
	pParams->setTimeout(Poco::Timespan(1, 0));
	Poco::SharedPtr<WebSocketEchoFactory> pFactory = new WebSocketEchoFactory;
	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	srv.start();

	Poco::Net::WebSocket client = openWebSocket(srv.port(), Poco::Timespan(10, 0));
	char buffer[256];
	int flags = 0;
	assertTrue (client.receiveFrame(buffer, sizeof(buffer), flags) == 0);

	srv.stop();
}


void HTTPReactorServerTest::testStopWithWebSocketOpen()
{
	Poco::SharedPtr<WebSocketEchoFactory> pFactory = new WebSocketEchoFactory;
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(2), pFactory);
	Poco::Thread stopper;
	JoinGuard joinGuard(stopper);
	srv.start();

	// Closed before the join, so that a waiting handler returns.
	Poco::Net::WebSocket client = openWebSocket(srv.port());
	const std::string frame("frame");
	client.sendFrame(frame.data(), static_cast<int>(frame.size()));
	assertTrue (receivedText(client) == frame);

	// The handler waits for the next frame.
	stopper.startFunc([&srv] { srv.stop(); });
	assertTrue (stopper.tryJoin(10000));

	client.close();
}


void HTTPReactorServerTest::stopWithRequestsInProgress(bool workerReactor)
{
	Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, workerReactor ? workerReactorParams(1) : oneReactorParams(1), pFactory);
	std::atomic<int> returnedAtStop {0};
	Poco::Thread stopper;
	JoinGuard joinGuard(stopper);
	GateGuard gateGuard(pFactory->gate().open);
	srv.start();

	Poco::Net::StreamSocket running = connectClient(srv.port());
	sendAll(running, postRequest("req-1", "", "/wait") + postRequest("req-2", "", "/wait"));
	assertTrue (waitForCondition([&] { return pFactory->gate().entered == 1; }, 5000));
	Poco::Net::StreamSocket queued1 = connectClient(srv.port());
	Poco::Net::StreamSocket queued2 = connectClient(srv.port());
	sendAll(queued1, postRequest("req-3", "", "/wait"));
	sendAll(queued2, postRequest("req-4", "", "/wait"));
	assertTrue (waitForCondition([&] { return srv.queuedRequests() == 2; }, 5000));

	stopper.startFunc([&]
	{
		srv.stop();
		returnedAtStop = pFactory->gate().returned.load();
	});
	// stop() ends every connection while the handler waits.
	std::string data1;
	std::string data2;
	assertTrue (readToEnd(queued1, data1));
	assertTrue (readToEnd(queued2, data2));
	assertTrue (data1.empty());
	assertTrue (data2.empty());
	std::string data;
	assertTrue (readToEnd(running, data));
	assertTrue (data.empty());
	assertTrue (pFactory->gate().returned == 0);

	pFactory->gate().open.set();
	assertTrue (stopper.tryJoin(10000));
	assertTrue (returnedAtStop == 1);
	assertTrue (srv.queuedRequests() == 0);
}


void HTTPReactorServerTest::testStopWithRequestsInProgress()
{
	stopWithRequestsInProgress(false);
}


void HTTPReactorServerTest::testStopWithRequestsInProgressOnWorkerReactor()
{
	stopWithRequestsInProgress(true);
}


void HTTPReactorServerTest::testDestructorWithoutStop()
{
	CountingErrorHandler handler;
	ErrorHandlerGuard errorHandlerGuard(handler);
	Poco::Net::StreamSocket s;
	{
		Poco::Net::HTTPReactorServer srv(0, oneReactorParams(2), new RequestHandlerFactory);
		srv.start();
		s = openKeepAliveConnection(srv.port(), 1);
	}
	assertTrue (connectionClosed(s));
	assertTrue (handler.reports() == 0);
}


void HTTPReactorServerTest::testHandlerThreadsParameter()
{
	HTTPServerParams::Ptr pParams = new HTTPServerParams;
	assertTrue (pParams->getHandlerThreads() == 0);
	pParams->setHandlerThreads(3);
	assertTrue (pParams->getHandlerThreads() == 3);

	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(0), new RequestHandlerFactory);
	srv.start();
	Poco::Net::StreamSocket s = openKeepAliveConnection(srv.port(), 1);
	assertTrue (srv.queuedRequests() == 0);

	s.close();
	srv.stop();
}


void HTTPReactorServerTest::testHandlerThrowsAfterPartialResponse()
{
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), new RequestHandlerFactory);
	srv.start();

	// The client does not close: the server ends the stream.
	std::string data;
	assertTrue (exchange(srv.port(), "GET /partial HTTP/1.1\r\nHost: x\r\n\r\n", data));
	assertTrue (countOf(data, "HTTP/1.1 ") == 1);
	const std::size_t headEnd = data.find(HEAD_END);
	assertTrue (headEnd != std::string::npos);
	assertTrue (data.substr(headEnd + HEAD_END.size()) == std::string(PartialResponseRequestHandler::SENT_SIZE, 'p'));

	// The server still serves other connections.
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 1);

	other.close();
	srv.stop();
}


void HTTPReactorServerTest::testHandlerTimeoutIsLoggedAsError()
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), new RequestHandlerFactory);
	srv.start();

	std::string data;
	assertTrue (exchange(srv.port(), getRequest("/throw-timeout"), data));
	assertTrue (data.starts_with("HTTP/1.1 500"));
	const bool logged = pChannel->waitFor(1);
	srv.stop();

	assertTrue (logged);
	assertEqual (1, pChannel->messages().size());
	assertEqual (1, pChannel->count(Poco::Message::PRIO_ERROR, "the database did not answer"));
}


void HTTPReactorServerTest::testSlowClientDoesNotBlockOthers()
{
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, 0), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0", true));
	if (!writtenWithoutReading(probe, _handlerThreads)) fail("response not written while the client does not read");
	if (!otherClientAnswered(srv.port())) fail("second client not answered while the first one does not read");

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	assertTrue (patternResponseEnd(data, 0, PATTERN_BODY_SIZE, 0) == data.size());

	srv.stop();
}


void HTTPReactorServerTest::testPipelinedResponsesToSlowClient()
{
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, 0), pFactory);
	srv.start();

	constexpr int RESPONSE_COUNT = 3;
	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0") + getRequest("/length/1") + getRequest("/length/2", true));
	if (!writtenWithoutReading(probe, _handlerThreads)) fail("response not written while the client does not read");

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	std::size_t pos = 0;
	for (int i = 0; i < RESPONSE_COUNT; ++i)
	{
		pos = patternResponseEnd(data, pos, PATTERN_BODY_SIZE, i);
		if (pos == std::string::npos) fail("response " + std::to_string(i) + " incomplete, corrupt or out of order");
	}
	assertTrue (pos == data.size());

	srv.stop();
}


void HTTPReactorServerTest::testNextRequestWaitsForKeptOutput()
{
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(0, 0), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0") + getRequest("/length/1", true));
	if (!writtenWithoutReading(probe, 0)) fail("response not written while the client does not read");
	// The second request waits while the first response is kept.
	assertTrue (!waitForCondition([&] { return probe.calls != 1; }, 1000, 10));

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	assertTrue (probe.calls == 2);
	const std::size_t first = patternResponseEnd(data, 0, PATTERN_BODY_SIZE, 0);
	assertTrue (first != std::string::npos);
	assertTrue (patternResponseEnd(data, first, PATTERN_BODY_SIZE, 1) == data.size());

	srv.stop();
}


void HTTPReactorServerTest::testSendFileToSlowClient()
{
	ResponseProbe probe;
	Poco::TemporaryFile file;
	writePatternFile(file.path());
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe, file.path());
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, 0), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/file/0", true));
	if (!writtenWithoutReading(probe, _handlerThreads)) fail("file not sent while the client does not read");
	if (!otherClientAnswered(srv.port())) fail("second client not answered while the first one does not read");

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	assertTrue (patternResponseEnd(data, 0, PATTERN_BODY_SIZE, 0) == data.size());

	srv.stop();
}


void HTTPReactorServerTest::testResetBeforeFileResponseLogsNoError()
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	ResponseProbe probe;
	Poco::TemporaryFile file;
	writePatternFile(file.path());
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe, file.path());
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads > 0 ? 1 : 0, 0), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/wait-file/0"));
	if (!probe.entered.tryWait(10000)) fail("request not handled");
	client.socket().setLinger(true, 0);
	client.socket().close();
	// Answered after the failed response has been logged: one thread runs the handlers.
	std::string data;
	assertTrue (exchange(srv.port(), getRequest("/", true), data));
	assertTrue (data.starts_with(OK_STATUS));

	srv.stop();
	// The reset is the cause and is logged at debug level.
	assertTrue (!pChannel->containsErrors());
}


void HTTPReactorServerTest::testResponseWithoutLengthToSlowClient()
{
	slowClientReceivesResponse(getRequest("/nolength/0"), PATTERN_BODY_SIZE);
}


void HTTPReactorServerTest::keepAliveAfterResponseWithoutLength(bool secondRequest)
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, 0), pFactory);
	srv.start();

	// The handler sets keep-alive again after the body.
	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/nolength-keepalive/0") + (secondRequest ? getRequest("/nolength-keepalive/1") : std::string()));
	std::string data;
	assertTrue (readToEnd(client.socket(), data));
	assertTrue (countOf(data, std::string(OK_STATUS)) == 1);
	assertTrue (patternResponseEnd(data, 0, PATTERN_BODY_SIZE, 0) == data.size());

	srv.stop();
	assertTrue (probe.calls == 1);
	assertTrue (!pChannel->containsErrors());
}


void HTTPReactorServerTest::testKeepAliveAfterResponseWithoutLength()
{
	keepAliveAfterResponseWithoutLength(true);
}


void HTTPReactorServerTest::testKeepAliveAfterLastResponseWithoutLength()
{
	keepAliveAfterResponseWithoutLength(false);
}


void HTTPReactorServerTest::slowClientReceivesResponse(const std::string& request, std::size_t bodySize)
{
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, 0), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), request);
	if (!writtenWithoutReading(probe, _handlerThreads)) fail("response not written while the client does not read");

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	assertTrue (patternResponseEnd(data, 0, bodySize, 0) == data.size());

	srv.stop();
}


void HTTPReactorServerTest::testHandlerThrowsAfterKeptResponse()
{
	slowClientReceivesResponse(getRequest("/throw/0"), PATTERN_BODY_SIZE);
}


void HTTPReactorServerTest::testRequestErrorAfterKeptResponse()
{
	// Only the body stream of the handler rejects the trailer: the field name is too long.
	slowClientReceivesResponse("POST /readbody/0 HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n" + std::string(300, 'X') + ": a\r\n\r\n", PATTERN_BODY_SIZE);
}


void HTTPReactorServerTest::testHandlerThrowsAfterResponseWithoutLength()
{
	slowClientReceivesResponse(getRequest("/nolength-throw/0"), PATTERN_BODY_SIZE);
}


void HTTPReactorServerTest::testNoLimitKeepsWholeResponse()
{
	Poco::SharedPtr<RequestHandlerFactory> pFactory = new RequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(0, 0), pFactory);
	srv.start();

	// The response of 32 MB is kept while the client does not read.
	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/big", true));
	if (!pFactory->entered().tryWait(10000)) fail("request not handled");
	if (!pFactory->stopped().tryWait(5000) || pFactory->failed()) fail("response not written while the client does not read");
	if (!otherClientAnswered(srv.port())) fail("second client not answered while the first one does not read");

	srv.stop();
}


void HTTPReactorServerTest::testLimitWaitsForSlowClient()
{
	constexpr std::size_t LIMIT = 64 * 1024;
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, LIMIT), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0", true));
	if (!probe.entered.tryWait(10000)) fail("request not handled");
	assertTrue (!probe.written.tryWait(200));

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	assertTrue (patternResponseEnd(data, 0, PATTERN_BODY_SIZE, 0) == data.size());
	assertTrue (probe.good);

	srv.stop();
}


void HTTPReactorServerTest::testFailedWaitEndsConnection()
{
	constexpr std::size_t LIMIT = 64 * 1024;
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, LIMIT, Poco::Timespan(1, 0)), pFactory);
	srv.start();

	// The handler ignores that its stream has failed; both requests keep the connection alive.
	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0") + getRequest("/small/1"));
	if (!probe.written.tryWait(10000)) fail("the write does not end while the client does not read");
	assertTrue (!probe.good);

	std::string data;
	try
	{
		if (!readToEnd(client.socket(), data)) fail("connection not closed after the failed write");
	}
	catch (const Poco::Net::NetException&)
	{
		// A reset also ends the connection.
	}
	assertTrue (data.size() < PATTERN_BODY_SIZE);
	assertEqual (1, probe.calls.load());

	srv.stop();
}


void HTTPReactorServerTest::testFailedWaitResetsConnection()
{
	constexpr std::size_t LIMIT = 64 * 1024;
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(0, LIMIT, Poco::Timespan(1, 0)), pFactory);
	srv.start();

	// The end of the data would end the body: the client must see that it is incomplete.
	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/nolength/0"));
	if (!probe.written.tryWait(10000)) fail("the write does not end while the client does not read");
	assertTrue (!probe.good);
	if (!endsWithReset(client)) fail("connection not reset after the failed write");

	srv.stop();
}


void HTTPReactorServerTest::testHalfCloseWithKeptOutput()
{
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, 0), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0") + getRequest("/length/1"));
	client.socket().shutdownSend();
	if (!writtenWithoutReading(probe, _handlerThreads)) fail("response not written while the client does not read");

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	const std::size_t first = patternResponseEnd(data, 0, PATTERN_BODY_SIZE, 0);
	assertTrue (first != std::string::npos);
	assertTrue (patternResponseEnd(data, first, PATTERN_BODY_SIZE, 1) == data.size());

	srv.stop();
}


void HTTPReactorServerTest::testMalformedRequestAfterKeptResponse()
{
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, 0), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0"));
	if (!writtenWithoutReading(probe, _handlerThreads)) fail("response not written while the client does not read");
	sendAll(client.socket(), "POST / HTTP/1.1\r\nContent-Length: 5x\r\n\r\n");

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	const std::size_t first = patternResponseEnd(data, 0, PATTERN_BODY_SIZE, 0);
	assertTrue (first != std::string::npos);
	assertTrue (std::string_view(data).substr(first).starts_with("HTTP/1.1 400"));

	srv.stop();
}


void HTTPReactorServerTest::testStopResetsKeptOutput()
{
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(0, 0), pFactory);
	srv.start();

	// The end of the data would end the body: the client must see that it is incomplete.
	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/nolength/0"));
	if (!writtenWithoutReading(probe, 0)) fail("response not written while the client does not read");
	srv.stop();

	if (!endsWithReset(client)) fail("connection with kept output not reset by stop()");
}


void HTTPReactorServerTest::testStopClosesFramedResponseGracefully()
{
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(0, 0), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0"));
	if (!writtenWithoutReading(probe, 0)) fail("response not written while the client does not read");
	srv.stop();

	// A reset fails the test.
	std::string data;
	assertTrue (readToEnd(client.socket(), data));
	assertTrue (data.starts_with(OK_STATUS));
	assertTrue (data.size() < PATTERN_BODY_SIZE);
}


void HTTPReactorServerTest::testUpgradeInSynchronousMode()
{
	std::unique_ptr<Poco::Net::WebSocket> pWebSocket;
	Poco::Event handed;
	Poco::SharedPtr<WebSocketHandoffFactory> pFactory = new WebSocketHandoffFactory(pWebSocket, handed);
	const HTTPServerParams::Ptr pParams = slowClientParams(0, 0);
	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	srv.start();

	HTTPClientSession cs("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws-takeover", HTTPMessage::HTTP_1_1);
	// Longer than one read of the reactor.
	request.set("X-Padding", std::string(8000, 'x'));
	HTTPResponse response;
	Poco::Net::WebSocket client(cs, request, response);
	assertTrue (handed.tryWait(5000));
	assertTrue (pWebSocket != nullptr);
	assertTrue (pWebSocket->getBlocking());
	assertTrue (pWebSocket->getReceiveTimeout() == pParams->getTimeout());

	// The upgraded socket is silent for 2 s: a reactor that read it would hold the others.
	const Poco::Clock silentSince;
	sleepUntilElapsed(silentSince, Poco::Timespan(2, 0));
	if (!otherClientAnswered(srv.port())) fail("second client not answered while an upgraded connection is silent");

	const std::string payload("frame");
	client.sendFrame(payload.data(), static_cast<int>(payload.size()));
	// After these round trips a reactor that read the upgraded socket has read the frame.
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 2);
	pWebSocket->setReceiveTimeout(Poco::Timespan(5, 0));
	assertTrue (receivedText(*pWebSocket) == payload);

	client.close();
	other.close();
	pWebSocket.reset();
	srv.stop();
}


void HTTPReactorServerTest::testRefusedUpgradeInSynchronousMode()
{
	Poco::SharedPtr<WebSocketEchoFactory> pFactory = new WebSocketEchoFactory;
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(0), pFactory);
	srv.start();

	// The handler has not taken the socket: the connection serves the next request.
	std::string data;
	assertTrue (exchange(srv.port(), upgradeRequest("/refuse") + getRequest("/", true), data));
	assertTrue (countOf(data, "HTTP/1.1 400") == 1);
	assertTrue (countOf(data, "HTTP/1.1 200") == 1);

	srv.stop();
}


void HTTPReactorServerTest::upgradeHeadersOnOrdinaryRequest(const std::string& uri)
{
	ResponseProbe probe;
	Poco::TemporaryFile file;
	writePatternFile(file.path());
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe, file.path());
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(0, 0), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), upgradeRequest(uri) + getRequest("/small/1", true));
	if (!writtenWithoutReading(probe, 0)) fail("response not written while the client does not read");
	assertTrue (!probe.blocking);
	if (!otherClientAnswered(srv.port())) fail("second client not answered while the first one does not read");

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	const std::size_t first = patternResponseEnd(data, 0, PATTERN_BODY_SIZE, 0);
	assertTrue (first != std::string::npos);
	assertTrue (std::string_view(data).substr(first).starts_with(OK_STATUS));

	srv.stop();
}


void HTTPReactorServerTest::testUpgradeHeadersOnOrdinaryRequest()
{
	upgradeHeadersOnOrdinaryRequest("/length/0");
	upgradeHeadersOnOrdinaryRequest("/file/0");
}


void HTTPReactorServerTest::testExceptionLeavesChunkedBodyIncomplete()
{
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), new RequestHandlerFactory);
	srv.start();

	const std::string chunk("\r\n\r\n4\r\nsent\r\n");
	const std::string lastChunk("0\r\n\r\n");
	std::string data;
	assertTrue (exchange(srv.port(), "POST / HTTP/1.1\r\nHost: x\r\nConnection: close\r\nTransfer-Encoding: chunked" + chunk + lastChunk, data));
	assertTrue (data.ends_with(chunk + lastChunk));

	data.clear();
	assertTrue (exchange(srv.port(), getRequest("/chunked"), data));
	assertTrue (data.starts_with(OK_STATUS));
	assertTrue (data.ends_with(chunk));

	srv.stop();
}


void HTTPReactorServerTest::testExceptionAfterDetachedSocket()
{
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), new RequestHandlerFactory);
	srv.start();

	// No error response goes into a socket that the handler has taken.
	std::string data;
	assertTrue (exchange(srv.port(), getRequest("/detached"), data));
	assertTrue (data.empty());
	if (!otherClientAnswered(srv.port())) fail("second client not answered after the exception");

	srv.stop();
}


void HTTPReactorServerTest::testExceptionWithUnreadInputSendsResponse()
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), new RequestHandlerFactory);
	srv.start();

	// Data that is still unread when the handler throws: a full close would
	// reset the connection.
	const std::string unread(64 * 1024, 'x');
	std::string data;
	assertTrue (exchange(srv.port(), getRequest("/throw-poco") + unread, data));
	assertTrue (data.starts_with("HTTP/1.1 500"));
	assertTrue (data.ends_with(HEAD_END));

	data.clear();
	assertTrue (exchange(srv.port(), getRequest("/partial") + unread, data));
	assertTrue (data.starts_with(OK_STATUS));
	assertTrue (data.ends_with(std::string(HEAD_END) + std::string(PartialResponseRequestHandler::SENT_SIZE, 'p')));

	const bool logged = pChannel->waitFor(2);
	srv.stop();
	assertTrue (logged);
	assertEqual (2, pChannel->messages().size());
	assertEqual (2, pChannel->count(Poco::Message::PRIO_ERROR, "connection ends: "));
}


void HTTPReactorServerTest::testExceptionAfterFailedSendClosesAtOnce()
{
	constexpr std::size_t LIMIT = 64 * 1024;
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, LIMIT, Poco::Timespan(1, 0)), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/throw/0"));
	if (!probe.written.tryWait(10000)) fail("the write does not end while the client does not read");
	assertTrue (!probe.good);
	const bool logged = pChannel->waitFor(1);
	srv.stop();

	assertTrue (logged);
	assertEqual (1, pChannel->messages().size());
	assertEqual (1, pChannel->count(Poco::Message::PRIO_DEBUG, "connection closed: Timeout"));
}


void HTTPReactorServerTest::testExceptionAfterHalfCloseWithKeptOutput()
{
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, 0), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0") + getRequest("/throw/1"));
	client.socket().shutdownSend();
	if (!writtenWithoutReading(probe, _handlerThreads)) fail("response not written while the client does not read");

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	const std::size_t first = patternResponseEnd(data, 0, PATTERN_BODY_SIZE, 0);
	assertTrue (first != std::string::npos);
	assertTrue (patternResponseEnd(data, first, PATTERN_BODY_SIZE, 1) == data.size());

	srv.stop();
}


void HTTPReactorServerTest::testDetachedSocketSendsAfterException()
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Poco::SharedPtr<SocketSharingHandlerFactory> pFactory = new SocketSharingHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), pFactory);
	srv.start();

	Poco::Net::StreamSocket client = connectClient(srv.port());
	sendAll(client, getRequest("/detach"));
	// The server has handled the exception when it is logged.
	assertTrue (pChannel->waitFor(1));
	assertEqual (1, pChannel->count(Poco::Message::PRIO_ERROR, "handler failure after the socket is handed over"));
	{
		Poco::Net::StreamSocket socket = pFactory->takeSocket();
		sendAll(socket, "detached");
	}
	std::string data;
	assertTrue (readToEnd(client, data));
	assertTrue (data == "detached");

	srv.stop();
}


void HTTPReactorServerTest::testSwitchToOtherProtocol()
{
	Poco::Net::HTTPReactorServer srv(0, oneReactorParams(_handlerThreads), new RequestHandlerFactory);
	srv.start();

	// The client does not close: the server ends the stream.
	std::string data;
	assertTrue (exchange(srv.port(), upgradeRequest("/switch", "other") + getRequest("/"), data));
	assertTrue (data.starts_with("HTTP/1.1 101"));
	assertTrue (countOf(data, "HTTP/1.1 ") == 1);

	srv.stop();
}


void HTTPReactorServerTest::testConnectionStaysNonBlocking()
{
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(0, 0), pFactory);
	srv.start();

	std::string data;
	assertTrue (exchange(srv.port(), getRequest("/small/0") + getRequest("/small/1", true), data));
	assertTrue (countOf(data, std::string(OK_STATUS)) == 2);
	assertTrue (probe.calls == 2);
	assertTrue (!probe.blocking);

	srv.stop();
}


void HTTPReactorServerTest::testStalledClientClosed()
{
	constexpr std::size_t LIMIT = 8 * 1024 * 1024;
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	Poco::Net::HTTPReactorServer srv(0, slowClientParams(_handlerThreads, LIMIT, Poco::Timespan(1, 0)), pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0", true));
	if (!writtenWithoutReading(probe, _handlerThreads)) fail("response not written while the client does not read");
	if (!otherClientAnswered(srv.port())) fail("second client not answered while the first one does not read");

	const auto timeoutLogged = [&pChannel] { return pChannel->count(Poco::Message::PRIO_DEBUG, "connection closed: Timeout") == 1; };
	if (!waitForCondition(timeoutLogged, 10000)) fail("stalled client not closed by the server");
	std::string data;
	try
	{
		if (!readToEnd(client.socket(), data)) fail("stalled client not closed");
	}
	catch (const Poco::Net::NetException&)
	{
		// A reset also ends the connection.
	}
	assertTrue (data.size() < PATTERN_BODY_SIZE);

	srv.stop();
}


void HTTPReactorServerTest::testSmallWritesToSlowClient()
{
	slowClientReceivesResponse(getRequest("/bytes/0", true), BYTE_WRITES_BODY_SIZE);
}


void HTTPReactorServerTest::testConnectionWithoutRequestCloses()
{
	const Poco::Timespan timeout(0, 200000);
	HTTPServerParams::Ptr pParams = oneReactorParams(_handlerThreads);
	pParams->setTimeout(timeout);
	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	const Poco::Clock start;
	Poco::Net::StreamSocket s = connectClient(srv.port());
	assertTrue (connectionClosed(s));
	assertTrue (start.elapsed() >= timeout.totalMicroseconds());

	srv.stop();
}


void HTTPReactorServerTest::testIdleConnectionClosesAfterKeepAliveTimeout()
{
	const Poco::Timespan timeout(0, 200000);
	HTTPServerParams::Ptr pParams = oneReactorParams(_handlerThreads);
	pParams->setKeepAliveTimeout(timeout);
	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	const Poco::Clock start;
	std::string data;
	assertTrue (exchange(srv.port(), postRequest("req-1"), data));
	assertTrue (start.elapsed() >= timeout.totalMicroseconds());
	assertTrue (data.starts_with(OK_STATUS));
	assertTrue (data.find("Connection: Close\r\n") == std::string::npos);

	srv.stop();
}


void HTTPReactorServerTest::testIncompleteHeaderCloses()
{
	const Poco::Timespan timeout(0, 200000);
	HTTPServerParams::Ptr pHeaderParams = oneReactorParams(_handlerThreads);
	pHeaderParams->setRequestHeaderTimeout(timeout);
	pHeaderParams->setTimeout(0);
	HTTPServerParams::Ptr pReceiveParams = oneReactorParams(_handlerThreads);
	pReceiveParams->setTimeout(timeout);
	for (const HTTPServerParams::Ptr& pParams: {pHeaderParams, pReceiveParams})
	{
		Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
		srv.start();

		const Poco::Clock start;
		std::string data;
		assertTrue (exchange(srv.port(), "GET / HTTP/1.1\r\nHost: x\r\n", data));
		assertTrue (start.elapsed() >= timeout.totalMicroseconds());
		assertTrue (data.empty());

		srv.stop();
	}
}


void HTTPReactorServerTest::testHeaderSentByteByByteCloses()
{
	const Poco::Timespan timeout(0, 300000);
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	HTTPServerParams::Ptr pParams = oneReactorParams(_handlerThreads);
	pParams->setRequestHeaderTimeout(timeout);
	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	const Poco::Clock start;
	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, "GET / HTTP/1.1\r\nX-Padding: ");
	assertTrue (sendSlowly(s, Poco::Timespan(0, 20000), Poco::Timespan(10, 0)));
	assertTrue (start.elapsed() >= timeout.totalMicroseconds());
	assertTrue (connectionClosed(s));

	srv.stop();
	assertEqual (1, pChannel->messages().size());
	assertEqual (1, pChannel->count(Poco::Message::PRIO_DEBUG, "input timeout"));
}


void HTTPReactorServerTest::testHeaderBehindLongHandler()
{
	const Poco::Timespan timeout(1, 0);
	HTTPServerParams::Ptr pParams = oneReactorParams(_handlerThreads);
	pParams->setRequestHeaderTimeout(timeout);
	Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	GateGuard gateGuard(pFactory->gate().open);
	srv.start();

	// The time for the header of this request starts before the handler runs.
	const std::string begin("POST / HTTP/1.1\r\n");
	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, begin);
	Poco::Net::StreamSocket running = openKeepAliveConnection(srv.port(), 2);
	const Poco::Clock start;
	sendAll(running, postRequest("req-1", "", "/wait"));
	assertTrue (waitForCondition([&] { return pFactory->gate().entered == 1; }, 5000));
	// More than two reads of the server.
	const std::string field = "X-Padding: " + std::string(5000, 'x') + "\r\n";
	const std::string padding = field + field;
	sendAll(running, postRequest("req-2", padding));
	sendAll(s, postRequest("req-3", padding).substr(begin.size()));
	sleepUntilElapsed(start, timeout);
	pFactory->gate().open.set();

	std::string data;
	assertTrue (receiveInOrder(s, {"HTTP/1.1 200", "req-3"}, data));
	std::string dataRunning;
	assertTrue (receiveInOrder(running, {"HTTP/1.1 200", "req-1", "HTTP/1.1 200", "req-2"}, dataRunning));

	s.close();
	running.close();
	srv.stop();
}


void HTTPReactorServerTest::testHeaderReceivedWhileResponseKept()
{
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	HTTPServerParams::Ptr pParams = slowClientParams(_handlerThreads, 0);
	// Has passed when the server gets to the second part of the header.
	pParams->setRequestHeaderTimeout(Poco::Timespan(1));
	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0"));
	if (!writtenWithoutReading(probe, _handlerThreads)) fail("response not written while the client does not read");
	const std::string field = "X-Padding: " + std::string(5000, 'x') + "\r\n";
	std::string next = getRequest("/small/1", true);
	next.insert(next.find("\r\n") + 2, field + field + field);
	sendAll(client.socket(), next);
	// The server reads the header during these requests.
	for (int i = 0; i < 5; ++i) assertTrue (otherClientAnswered(srv.port()));

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	const std::size_t first = patternResponseEnd(data, 0, PATTERN_BODY_SIZE, 0);
	assertTrue (first != std::string::npos);
	assertTrue (std::string_view(data).substr(first).starts_with(OK_STATUS));

	srv.stop();
}


void HTTPReactorServerTest::testIncompleteBodyCloses()
{
	const Poco::Timespan timeout(0, 200000);
	HTTPServerParams::Ptr pParams = oneReactorParams(_handlerThreads);
	pParams->setTimeout(timeout);
	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	const std::string request = postRequest("req-1");
	const Poco::Clock start;
	std::string data;
	assertTrue (exchange(srv.port(), request.substr(0, request.size() - 1), data));
	assertTrue (start.elapsed() >= timeout.totalMicroseconds());
	assertTrue (data.empty());

	srv.stop();
}


void HTTPReactorServerTest::testHeaderTimeoutDoesNotLimitBody()
{
	const Poco::Timespan timeout(1, 0);
	const Poco::Timespan longerThanTimeout(1, 500000);
	HTTPServerParams::Ptr pParams = oneReactorParams(_handlerThreads);
	pParams->setRequestHeaderTimeout(timeout);
	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	constexpr std::size_t HEADER_PART = 20;
	const std::string first = postRequest("req-1");
	const std::size_t bodyPart = first.size() - 1;
	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, first.substr(0, HEADER_PART));
	// The server has read the first part when it has answered the other client.
	Poco::Net::StreamSocket other = openKeepAliveConnection(srv.port(), 2);
	sendAll(s, first.substr(HEADER_PART, bodyPart - HEADER_PART));
	assertTrue (!s.poll(longerThanTimeout, Poco::Net::Socket::SELECT_READ));
	sendAll(s, first.substr(bodyPart));
	std::string data;
	assertTrue (receiveInOrder(s, {"HTTP/1.1 200", "req-1"}, data));

	// The time starts again with the next request.
	const std::string second = postRequest("req-2");
	sendAll(s, second.substr(0, HEADER_PART));
	Poco::Net::StreamSocket another = openKeepAliveConnection(srv.port(), 2);
	sendAll(s, second.substr(HEADER_PART));
	assertTrue (receiveInOrder(s, {"HTTP/1.1 200", "req-2"}, data));

	s.close();
	other.close();
	another.close();
	srv.stop();
}


void HTTPReactorServerTest::testBodySentInPartsExtendsTimeout()
{
	const Poco::Timespan timeout(1, 0);
	const Poco::Timespan pause(0, 400000);
	HTTPServerParams::Ptr pParams = oneReactorParams(_handlerThreads);
	pParams->setTimeout(timeout);
	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	const std::string body("1234");
	const std::string request = postRequest(body);
	Poco::Net::StreamSocket s = connectClient(srv.port());
	const Poco::Clock start;
	sendAll(s, request.substr(0, request.size() - body.size()));
	for (const char c: body)
	{
		assertTrue (!s.poll(pause, Poco::Net::Socket::SELECT_READ));
		sendAll(s, std::string(1, c));
	}
	assertTrue (start.elapsed() > timeout.totalMicroseconds());
	std::string data;
	assertTrue (receiveInOrder(s, {"HTTP/1.1 200", body}, data));

	s.close();
	srv.stop();
}


void HTTPReactorServerTest::testZeroTimeoutEndsOnlyKeepAlive()
{
	const Poco::Timespan pause(0, 300000);
	HTTPServerParams::Ptr pParams = oneReactorParams(_handlerThreads);
	pParams->setTimeout(0);
	pParams->setRequestHeaderTimeout(0);
	pParams->setKeepAliveTimeout(0);
	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// No limit for the first request and its parts.
	const std::string requests = postRequest("req-1") + postRequest("req-2");
	constexpr std::size_t HEADER_PART = 20;
	const std::size_t bodyPart = requests.find("req-1") + 1;
	Poco::Net::StreamSocket s = connectClient(srv.port());
	assertTrue (!s.poll(pause, Poco::Net::Socket::SELECT_READ));
	sendAll(s, requests.substr(0, HEADER_PART));
	assertTrue (!s.poll(pause, Poco::Net::Socket::SELECT_READ));
	sendAll(s, requests.substr(HEADER_PART, bodyPart - HEADER_PART));
	assertTrue (!s.poll(pause, Poco::Net::Socket::SELECT_READ));
	sendAll(s, requests.substr(bodyPart));

	// A request that is there is handled, then the connection ends.
	std::string data;
	assertTrue (readToEnd(s, data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 2);
	assertTrue (inOrder(data, {"req-1", "req-2"}));

	srv.stop();
}


void HTTPReactorServerTest::testKeepAliveTimeoutNotAfterLastResponse()
{
	constexpr int SENDS = 10;
	const Poco::Timespan pause(0, 50000);
	HTTPServerParams::Ptr pParams = oneReactorParams(_handlerThreads);
	pParams->setKeepAliveTimeout(0);
	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, postRequest("req-1", "Connection: close\r\n"));
	std::string data;
	assertTrue (readToEnd(s, data));
	assertTrue (data.starts_with(OK_STATUS));
	// The server reads on. A close would reset the connection, and a send would throw.
	for (int i = 0; i < SENDS; ++i)
	{
		Poco::Thread::sleep(static_cast<long>(pause.totalMilliseconds()));
		sendAll(s, "x");
	}

	s.close();
	srv.stop();
}


void HTTPReactorServerTest::testHandlerLongerThanKeepAliveTimeout()
{
	const Poco::Timespan timeout(0, 200000);
	HTTPServerParams::Ptr pParams = oneReactorParams(_handlerThreads);
	pParams->setKeepAliveTimeout(timeout);
	Poco::SharedPtr<GatedRequestHandlerFactory> pFactory = new GatedRequestHandlerFactory;
	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	GateGuard gateGuard(pFactory->gate().open);
	srv.start();

	Poco::Net::StreamSocket s = connectClient(srv.port());
	sendAll(s, postRequest("req-1") + postRequest("req-2", "", "/wait"));
	assertTrue (waitForCondition([&] { return pFactory->gate().entered == 1; }, 5000));
	const Poco::Clock start;
	sleepUntilElapsed(start, timeout + timeout);
	pFactory->gate().open.set();

	std::string data;
	assertTrue (readToEnd(s, data));
	assertTrue (countOf(data, "HTTP/1.1 200") == 2);
	assertTrue (inOrder(data, {"req-1", "req-2"}));

	srv.stop();
}


void HTTPReactorServerTest::testResponseSlowerThanKeepAliveTimeout()
{
	const Poco::Timespan timeout(0, 200000);
	ResponseProbe probe;
	Poco::SharedPtr<PatternHandlerFactory> pFactory = new PatternHandlerFactory(probe);
	HTTPServerParams::Ptr pParams = slowClientParams(_handlerThreads, 0);
	pParams->setKeepAliveTimeout(timeout);
	Poco::Net::HTTPReactorServer srv(0, pParams, pFactory);
	srv.start();

	UnreadClient client(srv.port());
	sendAll(client.socket(), getRequest("/length/0"));
	if (!writtenWithoutReading(probe, _handlerThreads)) fail("response not written while the client does not read");
	const Poco::Clock start;
	sleepUntilElapsed(start, timeout + timeout);

	std::string data;
	assertTrue (readToEnd(client.socket(), data, SLOW_READ_PART));
	assertTrue (patternResponseEnd(data, 0, PATTERN_BODY_SIZE, 0) == data.size());

	srv.stop();
}


void HTTPReactorServerTest::testMaxKeepAliveRequests()
{
	HTTPServerParams::Ptr pParams = oneReactorParams(_handlerThreads);
	pParams->setMaxKeepAliveRequests(2);
	Poco::Net::HTTPReactorServer srv(0, pParams, new RequestHandlerFactory);
	srv.start();

	// The client does not close: the server ends the stream.
	std::string data;
	assertTrue (exchange(srv.port(), postRequest("req-1") + postRequest("req-2") + postRequest("req-3"), data));
	assertTrue (countOf(data, "HTTP/1.1 ") == 2);
	assertTrue (countOf(data, "Connection: Close\r\n") == 1);
	assertTrue (inOrder(data, {"req-1", "Connection: Close\r\n", "req-2"}));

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
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHandlerExceptionIsAnsweredWith500);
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
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testMalformedFramingEndsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testBodyInOneByteChunks);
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
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testResetWhileFileSent);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testDefaultSendTimeoutFreesReactor);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testAddressesOfPipelinedRequests);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testRequestsThenSendingSideClosed);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHandlerThreadsParameter);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHandlerThrowsAfterPartialResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHandlerTimeoutIsLoggedAsError);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testSlowClientDoesNotBlockOthers);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testPipelinedResponsesToSlowClient);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testNextRequestWaitsForKeptOutput);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testSendFileToSlowClient);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testResetBeforeFileResponseLogsNoError);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testResponseWithoutLengthToSlowClient);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testKeepAliveAfterResponseWithoutLength);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testKeepAliveAfterLastResponseWithoutLength);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHandlerThrowsAfterKeptResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testRequestErrorAfterKeptResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHandlerThrowsAfterResponseWithoutLength);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testNoLimitKeepsWholeResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testLimitWaitsForSlowClient);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testFailedWaitEndsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testFailedWaitResetsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHalfCloseWithKeptOutput);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testMalformedRequestAfterKeptResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopResetsKeptOutput);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopClosesFramedResponseGracefully);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testUpgradeInSynchronousMode);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testRefusedUpgradeInSynchronousMode);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testUpgradeHeadersOnOrdinaryRequest);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testExceptionLeavesChunkedBodyIncomplete);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testExceptionAfterDetachedSocket);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testExceptionWithUnreadInputSendsResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testExceptionAfterFailedSendClosesAtOnce);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testExceptionAfterHalfCloseWithKeptOutput);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testDetachedSocketSendsAfterException);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testSwitchToOtherProtocol);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testConnectionStaysNonBlocking);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStalledClientClosed);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testSmallWritesToSlowClient);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testConnectionWithoutRequestCloses);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testIdleConnectionClosesAfterKeepAliveTimeout);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testIncompleteHeaderCloses);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHeaderSentByteByByteCloses);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHeaderBehindLongHandler);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHeaderReceivedWhileResponseKept);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testIncompleteBodyCloses);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHeaderTimeoutDoesNotLimitBody);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testBodySentInPartsExtendsTimeout);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testZeroTimeoutEndsOnlyKeepAlive);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testKeepAliveTimeoutNotAfterLastResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHandlerLongerThanKeepAliveTimeout);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testResponseSlowerThanKeepAliveTimeout);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testMaxKeepAliveRequests);

#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_KQUEUE) || defined(POCO_HAVE_FD_POLL)
	// Handler threads are not supported where PollSet uses select().
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testUpgradedSocketSendsAfterHandlerWithHandlerThreads);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testHandlersRunConcurrently);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testOneHandlerThreadServesEveryConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testPipelinedRequestsWithHandlerThreads);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testRequestReceivedWhileHandled);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testClientLeavesDuringHandler);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testConnectionReleasedAfterHandler);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testRequestAboveQueueLimitIsRefused);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testRefusedClientThatDoesNotRead);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testDataLimitWhileRequestHandled);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testWebSocketWithHandlerThreads);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testRefusedUpgradeEndsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testReceiveTimeoutOfUpgradedSocketWithHandlerThreads);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopWithWebSocketOpen);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopWithRequestsInProgress);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopWithRequestsInProgressOnWorkerReactor);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testDestructorWithoutStop);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testUnreadResponsesDoNotHoldReactorWithHandlerThreads);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopWithUnreadResponsesWithHandlerThreads);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopWithUnreadResponsesAfterSendingSideClosed);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopWithUnreadResponsesWithTwoHandlerThreads);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testStopWithUnreadFileResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testResetWhileFileSentWithHandlerThreads);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testFileSendTimeoutLogsNoErrorWithHandlerThreads);
	CppUnit_addTest(pSuite, HTTPReactorServerTest, testDefaultSendTimeoutFreesReactorWithHandlerThreads);
#endif

	return pSuite;
}


HTTPReactorServerHandlerThreadsTest::HTTPReactorServerHandlerThreadsTest(const std::string& name):
	HTTPReactorServerTest(name, 2)
{
}


CppUnit::Test* HTTPReactorServerHandlerThreadsTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HTTPReactorServerHandlerThreadsTest");

#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_KQUEUE) || defined(POCO_HAVE_FD_POLL)
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testKeepAliveRequests);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testNotImplementedResponseWithKeepAlive);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHandlerExceptionKeepsServerAlive);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHandlerExceptionIsAnsweredWith500);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testSendTimeoutClosesStalledClient);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testPipelinedRequestsAnsweredInOrder);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testPipelinedRequestsSplitOverReads);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testMalformedRequestBehindValidOneCloses);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testMalformedFramingEndsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testBodyInOneByteChunks);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testRequestReceivedInPartWhileHandled);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testNoRequestHandledAfterConnectionClose);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testDataAfterConnectionCloseDiscarded);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testKeepAliveDisabledEndsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testResponseWithoutKeepAliveEndsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHTTP10RequestEndsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHandlerKeepAliveDoesNotOverrideClose);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testAddressesOfPipelinedRequests);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testRequestsThenSendingSideClosed);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHandlerThrowsAfterPartialResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHandlerTimeoutIsLoggedAsError);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testSlowClientDoesNotBlockOthers);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testPipelinedResponsesToSlowClient);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testSendFileToSlowClient);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testResetBeforeFileResponseLogsNoError);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testResponseWithoutLengthToSlowClient);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testKeepAliveAfterResponseWithoutLength);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testKeepAliveAfterLastResponseWithoutLength);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHandlerThrowsAfterKeptResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testRequestErrorAfterKeptResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHandlerThrowsAfterResponseWithoutLength);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testLimitWaitsForSlowClient);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testFailedWaitEndsConnection);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHalfCloseWithKeptOutput);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testMalformedRequestAfterKeptResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testExceptionLeavesChunkedBodyIncomplete);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testExceptionAfterDetachedSocket);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testExceptionWithUnreadInputSendsResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testExceptionAfterFailedSendClosesAtOnce);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testExceptionAfterHalfCloseWithKeptOutput);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testDetachedSocketSendsAfterException);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testSwitchToOtherProtocol);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testStalledClientClosed);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testSmallWritesToSlowClient);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testConnectionWithoutRequestCloses);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testIdleConnectionClosesAfterKeepAliveTimeout);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testIncompleteHeaderCloses);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHeaderSentByteByByteCloses);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHeaderReceivedWhileResponseKept);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testIncompleteBodyCloses);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHeaderTimeoutDoesNotLimitBody);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testBodySentInPartsExtendsTimeout);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testZeroTimeoutEndsOnlyKeepAlive);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testKeepAliveTimeoutNotAfterLastResponse);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testHandlerLongerThanKeepAliveTimeout);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testResponseSlowerThanKeepAliveTimeout);
	CppUnit_addTest(pSuite, HTTPReactorServerHandlerThreadsTest, testMaxKeepAliveRequests);
#endif

	return pSuite;
}
