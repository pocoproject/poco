//
// ApacheConnectorTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ApacheConnectorTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/HTTPCookie.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketStream.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Environment.h"
#include "Poco/Exception.h"
#include "Poco/File.h"
#include "Poco/FileStream.h"
#include "Poco/InflatingStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/Timespan.h"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <vector>


using Poco::Environment;
using Poco::File;
using Poco::FileInputStream;
using Poco::FileOutputStream;
using Poco::InflatingInputStream;
using Poco::InflatingStreamBuf;
using Poco::ProcessRunner;
using Poco::StreamCopier;
using Poco::Timespan;
using Poco::Net::HTTPClientSession;
using Poco::Net::HTTPCookie;
using Poco::Net::HTTPRequest;
using Poco::Net::HTTPResponse;
using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::SocketStream;
using Poco::Net::StreamSocket;


namespace {


const std::string LOCALHOST("127.0.0.1");
const std::string FILE_CONTENT(20000, 'f');
const Timespan RECEIVE_TIMEOUT(10, 0);


[[nodiscard]] std::string gunzip(const std::string& data)
{
	std::istringstream istr(data);
	InflatingInputStream inflater(istr, InflatingStreamBuf::STREAM_GZIP);
	std::string text;
	StreamCopier::copyToString(inflater, text);
	return text;
}


} // namespace


ApacheConnectorTest::ApacheConnectorTest(const std::string& name): CppUnit::TestCase(name)
{
}


ApacheConnectorTest::~ApacheConnectorTest() = default;


void ApacheConnectorTest::setUp()
{
	_directory.createDirectories();
	FileOutputStream(_directory.path() + "/file.txt") << FILE_CONTENT;
	Environment::set("POCO_TEST_DIRECTORY", _directory.path());
	startApache();
}


void ApacheConnectorTest::tearDown()
{
	_pApache.reset();
	const std::string log = readErrorLog();
	std::cout << log;

	// Leak reports do not count: mod_poco never deletes its handler factories.
	assertTrue (log.find("ERROR: AddressSanitizer") == std::string::npos);
	assertTrue (log.find("WARNING: ThreadSanitizer") == std::string::npos);
	assertTrue (log.find("runtime error:") == std::string::npos);
}


void ApacheConnectorTest::startApache()
{
	static constexpr int MAX_ATTEMPTS = 3;

	// Another process can take the port before Apache opens it.
	for (int attempt = 1; _pApache == nullptr; ++attempt)
	{
		_port = ServerSocket(SocketAddress(LOCALHOST, 0)).address().port();
		writeConfiguration();
		try
		{
			// Apache writes its PID file after it has opened the port.
			// Without NO_OUT, its messages about the configuration are visible.
			_pApache = std::make_unique<ProcessRunner>(
				POCO_APACHE2_HTTPD,
				ProcessRunner::Args{"-f", _directory.path() + "/httpd.conf", "-DFOREGROUND"},
				_directory.path() + "/httpd.pid",
				0);
		}
		catch (Poco::RuntimeException&)
		{
			if (attempt == MAX_ATTEMPTS) throw;
		}
	}
}


void ApacheConnectorTest::writeConfiguration() const
{
	const std::string modules(POCO_APACHE2_MODULES_DIR);
	FileOutputStream ostr(_directory.path() + "/httpd.conf");
	ostr
		<< "ServerRoot \"" << _directory.path() << "\"\n"
		<< "DocumentRoot \"" << _directory.path() << "\"\n"
		<< "ServerName localhost\n"
		<< "PidFile httpd.pid\n"
		<< "ErrorLog error.log\n"
		<< "LogLevel warn poco:debug\n"
		<< "KeepAliveTimeout 60\n"
		// Apache offers h2c in a Connection header of the first response.
		<< "Protocols h2c http/1.1\n"
		<< "Listen " << LOCALHOST << ':' << _port << '\n'
		<< "LoadModule mpm_event_module \"" << modules << "/mod_mpm_event.so\"\n"
		<< "LoadModule authz_core_module \"" << modules << "/mod_authz_core.so\"\n"
		<< "LoadModule cache_module \"" << modules << "/mod_cache.so\"\n"
		<< "LoadModule cache_disk_module \"" << modules << "/mod_cache_disk.so\"\n"
		<< "LoadModule deflate_module \"" << modules << "/mod_deflate.so\"\n";
	// Some distributions build this module into httpd.
	if (File(modules + "/mod_unixd.so").exists())
	{
		ostr << "LoadModule unixd_module \"" << modules << "/mod_unixd.so\"\n";
	}
	ostr
		<< "LoadModule poco_module \"" << POCO_TEST_MODULE << "\"\n"
		<< "StartServers 1\n"
		<< "ServerLimit 1\n"
		<< "ThreadsPerChild 25\n"
		<< "MaxRequestWorkers 25\n"
		<< "MinSpareThreads 1\n"
		<< "AddPocoRequestHandler TestHandlerFactory " << POCO_TEST_HANDLERS << " /test\n"
		// Two spaces do not register an empty path.
		<< "AddPocoRequestHandler URIHandlerFactory " << POCO_TEST_HANDLERS << "  /uri\t/test/uri /slash/\n"
		<< "CacheRoot \"" << _directory.path() << "\"\n"
		<< "CacheEnable disk /test/cached\n"
		<< "<Location /test/filtered>\n"
		<< "SetOutputFilter DEFLATE\n"
		<< "</Location>\n";
}


std::string ApacheConnectorTest::readErrorLog() const
{
	std::string log;
	const File file(_directory.path() + "/error.log");
	if (file.exists())
	{
		FileInputStream istr(file.path());
		StreamCopier::copyToString(istr, log);
	}
	return log;
}


std::string ApacheConnectorTest::sendRequest(
	HTTPClientSession& session,
	HTTPRequest& request,
	HTTPResponse& response,
	const std::string& body)
{
	if (!body.empty()) request.setContentLength(static_cast<std::streamsize>(body.size()));

	session.sendRequest(request) << body;
	std::string responseBody;
	StreamCopier::copyToString(session.receiveResponse(response), responseBody);
	return responseBody;
}


std::string ApacheConnectorTest::sendRequest(
	HTTPRequest& request,
	HTTPResponse& response,
	const std::string& body) const
{
	HTTPClientSession session(LOCALHOST, _port);
	return sendRequest(session, request, response, body);
}


void ApacheConnectorTest::requestFile(const std::string& method, const std::string& name, HTTPResponse& response) const
{
	HTTPRequest request(method, "/test/sendFile", HTTPRequest::HTTP_1_1);
	request.set("X-Content-Type", "text/plain");
	request.set("X-File", name);
	sendRequest(request, response);
}


void ApacheConnectorTest::checkClosed(HTTPClientSession& session)
{
	char buffer[1024];
	session.socket().setReceiveTimeout(RECEIVE_TIMEOUT);
	while (session.socket().receiveBytes(buffer, sizeof(buffer)) > 0)
	{
	}
}


void ApacheConnectorTest::checkContentType(
	const std::string& uri,
	const std::string& expectedBody,
	const std::string& encoding)
{
	static constexpr int REQUESTS = 10;

	const std::vector<std::string> contentTypes{
		"text/plain",
		"text/plain; charset=utf-8",
		"application/vnd.example.resource.collection+json; charset=utf-8; version=1"
	};

	for (const auto& contentType: contentTypes)
	{
		for (int i = 0; i < REQUESTS; ++i)
		{
			HTTPRequest request(HTTPRequest::HTTP_GET, uri, HTTPRequest::HTTP_1_1);
			request.set("Accept-Encoding", encoding);
			request.set("X-Content-Type", contentType);
			request.set("X-File", "file.txt");
			HTTPResponse response;
			std::string body = sendRequest(request, response);
			assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
			assertEqual (contentType, response.getContentType());
			assertEqual (encoding, response.get("Content-Encoding", "identity"));
			if (encoding == "gzip") body = gunzip(body);
			assertTrue (body == expectedBody);
		}
	}
}


void ApacheConnectorTest::testSendBufferContentType()
{
	checkContentType("/test/sendBuffer", "Hello, world!");
}


void ApacheConnectorTest::testSendContentType()
{
	checkContentType("/test/send", std::string(65536, 'x'));
}


void ApacheConnectorTest::testSendFileContentType()
{
	checkContentType("/test/sendFile", FILE_CONTENT);
}


void ApacheConnectorTest::testFilteredContentType()
{
	checkContentType("/test/filtered", FILE_CONTENT, "gzip");
}


void ApacheConnectorTest::testSendBufferLength()
{
	// The handler sets two wrong lengths.
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/bufferLength", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	assertEqual (std::string(30000, 'f'), sendRequest(request, response));
	assertTrue (response.getAll("Content-Length") == std::vector<std::string>{"30000"});
}


void ApacheConnectorTest::testSendMissingFile()
{
	HTTPResponse response;
	requestFile(HTTPRequest::HTTP_GET, "missing.txt", response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_INTERNAL_SERVER_ERROR);
	assertTrue (readErrorLog().find("File not found: " + _directory.path() + "/missing.txt") != std::string::npos);

	// This handler sends a response of its own.
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/missingFile", HTTPRequest::HTTP_1_1);
	assertEqual ("Hello, world!", sendRequest(request, response));
	assertTrue (response.getStatus() == HTTPResponse::HTTP_NOT_FOUND);
}


void ApacheConnectorTest::testSendDirectory()
{
	assertTrue (File(_directory.path() + "/directory").createDirectory());
	HTTPResponse response;
	requestFile(HTTPRequest::HTTP_GET, "directory", response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_INTERNAL_SERVER_ERROR);
	assertTrue (readErrorLog().find("Cannot open file: " + _directory.path() + "/directory") != std::string::npos);
}


void ApacheConnectorTest::testSendLargeFile()
{
	static constexpr File::FileSize SIZE = 5368709120; // 5 GiB, does not fit into 32 bits

	File file(_directory.path() + "/large.bin");
	assertTrue (file.createFile());
	file.setSize(SIZE);
	HTTPResponse response;
	requestFile(HTTPRequest::HTTP_HEAD, "large.bin", response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (response.getContentLength64() == static_cast<Poco::Int64>(SIZE));
}


void ApacheConnectorTest::testChunkedTransferEncoding()
{
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/chunked", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	assertEqual ("Hello, world!", sendRequest(request, response));
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
}


void ApacheConnectorTest::testResponseHeaders()
{
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/headers", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	sendRequest(request, response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_CREATED);
	assertEqual ("first value", response.get("X-Message", ""));

	std::vector<HTTPCookie> cookies;
	response.getCookies(cookies);
	assertTrue (cookies.size() == 2);
	assertEqual ("color=blue", cookies[0].toString());
	assertEqual ("size=large", cookies[1].toString());
}


void ApacheConnectorTest::testKeepAlive()
{
	HTTPClientSession session(LOCALHOST, _port);
	session.setKeepAlive(true);

	// The handler does not read this body.
	HTTPRequest postRequest(HTTPRequest::HTTP_POST, "/test/sendBuffer", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	assertEqual ("Hello, world!", sendRequest(session, postRequest, response, "unread body"));
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	const SocketAddress address = session.socket().address();

	for (const auto* uri: {"/test/send", "/test/chunked", "/test/bufferLength", "/test/sendBuffer"})
	{
		HTTPRequest request(HTTPRequest::HTTP_GET, uri, HTTPRequest::HTTP_1_1);
		sendRequest(session, request, response);
		assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
		assertTrue (session.socket().address() == address);
	}
}


void ApacheConnectorTest::testConnectionClose()
{
	HTTPClientSession session(LOCALHOST, _port);
	session.setKeepAlive(true);
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/close", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	assertEqual ("Hello, world!", sendRequest(session, request, response));
	checkClosed(session);
}


void ApacheConnectorTest::testContentLengthClosesConnection()
{
	HTTPClientSession session(LOCALHOST, _port);
	session.setKeepAlive(true);

	// The handler writes more than the length that it sets.
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/length", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	assertEqual (std::string(20000, 'f'), sendRequest(session, request, response));
	checkClosed(session);
}


void ApacheConnectorTest::testHandlerReceivesRequest()
{
	const std::string body(10000, 'b');
	HTTPRequest request(HTTPRequest::HTTP_POST, "/test/echo", HTTPRequest::HTTP_1_1);
	request.set("X-Message", "first value");
	HTTPResponse response;
	const std::string responseBody = sendRequest(request, response, body);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertEqual ("POST\nHTTP/1.1\nHTTP/1.1\nfirst value\n" + body, responseBody);
}


void ApacheConnectorTest::testRedirect()
{
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/redirect", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	assertEqual ("", sendRequest(request, response));
	assertTrue (response.getStatus() == HTTPResponse::HTTP_FOUND);
	assertEqual ("http://localhost/elsewhere", response.get("Location", ""));
	assertEqual ("first value", response.get("X-Message", ""));

	std::vector<HTTPCookie> cookies;
	response.getCookies(cookies);
	assertTrue (cookies.size() == 1);
	assertEqual ("color=blue", cookies[0].toString());
}


void ApacheConnectorTest::testRequireAuthentication()
{
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/authentication", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	assertEqual ("Hello, world!", sendRequest(request, response));
	assertTrue (response.getStatus() == HTTPResponse::HTTP_UNAUTHORIZED);
	assertEqual ("Basic realm=\"test \\\"realm\\\"\"", response.get("WWW-Authenticate", ""));
}


void ApacheConnectorTest::testHandlerException()
{
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/exception", HTTPRequest::HTTP_1_1);
	HTTPResponse response;
	sendRequest(request, response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_INTERNAL_SERVER_ERROR);
	assertTrue (readErrorLog().find("the handler has failed") != std::string::npos);
}


void ApacheConnectorTest::testExceptionInShortResponse()
{
	// Apache has not sent the headers yet.
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/echo", HTTPRequest::HTTP_1_1);
	request.set("X-Message", "first value");
	request.set("X-Exception", "failed in a short response");
	HTTPResponse response;
	const std::string body = sendRequest(request, response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_INTERNAL_SERVER_ERROR);
	assertTrue (body.find("first value") == std::string::npos);
	assertTrue (readErrorLog().find("failed in a short response") != std::string::npos);
}


void ApacheConnectorTest::testExceptionInLongResponse()
{
	StreamSocket socket(SocketAddress(LOCALHOST, _port));
	socket.setReceiveTimeout(RECEIVE_TIMEOUT);
	SocketStream stream(socket);
	stream << "GET /test/send HTTP/1.1\r\nHost: localhost\r\nX-Exception: failed in a long response\r\n\r\n" << std::flush;
	std::string response;
	StreamCopier::copyToString(stream, response);
	assertTrue (stream.eof());
	assertTrue (response.starts_with("HTTP/1.1 200 OK\r\n"));
	assertTrue (std::count(response.begin(), response.end(), 'x') >= 65536);
	// Without the last chunk, the client can detect that the body is incomplete.
	assertTrue (response.find("Transfer-Encoding: chunked\r\n") != std::string::npos);
	assertTrue (!response.ends_with("\r\n0\r\n\r\n"));
	assertTrue (readErrorLog().find("failed in a long response") != std::string::npos);
}


void ApacheConnectorTest::testExceptionInCachedResponse()
{
	// Apache sends the headers of the long response before the handler fails.
	for (const std::size_t length: {10, 65536})
	{
		HTTPRequest request(HTTPRequest::HTTP_GET, "/test/cached/" + std::to_string(length), HTTPRequest::HTTP_1_1);
		request.set("X-Length", std::to_string(length));
		request.set("X-Message", "first");
		request.set("X-Exception", "failed in a cached response");
		HTTPResponse response;
		sendRequest(request, response);
		assertTrue ((response.getStatus() == HTTPResponse::HTTP_INTERNAL_SERVER_ERROR) == (length == 10));

		request.erase("X-Exception");
		for (const std::string message: {"second", "third"})
		{
			// Apache answers the last request from its cache.
			request.set("X-Message", message);
			assertEqual ("second" + std::string(length, 'x'), sendRequest(request, response));
			assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
		}
	}
}


void ApacheConnectorTest::testExceptionAfterResponse()
{
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/sendBuffer", HTTPRequest::HTTP_1_1);
	request.set("X-Exception", "failed after the response");
	HTTPResponse response;
	assertEqual ("Hello, world!", sendRequest(request, response));
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (readErrorLog().find("failed after the response") != std::string::npos);
}


void ApacheConnectorTest::testHandlerPaths()
{
	for (const std::string uri: {"/uri", "/uri/", "/uri/x?y=/../z", "/%75ri", "/test/../uri/x", "/test/uri", "/test/uri/x", "/slash/", "/slash/x"})
	{
		HTTPRequest request(HTTPRequest::HTTP_GET, uri, HTTPRequest::HTTP_1_1);
		HTTPResponse response;
		assertEqual (uri, sendRequest(request, response));
		assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	}
}


void ApacheConnectorTest::testUnhandledURI()
{
	for (const auto* uri: {"/", "/other", "/ur", "/uris", "/uri.html", "/uri/../other", "/slash"})
	{
		HTTPRequest request(HTTPRequest::HTTP_GET, uri, HTTPRequest::HTTP_1_1);
		HTTPResponse response;
		sendRequest(request, response);
		assertTrue (response.getStatus() == HTTPResponse::HTTP_NOT_FOUND);
	}
}


void ApacheConnectorTest::testLogMessage()
{
	const std::string message("100% done");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/test/log", HTTPRequest::HTTP_1_1);
	request.set("X-Message", message);
	HTTPResponse response;
	sendRequest(request, response);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);

	const std::string log = readErrorLog();
	assertTrue (log.find("[poco:error]") != std::string::npos);
	assertTrue (log.find(message) != std::string::npos);
	assertTrue (log.find("TestHandlers.cpp(") != std::string::npos);
	assertTrue (log.find("debug message") != std::string::npos);
	// The configuration has LogLevel poco:debug.
	assertTrue (log.find("trace message") == std::string::npos);
}


CppUnit::Test* ApacheConnectorTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ApacheConnectorTest");

	CppUnit_addTest(pSuite, ApacheConnectorTest, testSendBufferContentType);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testSendContentType);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testSendFileContentType);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testFilteredContentType);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testSendBufferLength);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testSendMissingFile);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testSendDirectory);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testSendLargeFile);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testChunkedTransferEncoding);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testResponseHeaders);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testKeepAlive);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testConnectionClose);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testContentLengthClosesConnection);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testHandlerReceivesRequest);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testRedirect);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testRequireAuthentication);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testHandlerException);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testExceptionInShortResponse);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testExceptionInLongResponse);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testExceptionInCachedResponse);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testExceptionAfterResponse);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testHandlerPaths);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testUnhandledURI);
	CppUnit_addTest(pSuite, ApacheConnectorTest, testLogMessage);

	return pSuite;
}
