//
// HTTPStreamFactoryTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "HTTPStreamFactoryTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/HTTPStreamFactory.h"
#include "Poco/Net/HTTPIOStream.h"
#include "Poco/Net/NetException.h"
#include "Poco/URI.h"
#include "Poco/URIStreamOpener.h"
#include "Poco/StreamCopier.h"
#include "Poco/Random.h"
#include "Poco/Exception.h"
#include "HTTPTestServer.h"
#include <sstream>
#include <streambuf>
#include <memory>


using Poco::Net::HTTPStreamFactory;
using Poco::Net::HTTPResponseStream;
using Poco::Net::NetException;
using Poco::Net::HTTPException;
using Poco::URI;
using Poco::StreamCopier;


namespace {


constexpr Poco::UInt32 SEED = 1234567;
constexpr int ROUNDS = 100;
constexpr Poco::UInt32 MAX_DATA_LENGTH = 3000;


class FailingStreamBuf: public std::streambuf
	/// Hands out its data and then throws from underflow().
{
public:
	FailingStreamBuf() = delete;
	explicit FailingStreamBuf(const std::string& data);
	~FailingStreamBuf() override = default;

protected:
	[[nodiscard]] int_type underflow() override;

private:
	std::string _data;
};


FailingStreamBuf::FailingStreamBuf(const std::string& data):
	_data(data)
{
	setg(_data.data(), _data.data(), _data.data() + _data.size());
}


FailingStreamBuf::int_type FailingStreamBuf::underflow()
{
	throw Poco::IOException("source failed");
}


[[nodiscard]] std::string randomData(Poco::Random& rnd, std::size_t length)
	/// Random bytes without NUL.
{
	std::string data;
	for (std::size_t i = 0; i < length; ++i)
	{
		data += static_cast<char>(1 + rnd.next(255));
	}
	return data;
}


} // namespace


HTTPStreamFactoryTest::HTTPStreamFactoryTest(const std::string& name): CppUnit::TestCase(name)
{
}


HTTPStreamFactoryTest::~HTTPStreamFactoryTest() = default;


void HTTPStreamFactoryTest::testNoRedirect()
{
	HTTPTestServer server;
	HTTPStreamFactory factory;
	URI uri("http://127.0.0.1/large");
	uri.setPort(server.port());
	std::unique_ptr<std::istream> pStr(factory.open(uri));
	std::ostringstream ostr;
	StreamCopier::copyStream(*pStr.get(), ostr);
	assertTrue (ostr.str() == HTTPTestServer::LARGE_BODY);
}


void HTTPStreamFactoryTest::testEmptyPath()
{
	HTTPTestServer server;
	HTTPStreamFactory factory;
	URI uri("http://127.0.0.1");
	uri.setPort(server.port());
	std::unique_ptr<std::istream> pStr(factory.open(uri));
	std::ostringstream ostr;
	StreamCopier::copyStream(*pStr.get(), ostr);
	assertTrue (ostr.str() == HTTPTestServer::SMALL_BODY);
}


void HTTPStreamFactoryTest::testRedirect()
{
	HTTPTestServer server;
	Poco::URIStreamOpener opener;
	opener.registerStreamFactory("http", new HTTPStreamFactory);
	URI uri("http://127.0.0.1/redirect");
	uri.setPort(server.port());
	std::unique_ptr<std::istream> pStr(opener.open(uri));
	std::ostringstream ostr;
	StreamCopier::copyStream(*pStr.get(), ostr);
	assertTrue (ostr.str() == HTTPTestServer::LARGE_BODY);
}


void HTTPStreamFactoryTest::testRedirectCredentials()
{
	// The credentials of the URI ("user:secret", base64 "dXNlcjpzZWNyZXQ=")
	// go to the redirect target only when it has the same origin.
	HTTPTestServer server;
	HTTPTestServer otherServer;
	Poco::URIStreamOpener opener;
	opener.registerStreamFactory("http", new HTTPStreamFactory);

	URI uri("http://user:secret@127.0.0.1/authRedirect?to=/auth");
	uri.setPort(server.port());
	std::unique_ptr<std::istream> pStr(opener.open(uri));
	std::ostringstream ostr;
	StreamCopier::copyStream(*pStr.get(), ostr);
	assertTrue (ostr.str() == HTTPTestServer::SMALL_BODY);
	assertTrue (server.lastRequest().find("Authorization: Basic dXNlcjpzZWNyZXQ=") != std::string::npos);

	// percent-encoded, password "p@ss/w%rd"
	uri = URI("http://user:p%40ss%2Fw%25rd@127.0.0.1/authRedirect?to=/auth");
	uri.setPort(server.port());
	pStr.reset(opener.open(uri));
	assertTrue (server.lastRequest().starts_with("GET /auth "));
	assertTrue (server.lastRequest().find("Authorization: Basic dXNlcjpwQHNzL3clcmQ=\r\n") != std::string::npos);

	uri = URI("http://user:secret@127.0.0.1/authRedirect?to=http://127.0.0.1:" + std::to_string(otherServer.port()) + "/auth");
	uri.setPort(server.port());
	pStr.reset(opener.open(uri));
	assertTrue (otherServer.lastRequest().starts_with("GET /auth"));
	assertTrue (otherServer.lastRequest().find("dXNlcjpzZWNyZXQ=") == std::string::npos);
}


void HTTPStreamFactoryTest::testProxy()
{
	HTTPTestServer server;
	HTTPStreamFactory factory("127.0.0.1", server.port());
	URI uri("http://www.somehost.com/large");
	std::unique_ptr<std::istream> pStr(factory.open(uri));
	std::ostringstream ostr;
	StreamCopier::copyStream(*pStr.get(), ostr);
	assertTrue (ostr.str() == HTTPTestServer::LARGE_BODY);
}


void HTTPStreamFactoryTest::testError()
{
	HTTPTestServer server;
	HTTPStreamFactory factory;
	URI uri("http://127.0.0.1/notfound");
	uri.setPort(server.port());
	try
	{
		std::istream* pStr = factory.open(uri);
		fail("not found - must throw");
		pStr = pStr + 0; // to silence gcc
	}
	catch (HTTPException& exc)
	{
		std::string m = exc.displayText();
	}
}


void HTTPStreamFactoryTest::testErrorWithoutUserInfo()
{
	HTTPTestServer server;
	HTTPStreamFactory factory;
	URI uri("http://user:secret@127.0.0.1/notfound?q=1");
	uri.setPort(server.port());
	try
	{
		std::unique_ptr<std::istream> pStr(factory.open(uri));
		fail("not found - must throw");
	}
	catch (HTTPException& exc)
	{
		assertMessageEqual ("Not Found: http://127.0.0.1:" + std::to_string(server.port()) + "/notfound?q=1", exc.message());
	}
}


void HTTPStreamFactoryTest::testResponseStreamReadBlocksAsCharacters()
{
	Poco::Random rnd;
	rnd.seed(SEED);
	for (int round = 0; round < ROUNDS; ++round)
	{
		const std::string data = randomData(rnd, rnd.next(MAX_DATA_LENGTH));
		std::istringstream blockStr(data);
		std::istringstream charStr(data);
		const RandomStreamReader::Result result = readBothWays(blockStr, charStr, rnd.next());
		assertTrue (result.state.starts_with("eof "));
		assertEqual ("eof fail ", result.sourceState);
	}
}


void HTTPStreamFactoryTest::testResponseStreamUngetAfterRead()
{
	std::istringstream istr("abcdef");
	HTTPResponseStream rs(istr, nullptr);
	char buffer[4];
	rs.read(buffer, 4);
	rs.unget();
	assertTrue (rs.good());
	assertEqual ('d', rs.get());
}


void HTTPStreamFactoryTest::testResponseStreamSourceException()
{
	const std::string data("abc\r\ndef");
	for (const std::ios::iostate exceptions: {std::ios::goodbit, std::ios::badbit})
	{
		FailingStreamBuf blockBuf(data);
		std::istream blockStr(&blockBuf);
		FailingStreamBuf charBuf(data);
		std::istream charStr(&charBuf);
		const RandomStreamReader::Result result = readBothWays(blockStr, charStr, SEED, exceptions);
		assertTrue (result.thrown == (exceptions == std::ios::badbit));
		assertEqual ("fail bad ", result.state);
		assertEqual ("fail bad ", result.sourceState);
	}
}


RandomStreamReader::Result HTTPStreamFactoryTest::readBothWays(std::istream& blockSource, std::istream& charSource, Poco::UInt32 seed, std::ios::iostate exceptions)
{
	HTTPResponseStream blockStr(blockSource, nullptr);
	blockStr.exceptions(exceptions);
	const RandomStreamReader::Result blockResult = RandomStreamReader::read(blockStr, blockSource, seed, RandomStreamReader::ReadMode::BLOCKS, RandomStreamReader::Unget::YES);
	HTTPResponseStream charStr(charSource, nullptr);
	charStr.exceptions(exceptions);
	const RandomStreamReader::Result charResult = RandomStreamReader::read(charStr, charSource, seed, RandomStreamReader::ReadMode::CHARACTERS, RandomStreamReader::Unget::YES);
	assertEqual (charResult.bytes, blockResult.bytes);
	assertTrue (charResult.peeks == blockResult.peeks);
	assertTrue (charResult.thrown == blockResult.thrown);
	assertEqual (charResult.state, blockResult.state);
	assertEqual (charResult.sourceState, blockResult.sourceState);
	return blockResult;
}


void HTTPStreamFactoryTest::setUp()
{
}


void HTTPStreamFactoryTest::tearDown()
{
}


CppUnit::Test* HTTPStreamFactoryTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HTTPStreamFactoryTest");

	CppUnit_addTest(pSuite, HTTPStreamFactoryTest, testNoRedirect);
	CppUnit_addTest(pSuite, HTTPStreamFactoryTest, testEmptyPath);
	CppUnit_addTest(pSuite, HTTPStreamFactoryTest, testRedirect);
	CppUnit_addTest(pSuite, HTTPStreamFactoryTest, testRedirectCredentials);
	CppUnit_addTest(pSuite, HTTPStreamFactoryTest, testProxy);
	CppUnit_addTest(pSuite, HTTPStreamFactoryTest, testError);
	CppUnit_addTest(pSuite, HTTPStreamFactoryTest, testErrorWithoutUserInfo);
	CppUnit_addTest(pSuite, HTTPStreamFactoryTest, testResponseStreamReadBlocksAsCharacters);
	CppUnit_addTest(pSuite, HTTPStreamFactoryTest, testResponseStreamUngetAfterRead);
	CppUnit_addTest(pSuite, HTTPStreamFactoryTest, testResponseStreamSourceException);

	return pSuite;
}
