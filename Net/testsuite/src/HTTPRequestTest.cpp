//
// HTTPRequestTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "HTTPRequestTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/NetException.h"
#include <sstream>
#include <string>


using Poco::Net::HTTPRequest;
using Poco::Net::HTTPMessage;
using Poco::Net::MessageException;
using Poco::Net::NameValueCollection;


HTTPRequestTest::HTTPRequestTest(const std::string& name): CppUnit::TestCase(name)
{
}


HTTPRequestTest::~HTTPRequestTest() = default;


void HTTPRequestTest::testWrite1()
{
	HTTPRequest request;
	std::ostringstream ostr;
	request.write(ostr);
	std::string s = ostr.str();
	assertTrue (s == "GET / HTTP/1.0\r\n\r\n");
}


void HTTPRequestTest::testWrite2()
{
	HTTPRequest request(HTTPRequest::HTTP_HEAD, "/index.html", HTTPMessage::HTTP_1_1);
	request.setHost("localhost", 80);
	request.setKeepAlive(true);
	request.set("User-Agent", "Poco");
	std::ostringstream ostr;
	request.write(ostr);
	std::string s = ostr.str();
	assertTrue (s == "HEAD /index.html HTTP/1.1\r\nHost: localhost\r\nConnection: Keep-Alive\r\nUser-Agent: Poco\r\n\r\n");
}


void HTTPRequestTest::testWrite3()
{
	HTTPRequest request(HTTPRequest::HTTP_POST, "/test.cgi", HTTPMessage::HTTP_1_1);
	request.setHost("localhost", 8000);
	request.setKeepAlive(false);
	request.set("User-Agent", "Poco");
	request.setContentLength(100);
	request.setContentType("text/plain");
	std::ostringstream ostr;
	request.write(ostr);
	std::string s = ostr.str();
	assertTrue (s == "POST /test.cgi HTTP/1.1\r\nHost: localhost:8000\r\nConnection: Close\r\nUser-Agent: Poco\r\nContent-Length: 100\r\nContent-Type: text/plain\r\n\r\n");
}


void HTTPRequestTest::testWrite4()
{
	HTTPRequest request(HTTPRequest::HTTP_HEAD, "/index.html", HTTPMessage::HTTP_1_1);
	request.setHost("fe80::1", 88);
	request.setKeepAlive(true);
	request.set("User-Agent", "Poco");
	std::ostringstream ostr;
	request.write(ostr);
	std::string s = ostr.str();
	assertTrue (s == "HEAD /index.html HTTP/1.1\r\nHost: [fe80::1]:88\r\nConnection: Keep-Alive\r\nUser-Agent: Poco\r\n\r\n");
}


void HTTPRequestTest::testRead1()
{
	std::string s("GET / HTTP/1.0\r\n\r\n");
	std::istringstream istr(s);
	HTTPRequest request;
	request.read(istr);
	assertTrue (request.getMethod() == HTTPRequest::HTTP_GET);
	assertTrue (request.getURI() == "/");
	assertTrue (request.getVersion() == HTTPMessage::HTTP_1_0);
	assertTrue (request.empty());
	assertTrue (istr.get() == -1);
}


void HTTPRequestTest::testRead2()
{
	std::string s("HEAD /index.html HTTP/1.1\r\nConnection: Keep-Alive\r\nHost: localhost\r\nUser-Agent: Poco\r\n\r\n");
	std::istringstream istr(s);
	HTTPRequest request;
	request.read(istr);
	assertTrue (request.getMethod() == HTTPRequest::HTTP_HEAD);
	assertTrue (request.getURI() == "/index.html");
	assertTrue (request.getVersion() == HTTPMessage::HTTP_1_1);
	assertTrue (request.size() == 3);
	assertTrue (request["Connection"] == "Keep-Alive");
	assertTrue (request["Host"] == "localhost");
	assertTrue (request["User-Agent"] == "Poco");
	assertTrue (istr.get() == -1);
}


void HTTPRequestTest::testRead3()
{
	std::string s("POST /test.cgi HTTP/1.1\r\nConnection: Close\r\nContent-Length: 100\r\nContent-Type: text/plain\r\nHost: localhost:8000\r\nUser-Agent: Poco\r\n\r\n");
	std::istringstream istr(s);
	HTTPRequest request;
	request.read(istr);
	assertTrue (request.getMethod() == HTTPRequest::HTTP_POST);
	assertTrue (request.getURI() == "/test.cgi");
	assertTrue (request.getVersion() == HTTPMessage::HTTP_1_1);
	assertTrue (request.size() == 5);
	assertTrue (request["Connection"] == "Close");
	assertTrue (request["Host"] == "localhost:8000");
	assertTrue (request["User-Agent"] == "Poco");
	assertTrue (request.getContentType() == "text/plain");
	assertTrue (request.getContentLength() == 100);
	assertTrue (istr.get() == -1);
}


void HTTPRequestTest::testRead4()
{
	std::string s("POST /test.cgi HTTP/1.1\r\nConnection: Close\r\nContent-Length:   100  \r\nContent-Type: text/plain\r\nHost: localhost:8000\r\nUser-Agent: Poco\r\n\r\n");
	std::istringstream istr(s);
	HTTPRequest request;
	request.read(istr);
	assertTrue (request.getMethod() == HTTPRequest::HTTP_POST);
	assertTrue (request.getURI() == "/test.cgi");
	assertTrue (request.getVersion() == HTTPMessage::HTTP_1_1);
	assertTrue (request.size() == 5);
	assertTrue (request["Connection"] == "Close");
	assertTrue (request["Host"] == "localhost:8000");
	assertTrue (request["User-Agent"] == "Poco");
	assertTrue (request.getContentType() == "text/plain");
	assertTrue (request.getContentLength() == 100);
	assertTrue (istr.get() == -1);
}


void HTTPRequestTest::testInvalid1()
{
	std::string s(256, 'x');
	std::istringstream istr(s);
	HTTPRequest request;
	try
	{
		request.read(istr);
		fail("inavalid request - must throw");
	}
	catch (MessageException&)
	{
	}
}


void HTTPRequestTest::testInvalid2()
{
	std::string s("GET ");
	s.append(8000, 'x');
	s.append("HTTP/1.0");
	std::istringstream istr(s);
	HTTPRequest request;
	try
	{
		request.read(istr);
		fail("inavalid request - must throw");
	}
	catch (MessageException&)
	{
	}
}


void HTTPRequestTest::testInvalid3()
{
	std::string s("GET / HTTP/1.10");
	std::istringstream istr(s);
	HTTPRequest request;
	try
	{
		request.read(istr);
		fail("inavalid request - must throw");
	}
	catch (MessageException&)
	{
	}
}


void HTTPRequestTest::testInvalidControlCharacter()
{
	using namespace std::string_literals;
	for (const std::string& s: {"GET /a\x01/ HTTP/1.1\r\n\r\n"s, "GET / HTTP/1.\x01\r\n\r\n"s, "GE\x01T / HTTP/1.1\r\n\r\n"s,
		"GET / HTTP/1.1\r\nX-Probe: a\x01" "b\r\n\r\n"s, "GET / HTTP/1.1\r\nX-Probe: a\0b\r\n\r\n"s})
	{
		std::istringstream istr(s);
		HTTPRequest request;
		try
		{
			request.read(istr);
			fail("control character in request line or header field - must throw");
		}
		catch (MessageException&)
		{
		}
	}

	std::istringstream istr("GET / HTTP/1.1\r\nX-Probe: a\tb \xC3\xA9\r\n\r\n");
	HTTPRequest request;
	request.read(istr);
	assertEqual ("a\tb \xC3\xA9", request.get("X-Probe"));
}


void HTTPRequestTest::testLineEnds()
{
	const std::string fields("Host: x\r\nContent-Length: 5\r\n");
	const std::string refused[] = {
		// a request line without URI or version
		"GET\r\n" + fields + "\r\n", "GET \r\n/ HTTP/1.1\r\n" + fields + "\r\n",
		"GET /\r\n" + fields + "\r\n", "GET / \r\nHTTP/1.1\r\n" + fields + "\r\n",
		"GET\n/ HTTP/1.1\n\n", "GET /\nHTTP/1.1\n\n",
		// a CR without LF
		"\rGET / HTTP/1.1\r\n" + fields + "\r\n", "GET\r/ HTTP/1.1\r\n" + fields + "\r\n",
		"GET / \rHTTP/1.1\r\n" + fields + "\r\n", "GET / HTTP/1.1\r" + fields + "\r\n",
		"GET / HTTP/1.1 \rx\r\n" + fields + "\r\n", "GET / HTTP/1.1\r",
		"GET / HTTP/1.1\r\n" + fields + "\rX: y\r\n\r\n", "GET / HTTP/1.1\r\n\r" + fields + "\r\n"};
	for (const std::string& s: refused)
	{
		std::istringstream istr(s);
		HTTPRequest request;
		try
		{
			request.read(istr);
			failmsg(s);
		}
		catch (MessageException&)
		{
		}
	}

	const std::string accepted[] = {
		"GET / HTTP/1.1\r\n" + fields + "\r\n", "\r\nGET / HTTP/1.1\r\n" + fields + "\r\n",
		" GET \t /  HTTP/1.1 \r\n" + fields + "\r\n", "GET / HTTP/1.1 x\r\n" + fields + "\r\n",
		"GET / HTTP/1.1\nHost: x\nContent-Length: 5\n\n",
		// the end of the stream ends the header
		"GET / HTTP/1.1\r\n" + fields + "\r", "GET / HTTP/1.1\r\n" + fields};
	for (const std::string& s: accepted)
	{
		std::istringstream istr(s);
		HTTPRequest request;
		request.read(istr);
		assertEqual ("GET", request.getMethod());
		assertEqual ("/", request.getURI());
		assertEqual ("HTTP/1.1", request.getVersion());
		assertTrue (request.getContentLength() == 5);
	}
}


void HTTPRequestTest::testCookiesNotDecoded()
{
	HTTPRequest request;
	request.set("Cookie", "name==?UTF-8?Q?a?=; filename=\"=?UTF-8?B?w6Q=?=\"");
	NameValueCollection cookies;
	request.getCookies(cookies);
	assertEqual ("=?UTF-8?Q?a?=", cookies["name"]);
	assertEqual ("=?UTF-8?B?w6Q=?=", cookies["filename"]);
}


void HTTPRequestTest::testReadNoAutoDecode()
{
	std::istringstream istr(
		"GET / HTTP/1.1\r\n"
		"Host: localhost\r\n"
		"Cookie: sid==?UTF-8?Q?abc?=\r\n"
		"X-Token: =?UTF-8?Q?abc?=\r\n"
		"\r\n");
	HTTPRequest request;
	assertTrue (!request.getAutoDecode());
	request.read(istr);
	assertEqual ("sid==?UTF-8?Q?abc?=", request.get("Cookie"));
	NameValueCollection cookies;
	request.getCookies(cookies);
	assertEqual ("=?UTF-8?Q?abc?=", cookies["sid"]);
	assertEqual ("=?UTF-8?Q?abc?=", request.get("X-Token"));
	assertEqual ("abc", request.getDecoded("X-Token"));
}


void HTTPRequestTest::testCookies()
{
	HTTPRequest request1;
	NameValueCollection cookies1;
	cookies1.add("cookie1", "value1");
	request1.setCookies(cookies1);
	assertTrue (request1["Cookie"] == "cookie1=value1");

	HTTPRequest request2;
	NameValueCollection cookies2;
	cookies2.add("cookie2", "value2");
	cookies2.add("cookie3", "value3");
	request2.setCookies(cookies2);
	assertTrue (request2["Cookie"] == "cookie2=value2; cookie3=value3");

	request1.setCookies(cookies2);
	NameValueCollection cookies3;
	request1.getCookies(cookies3);
	assertTrue (cookies3.size() == 3);
	assertTrue (cookies3["cookie1"] == "value1");
	assertTrue (cookies3["cookie2"] == "value2");
	assertTrue (cookies3["cookie3"] == "value3");

	HTTPRequest request3;
	request3.add("Cookie", "cookie1=value1");
	request3.add("cookie", "cookie2=value2");
	NameValueCollection cookies4;
	request3.getCookies(cookies4);
	assertTrue (cookies4.size() == 2);
	assertTrue (cookies4["cookie1"] == "value1");
	assertTrue (cookies4["cookie2"] == "value2");
}


void HTTPRequestTest::testTooManyCookies()
{
	std::string cookie = "c0=v";
	for (int i = 1; i < 500; ++i)
	{
		cookie.append("; c");
		cookie.append(std::to_string(i));
		cookie.append("=v");
	}
	HTTPRequest request;
	request.add("Cookie", cookie);
	request.add("Cookie", cookie);
	NameValueCollection cookies;
	request.getCookies(cookies);
	assertTrue (cookies.size() == 1000);

	request.add("Cookie", "c500=v");
	try
	{
		NameValueCollection tooMany;
		request.getCookies(tooMany);
		fail("more than 1000 cookies - must throw");
	}
	catch (MessageException&)
	{
	}
}


void HTTPRequestTest::testWriteInvalid()
{
	HTTPRequest invalidURI(HTTPRequest::HTTP_GET, "/a\r\nX-Injected: 1", HTTPMessage::HTTP_1_1);
	HTTPRequest spaceInURI(HTTPRequest::HTTP_GET, "/a HTTP/1.1", HTTPMessage::HTTP_1_1);
	HTTPRequest invalidMethod("GE\x01T", "/", HTTPMessage::HTTP_1_1);
	HTTPRequest spaceInMethod("GET /admin HTTP/1.1", "/", HTTPMessage::HTTP_1_1);
	HTTPRequest emptyMethod("", "/", HTTPMessage::HTTP_1_1);
	HTTPRequest emptyURI(HTTPRequest::HTTP_GET, "", HTTPMessage::HTTP_1_1);
	HTTPRequest spaceInVersion(HTTPRequest::HTTP_GET, "/", "HTTP/1.1 X");
	HTTPRequest invalidField(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	invalidField.set("X-Field", "a\r\nX-Injected: 1");
	HTTPRequest foldedField(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	foldedField.set("X-Field", "a\r\n b");
	HTTPRequest invalidVersion(HTTPRequest::HTTP_GET, "/", "HTTP/1.1\r\nX-Injected: 1");
	HTTPRequest invalidName(HTTPRequest::HTTP_GET, "/", HTTPMessage::HTTP_1_1);
	invalidName.set("Na(me)", "value");
	for (const HTTPRequest* pRequest: {&invalidURI, &spaceInURI, &invalidMethod, &spaceInMethod, &emptyMethod, &emptyURI, &spaceInVersion, &invalidField, &foldedField, &invalidVersion, &invalidName})
	{
		std::ostringstream ostr;
		try
		{
			pRequest->write(ostr);
			fail("invalid request must throw");
		}
		catch (MessageException&)
		{
		}
		assertTrue (ostr.str().empty());
	}

	HTTPRequest customMethod("M-SEARCH", "/caf\xC3\xA9", HTTPMessage::HTTP_1_1);
	std::ostringstream ostr;
	customMethod.write(ostr);
	assertTrue (ostr.str() == "M-SEARCH /caf\xC3\xA9 HTTP/1.1\r\n\r\n");
}


void HTTPRequestTest::testWhiteSpaceLimit()
{
	const std::string padding(20000, ' ');
	const std::string requests[] = {
		std::string(20000, '\n') + "GET / HTTP/1.1\r\n\r\n",
		"GET" + padding + "/ HTTP/1.1\r\n\r\n",
		"GET /" + padding + "HTTP/1.1\r\n\r\n",
		"GET / HTTP/1.1" + padding + "\r\n\r\n",
		"GET / HTTP/1.1\r\nHost: test\r\n\r" + padding + "\n"
	};
	for (const auto& s: requests)
	{
		std::istringstream istr(s);
		HTTPRequest request;
		try
		{
			request.read(istr);
			fail("request header of unlimited length - must throw");
		}
		catch (MessageException&)
		{
		}
	}

	std::istringstream strict("GET / HTTP/1.1\r\nX:" + padding + "a\r\n\r\n");
	HTTPRequest strictRequest;
	strictRequest.setStrictParsing(true);
	try
	{
		strictRequest.read(strict);
		fail("white space of unlimited length after a colon - must throw");
	}
	catch (MessageException&)
	{
	}

	std::istringstream istr("GET" + std::string(1000, ' ') + "/ HTTP/1.1\r\nHost: test\r\n\r\n");
	HTTPRequest request;
	request.read(istr);
	assertTrue (request.getMethod() == HTTPRequest::HTTP_GET);
	assertTrue (request.getURI() == "/");
	assertTrue (request.getHost() == "test");
}


void HTTPRequestTest::setUp()
{
}


void HTTPRequestTest::tearDown()
{
}


CppUnit::Test* HTTPRequestTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HTTPRequestTest");

	CppUnit_addTest(pSuite, HTTPRequestTest, testWrite1);
	CppUnit_addTest(pSuite, HTTPRequestTest, testWrite2);
	CppUnit_addTest(pSuite, HTTPRequestTest, testWrite3);
	CppUnit_addTest(pSuite, HTTPRequestTest, testWrite4);
	CppUnit_addTest(pSuite, HTTPRequestTest, testRead1);
	CppUnit_addTest(pSuite, HTTPRequestTest, testRead2);
	CppUnit_addTest(pSuite, HTTPRequestTest, testRead3);
	CppUnit_addTest(pSuite, HTTPRequestTest, testRead4);
	CppUnit_addTest(pSuite, HTTPRequestTest, testInvalid1);
	CppUnit_addTest(pSuite, HTTPRequestTest, testInvalid2);
	CppUnit_addTest(pSuite, HTTPRequestTest, testInvalid3);
	CppUnit_addTest(pSuite, HTTPRequestTest, testInvalidControlCharacter);
	CppUnit_addTest(pSuite, HTTPRequestTest, testLineEnds);
	CppUnit_addTest(pSuite, HTTPRequestTest, testCookies);
	CppUnit_addTest(pSuite, HTTPRequestTest, testCookiesNotDecoded);
	CppUnit_addTest(pSuite, HTTPRequestTest, testReadNoAutoDecode);
	CppUnit_addTest(pSuite, HTTPRequestTest, testTooManyCookies);
	CppUnit_addTest(pSuite, HTTPRequestTest, testWriteInvalid);
	CppUnit_addTest(pSuite, HTTPRequestTest, testWhiteSpaceLimit);

	return pSuite;
}
