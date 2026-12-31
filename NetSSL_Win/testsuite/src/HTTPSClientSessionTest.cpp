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
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/SecureStreamSocket.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketStream.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/SSLException.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/Session.h"
#include "Poco/Net/SSLManager.h"
#include "Poco/Util/Application.h"
#include "Poco/Util/AbstractConfiguration.h"
#include "Poco/StreamCopier.h"
#include "Poco/Exception.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/BinaryReader.h"
#include "Poco/Bugcheck.h"
#include "Poco/Runnable.h"
#include "Poco/Types.h"
#include "Poco/Thread.h"
#include "Poco/Timespan.h"
#include "HTTPSTestServer.h"
#include <cstddef>
#include <istream>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>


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


namespace {
	class ClientHelloRecorder final: public Poco::Runnable
		/// Accepts connections on 127.0.0.1, one after the other, in a thread of its
		/// own. Keeps the first TLS record of each, the ClientHello, and closes the
		/// connection, which ends the handshake.
	{
	public:
		explicit ClientHelloRecorder(std::size_t connections):
			_socket(SocketAddress("127.0.0.1", 0)),
			_connections(connections)
		{
			_thread.start(*this);
		}

		~ClientHelloRecorder() override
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

		[[nodiscard]] Poco::UInt16 port() const
		{
			return _socket.address().port();
		}

		const std::vector<std::string>& join()
			/// Waits for the connections and returns their ClientHello records.
		{
			if (!_joined)
			{
				_thread.join();
				_joined = true;
			}
			return _clientHellos;
		}

		[[nodiscard]] const std::string& failure() const
			/// Returns the text of the error that ended the recording,
			/// or an empty string. Valid after join().
		{
			return _failure;
		}

		void run() override
		{
			try
			{
				while (_clientHellos.size() < _connections)
				{
					if (!_socket.poll(Poco::Timespan(10, 0), Socket::SELECT_READ))
					{
						_failure = "no connection within 10 s";
						return;
					}
					StreamSocket socket = _socket.acceptConnection();
					socket.setReceiveTimeout(Poco::Timespan(10, 0));
					SocketInputStream istr(socket);
					Poco::BinaryReader reader(istr, Poco::BinaryReader::NETWORK_BYTE_ORDER);
					Poco::UInt8 type = 0;
					Poco::UInt16 version = 0;
					Poco::UInt16 length = 0;
					std::string record;
					reader >> type >> version >> length;
					reader.readRaw(length, record);
					if (!reader.good())
					{
						_failure = "incomplete TLS record";
						return;
					}
					_clientHellos.push_back(record);
					socket.close();
				}
			}
			catch (Poco::Exception& exc)
			{
				_failure = exc.displayText();
			}
		}

	private:
		ServerSocket _socket;
		std::size_t _connections;
		Thread _thread;
		bool _joined = false;
		std::vector<std::string> _clientHellos;
		std::string _failure;
	};

	class LoopbackHTTPSClientSession final: public HTTPSClientSession
		/// Connects to 127.0.0.1 on the port of the address that the host name resolves to.
	{
	public:
		LoopbackHTTPSClientSession(const std::string& host, Poco::UInt16 port):
			HTTPSClientSession(host, port)
		{
		}

	protected:
		void connect(const SocketAddress& address) override
		{
			HTTPSClientSession::connect(SocketAddress("127.0.0.1", address.port()));
		}
	};

	void sendClientHello(HTTPSClientSession& session)
		/// Sends a request to a ClientHelloRecorder, which ends the handshake.
	{
		HTTPRequest request(HTTPRequest::HTTP_GET, "/");
		try
		{
			session.sendRequest(request);
		}
		catch (NetException&)
		{
		}
	}
} // namespace


HTTPSClientSessionTest::HTTPSClientSessionTest(const std::string& name): CppUnit::TestCase(name)
{
}


HTTPSClientSessionTest::~HTTPSClientSessionTest() = default;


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
	HTTPRequest request(HTTPRequest::HTTP_GET, "/small");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPSTestServer::SMALL_BODY);
}


void HTTPSClientSessionTest::testRequestRightAfterHandshake()
{
	// The second request of a session connects again; the resumed handshake often
	// lets the request reach the server in the same read as the client's Finished.
	for (int i = 0; i < 15; ++i)
	{
		HTTPSTestServer srv;
		HTTPSClientSession s("127.0.0.1", srv.port());
		s.setTimeout(Poco::Timespan(5, 0));
		for (int k = 0; k < 2; ++k)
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


void HTTPSClientSessionTest::testInterop()
{
	HTTPSClientSession s("secure.appinf.com");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/public/poco/NetSSL.txt");
	s.sendRequest(request);
	Poco::Net::X509Certificate cert = s.serverCertificate();

	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	std::string str(ostr.str());
	assertTrue (str == "This is a test file for NetSSL.\n");

	std::string commonName;
	std::set<std::string> domainNames;
	cert.extractNames(commonName, domainNames);

	assertTrue (commonName.find(".appinf.com") != std::string::npos);
	assertTrue (domainNames.contains("secure.appinf.com")
		 || domainNames.contains("download.appinf.com"));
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
	Poco::Net::X509Certificate cert = s.serverCertificate();
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	std::string str(ostr.str());
	assertTrue (str == "This is a test file for NetSSL.\n");
}


void HTTPSClientSessionTest::testServerNameFollowsHost()
{
	// The first host is an IP address, which is not sent as server name.
	ClientHelloRecorder recorder(3);
	LoopbackHTTPSClientSession s("127.0.0.1", recorder.port());
	s.setTimeout(Poco::Timespan(10, 0));
	sendClientHello(s);
	s.setHost("localhost");
	sendClientHello(s);
	sendClientHello(s);
	const std::vector<std::string>& clientHellos = recorder.join();
	assertEqual (std::string(), recorder.failure());
	assertTrue (clientHellos.size() == 3);
	assertTrue (clientHellos[0].find("localhost") == std::string::npos);
	assertTrue (clientHellos[1].find("localhost") != std::string::npos);
	assertTrue (clientHellos[2].find("localhost") != std::string::npos);
}


void HTTPSClientSessionTest::testServerNameEncodesIDN()
{
	ClientHelloRecorder recorder(1);
	SecureStreamSocket socket;
	socket.setPeerHostName("b\xC3\xBC" "cher.example");
	HTTPSClientSession s(socket);
	s.setHost("127.0.0.1");
	s.setPort(recorder.port());
	s.setTimeout(Poco::Timespan(10, 0));
	sendClientHello(s);
	const std::vector<std::string>& clientHellos = recorder.join();
	assertEqual (std::string(), recorder.failure());
	assertTrue (clientHellos.size() == 1);
	assertTrue (clientHellos[0].find("xn--bcher-kva.example") != std::string::npos);
	assertTrue (clientHellos[0].find("b\xC3\xBC" "cher.example") == std::string::npos);

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	SecureStreamSocket invalidSocket;
	invalidSocket.setPeerHostName("\xFF.example");
	try
	{
		invalidSocket.connect(server.address(), Poco::Timespan(10, 0));
		fail("invalid UTF-8 host name for SNI - must throw");
	}
	catch (const SSLException& exc)
	{
		assertTrue (exc.message().find("Cannot set the peer host name for SNI") == 0);
	}
}


void HTTPSClientSessionTest::testReconnectKeepsSocketPeerHostName()
{
	ClientHelloRecorder recorder(2);
	SecureStreamSocket socket;
	socket.setPeerHostName("www.example.com");
	HTTPSClientSession s(socket);
	s.setHost("127.0.0.1");
	s.setPort(recorder.port());
	s.setTimeout(Poco::Timespan(10, 0));
	sendClientHello(s);
	sendClientHello(s);
	const std::vector<std::string>& clientHellos = recorder.join();
	assertEqual (std::string(), recorder.failure());
	assertTrue (clientHellos.size() == 2);
	assertTrue (clientHellos[0].find("www.example.com") != std::string::npos);
	assertTrue (clientHellos[1].find("www.example.com") != std::string::npos);
}


void HTTPSClientSessionTest::testCachedSession()
{
	// ensure OpenSSL machinery is fully setup
	Context::Ptr pDefaultServerContext = SSLManager::instance().defaultServerContext();
	Context::Ptr pDefaultClientContext = SSLManager::instance().defaultClientContext();

	Context::Ptr pServerContext = new Context(
		Context::TLS_SERVER_USE,
		"");
	//pServerContext->enableSessionCache(true, "TestSuite");
	//pServerContext->setSessionTimeout(10);
	//pServerContext->setSessionCacheSize(1000);
	//pServerContext->disableStatelessSessionResumption();

	HTTPSTestServer srv(pServerContext);

	Context::Ptr pClientContext = new Context(
		Context::TLS_CLIENT_USE,
		"");
	//pClientContext->enableSessionCache(true);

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
	Session::Ptr pSession2 = s2.sslSession();
	HTTPResponse response2;
	std::istream& rs2 = s2.receiveResponse(response2);
	assertTrue (response2.getContentLength() == HTTPSTestServer::SMALL_BODY.length());
	assertTrue (response2.getContentType() == "text/plain");
	std::ostringstream ostr2;
	StreamCopier::copyStream(rs2, ostr2);
	assertTrue (ostr2.str() == HTTPSTestServer::SMALL_BODY);

	assertTrue (pSession1 == pSession2);

	HTTPRequest request3(HTTPRequest::HTTP_GET, "/small");
	s2.sendRequest(request3);
	Session::Ptr pSession3 = s2.sslSession();
	HTTPResponse response3;
	std::istream& rs3 = s2.receiveResponse(response3);
	assertTrue (response3.getContentLength() == HTTPSTestServer::SMALL_BODY.length());
	assertTrue (response3.getContentType() == "text/plain");
	std::ostringstream ostr3;
	StreamCopier::copyStream(rs3, ostr3);
	assertTrue (ostr3.str() == HTTPSTestServer::SMALL_BODY);

	assertTrue (pSession1 == pSession3);

	Thread::sleep(15000); // wait for session to expire
	//pServerContext->flushSessionCache();

	HTTPRequest request4(HTTPRequest::HTTP_GET, "/small");
	s2.sendRequest(request4);
	Session::Ptr pSession4 = s2.sslSession();
	HTTPResponse response4;
	std::istream& rs4 = s2.receiveResponse(response4);
	assertTrue (response4.getContentLength() == HTTPSTestServer::SMALL_BODY.length());
	assertTrue (response4.getContentType() == "text/plain");
	std::ostringstream ostr4;
	StreamCopier::copyStream(rs4, ostr4);
	assertTrue (ostr4.str() == HTTPSTestServer::SMALL_BODY);

	assertTrue (pSession1 != pSession4);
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

	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testGetSmall);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testSourceAddress);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testRequestRightAfterHandshake);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testGetLarge);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHead);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testPostSmallIdentity);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testPostLargeIdentity);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testPostSmallChunked);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testPostLargeChunked);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testPostLargeChunkedKeepAlive);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testKeepAlive);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testAbortDropsRequest);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testInterop);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testProxy);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testServerNameFollowsHost);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testServerNameEncodesIDN);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testReconnectKeepsSocketPeerHostName);
	//CppUnit_addTest(pSuite, HTTPSClientSessionTest, testCachedSession);

	return pSuite;
}
