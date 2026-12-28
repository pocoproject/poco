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
#include "Poco/Net/SecureStreamSocketImpl.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketStream.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/StreamSocketImpl.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/Session.h"
#include "Poco/Net/SSLManager.h"
#include "Poco/Util/Application.h"
#include "Poco/Util/AbstractConfiguration.h"
#include "Poco/AutoPtr.h"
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
#include <iostream>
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
	TestRequestHandler()
	{
	}

	void handleRequest(HTTPServerRequest& request, HTTPServerResponse& response)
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
	TestRequestHandlerFactory()
	{
	}

	HTTPRequestHandler* createRequestHandler(const HTTPServerRequest& request)
	{
		return new TestRequestHandler();
	}
};


namespace
{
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

		Poco::UInt16 port() const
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

		const std::string& failure() const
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

	class TLSServerSocketImpl final: public SecureStreamSocketImpl
		/// Makes the server side of the handshake on a connected socket.
	{
	public:
		using SecureStreamSocketImpl::SecureStreamSocketImpl;
		using SecureStreamSocketImpl::acceptSSL;
	};

	class TLSProxy final: public Poco::Runnable
		/// Accepts one connection on 127.0.0.1 in a thread of its own, answers the
		/// CONNECT request and is then itself the TLS server behind the proxy.
	{
	public:
		TLSProxy():
			_socket(SocketAddress("127.0.0.1", 0))
		{
			_thread.start(*this);
		}

		~TLSProxy() override
		{
			try
			{
				_thread.join();
			}
			catch (...)
			{
				poco_unexpected();
			}
		}

		Poco::UInt16 port() const
		{
			return _socket.address().port();
		}

		void run() override
		{
			try
			{
				if (!_socket.poll(Poco::Timespan(10, 0), Socket::SELECT_READ)) return;
				StreamSocket socket = _socket.acceptConnection();
				socket.setReceiveTimeout(Poco::Timespan(10, 0));
				std::string request;
				char ch = 0;
				while (request.find("\r\n\r\n") == std::string::npos)
				{
					if (socket.receiveBytes(&ch, 1) != 1) return;
					request += ch;
				}
				const std::string response("HTTP/1.1 200 OK\r\n\r\n");
				socket.sendBytes(response.data(), static_cast<int>(response.size()));
				Poco::AutoPtr<TLSServerSocketImpl> pServer = new TLSServerSocketImpl(static_cast<StreamSocketImpl*>(socket.impl()), SSLManager::instance().defaultServerContext());
				pServer->acceptSSL();
				pServer->completeHandshake();
			}
			catch (Poco::Exception& exc)
			{
				std::cerr << "TLSProxy: " << exc.displayText() << std::endl;
			}
		}

	private:
		ServerSocket _socket;
		Thread _thread;
	};

	class LoopbackHTTPSClientSession final: public HTTPSClientSession
		/// Connects to 127.0.0.1 on the port of the address that the host name resolves to.
		/// A test can call connect() to make the handshake without a request.
	{
	public:
		LoopbackHTTPSClientSession() = default;

		LoopbackHTTPSClientSession(const std::string& host, Poco::UInt16 port):
			HTTPSClientSession(host, port)
		{
		}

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
}


HTTPSClientSessionTest::HTTPSClientSessionTest(const std::string& name): CppUnit::TestCase(name)
{
}


HTTPSClientSessionTest::~HTTPSClientSessionTest()
{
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
	request.setContentLength((int) body.length());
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
	request.setContentLength((int) body.length());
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
	HTTPSTestServer srv;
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
}


void HTTPSClientSessionTest::testAbortDropsRequest()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	HTTPServer srv(new TestRequestHandlerFactory(), svs, new HTTPServerParams());
	srv.start();
	try
	{
		HTTPSClientSession s("127.0.0.1", srv.port());
		s.setKeepAlive(true);
		HTTPRequest request(HTTPRequest::HTTP_POST, "/", HTTPMessage::HTTP_1_1);
		const std::string abandoned("abandoned");
		request.setContentLength(static_cast<std::streamsize>(abandoned.size()));
		s.sendRequest(request) << abandoned;
		s.abort();

		// The second round follows an abort() after an answered request.
		const std::string body("next");
		request.setContentLength(static_cast<std::streamsize>(body.size()));
		for (int i = 0; i < 2; ++i)
		{
			s.sendRequest(request) << body;
			HTTPResponse response;
			std::string received;
			StreamCopier::copyToString(s.receiveResponse(response), received);
			assertTrue (received == body);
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
	assertTrue (domainNames.find("secure.appinf.com") != domainNames.end() 
		 || domainNames.find("download.appinf.com") != domainNames.end());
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


void HTTPSClientSessionTest::testServerNameOfDefaultSession()
{
	ClientHelloRecorder recorder(2);
	LoopbackHTTPSClientSession s;
	s.setHost("localhost");
	s.setPort(recorder.port());
	s.setTimeout(Poco::Timespan(10, 0));
	sendClientHello(s);
	sendClientHello(s);
	const std::vector<std::string>& clientHellos = recorder.join();
	assertEqual (std::string(), recorder.failure());
	assertTrue (clientHellos.size() == 2);
	assertTrue (clientHellos[0].find("localhost") != std::string::npos);
	assertTrue (clientHellos[1].find("localhost") != std::string::npos);
}


void HTTPSClientSessionTest::testHostNotKeptOnSocket()
{
	HTTPSTestServer srv;
	LoopbackHTTPSClientSession s("127.0.0.1", srv.port());
	s.setTimeout(Poco::Timespan(10, 0));
	s.connect(SocketAddress("127.0.0.1", srv.port()));
	assertTrue (s.connected());
	assertEqual (std::string(), SecureStreamSocket(s.socket()).getPeerHostName());
	s.reset();

	ClientHelloRecorder recorder(1);
	s.setHost("localhost");
	s.setPort(recorder.port());
	sendClientHello(s);
	const std::vector<std::string>& clientHellos = recorder.join();
	assertEqual (std::string(), recorder.failure());
	assertTrue (clientHellos.size() == 1);
	assertTrue (clientHellos[0].find("localhost") != std::string::npos);
}


void HTTPSClientSessionTest::testHostNotKeptOnProxySocket()
{
	TLSProxy proxy;
	LoopbackHTTPSClientSession s("www.example.com", HTTPSClientSession::HTTPS_PORT);
	s.setProxy("127.0.0.1", proxy.port());
	s.setTimeout(Poco::Timespan(10, 0));
	s.connect(SocketAddress("127.0.0.1", proxy.port()));
	assertTrue (s.connected());
	assertEqual (std::string(), SecureStreamSocket(s.socket()).getPeerHostName());
}


void HTTPSClientSessionTest::testCachedSession()
{
	// ensure OpenSSL machinery is fully setup
	Context::Ptr pDefaultServerContext = SSLManager::instance().defaultServerContext();
	Context::Ptr pDefaultClientContext = SSLManager::instance().defaultClientContext();

	Context::Ptr pServerContext = new Context(
		Context::SERVER_USE,
		"");
	//pServerContext->enableSessionCache(true, "TestSuite");
	//pServerContext->setSessionTimeout(10);
	//pServerContext->setSessionCacheSize(1000);
	//pServerContext->disableStatelessSessionResumption();

	HTTPSTestServer srv(pServerContext);

	Context::Ptr pClientContext = new Context(
		Context::CLIENT_USE,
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
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testReconnectKeepsSocketPeerHostName);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testServerNameOfDefaultSession);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHostNotKeptOnSocket);
	CppUnit_addTest(pSuite, HTTPSClientSessionTest, testHostNotKeptOnProxySocket);
	//CppUnit_addTest(pSuite, HTTPSClientSessionTest, testCachedSession);

	return pSuite;
}
