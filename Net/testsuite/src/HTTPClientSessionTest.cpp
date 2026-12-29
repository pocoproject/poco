//
// HTTPClientSessionTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "HTTPClientSessionTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/HTTPBufferAllocator.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPHeaderStream.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/StreamCopier.h"
#include "Poco/Stopwatch.h"
#include "Poco/Thread.h"
#include "Poco/Timestamp.h"
#include "Poco/File.h"
#include "Poco/Path.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Buffer.h"
#include "HTTPTestServer.h"
#include <future>
#include <istream>
#include <ostream>
#include <sstream>
#include <utility>


using Poco::Net::HTTPBufferAllocator;
using Poco::Net::HTTPClientSession;
using Poco::Net::HTTPHeaderInputStream;
using Poco::Net::HTTPSession;
using Poco::Net::ProxyConfig;
using Poco::Net::ProxyAuthentication;
using Poco::Net::HTTPRequest;
using Poco::Net::HTTPRequestHandler;
using Poco::Net::HTTPRequestHandlerFactory;
using Poco::Net::HTTPResponse;
using Poco::Net::HTTPServer;
using Poco::Net::HTTPServerParams;
using Poco::Net::HTTPServerRequest;
using Poco::Net::HTTPServerResponse;
using Poco::Net::HTTPMessage;
using Poco::Net::IPAddress;
using Poco::Net::InvalidSocketException;
using Poco::Net::MessageException;
using Poco::Net::NoMessageException;
using Poco::Net::ServerSocket;
using Poco::Net::Socket;
using Poco::Net::SocketAddress;
using Poco::Net::StreamSocket;
using Poco::StreamCopier;
using Poco::Stopwatch;
using Poco::InvalidArgumentException;
using Poco::IllegalStateException;
using Poco::File;
using Poco::Path;


namespace
{
	const Poco::Timespan KEEP_ALIVE_TEST_TIMEOUT(10, 0);
		/// Limits the socket operations of the sessions in the Keep-Alive timeout tests.

	const Poco::Timespan WAIT_STEP(0, 10000);
		/// The interval at which waitAtLeast() checks the clock.

	void waitAtLeast(const Poco::Timespan& span)
		/// Returns once span has passed on the clock of Poco::Timestamp,
		/// which HTTPClientSession uses; a single sleep can end early on
		/// some platforms.
	{
		const Poco::Timestamp start;
		while (!start.isElapsed(span.totalMicroseconds()))
		{
			Poco::Thread::sleep(static_cast<long>(WAIT_STEP.totalMilliseconds()));
		}
	}

	class TunnelClientSession: public HTTPClientSession
		/// Gives the tests access to proxyTunnel().
	{
	public:
		using HTTPClientSession::HTTPClientSession;
		using HTTPClientSession::proxyTunnel;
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
				response.setContentLength(static_cast<std::streamsize>(HTTPTestServer::SMALL_BODY.size()));
				response.send();
			}
			else if (!head && request.getURI() == "/small")
			{
				response.sendBuffer(HTTPTestServer::SMALL_BODY.data(), HTTPTestServer::SMALL_BODY.size());
			}
			else if (!head && request.getURI() == "/large")
			{
				response.setChunkedTransferEncoding(true);
				response.send() << HTTPTestServer::LARGE_BODY;
			}
			else if (head && request.getURI() == "/large")
			{
				response.setContentType("text/plain");
				response.setContentLength(static_cast<std::streamsize>(HTTPTestServer::LARGE_BODY.size()));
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

	class BufferedSession: public HTTPClientSession
		/// Gives the test access to the buffered read of HTTPSession.
	{
	public:
		explicit BufferedSession(const StreamSocket& socket):
			HTTPClientSession(socket)
		{
		}

		int nextChar()
		{
			return get();
		}
	};

	class FailedSendSession: public HTTPClientSession
		/// Lets the test record a send error as HTTPSession::write() does.
		/// Every send after failSend() fails and records its error, because sendRequest() clears a recorded error.
	{
	public:
		FailedSendSession(const std::string& host, Poco::UInt16 port):
			HTTPClientSession(host, port)
		{
		}

		void failSend()
		{
			setException(Poco::TimeoutException("Send timed out"));
			_failed = true;
		}

	protected:
		int write(const char* buffer, std::streamsize length) override
		{
			if (_failed)
			{
				setException(Poco::TimeoutException("Send timed out"));
				throw Poco::TimeoutException("Send timed out");
			}
			return HTTPClientSession::write(buffer, length);
		}

	private:
		bool _failed = false;
	};

	class ShortSendSession: public HTTPClientSession
		/// Sends all but the last 5 bytes of the first write, as a send
		/// on a non-blocking socket with a full send buffer does.
	{
	public:
		ShortSendSession(const std::string& host, Poco::UInt16 port):
			HTTPClientSession(host, port)
		{
		}

		int shortWriteLength() const
		{
			return _shortWriteLength;
		}

	protected:
		int write(const char* buffer, std::streamsize length) override
		{
			if (_shortWriteLength > 0) return HTTPClientSession::write(buffer, length);
			_shortWriteLength = HTTPClientSession::write(buffer, length - 5);
			return _shortWriteLength;
		}

	private:
		int _shortWriteLength = 0;
	};

	class SendTimeoutSession: public HTTPClientSession
		/// Reports the first failed send as a TimeoutException and records it as HTTPSession::write()
		/// records a send error, so that the test can tell it from a broken pipe of a later write.
		/// Later sends are not changed.
	{
	public:
		SendTimeoutSession(const std::string& host, Poco::UInt16 port):
			HTTPClientSession(host, port)
		{
		}

		int send(const char* buffer, std::streamsize length)
			/// Writes through write(), as a request stream does.
		{
			return write(buffer, length);
		}

	protected:
		int write(const char* buffer, std::streamsize length) override
		{
			if (_failed) return HTTPClientSession::write(buffer, length);
			try
			{
				return HTTPClientSession::write(buffer, length);
			}
			catch (Poco::Exception&)
			{
				_failed = true;
				setException(Poco::TimeoutException("Send timed out"));
				throw Poco::TimeoutException("Send timed out");
			}
		}

	private:
		bool _failed = false;
	};

	class DestructorRequest
		/// Sends a complete chunked request when it is destroyed.
	{
	public:
		DestructorRequest() = delete;
		explicit DestructorRequest(Poco::UInt16 port);
		DestructorRequest(const DestructorRequest&) = delete;
		DestructorRequest(DestructorRequest&&) = delete;
		~DestructorRequest();
		DestructorRequest& operator = (const DestructorRequest&) = delete;
		DestructorRequest& operator = (DestructorRequest&&) = delete;

	private:
		Poco::UInt16 _port;
	};


	DestructorRequest::DestructorRequest(Poco::UInt16 port):
		_port(port)
	{
	}


	DestructorRequest::~DestructorRequest()
	{
		try
		{
			HTTPClientSession session("127.0.0.1", _port);
			HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
			request.setChunkedTransferEncoding(true);
			session.sendRequest(request) << "sent";
		}
		catch (...)
		{
			// The test fails, because the server does not receive the request.
		}
	}
}


HTTPClientSessionTest::HTTPClientSessionTest(const std::string& name): CppUnit::TestCase(name)
{
}


HTTPClientSessionTest::~HTTPClientSessionTest() = default;


void HTTPClientSessionTest::testGetSmall()
{
	HTTPTestServer srv;
	HTTPClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/small");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPTestServer::SMALL_BODY.length());
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPTestServer::SMALL_BODY);
}


void HTTPClientSessionTest::testGetSmallUnix()
{
#if defined(POCO_HAS_UNIX_SOCKET)
#if POCO_OS == POCO_OS_ANDROID
	File socketFile("/data/local/tmp/SocketTest.sock");
#elif defined(POCO_OS_FAMILY_WINDOWS)
	File socketFile(Path::tempHome() + "SocketTest.sock");
#else
	// a name of its own, removed at the end even if the test fails
	Poco::TemporaryFile socketFile;
#endif // POCO_OS == POCO_OS_ANDROID
	if (socketFile.exists()) socketFile.remove();
	HTTPTestServer srv(socketFile.path());
	HTTPClientSession s(socketFile.path());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/small");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue(response.getContentLength() == HTTPTestServer::SMALL_BODY.length());
	assertTrue(response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue(ostr.str() == HTTPTestServer::SMALL_BODY);
#endif // POCO_HAS_UNIX_SOCKET
}


void HTTPClientSessionTest::testGetLarge()
{
	HTTPTestServer srv;
	HTTPClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/large");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPTestServer::LARGE_BODY.length());
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPTestServer::LARGE_BODY);
}


void HTTPClientSessionTest::testHead()
{
	HTTPTestServer srv;
	HTTPClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_HEAD, "/large");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPTestServer::LARGE_BODY.length());
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	assertTrue (StreamCopier::copyStream(rs, ostr) == 0);
}


void HTTPClientSessionTest::testPostSmallIdentity()
{
	HTTPTestServer srv;
	HTTPClientSession s("127.0.0.1", srv.port());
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


void HTTPClientSessionTest::testPostLargeIdentity()
{
	HTTPTestServer srv;
	HTTPClientSession s("127.0.0.1", srv.port());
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


void HTTPClientSessionTest::testPostSmallChunked()
{
	HTTPTestServer srv;
	HTTPClientSession s("127.0.0.1", srv.port());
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


void HTTPClientSessionTest::testPostLargeChunked()
{
	HTTPTestServer srv;
	HTTPClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_POST, "/echo");
	std::string body(16000, 'x');
	request.setChunkedTransferEncoding(true);
	std::ostream& os = s.sendRequest(request);
	os << body;
	os.flush();
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getChunkedTransferEncoding());
	assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr, 16000);
	assertTrue (ostr.str() == body);
}


void HTTPClientSessionTest::testKeepAlive()
{
	ServerSocket svs(SocketAddress("127.0.0.1", 0));
	HTTPServer srv(new KeepAliveRequestHandlerFactory, svs, new HTTPServerParams);
	srv.start();
	try
	{
		HTTPClientSession s("127.0.0.1", srv.port());
		s.setKeepAlive(true);
		HTTPRequest request(HTTPRequest::HTTP_HEAD, "/keepAlive", HTTPMessage::HTTP_1_1);
		s.sendRequest(request);
		HTTPResponse response;
		std::istream& rs1 = s.receiveResponse(response);
		assertTrue (response.getContentLength() == HTTPTestServer::SMALL_BODY.length());
		assertTrue (response.getContentType() == "text/plain");
		assertTrue (response.getKeepAlive());
		std::ostringstream ostr1;
		assertTrue (StreamCopier::copyStream(rs1, ostr1) == 0);

		request.setMethod(HTTPRequest::HTTP_GET);
		request.setURI("/small");
		s.sendRequest(request);
		std::istream& rs2 = s.receiveResponse(response);
		assertTrue (response.getContentLength() == HTTPTestServer::SMALL_BODY.length());
		assertTrue (response.getKeepAlive());
		std::ostringstream ostr2;
		StreamCopier::copyStream(rs2, ostr2);
		assertTrue (ostr2.str() == HTTPTestServer::SMALL_BODY);

		request.setMethod(HTTPRequest::HTTP_GET);
		request.setURI("/large");
		s.sendRequest(request);
		std::istream& rs3 = s.receiveResponse(response);
		assertTrue (response.getContentLength() == HTTPMessage::UNKNOWN_CONTENT_LENGTH);
		assertTrue (response.getChunkedTransferEncoding());
		assertTrue (response.getKeepAlive());
		std::ostringstream ostr3;
		StreamCopier::copyStream(rs3, ostr3);
		assertTrue (ostr3.str() == HTTPTestServer::LARGE_BODY);

		request.setMethod(HTTPRequest::HTTP_HEAD);
		request.setURI("/large");
		s.sendRequest(request);
		std::istream& rs4 = s.receiveResponse(response);
		assertTrue (response.getContentLength() == HTTPTestServer::LARGE_BODY.length());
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


void HTTPClientSessionTest::testTrailer()
{
	HTTPTestServer srv;
	HTTPClientSession s("127.0.0.1", srv.port());
	s.setKeepAlive(true);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/trailer", HTTPMessage::HTTP_1_1);
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPTestServer::LARGE_BODY);
	assertTrue (!s.responseTrailer().empty());
	assertTrue (s.responseTrailer().get("Trailer-1") == "Value 1");
	assertTrue (s.responseTrailer().get("Trailer-2") == "Value 2");
}


void HTTPClientSessionTest::testProxy()
{
	HTTPTestServer srv;
	HTTPClientSession s("www.somehost.com");
	s.setProxy("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/large");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPTestServer::LARGE_BODY.length());
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPTestServer::LARGE_BODY);
}


void HTTPClientSessionTest::testProxyAuth()
{
	HTTPTestServer srv;
	HTTPClientSession s("www.somehost.com");
	s.setProxy("127.0.0.1", srv.port());
	s.setProxyCredentials("user", "pass");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/large");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPTestServer::LARGE_BODY.length());
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPTestServer::LARGE_BODY);
	std::string r = srv.lastRequest();
	assertTrue (r.find("Proxy-Authorization: Basic dXNlcjpwYXNz\r\n") != std::string::npos);
}


void HTTPClientSessionTest::testBypassProxy()
{
	ProxyConfig proxyConfig;
	proxyConfig.host = "proxy.domain.com";
	proxyConfig.port = 80;
	proxyConfig.nonProxyHosts = "localhost|127\\.0\\.0\\.1";

	HTTPClientSession s1("127.0.0.1", 80);
	s1.setProxyConfig(proxyConfig);
	assertTrue (s1.bypassProxy());

	HTTPClientSession s2("127.0.0.1", 80);
	s2.setProxyConfig(proxyConfig);
	assertTrue (s2.bypassProxy());

	HTTPClientSession s3("www.appinf.com", 80);
	s3.setProxyConfig(proxyConfig);
	assertTrue (!s3.bypassProxy());
}


void HTTPClientSessionTest::testExpectContinue()
{
	HTTPTestServer srv;
	HTTPClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_POST, "/expect");
	std::string body("this is a random request body\r\n0\r\n");
	request.setContentLength(static_cast<int>(body.length()));
	request.setExpectContinue(true);
	s.sendRequest(request) << body;
	HTTPResponse response;
	assertTrue (s.peekResponse(response));
	assertTrue (response.getStatus() == HTTPResponse::HTTP_CONTINUE);
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (response.getContentLength() == body.length());
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == body);
}


void HTTPClientSessionTest::testExpectContinueFail()
{
	HTTPTestServer srv;
	HTTPClientSession s("127.0.0.1", srv.port());
	HTTPRequest request(HTTPRequest::HTTP_POST, "/fail");
	std::string body("this is a random request body\r\n0\r\n");
	request.setContentLength(static_cast<int>(body.length()));
	request.setExpectContinue(true);
	s.sendRequest(request) << body;
	HTTPResponse response;
	assertTrue (!s.peekResponse(response));
	assertTrue (response.getStatus() == HTTPResponse::HTTP_BAD_REQUEST);
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_BAD_REQUEST);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str().empty());
}


void HTTPClientSessionTest::testProxyConfig()
{
	ProxyConfig config;
	assertTrue (config.host.empty());
	assertTrue (config.port == HTTPSession::HTTP_PORT);
	assertTrue (config.protocol == "http");
	assertTrue (config.tunnel == true);
	assertTrue (config.username.empty());
	assertTrue (config.password.empty());
	assertTrue (config.nonProxyHosts.empty());
	assertTrue (config.authMethod == ProxyAuthentication::Basic);
}


void HTTPClientSessionTest::testSetProxyProtocolValidation()
{
	HTTPClientSession s("www.example.com");

	try
	{
		s.setProxy("proxy", 80, "ftp", true);
		fail("must throw InvalidArgumentException");
	}
	catch (InvalidArgumentException&)
	{
	}

	try
	{
		s.setProxy("proxy", 80, "", true);
		fail("must throw InvalidArgumentException");
	}
	catch (InvalidArgumentException&)
	{
	}

	try
	{
		s.setProxyProtocol("socks");
		fail("must throw InvalidArgumentException");
	}
	catch (InvalidArgumentException&)
	{
	}

	s.setProxy("proxy", 80, "http", true);
	assertTrue (s.getProxyProtocol() == "http");

	// HTTPS proxy is only supported by HTTPSClientSession; plain
	// HTTPClientSession must reject protocol "https".
	try
	{
		s.setProxy("proxy", 443, "https", true);
		fail("must throw InvalidArgumentException");
	}
	catch (InvalidArgumentException&)
	{
	}

	try
	{
		s.setProxyProtocol("https");
		fail("must throw InvalidArgumentException");
	}
	catch (InvalidArgumentException&)
	{
	}
}


void HTTPClientSessionTest::testSetProxyConfigValidation()
{
	HTTPClientSession s("www.example.com");

	ProxyConfig badConfig;
	badConfig.host = "proxy";
	badConfig.protocol = "ftp";

	try
	{
		s.setProxyConfig(badConfig);
		fail("must throw InvalidArgumentException");
	}
	catch (InvalidArgumentException&)
	{
	}

	ProxyConfig goodConfig;
	goodConfig.host = "proxy";
	goodConfig.protocol = "http";
	s.setProxyConfig(goodConfig);
	assertTrue (s.getProxyHost() == "proxy");

	// HTTPS proxy is only supported by HTTPSClientSession; plain
	// HTTPClientSession must reject a ProxyConfig with protocol "https".
	ProxyConfig httpsConfig;
	httpsConfig.host = "proxy";
	httpsConfig.port = 443;
	httpsConfig.protocol = "https";
	try
	{
		s.setProxyConfig(httpsConfig);
		fail("must throw InvalidArgumentException");
	}
	catch (InvalidArgumentException&)
	{
	}
}


void HTTPClientSessionTest::testProxySetters()
{
	HTTPClientSession s("www.example.com");

	s.setProxyHost("proxy.example.com");
	assertTrue (s.getProxyHost() == "proxy.example.com");

	s.setProxyPort(8080);
	assertTrue (s.getProxyPort() == 8080);

	s.setProxyProtocol("http");
	assertTrue (s.getProxyProtocol() == "http");

	s.setProxyTunnel(false);
	assertTrue (s.isProxyTunnel() == false);

	s.setProxyCredentials("user", "pass");
	assertTrue (s.getProxyUsername() == "user");
	assertTrue (s.getProxyPassword() == "pass");

	ProxyConfig config;
	config.host = "other-proxy.com";
	config.port = 3128;
	config.protocol = "http";
	config.tunnel = true;
	config.username = "admin";
	config.password = "secret";
	s.setProxyConfig(config);
	assertTrue (s.getProxyHost() == "other-proxy.com");
	assertTrue (s.getProxyPort() == 3128);
	assertTrue (s.getProxyProtocol() == "http");
	assertTrue (s.isProxyTunnel() == true);
	assertTrue (s.getProxyUsername() == "admin");
	assertTrue (s.getProxyPassword() == "secret");
}


void HTTPClientSessionTest::testProxyRequestPrefix()
{
	HTTPTestServer srv;

	HTTPClientSession s1("www.somehost.com", 80);
	s1.setProxy("127.0.0.1", srv.port());
	HTTPRequest request1(HTTPRequest::HTTP_GET, "/large");
	s1.sendRequest(request1);
	HTTPResponse response1;
	std::istream& rs1 = s1.receiveResponse(response1);
	std::ostringstream ostr1;
	StreamCopier::copyStream(rs1, ostr1);
	std::string r1 = srv.lastRequest();
	// Port 80 should NOT appear in the prefix
	assertTrue (r1.find("GET http://www.somehost.com/large") != std::string::npos);
	assertTrue (r1.find(":80") == std::string::npos);

	HTTPTestServer srv2;
	HTTPClientSession s2("www.somehost.com", 8080);
	s2.setProxy("127.0.0.1", srv2.port());
	HTTPRequest request2(HTTPRequest::HTTP_GET, "/large");
	s2.sendRequest(request2);
	HTTPResponse response2;
	std::istream& rs2 = s2.receiveResponse(response2);
	std::ostringstream ostr2;
	StreamCopier::copyStream(rs2, ostr2);
	std::string r2 = srv2.lastRequest();
	// Non-default port should appear in the prefix
	assertTrue (r2.find("GET http://www.somehost.com:8080/large") != std::string::npos);
}


void HTTPClientSessionTest::testProxyNonTunnel()
{
	HTTPTestServer srv;
	HTTPClientSession s("www.somehost.com");
	s.setProxy("127.0.0.1", srv.port(), "http", false);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/large");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	assertTrue (response.getContentLength() == HTTPTestServer::LARGE_BODY.length());
	assertTrue (response.getContentType() == "text/plain");
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPTestServer::LARGE_BODY);
	std::string r = srv.lastRequest();
	assertTrue (r.find("GET http://www.somehost.com/large") != std::string::npos);
}


void HTTPClientSessionTest::testGlobalProxyConfig()
{
	ProxyConfig globalConfig;
	globalConfig.host = "global-proxy.example.com";
	globalConfig.port = 3128;
	globalConfig.protocol = "http";
	HTTPClientSession::setGlobalProxyConfig(globalConfig);

	HTTPClientSession s1("www.example.com");
	assertTrue (s1.getProxyHost() == "global-proxy.example.com");
	assertTrue (s1.getProxyPort() == 3128);

	// Per-session config overrides global
	ProxyConfig localConfig;
	localConfig.host = "local-proxy.example.com";
	localConfig.port = 8080;
	localConfig.protocol = "http";
	s1.setProxyConfig(localConfig);
	assertTrue (s1.getProxyHost() == "local-proxy.example.com");
	assertTrue (s1.getProxyPort() == 8080);

	// Reset global config
	ProxyConfig emptyConfig;
	HTTPClientSession::setGlobalProxyConfig(emptyConfig);

	HTTPClientSession s2("www.example.com");
	assertTrue (s2.getProxyHost().empty());
}


void HTTPClientSessionTest::testGlobalProxyTunnel()
{
	// The CONNECT request goes to the proxy itself: it names the host and the
	// port, without the address of the proxy in front.
	ServerSocket proxy(SocketAddress("127.0.0.1", 0));
	auto received = std::async(std::launch::async, [this, &proxy]()
	{
		std::string header;
		if (proxy.poll(Poco::Timespan(5, 0), Socket::SELECT_READ))
		{
			StreamSocket connection = proxy.acceptConnection();
			header = receiveHeader(connection);
			const std::string established("HTTP/1.1 200 Connection established\r\n\r\n");
			connection.sendBytes(established.data(), static_cast<int>(established.size()));
		}
		return header;
	});
	ProxyConfig config;
	config.host = "127.0.0.1";
	config.port = proxy.address().port();
	HTTPClientSession::setGlobalProxyConfig(config);
	TunnelClientSession cs("www.somehost.com", 443);
	cs.setTimeout(Poco::Timespan(5, 0));
	try
	{
		cs.proxyTunnel();
	}
	catch (...)
	{
		HTTPClientSession::setGlobalProxyConfig(ProxyConfig());
		throw;
	}
	HTTPClientSession::setGlobalProxyConfig(ProxyConfig());
	const std::string connectLine("CONNECT www.somehost.com:443 HTTP/1.1\r\n");
	assertTrue (received.get().starts_with(connectLine));
}


void HTTPClientSessionTest::testBypassProxyExtended()
{
	ProxyConfig config;
	config.host = "proxy.domain.com";
	config.port = 80;
	config.protocol = "http";
	config.tunnel = false;
	config.nonProxyHosts = "localhost|127\\.0\\.0\\.1";

	HTTPClientSession s1("127.0.0.1", 80);
	s1.setProxyConfig(config);
	assertTrue (s1.bypassProxy());

	HTTPClientSession s2("www.appinf.com", 80);
	s2.setProxyConfig(config);
	assertTrue (!s2.bypassProxy());

	// Empty nonProxyHosts disables bypass
	config.nonProxyHosts = "";
	HTTPClientSession s3("127.0.0.1", 80);
	s3.setProxyConfig(config);
	assertTrue (!s3.bypassProxy());
}


void HTTPClientSessionTest::testResolvedAddress()
{
	HTTPTestServer srv;
	HTTPClientSession s("pinned.invalid", srv.port());
	s.setResolvedAddress(IPAddress("127.0.0.1"));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/small");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPTestServer::SMALL_BODY);
	assertTrue (srv.lastRequest().find("\r\nHost: pinned.invalid:" + std::to_string(srv.port()) + "\r\n") != std::string::npos);
}


void HTTPClientSessionTest::testSetResolvedAddressWhenConnectedThrows()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession s("127.0.0.1", server.address().port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/");
	s.sendRequest(request);
	assertTrue (s.connected());
	try
	{
		s.setResolvedAddress(IPAddress("127.0.0.1"));
		failmsg("must throw IllegalStateException");
	}
	catch (IllegalStateException&)
	{
	}
	assertTrue (!s.getResolvedAddress().has_value());
}


void HTTPClientSessionTest::testResolvedAddressCleared()
{
	HTTPClientSession s("pinned.invalid", HTTPSession::HTTP_PORT);
	s.setResolvedAddress(IPAddress("127.0.0.1"));
	assertTrue (s.getResolvedAddress().has_value() && *s.getResolvedAddress() == IPAddress("127.0.0.1"));
	s.setHost("other.invalid");
	assertTrue (!s.getResolvedAddress().has_value());

	s.setResolvedAddress(IPAddress("127.0.0.1"));
	s.clearResolvedAddress();
	assertTrue (!s.getResolvedAddress().has_value());
}


void HTTPClientSessionTest::testProxyIgnoresResolvedAddress()
{
	constexpr Poco::UInt16 HOST_PORT = 8080;
	HTTPTestServer proxy;
	HTTPClientSession s("www.somehost.com", HOST_PORT);
	s.setResolvedAddress(IPAddress("127.0.0.1"));
	s.setProxy("127.0.0.1", proxy.port());
	HTTPRequest request(HTTPRequest::HTTP_GET, "/large");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPTestServer::LARGE_BODY);
	assertTrue (proxy.lastRequest().find("GET http://www.somehost.com:" + std::to_string(HOST_PORT) + "/large") != std::string::npos);
}


void HTTPClientSessionTest::testBypassedProxyUsesResolvedAddress()
{
	HTTPTestServer srv;
	ProxyConfig proxyConfig;
	proxyConfig.host = "proxy.invalid";
	proxyConfig.port = HTTPSession::HTTP_PORT;
	proxyConfig.nonProxyHosts = "pinned\\.invalid";
	HTTPClientSession s("pinned.invalid", srv.port());
	s.setProxyConfig(proxyConfig);
	s.setResolvedAddress(IPAddress("127.0.0.1"));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/small");
	s.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = s.receiveResponse(response);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPTestServer::SMALL_BODY);
	assertTrue (srv.lastRequest().find("\r\nHost: pinned.invalid:" + std::to_string(srv.port()) + "\r\n") != std::string::npos);
}


void HTTPClientSessionTest::testChunkedFramingErrorReconnects()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket first = server.acceptConnection();
	const std::string malformed(
		"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
		"5x\r\n"
		"HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nstale");
	first.sendBytes(malformed.data(), static_cast<int>(malformed.size()));
	HTTPResponse response;
	std::istream& rs1 = cs.receiveResponse(response);
	std::string body;
	StreamCopier::copyToString(rs1, body);
	assertTrue (rs1.bad());

	assertNewConnectionServes(cs, server, request);
}


void HTTPClientSessionTest::testInvalidRequestKeepsConnection()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket connection = server.acceptConnection();
	connection.setReceiveTimeout(Poco::Timespan(10, 0));
	const std::string valid("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nfresh");
	connection.sendBytes(valid.data(), static_cast<int>(valid.size()));
	HTTPResponse response;
	std::istream& rs = cs.receiveResponse(response);
	std::string body;
	StreamCopier::copyToString(rs, body);
	char buffer[1024];
	assertTrue (connection.receiveBytes(buffer, sizeof(buffer)) > 0);

	HTTPRequest invalid(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	invalid.set("X-Field", "a\r\nX-Injected: 1");
	try
	{
		cs.sendRequest(invalid);
		fail("invalid request must throw");
	}
	catch (MessageException&)
	{
	}
	assertTrue (cs.connected());

	cs.sendRequest(request).flush();
	const int n = connection.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n > 0);
	assertTrue (std::string(buffer, n).starts_with("GET / HTTP/1.1\r"));
}


void HTTPClientSessionTest::assertNewConnectionServes(HTTPClientSession& session, ServerSocket& server, HTTPRequest& request)
{
	session.sendRequest(request);
	assertTrue (server.poll(Poco::Timespan(5, 0), Socket::SELECT_READ));
	StreamSocket connection = server.acceptConnection();
	const std::string valid("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nfresh");
	connection.sendBytes(valid.data(), static_cast<int>(valid.size()));
	HTTPResponse response;
	std::istream& rs = session.receiveResponse(response);
	std::string body;
	StreamCopier::copyToString(rs, body);
	assertTrue (body == "fresh");
}


StreamSocket HTTPClientSessionTest::answerWithKeepAlive(HTTPClientSession& session, ServerSocket& server, HTTPRequest& request, const std::string& keepAliveFields)
{
	session.sendRequest(request).flush();
	StreamSocket connection = server.acceptConnection();
	receiveHeader(connection);
	const std::string reply("HTTP/1.1 200 OK\r\nConnection: Keep-Alive\r\n" + keepAliveFields + "Content-Length: 0\r\n\r\n");
	connection.sendBytes(reply.data(), static_cast<int>(reply.size()));
	HTTPResponse response;
	session.receiveResponse(response);
	return connection;
}


std::string HTTPClientSessionTest::receiveHeader(StreamSocket& peer)
{
	peer.setReceiveTimeout(Poco::Timespan(5, 0));
	std::string received;
	char buffer[1024];
	try
	{
		while (received.find("\r\n\r\n") == std::string::npos)
		{
			const int n = peer.receiveBytes(buffer, sizeof(buffer));
			if (n <= 0) break;
			received.append(buffer, static_cast<std::size_t>(n));
		}
	}
	catch (Poco::TimeoutException&)
	{
		failmsg("the client did not send a request header");
	}
	return received;
}


void HTTPClientSessionTest::testIncompleteFixedLengthResponse()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket ss = server.acceptConnection();
	const std::string truncated("HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\n0123456789");
	ss.sendBytes(truncated.data(), static_cast<int>(truncated.size()));
	ss.shutdownSend();
	HTTPResponse response;
	std::istream& rs = cs.receiveResponse(response);
	std::ostringstream ostr;
	assertTrue (StreamCopier::copyStream(rs, ostr) == 10);
	assertTrue (ostr.str() == "0123456789");
	assertTrue (dynamic_cast<const MessageException*>(cs.networkException()) != nullptr);
	assertTrue (!cs.responseComplete());
}


void HTTPClientSessionTest::testCompleteFixedLengthResponse()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	assertTrue (!cs.responseComplete());
	StreamSocket ss = server.acceptConnection();
	const std::string complete("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n0123456789");
	ss.sendBytes(complete.data(), static_cast<int>(complete.size()));
	HTTPResponse response;
	std::istream& rs = cs.receiveResponse(response);
	std::ostringstream ostr;
	assertTrue (StreamCopier::copyStream(rs, ostr) == 10);
	assertTrue (ostr.str() == "0123456789");
	assertTrue (cs.networkException() == nullptr);
	assertTrue (cs.responseComplete());
}


void HTTPClientSessionTest::testUnreadFixedLengthResponseReconnects()
{
	// The last byte of the body is not sent, so the client cannot skip the rest.
	const std::string embedded("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nstale");
	assertReconnectAfterPartialRead("HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(embedded.size() + 1) + "\r\n\r\n" + embedded, 0);
}


void HTTPClientSessionTest::testUnreadBufferedFixedLengthResponseKeepsConnection()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket ss = server.acceptConnection();
	// The body is sent with the header, so it is in the session buffer when the header has been read.
	const std::string small("HTTP/1.1 404 Not Found\r\nContent-Length: 5\r\n\r\nstale");
	ss.sendBytes(small.data(), static_cast<int>(small.size()));
	HTTPResponse response;
	cs.receiveResponse(response);
	assertTrue (!cs.responseComplete());

	cs.sendRequest(request);
	assertTrue (!server.poll(Poco::Timespan(), Socket::SELECT_READ));
	const std::string valid("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nfresh");
	ss.sendBytes(valid.data(), static_cast<int>(valid.size()));
	std::istream& rs = cs.receiveResponse(response);
	std::string body;
	StreamCopier::copyToString(rs, body);
	assertTrue (body == "fresh");
}


void HTTPClientSessionTest::testStrayResponseAfterBodyReconnects()
{
	enum class StrayResponse
	{
		SAME_SEGMENT_BODY_UNREAD,
		SAME_SEGMENT_BODY_READ,
		SEPARATE_AFTER_BODY_READ
	};
	const std::string stale("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nstale");
	const std::string bogus("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nbogus");
	for (StrayResponse stray: {StrayResponse::SAME_SEGMENT_BODY_UNREAD, StrayResponse::SAME_SEGMENT_BODY_READ, StrayResponse::SEPARATE_AFTER_BODY_READ})
	{
		ServerSocket server(SocketAddress("127.0.0.1", 0));
		HTTPClientSession cs("127.0.0.1", server.address().port());
		cs.setKeepAlive(true);
		cs.setTimeout(Poco::Timespan(10, 0));
		HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
		cs.sendRequest(request).flush();
		StreamSocket first = server.acceptConnection();
		receiveHeader(first);
		// A second response without a request follows the body, in the same segment or after the body was read.
		const std::string responses = stray == StrayResponse::SEPARATE_AFTER_BODY_READ ? stale : stale + bogus;
		first.sendBytes(responses.data(), static_cast<int>(responses.size()));
		HTTPResponse response;
		std::istream& rs = cs.receiveResponse(response);
		if (stray != StrayResponse::SAME_SEGMENT_BODY_UNREAD)
		{
			std::string body;
			StreamCopier::copyToString(rs, body);
			assertTrue (body == "stale");
		}
		if (stray == StrayResponse::SEPARATE_AFTER_BODY_READ)
		{
			first.sendBytes(bogus.data(), static_cast<int>(bogus.size()));
			// The stray response is in the socket, not in the session buffer.
			assertTrue (cs.socket().poll(Poco::Timespan(5, 0), Socket::SELECT_READ));
		}

		assertNewConnectionServes(cs, server, request);
	}
}


void HTTPClientSessionTest::testServerCloseAfterResponseReconnects()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request).flush();
	StreamSocket first = server.acceptConnection();
	// Read before closing: closing a socket with unread data resets the connection instead of closing it.
	receiveHeader(first);
	const std::string valid("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nstale");
	first.sendBytes(valid.data(), static_cast<int>(valid.size()));
	HTTPResponse response;
	std::istream& rs = cs.receiveResponse(response);
	std::string body;
	StreamCopier::copyToString(rs, body);
	assertTrue (body == "stale");
	first.close();
	assertTrue (cs.socket().poll(Poco::Timespan(5, 0), Socket::SELECT_READ));

	assertNewConnectionServes(cs, server, request);
}


void HTTPClientSessionTest::testUnreadChunkedResponseReconnects()
{
	// The server has not sent the next chunk yet; the client must not wait for it.
	assertReconnectAfterPartialRead("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n", 5);
}


void HTTPClientSessionTest::testMalformedUnreadChunkReconnects()
{
	assertReconnectAfterPartialRead("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\nzz\r\n", 5);
}


void HTTPClientSessionTest::testUnreadCloseDelimitedResponseReconnects()
{
	assertReconnectAfterPartialRead("HTTP/1.1 200 OK\r\n\r\nhello", 0);
}


void HTTPClientSessionTest::testUnreadChunkedTerminatorKeepsConnection()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket ss = server.acceptConnection();
	const std::string chunked("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n0\r\nTrailer-1: Value 1\r\n\r\n");
	ss.sendBytes(chunked.data(), static_cast<int>(chunked.size()));
	HTTPResponse response;
	std::istream& rs1 = cs.receiveResponse(response);
	char buffer[5];
	rs1.read(buffer, sizeof(buffer));
	assertTrue (std::string(buffer, static_cast<std::size_t>(rs1.gcount())) == "hello");
	assertTrue (!cs.responseComplete());

	cs.sendRequest(request);
	assertTrue (!server.poll(Poco::Timespan(), Socket::SELECT_READ));
	assertTrue (cs.responseTrailer().get("Trailer-1", "") == "Value 1");
	const std::string valid("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nfresh");
	ss.sendBytes(valid.data(), static_cast<int>(valid.size()));
	std::istream& rs2 = cs.receiveResponse(response);
	std::string body;
	StreamCopier::copyToString(rs2, body);
	assertTrue (body == "fresh");
}


void HTTPClientSessionTest::testProxyTunnelIgnoresPreviousResponse()
{
	ServerSocket proxy(SocketAddress("127.0.0.1", 0));
	TunnelClientSession cs("www.somehost.com", 80);
	cs.setProxy("127.0.0.1", proxy.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request).flush();
	StreamSocket first = proxy.acceptConnection();
	// Read before closing: on Windows, closing a socket with unread data resets the connection.
	receiveHeader(first);
	// A close-delimited body and Connection: close; neither may close the next tunnel.
	const std::string closing("HTTP/1.1 401 Unauthorized\r\nConnection: close\r\n\r\nno");
	first.sendBytes(closing.data(), static_cast<int>(closing.size()));
	first.close();
	HTTPResponse response;
	std::istream& rs = cs.receiveResponse(response);
	std::string body;
	StreamCopier::copyToString(rs, body);
	assertTrue (body == "no");

	cs.reset();
	auto accepted = std::async(std::launch::async, [this, &proxy]()
	{
		StreamSocket connection;
		if (proxy.poll(Poco::Timespan(5, 0), Socket::SELECT_READ))
		{
			connection = proxy.acceptConnection();
			receiveHeader(connection);
			const std::string established("HTTP/1.1 200 Connection established\r\n\r\n");
			connection.sendBytes(established.data(), static_cast<int>(established.size()));
		}
		return connection;
	});
	cs.proxyTunnel();
	StreamSocket tunnel = accepted.get();

	cs.sendRequest(request).flush();
	assertTrue (!proxy.poll(Poco::Timespan(), Socket::SELECT_READ));
	char buffer[1024];
	const int n = tunnel.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n > 0);
	assertTrue (std::string(buffer, n).starts_with("GET "));
}


void HTTPClientSessionTest::testMalformedContentLengthResponse()
{
	assertFramingRejected("Content-Length: 1,0\r\n");
	assertFramingRejected("Content-Length: -5\r\n");
	assertFramingRejected("Content-Length: +10\r\n");
	assertFramingRejected("Content-Length: \r\n");
	assertFramingRejected("Content-Length: 99999999999999999999\r\n");
}


void HTTPClientSessionTest::testDuplicateContentLengthResponse()
{
	assertFramingRejected("Content-Length: 0\r\nContent-Length: 40\r\n");
}


void HTTPClientSessionTest::testDuplicateTransferEncodingResponse()
{
	assertFramingRejected("Transfer-Encoding: chunked\r\nTransfer-Encoding: chunked\r\n");
	assertFramingRejected("transfer-encoding: chunked\r\nTRANSFER-ENCODING: gzip\r\n");
}


void HTTPClientSessionTest::testContentLengthAndTransferEncodingResponse()
{
	assertFramingRejected("Content-Length: 0\r\nTransfer-Encoding: chunked\r\n");
}


void HTTPClientSessionTest::testNonChunkedTransferEncodingResponseReadsToClose()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket first = server.acceptConnection();
	const std::string gzipped("HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip\r\n\r\nHTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nstale");
	first.sendBytes(gzipped.data(), static_cast<int>(gzipped.size()));
	first.shutdownSend();
	HTTPResponse response;
	std::istream& rs1 = cs.receiveResponse(response);
	std::string body;
	StreamCopier::copyToString(rs1, body);
	assertTrue (body == "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nstale");

	assertNewConnectionServes(cs, server, request);
}


void HTTPClientSessionTest::testHeadResponseIgnoresFramingHeaders()
{
	assertFramingIgnored(HTTPRequest::HTTP_HEAD, "/");
}


void HTTPClientSessionTest::testConnectResponseIgnoresFramingHeaders()
{
	assertFramingIgnored(HTTPRequest::HTTP_CONNECT, "www.somehost.com:80");
}


void HTTPClientSessionTest::testTimeoutAppliedToConnectedSocket()
{
	HTTPTestServer srv;
	HTTPClientSession s("127.0.0.1", srv.port());
	s.setKeepAlive(true);
	HTTPRequest request(HTTPRequest::HTTP_HEAD, "/keepAlive", HTTPMessage::HTTP_1_1);
	s.sendRequest(request);
	HTTPResponse response;
	s.receiveResponse(response);
	assertTrue (response.getKeepAlive());
	assertTrue (s.connected());

	s.setTimeout(Poco::Timespan(3, 0), Poco::Timespan(4, 0), Poco::Timespan(5, 0));
	assertTrue (s.socket().getSendTimeout() == Poco::Timespan(4, 0));
	assertTrue (s.socket().getReceiveTimeout() == Poco::Timespan(5, 0));

	s.setSendTimeout(Poco::Timespan(6, 0));
	s.setReceiveTimeout(Poco::Timespan(7, 0));
	assertTrue (s.socket().getSendTimeout() == Poco::Timespan(6, 0));
	assertTrue (s.socket().getReceiveTimeout() == Poco::Timespan(7, 0));

	// POSIX systems reject a negative microsecond part with EDOM; Windows takes whole milliseconds and accepts it.
	const Poco::Timespan invalidTimeout(0, -1);
	bool sendRejected = false;
	try
	{
		s.setSendTimeout(invalidTimeout);
	}
	catch (Poco::IOException&)
	{
		sendRejected = true;
	}
	bool rejected = false;
	try
	{
		s.setTimeout(Poco::Timespan(3, 0), invalidTimeout, Poco::Timespan(8, 0));
	}
	catch (Poco::IOException&)
	{
		rejected = true;
	}
	assertTrue (rejected == sendRejected);
	assertTrue (s.socket().getReceiveTimeout() == Poco::Timespan(8, 0));

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket socket(SocketAddress("127.0.0.1", server.address().port()));
	socket.setSendTimeout(Poco::Timespan(10, 0));
	socket.setReceiveTimeout(Poco::Timespan(10, 0));
	HTTPClientSession adopted(socket);
	adopted.setTimeout(Poco::Timespan(60, 0));
	assertTrue (adopted.socket().getSendTimeout() == Poco::Timespan(60, 0));
	assertTrue (adopted.socket().getReceiveTimeout() == Poco::Timespan(60, 0));
}


void HTTPClientSessionTest::testNonBlockingReceiveWithoutData()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket client(server.address());
	StreamSocket peer = server.acceptConnection();
	client.setBlocking(false);
	BufferedSession session(client);
	assertTrue (session.nextChar() == std::char_traits<char>::eof());
	Poco::Buffer<char> buffer(0);
	session.drainBuffer(buffer);
	assertTrue (buffer.size() == 0);

	peer.sendBytes("abc", 3);
	assertTrue (client.poll(Poco::Timespan(5, 0), Socket::SELECT_READ));
	assertTrue (session.nextChar() == 'a');
}


void HTTPClientSessionTest::testHeaderStreamWithoutData()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket client(server.address());
	StreamSocket peer = server.acceptConnection();
	client.setBlocking(false);
	HTTPClientSession session(client);
	HTTPHeaderInputStream header(session);
	peer.sendBytes("Host: x\r\n", 9);
	assertTrue (client.poll(Poco::Timespan(5, 0), Socket::SELECT_READ));
	std::string data;
	StreamCopier::copyToString(header, data);
	assertTrue (data == "Host: x\r\n");

	header.clear();
	peer.sendBytes("\r\nbody", 6);
	assertTrue (client.poll(Poco::Timespan(5, 0), Socket::SELECT_READ));
	StreamCopier::copyToString(header, data);
	assertTrue (data == "Host: x\r\n\r\n");
}


void HTTPClientSessionTest::testHeaderStreamShortLine()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket client(server.address());
	StreamSocket peer = server.acceptConnection();
	HTTPClientSession session(client);
	HTTPHeaderInputStream header(session);
	peer.sendBytes("X\nHost: x\r\n\r\nbody", 17);
	peer.shutdownSend();
	std::string data;
	StreamCopier::copyToString(header, data);
	assertTrue (data == "X\nHost: x\r\n\r\n");
}


void HTTPClientSessionTest::testResponseHeaderLineBufferBoundary()
{
	// The header stream reads the line in two parts; the second one is the CR LF alone.
	constexpr std::size_t CHUNK_SIZE = HTTPBufferAllocator::BUFFER_SIZE - 4;
	const std::string name("X-Long: ");
	const std::string value(CHUNK_SIZE - name.size(), 'b');
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket connection = server.acceptConnection();
	const std::string reply = "HTTP/1.1 200 OK\r\n" + name + value + "\r\nX-After: response-preserved\r\nContent-Length: 2\r\n\r\nok";
	connection.sendBytes(reply.data(), static_cast<int>(reply.size()));
	HTTPResponse response;
	std::istream& rs = cs.receiveResponse(response);
	assertTrue (response.get("X-Long") == value);
	assertTrue (response.get("X-After", "") == "response-preserved");
	std::string body;
	StreamCopier::copyToString(rs, body);
	assertTrue (body == "ok");
}


void HTTPClientSessionTest::testFailedBodySendReconnects()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(1, 0));
	cs.setKeepAliveTimeout(Poco::Timespan(30, 0));
	StreamSocket first = sendBodyUntilFailure(cs, server);
	HTTPResponse response;
	try
	{
		cs.receiveResponse(response);
		failmsg("must throw TimeoutException");
	}
	catch (Poco::TimeoutException&)
	{
	}
	assertTrue (!cs.connected());
	assertBodyOnlyUntilClosed(first);

	HTTPRequest request(HTTPRequest::HTTP_GET, "/second", HTTPMessage::HTTP_1_1);
	assertNewConnectionServes(cs, server, request);
}


void HTTPClientSessionTest::testFailedBodySendClosesAdoptedSocket()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket socket(server.address());
	HTTPClientSession cs(socket);
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(2, 0));
	StreamSocket first = sendBodyUntilFailure(cs, server);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/second", HTTPMessage::HTTP_1_1);
	Stopwatch sw;
	sw.start();
	try
	{
		cs.sendRequest(request);
		failmsg("must throw TimeoutException");
	}
	catch (Poco::TimeoutException&)
	{
	}
	// Sending the buffered body again on the stalled connection would take another send timeout.
	assertTrue (sw.elapsedSeconds() < 1);
	assertTrue (!cs.connected());
	assertBodyOnlyUntilClosed(first);
}


void HTTPClientSessionTest::testIncompleteRequestBodyClosesAdoptedSocket()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket socket(server.address());
	HTTPClientSession cs(socket);
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(5, 0));
	HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
	request.setContentLength(10);
	cs.sendRequest(request) << "AAAAA";
	StreamSocket first = server.acceptConnection();
	const std::string early("HTTP/1.1 413 Payload Too Large\r\nContent-Length: 0\r\n\r\n");
	first.sendBytes(early.data(), static_cast<int>(early.size()));
	HTTPResponse response;
	cs.receiveResponse(response);

	HTTPRequest next(HTTPRequest::HTTP_GET, "/second", HTTPMessage::HTTP_1_1);
	try
	{
		cs.sendRequest(next);
		failmsg("must throw NetException");
	}
	catch (Poco::Net::NetException& exc)
	{
		assertTrue (exc.message().find("request body") != std::string::npos);
	}
	assertTrue (!cs.connected());
	assertBodyOnlyUntilClosed(first);
}


void HTTPClientSessionTest::testUnreadResponseBodyClosesAdoptedSocket()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket socket(server.address());
	HTTPClientSession cs(socket);
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(5, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/first", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket first = server.acceptConnection();
	// The last byte of the body is not sent, so the client cannot skip the rest.
	const std::string reply("HTTP/1.1 200 OK\r\nContent-Length: 11\r\n\r\n0123456789");
	first.sendBytes(reply.data(), static_cast<int>(reply.size()));
	HTTPResponse response;
	cs.receiveResponse(response);

	HTTPRequest next(HTTPRequest::HTTP_GET, "/second", HTTPMessage::HTTP_1_1);
	try
	{
		cs.sendRequest(next);
		failmsg("must throw NetException");
	}
	catch (Poco::Net::NetException& exc)
	{
		assertTrue (exc.message().find("response body") != std::string::npos);
	}
	assertTrue (!cs.connected());
	const std::string received = receiveUntilClosed(first);
	assertTrue (received.find("/first") != std::string::npos);
	assertTrue (received.find("/second") == std::string::npos);
}


void HTTPClientSessionTest::testDataAfterResponseClosesAdoptedSocket()
{
	for (const bool peerCloses: {true, false})
	{
		ServerSocket server(SocketAddress("127.0.0.1", 0));
		StreamSocket socket(server.address());
		HTTPClientSession cs(socket);
		cs.setKeepAlive(true);
		cs.setTimeout(Poco::Timespan(5, 0));
		HTTPRequest request(HTTPRequest::HTTP_GET, "/first", HTTPMessage::HTTP_1_1);
		cs.sendRequest(request).flush();
		StreamSocket first = server.acceptConnection();
		// Read before closing: closing a socket with unread data resets the connection instead of closing it.
		receiveHeader(first);
		const std::string reply("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello");
		first.sendBytes(reply.data(), static_cast<int>(reply.size()));
		HTTPResponse response;
		std::istream& rs = cs.receiveResponse(response);
		std::string body;
		StreamCopier::copyToString(rs, body);
		assertTrue (body == "hello");
		if (peerCloses)
		{
			first.close();
		}
		else
		{
			const std::string unsolicited("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nbogus");
			first.sendBytes(unsolicited.data(), static_cast<int>(unsolicited.size()));
		}
		assertTrue (cs.socket().poll(Poco::Timespan(5, 0), Socket::SELECT_READ));

		HTTPRequest next(HTTPRequest::HTTP_GET, "/second", HTTPMessage::HTTP_1_1);
		try
		{
			cs.sendRequest(next);
			failmsg("must throw NetException");
		}
		catch (Poco::Net::NetException& exc)
		{
			assertTrue (exc.message().find("closed the connection after it") != std::string::npos);
		}
		assertTrue (!cs.connected());
	}
}


void HTTPClientSessionTest::testPeekResponseAfterFailedSendCloses()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	FailedSendSession cs("127.0.0.1", server.address().port());
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
	request.setContentLength(5);
	request.setExpectContinue(true);
	cs.sendRequest(request);
	StreamSocket peer = server.acceptConnection();
	cs.failSend();
	HTTPResponse response;
	try
	{
		cs.peekResponse(response);
		failmsg("must throw TimeoutException");
	}
	catch (Poco::TimeoutException&)
	{
	}
	assertTrue (!cs.connected());
}


void HTTPClientSessionTest::testInterimResponsesSkipped()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request).flush();
	StreamSocket connection = server.acceptConnection();
	receiveHeader(connection);
	const std::string responses(
		"HTTP/1.1 102 Processing\r\n\r\n"
		"HTTP/1.1 103 Early Hints\r\nLink: </style.css>; rel=preload\r\n\r\n"
		"HTTP/1.1 100 Continue\r\n\r\n"
		"HTTP/1.1 199 Unassigned\r\n\r\n"
		"HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello");
	connection.sendBytes(responses.data(), static_cast<int>(responses.size()));
	HTTPResponse response;
	std::istream& rs = cs.receiveResponse(response);
	std::string body;
	StreamCopier::copyToString(rs, body);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (!response.has("Link"));
	assertTrue (body == "hello");
	assertTrue (cs.canReuse());
}


void HTTPClientSessionTest::testPeekResponseSkipsInterimResponses()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
	request.setContentLength(5);
	request.setExpectContinue(true);
	std::ostream& os = cs.sendRequest(request);
	os.flush();
	StreamSocket connection = server.acceptConnection();
	receiveHeader(connection);
	const std::string proceed("HTTP/1.1 103 Early Hints\r\nLink: </style.css>; rel=preload\r\n\r\nHTTP/1.1 100 Continue\r\n\r\n");
	connection.sendBytes(proceed.data(), static_cast<int>(proceed.size()));
	HTTPResponse response;
	assertTrue (cs.peekResponse(response));
	assertTrue (response.getStatus() == HTTPResponse::HTTP_CONTINUE);
	assertTrue (!response.has("Link"));

	os << "hello";
	const std::string created("HTTP/1.1 102 Processing\r\n\r\nHTTP/1.1 201 Created\r\nContent-Length: 0\r\n\r\n");
	connection.sendBytes(created.data(), static_cast<int>(created.size()));
	cs.receiveResponse(response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_CREATED);
	assertTrue (cs.canReuse());
}


void HTTPClientSessionTest::testPeekResponseRefusalAfterInterimResponse()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
	request.setContentLength(5);
	request.setExpectContinue(true);
	cs.sendRequest(request).flush();
	StreamSocket connection = server.acceptConnection();
	receiveHeader(connection);
	const std::string refused("HTTP/1.1 102 Processing\r\n\r\nHTTP/1.1 417 Expectation Failed\r\nContent-Length: 2\r\n\r\nno");
	connection.sendBytes(refused.data(), static_cast<int>(refused.size()));
	HTTPResponse response;
	assertTrue (!cs.peekResponse(response));
	assertTrue (response.getStatus() == HTTPResponse::HTTP_EXPECTATION_FAILED);
	std::string body;
	StreamCopier::copyToString(cs.receiveResponse(response), body);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_EXPECTATION_FAILED);
	assertTrue (body == "no");
}


void HTTPClientSessionTest::testSwitchingProtocolsResponseNotSkipped()
{
	const std::string responses(
		"HTTP/1.1 103 Early Hints\r\n\r\n"
		"HTTP/1.1 101 Switching Protocols\r\nConnection: Upgrade\r\nUpgrade: other\r\n\r\n"
		"data of the other protocol");
	for (const bool peek: {false, true})
	{
		ServerSocket server(SocketAddress("127.0.0.1", 0));
		HTTPClientSession cs("127.0.0.1", server.address().port());
		cs.setTimeout(Poco::Timespan(10, 0));
		HTTPRequest request(HTTPRequest::HTTP_POST, "/", HTTPMessage::HTTP_1_1);
		request.setExpectContinue(true);
		request.setContentLength(0);
		cs.sendRequest(request).flush();
		StreamSocket connection = server.acceptConnection();
		receiveHeader(connection);
		connection.sendBytes(responses.data(), static_cast<int>(responses.size()));
		HTTPResponse response;
		if (peek) assertTrue (!cs.peekResponse(response));
		cs.receiveResponse(response);
		assertTrue (response.getStatus() == HTTPResponse::HTTP_SWITCHING_PROTOCOLS);
		assertTrue (response.get("Upgrade") == "other");
	}
}


void HTTPClientSessionTest::testInterimResponseWithoutFinalResponse()
{
	const Poco::Timespan RECEIVE_TIMEOUT(0, 200000);
	const std::string interim("HTTP/1.1 102 Processing\r\n\r\n");
	for (const bool peek: {false, true})
	{
		for (const bool serverCloses: {false, true})
		{
			ServerSocket server(SocketAddress("127.0.0.1", 0));
			HTTPClientSession cs("127.0.0.1", server.address().port());
			cs.setReceiveTimeout(RECEIVE_TIMEOUT);
			HTTPRequest request(HTTPRequest::HTTP_POST, "/", HTTPMessage::HTTP_1_1);
			request.setExpectContinue(true);
			request.setContentLength(0);
			cs.sendRequest(request).flush();
			StreamSocket connection = server.acceptConnection();
			receiveHeader(connection);
			connection.sendBytes(interim.data(), static_cast<int>(interim.size()));
			if (serverCloses) connection.close();
			HTTPResponse response;
			try
			{
				if (peek) cs.peekResponse(response);
				else cs.receiveResponse(response);
				failmsg("an interim response must not be returned");
			}
			catch (NoMessageException&)
			{
				assertTrue (serverCloses);
			}
			catch (Poco::TimeoutException&)
			{
				assertTrue (!serverCloses);
			}
			assertTrue (!cs.connected());
		}
	}
}


void HTTPClientSessionTest::testFailedBodySendNotRepeated()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setTimeout(Poco::Timespan(2, 0));
	StreamSocket peer = sendBodyUntilFailure(cs, server);
	Stopwatch sw;
	sw.start();
	HTTPResponse response;
	try
	{
		cs.receiveResponse(response);
		failmsg("must throw TimeoutException");
	}
	catch (Poco::TimeoutException&)
	{
	}
	// Sending the buffered body again on the stalled connection would take another send timeout.
	assertTrue (sw.elapsedSeconds() < 1);
	assertTrue (!cs.connected());
}


void HTTPClientSessionTest::testIncompleteRequestBodyReconnects()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(5, 0));
	HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
	request.setContentLength(10);
	cs.sendRequest(request) << "AAAAA";
	StreamSocket first = server.acceptConnection();
	const std::string early("HTTP/1.1 413 Payload Too Large\r\nContent-Length: 0\r\n\r\n");
	first.sendBytes(early.data(), static_cast<int>(early.size()));
	HTTPResponse response;
	cs.receiveResponse(response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_REQUEST_ENTITY_TOO_LARGE);

	HTTPRequest next(HTTPRequest::HTTP_GET, "/second", HTTPMessage::HTTP_1_1);
	cs.sendRequest(next);
	assertTrue (server.poll(Poco::Timespan(5, 0), Socket::SELECT_READ));
	assertBodyOnlyUntilClosed(first);
}


void HTTPClientSessionTest::testIncompleteRequestBodyWithoutResponseReconnects()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(5, 0));
	HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
	request.setContentLength(10);
	cs.sendRequest(request) << "AAAAA";
	StreamSocket first = server.acceptConnection();

	HTTPRequest next(HTTPRequest::HTTP_GET, "/second", HTTPMessage::HTTP_1_1);
	cs.sendRequest(next);
	assertTrue (server.poll(Poco::Timespan(5, 0), Socket::SELECT_READ));
	assertBodyOnlyUntilClosed(first);
}


void HTTPClientSessionTest::testShortRequestWriteClosesConnection()
{
	// The short write happens in the final flush.
	assertTrue (sendWithShortWrite("0123456789") == "01234");

	// A body larger than the stream buffer makes the short write happen when the buffer is full.
	std::string body;
	for (int i = 0; i < 2 * HTTPBufferAllocator::BUFFER_SIZE; ++i)
		body += static_cast<char>('a' + i % 23);
	const std::string received = sendWithShortWrite(body);
	assertTrue (!received.empty() && received.size() < body.size());
	assertTrue (received == body.substr(0, received.size()));
}


void HTTPClientSessionTest::testFailedChunkedHeaderSendThrows()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	FailedSendSession cs("127.0.0.1", server.address().port());
	cs.failSend();
	HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
	request.setChunkedTransferEncoding(true);
	try
	{
		cs.sendRequest(request);
		failmsg("must throw TimeoutException");
	}
	catch (Poco::TimeoutException&)
	{
	}
	assertTrue (!cs.connected());
}


void HTTPClientSessionTest::testExceptionLeavesOnlyItsChunkedRequestIncomplete()
{
	const std::string chunk("\r\n\r\n4\r\nsent\r\n");
	const std::string lastChunk("0\r\n\r\n");
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	try
	{
		HTTPClientSession cs("127.0.0.1", server.address().port());
		HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
		request.setChunkedTransferEncoding(true);
		std::ostream& ostr = cs.sendRequest(request);
		ostr << "sent";
		ostr.flush();
		ostr << "buffered";
		throw Poco::RuntimeException("the body is not available");
	}
	catch (const Poco::RuntimeException&)
	{
	}
	assertTrue (server.poll(Poco::Timespan(5, 0), Socket::SELECT_READ));
	StreamSocket incomplete = server.acceptConnection();
	assertTrue (receiveUntilClosed(incomplete).ends_with(chunk));

	try
	{
		const DestructorRequest request(server.address().port());
		throw Poco::RuntimeException("destroys the request");
	}
	catch (const Poco::RuntimeException&)
	{
	}
	assertTrue (server.poll(Poco::Timespan(5, 0), Socket::SELECT_READ));
	StreamSocket complete = server.acceptConnection();
	assertTrue (receiveUntilClosed(complete).ends_with(chunk + lastChunk));
}


void HTTPClientSessionTest::testFailedReconnectIsNotRetried()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	const SocketAddress address = server.address();
	SendTimeoutSession cs("127.0.0.1", address.port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(2, 0));
	cs.setKeepAliveTimeout(Poco::Timespan(30, 0));
	HTTPRequest first(HTTPRequest::HTTP_GET, "/first", HTTPMessage::HTTP_1_1);
	cs.sendRequest(first);
	StreamSocket peer = server.acceptConnection();
	const std::string reply("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: Keep-Alive\r\n\r\nok");
	peer.sendBytes(reply.data(), static_cast<int>(reply.size()));
	HTTPResponse firstResponse;
	std::string firstBody;
	StreamCopier::copyToString(cs.receiveResponse(firstResponse), firstBody);
	assertTrue (firstBody == "ok");

	const std::string body(64 * 1024, 'A');
	HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
	request.setContentLength(static_cast<std::streamsize>(body.size()));
	std::ostream& os = cs.sendRequest(request);
	// Reset after sendRequest(), which reconnects up front when a reset is pending: the body write must fail
	// on the reused connection and the closed listener must refuse the reconnect.
	peer.setLinger(true, 0);
	peer.close();
	server.close();
	assertTrue (cs.socket().poll(Poco::Timespan(5, 0), Socket::SELECT_READ));
	os.write(body.data(), static_cast<std::streamsize>(body.size()));
	assertTrue (!os.good());
	assertTrue (cs.networkException() != nullptr);
	ServerSocket restarted(address);
	// The stream does not write again after a failed write, so the test writes through the session,
	// which must not reconnect a second time for the same request.
	try
	{
		cs.send("x", 1);
		failmsg("must throw TimeoutException");
	}
	catch (Poco::TimeoutException&)
	{
	}
	assertTrue (!restarted.poll(Poco::Timespan(0, 100000), Socket::SELECT_READ));
	HTTPResponse response;
	try
	{
		cs.receiveResponse(response);
		failmsg("must throw TimeoutException");
	}
	catch (Poco::TimeoutException&)
	{
	}
}


void HTTPClientSessionTest::assertFramingRejected(const std::string& headers)
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket first = server.acceptConnection();
	const std::string malformed("HTTP/1.1 200 OK\r\n" + headers + "\r\nHTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nstale");
	first.sendBytes(malformed.data(), static_cast<int>(malformed.size()));
	HTTPResponse response;
	try
	{
		cs.receiveResponse(response);
		failmsg("must throw MessageException: " + headers);
	}
	catch (MessageException&)
	{
	}
	assertTrue (!cs.connected());

	assertNewConnectionServes(cs, server, request);
}


void HTTPClientSessionTest::assertFramingIgnored(const std::string& method, const std::string& uri)
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(method, uri, HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket connection = server.acceptConnection();
	const std::string reply("HTTP/1.1 200 OK\r\nContent-Length: 5\r\nContent-Length: 7\r\nTransfer-Encoding: chunked\r\n\r\n");
	connection.sendBytes(reply.data(), static_cast<int>(reply.size()));
	HTTPResponse response;
	std::istream& rs = cs.receiveResponse(response);
	std::string body;
	StreamCopier::copyToString(rs, body);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (body.empty());
}


void HTTPClientSessionTest::assertReconnectAfterPartialRead(const std::string& firstResponse, std::streamsize bodyBytes)
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket first = server.acceptConnection();
	first.sendBytes(firstResponse.data(), static_cast<int>(firstResponse.size()));
	HTTPResponse response;
	std::istream& rs1 = cs.receiveResponse(response);
	std::string partial(static_cast<std::size_t>(bodyBytes), '\0');
	rs1.read(partial.data(), bodyBytes);
	assertTrue (rs1.gcount() == bodyBytes);

	Stopwatch sw;
	sw.start();
	assertNewConnectionServes(cs, server, request);
	assertTrue (sw.elapsedSeconds() < 2);
}


void HTTPClientSessionTest::testFixedLengthResponseInPartsNonBlocking()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setTimeout(Poco::Timespan(10, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket ss = server.acceptConnection();
	const std::string head("HTTP/1.1 200 OK\r\nContent-Length: 10\r\n\r\n01234");
	ss.sendBytes(head.data(), static_cast<int>(head.size()));
	HTTPResponse response;
	std::istream& rs = cs.receiveResponse(response);
	cs.socket().setBlocking(false);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (cs.networkException() == nullptr);

	rs.clear();
	cs.socket().setBlocking(true);
	const std::string tail("56789");
	ss.sendBytes(tail.data(), static_cast<int>(tail.size()));
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == "0123456789");
	assertTrue (cs.networkException() == nullptr);
}


void HTTPClientSessionTest::testServerKeepAliveTimeoutReconnects()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(KEEP_ALIVE_TEST_TIMEOUT);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	// The first connection stays open, so that the timeout is the only reason to reconnect.
	StreamSocket first = answerWithKeepAlive(cs, server, request, "Keep-Alive: timeout=0\r\n");
	assertTrue (!cs.canReuse());

	assertNewConnectionServes(cs, server, request);
}


void HTTPClientSessionTest::testServerKeepAliveTimeoutKeepsConnection()
{
	for (const std::string& keepAliveFields: {std::string("Keep-Alive: timeout=1\r\n"), std::string("Keep-Alive: timeout=5\r\n"), std::string()})
	{
		ServerSocket server(SocketAddress("127.0.0.1", 0));
		HTTPClientSession cs("127.0.0.1", server.address().port());
		cs.setKeepAlive(true);
		cs.setTimeout(KEEP_ALIVE_TEST_TIMEOUT);
		HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
		StreamSocket first = answerWithKeepAlive(cs, server, request, keepAliveFields);
		assertTrue (cs.canReuse());

		cs.sendRequest(request).flush();
		receiveHeader(first);
		assertTrue (!server.poll(Poco::Timespan(), Socket::SELECT_READ));
	}
}


void HTTPClientSessionTest::testSessionKeepAliveTimeoutShorterThanServerReconnects()
{
	const Poco::Timespan EXPIRED_KEEP_ALIVE_TIMEOUT;
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setKeepAliveTimeout(EXPIRED_KEEP_ALIVE_TIMEOUT);
	cs.setTimeout(KEEP_ALIVE_TEST_TIMEOUT);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	StreamSocket first = answerWithKeepAlive(cs, server, request, "Keep-Alive: timeout=100\r\n");

	assertNewConnectionServes(cs, server, request);
}


void HTTPClientSessionTest::testProxyTunnelIgnoresServerKeepAliveTimeout()
{
	const Poco::Timespan ACCEPT_TIMEOUT(5, 0);
	const std::string GET_REQUEST_START("GET ");
	ServerSocket proxy(SocketAddress("127.0.0.1", 0));
	TunnelClientSession cs("www.somehost.com", HTTPSession::HTTP_PORT);
	cs.setProxy("127.0.0.1", proxy.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(KEEP_ALIVE_TEST_TIMEOUT);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	// The announced timeout has expired before the tunnel is used.
	StreamSocket first = answerWithKeepAlive(cs, proxy, request, "Keep-Alive: timeout=0\r\n");

	auto accepted = std::async(std::launch::async, [this, &proxy, &ACCEPT_TIMEOUT]()
	{
		StreamSocket connection;
		if (proxy.poll(ACCEPT_TIMEOUT, Socket::SELECT_READ))
		{
			connection = proxy.acceptConnection();
			receiveHeader(connection);
			const std::string established("HTTP/1.1 200 Connection established\r\n\r\n");
			connection.sendBytes(established.data(), static_cast<int>(established.size()));
		}
		return connection;
	});
	cs.proxyTunnel();
	StreamSocket tunnel = accepted.get();

	cs.sendRequest(request).flush();
	assertTrue (!proxy.poll(Poco::Timespan(), Socket::SELECT_READ));
	assertTrue (receiveHeader(tunnel).starts_with(GET_REQUEST_START));
}


void HTTPClientSessionTest::testServerKeepAliveTimeoutCountedFromResponse()
{
	// Longer than the reuse limit of the announced timeout, had it been counted from the request.
	const Poco::Timespan RESPONSE_DELAY(0, 700000);
	// Longer than the announced timeout less half of it, shorter than the timeout itself.
	const Poco::Timespan REUSE_LIMIT_PASSED(0, 600000);
	const std::string reply("HTTP/1.1 200 OK\r\nConnection: Keep-Alive\r\nKeep-Alive: timeout=1\r\nContent-Length: 0\r\n\r\n");
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(KEEP_ALIVE_TEST_TIMEOUT);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	HTTPResponse response;

	cs.sendRequest(request).flush();
	StreamSocket first = server.acceptConnection();
	receiveHeader(first);
	waitAtLeast(RESPONSE_DELAY);
	first.sendBytes(reply.data(), static_cast<int>(reply.size()));
	cs.receiveResponse(response);

	cs.sendRequest(request).flush();
	receiveHeader(first);
	assertTrue (!server.poll(Poco::Timespan(), Socket::SELECT_READ));
	first.sendBytes(reply.data(), static_cast<int>(reply.size()));
	cs.receiveResponse(response);

	waitAtLeast(REUSE_LIMIT_PASSED);
	assertNewConnectionServes(cs, server, request);
}


void HTTPClientSessionTest::testServerKeepAliveTimeoutCountedFromPeekedResponse()
{
	// Longer than the announced timeout less half of it, shorter than the timeout itself.
	const Poco::Timespan REUSE_LIMIT_PASSED(0, 600000);
	const std::string reply("HTTP/1.1 200 OK\r\nConnection: Keep-Alive\r\nKeep-Alive: timeout=1\r\nContent-Length: 0\r\n\r\n");
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(KEEP_ALIVE_TEST_TIMEOUT);
	HTTPRequest request(HTTPRequest::HTTP_POST, "/", HTTPMessage::HTTP_1_1);
	request.setExpectContinue(true);
	request.setContentLength(0);
	HTTPResponse response;

	cs.sendRequest(request).flush();
	StreamSocket first = server.acceptConnection();
	receiveHeader(first);
	first.sendBytes(reply.data(), static_cast<int>(reply.size()));
	assertTrue (!cs.peekResponse(response));

	waitAtLeast(REUSE_LIMIT_PASSED);
	cs.receiveResponse(response);
	assertTrue (!cs.canReuse());
}


void HTTPClientSessionTest::testServerKeepAliveTimeoutLessOneSecond()
{
	// Longer than half of the announced timeout, shorter than the timeout less one second.
	const Poco::Timespan BEYOND_HALF_TIMEOUT(2, 300000);
	// Added to the first wait, longer than the timeout less one second, shorter than the timeout itself.
	const Poco::Timespan BEYOND_REUSE_LIMIT(0, 900000);
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(KEEP_ALIVE_TEST_TIMEOUT);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	StreamSocket first = answerWithKeepAlive(cs, server, request, "Keep-Alive: timeout=4\r\n");

	waitAtLeast(BEYOND_HALF_TIMEOUT);
	assertTrue (cs.canReuse());
	waitAtLeast(BEYOND_REUSE_LIMIT);
	assertTrue (!cs.canReuse());
}


void HTTPClientSessionTest::testSocketMovedOut()
{
	HTTPTestServer srv;
	HTTPClientSession session("127.0.0.1", srv.port());
	session.setKeepAlive(true);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/small", HTTPMessage::HTTP_1_1);
	session.sendRequest(request);
	HTTPResponse response;
	std::istream& rs = session.receiveResponse(response);
	std::ostringstream ostr;
	StreamCopier::copyStream(rs, ostr);
	assertTrue (ostr.str() == HTTPTestServer::SMALL_BODY);
	assertTrue (session.connected());

	const StreamSocket socket(std::move(session.socket()));
	assertTrue (!session.connected());
	try
	{
		session.sendRequest(request);
		fail("socket without SocketImpl - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
	session.reset();
	try
	{
		session.sendRequest(request);
		fail("socket without SocketImpl - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
	try
	{
		session.abort();
		fail("socket without SocketImpl - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
}


void HTTPClientSessionTest::testResetDropsIncompleteRequest()
{
	const std::string part("part");
	HTTPRequest request(HTTPRequest::HTTP_PUT, "/abandoned", HTTPMessage::HTTP_1_1);
	request.setContentLength(static_cast<std::streamsize>(part.size() + 1));
	assertRequestDropped(request, part, &HTTPClientSession::reset);
}


void HTTPClientSessionTest::testResetDropsCompleteRequest()
{
	HTTPRequest get(HTTPRequest::HTTP_GET, "/abandoned", HTTPMessage::HTTP_1_1);
	assertRequestDropped(get, "", &HTTPClientSession::reset);

	const std::string body("body");
	HTTPRequest post(HTTPRequest::HTTP_POST, "/abandoned", HTTPMessage::HTTP_1_1);
	post.setContentLength(static_cast<std::streamsize>(body.size()));
	assertRequestDropped(post, body, &HTTPClientSession::reset);
}


void HTTPClientSessionTest::testDestructorAfterResetSendsNothing()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	{
		HTTPClientSession cs("127.0.0.1", server.address().port());
		cs.setKeepAlive(true);
		HTTPRequest request(HTTPRequest::HTTP_GET, "/abandoned", HTTPMessage::HTTP_1_1);
		cs.sendRequest(request);
		cs.reset();
	}
	StreamSocket connection = server.acceptConnection();
	assertTrue (receiveUntilClosed(connection).empty());
	assertTrue (!server.poll(Poco::Timespan(), Socket::SELECT_READ));
}


void HTTPClientSessionTest::testAbortDropsRequest()
{
	HTTPRequest request(HTTPRequest::HTTP_GET, "/abandoned", HTTPMessage::HTTP_1_1);
	assertRequestDropped(request, "", &HTTPClientSession::abort);
}


void HTTPClientSessionTest::testAbortAfterServerResetDropsRequest()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/abandoned", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	StreamSocket first = server.acceptConnection();
	// Closing with a linger time of 0 resets the connection.
	first.setLinger(true, 0);
	first.close();
	assertTrue (cs.socket().poll(Poco::Timespan(5, 0), Socket::SELECT_READ));
	try
	{
		cs.abort();
	}
	catch (Poco::Exception&)
	{
		// The shutdown of a connection that the server has reset fails on some platforms.
	}
	assertTrue (!cs.connected());

	HTTPRequest next(HTTPRequest::HTTP_GET, "/next", HTTPMessage::HTTP_1_1);
	cs.sendRequest(next).flush();
	StreamSocket second = server.acceptConnection();
	assertTrue (receiveHeader(second).starts_with("GET /next "));
}


void HTTPClientSessionTest::testProxyTunnelDropsRequest()
{
	const Poco::Timespan TIMEOUT(5, 0);
	ServerSocket proxy(SocketAddress("127.0.0.1", 0));
	TunnelClientSession cs("www.somehost.com", HTTPSession::HTTP_PORT);
	cs.setProxy("127.0.0.1", proxy.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(TIMEOUT);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/abandoned", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request);
	cs.reset();
	StreamSocket first = proxy.acceptConnection();

	auto accepted = std::async(std::launch::async, [this, &proxy, &TIMEOUT]()
	{
		StreamSocket connection;
		if (proxy.poll(TIMEOUT, Socket::SELECT_READ))
		{
			connection = proxy.acceptConnection();
			receiveHeader(connection);
			const std::string established("HTTP/1.1 200 Connection established\r\n\r\n");
			connection.sendBytes(established.data(), static_cast<int>(established.size()));
		}
		return connection;
	});
	cs.proxyTunnel();
	StreamSocket tunnel = accepted.get();

	HTTPRequest next(HTTPRequest::HTTP_GET, "/next", HTTPMessage::HTTP_1_1);
	cs.sendRequest(next).flush();
	assertTrue (!proxy.poll(Poco::Timespan(), Socket::SELECT_READ));
	assertTrue (receiveHeader(tunnel).starts_with("GET http://www.somehost.com/next "));
}


void HTTPClientSessionTest::testResponseNotReceivedReconnects()
{
	for (const bool peeked: {false, true})
	{
		ServerSocket server(SocketAddress("127.0.0.1", 0));
		HTTPClientSession cs("127.0.0.1", server.address().port());
		cs.setKeepAlive(true);
		cs.setTimeout(Poco::Timespan(5, 0));
		HTTPRequest request(HTTPRequest::HTTP_GET, "/first", HTTPMessage::HTTP_1_1);
		cs.sendRequest(request).flush();
		StreamSocket first = server.acceptConnection();
		receiveHeader(first);
		const std::string stale("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nstale");
		first.sendBytes(stale.data(), static_cast<int>(stale.size()));
		HTTPResponse response;
		if (peeked) assertTrue (!cs.peekResponse(response));
		assertTrue (!cs.canReuse());

		HTTPRequest next(HTTPRequest::HTTP_GET, "/second", HTTPMessage::HTTP_1_1);
		assertNewConnectionServes(cs, server, next);
	}
}


void HTTPClientSessionTest::testPeekedResponseReceivedKeepsConnection()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.setTimeout(Poco::Timespan(5, 0));
	HTTPRequest request(HTTPRequest::HTTP_GET, "/first", HTTPMessage::HTTP_1_1);
	cs.sendRequest(request).flush();
	StreamSocket connection = server.acceptConnection();
	receiveHeader(connection);
	const std::string reply("HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n");
	connection.sendBytes(reply.data(), static_cast<int>(reply.size()));
	HTTPResponse response;
	assertTrue (!cs.peekResponse(response));
	cs.receiveResponse(response);

	HTTPRequest next(HTTPRequest::HTTP_GET, "/second", HTTPMessage::HTTP_1_1);
	cs.sendRequest(next).flush();
	assertTrue (!server.poll(Poco::Timespan(), Socket::SELECT_READ));
	assertTrue (receiveHeader(connection).starts_with("GET /second "));
}


void HTTPClientSessionTest::testResponseNotReceivedClosesAdoptedSocket()
{
	for (const bool keepAlive: {true, false})
	{
		ServerSocket server(SocketAddress("127.0.0.1", 0));
		StreamSocket socket(server.address());
		HTTPClientSession cs(socket);
		cs.setKeepAlive(keepAlive);
		cs.setTimeout(Poco::Timespan(5, 0));
		HTTPRequest request(HTTPRequest::HTTP_GET, "/first", HTTPMessage::HTTP_1_1);
		cs.sendRequest(request);
		StreamSocket first = server.acceptConnection();

		HTTPRequest next(HTTPRequest::HTTP_GET, "/second", HTTPMessage::HTTP_1_1);
		try
		{
			cs.sendRequest(next);
			failmsg("must throw NetException");
		}
		catch (Poco::Net::NetException& exc)
		{
			assertTrue (exc.message().find("has not been received") != std::string::npos);
		}
		assertTrue (!cs.connected());
		const std::string received = receiveUntilClosed(first);
		assertTrue (received.find("/first") != std::string::npos);
		assertTrue (received.find("/second") == std::string::npos);
	}
}


StreamSocket HTTPClientSessionTest::sendBodyUntilFailure(HTTPClientSession& session, ServerSocket& server)
{
	const Poco::Int64 contentLength = 64 * 1024 * 1024;
	HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
	request.setContentLength64(contentLength);
	std::ostream& body = session.sendRequest(request);
	StreamSocket peer = server.acceptConnection();
	const std::string chunk(64 * 1024, 'A');
	Poco::Int64 written = 0;
	while (body.good() && written < contentLength)
	{
		body.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
		written += static_cast<Poco::Int64>(chunk.size());
	}
	assertTrue (!body.good());
	return peer;
}


std::string HTTPClientSessionTest::receiveUntilClosed(StreamSocket& peer)
{
	peer.setReceiveTimeout(Poco::Timespan(5, 0));
	std::string received;
	char buffer[64 * 1024];
	try
	{
		int n = 0;
		while ((n = peer.receiveBytes(buffer, sizeof(buffer))) > 0)
			received.append(buffer, static_cast<std::size_t>(n));
	}
	catch (Poco::TimeoutException&)
	{
		failmsg("the client did not close the connection");
	}
	return received;
}


void HTTPClientSessionTest::assertBodyOnlyUntilClosed(StreamSocket& peer)
{
	const std::string received = receiveUntilClosed(peer);
	const std::size_t headerEnd = received.find("\r\n\r\n");
	assertTrue (headerEnd != std::string::npos);
	assertTrue (received.find_first_not_of('A', headerEnd + 4) == std::string::npos);
}


std::string HTTPClientSessionTest::sendWithShortWrite(const std::string& body)
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	ShortSendSession cs("127.0.0.1", server.address().port());
	cs.setTimeout(Poco::Timespan(5, 0));
	auto peer = std::async(std::launch::async, [&server]()
	{
		StreamSocket connection = server.acceptConnection();
		connection.setReceiveTimeout(Poco::Timespan(2, 0));
		std::string received;
		char buffer[1024];
		try
		{
			int n = 0;
			while ((n = connection.receiveBytes(buffer, sizeof(buffer))) > 0)
				received.append(buffer, static_cast<std::size_t>(n));
		}
		catch (Poco::TimeoutException&)
		{
		}
		try
		{
			// A response that the client would accept if it kept the connection.
			const std::string reply("HTTP/1.1 200 OK\r\nContent-Length: 0\r\n\r\n");
			connection.sendBytes(reply.data(), static_cast<int>(reply.size()));
		}
		catch (Poco::Exception&)
		{
		}
		return received;
	});
	HTTPRequest request(HTTPRequest::HTTP_POST, "/upload", HTTPMessage::HTTP_1_1);
	request.setContentLength(static_cast<std::streamsize>(body.size()));
	cs.sendRequest(request) << body;
	HTTPResponse response;
	try
	{
		cs.receiveResponse(response);
		failmsg("must throw NetException");
	}
	catch (Poco::Net::NetException& exc)
	{
		assertTrue (exc.message().find("Incomplete message write") != std::string::npos);
	}
	assertTrue (!cs.connected());
	const std::string received = peer.get();
	assertTrue (received.size() == static_cast<std::size_t>(cs.shortWriteLength()));
	const std::size_t headerEnd = received.find("\r\n\r\n");
	assertTrue (headerEnd != std::string::npos);
	assertTrue (received.starts_with("POST /"));
	assertTrue (received.find("POST /", 1) == std::string::npos);
	return received.substr(headerEnd + 4);
}


void HTTPClientSessionTest::assertRequestDropped(HTTPRequest& request, const std::string& body, CloseFunction close)
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	HTTPClientSession cs("127.0.0.1", server.address().port());
	cs.setKeepAlive(true);
	cs.sendRequest(request) << body;
	(cs.*close)();
	StreamSocket first = server.acceptConnection();
	assertTrue (receiveUntilClosed(first).empty());

	HTTPRequest next(HTTPRequest::HTTP_GET, "/next", HTTPMessage::HTTP_1_1);
	cs.sendRequest(next).flush();
	StreamSocket second = server.acceptConnection();
	assertTrue (receiveHeader(second).starts_with("GET /next "));
	assertTrue (!server.poll(Poco::Timespan(), Socket::SELECT_READ));
}


void HTTPClientSessionTest::setUp()
{
}


void HTTPClientSessionTest::tearDown()
{
}


CppUnit::Test* HTTPClientSessionTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HTTPClientSessionTest");

	CppUnit_addTest(pSuite, HTTPClientSessionTest, testGetSmall);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testGetSmallUnix);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testGetLarge);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testHead);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testPostSmallIdentity);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testPostLargeIdentity);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testPostSmallChunked);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testPostLargeChunked);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testKeepAlive);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testTrailer);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testProxy);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testProxyAuth);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testBypassProxy);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testExpectContinue);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testExpectContinueFail);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testProxyConfig);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testSetProxyProtocolValidation);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testSetProxyConfigValidation);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testProxySetters);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testProxyRequestPrefix);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testProxyNonTunnel);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testGlobalProxyConfig);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testGlobalProxyTunnel);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testBypassProxyExtended);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testResolvedAddress);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testSetResolvedAddressWhenConnectedThrows);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testResolvedAddressCleared);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testProxyIgnoresResolvedAddress);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testBypassedProxyUsesResolvedAddress);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testChunkedFramingErrorReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testInvalidRequestKeepsConnection);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testIncompleteFixedLengthResponse);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testCompleteFixedLengthResponse);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testFixedLengthResponseInPartsNonBlocking);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testUnreadFixedLengthResponseReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testUnreadBufferedFixedLengthResponseKeepsConnection);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testStrayResponseAfterBodyReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testServerCloseAfterResponseReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testUnreadChunkedResponseReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testMalformedUnreadChunkReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testUnreadCloseDelimitedResponseReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testUnreadChunkedTerminatorKeepsConnection);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testProxyTunnelIgnoresPreviousResponse);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testMalformedContentLengthResponse);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testDuplicateContentLengthResponse);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testDuplicateTransferEncodingResponse);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testContentLengthAndTransferEncodingResponse);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testNonChunkedTransferEncodingResponseReadsToClose);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testHeadResponseIgnoresFramingHeaders);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testConnectResponseIgnoresFramingHeaders);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testTimeoutAppliedToConnectedSocket);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testNonBlockingReceiveWithoutData);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testHeaderStreamWithoutData);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testHeaderStreamShortLine);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testResponseHeaderLineBufferBoundary);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testFailedBodySendReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testFailedBodySendClosesAdoptedSocket);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testIncompleteRequestBodyClosesAdoptedSocket);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testUnreadResponseBodyClosesAdoptedSocket);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testDataAfterResponseClosesAdoptedSocket);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testPeekResponseAfterFailedSendCloses);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testInterimResponsesSkipped);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testPeekResponseSkipsInterimResponses);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testPeekResponseRefusalAfterInterimResponse);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testSwitchingProtocolsResponseNotSkipped);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testInterimResponseWithoutFinalResponse);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testFailedBodySendNotRepeated);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testIncompleteRequestBodyReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testIncompleteRequestBodyWithoutResponseReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testShortRequestWriteClosesConnection);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testFailedChunkedHeaderSendThrows);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testExceptionLeavesOnlyItsChunkedRequestIncomplete);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testFailedReconnectIsNotRetried);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testServerKeepAliveTimeoutReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testServerKeepAliveTimeoutKeepsConnection);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testSessionKeepAliveTimeoutShorterThanServerReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testProxyTunnelIgnoresServerKeepAliveTimeout);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testServerKeepAliveTimeoutCountedFromResponse);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testServerKeepAliveTimeoutCountedFromPeekedResponse);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testServerKeepAliveTimeoutLessOneSecond);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testSocketMovedOut);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testResetDropsIncompleteRequest);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testResetDropsCompleteRequest);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testDestructorAfterResetSendsNothing);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testAbortDropsRequest);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testAbortAfterServerResetDropsRequest);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testProxyTunnelDropsRequest);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testResponseNotReceivedReconnects);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testPeekedResponseReceivedKeepsConnection);
	CppUnit_addTest(pSuite, HTTPClientSessionTest, testResponseNotReceivedClosesAdoptedSocket);

	return pSuite;
}
