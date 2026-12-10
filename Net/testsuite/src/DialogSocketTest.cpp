//
// DialogSocketTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "DialogSocketTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "EchoServer.h"
#include "Poco/Net/DatagramSocket.h"
#include "Poco/Net/DialogSocket.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketImpl.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Exception.h"
#include "Poco/Timespan.h"
#include <chrono>
#include <cstring>
#include <future>
#include <memory>
#include <thread>
#include <type_traits>
#include <utility>


using Poco::Net::DatagramSocket;
using Poco::Net::DialogSocket;
using Poco::Net::InvalidSocketException;
using Poco::Net::ServerSocket;
using Poco::Net::Socket;
using Poco::Net::SocketAddress;
using Poco::Net::SocketImpl;
using Poco::Net::StreamSocket;
using Poco::InvalidArgumentException;


namespace
{
	[[nodiscard]] bool waitForBytes(const Socket& socket, int count)
		/// Waits until count bytes can be read from socket and returns false if they cannot after five seconds.
	{
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
		while (socket.available() < count)
		{
			if (std::chrono::steady_clock::now() >= deadline) return false;
			socket.poll(Poco::Timespan(0, 100000), Socket::SELECT_READ);
		}
		return true;
	}
}


DialogSocketTest::DialogSocketTest(const std::string& name): CppUnit::TestCase(name)
{
}


DialogSocketTest::~DialogSocketTest()
{
}


void DialogSocketTest::testDialogSocket()
{
	static_assert(std::is_nothrow_copy_assignable_v<DialogSocket>);
	static_assert(std::is_nothrow_move_constructible_v<DialogSocket> && std::is_nothrow_move_assignable_v<DialogSocket>);

	EchoServer echoServer;
	DialogSocket ds;
	ds.connect(SocketAddress("127.0.0.1", echoServer.port()));

	ds.sendMessage("Hello, world!");
	std::string str;
	ds.receiveMessage(str);
	assertTrue (str == "Hello, world!");

	ds.sendString("Hello, World!\n");
	ds.receiveMessage(str);
	assertTrue (str == "Hello, World!");

	ds.sendMessage("EHLO", "appinf.com");
	ds.receiveMessage(str);
	assertTrue (str == "EHLO appinf.com");

	ds.sendMessage("PUT", "local.txt", "remote.txt");
	ds.receiveMessage(str);
	assertTrue (str == "PUT local.txt remote.txt");

	ds.sendMessage("220 Hello, world!");
	int status = ds.receiveStatusMessage(str);
	assertTrue (status == 220);
	assertTrue (str == "220 Hello, world!");

	ds.sendString("220-line1\r\n220 line2\r\n");
	status = ds.receiveStatusMessage(str);
	assertTrue (status == 220);
	assertTrue (str == "220-line1\n220 line2");

	ds.sendString("220-line1\r\nline2\r\n220 line3\r\n");
	status = ds.receiveStatusMessage(str);
	assertTrue (status == 220);
	assertTrue (str == "220-line1\nline2\n220 line3");

	ds.sendMessage("Hello, world!");
	status = ds.receiveStatusMessage(str);
	assertTrue (status == 0);
	assertTrue (str == "Hello, world!");

	ds.sendString("Header\nMore Bytes");
	status = ds.receiveStatusMessage(str);
	assertTrue (status == 0);
	assertTrue (str == "Header");
	char buffer[16];
	int n = ds.receiveRawBytes(buffer, sizeof(buffer));
	assertTrue (n == 10);
	assertTrue (std::memcmp(buffer, "More Bytes", 10) == 0);

	ds.sendString("Even More Bytes");
	n = ds.receiveRawBytes(buffer, sizeof(buffer));
	assertTrue (n == 15);
	assertTrue (std::memcmp(buffer, "Even More Bytes", 15) == 0);
}


void DialogSocketTest::testReceiveStatusMessageAtEndOfConnection()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	const auto pDS = std::make_shared<DialogSocket>(server.address());
	StreamSocket peer = server.acceptConnection();
	const std::string reply("100-x\r\n");
	peer.sendBytes(reply.data(), static_cast<int>(reply.size()));
	peer.close();

	std::packaged_task<std::pair<int, std::string>()> task([pDS]()
		{
			std::string message;
			const int status = pDS->receiveStatusMessage(message);
			return std::make_pair(status, message);
		});
	std::future<std::pair<int, std::string>> done = task.get_future();
	std::thread worker(std::move(task));
	if (done.wait_for(std::chrono::seconds(5)) != std::future_status::ready)
	{
		// The call cannot be interrupted; the worker owns the socket and is left running.
		worker.detach();
		failmsg("receiveStatusMessage() does not return after the peer closed the connection");
	}
	worker.join();
	const auto [status, message] = done.get();
	assertEqual (0, status);
	assertEqual ("100-x", message);
}


void DialogSocketTest::testSendMessageRejectsCRLF()
{
	EchoServer echoServer;
	DialogSocket ds;
	ds.connect(SocketAddress("127.0.0.1", echoServer.port()));
	ds.setReceiveTimeout(Poco::Timespan(5, 0));

	try
	{
		ds.sendMessage("NOOP\r\nQUIT");
		fail("CR LF in message - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}

	try
	{
		ds.sendMessage("CMD", "a\r\nB");
		fail("CR LF in argument - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}

	try
	{
		ds.sendMessage("PUT", "local.txt", "remote.txt\nB");
		fail("LF in second argument - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}

	try
	{
		ds.sendMessage("PUT", "local.txt\r", "remote.txt");
		fail("CR in first argument - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}

	ds.sendMessage("Hello, world!");
	std::string str;
	ds.receiveMessage(str);
	assertTrue (str == "Hello, world!");
}


void DialogSocketTest::testSwap()
{
	static_assert(std::is_nothrow_swappable_v<DialogSocket>);

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	DialogSocket ds1(server.address());
	StreamSocket peer1 = server.acceptConnection();
	DialogSocket ds2(server.address());
	StreamSocket peer2 = server.acceptConnection();
	const std::string lines("first\r\nsecond\r\n");
	peer1.sendBytes(lines.data(), static_cast<int>(lines.size()));
	peer1.close();

	std::string message;
	assertTrue (ds1.receiveMessage(message));
	assertEqual ("first", message);

	swap(ds1, ds2);
	const std::string line("0123456789abcdefghij\r\n");
	peer2.sendBytes(line.data(), static_cast<int>(line.size()));
	assertTrue (ds1.receiveMessage(message));
	assertEqual ("0123456789abcdefghij", message);
	assertTrue (ds2.receiveMessage(message));
	assertEqual ("second", message);

	DialogSocket ds3(server.address());
	ds3.setReceiveTimeout(Poco::Timespan(5, 0));
	StreamSocket peer3 = server.acceptConnection();
	const std::string unread("one\r\ntwo\r\n");
	peer3.sendBytes(unread.data(), static_cast<int>(unread.size()));
	peer3.close();
	assertTrue (waitForBytes(ds3, static_cast<int>(unread.size())));
	assertTrue (ds3.receiveMessage(message));
	assertEqual ("one", message);
	const SocketImpl* pImpl = ds3.impl();
	DialogSocket source(server.address());
	const DialogSocket destination(std::move(source));
	swap(ds3, source);
	assertTrue (source.impl() == pImpl);
	assertTrue (source.receiveMessage(message));
	assertEqual ("two", message);
	assertTrue (ds3.isNull());
}


void DialogSocketTest::testMoveFromSocket()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	const std::string line("hello\r\n");
	std::string message;

	StreamSocket ss(server.address());
	StreamSocket peer1 = server.acceptConnection();
	const SocketImpl* pImpl1 = ss.impl();
	DialogSocket ds1(std::move(ss));
	assertTrue (ds1.impl() == pImpl1);
	assertTrue (ss.isNull()); // NOLINT(bugprone-use-after-move)
	ds1.setReceiveTimeout(Poco::Timespan(5, 0));
	peer1.sendBytes(line.data(), static_cast<int>(line.size()));
	assertTrue (ds1.receiveMessage(message));
	assertEqual ("hello", message);

	Socket s1 = StreamSocket(server.address());
	StreamSocket peer2 = server.acceptConnection();
	const SocketImpl* pImpl2 = s1.impl();
	DialogSocket ds2(std::move(s1));
	assertTrue (ds2.impl() == pImpl2);
	assertTrue (s1.isNull()); // NOLINT(bugprone-use-after-move)
	ds2.setReceiveTimeout(Poco::Timespan(5, 0));
	peer2.sendBytes(line.data(), static_cast<int>(line.size()));
	assertTrue (ds2.receiveMessage(message));
	assertEqual ("hello", message);

	Socket s2 = StreamSocket(server.address());
	const SocketImpl* pImpl3 = s2.impl();
	const DialogSocket ds3 = std::move(s2);
	assertTrue (ds3.impl() == pImpl3);
	assertTrue (s2.isNull()); // NOLINT(bugprone-use-after-move)

	Socket datagram = DatagramSocket();
	try
	{
		const DialogSocket incompatible(std::move(datagram));
		fail("incompatible socket - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (datagram.isNull());

	const DialogSocket withoutImpl(std::move(s1));
	assertTrue (withoutImpl.isNull());
}


void DialogSocketTest::testMovedFromThrows()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	DialogSocket a(server.address());
	a.setReceiveTimeout(Poco::Timespan(5, 0));
	StreamSocket peer = server.acceptConnection();
	DialogSocket b(std::move(a));
	assertTrue (a.isNull());

	std::string message;
	char buffer[1] = {};
	try
	{
		(void) a.get(); // NOLINT(bugprone-use-after-move)
		fail("get() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	try
	{
		(void) a.peek();
		fail("peek() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	try
	{
		a.receiveMessage(message);
		fail("receiveMessage() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	try
	{
		a.receiveStatusMessage(message);
		fail("receiveStatusMessage() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	try
	{
		a.receiveRawBytes(buffer, 1);
		fail("receiveRawBytes() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	try
	{
		a.sendMessage("x");
		fail("sendMessage() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	try
	{
		a.sendByte('x');
		fail("sendByte() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	a.close();
	const DialogSocket copy(a);
	assertTrue (copy.isNull());

	a = b;
	const std::string line("line\r\n");
	peer.sendBytes(line.data(), static_cast<int>(line.size()));
	assertTrue (a.receiveMessage(message));
	assertEqual ("line", message);
}


void DialogSocketTest::testMoveKeepsUnreadBytes()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	const std::string lines("one\r\ntwo\r\nthr");
	std::string message;

	DialogSocket a(server.address());
	a.setReceiveTimeout(Poco::Timespan(5, 0));
	StreamSocket peerA = server.acceptConnection();
	peerA.sendBytes(lines.data(), static_cast<int>(lines.size()));
	peerA.close();
	assertTrue (waitForBytes(a, static_cast<int>(lines.size())));
	assertTrue (a.receiveMessage(message));
	assertEqual ("one", message);
	assertEqual (0, a.available());

	DialogSocket b(std::move(a));
	assertTrue (b.receiveMessage(message));
	assertEqual ("two", message);
	assertFalse (b.receiveMessage(message));
	assertEqual ("thr", message);

	DialogSocket c(server.address());
	c.setReceiveTimeout(Poco::Timespan(5, 0));
	StreamSocket peerC = server.acceptConnection();
	peerC.sendBytes(lines.data(), static_cast<int>(lines.size()));
	peerC.close();
	assertTrue (waitForBytes(c, static_cast<int>(lines.size())));
	assertTrue (c.receiveMessage(message));
	assertEqual ("one", message);
	assertEqual (0, c.available());

	DialogSocket d;
	d = std::move(c);
	assertTrue (d.receiveMessage(message));
	assertEqual ("two", message);
	assertFalse (d.receiveMessage(message));
	assertEqual ("thr", message);
}


void DialogSocketTest::testBaseMovedOut()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	DialogSocket a(server.address());
	a.setReceiveTimeout(Poco::Timespan(5, 0));
	StreamSocket peer = server.acceptConnection();
	const std::string lines("one\r\ntwo\r\nthr");
	peer.sendBytes(lines.data(), static_cast<int>(lines.size()));
	peer.close();
	assertTrue (waitForBytes(a, static_cast<int>(lines.size())));
	std::string message;
	assertTrue (a.receiveMessage(message));
	assertEqual ("one", message);
	assertEqual (0, a.available());

	const StreamSocket s(std::move(a));
	assertFalse (s.isNull());

	char buffer[1] = {};
	try
	{
		(void) a.get(); // NOLINT(bugprone-use-after-move)
		fail("get() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	try
	{
		(void) a.peek();
		fail("peek() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	try
	{
		a.receiveMessage(message);
		fail("receiveMessage() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	try
	{
		a.receiveStatusMessage(message);
		fail("receiveStatusMessage() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	try
	{
		a.receiveRawBytes(buffer, 1);
		fail("receiveRawBytes() - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
}


void DialogSocketTest::testMoveAssignment()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	DialogSocket a(server.address());
	StreamSocket peerA = server.acceptConnection();
	peerA.setReceiveTimeout(Poco::Timespan(5, 0));
	DialogSocket b(server.address());
	b.setReceiveTimeout(Poco::Timespan(5, 0));
	StreamSocket peerB = server.acceptConnection();
	const SocketImpl* pImplB = b.impl();
	a = std::move(b);
	assertTrue (a.impl() == pImplB);
	assertTrue (b.isNull()); // NOLINT(bugprone-use-after-move)
	char c = 0;
	assertEqual (0, peerA.receiveBytes(&c, 1));

	const std::string lines("one\r\ntwo\r\n");
	peerB.sendBytes(lines.data(), static_cast<int>(lines.size()));
	assertTrue (waitForBytes(a, static_cast<int>(lines.size())));
	std::string message;
	assertTrue (a.receiveMessage(message));
	assertEqual ("one", message);

	Socket s = StreamSocket(server.address());
	s.setReceiveTimeout(Poco::Timespan(5, 0));
	StreamSocket peerS = server.acceptConnection();
	const SocketImpl* pImplS = s.impl();
	a = std::move(s);
	assertTrue (a.impl() == pImplS);
	assertTrue (s.isNull()); // NOLINT(bugprone-use-after-move)
	const std::string moreLines("three\r\nfour\r\n");
	peerS.sendBytes(moreLines.data(), static_cast<int>(moreLines.size()));
	assertTrue (waitForBytes(a, static_cast<int>(moreLines.size())));
	assertTrue (a.receiveMessage(message));
	assertEqual ("three", message);

	Socket datagram = DatagramSocket();
	try
	{
		a = std::move(datagram);
		fail("incompatible socket - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (datagram.isNull());
	assertTrue (a.impl() == pImplS);
	assertTrue (a.receiveMessage(message));
	assertEqual ("four", message);

	a = std::move(s);
	assertTrue (a.isNull());
}


void DialogSocketTest::testSelfAssignment()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	DialogSocket a(server.address());
	a.setReceiveTimeout(Poco::Timespan(5, 0));
	StreamSocket peer = server.acceptConnection();
	const std::string lines("one\r\ntwo\r\nthree\r\nfour\r\nfive\r\n");
	peer.sendBytes(lines.data(), static_cast<int>(lines.size()));
	peer.close();
	assertTrue (waitForBytes(a, static_cast<int>(lines.size())));
	std::string message;
	assertTrue (a.receiveMessage(message));
	assertEqual ("one", message);
	assertEqual (0, a.available());

	DialogSocket& self = a;
	Socket& base = a;
	const SocketImpl* pImpl = a.impl();

	a = self;
	assertTrue (a.impl() == pImpl);
	assertTrue (a.receiveMessage(message));
	assertEqual ("two", message);

	a = base;
	assertTrue (a.impl() == pImpl);
	assertTrue (a.receiveMessage(message));
	assertEqual ("three", message);

	a = std::move(self);
	assertTrue (a.impl() == pImpl);
	assertTrue (a.receiveMessage(message));
	assertEqual ("four", message);

	a = std::move(base);
	assertTrue (a.impl() == pImpl);
	assertTrue (a.receiveMessage(message));
	assertEqual ("five", message);
}


void DialogSocketTest::setUp()
{
}


void DialogSocketTest::tearDown()
{
}


CppUnit::Test* DialogSocketTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("DialogSocketTest");

	CppUnit_addTest(pSuite, DialogSocketTest, testDialogSocket);
	CppUnit_addTest(pSuite, DialogSocketTest, testReceiveStatusMessageAtEndOfConnection);
	CppUnit_addTest(pSuite, DialogSocketTest, testSendMessageRejectsCRLF);
	CppUnit_addTest(pSuite, DialogSocketTest, testSwap);
	CppUnit_addTest(pSuite, DialogSocketTest, testMoveFromSocket);
	CppUnit_addTest(pSuite, DialogSocketTest, testMovedFromThrows);
	CppUnit_addTest(pSuite, DialogSocketTest, testMoveKeepsUnreadBytes);
	CppUnit_addTest(pSuite, DialogSocketTest, testBaseMovedOut);
	CppUnit_addTest(pSuite, DialogSocketTest, testMoveAssignment);
	CppUnit_addTest(pSuite, DialogSocketTest, testSelfAssignment);

	return pSuite;
}
