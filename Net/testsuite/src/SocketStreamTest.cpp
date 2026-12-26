//
// SocketStreamTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SocketStreamTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "EchoServer.h"
#include "Poco/Net/SocketStream.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/DatagramSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Timespan.h"
#include "Poco/Stopwatch.h"
#include "Poco/FileStream.h"
#include "Poco/TemporaryFile.h"
#include <iostream>
#include <memory>
#include <thread>
#include <utility>

using Poco::Net::Socket;
using Poco::Net::SocketStream;
using Poco::Net::SocketInputStream;
using Poco::Net::StreamSocket;
using Poco::Net::ServerSocket;
using Poco::Net::DatagramSocket;
using Poco::Net::SocketAddress;
using Poco::Net::ConnectionRefusedException;
using Poco::Net::InvalidSocketException;
using Poco::Timespan;
using Poco::Stopwatch;
using Poco::TimeoutException;
using Poco::InvalidArgumentException;
using Poco::FileInputStream;
using Poco::FileOutputStream;


namespace
{
	// Larger than the per-call limit of a direct transfer.
	constexpr std::size_t LARGE_BLOCK_SIZE = 200000;


	[[nodiscard]] std::string makeData(std::size_t size)
		/// Returns size bytes of printable test data.
	{
		std::string data;
		for (std::size_t i = 0; i < size; ++i)
		{
			data += static_cast<char>('a' + i % ('z' - 'a' + 1));
		}
		return data;
	}


	class SocketStreamBufProbe: public Poco::Net::SocketStreamBuf
		/// A SocketStreamBuf that makes getDirectTransfer() public.
	{
	public:
		SocketStreamBufProbe() = delete;

		using Poco::Net::SocketStreamBuf::SocketStreamBuf;

		~SocketStreamBufProbe() override = default;
			/// Destroys the streambuf.

		using Poco::Net::SocketStreamBuf::getDirectTransfer;
	};
}


SocketStreamTest::SocketStreamTest(const std::string& name): CppUnit::TestCase(name)
{
}


SocketStreamTest::~SocketStreamTest() = default;


void SocketStreamTest::testStreamEcho()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	SocketStream str(ss);
	str << "hello";
	assertTrue (str.good());
	str.flush();
	assertTrue (str.good());
	ss.shutdownSend();

	char buffer[5];
	str.read(buffer, sizeof(buffer));
	assertTrue (str.good());
	assertTrue (str.gcount() == 5);
	assertTrue (std::string(buffer, 5) == "hello");

	ss.close();
}


void SocketStreamTest::testLargeStreamEcho()
{
	const int msgSize = 64000;
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	SocketStream str(ss);
	ss.setSendBufferSize(msgSize);
	ss.setReceiveBufferSize(msgSize);
	std::string payload(msgSize, 'x');
	str << payload;
	assertTrue (str.good());
	str.flush();
	assertTrue (str.good());
	ss.shutdownSend();

	assertTrue (str.gcount() == 0);
	char buffer[msgSize];
	str.read(buffer, sizeof(buffer));
	assertTrue (str.good());
	assertTrue (str.gcount() == msgSize);

	ss.close();
}


void SocketStreamTest::testEOF()
{
	StreamSocket ss;
	SocketStream str(ss);
	{
		EchoServer echoServer;

		ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
		str << "hello";
		assertTrue (str.good());
		str.flush();
		assertTrue (str.good());
		ss.shutdownSend();

		char buffer[5];
		str.read(buffer, sizeof(buffer));
		assertTrue (str.good());
		assertTrue (str.gcount() == 5);
		assertTrue (std::string(buffer, 5) == "hello");
	}

	int c = str.get();
	assertTrue (c == -1);
	assertTrue (str.eof());

	ss.close();
}


void SocketStreamTest::testLargeBlockEcho()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	ss.setReceiveTimeout(Timespan(10, 0));
	SocketStream str(ss);
	assertTrue (SocketStreamBufProbe(ss).getDirectTransfer() == (std::ios::in | std::ios::out));

	const std::string block = makeData(LARGE_BLOCK_SIZE);
	const std::string expected = "ab" + block + 'c';
	std::string received(expected.size(), '\0');
	std::streamsize receivedSize = 0;
	// The echo server answers while it receives, so the answer is read
	// while the block is written.
	std::thread reader([&]()
	{
		SocketInputStream istr(ss);
		istr.read(received.data(), static_cast<std::streamsize>(received.size()));
		receivedSize = istr.gcount();
	});
	str << "ab";
	str.write(block.data(), static_cast<std::streamsize>(block.size()));
	str << 'c';
	str.flush();
	const bool written = str.good();
	ss.shutdownSend();
	reader.join();

	assertTrue (written);
	assertEqual (expected.size(), receivedSize);
	assertEqual (expected, received);

	ss.close();
}

#ifdef POCO_HAVE_SENDFILE
void SocketStreamTest::testSendFile()
{
	const int fileSize = 64000;
	std::string payload(fileSize, 'x');
	Poco::TemporaryFile testFile;
	const std::string fileName = testFile.path();
	FileOutputStream fout(fileName);
	fout << payload;
	fout.close();
	FileInputStream fin(fileName);
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	
	SocketStream str(ss);

	Poco::UIntPtr offset = 0;
	Poco::IntPtr  sent = 0;
	try
	{
		sent = ss.sendFile(fin);
	}
	catch (Poco::NotImplementedException &)
	{
		std::cout << "[NOT IMPLEMENTED]\n";
		return;
	}
	assertTrue(sent >= 0);
	while (sent < fileSize)
	{
		offset = sent;
		sent += ss.sendFile(fin, offset);
	}
	str.flush();
	assertTrue (str.good());
	ss.shutdownSend();

	assertTrue (str.gcount() == 0);
	char buffer[fileSize];
	str.read(buffer, sizeof(buffer));
	assertTrue (str.good());
	assertTrue (str.gcount() == fileSize);

	ss.close();
	fin.close();
}
#endif


void SocketStreamTest::testIncompatibleSocket()
{
	DatagramSocket ds;
	try
	{
		SocketStream str(ds);
		fail("DatagramSocket - must throw");
	}
	catch (InvalidArgumentException& exc)
	{
		assertMessageEqual ("SocketStreamBuf requires a StreamSocket", exc.message());
	}
}


void SocketStreamTest::testSocketWithoutImpl()
{
	StreamSocket ss(SocketAddress::IPv4);
	const StreamSocket moved(std::move(ss));
	try
	{
		SocketStream str(ss); // NOLINT(bugprone-use-after-move)
		fail("socket without SocketImpl - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
}


void SocketStreamTest::testSocketReference()
{
	EchoServer echoServer;
	std::unique_ptr<SocketStream> pStr;
	{
		StreamSocket ss;
		ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
		pStr = std::make_unique<SocketStream>(ss);
		const int refs = ss.impl()->referenceCount();
		{
			StreamSocket s = pStr->socket();
			assertTrue (s.impl() == ss.impl());
			assertTrue (ss.impl()->referenceCount() == refs + 1);
		}
		assertTrue (ss.impl()->referenceCount() == refs);
	}

	*pStr << "hello";
	pStr->flush();
	assertTrue (pStr->good());

	char buffer[5];
	pStr->read(buffer, sizeof(buffer));
	assertTrue (pStr->good());
	assertTrue (pStr->gcount() == 5);
	assertTrue (std::string(buffer, 5) == "hello");
}


void SocketStreamTest::setUp()
{
}


void SocketStreamTest::tearDown()
{
}


CppUnit::Test* SocketStreamTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("SocketStreamTest");

	CppUnit_addTest(pSuite, SocketStreamTest, testStreamEcho);
	CppUnit_addTest(pSuite, SocketStreamTest, testLargeStreamEcho);
	CppUnit_addTest(pSuite, SocketStreamTest, testEOF);
	CppUnit_addTest(pSuite, SocketStreamTest, testLargeBlockEcho);
#ifdef POCO_HAVE_SENDFILE
	CppUnit_addTest(pSuite, SocketStreamTest, testSendFile);
#endif
	CppUnit_addTest(pSuite, SocketStreamTest, testIncompatibleSocket);
	CppUnit_addTest(pSuite, SocketStreamTest, testSocketWithoutImpl);
	CppUnit_addTest(pSuite, SocketStreamTest, testSocketReference);

	return pSuite;
}
