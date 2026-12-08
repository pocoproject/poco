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
#include "Poco/Net/DialogSocket.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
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


using Poco::Net::DialogSocket;
using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::StreamSocket;
using Poco::InvalidArgumentException;


DialogSocketTest::DialogSocketTest(const std::string& name): CppUnit::TestCase(name)
{
}


DialogSocketTest::~DialogSocketTest()
{
}


void DialogSocketTest::testDialogSocket()
{
	static_assert(std::is_nothrow_copy_assignable_v<DialogSocket>);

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

	return pSuite;
}
