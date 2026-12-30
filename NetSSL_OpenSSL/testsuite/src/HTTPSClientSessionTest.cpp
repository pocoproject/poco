//
// HTTPSClientSessionTest.cpp
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "HTTPSClientSessionTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/HTTPSClientSession.h"
#include "Poco/Net/HTTPClientSessionPool.h"
#include "Poco/Net/HTTPBufferAllocator.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPSessionFactory.h"
#include "Poco/Net/HTTPSSessionInstantiator.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/ProxyConfig.h"
#include "Poco/Net/SecureStreamSocket.h"
#include "Poco/Net/SecureServerSocket.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/Session.h"
#include "Poco/Net/SSLManager.h"
#include "Poco/Net/SSLException.h"
#include "Poco/Net/AcceptCertificateHandler.h"
#include "Poco/Net/PrivateKeyPassphraseHandler.h"
#include "Poco/Util/Application.h"
#include "Poco/Util/AbstractConfiguration.h"
#include "Poco/StreamCopier.h"
#include "Poco/Exception.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include "Poco/Event.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/URI.h"
#include "DialogServer.h"
#include "HTTPSTestServer.h"
#include <atomic>
#include <iostream>
#include <sstream>


using namespace Poco::Net;
using Poco::Util::Application;
using Poco::StreamCopier;
using Poco::Thread;


class TestRequestHandler: public HTTPRequestHandler
	/// Return a HTML document with the current date and time.
{
public:
	TestRequestHandler() = default;

	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
	{
		response.setChunkedTransferEncoding(true);
		response.setContentType(request.getContentType());
		std::ostream& ostr = response.send();
		Poco::StreamCopier::copyStream(request.stream(), ostr);
	}

};


class TestRequestHandlerFactory: public HTTPRequestHandlerFactory
{
public:
	TestRequestHandlerFactory() = default;

	HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request) override
	{
		return new TestRequestHandler();
	}
};


class KeepAliveRequestHandler: public HTTPRequestHandler
	/// Answers HEAD /keepAlive, GET /small, GET /large and HEAD /large;
	/// the last one closes the connection.
{
public:
	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response) override
	{
		const bool head = request.getMethod() == HTTPRequest::HTTP_HEAD;
		if (head && request.getURI() == "/keepAlive")
		{
			response.setContentType("text/plain");
			response.setContentLength(static_cast<std::streamsize>(HTTPSTestServer::SMALL_BODY.size()));
			response.send();
		}
		else if (!head && request.getURI() == "/small")
		{
			response.sendBuffer(HTTPSTestServer::SMALL_BODY.data(), HTTPSTestServer::SMALL_BODY.size());
		}
		else if (!head && request.getURI() == "/large")
		{
			response.setChunkedTransferEncoding(true);
			response.send() << HTTPSTestServer::LARGE_BODY;
		}
		else if (head && request.getURI() == "/large")
		{
			response.setContentType("text/plain");
			response.setContentLength(static_cast<std::streamsize>(HTTPSTestServer::LARGE_BODY.size()));
			response.setKeepAlive(false);
			response.send();
		}
	}
};


class KeepAliveRequestHandlerFactory: public HTTPRequestHandlerFactory
{
public:
	HTTPRequestHandler* createRequestHandler(const HTTPServerRequest&) override
	{
		return new KeepAliveRequestHandler;
	}
};


class TLSConnectProxy: public Poco::Runnable
	/// A proxy that serves one TLS connection. It answers the CONNECT
	/// request with 200, then relays the decrypted bytes to the given
	/// port on this host and the bytes from there back.
{
public:
	enum class Tunnel
	{
		TUNNEL_RELAY,
			/// The proxy relays the bytes in both directions.
		TUNNEL_CLOSE,
			/// The proxy closes the connection after its answer,
			/// without a close_notify alert.
		TUNNEL_STALL,
			/// The proxy keeps the connection open and relays nothing.
		TUNNEL_CORRUPT,
			/// As TUNNEL_RELAY, but after arm() it flips one bit in the
			/// next bytes from the target.
		TUNNEL_CUT
			/// As TUNNEL_RELAY, but after arm() it relays the next bytes
			/// from the target and then closes the TLS connection with a
			/// close_notify alert.
	};

	using enum Tunnel;

	explicit TLSConnectProxy(Poco::UInt16 targetPort, Tunnel tunnel = TUNNEL_RELAY):
		_socket(SocketAddress("127.0.0.1", 0)),
		_targetPort(targetPort),
		_tunnel(tunnel),
		_thread("TLSConnectProxy"),
		_stop(false),
		_armed(false)
	{
		_thread.start(*this);
	}

	~TLSConnectProxy() override
	{
		_stop = true;
		_thread.join();
	}

	Poco::UInt16 port() const
	{
		return _socket.address().port();
	}

	const std::string& connectRequest() const
		/// Returns the request the proxy received. Valid once the
		/// client has an answer from the target.
	{
		return _connectRequest;
	}

	void arm()
		/// Starts the action of TUNNEL_CORRUPT or TUNNEL_CUT.
	{
		_armed = true;
	}

	bool waitForTunnelData(long milliseconds)
		/// Waits until data from the client arrives through the
		/// tunnel of TUNNEL_STALL.
	{
		return _tunnelData.tryWait(milliseconds);
	}

	void run() override
	{
		const Poco::Timespan span(50000);
		try
		{
			while (!_socket.poll(span, Socket::SELECT_READ))
			{
				if (_stop) return;
			}
			StreamSocket connection = _socket.acceptConnection();
			connection.setReceiveTimeout(Poco::Timespan(5, 0));
			SecureStreamSocket client = SecureStreamSocket::attach(connection, SSLManager::instance().defaultServerContext());
			char buffer[4096];
			while (_connectRequest.find("\r\n\r\n") == std::string::npos)
			{
				int n = client.receiveBytes(buffer, sizeof(buffer));
				if (n <= 0) return;
				_connectRequest.append(buffer, n);
			}
			StreamSocket target(SocketAddress("127.0.0.1", _targetPort));
			const std::string established("HTTP/1.1 200 Connection established\r\n\r\n");
			client.sendBytes(established.data(), static_cast<int>(established.size()));
			if (_tunnel == TUNNEL_CLOSE)
			{
				// Only the sending direction is shut down: data that arrives
				// after the receiving direction is shut down resets the
				// connection on Linux and Windows.
				connection.shutdownSend();
				// The descriptor stays open: closing it could reset the
				// connection, and the client would see that instead.
				while (!_stop) Thread::sleep(static_cast<long>(span.totalMilliseconds()));
				return;
			}
			if (_tunnel == TUNNEL_STALL)
			{
				// Nothing is read: the connection would end with a close_notify
				// alert of the client.
				while (!_stop && !client.poll(span, Socket::SELECT_READ))
				{
				}
				_tunnelData.set();
				while (!_stop) Thread::sleep(static_cast<long>(span.totalMilliseconds()));
				return;
			}
			while (!_stop)
			{
				// decrypted data is not seen by poll()
				if (client.available() > 0 || client.poll(span, Socket::SELECT_READ))
				{
					int n = client.receiveBytes(buffer, sizeof(buffer));
					if (n <= 0) return;
					target.sendBytes(buffer, n);
				}
				if (target.poll(span, Socket::SELECT_READ))
				{
					int n = target.receiveBytes(buffer, sizeof(buffer));
					if (n <= 0) return;
					// The flag is read before the bytes are relayed: the client
					// may answer them with arm().
					const bool armed = _armed.exchange(false);
					if (armed && _tunnel == TUNNEL_CORRUPT) buffer[n - 1] ^= 1;
					client.sendBytes(buffer, n);
					if (armed && _tunnel == TUNNEL_CUT)
					{
						// the descriptor stays open, as with TUNNEL_CLOSE
						client.shutdown();
						while (!_stop) Thread::sleep(static_cast<long>(span.totalMilliseconds()));
						return;
					}
				}
			}
		}
		catch (Poco::Exception& exc)
		{
			std::cerr << "TLSConnectProxy: " << exc.displayText() << std::endl;
		}
	}

private:
	ServerSocket _socket;
	Poco::UInt16 _targetPort;
	Tunnel _tunnel;
	Poco::Thread _thread;
	std::atomic<bool> _stop;
	std::atomic<bool> _armed;
	Poco::Event _tunnelData;
	std::string _connectRequest;
};


namespace
{
	class HeldBackHTTPSServer: public Poco::Runnable
		/// An HTTPS server for one connection. It reads the request,
		/// sends the header of its response after sendHeader() and the
		/// body after sendBody(), and closes the connection when it is
		/// destroyed, so that its close_notify alert does not follow the
		/// body at once.
	{
	public:
		HeldBackHTTPSServer(const std::string& header, const std::string& body):
			_socket(SocketAddress("127.0.0.1", 0)),
			_header(header),
			_body(body),
			_thread("HeldBackHTTPSServer"),
			_stop(false)
		{
			_thread.start(*this);
		}

		~HeldBackHTTPSServer() override
		{
			_stop = true;
			_headerReleased.set();
			_bodyReleased.set();
			_stopped.set();
			_thread.join();
		}

		Poco::UInt16 port() const
		{
			return _socket.address().port();
		}

		void sendHeader()
		{
			_headerReleased.set();
		}

		void sendBody()
		{
			_bodyReleased.set();
		}

		void run() override
		{
			const Poco::Timespan span(50000);
			const Poco::Timespan releaseTimeout(5, 0);
			try
			{
				while (!_socket.poll(span, Socket::SELECT_READ))
				{
					if (_stop) return;
				}
				StreamSocket connection = _socket.acceptConnection();
				connection.setReceiveTimeout(Poco::Timespan(5, 0));
				SecureStreamSocket client = SecureStreamSocket::attach(connection, SSLManager::instance().defaultServerContext());
				std::string request;
				char buffer[1024];
				while (request.find("\r\n\r\n") == std::string::npos)
				{
					int n = client.receiveBytes(buffer, sizeof(buffer));
					if (n <= 0) return;
					request.append(buffer, n);
				}
				const long releaseWait = static_cast<long>(releaseTimeout.totalMilliseconds());
				if (!_headerReleased.tryWait(releaseWait) || _stop) return;
				client.sendBytes(_header.data(), static_cast<int>(_header.size()));
				if (!_bodyReleased.tryWait(releaseWait) || _stop) return;
				client.sendBytes(_body.data(), static_cast<int>(_body.size()));
				_stopped.tryWait(releaseWait);
			}
			catch (Poco::Exception& exc)
			{
				std::cerr << "HeldBackHTTPSServer: " << exc.displayText() << std::endl;
			}
		}

	private:
		ServerSocket _socket;
		std::string _header;
		std::string _body;
		Poco::Thread _thread;
		std::atomic<bool> _stop;
		Poco::Event _headerReleased;
		Poco::Event _bodyReleased;
		Poco::Event _stopped;
	};

	class LoopbackHTTPSClientSession: public HTTPSClientSession
		/// Connects to 127.0.0.1 on the port of the given address, so that
		/// a host name that is not a loopback name reaches a local server.
	{
	public:
		LoopbackHTTPSClientSession(const std::string& host, Poco::UInt16 port, Context::Ptr pContext):
			HTTPSClientSession(host, port, pContext)
		{
		}

		LoopbackHTTPSClientSession(const std::string& host, Poco::UInt16 port, Context::Ptr pContext, Session::Ptr pSession):
			HTTPSClientSession(host, port, pContext, pSession)
		{
		}

		LoopbackHTTPSClientSession(const SecureStreamSocket& socket, const std::string& host, Poco::UInt16 port):
			HTTPSClientSession(socket, host, port)
		{
		}

	protected:
		void connect(const SocketAddress& address) override
		{
			HTTPSClientSession::connect(SocketAddress("127.0.0.1", address.port()));
		}
	};

	Context::Ptr createSessionCachingServerContext()
		/// Returns a server context that resumes sessions from its
		/// session cache only, without session tickets.
	{
		Context::Ptr pContext = new Context(
			Context::TLS_SERVER_USE,
			Application::instance().config().getString("openSSL.server.privateKeyFile"),
			Application::instance().config().getString("openSSL.server.privateKeyFile"),
			Application::instance().config().getString("openSSL.server.caConfig"),
			Context::VERIFY_NONE);
		pContext->enableSessionCache(true, "TestSuite");
		pContext->disableStatelessSessionResumption();
		return pContext;
	}
}


HTTPSClientSessionTest::HTTPSClientSessionTest(const std::string& name): CppUnit::TestCase(name)
{
}


HTTPSClientSessionTest::~HTTPSClientSessionTest() = default;


void HTTPSClientSessionTest::testFromSocket()
{
	HTTPSTestServer srv;
	SecureStreamSocket sss("localhost");
	HTTPSClientSession s(sss, "127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/small");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPSTestServer::SMALL_BODY.length());
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPSTestServer::SMALL_BODY);
}


void HTTPSClientSessionTest::testGetSmall()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/small");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPSTestServer::SMALL_BODY.length());
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPSTestServer::SMALL_BODY);
}


void HTTPSClientSessionTest::testSourceAddress()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	s.setSourceAddress(SocketAddress("127.0.0.1", 0));
	// without keep-alive the second request binds and connects again
	for (int i = 0; i < 2; ++i)
	{
		HTTPRequest request(HTTPRequest::HTTP_GET, "/small");
		s.sendRequest(request);
		HTTPResponse response;
		std::istream& rs = s.receiveResponse(response);
		assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
		std::ostringstream ostr;
		StreamCopier::copyStream(rs, ostr);
		assertTrue (ostr.str() == HTTPSTestServer::SMALL_BODY);
	}
}


void HTTPSClientSessionTest::testGetLarge()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/large");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPSTestServer::LARGE_BODY.length());
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPSTestServer::LARGE_BODY);
}


void HTTPSClientSessionTest::testHead()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_HEAD, "/large");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPSTestServer::LARGE_BODY.length());
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	assertTrue (StreamCopier::copyStream(rs, ostr) == 0);
}


void HTTPSClientSessionTest::testPostSmallIdentity()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_POST, "/echo");
	std::string body("this is a random request body\r\n0\r\n");
	request.setContentLength(static_cast<int>(body.length()));
	s.sendRequest(request) << body;
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == body.length());
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == body);
}


void HTTPSClientSessionTest::testPostLargeIdentity()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_POST, "/echo");
	std::string body(8000, 'x');
	body.append("\r\n0\r\n");
	request.setContentLength(static_cast<int>(body.length()));
	s.sendRequest(request) << body;
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == body.length());
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == body);
}


void HTTPSClientSessionTest::testPostSmallChunked()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_POST, "/echo");
	std::string body("this is a random request body");
	request.setChunkedTransferEncoding(true);
	s.sendRequest(request) << body;
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getChunkedTransferEncoding());
	assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == body);
}


void HTTPSClientSessionTest::testPostLargeChunked()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_POST, "/echo");
	std::string body(16000, 'x');
	request.setChunkedTransferEncoding(true);
	s.sendRequest(request) << body;
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getChunkedTransferEncoding());
	assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == body);
}


void HTTPSClientSessionTest::testPostLargeChunkedKeepAlive()
{
	SecureServerSocket svs(32322);
	HTTPServer srv(new TestRequestHandlerFactory(), svs, new HTTPServerParams());
	srv.start();
	try
	{
		HTTPSClientSession s("127.0.0.1", srv.port());
		s.setKeepAlive(true);
		for (int i = 0; i < 10; ++i)
		{
			HTTPRequest request(HTTPRequest::HTTP_POST, "/keepAlive", HTTPMessage::HTTP_1_1);
			std::string body(16000, 'x');
			request.setChunkedTransferEncoding(true);
			s.sendRequest(request) << body;
			HTTPResponse response;
			std::istream& rs = s.receiveResponse(response);
			assertTrue (response.getChunkedTransferEncoding());
			assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
			std::ostringstream ostr;
			StreamCopier::copyStream(rs, ostr);
			assertTrue (ostr.str() == body);
		}
		srv.stop();
	}
	catch (...)
	{
		srv.stop();
		throw;
	}
}


void HTTPSClientSessionTest::testKeepAlive()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	HTTPServer srv(new KeepAliveRequestHandlerFactory, svs, new HTTPServerParams);
	srv.start();
	try
	{
		HTTPSClientSession s("127.0.0.1", srv.port());
		s.setKeepAlive(true);
		HTTPRequest request(HTTPRequest::HTTP_HEAD, "/keepAlive", HTTPMessage::HTTP_1_1);
		s.sendRequest(request);
		HTTPResponse response;
		std::istream& rs1 = s.receiveResponse(response);
		assertTrue (response.getContentLength() == HTTPSTestServer::SMALL_BODY.length());
		assertTrue (response.getContentType() == "text/plain");
		assertTrue (response.getKeepAlive());
		std::ostringstream ostr1;
		assertTrue (StreamCopier::copyStream(rs1, ostr1) == 0);

		request.setMethod(HTTPRequest::HTTP_GET);
		request.setURI("/small");
		s.sendRequest(request);
		std::istream& rs2 = s.receiveResponse(response);
		assertTrue (response.getContentLength() == HTTPSTestServer::SMALL_BODY.length());
		assertTrue (response.getKeepAlive());
		std::ostringstream ostr2;
		StreamCopier::copyStream(rs2, ostr2);
		assertTrue (ostr2.str() == HTTPSTestServer::SMALL_BODY);

		request.setMethod(HTTPRequest::HTTP_GET);
		request.setURI("/large");
		s.sendRequest(request);
		std::istream& rs3 = s.receiveResponse(response);
		assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
		assertTrue (response.getChunkedTransferEncoding());
		assertTrue (response.getKeepAlive());
		std::ostringstream ostr3;
		StreamCopier::copyStream(rs3, ostr3);
		assertTrue (ostr3.str() == HTTPSTestServer::LARGE_BODY);

		request.setMethod(HTTPRequest::HTTP_HEAD);
		request.setURI("/large");
		s.sendRequest(request);
		std::istream& rs4 = s.receiveResponse(response);
		assertTrue (response.getContentLength() == HTTPSTestServer::LARGE_BODY.length());
		assertTrue (response.getContentType() == "text/plain");
		assertTrue (!response.getKeepAlive());
		std::ostringstream ostr4;
		assertTrue (StreamCopier::copyStream(rs4, ostr4) == 0);
		assertTrue (srv.totalConnections() == 1);
		srv.stop();
	}
	catch (...)
	{
		srv.stop();
		throw;
	}
}


void HTTPSClientSessionTest::testAbortDropsRequest()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	HTTPServer srv(new KeepAliveRequestHandlerFactory, svs, new HTTPServerParams);
	srv.start();
	try
	{
		HTTPSClientSession s("127.0.0.1", srv.port());
		s.setKeepAlive(true);
		HTTPRequest request(HTTPRequest::HTTP_GET, "/small", HTTPMessage::HTTP_1_1);
		s.sendRequest(request);
		s.abort();

		// The second round follows an abort() after an answered request.
		request.setURI("/large");
		for (int i = 0; i < 2; ++i)
		{
			s.sendRequest(request);
			HTTPResponse response;
			std::string body;
			StreamCopier::copyToString(s.receiveResponse(response), body);
			assertTrue (body == HTTPSTestServer::LARGE_BODY);
			s.abort();
		}
		assertTrue (srv.totalConnections() == 3);
		srv.stop();
	}
	catch (...)
	{
		srv.stop();
		throw;
	}
}


void HTTPSClientSessionTest::testMultipleSSLInit()
{

	auto initSSL = []()
	{
		initializeSSL();
		Poco::SharedPtr<InvalidCertificateHandler> ptrCert = new AcceptCertificateHandler(false);
		Context::Ptr context(new Context(Context::TLS_CLIENT_USE, "", "", "",
				Context::VerificationMode::VERIFY_STRICT, 9, false, "ALL:!ADH:!LOW:!EXP:!MD5:@STRENGTH"
			)
		);
		SSLManager::instance().initializeClient(nullptr, ptrCert, context);
	};

	auto deinitSSL = []()
	{
		uninitializeSSL();
	};

	try
	{
		initSSL();
		deinitSSL();

		initSSL();

		HTTPSClientSession session("secure.appinf.com");
		HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
		session.sendRequest(request);
		deinitSSL();
	}
	catch(...)
	{
		failmsg("Double SSL init failed");
	}
}


void HTTPSClientSessionTest::testInterop()
{
	HTTPSClientSession s("secure.appinf.com");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/public/poco/NetSSL.txt");
	s.sendRequest(request);
	X509Certificate cert = s.serverCertificate();
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	std::string str(ostr.str());
	assertTrue (str == "This is a test file for NetSSL.\n");
	assertTrue (cert.commonName().find(".appinf.com") != std::string::npos);
}


void HTTPSClientSessionTest::testProxy()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("secure.appinf.com");
	s.setProxy(
		Application::instance().config().getString("testsuite.proxy.host"),
		Application::instance().config().getInt("testsuite.proxy.port")
	);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/public/poco/NetSSL.txt");
	s.sendRequest(request);
	X509Certificate cert = s.serverCertificate();
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	std::string str(ostr.str());
	assertTrue (str == "This is a test file for NetSSL.\n");
	assertTrue (cert.commonName().find(".appinf.com") != std::string::npos);
}


void HTTPSClientSessionTest::testCachedSession()
{
	// ensure OpenSSL machinery is fully setup
	Context::Ptr pDefaultServerContext = SSLManager::instance().defaultServerContext();
	Context::Ptr pDefaultClientContext = SSLManager::instance().defaultClientContext();

	Context::Ptr pServerContext = new Context(
		Context::TLS_SERVER_USE,
		Application::instance().config().getString("openSSL.server.privateKeyFile"),
		Application::instance().config().getString("openSSL.server.privateKeyFile"),
		Application::instance().config().getString("openSSL.server.caConfig"),
		Context::VERIFY_NONE,
		9,
		true,
		"ALL:!ADH:!LOW:!EXP:!MD5:@STRENGTH");
	pServerContext->enableSessionCache(true, "TestSuite");
	pServerContext->setSessionTimeout(10);
	pServerContext->setSessionCacheSize(1000);
	pServerContext->disableStatelessSessionResumption();

	HTTPSTestServer srv(pServerContext);

	Context::Ptr pClientContext = new Context(
		Context::TLS_CLIENT_USE,
		Application::instance().config().getString("openSSL.client.privateKeyFile"),
		Application::instance().config().getString("openSSL.client.privateKeyFile"),
		Application::instance().config().getString("openSSL.client.caConfig"),
		Context::VERIFY_RELAXED,
		9,
		true,
		"ALL:!ADH:!LOW:!EXP:!MD5:@STRENGTH");
	pClientContext->enableSessionCache(true);

	HTTPSClientSession s1("127.0.0.1", srv.port(), pClientContext);
	HTTPRequest request1(HTTPRequest::HTTP_GET, "/small");
	s1.sendRequest(request1);
	Session::Ptr pSession1 = s1.sslSession();
	HTTPResponse response1;
	std::istream& rs1 = s1.receiveResponse(response1);
	assertTrue (response1.getContentLength() == HTTPSTestServer::SMALL_BODY.length());
	assertTrue (response1.getContentType() == "text/plain");
	std::ostringstream ostr1;
	StreamCopier::copyStream(rs1, ostr1);
	assertTrue (ostr1.str() == HTTPSTestServer::SMALL_BODY);

	HTTPSClientSession s2("127.0.0.1", srv.port(), pClientContext, pSession1);
	HTTPRequest request2(HTTPRequest::HTTP_GET, "/small");
	s2.sendRequest(request2);
	HTTPResponse response2;
	std::istream& rs2 = s2.receiveResponse(response2);
	assertTrue (response2.getContentLength() == HTTPSTestServer::SMALL_BODY.length());
	assertTrue (response2.getContentType() == "text/plain");
	std::ostringstream ostr2;
	StreamCopier::copyStream(rs2, ostr2);
	assertTrue (ostr2.str() == HTTPSTestServer::SMALL_BODY);

	HTTPRequest request3(HTTPRequest::HTTP_GET, "/small");
	s2.sendRequest(request3);
	HTTPResponse response3;
	std::istream& rs3 = s2.receiveResponse(response3);
	assertTrue (response3.getContentLength() == HTTPSTestServer::SMALL_BODY.length());
	assertTrue (response3.getContentType() == "text/plain");
	std::ostringstream ostr3;
	StreamCopier::copyStream(rs3, ostr3);
	assertTrue (ostr3.str() == HTTPSTestServer::SMALL_BODY);

	Thread::sleep(15000); // wait for session to expire
	pServerContext->flushSessionCache();

	HTTPRequest request4(HTTPRequest::HTTP_GET, "/small");
	s2.sendRequest(request4);
	HTTPResponse response4;
	std::istream& rs4 = s2.receiveResponse(response4);
	assertTrue (response4.getContentLength() == HTTPSTestServer::SMALL_BODY.length());
	assertTrue (response4.getContentType() == "text/plain");
	std::ostringstream ostr4;
	StreamCopier::copyStream(rs4, ostr4);
	assertTrue (ostr4.str() == HTTPSTestServer::SMALL_BODY);
}


void HTTPSClientSessionTest::testUnknownContentLength()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/nolength");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPSTestServer::SMALL_BODY);
}


void HTTPSClientSessionTest::testServerAbort()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/nolength/connection/abort");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPSTestServer::SMALL_BODY);
	assertTrue (dynamic_cast<const Poco::Net::SSLConnectionUnexpectedlyClosedException*>(
			 s.networkException()) != nullptr );
}


void HTTPSClientSessionTest::testServerAbortContentLength()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	s.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/shortlength/connection/abort");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() > static_cast<std::streamsize>(HTTPSTestServer::SMALL_BODY.size()));
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPSTestServer::SMALL_BODY);
	assertTrue (rs.eof());
	assertTrue (!rs.bad());
	assertTrue (dynamic_cast<const SSLConnectionUnexpectedlyClosedException*>(s.networkException()) != nullptr);
}


void HTTPSClientSessionTest::testServerAbortChunked()
{
	HTTPSTestServer srv;
	HTTPSClientSession s("127.0.0.1", srv.port());
	s.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/shortchunk/connection/abort");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getChunkedTransferEncoding());
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPSTestServer::SMALL_BODY);
	assertTrue (rs.eof());
	assertTrue (!rs.bad());
	assertTrue (dynamic_cast<const SSLConnectionUnexpectedlyClosedException*>(s.networkException()) != nullptr);
}


void HTTPSClientSessionTest::testServerAbortChunkedFraming()
{
	for (const char* path: {"/cutchunkline/connection/abort", "/cutlastchunk/connection/abort"})
	{
		HTTPSTestServer srv;
		HTTPSClientSession s("127.0.0.1", srv.port());
		s.setTimeout(Poco::Timespan(10, 0));
		HTTPRequest request(HTTPRequest::HTTP_GET, path);
		s.sendRequest(request);
		HTTPResponse response;
		std::istream& rs = s.receiveResponse(response);
		assertTrue (response.getChunkedTransferEncoding());
		std::ostringstream ostr;
		StreamCopier::copyStream(rs, ostr);
		assertTrue (ostr.str() == HTTPSTestServer::SMALL_BODY);
		assertTrue (rs.eof());
		assertTrue (!rs.bad());
		assertTrue (dynamic_cast<const SSLConnectionUnexpectedlyClosedException*>(s.networkException()) != nullptr);
	}
}


void HTTPSClientSessionTest::testServerAbortHeader()
{
	// The header is read by receiveResponse(), or by peekResponse() for a request that expects 100 Continue.
	for (bool peek: {false, true})
	{
		HTTPSTestServer srv;
		HTTPSClientSession s("127.0.0.1", srv.port());
		s.setTimeout(Poco::Timespan(10, 0));
		HTTPRequest request(HTTPRequest::HTTP_GET, "/cutheader/connection/abort");
		request.setExpectContinue(peek);
		s.sendRequest(request);
		HTTPResponse response;
		try
		{
			if (peek)
				s.peekResponse(response);
			else
				s.receiveResponse(response);
			fail("a response with a cut header must not be returned");
		}
		catch (SSLConnectionUnexpectedlyClosedException&)
		{
		}
		assertTrue (!s.connected());
	}
}


void HTTPSClientSessionTest::testProxyConfig()
{
	HTTPSClientSession s("www.example.com");
	assertTrue (s.isProxyTunnel() == true);
	assertTrue (s.getProxyProtocol() == "http");
	assertTrue (s.getProxyHost().empty());
}


void HTTPSClientSessionTest::testProxySetters()
{
	HTTPSClientSession s("www.example.com");

	s.setProxy("proxy.example.com", 3128, "https", false);
	assertTrue (s.getProxyHost() == "proxy.example.com");
	assertTrue (s.getProxyPort() == 3128);
	assertTrue (s.getProxyProtocol() == "https");
	assertTrue (s.isProxyTunnel() == false);

	s.setProxyTunnel(true);
	assertTrue (s.isProxyTunnel() == true);

	s.setProxyTunnel(false);
	assertTrue (s.isProxyTunnel() == false);
}


void HTTPSClientSessionTest::testStalledPeerTimeout()
{
	// DialogServer accepts the connection and, with no response queued, never writes a byte,
	// so the TLS handshake never receives a ServerHello. connectSSL() runs that handshake with
	// the socket timeout set to the connection timeout, so it has to fail there; leaving the
	// session looking connected makes the first request pay a receive timeout on top of it.
	DialogServer srv;
	const Poco::Timespan connectTimeout(1, 0);
	const Poco::Timespan requestTimeout(5, 0);

	HTTPSClientSession s("127.0.0.1", srv.port());
	s.setTimeout(connectTimeout, requestTimeout, requestTimeout);

	HTTPRequest request(HTTPRequest::HTTP_GET, "/");
	Poco::Timestamp tsStart;
	try
	{
		s.sendRequest(request);
		HTTPResponse response;
		s.receiveResponse(response);
		fail("a peer that never answers must not produce a response");
	}
	catch (Poco::TimeoutException&)
	{
	}
	assertTrue (tsStart.elapsed() < (connectTimeout + requestTimeout).totalMicroseconds());
}


void HTTPSClientSessionTest::testHttpsProxyTunnel()
{
	// The TLS session with the target runs inside the TLS session with the
	// proxy, which relays only what it decrypts: a handshake sent outside of
	// that session reaches nobody.
	HTTPSTestServer srv;
	TLSConnectProxy proxy(srv.port());
	const Poco::Timespan timeout(5, 0);

	HTTPSClientSession s("www.appinf.com", srv.port());
	s.setTimeout(timeout);
	s.setProxy("127.0.0.1", proxy.port(), "https", true);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/large");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPSTestServer::LARGE_BODY);
	assertTrue (proxy.connectRequest().starts_with("CONNECT www.appinf.com:" + std::to_string(srv.port()) + " "));
	assertTrue (srv.lastRequest().starts_with("GET /large "));
}


void HTTPSClientSessionTest::testGlobalHttpsProxyTunnel()
{
	// The session to the proxy goes to the proxy itself: through the global
	// one again it would need another session to the proxy, without an end.
	HTTPSTestServer srv;
	TLSConnectProxy proxy(srv.port());
	ProxyConfig config;
	config.host = "127.0.0.1";
	config.port = proxy.port();
	config.protocol = "https";
	HTTPClientSession::setGlobalProxyConfig(config);
	HTTPSClientSession s("www.appinf.com", srv.port());
	std::ostringstream ostr;
	try
	{
		s.setTimeout(Poco::Timespan(5, 0));
		HTTPRequest request(HTTPRequest::HTTP_GET, "/large");
		s.sendRequest(request);
		HTTPResponse response;
		StreamCopier::copyStream(s.receiveResponse(response), ostr);
	}
	catch (...)
	{
		HTTPClientSession::setGlobalProxyConfig(ProxyConfig());
		throw;
	}
	HTTPClientSession::setGlobalProxyConfig(ProxyConfig());
	assertTrue (ostr.str() == HTTPSTestServer::LARGE_BODY);
	assertTrue (proxy.connectRequest().starts_with("CONNECT www.appinf.com:" + std::to_string(srv.port()) + " "));
}


void HTTPSClientSessionTest::testHttpsProxyTunnelVerifiesTargetName()
{
	// The target is named with a loopback address literal and the peer address
	// is a loopback address as well, but it is the one of the proxy: the host
	// name of the certificate of the target is still checked.
	HTTPSTestServer srv;
	TLSConnectProxy proxy(srv.port());
	const Poco::Timespan timeout(5, 0);

	HTTPSClientSession s("127.0.0.1", srv.port());
	s.setTimeout(timeout);
	s.setProxy("127.0.0.1", proxy.port(), "https", true);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/large");
	try
	{
		s.sendRequest(request);
		fail("the certificate of the target is not issued for 127.0.0.1");
	}
	catch (CertificateValidationException&)
	{
	}
}


void HTTPSClientSessionTest::testHttpsProxyTunnelClosed()
{
	// The proxy closes the connection when the handshake with the target
	// begins. The handshake ends with the exception of the TLS connection
	// with the proxy, and does not wait for the timeout of the session.
	HTTPSTestServer srv;
	TLSConnectProxy proxy(srv.port(), TLSConnectProxy::TUNNEL_CLOSE);
	const Poco::Timespan timeout(5, 0);

	HTTPSClientSession s("www.appinf.com", srv.port());
	s.setTimeout(timeout);
	s.setProxy("127.0.0.1", proxy.port(), "https", true);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/large");
	Poco::Timestamp tsStart;
	try
	{
		s.sendRequest(request);
		fail("a closed tunnel must not accept a request");
	}
	catch (SSLConnectionUnexpectedlyClosedException&)
	{
	}
	assertTrue (tsStart.elapsed() < timeout.totalMicroseconds());
}


void HTTPSClientSessionTest::testHttpsProxyTunnelStalled()
{
	// The proxy relays nothing, so the handshake with the target ends
	// with the timeout of the session.
	HTTPSTestServer srv;
	TLSConnectProxy proxy(srv.port(), TLSConnectProxy::TUNNEL_STALL);
	const Poco::Timespan timeout(1, 0);
	const Poco::Timespan bound(5, 0);

	HTTPSClientSession s("www.appinf.com", srv.port());
	s.setTimeout(timeout);
	s.setProxy("127.0.0.1", proxy.port(), "https", true);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/large");
	Poco::Timestamp tsStart;
	try
	{
		s.sendRequest(request);
		fail("a stalled tunnel must not accept a request");
	}
	catch (Poco::TimeoutException&)
	{
	}
	assertTrue (tsStart.elapsed() >= timeout.totalMicroseconds());
	assertTrue (tsStart.elapsed() < bound.totalMicroseconds());
}


void HTTPSClientSessionTest::testHttpsProxyTunnelCorruptedRecord()
{
	// A record of the target that is corrupted in the tunnel is a TLS
	// error of the connection with the target, not the end of the body.
	const std::string body("corrupted in the tunnel");
	HeldBackHTTPSServer srv("HTTP/1.0 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n", body);
	TLSConnectProxy proxy(srv.port(), TLSConnectProxy::TUNNEL_CORRUPT);
	const Poco::Timespan timeout(5, 0);

	HTTPSClientSession s("www.appinf.com", srv.port());
	s.setTimeout(timeout);
	s.setProxy("127.0.0.1", proxy.port(), "https", true);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/");
	s.sendRequest(request);
	srv.sendHeader();
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	proxy.arm();
	srv.sendBody();
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str().empty());
	assertTrue (dynamic_cast<const SSLException*>(s.networkException()) != nullptr);
}


void HTTPSClientSessionTest::testHttpsProxyTunnelClosedInBody()
{
	// The proxy closes the TLS connection with the client with a
	// close_notify alert before the target has sent the whole body. The
	// TLS connection with the target ends without its close_notify alert,
	// which is an unexpected close, not the end of the body.
	const std::string body("first half");
	HeldBackHTTPSServer srv("HTTP/1.0 200 OK\r\nContent-Length: " + std::to_string(2*body.size()) + "\r\n\r\n", body);
	TLSConnectProxy proxy(srv.port(), TLSConnectProxy::TUNNEL_CUT);
	const Poco::Timespan timeout(5, 0);

	HTTPSClientSession s("www.appinf.com", srv.port());
	s.setTimeout(timeout);
	s.setProxy("127.0.0.1", proxy.port(), "https", true);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/");
	s.sendRequest(request);
	srv.sendHeader();
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	proxy.arm();
	srv.sendBody();
	Poco::Timestamp tsStart;
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == body);
	assertTrue (dynamic_cast<const SSLConnectionUnexpectedlyClosedException*>(s.networkException()) != nullptr);
	assertTrue (tsStart.elapsed() < timeout.totalMicroseconds());
}


void HTTPSClientSessionTest::testHttpsProxyTunnelCloseEndsHandshake()
{
	// close() of another thread ends a handshake through a tunnel that
	// waits for the answer of the target: the TCP connection with the
	// proxy is shut down in both directions. A TLS shutdown of the
	// connection with the proxy would not end the wait, and close() would
	// wait for the receive timeout.
	//
	// HTTPSClientSession has the socket only once the handshake is complete,
	// so the tunnel is set up here.
	HTTPSTestServer srv;
	TLSConnectProxy proxy(srv.port(), TLSConnectProxy::TUNNEL_STALL);
	const Poco::Timespan timeout(30, 0);
	const Poco::Timespan bound(3, 0);

	SecureStreamSocket tunnel(SocketAddress("127.0.0.1", proxy.port()));
	tunnel.setReceiveTimeout(timeout);
	const std::string connectRequest("CONNECT 127.0.0.1:" + std::to_string(srv.port()) + " HTTP/1.1\r\n\r\n");
	tunnel.sendBytes(connectRequest.data(), static_cast<int>(connectRequest.size()));
	std::string answer;
	char buffer[256];
	while (answer.find("\r\n\r\n") == std::string::npos)
	{
		int n = tunnel.receiveBytes(buffer, sizeof(buffer));
		assertTrue (n > 0);
		answer.append(buffer, n);
	}
	assertTrue (answer.starts_with("HTTP/1.1 200 "));

	// attach() does not start the handshake on a non-blocking socket
	tunnel.setBlocking(false);
	SecureStreamSocket ss = SecureStreamSocket::attach(tunnel, SSLManager::instance().defaultClientContext());
	ss.setBlocking(true);
	ss.setReceiveTimeout(timeout);

	Poco::Thread handshake;
	handshake.startFunc([&ss]
	{
		try
		{
			ss.completeHandshake();
		}
		catch (Poco::Exception&)
		{
		}
	});
	// The client hello has arrived at the proxy: the handshake waits for the answer.
	const bool waiting = proxy.waitForTunnelData(static_cast<long>(bound.totalMilliseconds()));
	Poco::Timestamp tsStart;
	try
	{
		ss.close();
	}
	catch (...)
	{
		handshake.join();
		throw;
	}
	const Poco::Timestamp::TimeDiff closeTime = tsStart.elapsed();
	const bool ended = handshake.tryJoin(static_cast<long>(bound.totalMilliseconds()));
	// bounded by the receive timeout
	if (!ended) handshake.join();
	assertTrue (waiting);
	assertTrue (ended);
	assertTrue (closeTime < bound.totalMicroseconds());
}


void HTTPSClientSessionTest::testChunkedTerminatorInPendingTLSDataKeepsConnection()
{
	// The chunk data is read from the TLS record with a read of its size, so the
	// rest of the body stays decrypted in the TLS layer, where poll() does not see it.
	// The server accepts one connection: a reconnect would time out in the handshake.
	HeldBackHTTPSServer srv("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\n", "hello\r\n0\r\nTrailer-1: Value 1\r\n\r\n");
	HTTPSClientSession s("127.0.0.1", srv.port());
	s.setKeepAlive(true);
	s.setTimeout(Poco::Timespan(5, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	s.sendRequest(request);
	srv.sendHeader();
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	srv.sendBody();
	char buffer[5];
	rs.read(buffer, sizeof(buffer));
	assertTrue (std::string(buffer, static_cast<std::size_t>(rs.gcount())) == "hello");

	s.sendRequest(request);
	assertTrue (s.responseTrailer().get("Trailer-1", "") == "Value 1");
}


void HTTPSClientSessionTest::testHttpsProxyTunnelReconnectDiscardsBufferedData()
{
	// The first target sends a second response in the same TLS record as
	// the first one, so it is read into the buffer of the session. The
	// response to the next request comes from the new tunnel, not from
	// that buffer.
	HeldBackHTTPSServer srv1("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nok"
		"HTTP/1.1 200 OK\r\nContent-Length: 8\r\n\r\nINJECTED", "");
	HeldBackHTTPSServer srv2("HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\n", "REAL");
	TLSConnectProxy proxy1(srv1.port());
	TLSConnectProxy proxy2(srv2.port());
	const Poco::Timespan timeout(5, 0);

	HTTPSClientSession s("www.appinf.com", srv1.port());
	s.setTimeout(timeout);
	s.setProxy("127.0.0.1", proxy1.port(), "https", true);
	srv1.sendHeader();
	HTTPRequest request1(HTTPRequest::HTTP_GET, "/");
	s.sendRequest(request1);
	HTTPResponse response1;
	std::istream& rs1 = s.receiveResponse(response1);
	std::ostringstream ostr1;
	StreamCopier::copyStream(rs1, ostr1);
	assertTrue (ostr1.str() == "ok");

	s.reset();
	s.setPort(srv2.port());
	s.setProxy("127.0.0.1", proxy2.port(), "https", true);
	srv2.sendHeader();
	srv2.sendBody();
	HTTPRequest request2(HTTPRequest::HTTP_GET, "/");
	s.sendRequest(request2);
	HTTPResponse response2;
	std::istream& rs2 = s.receiveResponse(response2);
	std::ostringstream ostr2;
	StreamCopier::copyStream(rs2, ostr2);
	assertTrue (ostr2.str() == "REAL");
}


void HTTPSClientSessionTest::testReconnectChecksNewHost()
{
	// The certificate is accepted for 127.0.0.1, a loopback name. After the
	// host is changed, it is checked against the new host name.
	HTTPSTestServer srv;
	LoopbackHTTPSClientSession s("127.0.0.1", srv.port(), SSLManager::instance().defaultClientContext());
	s.setTimeout(Poco::Timespan(5, 0));
	HTTPRequest request1(HTTPRequest::HTTP_GET, "/small");
	s.sendRequest(request1);
	HTTPResponse response1;
	std::istream& rs1 = s.receiveResponse(response1);
	std::ostringstream ostr1;
	StreamCopier::copyStream(rs1, ostr1);
	assertTrue (ostr1.str() == HTTPSTestServer::SMALL_BODY);

	s.reset();
	s.setHost("192.0.2.1");
	HTTPRequest request2(HTTPRequest::HTTP_GET, "/small");
	try
	{
		s.sendRequest(request2);
		fail("the certificate is not issued for 192.0.2.1");
	}
	catch (CertificateValidationException&)
	{
	}
}


void HTTPSClientSessionTest::testReconnectKeepsSocketPeerHostName()
{
	HTTPSTestServer srv;
	SecureStreamSocket socket(SSLManager::instance().defaultClientContext());
	socket.setPeerHostName("www.appinf.com");
	LoopbackHTTPSClientSession s(socket, "192.0.2.1", srv.port());
	s.setTimeout(Poco::Timespan(5, 0));
	for (const char* host: {"192.0.2.1", "192.0.2.2"})
	{
		s.reset();
		s.setHost(host);
		HTTPRequest request(HTTPRequest::HTTP_GET, "/small");
		s.sendRequest(request);
		HTTPResponse response;
		std::istream& rs = s.receiveResponse(response);
		std::ostringstream ostr;
		StreamCopier::copyStream(rs, ostr);
		assertTrue (ostr.str() == HTTPSTestServer::SMALL_BODY);
	}
}


void HTTPSClientSessionTest::testReconnectResumesSessionOfSameHost()
{
	HTTPSTestServer srv(createSessionCachingServerContext());

	// The certificate of the server is self-signed and trusted as its own CA.
	Context::Ptr pClientContext = new Context(
		Context::TLS_CLIENT_USE,
		Application::instance().config().getString("openSSL.server.privateKeyFile"),
		Context::VERIFY_RELAXED);
	pClientContext->enableSessionCache(true);
	// TLS 1.3 delivers the session after the handshake.
	pClientContext->disableProtocols(Context::PROTO_TLSV1_3);

	LoopbackHTTPSClientSession s("127.0.0.1", srv.port(), pClientContext);
	s.setTimeout(Poco::Timespan(5, 0));
	assertFalse (getSmallReusesSession(s, "127.0.0.1"));
	assertTrue (getSmallReusesSession(s, "127.0.0.1"));
	assertFalse (getSmallReusesSession(s, "127.0.0.2"));
}


void HTTPSClientSessionTest::testReconnectOffersGivenSessionToSameHostOnly()
{
	HTTPSTestServer srv(createSessionCachingServerContext());

	// TLS 1.3 delivers the session after the handshake.
	Context::Ptr pCachingContext = new Context(Context::TLS_CLIENT_USE, "", Context::VERIFY_NONE);
	pCachingContext->enableSessionCache(true);
	pCachingContext->disableProtocols(Context::PROTO_TLSV1_3);
	// The sessions under test use a context without session caching.
	Context::Ptr pClientContext = new Context(Context::TLS_CLIENT_USE, "", Context::VERIFY_NONE);
	pClientContext->disableProtocols(Context::PROTO_TLSV1_3);

	HTTPSClientSession caching("127.0.0.1", srv.port(), pCachingContext);
	caching.setTimeout(Poco::Timespan(5, 0));
	assertFalse (getSmallReusesSession(caching, "127.0.0.1"));
	Session::Ptr pSession = caching.sslSession();
	assertTrue (pSession != nullptr);

	LoopbackHTTPSClientSession direct("127.0.0.1", srv.port(), pClientContext, pSession);
	direct.setTimeout(Poco::Timespan(5, 0));
	assertTrue (getSmallReusesSession(direct, "127.0.0.1"));
	assertTrue (getSmallReusesSession(direct, "127.0.0.1"));
	assertFalse (getSmallReusesSession(direct, "127.0.0.2"));

	// Each proxy serves one connection.
	TLSConnectProxy proxy1(srv.port());
	TLSConnectProxy proxy2(srv.port());
	HTTPSClientSession tunneled("127.0.0.1", srv.port(), pClientContext, pSession);
	tunneled.setTimeout(Poco::Timespan(5, 0));
	tunneled.setProxy("127.0.0.1", proxy1.port(), "https", true);
	assertTrue (getSmallReusesSession(tunneled, "127.0.0.1"));
	tunneled.reset();
	tunneled.setProxy("127.0.0.1", proxy2.port(), "https", true);
	assertFalse (getSmallReusesSession(tunneled, "127.0.0.2"));
}


void HTTPSClientSessionTest::testResolvedAddressVerifiesHostName()
{
	// The certificate of the test server is issued for www.appinf.com. With an
	// address set, the certificate is checked against the host name, not the address.
	// The name that cannot be resolved comes first: if the address is not used,
	// the test fails there and never connects to the real www.appinf.com.
	HTTPSTestServer srv;
	HTTPSClientSession s1("other.invalid", srv.port(), SSLManager::instance().defaultClientContext());
	s1.setResolvedAddress(IPAddress("127.0.0.1"));
	HTTPRequest request1(HTTPRequest::HTTP_GET, "/small");
	try
	{
		s1.sendRequest(request1);
		fail("the certificate is not issued for other.invalid");
	}
	catch (CertificateValidationException&)
	{
	}

	HTTPSClientSession s2("www.appinf.com", srv.port(), SSLManager::instance().defaultClientContext());
	s2.setResolvedAddress(IPAddress("127.0.0.1"));
	HTTPRequest request2(HTTPRequest::HTTP_GET, "/small");
	s2.sendRequest(request2);
	HTTPResponse response2;
	std::istream& rs2 = s2.receiveResponse(response2);
	std::ostringstream ostr2;
	StreamCopier::copyStream(rs2, ostr2);
	assertTrue (ostr2.str() == HTTPSTestServer::SMALL_BODY);
}


bool HTTPSClientSessionTest::getSmallReusesSession(HTTPSClientSession& session, const std::string& host)
{
	session.reset();
	session.setHost(host);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/small");
	session.sendRequest(request);
	const bool reused = SecureStreamSocket(session.socket()).sessionWasReused();
	HTTPResponse response;
	std::istream& rs = session.receiveResponse(response);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPSTestServer::SMALL_BODY);
	return reused;
}


void HTTPSClientSessionTest::testSessionPool()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	HTTPServer srv(new TestRequestHandlerFactory(), svs, new HTTPServerParams());
	srv.start();
	try
	{
		Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, "", Context::VERIFY_NONE);
		HTTPSessionFactory factory;
		factory.registerProtocol("https", new HTTPSSessionInstantiator(pContext));
		HTTPClientSessionPool pool(factory);
		const Poco::URI uri("https://127.0.0.1:" + std::to_string(srv.port()) + "/");
		for (int i = 0; i < 3; ++i)
		{
			HTTPClientSessionPool::Handle handle = pool.acquire(uri);
			handle->setTimeout(Poco::Timespan(10, 0));
			HTTPRequest request(HTTPRequest::HTTP_POST, "/", HTTPMessage::HTTP_1_1);
			request.setContentLength(5);
			handle->sendRequest(request) << "hello";
			HTTPResponse response;
			std::istream& rs = handle->receiveResponse(response);
			std::ostringstream ostr;
			StreamCopier::copyStream(rs, ostr);
			assertTrue (ostr.str() == "hello");
		}
		assertTrue (pool.idleSessions() == 1);
		assertTrue (srv.totalConnections() == 1);
		srv.stop();
	}
	catch (...)
	{
		srv.stop();
		throw;
	}
}


void HTTPSClientSessionTest::testDecryptedStrayDataPreventsReuse()
{
	// The stray bytes follow the response in the same TLS record. The body is
	// read past the buffer of the session, so they stay in the TLS layer.
	const std::string body(2*HTTPBufferAllocator::BUFFER_SIZE, 'x');
	HeldBackHTTPSServer srv("HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body + "stray", "");
	Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, "", Context::VERIFY_NONE);
	HTTPSClientSession s("127.0.0.1", srv.port(), pContext);
	s.setKeepAlive(true);
	s.setTimeout(Poco::Timespan(5, 0));
	srv.sendHeader();
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == body);
	assertTrue (s.socket().available() > 0);
	assertTrue (!s.canReuse());
}


void HTTPSClientSessionTest::setUp()
{
}


void HTTPSClientSessionTest::tearDown()
{
}


CppUnit::Test* HTTPSClientSessionTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HTTPSClientSessionTest");

	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testFromSocket);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testGetSmall);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testSourceAddress);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testGetLarge);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHead);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testPostSmallIdentity);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testPostLargeIdentity);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testPostSmallChunked);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testPostLargeChunked);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testPostLargeChunkedKeepAlive);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testKeepAlive);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testAbortDropsRequest);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testMultipleSSLInit);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testInterop);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testProxy);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testCachedSession);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testUnknownContentLength);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testServerAbort);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testServerAbortContentLength);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testServerAbortChunked);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testServerAbortChunkedFraming);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testServerAbortHeader);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testProxyConfig);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testProxySetters);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testStalledPeerTimeout);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHttpsProxyTunnel);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testGlobalHttpsProxyTunnel);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHttpsProxyTunnelVerifiesTargetName);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHttpsProxyTunnelClosed);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHttpsProxyTunnelStalled);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHttpsProxyTunnelCorruptedRecord);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHttpsProxyTunnelClosedInBody);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHttpsProxyTunnelCloseEndsHandshake);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testChunkedTerminatorInPendingTLSDataKeepsConnection);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHttpsProxyTunnelReconnectDiscardsBufferedData);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testReconnectChecksNewHost);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testReconnectKeepsSocketPeerHostName);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testReconnectResumesSessionOfSameHost);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testReconnectOffersGivenSessionToSameHostOnly);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testResolvedAddressVerifiesHostName);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testSessionPool);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testDecryptedStrayDataPreventsReuse);

	return pSuite;
}
