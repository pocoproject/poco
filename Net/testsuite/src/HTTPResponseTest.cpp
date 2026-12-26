//
// HTTPResponseTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "HTTPResponseTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPCookie.h"
#include "Poco/Net/NetException.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include <optional>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>


using Poco::Net::HTTPResponse;
using Poco::Net::HTTPMessage;
using Poco::Net::HTTPCookie;
using Poco::Net::MessageException;
using Poco::Timestamp;


HTTPResponseTest::HTTPResponseTest(const std::string& name): CppUnit::TestCase(name)
{
}


HTTPResponseTest::~HTTPResponseTest() = default;


void HTTPResponseTest::testWrite1()
{
	HTTPResponse response;
	std::ostringstream ostr;
	response.write(ostr);
	std::string s = ostr.str();
	assertTrue (s == "HTTP/1.0 200 OK\r\n\r\n");
}


void HTTPResponseTest::testWrite2()
{
	HTTPResponse response(HTTPMessage::HTTP_1_1, HTTPResponse::HTTP_MOVED_PERMANENTLY);
	response.set("Location", "http://www.appinf.com/index.html");
	response.set("Server", "Poco/1.0");
	std::ostringstream ostr;
	response.write(ostr);
	std::string s = ostr.str();
	assertTrue (s == "HTTP/1.1 301 Moved Permanently\r\nLocation: http://www.appinf.com/index.html\r\nServer: Poco/1.0\r\n\r\n");
}


void HTTPResponseTest::testRead1()
{
	std::string s("HTTP/1.1 500 Internal Server Error\r\n\r\n");
	std::istringstream istr(s);
	HTTPResponse response;
	response.read(istr);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_INTERNAL_SERVER_ERROR);
	assertTrue (response.getReason() == "Internal Server Error");
	assertTrue (response.getVersion() == HTTPMessage::HTTP_1_1);
	assertTrue (response.empty());
	assertTrue (istr.get() == -1);
}


void HTTPResponseTest::testRead2()
{
	std::string s("HTTP/1.0 301 Moved Permanently\r\nLocation: http://www.appinf.com/index.html\r\nServer: Poco/1.0\r\n\r\n");
	std::istringstream istr(s);
	HTTPResponse response;
	response.read(istr);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_MOVED_PERMANENTLY);
	assertTrue (response.getReason() == "Moved Permanently");
	assertTrue (response.getVersion() == HTTPMessage::HTTP_1_0);
	assertTrue (response.size() == 2);
	assertTrue (response["Location"] == "http://www.appinf.com/index.html");
	assertTrue (response["Server"] == "Poco/1.0");
	assertTrue (istr.get() == -1);
}


void HTTPResponseTest::testRead3()
{
	std::string s("HTTP/1.1 200 \r\nContent-Length: 0\r\n\r\n");
	std::istringstream istr(s);
	HTTPResponse response;
	response.read(istr);
	assertTrue (response.getVersion() == HTTPMessage::HTTP_1_1);
	assertTrue (response.getStatus() == HTTPResponse::HTTP_OK);
	assertTrue (response.getReason() == "");
	assertTrue (response.size() == 1);
	assertTrue (response.getContentLength() == 0);
	assertTrue (istr.get() == -1);
}


void HTTPResponseTest::testReadNoAutoDecode()
{
	std::istringstream istr(
		"HTTP/1.1 200 OK\r\n"
		"X-Token: =?UTF-8?Q?abc?=\r\n"
		"\r\n");
	HTTPResponse response;
	assertTrue (!response.getAutoDecode());
	response.read(istr);
	assertEqual ("=?UTF-8?Q?abc?=", response.get("X-Token"));
	assertEqual ("abc", response.getDecoded("X-Token"));
}


void HTTPResponseTest::testInvalid1()
{
	std::string s(256, 'x');
	std::istringstream istr(s);
	HTTPResponse response;
	try
	{
		response.read(istr);
		fail("inavalid response - must throw");
	}
	catch (MessageException&)
	{
	}
}


void HTTPResponseTest::testInvalid2()
{
	std::string s("HTTP/1.1 200 ");
	s.append(1000, 'x');
	s.append("\r\n\r\n");
	std::istringstream istr(s);
	HTTPResponse response;
	try
	{
		response.read(istr);
		fail("inavalid response - must throw");
	}
	catch (MessageException&)
	{
	}
}


void HTTPResponseTest::testInvalid3()
{
	std::string s("HTTP/1.0 ");
	s.append(8000, 'x');
	s.append("\r\n\r\n");
	std::istringstream istr(s);
	HTTPResponse response;
	try
	{
		response.read(istr);
		fail("inavalid response - must throw");
	}
	catch (MessageException&)
	{
	}
}


void HTTPResponseTest::testInvalidControlCharacter()
{
	using namespace std::string_literals;
	for (const std::string& s: {"HTTP/1.\x01 200 OK\r\n\r\n"s, "HTTP/1.1 200 O\x01K\r\n\r\n"s,
		"HTTP/1.1 200 OK\r\nX-Probe: a\x01" "b\r\n\r\n"s, "HTTP/1.1 200 OK\r\nX-Probe: a\0b\r\n\r\n"s})
	{
		std::istringstream istr(s);
		HTTPResponse response;
		try
		{
			response.read(istr);
			fail("control character in version, reason phrase or header field - must throw");
		}
		catch (MessageException&)
		{
		}
	}

	std::istringstream istr("HTTP/1.1 200 O\tK\r\nX-Probe: a\tb \xC3\xA9\r\n\r\n");
	HTTPResponse response;
	response.read(istr);
	assertEqual ("O\tK", response.getReason());
	assertEqual ("a\tb \xC3\xA9", response.get("X-Probe"));
}


void HTTPResponseTest::testHeaderEnd()
{
	using namespace std::string_literals;
	const std::string head("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n");
	std::istringstream refused(head + "\rX: y\r\n\r\nhello");
	HTTPResponse response;
	try
	{
		response.read(refused);
		fail("CR without LF at the start of a header line - must throw");
	}
	catch (MessageException&)
	{
	}

	for (const std::string& end: {"\r\n"s, "\n"s})
	{
		std::istringstream istr(head + end + "hello");
		response.read(istr);
		assertTrue (response.getContentLength() == 5);
		std::string body;
		istr >> body;
		assertEqual ("hello", body);
	}
	std::istringstream unterminated(head + "\r");
	response.read(unterminated);
	assertTrue (response.getContentLength() == 5);
}


void HTTPResponseTest::testNonNumericStatus()
{
	std::istringstream istr("HTTP/1.1 abc OK\r\n\r\n");
	HTTPResponse response;
	try
	{
		response.read(istr);
		fail("non-numeric status - must throw");
	}
	catch (MessageException& exc)
	{
		assertTrue (exc.displayText().find("abc") != std::string::npos);
	}
}


void HTTPResponseTest::testStatusNotThreeDigits()
{
	const std::string statuses[] = {"-1", "+20", "2,0", "20"};
	for (const auto& status: statuses)
	{
		std::istringstream istr("HTTP/1.1 " + status + " OK\r\n\r\n");
		HTTPResponse response;
		try
		{
			response.read(istr);
			fail("status " + status + " - must throw");
		}
		catch (MessageException&)
		{
		}
	}
}


void HTTPResponseTest::testStatusBelow100()
{
	const std::string statuses[] = {"000", "099"};
	for (const auto& status: statuses)
	{
		std::istringstream istr("HTTP/1.1 " + status + " OK\r\n\r\n");
		HTTPResponse response;
		try
		{
			response.read(istr);
			fail("status " + status + " - must throw");
		}
		catch (MessageException&)
		{
		}
	}
}


void HTTPResponseTest::testStatusWithoutEnumerator()
{
	// A status code that HTTPStatus has no enumerator for, such as 520 or 999,
	// is read, stored, copied and written as it is.
	const std::pair<std::string, int> statuses[] = {{"512", 512}, {"520", 520}, {"599", 599}, {"999", 999}};
	for (const auto& [text, code]: statuses)
	{
		const std::string message = "HTTP/1.1 " + text + " Unknown\r\n\r\n";
		std::istringstream istr(message);
		HTTPResponse response;
		response.read(istr);
		assertEqual (code, static_cast<int>(response.getStatus()));
		assertTrue (response.getReason() == "Unknown");
		assertTrue (HTTPResponse::getReasonForStatus(response.getStatus()) == HTTPResponse::HTTP_REASON_UNKNOWN);

		HTTPResponse copy(response);
		assertEqual (code, static_cast<int>(copy.getStatus()));

		std::ostringstream ostr;
		copy.write(ostr);
		assertTrue (ostr.str() == message);
	}

	HTTPResponse response;
	response.setStatus("599");
	assertEqual (599, static_cast<int>(response.getStatus()));

	// Without a fixed underlying type, a code above 511 is not a valid value of HTTPStatus.
	assertTrue ((std::is_same_v<std::underlying_type_t<HTTPResponse::HTTPStatus>, int>));
}


void HTTPResponseTest::testCookies()
{
	HTTPResponse response;
	HTTPCookie cookie1("cookie1", "value1");
	response.addCookie(cookie1);
	std::vector<HTTPCookie> cookies;
	response.getCookies(cookies);
	assertTrue (cookies.size() == 1);
	assertTrue (cookie1.getName() == cookies[0].getName());
	assertTrue (cookie1.getValue() == cookies[0].getValue());
	assertTrue (cookie1.getDomain() == cookies[0].getDomain());
	assertTrue (cookie1.getPath() == cookies[0].getPath());
	assertTrue (cookie1.getSecure() == cookies[0].getSecure());
	assertTrue (cookie1.getMaxAge() == cookies[0].getMaxAge());

	HTTPCookie cookie2("cookie2", "value2");
	cookie2.setMaxAge(42);
	cookie2.setSecure(true);
	Timestamp added;
	response.addCookie(cookie2);
	response.getCookies(cookies);
	const int elapsed = static_cast<int>(added.elapsed() / Timestamp::resolution());
	assertTrue (cookies.size() == 2);
	HTTPCookie cookie2a;
	if (cookies[0].getName() == cookie2.getName())
		cookie2a = cookies[0];
	else
		cookie2a = cookies[1];
	assertTrue (cookie2.getName() == cookie2a.getName());
	assertTrue (cookie2.getValue() == cookie2a.getValue());
	assertTrue (cookie2.getDomain() == cookie2a.getDomain());
	assertTrue (cookie2.getPath() == cookie2a.getPath());
	assertTrue (cookie2.getSecure() == cookie2a.getSecure());
	// Expires has a resolution of one second, and the age counts down from addCookie().
	assertTrue (cookie2a.getMaxAge() >= 40 - elapsed && cookie2a.getMaxAge() < 43);

	HTTPResponse response2;
	response2.add("Set-Cookie", "name1=value1");
	response2.add("Set-cookie", "name2=value2");
	cookies.clear();
	response2.getCookies(cookies);
	assertTrue (cookies.size() == 2);
	assertTrue (((cookies[0].getName() == "name1") && (cookies[1].getName() == "name2"))
		 || ((cookies[0].getName() == "name2") && (cookies[1].getName() == "name1")));
}


void HTTPResponseTest::testReplaceCookie()
{
	HTTPResponse response;
	HTTPCookie cookie1("cookie1", "value1");
	response.replaceCookie(cookie1); // cookie does not exist, will add cookie
	std::vector<HTTPCookie> cookies;
	response.getCookies(cookies);
	assertTrue (cookies.size() == 1);
	assertTrue (cookie1.getName() == cookies[0].getName());
	assertTrue (cookie1.getValue() == cookies[0].getValue());

	HTTPCookie cookie1new("cookie1", "value2");
	response.replaceCookie(cookie1new);
	cookies.clear();
	response.getCookies(cookies);
	assertTrue (cookies.size() == 1);
	assertTrue (cookie1new.getName() == cookies[0].getName());
	assertTrue (cookie1new.getValue() == cookies[0].getValue());
}


void HTTPResponseTest::testRemoveCookie()
{
	HTTPResponse response;
	HTTPCookie cookie1("cookie1", "value1");
	response.addCookie(cookie1); 
	std::vector<HTTPCookie> cookies;
	response.getCookies(cookies);
	assertTrue (cookies.size() == 1);
	assertTrue (cookie1.getName() == cookies[0].getName());
	assertTrue (cookie1.getValue() == cookies[0].getValue());

	response.removeCookie("cookie1");
	cookies.clear();
	response.getCookies(cookies);
	assertTrue (cookies.size() == 0);

	response.removeCookie("cookie2"); // should do nothing
}


void HTTPResponseTest::testCookieWithoutName()
{
	HTTPResponse response;
	response.add("Set-Cookie", "=value; Path=/");
	response.add("Set-Cookie", " ; Domain=example.com");
	response.add("Set-Cookie", "");
	response.add("Set-Cookie", "name=value; Path=/");
	std::vector<HTTPCookie> cookies;
	response.getCookies(cookies);
	assertTrue (cookies.size() == 1);
	assertTrue (cookies[0].getName() == "name");
	assertTrue (cookies[0].getValue() == "value");
}


void HTTPResponseTest::testWriteInvalid()
{
	HTTPResponse invalidVersion("HTTP/1.1\r\nSet-Cookie: injected=1\r\n", HTTPResponse::HTTP_OK);
	HTTPResponse invalidReason(HTTPResponse::HTTP_OK, "OK\r\nSet-Cookie: injected=1");
	HTTPResponse invalidCookie;
	invalidCookie.addCookie(HTTPCookie("name", "value\r\nSet-Cookie: injected=1"));
	HTTPResponse foldedField;
	foldedField.set("X-Field", "a\r\n b");
	for (const HTTPResponse* pResponse: {&invalidVersion, &invalidReason, &invalidCookie, &foldedField})
	{
		std::ostringstream ostr;
		try
		{
			pResponse->write(ostr);
			fail("invalid response must throw");
		}
		catch (MessageException&)
		{
		}
		assertTrue (ostr.str().empty());
	}

	HTTPResponse tabReason(HTTPResponse::HTTP_OK, "O\tK");
	std::ostringstream ostr;
	tabReason.write(ostr);
	assertTrue (ostr.str() == "HTTP/1.0 200 O\tK\r\n\r\n");
}


void HTTPResponseTest::testKeepAliveTimeout()
{
	const Poco::Timespan TIMEOUT(5, 0);
	HTTPResponse response;
	assertTrue (!response.getKeepAliveTimeout().has_value());

	const std::vector<std::pair<std::string, std::optional<Poco::Timespan>>> cases = {
		{"timeout=5, max=100", TIMEOUT},
		{"max=100,timeout=5", TIMEOUT},
		{" timeout = 5 ", TIMEOUT},
		{"TIMEOUT=5", TIMEOUT},
		{"timeout=abc", std::nullopt},
		{"xtimeout=5", std::nullopt},
		{"", std::nullopt},
		{"timeout=-1", std::nullopt}
	};
	for (const auto& [value, timeout]: cases)
	{
		response.set("Keep-Alive", value);
		const std::optional<Poco::Timespan> actual = response.getKeepAliveTimeout();
		assertTrue (actual == timeout);
	}
}


void HTTPResponseTest::setUp()
{
}


void HTTPResponseTest::tearDown()
{
}


CppUnit::Test* HTTPResponseTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HTTPResponseTest");

	CppUnit_addTest(pSuite, HTTPResponseTest, testWrite1);
	CppUnit_addTest(pSuite, HTTPResponseTest, testWrite2);
	CppUnit_addTest(pSuite, HTTPResponseTest, testRead1);
	CppUnit_addTest(pSuite, HTTPResponseTest, testRead2);
	CppUnit_addTest(pSuite, HTTPResponseTest, testRead3);
	CppUnit_addTest(pSuite, HTTPResponseTest, testReadNoAutoDecode);
	CppUnit_addTest(pSuite, HTTPResponseTest, testInvalid1);
	CppUnit_addTest(pSuite, HTTPResponseTest, testInvalid2);
	CppUnit_addTest(pSuite, HTTPResponseTest, testInvalid3);
	CppUnit_addTest(pSuite, HTTPResponseTest, testInvalidControlCharacter);
	CppUnit_addTest(pSuite, HTTPResponseTest, testHeaderEnd);
	CppUnit_addTest(pSuite, HTTPResponseTest, testNonNumericStatus);
	CppUnit_addTest(pSuite, HTTPResponseTest, testStatusNotThreeDigits);
	CppUnit_addTest(pSuite, HTTPResponseTest, testStatusBelow100);
	CppUnit_addTest(pSuite, HTTPResponseTest, testStatusWithoutEnumerator);
	CppUnit_addTest(pSuite, HTTPResponseTest, testCookies);
	CppUnit_addTest(pSuite, HTTPResponseTest, testReplaceCookie);
	CppUnit_addTest(pSuite, HTTPResponseTest, testRemoveCookie);
	CppUnit_addTest(pSuite, HTTPResponseTest, testCookieWithoutName);
	CppUnit_addTest(pSuite, HTTPResponseTest, testWriteInvalid);
	CppUnit_addTest(pSuite, HTTPResponseTest, testKeepAliveTimeout);

	return pSuite;
}
