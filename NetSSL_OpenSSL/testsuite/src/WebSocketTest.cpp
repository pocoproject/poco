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
#include "Poco/Net/WebSocket.h"
#include "Poco/Net/SocketStream.h"
#include "Poco/Net/HTTPSClientSession.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/SecureServerSocket.h"
#include "Poco/Net/NetException.h"
#include "Poco/Buffer.h"
#include "Poco/FileStream.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Thread.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include <string>


using Poco::Net::HTTPSClientSession;
using Poco::Net::HTTPRequest;
using Poco::Net::HTTPResponse;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;
using Poco::Net::SocketStream;
using Poco::Net::WebSocket;
using Poco::Net::WebSocketException;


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
					n = ws.receiveFrame(buffer.begin(), static_cast<int>(_bufSize), flags);
					if (n == 0)
						break;
					Poco::Thread::current()->sleep(static_cast<long>(getHandleDelay().totalMilliseconds()));
					ws.sendFrame(buffer.begin(), n, flags);
				}
				while ((flags & WebSocket::FRAME_OP_BITMASK) != WebSocket::FRAME_OP_CLOSE);
			}
			catch (const WebSocketException& exc)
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
				case WebSocket::WS_ERR_ORIGIN_NOT_ALLOWED:
					response.setStatusAndReason(HTTPResponse::HTTP_FORBIDDEN);
					response.setContentLength(0);
					response.send();
					break;
				}
			}
		}

		static void setHandleDelay(Poco::Timespan newDelay)
		{
			Poco::FastMutex::ScopedLock mutex(_handleDelayMutex);
			_handleDelay = newDelay;
		}

		static Poco::Timespan getHandleDelay()
		{
			Poco::FastMutex::ScopedLock mutex(_handleDelayMutex);
			return _handleDelay;
		}

	private:
		std::size_t _bufSize;
		static Poco::FastMutex _handleDelayMutex;
		static Poco::Timespan _handleDelay;
	};


	Poco::FastMutex WebSocketRequestHandler::_handleDelayMutex;
	Poco::Timespan WebSocketRequestHandler::_handleDelay;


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
}


WebSocketTest::WebSocketTest(const std::string& name): CppUnit::TestCase(name)
{
}


WebSocketTest::~WebSocketTest() = default;


void WebSocketTest::testWebSocketTimeout()
{
	Poco::Net::SecureServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory, ss, new Poco::Net::HTTPServerParams);
	server.start();

	Poco::Thread::sleep(200);

	HTTPSClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws");
	HTTPResponse response;
	WebSocket ws(cs, request, response);
	ws.setSendTimeout( Poco::Timespan(2, 0));
	ws.setReceiveTimeout( Poco::Timespan(2, 0));

	Poco::Timestamp sendStart;
	char buffer[1024] = {};
	int flags;
	try
	{
		// Server will take long to process and cause WS timeout
		WebSocketRequestHandler::setHandleDelay(Poco::Timespan(3, 0));

		std::string payload("x");
		ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
		ws.receiveFrame(buffer, sizeof(buffer), flags);

		failmsg("Data exchange shall time out.");
	}
	catch (const Poco::TimeoutException&)
	{
		assertTrue(sendStart.elapsed() < Poco::Timespan(4, 0).totalMicroseconds());
	}

	ws.shutdown();
	ws.receiveFrame(buffer, sizeof(buffer), flags);
	server.stop();
	
	WebSocketRequestHandler::setHandleDelay(Poco::Timespan(0));
}


void WebSocketTest::testWebSocket()
{
	Poco::Net::SecureServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory, ss, new Poco::Net::HTTPServerParams);
	server.start();

	Poco::Thread::sleep(200);

	HTTPSClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws");
	HTTPResponse response;
	WebSocket ws(cs, request, response);

	std::string payload("x");
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	char buffer[1024] = {};
	int flags;
	int n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer, 0, n) == 0);
	assertTrue (flags == WebSocket::FRAME_TEXT);

	for (int i = 2; i < 20; i++)
	{
		payload.assign(i, 'x');
		ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
		n = ws.receiveFrame(buffer, sizeof(buffer), flags);
		assertTrue (n == payload.size());
		assertTrue (payload.compare(0, payload.size(), buffer, 0, n) == 0);
		assertTrue (flags == WebSocket::FRAME_TEXT);
	}

	for (int i = 125; i < 129; i++)
	{
		payload.assign(i, 'x');
		ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
		n = ws.receiveFrame(buffer, sizeof(buffer), flags);
		assertTrue (n == payload.size());
		assertTrue (payload.compare(0, payload.size(), buffer, 0, n) == 0);
		assertTrue (flags == WebSocket::FRAME_TEXT);
	}

	payload = "Hello, world!";
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer, 0, n) == 0);
	assertTrue (flags == WebSocket::FRAME_TEXT);

	payload = "Hello, universe!";
	ws.sendFrame(payload.data(), static_cast<int>(payload.size()), WebSocket::FRAME_BINARY);
	n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer, 0, n) == 0);
	assertTrue (flags == WebSocket::FRAME_BINARY);

	ws.shutdown();
	n = ws.receiveFrame(buffer, sizeof(buffer), flags);
	assertTrue (n == 2);
	assertTrue ((flags & WebSocket::FRAME_OP_BITMASK) == WebSocket::FRAME_OP_CLOSE);

	ws.close();
	server.stop();
}


void WebSocketTest::testWebSocketLarge()
{
	const int msgSize = 64000;

	Poco::Net::SecureServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory(msgSize), ss, new Poco::Net::HTTPServerParams);
	server.start();

	Poco::Thread::sleep(200);

	HTTPSClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws");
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
	assertTrue (payload.compare(0, payload.size(), buffer, 0, n) == 0);

	ws.shutdown();
	ws.close();
	server.stop();
}


void WebSocketTest::testWebSocketNB()
{
	Poco::Net::SecureServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory(256*1024), ss, new Poco::Net::HTTPServerParams);
	server.start();
	
	Poco::Thread::sleep(200);
	
	HTTPSClientSession cs("127.0.0.1", ss.address().port());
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
	if (ws.poll(1000000, Poco::Net::Socket::SELECT_READ))
	{
		n = ws.receiveFrame(buffer, sizeof(buffer), flags);
		while (n < 0)
		{
			n = ws.receiveFrame(buffer, sizeof(buffer), flags);
		}
	}
	assertTrue (n == payload.size());
	assertTrue (payload.compare(0, payload.size(), buffer, n) == 0);
	assertTrue (flags == WebSocket::FRAME_TEXT);

	ws.setSendBufferSize(256*1024);
	ws.setReceiveBufferSize(256*1024);

	payload.assign(256000, 'z');
	n = ws.sendFrame(payload.data(), static_cast<int>(payload.size()));
	assertTrue (n > 0);
	if (ws.poll(1000000, Poco::Net::Socket::SELECT_READ))
	{
		n = ws.receiveFrame(buffer, sizeof(buffer), flags);
		while (n < 0)
		{
			n = ws.receiveFrame(buffer, sizeof(buffer), flags);
		}
	}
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


void WebSocketTest::testSendFileNB()
{
	constexpr int BUFFER_SIZE = 64*1024;
	Poco::Net::SecureServerSocket ss(0);
	ss.setSendBufferSize(BUFFER_SIZE);
	ss.setReceiveBufferSize(BUFFER_SIZE);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory(BUFFER_SIZE), ss, new Poco::Net::HTTPServerParams);
	server.start();

	HTTPSClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	WebSocket ws(cs, request, response);
	ws.setSendBufferSize(BUFFER_SIZE);
	ws.setReceiveBufferSize(BUFFER_SIZE);
	ws.setBlocking(false);

	std::string content;
	for (int i = 0; i < 500000; ++i) content += std::to_string(i) + '\n';
	Poco::TemporaryFile file;
	Poco::FileOutputStream ostr(file.path());
	ostr << content;
	ostr.close();
	Poco::FileInputStream istr(file.path());

	// The server returns every message. The client does not read them, so the connection is full in the middle of a frame.
	std::streamoff offset = 0;
	std::streamsize n = 0;
	while ((n = ws.sendFile(istr, offset)) > 0) offset += n;
	assertTrue (n == -1);

	Poco::Buffer<char> echo(0);
	const Poco::Timestamp start;
	while (echo.size() < content.size() && !start.isElapsed(20*Poco::Timespan::SECONDS))
	{
		n = ws.sendFile(istr, offset);
		if (n > 0) offset += n;
		int flags = 0;
		if (ws.receiveFrame(echo, flags) < 0) ws.poll(Poco::Timespan(0, 1000), Poco::Net::Socket::SELECT_READ);
		else assertTrue (flags == WebSocket::FRAME_BINARY);
	}
	assertTrue (offset == static_cast<std::streamoff>(content.size()));
	assertTrue (std::string(echo.begin(), echo.size()) == content);

	ws.close();
	server.stop();
}


void WebSocketTest::testOrigin()
{
	Poco::Net::SecureServerSocket ss(0);
	Poco::Net::HTTPServer server(new WebSocketRequestHandlerFactory, ss, new Poco::Net::HTTPServerParams);
	server.start();

	{
		HTTPSClientSession cs("127.0.0.1", ss.address().port());
		HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
		HTTPResponse response;
		request.set("Host", "www.example.com");
		request.set("Origin", "https://www.example.com");
		WebSocket ws(cs, request, response);
		assertTrue (response.getStatus() == HTTPResponse::HTTP_SWITCHING_PROTOCOLS);
	}

	// a page that came in the clear can be anyone's
	HTTPSClientSession cs("127.0.0.1", ss.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/ws", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	request.set("Host", "www.example.com:443");
	request.set("Origin", "http://www.example.com:443");
	try
	{
		WebSocket ws(cs, request, response);
		failmsg("The page did not come over https - must throw");
	}
	catch (const WebSocketException&)
	{
	}
	assertTrue (response.getStatus() == HTTPResponse::HTTP_FORBIDDEN);

	server.stop();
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
	CppUnit_addTest(pSuite, WebSocketTest, testWebSocketTimeout);
	CppUnit_addTest(pSuite, WebSocketTest, testWebSocketLarge);
	CppUnit_addTest(pSuite, WebSocketTest, testWebSocketNB);
	CppUnit_addTest(pSuite, WebSocketTest, testSendFileNB);
	CppUnit_addTest(pSuite, WebSocketTest, testOrigin);

	return pSuite;
}
