//
// WebSocketTest.cpp
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "WebSocketTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "JoinGuard.h"
#include "WriteFile.h"
#include "Poco/Net/WebSocket.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/SocketStream.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Exception.h"
#include "Poco/Thread.h"
#include "Poco/Timestamp.h"
#include "Poco/Timespan.h"
#include "Poco/Buffer.h"
#include "Poco/Event.h"
#include "Poco/FileStream.h"
#include "Poco/Mutex.h"
#include "Poco/SharedPtr.h"
#include "Poco/AutoPtr.h"
#include "Poco/RefCountedObject.h"
#include "Poco/TemporaryFile.h"
#include <atomic>
#include <cstring>
#include <set>
#include <string>
#include <type_traits>
#include <utility>


using Poco::Net::HTTPClientSession;
using Poco::Net::HTTPRequest;
using Poco::Net::HTTPResponse;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;
using Poco::Net::HTTPServerRequestImpl;
using Poco::Net::Socket;
using Poco::Net::SocketAddress;
using Poco::Net::SocketStream;
using Poco::Net::StreamSocket;
using Poco::Net::WebSocket;
using Poco::Net::WebSocketException;
using Poco::Net::ConnectionAbortedException;
using Poco::Net::InvalidSocketException;
using Poco::IOException;
using Poco::InvalidArgumentException;


namespace
{
	class WebSocketRequestHandler: public Poco::Net::HTTPRequestHandler
	{
	public:
		explicit WebSocketRequestHandler(std::size_t bufSize = 1024): _bufSize(bufSize)
		{
		}

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			try
			{
				WebSocket ws(request, response);
				Poco::Buffer<char> buffer(_bufSize);
				int flags;
				int n;
				do
				{
					n = ws.receiveFrame(buffer.begin(), static_cast<int>(buffer.size()), flags);
					if (n > 0) ws.sendFrame(buffer.begin(), n, flags);
				}
				while (n > 0 && (flags & WebSocket::FRAME_OP_BITMASK) != WebSocket::FRAME_OP_CLOSE);
			}
			catch (WebSocketException& exc)
			{
				switch (exc.code())
				{
				case WebSocket::WS_ERR_HANDSHAKE_UNSUPPORTED_VERSION:
					response.set("Sec-WebSocket-Version", WebSocket::WEBSOCKET_VERSION);
					[[fallthrough]];
				case WebSocket::WS_ERR_NO_HANDSHAKE:
				case WebSocket::WS_ERR_HANDSHAKE_NO_VERSION:
				case WebSocket::WS_ERR_HANDSHAKE_NO_KEY:
					response.setStatusAndReason(HTTPResponse::HTTP_BAD_REQUEST);
					response.setContentLength(0);
					response.send();
					break;
				}
			}
			catch (ConnectionAbortedException&)
			{
			}
			catch (IOException&)
			{
			}
		}

	private:
		std::size_t _bufSize;
	};

	class WebSocketRequestHandlerFactory: public Poco::Net::HTTPRequestHandlerFactory
	{
	public:
		explicit WebSocketRequestHandlerFactory(std::size_t bufSize = 1024): _bufSize(bufSize)
		{
		}

		Poco::Net::HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override
		{
			return new WebSocketRequestHandler(_bufSize);
		}

	private:
		std::size_t _bufSize;
	};

	class OriginRequestHandlerFactory: public Poco::Net::HTTPRequestHandlerFactory
		/// Its handlers open a WebSocket for the requests of pages of
		/// allowedOrigins, too, and answer a refused origin with 403.
	{
	public:
		explicit OriginRequestHandlerFactory(const std::vector<std::string>& allowedOrigins): _allowedOrigins(allowedOrigins)
		{
		}

		Poco::Net::HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override
		{
			return new Handler(_allowedOrigins);
		}

	private:
		class Handler: public Poco::Net::HTTPRequestHandler
		{
		public:
			explicit Handler(const std::vector<std::string>& allowedOrigins): _allowedOrigins(allowedOrigins)
			{
			}

			void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
			{
				try
				{
					WebSocket ws = _allowedOrigins.empty() ? WebSocket(request, response) : WebSocket(request, response, _allowedOrigins);
				}
				catch (const WebSocketException& exc)
				{
					response.setStatusAndReason(exc.code() == WebSocket::WS_ERR_ORIGIN_NOT_ALLOWED ? HTTPResponse::HTTP_FORBIDDEN : HTTPResponse::HTTP_BAD_REQUEST);
					response.setContentLength(0);
					response.send();
				}
			}

		private:
			std::vector<std::string> _allowedOrigins;
		};

		std::vector<std::string> _allowedOrigins;
	};

	bool acceptsOrigin(Poco::UInt16 port, const std::string& host, const std::string& origin)
		/// Returns true if the server at port accepts a handshake request with
		/// these Host and Origin headers, false if it refuses the origin.
	{
		HTTPClientSession cs("127.0.0.1", port);
		HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
		HTTPResponse response;
		request.set("Host", host);
		request.set("Origin", origin);
		try
		{
			WebSocket ws(cs, request, response);
		}
		catch (const WebSocketException&)
		{
			if (response.getStatus() != HTTPResponse::HTTP_FORBIDDEN) throw;
			return false;
		}
		return true;
	}

	template <typename Receive>
	int receiveFrameNB(WebSocket& ws, Receive receive)
		/// Calls receive(), which receives a frame from the non-blocking
		/// WebSocket ws, until it returns a complete frame or no data arrives
		/// within 10 seconds. Returns the result of the last call, or -1 if
		/// no call was made.
	{
		const Poco::Timespan timeout(10, 0);
		int n = -1;
		Poco::Timestamp start;
		while (n < 0 && !start.isElapsed(timeout.totalMicroseconds()) && ws.poll(timeout, Poco::Net::Socket::SELECT_READ))
		{
			n = receive();
		}
		return n;
	}

	struct SingleFrameState: public Poco::RefCountedObject
		/// Shared with SingleFrameRequestHandler: the WebSocket it reads from,
		/// so that a reader which does not return can still be released, and
		/// the outcome of that read. Reference counted, because a reader that
		/// never returns outlives the test that started it.
	{
		using Ptr = Poco::AutoPtr<SingleFrameState>;

		Poco::FastMutex mutex;
		Poco::SharedPtr<WebSocket> pWebSocket;
		Poco::Event upgraded;
		Poco::Event done;
		std::atomic<int> received{-1};
		std::atomic<int> flags{-1};
		std::atomic<int> errorCode{0};
			/// The code of the WebSocketException caught by the reader,
			/// or 0 if no exception was thrown.
		bool blocking = true;
			/// Whether the reader reads the frame in blocking mode. A
			/// non-blocking reader retries until the frame is complete, the
			/// connection is reported closed, or its own deadline passes.
		int allowedRSV = 0;
		int bufferSize = 256;
	};

	class SingleFrameRequestHandler: public Poco::Net::HTTPRequestHandler
		/// Upgrades the connection, then reads one frame and reports what
		/// that read returned.
	{
	public:
		explicit SingleFrameRequestHandler(SingleFrameState::Ptr pState): _pState(pState)
		{
		}

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			Poco::SharedPtr<WebSocket> pWebSocket = new WebSocket(request, response);
			pWebSocket->setAllowedRSVBits(_pState->allowedRSV);
			if (!_pState->blocking) pWebSocket->setBlocking(false);
			{
				Poco::FastMutex::ScopedLock lock(_pState->mutex);
				_pState->pWebSocket = pWebSocket;
			}
			_pState->upgraded.set();

			Poco::Buffer<char> buffer(_pState->bufferSize);
			int flags = 0;
			try
			{
				int n = pWebSocket->receiveFrame(buffer.begin(), static_cast<int>(buffer.size()), flags);
				if (!_pState->blocking)
				{
					// A non-blocking read answers with a negative value while
					// the frame is incomplete. Retry until it is complete or
					// the connection is reported closed.
					Poco::Timestamp start;
					while (n < 0 && !start.isElapsed(10*1000000))
					{
						Poco::Thread::sleep(1);
						n = pWebSocket->receiveFrame(buffer.begin(), static_cast<int>(buffer.size()), flags);
					}
				}
				_pState->received = n;
				_pState->flags = flags;
				_pState->errorCode = 0;
			}
			catch (WebSocketException& exc)
			{
				_pState->received = -1;
				_pState->errorCode = exc.code();
			}
			catch (Poco::Exception&)
			{
				_pState->received = -1;
				_pState->errorCode = -1;
			}
			_pState->done.set();
		}

	private:
		SingleFrameState::Ptr _pState;
	};

	class SingleFrameRequestHandlerFactory: public Poco::Net::HTTPRequestHandlerFactory
	{
	public:
		explicit SingleFrameRequestHandlerFactory(SingleFrameState::Ptr pState): _pState(pState)
		{
		}

		Poco::Net::HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override
		{
			return new SingleFrameRequestHandler(_pState);
		}

	private:
		SingleFrameState::Ptr _pState;
	};

	struct UpgradeState: public Poco::RefCountedObject
		/// Shared with UpgradeRequestHandler: the server-side WebSocket it
		/// creates, for the test to receive from. Reference counted, because
		/// the handler may still be returning when the test ends.
	{
		using Ptr = Poco::AutoPtr<UpgradeState>;

		Poco::SharedPtr<WebSocket> pWebSocket;
		Poco::Event upgraded;
	};

	class UpgradeRequestHandler: public Poco::Net::HTTPRequestHandler
		/// Upgrades the connection and hands the WebSocket to the test.
	{
	public:
		explicit UpgradeRequestHandler(UpgradeState::Ptr pState): _pState(pState)
		{
		}

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			_pState->pWebSocket = new WebSocket(request, response);
			_pState->upgraded.set();
		}

	private:
		UpgradeState::Ptr _pState;
	};

	class UpgradeRequestHandlerFactory: public Poco::Net::HTTPRequestHandlerFactory
	{
	public:
		explicit UpgradeRequestHandlerFactory(UpgradeState::Ptr pState): _pState(pState)
		{
		}

		Poco::Net::HTTPRequestHandler* createRequestHandler(const HTTPServerRequest&) override
		{
			return new UpgradeRequestHandler(_pState);
		}

	private:
		UpgradeState::Ptr _pState;
	};

	[[nodiscard]] std::string numberedLines(std::size_t size)
		/// Returns lines with increasing numbers, cut to the given size.
	{
		std::string content;
		for (int i = 0; content.size() < size; ++i) content += std::to_string(i) + '\n';
		content.resize(size);
		return content;
	}

	[[nodiscard]] std::string receiveBinaryMessages(WebSocket& ws, std::size_t size)
		/// Receives binary messages of one frame each until their payloads have the given size.
		/// Another frame, an exception or the receive timeout ends it early.
	{
		Poco::Buffer<char> payloads(0);
		try
		{
			int flags = WebSocket::FRAME_BINARY;
			while (payloads.size() < size && ws.receiveFrame(payloads, flags) > 0 && flags == WebSocket::FRAME_BINARY)
			{
			}
		}
		catch (const Poco::Exception&)
		{
		}
		return std::string(payloads.begin(), payloads.size());
	}

	std::string maskedTextFrame(const std::string& payload)
		/// Returns a text frame with the given payload of at most 125 bytes,
		/// masked as a client sends it.
	{
		constexpr char mask[] = {'\x01', '\x02', '\x03', '\x04'};
		std::string frame;
		frame.push_back('\x81');
		frame.push_back(static_cast<char>(0x80 | payload.size()));
		frame.append(mask, sizeof(mask));
		for (std::size_t i = 0; i < payload.size(); i++)
		{
			frame.push_back(static_cast<char>(payload[i] ^ mask[i % sizeof(mask)]));
		}
		return frame;
	}
}


WebSocketTest::WebSocketTest(const std::string& name): CppUnit::TestCase(name)
{
}


WebSocketTest::~WebSocketTest() = default;


void WebSocketTest::testWebSocket()
{
	static_assert(std::is_nothrow_copy_constructible_v<WebSocket> && std::is_nothrow_copy_assignable_v<WebSocket>);
	static_assert(std::is_nothrow_move_constructible_v<WebSocket> && std::is_nothrow_move_assignable_v<WebSocket>);

	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory, ss, new Poco::Net::HTTPServerParams);
	server.start();

	Poco::Thread::sleep(200);

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws0 = WebSocket(cs, request, response);
	const auto* pImpl = ws0.impl();
	WebSocket ws(std::move(ws0));
	assertTrue (ws.impl() == pImpl);
	assertTrue (ws0.isNull());
	try
	{
		ws0.sendFrame("x", 1); // NOLINT(bugprone-use-after-move)
		fail("must throw");
	}
	catch (InvalidSocketException&)
	{
	}
	ws0 = std::move(ws);
	assertTrue (ws0.impl() == pImpl);
	assertTrue (ws.isNull()); // NOLINT(bugprone-use-after-move)
	ws = std::move(ws0);

	Socket socket(ws);
	WebSocket converted(std::move(socket));
	assertTrue (converted.impl() == pImpl);
	assertTrue (socket.isNull()); // NOLINT(bugprone-use-after-move)
	StreamSocket stream(SocketAddress::IPv4);
	try
	{
		const WebSocket incompatible(std::move(stream));
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (stream.isNull());
	const WebSocket withoutImpl(std::move(socket));
	assertTrue (withoutImpl.isNull());

	try
	{
		converted = std::move(stream);
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (stream.isNull());
	assertTrue (converted.impl() == pImpl);
	converted = std::move(socket);
	assertTrue (converted.isNull());
	Socket other(ws);
	converted = std::move(other);
	assertTrue (converted.impl() == pImpl);
	assertTrue (other.isNull()); // NOLINT(bugprone-use-after-move)

	std::string payload("x");
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	char buffer[1024] = {};
	int flags;
	int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);
	assertTrue (flags == WebSocket::FRAME_TEXT);

	for (int i = 2; i < 20; i++)
	{
		payload.assign(i, 'x');
		ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
		n = ws.receiveFrame(buffer, sizeof(buffer), flags);
		assertTrue (n == payload.size());
		assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);
		assertTrue (flags == WebSocket::FRAME_TEXT);

		ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
		Poco::Buffer<char> pocobuffer(0);
		assertTrue(0 == pocobuffer.size());
		n = ws.receiveFrame(pocobuffer, flags);
		assertTrue (n == payload.size());
		assertTrue (n == pocobuffer.size());
		assertTrue (payload.compare(0, payload.size(), pocobuffer.begin(), n) == 0);
		assertTrue (flags == WebSocket::FRAME_TEXT);
	}

	for (int i = 125; i < 129; i++)
	{
		payload.assign(i, 'x');
		ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
		n = ws.receiveFrame(buffer, sizeof(buffer), flags);
		assertTrue (n == payload.size());
		assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);
		assertTrue (flags == WebSocket::FRAME_TEXT);

		ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
		Poco::Buffer<char> pocobuffer(0);
		n = ws.receiveFrame(pocobuffer, flags);
		assertTrue (n == payload.size());
		assertTrue (payload.compare(0, payload.size(), pocobuffer.begin(), n) == 0);
		assertTrue (flags == WebSocket::FRAME_TEXT);
	}

	payload = "Hello, world!";
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);
	assertTrue (flags == WebSocket::FRAME_TEXT);

	payload = "Hello, universe!";
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()), WebSocket::FRAME_BINARY);
	n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);
	assertTrue (flags == WebSocket::FRAME_BINARY);

	ws.shutdown();
	n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertTrue (n == 2);
	assertTrue ((flags & WebSocket::FRAME_OP_BITMASK) == WebSocket::FRAME_OP_CLOSE);

	ws.close();
	server.stop();
}


void WebSocketTest::testBufVecOverloadsRefused()
{
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory, ss, new Poco::Net::HTTPServerParams);
	server.start();

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);

	char data[] = "unframed";
	Poco::Net::SocketBufVec vec{Poco::Net::Socket::makeBuffer(data, sizeof(data) - 1)};
	try
	{
		ws.sendBytes(vec);
		fail("sendBytes() of a SocketBufVec bypasses the framing - must throw");
	}
	catch (Poco::InvalidAccessException&)
	{
	}
	try
	{
		ws.receiveBytes(vec);
		fail("receiveBytes() into a SocketBufVec bypasses the framing - must throw");
	}
	catch (Poco::InvalidAccessException&)
	{
	}

	// the echo arrives intact only if the refused calls did not touch the connection
	std::string payload("Hello, world!");
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	char buffer[1024] = {};
	int flags;
	int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);
	assertTrue (flags == WebSocket::FRAME_TEXT);

	ws.close();
	server.stop();
}


void WebSocketTest::testReleaseSocketRefused()
{
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory, ss, new Poco::Net::HTTPServerParams);
	server.start();

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);

	try
	{
		[[maybe_unused]] const poco_socket_t fd = ws.impl()->releaseSocket();
		fail("releaseSocket() on a WebSocket must throw");
	}
	catch (Poco::InvalidAccessException&)
	{
	}

	// the echo arrives intact only if the refused call did not touch the connection
	std::string payload("Hello, world!");
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	char buffer[1024] = {};
	int flags = 0;
	int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertTrue (n == static_cast<int>(payload.size()));
	assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);

	ws.close();
	server.stop();
}


void WebSocketTest::testAbortConnection()
{
	SingleFrameState::Ptr pState = new SingleFrameState;
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new SingleFrameRequestHandlerFactory(pState), ss, new Poco::Net::HTTPServerParams);
	server.start();

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);
	ws.setReceiveTimeout(Poco::Timespan(5, 0));
	assertTrue (pState->upgraded.tryWait(10000));

	// the server waits for a frame and sends nothing, so the receive waits
	Poco::Event receiving;
	Poco::Thread reader;
	reader.startFunc([&ws, &receiving]()
	{
		receiving.set();
		try
		{
			char buffer[256];
			int flags = 0;
			ws.receiveFrame(buffer, sizeof(buffer), flags);
		}
		catch (Poco::Exception&)
		{
		}
	});
	receiving.wait();

	ws.impl()->abortConnection();
	const bool readerEnded = reader.tryJoin(1000);
	reader.join();
	const bool serverReturned = pState->done.tryWait(10000);
	const bool closeFrameReceived = pState->received >= 0 &&
		(pState->flags & WebSocket::FRAME_OP_BITMASK) == WebSocket::FRAME_OP_CLOSE;
	server.stop();

	assertTrue (readerEnded);
	assertTrue (serverReturned);
	assertFalse (closeFrameReceived);
}


void WebSocketTest::testWebSocketLarge()
{
	const int msgSize = 64000;

	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory(msgSize), ss, new Poco::Net::HTTPServerParams);
	server.start();

	Poco::Thread::sleep(200);

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);
	ws.setSendBufferSize(msgSize);
	ws.setReceiveBufferSize(msgSize);
	std::string payload(msgSize, 'x');
	SocketStream sstr(ws);
	sstr << payload;
	sstr.flush();

	char buffer[msgSize + 1] = {};
	int flags;
	int n = 0;
	do
	{
		n += ws.receiveFrame(buffer + n, sizeof(buffer) - n, flags);
	} while (n > 0 && n < msgSize);

	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);

	ws.close();
	server.stop();
}


void WebSocketTest::testSocketStreamWritesBufferSizedFrames()
{
	constexpr int BLOCK_SIZE = 4096;

	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory, ss, new Poco::Net::HTTPServerParams);
	server.start();

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);
	ws.setReceiveTimeout(Poco::Timespan(10, 0));
	SocketStream sstr(ws);

	// The server rejects frames larger than its 1024 byte buffer, the
	// buffer size of the stream.
	const std::string payload(BLOCK_SIZE, 'x');
	sstr.write(payload.data(), BLOCK_SIZE);
	sstr.flush();
	assertTrue (sstr.good());

	char buffer[BLOCK_SIZE];
	std::string received;
	int flags = 0;
	int n = 0;
	do
	{
		n = ws.receiveFrame(buffer, sizeof(buffer), flags);
		if (n > 0) received.append(buffer, n);
	}
	while (n > 0 && received.size() < payload.size());
	assertEqual (payload, received);

	ws.close();
	server.stop();
}


void WebSocketTest::testSendFile()
{
	UpgradeState::Ptr pState = new UpgradeState;
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new UpgradeRequestHandlerFactory(pState), ss, new Poco::Net::HTTPServerParams);
	server.start();

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);
	assertTrue (pState->upgraded.tryWait(10000));
	const Poco::Timespan timeout(5, 0);
	ws.setSendTimeout(timeout);
	pState->pWebSocket->setReceiveTimeout(timeout);

	const std::string content = numberedLines(100000);
	Poco::TemporaryFile file;
	writeFile(file.path(), content);
	Poco::FileInputStream istr(file.path());
	constexpr std::streamoff OFFSET = 1000;
	constexpr std::streamsize COUNT = 50000;

	std::streamsize sent = -1;
	std::string received;
	{
		Poco::Thread reader;
		reader.startFunc([&pState, &received] { received = receiveBinaryMessages(*pState->pWebSocket, COUNT); });
		const JoinGuard joinReader(reader);
		sent = ws.sendFile(istr, OFFSET, COUNT);
	}
	assertTrue (sent == COUNT);
	assertTrue (received == content.substr(OFFSET, COUNT));

	ws.close();
	server.stop();
}


void WebSocketTest::testSendFileNB()
{
	UpgradeState::Ptr pState = new UpgradeState;
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new UpgradeRequestHandlerFactory(pState), ss, new Poco::Net::HTTPServerParams);
	server.start();

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);
	assertTrue (pState->upgraded.tryWait(10000));
	const Poco::Timespan timeout(5, 0);
	ws.setReceiveTimeout(timeout);
	WebSocket& sender = *pState->pWebSocket;
	sender.setBlocking(false);

	const std::string content = numberedLines(8*1024*1024);
	Poco::TemporaryFile file;
	writeFile(file.path(), content);
	Poco::FileInputStream istr(file.path());

	// The peer does not read, so the socket is full in the middle of a frame.
	std::streamoff offset = 0;
	std::streamsize n = 0;
	while ((n = sender.sendFile(istr, offset)) > 0) offset += n;
	assertTrue (n == -1);

	std::string received;
	{
		Poco::Thread reader;
		reader.startFunc([&ws, &received, size = content.size()] { received = receiveBinaryMessages(ws, size); });
		const JoinGuard joinReader(reader);
		while (n != 0 && sender.poll(timeout, Socket::SELECT_WRITE))
		{
			n = sender.sendFile(istr, offset);
			if (n > 0) offset += n;
		}
	}
	assertTrue (offset == static_cast<std::streamoff>(content.size()));
	assertTrue (received == content);

	ws.close();
	server.stop();
}


void WebSocketTest::testOneLargeFrame(int msgSize)
{
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory(msgSize), ss, new Poco::Net::HTTPServerParams);
	server.start();

	Poco::Thread::sleep(200);

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);
	ws.setSendBufferSize(msgSize);
	ws.setReceiveBufferSize(msgSize);
	std::string payload(msgSize, 'x');

	ws.sendFrame(payload.data(), msgSize);

	Poco::Buffer<char> buffer(msgSize);
	int flags;
	int n;

	n = ws.receiveFrame(buffer.begin(), static_cast<int>(buffer.size()), flags);
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer.begin(), n) == 0);

	ws.sendFrame(payload.data(), msgSize);

	Poco::Buffer<char> pocobuffer(0);

	n = ws.receiveFrame(pocobuffer, flags);
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), pocobuffer.begin(), n) == 0);

	ws.close();
	server.stop();
}


void WebSocketTest::testWebSocketLargeInOneFrame()
{
	testOneLargeFrame(64000);
	testOneLargeFrame(70000);
}


void WebSocketTest::testPeerCloseAfterPartialHeader()
{
	peerCloseAfterPartialHeader(true);
}


void WebSocketTest::testPeerCloseAfterPartialHeaderNB()
{
	peerCloseAfterPartialHeader(false);
}


Poco::Net::StreamSocket WebSocketTest::connectWebSocket(const Poco::Net::SocketAddress& addr)
{
	HTTPClientSession cs("127.0.0.1", addr.port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	request.set("Connection", "Upgrade");
	request.set("Upgrade", "websocket");
	request.set("Sec-WebSocket-Version", WebSocket::WEBSOCKET_VERSION);
	request.set("Sec-WebSocket-Key", "dGhlIHNhbXBsZSBub25jZQ==");
	cs.setKeepAlive(true);
	cs.sendRequest(request);
	HTTPResponse response;
	cs.receiveResponse(response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_SWITCHING_PROTOCOLS);
	return cs.detachSocket();
}


void WebSocketTest::peerCloseAfterPartialHeader(bool blocking)
{
	SingleFrameState::Ptr pState = new SingleFrameState;
	pState->blocking = blocking;
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new SingleFrameRequestHandlerFactory(pState), ss, new Poco::Net::HTTPServerParams);
	server.start();

	// The handshake is done by hand so that the frame following it can be
	// sent in pieces.
	Poco::Net::StreamSocket ws = connectWebSocket(ss.address());
	assertTrue (pState->upgraded.tryWait(10000));

	// The first two bytes of a masked text frame carrying four bytes of
	// payload. The four mask bytes that would complete its header never
	// arrive, because the peer closes instead.
	const char partialHeader[2] = {'\x81', '\x84'};
	ws.sendBytes(partialHeader, sizeof(partialHeader));
	// shutdownSend() rather than close(), which would send a reset if the
	// socket still held unread data
	ws.shutdownSend();

	// The peer is gone, so the header can never be completed: the read must
	// report the closed connection rather than wait for the rest of it.
	bool returned = pState->done.tryWait(10000);
	if (!returned)
	{
		// Release the reader, so that neither this server's shutdown nor
		// the rest of the suite waits for a thread that never returns. The
		// state is reference counted, so a reader that stays stuck through
		// this keeps what it writes to alive.
		Poco::FastMutex::ScopedLock lock(pState->mutex);
		if (pState->pWebSocket != nullptr) pState->pWebSocket->close();
		pState->done.tryWait(10000);
	}
	assertTrue (returned);
	assertTrue (pState->received == 0);
	assertTrue (pState->flags == 0);

	ws.close();
	server.stop();
}


void WebSocketTest::testWebSocketNB()
{
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory(256*1024), ss, new Poco::Net::HTTPServerParams);
	server.start();
	
	Poco::Thread::sleep(200);
	
	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);
	ws.setBlocking(false);

	int flags;
	char buffer[256*1024] = {};
	int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertTrue (n < 0);

	std::string payload("x");
	n = ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	assertTrue (n > 0);
	n = receiveFrameNB(ws, [&] { return ws.receiveFrame(buffer, sizeof(buffer), flags); });
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);
	assertTrue (flags == WebSocket::FRAME_TEXT);

	ws.setSendBufferSize(256*1024);
	ws.setReceiveBufferSize(256*1024);

	payload.assign(256000, 'z');
	n = ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	assertTrue (n > 0);
	n = receiveFrameNB(ws, [&] { return ws.receiveFrame(buffer, sizeof(buffer), flags); });
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);
	assertTrue (flags == WebSocket::FRAME_TEXT);
	
	n = ws.shutdown();
	assertTrue (n > 0);

	n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	while (n < 0)
	{
		n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	}
	assertTrue (n == 2);
	assertTrue ((flags & WebSocket::FRAME_OP_BITMASK) == WebSocket::FRAME_OP_CLOSE);
	
	ws.close();
	server.stop();
}


void WebSocketTest::testBlockingThenNonBlockingReceive()
{
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory, ss, new Poco::Net::HTTPServerParams);
	server.start();

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);

	char buffer[1024] = {};
	int flags = 0;
	std::string payload("blocking");
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertEqual (static_cast<int>(payload.size()), n);

	ws.setBlocking(false);
	payload = "non-blocking";
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	n = receiveFrameNB(ws, [&] { return ws.receiveFrame(buffer, sizeof(buffer), flags); });
	assertEqual (static_cast<int>(payload.size()), n);
	assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);
	assertTrue (flags == WebSocket::FRAME_TEXT);

	ws.setBlocking(true);
	payload = "blocking into a Buffer";
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	Poco::Buffer<char> pocoBuffer(0);
	n = ws.receiveFrame(pocoBuffer, flags);
	assertEqual (static_cast<int>(payload.size()), n);

	ws.setBlocking(false);
	payload = "non-blocking into a Buffer";
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	pocoBuffer.resize(0);
	n = receiveFrameNB(ws, [&] { return ws.receiveFrame(pocoBuffer, flags); });
	assertEqual (static_cast<int>(payload.size()), n);
	assertTrue (payload.compare(0, payload.size(), pocoBuffer.begin(), n) == 0);
	assertTrue (flags == WebSocket::FRAME_TEXT);

	ws.close();
	server.stop();
}


void WebSocketTest::testNonBlockingReceiveRetryWithLargerBuffer()
{
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory, ss, new Poco::Net::HTTPServerParams);
	server.start();

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);
	ws.setBlocking(false);

	char buffer[1024] = {};
	constexpr int smallBufferSize = 16;
	int flags = 0;
	// A frame of the same size is received first, so that a retry which
	// wrongly continues the next frame writes into a buffer of that size and
	// fails the checks below instead of crashing.
	std::string payload(32, 'a');
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	int n = receiveFrameNB(ws, [&] { return ws.receiveFrame(buffer, sizeof(buffer), flags); });
	assertEqual (static_cast<int>(payload.size()), n);

	payload = "a payload larger than the buffer";
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	try
	{
		n = receiveFrameNB(ws, [&] { return ws.receiveFrame(buffer, smallBufferSize, flags); });
		failmsg("must throw WebSocketException, but received " + std::to_string(n));
	}
	catch (WebSocketException& exc)
	{
		assertEqual (static_cast<int>(WebSocket::WS_ERR_PAYLOAD_TOO_BIG), exc.code());
	}

	n = receiveFrameNB(ws, [&] { return ws.receiveFrame(buffer, sizeof(buffer), flags); });
	assertEqual (static_cast<int>(payload.size()), n);
	assertEqual (payload, std::string(buffer, n));
	assertTrue (flags == WebSocket::FRAME_TEXT);

	ws.close();
	server.stop();
}


void WebSocketTest::testNonBlockingThenBlockingReceive()
{
	UpgradeState::Ptr pState = new UpgradeState;
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new UpgradeRequestHandlerFactory(pState), ss, new Poco::Net::HTTPServerParams);
	server.start();

	// The client side is a plain socket, so that a frame can be sent in two
	// parts.
	Poco::Net::StreamSocket sock = connectWebSocket(ss.address());
	assertTrue (pState->upgraded.tryWait(10000));
	WebSocket& ws = *pState->pWebSocket;

	const Poco::Timespan timeout(10, 0);
	// The first part is the frame header and four payload bytes. The payload
	// byte after them has an RSV bit set, so that a receive which takes the
	// rest for a frame header fails.
	constexpr int firstPartLength = 10;
	char buffer[256] = {};
	Poco::Buffer<char> pocoBuffer(0);
	int flags = 0;
	for (bool intoBuffer: {false, true})
	{
		const std::string payload = intoBuffer ? "second frame into a Buffer" : "first part, then the rest";
		const std::string frame = maskedTextFrame(payload);
		ws.setBlocking(false);
		sock.sendBytes(frame.data(), firstPartLength);
		assertTrue (ws.poll(timeout, Poco::Net::Socket::SELECT_READ));
		assertEqual (-1, intoBuffer ? ws.receiveFrame(pocoBuffer, flags) : ws.receiveFrame(buffer, sizeof(buffer), flags));
		sock.sendBytes(frame.data() + firstPartLength, static_cast<int>(frame.size()) - firstPartLength);
		ws.setBlocking(true);
		int n = intoBuffer ? ws.receiveFrame(pocoBuffer, flags) : ws.receiveFrame(buffer, sizeof(buffer), flags);
		assertEqual (static_cast<int>(payload.size()), n);
		assertEqual (payload, intoBuffer ? std::string(pocoBuffer.begin(), pocoBuffer.size()) : std::string(buffer, n));
		assertTrue (flags == WebSocket::FRAME_TEXT);
	}

	sock.close();
	ws.close();
	server.stop();
}


void WebSocketTest::testNonBlockingThenBlockingReceiveCutShort()
{
	for (bool intoBuffer: {false, true})
	{
		UpgradeState::Ptr pState = new UpgradeState;
		Poco::Net::ServerSocket ss(0);
		Poco::Net::HTTPServer server(new UpgradeRequestHandlerFactory(pState), ss, new Poco::Net::HTTPServerParams);
		server.start();

		Poco::Net::StreamSocket sock = connectWebSocket(ss.address());
		assertTrue (pState->upgraded.tryWait(10000));
		WebSocket& ws = *pState->pWebSocket;

		const Poco::Timespan timeout(10, 0);
		constexpr int firstPartLength = 10;
		constexpr int secondPartLength = 4;
		char buffer[256] = {};
		Poco::Buffer<char> pocoBuffer(0);
		int flags = 0;
		const std::string frame = maskedTextFrame("first part, then less than the rest");
		ws.setBlocking(false);
		sock.sendBytes(frame.data(), firstPartLength);
		assertTrue (ws.poll(timeout, Poco::Net::Socket::SELECT_READ));
		assertEqual (-1, intoBuffer ? ws.receiveFrame(pocoBuffer, flags) : ws.receiveFrame(buffer, sizeof(buffer), flags));
		// A part of the rest, then the end of the connection
		sock.sendBytes(frame.data() + firstPartLength, secondPartLength);
		sock.shutdownSend();
		ws.setBlocking(true);
		try
		{
			int n = intoBuffer ? ws.receiveFrame(pocoBuffer, flags) : ws.receiveFrame(buffer, sizeof(buffer), flags);
			failmsg("must throw WebSocketException, but received " + std::to_string(n));
		}
		catch (WebSocketException& exc)
		{
			assertEqual (static_cast<int>(WebSocket::WS_ERR_INCOMPLETE_FRAME), exc.code());
		}

		sock.close();
		ws.close();
		server.stop();
	}
}


void WebSocketTest::testBlockingReceiveBufferedShortFrames()
{
	UpgradeState::Ptr pState = new UpgradeState;
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new UpgradeRequestHandlerFactory(pState), ss, new Poco::Net::HTTPServerParams);
	server.start();

	Poco::Net::StreamSocket sock = connectWebSocket(ss.address());
	assertTrue (pState->upgraded.tryWait(10000));
	WebSocket& ws = *pState->pWebSocket;
	// A receive that waits for data which never comes fails with a timeout.
	ws.setReceiveTimeout(Poco::Timespan(2, 0));

	// A text frame and a close frame without payload, together no longer than
	// the longest header, sent in one piece: the first receive takes both into
	// the buffer, and the peer sends nothing more.
	const std::string frames = maskedTextFrame("ab") + std::string("\x88\x80\x01\x02\x03\x04", 6);
	sock.sendBytes(frames.data(), static_cast<int>(frames.size()));

	char buffer[256] = {};
	int flags = 0;
	int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertEqual (2, n);
	assertEqual (std::string("ab"), std::string(buffer, n));
	assertTrue (flags == WebSocket::FRAME_TEXT);
	n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertEqual (0, n);
	assertTrue ((flags & WebSocket::FRAME_OP_BITMASK) == WebSocket::FRAME_OP_CLOSE);

	sock.close();
	ws.close();
	server.stop();
}


void WebSocketTest::testPayloadTooBigRejectedBeforeMask()
{
	UpgradeState::Ptr pState = new UpgradeState;
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new UpgradeRequestHandlerFactory(pState), ss, new Poco::Net::HTTPServerParams);
	server.start();

	Poco::Net::StreamSocket sock = connectWebSocket(ss.address());
	assertTrue (pState->upgraded.tryWait(10000));
	WebSocket& ws = *pState->pWebSocket;
	// A receive that waits for the mask bytes fails with a timeout.
	ws.setReceiveTimeout(Poco::Timespan(2, 0));

	// The header of a masked frame with a 64-bit length over the limit, without
	// its mask bytes; the peer sends nothing more.
	const std::string header("\x82\xFF\x00\x00\x00\x01\x00\x00\x00\x00", 10);
	sock.sendBytes(header.data(), static_cast<int>(header.size()));

	char buffer[256] = {};
	int flags = 0;
	try
	{
		int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
		failmsg("must throw WebSocketException, but received " + std::to_string(n));
	}
	catch (WebSocketException& exc)
	{
		assertEqual (static_cast<int>(WebSocket::WS_ERR_PAYLOAD_TOO_BIG), exc.code());
	}

	sock.close();
	ws.close();
	server.stop();
}


int WebSocketTest::sendServerFrame(const std::string& frameBytes, int allowedRSV, int bufferSize, int* pFlags, int* pReceived)
{
	SingleFrameState::Ptr pState = new SingleFrameState;
	pState->allowedRSV = allowedRSV;
	pState->bufferSize = bufferSize;
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new SingleFrameRequestHandlerFactory(pState), ss, new Poco::Net::HTTPServerParams);
	server.start();

	Poco::Net::StreamSocket sock = connectWebSocket(ss.address());
	assertTrue (pState->upgraded.tryWait(10000));

	sock.sendBytes(frameBytes.data(), static_cast<int>(frameBytes.size()));
	sock.shutdownSend();

	assertTrue (pState->done.tryWait(10000));
	int err = pState->errorCode;
	if (pFlags != nullptr) *pFlags = pState->flags;
	if (pReceived != nullptr) *pReceived = pState->received;

	sock.close();
	server.stop();

	return err;
}


void WebSocketTest::testMalformedFrameUnmaskedClient()
{
	const std::string unmaskedFrame = "\x81\x01\x41";
	assertEqual (static_cast<int>(WebSocket::WS_ERR_CORRUPT_FRAME), sendServerFrame(unmaskedFrame));
}


void WebSocketTest::testMalformedFrameRSV1Default()
{
	const std::string rsv1Frame = "\xC1\x81\x01\x02\x03\x04\x40";
	assertEqual (static_cast<int>(WebSocket::WS_ERR_CORRUPT_FRAME), sendServerFrame(rsv1Frame));
}


void WebSocketTest::testMalformedFrameRSV2Default()
{
	const std::string rsv2Frame = "\xA1\x81\x01\x02\x03\x04\x40";
	assertEqual (static_cast<int>(WebSocket::WS_ERR_CORRUPT_FRAME), sendServerFrame(rsv2Frame));
}


void WebSocketTest::testMalformedFrameRSV3Default()
{
	const std::string rsv3Frame = "\x91\x81\x01\x02\x03\x04\x40";
	assertEqual (static_cast<int>(WebSocket::WS_ERR_CORRUPT_FRAME), sendServerFrame(rsv3Frame));
}


void WebSocketTest::testAllowedRSV1Accepted()
{
	const std::string rsv1Frame = "\xC1\x81\x01\x02\x03\x04\x40";
	int flags = 0;
	int received = 0;
	int err = sendServerFrame(rsv1Frame, WebSocket::FRAME_FLAG_RSV1, 256, &flags, &received);
	assertEqual (0, err);
	assertEqual (1, received);
	assertTrue ((flags & WebSocket::FRAME_FLAG_RSV1) != 0);
}


void WebSocketTest::testMalformedFrameAllowedRSV1RejectRSV2()
{
	const std::string rsv2Frame = "\xA1\x81\x01\x02\x03\x04\x40";
	assertEqual (static_cast<int>(WebSocket::WS_ERR_CORRUPT_FRAME), sendServerFrame(rsv2Frame, WebSocket::FRAME_FLAG_RSV1));
}


void WebSocketTest::testMalformedFrameReservedOpcode03()
{
	const std::string opcode3 = "\x83\x81\x01\x02\x03\x04\x40";
	assertEqual (static_cast<int>(WebSocket::WS_ERR_CORRUPT_FRAME), sendServerFrame(opcode3));
}


void WebSocketTest::testMalformedFrameReservedControlOpcode0B()
{
	const std::string opcodeB = "\x8B\x81\x01\x02\x03\x04\x40";
	assertEqual (static_cast<int>(WebSocket::WS_ERR_CORRUPT_FRAME), sendServerFrame(opcodeB));
}


void WebSocketTest::testMalformedFrameFragmentedControlPing()
{
	const std::string fragPing = "\x09\x81\x01\x02\x03\x04\x40";
	assertEqual (static_cast<int>(WebSocket::WS_ERR_CORRUPT_FRAME), sendServerFrame(fragPing));
}


void WebSocketTest::testControlPing125Accepted()
{
	std::string ping125;
	ping125.push_back('\x89');
	ping125.push_back('\xFD');
	ping125.append("\x01\x02\x03\x04", 4);
	ping125.append(125, '\x00');
	int received = 0;
	int err = sendServerFrame(ping125, 0, 256, nullptr, &received);
	assertEqual (0, err);
	assertEqual (125, received);
}


void WebSocketTest::testControlPongEmptyAccepted()
{
	const std::string pongEmpty = "\x8A\x80\x01\x02\x03\x04";
	int flags = 0;
	int received = -1;
	int err = sendServerFrame(pongEmpty, 0, 256, &flags, &received);
	assertEqual (0, err);
	assertEqual (0, received);
	assertEqual (static_cast<int>(WebSocket::FRAME_FLAG_FIN) | static_cast<int>(WebSocket::FRAME_OP_PONG), flags);
}


void WebSocketTest::testTextWithoutFINAccepted()
{
	const std::string textNoFin = "\x01\x81\x01\x02\x03\x04\x40";
	int flags = 0;
	int received = -1;
	int err = sendServerFrame(textNoFin, 0, 256, &flags, &received);
	assertEqual (0, err);
	assertEqual (1, received);
	assertEqual (static_cast<int>(WebSocket::FRAME_OP_TEXT), flags);
}


void WebSocketTest::testContinuationFrameAccepted()
{
	const std::string contFrame = "\x80\x81\x01\x02\x03\x04\x40";
	int flags = 0;
	int received = -1;
	int err = sendServerFrame(contFrame, 0, 256, &flags, &received);
	assertEqual (0, err);
	assertEqual (1, received);
	assertEqual (static_cast<int>(WebSocket::FRAME_FLAG_FIN) | static_cast<int>(WebSocket::FRAME_OP_CONT), flags);
}


void WebSocketTest::testMalformedFrameControlPing126Rejected()
{
	std::string ping126;
	ping126.push_back('\x89');
	ping126.push_back('\xFE');
	ping126.push_back('\x00');
	ping126.push_back('\x7E');
	ping126.append("\x01\x02\x03\x04", 4);
	ping126.append(126, '\x00');
	assertEqual (static_cast<int>(WebSocket::WS_ERR_CORRUPT_FRAME), sendServerFrame(ping126, 0, 256));
}


void WebSocketTest::testMalformedFrameControlPing127Rejected()
{
	std::string ping127;
	ping127.push_back('\x89');
	ping127.push_back('\xFF');
	ping127.append(8, '\x00');
	ping127.append("\x01\x02\x03\x04", 4);
	assertEqual (static_cast<int>(WebSocket::WS_ERR_CORRUPT_FRAME), sendServerFrame(ping127, 0, 256));
}


void WebSocketTest::testMalformedFrameClientRejectsMaskedServerFrame()
{
	class TestWebSocket: public WebSocket
	{
	public:
		using WebSocket::computeAccept;
	};

	class MaskedFrameRequestHandler: public Poco::Net::HTTPRequestHandler
	{
	public:
		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			try
			{
				std::string key = request.get("Sec-WebSocket-Key", "");
				response.setStatusAndReason(HTTPResponse::HTTP_SWITCHING_PROTOCOLS);
				response.set("Upgrade", "websocket");
				response.set("Connection", "Upgrade");
				response.set("Sec-WebSocket-Accept", TestWebSocket::computeAccept(key));
				response.setContentLength(HTTPResponse::UNKNOWN_CONTENT_LENGTH);
				response.send().flush();

				HTTPServerRequestImpl& requestImpl = static_cast<HTTPServerRequestImpl&>(request);
				Poco::Net::StreamSocket sock = requestImpl.detachSocket();

				const char maskedFrame[] = {'\x81', '\x81', '\x01', '\x02', '\x03', '\x04', '\x40'};
				sock.sendBytes(maskedFrame, sizeof(maskedFrame));
				sock.shutdownSend();
				sock.close();
			}
			catch (Poco::Exception&)
			{
			}
		}
	};

	class MaskedFrameRequestHandlerFactory: public Poco::Net::HTTPRequestHandlerFactory
	{
	public:
		Poco::Net::HTTPRequestHandler* createRequestHandler(const HTTPServerRequest&) override
		{
			return new MaskedFrameRequestHandler;
		}
	};

	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new MaskedFrameRequestHandlerFactory, ss, new Poco::Net::HTTPServerParams);
	server.start();

	HTTPClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	try
	{
		WebSocket ws(cs, request, response);
		char buffer[64];
		int flags = 0;
		ws.receiveFrame(buffer, sizeof(buffer), flags);
		fail("expected WebSocketException for masked frame on client");
	}
	catch (WebSocketException& exc)
	{
		assertEqual (static_cast<int>(WebSocket::WS_ERR_CORRUPT_FRAME), exc.code());
	}

	server.stop();
}


void WebSocketTest::testMaskingKeyDiffersPerConnection()
{
	class TestWebSocket: public WebSocket
	{
	public:
		using WebSocket::computeAccept;
	};

	struct Captured
		/// The masking keys of the frames the clients sent.
	{
		Poco::Event done;
		Poco::FastMutex mutex;
		std::set<Poco::UInt32> masks;
		int frames = 0;
	};

	class MaskCaptureRequestHandler: public Poco::Net::HTTPRequestHandler
		/// Answers the handshake by hand and leaves the socket raw, so that the
		/// masking key of the frame the client sends stays visible.
	{
	public:
		explicit MaskCaptureRequestHandler(Captured& captured): _captured(captured)
		{
		}

		void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
		{
			try
			{
				std::string key = request.get("Sec-WebSocket-Key", "");
				response.setStatusAndReason(HTTPResponse::HTTP_SWITCHING_PROTOCOLS);
				response.set("Upgrade", "websocket");
				response.set("Connection", "Upgrade");
				response.set("Sec-WebSocket-Accept", TestWebSocket::computeAccept(key));
				response.setContentLength(HTTPResponse::UNKNOWN_CONTENT_LENGTH);
				response.send().flush();

				HTTPServerRequestImpl& requestImpl = static_cast<HTTPServerRequestImpl&>(request);
				Poco::Net::StreamSocket sock = requestImpl.detachSocket();

				// A text frame carrying one byte: two header bytes, the four mask
				// bytes and the masked payload.
				char frame[7] = {};
				int n = 0;
				while (n < static_cast<int>(sizeof(frame)))
				{
					const int received = sock.receiveBytes(frame + n, static_cast<int>(sizeof(frame)) - n);
					if (received <= 0) break;
					n += received;
				}
				if (n == static_cast<int>(sizeof(frame)))
				{
					Poco::UInt32 mask = 0;
					std::memcpy(&mask, frame + 2, sizeof(mask));
					Poco::FastMutex::ScopedLock lock(_captured.mutex);
					_captured.masks.insert(mask);
					++_captured.frames;
				}
				sock.close();
			}
			catch (Poco::Exception&)
			{
			}
			_captured.done.set();
		}

	private:
		Captured& _captured;
	};

	class MaskCaptureRequestHandlerFactory: public Poco::Net::HTTPRequestHandlerFactory
	{
	public:
		explicit MaskCaptureRequestHandlerFactory(Captured& captured): _captured(captured)
		{
		}

		Poco::Net::HTTPRequestHandler* createRequestHandler(const HTTPServerRequest&) override
		{
			return new MaskCaptureRequestHandler(_captured);
		}

	private:
		Captured& _captured;
	};

	// RFC 6455, section 5.3: the masking key comes from a strong source of
	// entropy, and the key of one frame does not let the peer predict the key
	// of the next. The connections follow one another closely, so that they
	// fall into the same second of the clock.
	constexpr int CONNECTIONS = 4;
	Captured captured;
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new MaskCaptureRequestHandlerFactory(captured), ss, new Poco::Net::HTTPServerParams);
	server.start();
	for (int i = 0; i < CONNECTIONS; ++i)
	{
		HTTPClientSession cs("127.0.0.1", ss.address().port());
		HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
		HTTPResponse response;
		WebSocket ws(cs, request, response);
		ws.sendFrame("A", 1, WebSocket::FRAME_TEXT);
		assertTrue (captured.done.tryWait(10000));
		ws.close();
	}
	server.stop();
	assertEqual (CONNECTIONS, captured.frames);
	assertEqual (CONNECTIONS, static_cast<int>(captured.masks.size()));
}


void WebSocketTest::testOrigin()
{
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new OriginRequestHandlerFactory({}), ss, new Poco::Net::HTTPServerParams);
	server.start();
	const Poco::UInt16 port = ss.address().port();

	// pages of the host that the request is sent to
	assertTrue (acceptsOrigin(port, "www.example.com", "http://www.example.com"));
	assertTrue (acceptsOrigin(port, "WWW.Example.com:80", "http://www.example.com"));
	assertTrue (acceptsOrigin(port, "localhost:9980", "http://localhost:9980"));
	assertTrue (acceptsOrigin(port, "[::1]:9980", "http://[::1]:9980"));
	// a proxy has ended TLS
	assertTrue (acceptsOrigin(port, "www.example.com", "https://www.example.com"));

	// pages of other hosts
	assertFalse (acceptsOrigin(port, "www.example.com", "http://example.com"));
	assertFalse (acceptsOrigin(port, "www.example.com", "http://www.example.com.example.org"));
	assertFalse (acceptsOrigin(port, "www.example.com", "http://www.example.com:8080"));
	assertFalse (acceptsOrigin(port, "localhost:9980", "http://localhost"));
	assertFalse (acceptsOrigin(port, "www.example.com", "ftp://www.example.com"));
	// sandboxed documents and local files
	assertFalse (acceptsOrigin(port, "www.example.com", "null"));
	assertFalse (acceptsOrigin(port, "www.example.com", ""));
	assertFalse (acceptsOrigin(port, "", "null"));
	assertFalse (acceptsOrigin(port, "www.example.com", "http://www.example.com:port"));

	server.stop();
}


void WebSocketTest::testAllowedOrigins()
{
	Poco::Net::ServerSocket ss(0);
	Poco::Net::HTTPServer server(new OriginRequestHandlerFactory({"https://www.example.com", "http://localhost:8080"}), ss, new Poco::Net::HTTPServerParams);
	server.start();
	const Poco::UInt16 port = ss.address().port();

	assertTrue (acceptsOrigin(port, "backend:9980", "https://www.example.com"));
	assertTrue (acceptsOrigin(port, "backend:9980", "http://localhost:8080"));
	assertTrue (acceptsOrigin(port, "backend:9980", "http://backend:9980"));
	assertFalse (acceptsOrigin(port, "backend:9980", "http://www.example.com"));
	assertFalse (acceptsOrigin(port, "backend:9980", "http://localhost"));
	assertFalse (acceptsOrigin(port, "backend:9980", "null"));
	server.stop();

	Poco::Net::ServerSocket ssAny(0);
	Poco::Net::HTTPServer serverAny(new OriginRequestHandlerFactory({"*"}), ssAny, new Poco::Net::HTTPServerParams);
	serverAny.start();
	assertTrue (acceptsOrigin(ssAny.address().port(), "backend:9980", "https://www.example.com"));
	assertTrue (acceptsOrigin(ssAny.address().port(), "backend:9980", "null"));
	serverAny.stop();
}


void WebSocketTest::setUp()
{
}


void WebSocketTest::tearDown()
{
}


CppUnit::Test* WebSocketTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("WebSocketTest");

	CppUnit_addTest(pSuite, WebSocketTest, testWebSocket);
	CppUnit_addTest(pSuite, WebSocketTest, testBufVecOverloadsRefused);
	CppUnit_addTest(pSuite, WebSocketTest, testReleaseSocketRefused);
	CppUnit_addTest(pSuite, WebSocketTest, testAbortConnection);
	CppUnit_addTest(pSuite, WebSocketTest, testWebSocketLarge);
	CppUnit_addTest(pSuite, WebSocketTest, testSocketStreamWritesBufferSizedFrames);
	CppUnit_addTest(pSuite, WebSocketTest, testSendFile);
	CppUnit_addTest(pSuite, WebSocketTest, testSendFileNB);
	CppUnit_addTest(pSuite, WebSocketTest, testWebSocketLargeInOneFrame);
	CppUnit_addTest(pSuite, WebSocketTest, testWebSocketNB);
	CppUnit_addTest(pSuite, WebSocketTest, testBlockingThenNonBlockingReceive);
	CppUnit_addTest(pSuite, WebSocketTest, testNonBlockingReceiveRetryWithLargerBuffer);
	CppUnit_addTest(pSuite, WebSocketTest, testNonBlockingThenBlockingReceive);
	CppUnit_addTest(pSuite, WebSocketTest, testNonBlockingThenBlockingReceiveCutShort);
	CppUnit_addTest(pSuite, WebSocketTest, testBlockingReceiveBufferedShortFrames);
	CppUnit_addTest(pSuite, WebSocketTest, testPayloadTooBigRejectedBeforeMask);
	CppUnit_addTest(pSuite, WebSocketTest, testPeerCloseAfterPartialHeader);
	CppUnit_addTest(pSuite, WebSocketTest, testPeerCloseAfterPartialHeaderNB);
	CppUnit_addTest(pSuite, WebSocketTest, testMalformedFrameUnmaskedClient);
	CppUnit_addTest(pSuite, WebSocketTest, testMalformedFrameRSV1Default);
	CppUnit_addTest(pSuite, WebSocketTest, testMalformedFrameRSV2Default);
	CppUnit_addTest(pSuite, WebSocketTest, testMalformedFrameRSV3Default);
	CppUnit_addTest(pSuite, WebSocketTest, testAllowedRSV1Accepted);
	CppUnit_addTest(pSuite, WebSocketTest, testMalformedFrameAllowedRSV1RejectRSV2);
	CppUnit_addTest(pSuite, WebSocketTest, testMalformedFrameReservedOpcode03);
	CppUnit_addTest(pSuite, WebSocketTest, testMalformedFrameReservedControlOpcode0B);
	CppUnit_addTest(pSuite, WebSocketTest, testMalformedFrameFragmentedControlPing);
	CppUnit_addTest(pSuite, WebSocketTest, testControlPing125Accepted);
	CppUnit_addTest(pSuite, WebSocketTest, testControlPongEmptyAccepted);
	CppUnit_addTest(pSuite, WebSocketTest, testTextWithoutFINAccepted);
	CppUnit_addTest(pSuite, WebSocketTest, testContinuationFrameAccepted);
	CppUnit_addTest(pSuite, WebSocketTest, testMalformedFrameControlPing126Rejected);
	CppUnit_addTest(pSuite, WebSocketTest, testMalformedFrameControlPing127Rejected);
	CppUnit_addTest(pSuite, WebSocketTest, testMalformedFrameClientRejectsMaskedServerFrame);
	CppUnit_addTest(pSuite, WebSocketTest, testMaskingKeyDiffersPerConnection);
	CppUnit_addTest(pSuite, WebSocketTest, testOrigin);
	CppUnit_addTest(pSuite, WebSocketTest, testAllowedOrigins);

	return pSuite;
}
