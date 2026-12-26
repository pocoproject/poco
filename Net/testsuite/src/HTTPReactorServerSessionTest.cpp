#include "HTTPReactorServerSessionTest.h"
#include "Poco/Net/HTTPReactorServerSession.h"
#include "Poco/Net/HTTPBufferAllocator.h"
#include "Poco/Net/HTTPChunkedStream.h"
#include "Poco/Net/HTTPHeaderStream.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/HTTPServerResponseImpl.h"
#include "Poco/Net/MessageHeader.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/FileStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Types.h"
#include "CppUnit/TestSuite.h"
#include "CppUnit/TestCaller.h"
#include <chrono>
#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>


namespace {


enum class ParseOutcome
{
	COMPLETE,
	INCOMPLETE,
	MALFORMED,
	DID_NOT_RETURN
};


struct ParseResult
{
	ParseOutcome outcome{ParseOutcome::DID_NOT_RETURN};
	// Bytes left in the buffer once the completed request has been popped.
	std::size_t  remaining{0};
};


// Runs checkRequestComplete() under a bound, because a chunk size line that the
// parser mishandles makes it loop without end: a regression then fails an
// assertion instead of hanging the whole test suite. The buffer is shared with
// the worker so that it stays alive if that worker is left running.
ParseResult checkComplete(const std::string& request)
{
	const auto pBuf = std::make_shared<std::string>(request);
	std::packaged_task<ParseResult()> task([pBuf]()
		{
			ParseResult result;
			Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), *pBuf, nullptr);
			try
			{
				result.outcome = session.checkRequestComplete() ?
					ParseOutcome::COMPLETE : ParseOutcome::INCOMPLETE;
				session.checkFraming();
				if (result.outcome == ParseOutcome::COMPLETE)
				{
					session.popCompletedRequest();
					result.remaining = pBuf->size();
				}
			}
			catch (const Poco::Net::MessageException&)
			{
				result.outcome = ParseOutcome::MALFORMED;
			}
			return result;
		});
	std::future<ParseResult> done = task.get_future();
	std::thread worker(std::move(task));
	if (done.wait_for(std::chrono::seconds(5)) != std::future_status::ready)
	{
		worker.detach();
		return ParseResult();
	}
	worker.join();
	return done.get();
}


const std::string chunkedHead("GET / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n");


// Answers a GET request with respond, on a session over a plain socket, and
// returns what the client receives until the sending side of the server is
// shut down: by the response, or afterwards if shutDown is set.
[[nodiscard]] std::string responseOnPlainSocket(const std::function<void(Poco::Net::HTTPServerResponseImpl&)>& respond, bool shutDown)
{
	Poco::Net::ServerSocket server(Poco::Net::SocketAddress("127.0.0.1", 0));
	Poco::Net::StreamSocket client(Poco::Net::SocketAddress("127.0.0.1", server.address().port()));
	client.setReceiveTimeout(Poco::Timespan(5, 0));
	Poco::Net::StreamSocket accepted = server.acceptConnection();
	Poco::Net::HTTPServerParams::Ptr pParams = new Poco::Net::HTTPServerParams;
	{
		std::string buf("GET / HTTP/1.1\r\nHost: localhost\r\n\r\n");
		Poco::Net::HTTPReactorServerSession session(accepted, buf, pParams);
		if (!session.checkRequestComplete()) return std::string();
		Poco::Net::HTTPServerResponseImpl response(session);
		Poco::Net::HTTPServerRequestImpl request(response, session, pParams.get());
		response.setVersion(request.getVersion());
		respond(response);
	}
	if (shutDown) accepted.shutdownSend();
	std::string data;
	char buffer[1024];
	int n = client.receiveBytes(buffer, sizeof(buffer));
	while (n > 0)
	{
		data.append(buffer, n);
		n = client.receiveBytes(buffer, sizeof(buffer));
	}
	return data;
}


} // namespace


HTTPReactorServerSessionTest::HTTPReactorServerSessionTest(const std::string& name) : CppUnit::TestCase(name)
{
}

HTTPReactorServerSessionTest::~HTTPReactorServerSessionTest() = default;

void HTTPReactorServerSessionTest::setUp()
{
}

void HTTPReactorServerSessionTest::tearDown()
{
}

void HTTPReactorServerSessionTest::testCheckRequestComplete()
{
	std::string  buf("GET / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 0\r\n\r\n");
	Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(session.checkRequestComplete());
	session.popCompletedRequest();
	assertTrue(buf.empty());
}

void HTTPReactorServerSessionTest::testCheckRequestCompleteChunked()
{
	std::string   buf("GET / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n");
	Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(!session.checkRequestComplete());
	session.popCompletedRequest();
	assertTrue(!buf.empty());

	buf.assign("GET / HTTP/1.1\r\nhost: localhost\r\ntransfer-encoding: chunked\r\n\r\n");
	Poco::Net::HTTPReactorServerSession session1(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(!session1.checkRequestComplete());
	session1.popCompletedRequest();
	assertTrue(!buf.empty());
}

void HTTPReactorServerSessionTest::testCheckRequestCompleteChunkedWithTrailer()
{
	std::string buf("GET / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\nTrailer: Content-MD5\r\n\r\n");
	Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(!session.checkRequestComplete());
	session.popCompletedRequest();
	assertTrue(!buf.empty());

	buf.assign("GET / HTTP/1.1\r\nhost: localhost\r\ntransfer-encoding: chunked\r\ntrailer: content-md5\r\n\r\n");
	Poco::Net::HTTPReactorServerSession session1(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(!session1.checkRequestComplete());
	session1.popCompletedRequest();
	assertTrue(!buf.empty());
}

void HTTPReactorServerSessionTest::testCheckRequestCompleteChunkedWithTrailerAndBody()
{
	std::string buf(
		"GET / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\nTrailer: Content-MD5\r\n\r\n0\r\nContent-MD5:xxxxx\r\n\r\n");
	Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(session.checkRequestComplete());
	session.popCompletedRequest();
	assertTrue(buf.empty());

	buf.assign(
		"GET / HTTP/1.1\r\nhost: localhost\r\ntransfer-encoding: chunked\r\ntrailer: content-md5\r\n\r\n0\r\ncontent-md5:xxxxx\r\n\r\n");
	Poco::Net::HTTPReactorServerSession session1(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(session1.checkRequestComplete());
	session1.popCompletedRequest();
	assertTrue(buf.empty());
}

void HTTPReactorServerSessionTest::testCheckRequestCompleteChunkedWithBody()
{
	std::string buf("GET / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n");
	Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(session.checkRequestComplete());
	session.popCompletedRequest();
	assertTrue(buf.empty());

	buf.assign("GET / HTTP/1.1\r\nhost: localhost\r\ntransfer-encoding: chunked\r\n\r\n0\r\n\r\n");
	Poco::Net::HTTPReactorServerSession session1(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(session1.checkRequestComplete());
	session1.popCompletedRequest();
	assertTrue(buf.empty());
}

void HTTPReactorServerSessionTest::testCheckRequestCompleteChunkedWithStickyBody()
{
	std::string buf("GET / HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nHello\r\n5\r\nWorld\r\n0\r\n\r\n");
	int len = buf.length();
	buf.append(buf);
	Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(session.checkRequestComplete());
	session.popCompletedRequest();
	assertTrue(buf.length() == len);
}

void HTTPReactorServerSessionTest::testCheckRequestCompleteContentLength()
{
	std::string buf("GET / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nHello");
	Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(session.checkRequestComplete());
	session.popCompletedRequest();
	assertTrue(buf.empty());

	buf.assign("GET / HTTP/1.1\r\nhost: localhost\r\ncontent-length: 5\r\n\r\nHello");
	Poco::Net::HTTPReactorServerSession session1(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(session1.checkRequestComplete());
	session1.popCompletedRequest();
	assertTrue(buf.empty());
}

void HTTPReactorServerSessionTest::testCheckRequestCompleteContentLengthIncomplete()
{
	std::string buf("GET / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nHel");
	int len = buf.length();
	Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(!session.checkRequestComplete());
	session.popCompletedRequest();
	assertTrue(buf.size() == len);

	buf.assign("GET / HTTP/1.1\r\nhost: localhost\r\ncontent-length: 5\r\n\r\nHel");
	len = buf.length();
	Poco::Net::HTTPReactorServerSession session1(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(!session1.checkRequestComplete());
	session1.popCompletedRequest();
	assertTrue(buf.size() == len);
}

void HTTPReactorServerSessionTest::testCheckRequestCompleteContentLengthWithStickyBody()
{
	std::string buf("GET / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nHello");
	int len = buf.length();
	buf.append(buf);
	Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(session.checkRequestComplete());
	session.popCompletedRequest();
	assertTrue(buf.length() == len);

	buf.assign("GET / HTTP/1.1\r\nhost: localhost\r\ncontent-length: 5\r\n\r\nHello");
	len = buf.length();
	buf.append(buf);
	Poco::Net::HTTPReactorServerSession session1(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(session1.checkRequestComplete());
	session1.popCompletedRequest();
	assertTrue(buf.length() == len);
}

void HTTPReactorServerSessionTest::testCheckRequestCompleteChunkedMalformedSize()
{
	// The body reader ends the size line at the first LF, so a CR or an LF inside
	// the line, and any terminator it would read differently, must be refused.
	const std::string sizeLines[] = {"-6", "+5", "0x5", " 5", "123456789", "zz",
		"5\nHello", "5\rHello", "5;ext=1\nHello", "5\vHello", "5 x", "5;ext=\x01"};
	for (const std::string& sizeLine: sizeLines)
	{
		const ParseResult result = checkComplete(chunkedHead + sizeLine + "\r\nHello\r\n0\r\n\r\n");
		if (result.outcome == ParseOutcome::DID_NOT_RETURN)
			fail("chunk size line made the parser loop: " + sizeLine, __LINE__, __FILE__);
		if (result.outcome != ParseOutcome::MALFORMED)
			fail("chunk size line not rejected: " + sizeLine, __LINE__, __FILE__);
	}
}

void HTTPReactorServerSessionTest::testCheckRequestCompleteChunkedSizeExtension()
{
	const std::string sizeLines[] = {"5;ext=1", "5 ;ext=1", "5\t;ext=1"};
	for (const std::string& sizeLine: sizeLines)
	{
		const std::string request(chunkedHead + sizeLine + "\r\nHello\r\n0\r\n\r\n");
		const ParseResult result = checkComplete(request + request);
		assertTrue(result.outcome == ParseOutcome::COMPLETE);
		assertTrue(result.remaining == request.size());
	}
}

void HTTPReactorServerSessionTest::testCheckRequestCompleteChunkedMissingCRLF()
{
	assertTrue(checkComplete(chunkedHead + "5\r\nHelloXX0\r\n\r\n").outcome == ParseOutcome::MALFORMED);
}

void HTTPReactorServerSessionTest::testChunkExtensionHighByte()
{
	// Where char is signed, a byte of value 0xFF must not read as end of file.
	std::string buf(chunkedHead + "5;a=\"\xff\"\r\nhello\r\n0\r\n\r\n");
	Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
	assertTrue(session.checkRequestComplete());
	Poco::Net::HTTPRequest request;
	Poco::Net::HTTPHeaderInputStream headerStream(session);
	request.read(headerStream);
	Poco::Net::HTTPChunkedInputStream bodyStream(session, nullptr);
	std::string body;
	Poco::StreamCopier::copyToString(bodyStream, body);
	assertTrue(!bodyStream.bad());
	assertTrue(body == "hello");
}


void HTTPReactorServerSessionTest::testCheckRequestCompleteBareLF()
{
	// HTTPRequest::read() ends a line at a bare LF. Framing that ends it only at
	// CR LF would miss the Content-Length below and run the body as a request,
	// or take the second request into the first one.
	const std::string requests[] = {
		"POST / HTTP/1.1\nContent-Length: 32\r\nHost: localhost\r\n\r\nGET /admin HTTP/1.1\r\nHost: x\r\n\r\n",
		"GET / HTTP/1.1\r\nHost: localhost\n\nGET /admin HTTP/1.1\r\nHost: x\r\n\r\n",
		"GET / HTTP/1.1\r\nHost: localhost\nContent-Length: 0\r\n\r\n",
		"GET / HTTP/1.1\nHost: localhost\n\n",
		chunkedHead + "0\r\nX-Trailer: a\nb\r\n\r\n"};
	for (const std::string& request: requests)
	{
		assertTrue(checkComplete(request).outcome == ParseOutcome::MALFORMED);
	}
	const std::string request("POST / HTTP/1.1\r\nContent-Length: 32\r\nHost: localhost\r\n\r\nGET /admin HTTP/1.1\r\nHost: x\r\n\r\n");
	const ParseResult result = checkComplete(request);
	assertTrue(result.outcome == ParseOutcome::COMPLETE);
	assertTrue(result.remaining == 0);
}


void HTTPReactorServerSessionTest::testCheckRequestCompleteBareCR()
{
	const std::string requests[] = {
		"\rGET / HTTP/1.1\r\nHost: localhost\r\n\r\n",
		"GET / \rHTTP/1.1\r\nHost: localhost\r\n\r\n",
		"GET / HTTP/1.1\r\r\nHost: localhost\r\n\r\n",
		"GET / HTTP/1.1\r\nHost: local\rhost\r\n\r\n",
		"GET / HTTP/1.1\r\n\rHost: localhost\r\n\r\n",
		"GET / HTTP/1.1\r\nHost: localhost\r\n\r\r\n",
		// before the end of the header is received
		"GET / HTTP/1.1\r\nHost: local\rh",
		chunkedHead + "5\r\r\nHello\r\n0\r\n\r\n",
		chunkedHead + "0\r\nX-Trailer: a\rb\r\n\r\n",
		chunkedHead + "0\r\n\rX-Trailer: a\r\n\r\n"};
	for (const std::string& request: requests)
	{
		if (checkComplete(request).outcome != ParseOutcome::MALFORMED)
			fail("request not refused: " + request, __LINE__, __FILE__);
	}
}


void HTTPReactorServerSessionTest::testCheckRequestCompleteBlankRequestLine()
{
	const std::string lines[] = {"", " ", " \t\v\f"};
	for (const std::string& line: lines)
	{
		assertTrue(checkComplete(line + "\r\nGET / HTTP/1.1\r\nHost: localhost\r\n\r\n").outcome == ParseOutcome::MALFORMED);
	}
}


void HTTPReactorServerSessionTest::testCheckRequestCompleteHeaderLimits()
{
	const Poco::Net::MessageHeader header;
	const std::string requestLine("GET / HTTP/1.1\r\n");
	std::string fields;
	for (int i = 0; i < header.getFieldLimit(); ++i) fields += "X-Field: 1\r\n";
	assertTrue(checkComplete(requestLine + fields + "\r\n").outcome == ParseOutcome::COMPLETE);
	assertTrue(checkComplete(requestLine + fields + "X-Field: 1\r\n\r\n").outcome == ParseOutcome::MALFORMED);

	const std::string longestName(static_cast<std::size_t>(header.getNameLengthLimit()), 'X');
	assertTrue(checkComplete(requestLine + longestName + ": 1\r\n\r\n").outcome == ParseOutcome::COMPLETE);
	assertTrue(checkComplete(requestLine + longestName + "X: 1\r\n\r\n").outcome == ParseOutcome::MALFORMED);
}


void HTTPReactorServerSessionTest::testCheckRequestCompleteFieldsRefused()
{
	const std::string fields[] = {
		"X Y: 1\r\nContent-Length: 5\r\n",
		"Content-Length: 5x\r\n",
		"Content-Length: 9223372036854775808\r\n",
		"Content-Length: 18446744073709551576\r\n",
		"Content-Length: 18446744073709551615\r\n",
		"Content-Length: 5\r\nContent-Length: 6\r\n",
		"Content-Length: 5\r\nTransfer-Encoding: chunked\r\n"};
	for (const std::string& field: fields)
	{
		if (checkComplete("POST / HTTP/1.1\r\nHost: localhost\r\n" + field + "\r\n").outcome != ParseOutcome::MALFORMED)
			fail("header not refused: " + field, __LINE__, __FILE__);
	}
}


void HTTPReactorServerSessionTest::testCheckRequestCompleteLargestSizes()
{
	// The end of the largest body is outside the range of a 32-bit size.
	const ParseOutcome expected = sizeof(std::size_t) < sizeof(Poco::UInt64) ? ParseOutcome::MALFORMED : ParseOutcome::INCOMPLETE;
	assertTrue(checkComplete("POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 9223372036854775807\r\n\r\nHello").outcome == expected);
	const std::string sizes[] = {"FFFFFFFD", "FFFFFFFE", "FFFFFFFF"};
	for (const std::string& size: sizes)
	{
		assertTrue(checkComplete(chunkedHead + size + "\r\nHello\r\n0\r\n\r\n").outcome == expected);
	}
}


void HTTPReactorServerSessionTest::testRequestAppendedByteByByte()
{
	const std::string next("GET /next HTTP/1.1\r\nHost: localhost\r\n\r\n");
	const std::string requests[] = {
		"GET / HTTP/1.1\r\n\r\n",
		"GET / HTTP/1.1\r\nHost: localhost\r\n\r\n",
		"POST / HTTP/1.1\r\nHost: localhost\r\nContent-Length: 5\r\n\r\nHello",
		chunkedHead + "5;ext=1\r\nHello\r\n1 \r\n!\r\n0\r\nX-First: 1\r\nX-Second: 2\r\n\r\n"};
	for (const std::string& request: requests)
	{
		std::string buf;
		Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
		for (const char c: request)
		{
			assertTrue(!session.checkRequestComplete());
			buf += c;
		}
		assertTrue(session.checkRequestComplete());
		buf += next;
		assertTrue(session.checkRequestComplete());
		session.popCompletedRequest();
		assertTrue(buf == next);
		assertTrue(session.checkRequestComplete());

		const ParseResult result = checkComplete(request + next);
		assertTrue(result.outcome == ParseOutcome::COMPLETE);
		assertTrue(result.remaining == next.size());
	}
}


void HTTPReactorServerSessionTest::testCheckedBytesNotReadAgain()
{
	// The header fields are read when the header is complete, so they are in one part.
	const std::vector<std::string> requests[] = {
		{"POST /a", "bc HTTP/1.1\r\n", "Host: localhost\r\nContent-Length: 5\r\n\r\n", "Hel", "lo"},
		{"POST /a", "bc HTTP/1.1\r\n", "Host: localhost\r\nTransfer-Encoding: chunked\r\n\r\n",
			"5;ext=1\r\n", "Hel", "lo\r\n", "0\r\n", "X-Fir", "st: 1\r\n", "X-Second: 2\r\n", "\r\n"}};
	for (const std::vector<std::string>& parts: requests)
	{
		std::string buf;
		Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
		for (std::size_t i = 0; i < parts.size(); ++i)
		{
			buf += parts[i];
			assertTrue(session.checkRequestComplete() == (i + 1 == parts.size()));
			// A line feed is refused where it is looked at.
			buf.assign(buf.size(), '\n');
		}
		session.popCompletedRequest();
		assertTrue(buf.empty());
	}
}


void HTTPReactorServerSessionTest::testHeaderStreamLongLine()
{
	// The header stream reads a line longer than its buffer in parts, and the last part can be the CR LF alone.
	const auto readRequest = [this](const std::string& requestLine, const std::string& fields)
	{
		std::string buf(requestLine + "\r\n" + fields + "\r\n");
		Poco::Net::HTTPReactorServerSession session(Poco::Net::StreamSocket(), buf, nullptr);
		assertTrue(session.checkRequestComplete());
		Poco::Net::HTTPHeaderInputStream headerStream(session);
		Poco::Net::HTTPRequest request;
		request.read(headerStream);
		return request;
	};
	const std::string first("First: ");
	const std::string last("Last: 1\r\n");
	for (std::size_t buffers = 1; buffers <= 2; ++buffers)
	{
		const std::size_t size = buffers*Poco::Net::HTTPBufferAllocator::BUFFER_SIZE;
		for (std::size_t length = size - 12; length <= size + 4; ++length)
		{
			const std::string uri = "/" + std::string(length - std::string("GET / HTTP/1.1").size(), 'a');
			Poco::Net::HTTPRequest request = readRequest("GET " + uri + " HTTP/1.1", first + "1\r\n" + last);
			assertTrue(request.getURI() == uri);
			assertEqual(2, static_cast<int>(request.size()));

			const std::string value(length - first.size(), 'a');
			request = readRequest("GET / HTTP/1.1", first + value + "\r\n" + last);
			assertTrue(request.get("First") == value);
			assertEqual(2, static_cast<int>(request.size()));
		}
	}
}


void HTTPReactorServerSessionTest::testResponseOnPlainSocket()
{
	// The end of the data ends a body without a length.
	const std::string body("no length");
	const std::string data = responseOnPlainSocket([&](Poco::Net::HTTPServerResponseImpl& response) { response.send() << body; }, false);
	assertTrue(data.starts_with("HTTP/1.1 200"));
	assertTrue(data.ends_with("\r\n\r\n" + body));

	const std::string content("file content");
	Poco::TemporaryFile file;
	{
		Poco::FileOutputStream ostr(file.path());
		ostr << content;
	}
	const std::string fileData = responseOnPlainSocket([&](Poco::Net::HTTPServerResponseImpl& response) { response.sendFile(file.path(), "text/plain"); }, true);
	assertTrue(fileData.starts_with("HTTP/1.1 200"));
	assertTrue(fileData.ends_with("\r\n\r\n" + content));
}


CppUnit::Test* HTTPReactorServerSessionTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HTTPReactorServerSessionTest");

	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestComplete);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteChunked);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteChunkedWithTrailer);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteChunkedWithTrailerAndBody);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteChunkedWithBody);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteChunkedWithStickyBody);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteContentLength);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteContentLengthIncomplete);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteContentLengthWithStickyBody);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteChunkedMalformedSize);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteChunkedSizeExtension);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteChunkedMissingCRLF);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testChunkExtensionHighByte);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteBareLF);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteBareCR);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteBlankRequestLine);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteHeaderLimits);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteFieldsRefused);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckRequestCompleteLargestSizes);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testRequestAppendedByteByByte);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testCheckedBytesNotReadAgain);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testHeaderStreamLongLine);
	CppUnit_addTest(pSuite, HTTPReactorServerSessionTest, testResponseOnPlainSocket);

	return pSuite;
}

