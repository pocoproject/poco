//
// PollSetTest.cpp
//
// Copyright (c) 2016, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "PollSetTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "EchoServer.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/DatagramSocket.h"
#include "Poco/Net/StreamSocketImpl.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/PollSet.h"
#include "Poco/Clock.h"
#include "Poco/Stopwatch.h"
#include "Poco/Event.h"
#include <algorithm>
#include <atomic>
#include <barrier>
#include <chrono>
#include <future>
#include <iostream>
#include <iterator>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>
#if defined(POCO_OS_FAMILY_UNIX)
#include "InterruptingSignal.h"
#include <csignal>
#include <fcntl.h>
#include <pthread.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#if POCO_OS == POCO_OS_LINUX
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <sys/syscall.h>
#endif
#if defined(POCO_OS_FAMILY_WINDOWS)
#include <iphlpapi.h>
#endif


using Poco::Net::Socket;
using Poco::Net::StreamSocket;
using Poco::Net::DatagramSocket;
using Poco::Net::StreamSocketImpl;
using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::ConnectionRefusedException;
using Poco::Net::InvalidSocketException;
using Poco::Net::PollSet;
using Poco::Timespan;
using Poco::IOException;
using Poco::Stopwatch;
using Poco::Thread;


namespace {

class Poller : public Poco::Runnable
{
public:
	Poller(PollSet& pollSet, const Timespan& timeout): _pollSet(pollSet),
		_timeout(timeout)
	{
	}

	void run() override
	{
		_running = true;
		_pollSet.poll(_timeout);
		_running = false;
	}

	bool isRunning()
	{
		return _running;
	}

private:
	PollSet& _pollSet;
	Timespan _timeout;
	std::atomic<bool> _running = false;
};


#if defined(POCO_OS_FAMILY_UNIX)
std::set<int> inheritableDescriptors()
{
	// The limit of open descriptors can be very large; the descriptors
	// of the test runner are far below this bound.
	static constexpr long MAX_DESCRIPTORS = 65536;

	std::set<int> result;
	const int end = static_cast<int>(std::min(::sysconf(_SC_OPEN_MAX), MAX_DESCRIPTORS));
	for (int fd = 0; fd < end; ++fd)
	{
		int flags = ::fcntl(fd, F_GETFD);
		if (flags != -1 && (flags & FD_CLOEXEC) == 0)
			result.insert(fd);
	}
	return result;
}


class DescriptorLimit
	/// Raises the limit of open descriptors to at least the given number, if
	/// the hard limit allows it, and restores it when destroyed.
{
public:
	explicit DescriptorLimit(rlim_t count)
	{
		if (::getrlimit(RLIMIT_NOFILE, &_previous) != 0) return;
		rlimit raised = _previous;
		if (raised.rlim_cur < count) raised.rlim_cur = std::min(count, raised.rlim_max);
		_sufficient = ::setrlimit(RLIMIT_NOFILE, &raised) == 0 && raised.rlim_cur >= count;
	}

	~DescriptorLimit()
	{
		::setrlimit(RLIMIT_NOFILE, &_previous);
	}

	DescriptorLimit() = delete;
	DescriptorLimit(const DescriptorLimit&) = delete;
	DescriptorLimit(DescriptorLimit&&) = delete;
	DescriptorLimit& operator = (const DescriptorLimit&) = delete;
	DescriptorLimit& operator = (DescriptorLimit&&) = delete;

	[[nodiscard]] bool sufficient() const
	{
		return _sufficient;
	}

private:
	rlimit _previous{};
	bool   _sufficient = false;
};
#endif


#if defined(POCO_OS_FAMILY_WINDOWS)
std::set<Poco::UInt16> loopbackDatagramPorts()
	/// Returns the UDP ports of the system that are bound to 127.0.0.1.
{
	std::vector<char> buffer;
	DWORD size = 0;
	DWORD rc = ERROR_INSUFFICIENT_BUFFER;
	while (rc == ERROR_INSUFFICIENT_BUFFER)
	{
		buffer.resize(size);
		rc = ::GetExtendedUdpTable(buffer.data(), &size, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0);
	}
	std::set<Poco::UInt16> ports;
	if (rc == NO_ERROR)
	{
		const auto* pTable = reinterpret_cast<const MIB_UDPTABLE_OWNER_PID*>(buffer.data());
		for (DWORD i = 0; i < pTable->dwNumEntries; ++i)
		{
			const MIB_UDPROW_OWNER_PID& row = pTable->table[i];
			if (row.dwLocalAddr == ::htonl(INADDR_LOOPBACK))
				ports.insert(::ntohs(static_cast<u_short>(row.dwLocalPort)));
		}
	}
	return ports;
}
#endif


#if POCO_OS == POCO_OS_LINUX
bool waitUntilBlocked(long threadId)
	/// Waits until the thread sleeps in a system call.
	/// Returns false if it does not within 10 seconds.
{
	const std::string path = "/proc/self/task/" + std::to_string(threadId) + "/stat";
	const Poco::Clock start;
	while (!start.isElapsed(10*Timespan::SECONDS))
	{
		std::ifstream istr(path);
		std::string stat;
		std::getline(istr, stat);
		// The state follows the name of the thread, which is in parentheses.
		const std::size_t pos = stat.rfind(") ");
		if (pos != std::string::npos && stat.compare(pos + 2, 1, "S") == 0) return true;
		Thread::sleep(1);
	}
	return false;
}


int openEventDescriptor(const std::set<int>& ignored)
	/// Returns an eventfd of the process that is not in ignored, or -1.
{
	static constexpr int MAX_DESCRIPTOR = 1024;

	for (int fd = 0; fd < MAX_DESCRIPTOR; ++fd)
	{
		char target[64] = {};
		const std::string path = "/proc/self/fd/" + std::to_string(fd);
		if (!ignored.contains(fd) && ::readlink(path.c_str(), target, sizeof(target) - 1) > 0 &&
			std::string(target) == "anon_inode:[eventfd]") return fd;
	}
	return -1;
}
#endif


}


PollSetTest::PollSetTest(const std::string& name): CppUnit::TestCase(name)
{
}


PollSetTest::~PollSetTest() = default;


void PollSetTest::testAddUpdate()
{
	EchoServer echoServer1;
	EchoServer echoServer2;
	StreamSocket ss1;
	StreamSocket ss2;

	ss1.connect(SocketAddress("127.0.0.1", echoServer1.port()));
	ss2.connect(SocketAddress("127.0.0.1", echoServer2.port()));

	PollSet ps;
	assertTrue(ps.empty());
	ps.add(ss1, PollSet::POLL_READ);
	assertTrue(!ps.empty());
	assertTrue(ps.has(ss1));
	assertTrue(!ps.has(ss2));

	// nothing readable
	Stopwatch sw;
	sw.start();
	Timespan timeout(1000000);
	assertTrue (ps.poll(timeout).empty());
	assertTrue (sw.elapsed() >= 900000);
	sw.restart();

	ps.add(ss2, PollSet::POLL_READ);
	assertTrue(!ps.empty());
	assertTrue(ps.has(ss1));
	assertTrue(ps.has(ss2));

	// ss1 must be writable, if polled for
	ps.add(ss1, PollSet::POLL_WRITE);
	PollSet::SocketModeMap sm = ps.poll(timeout);
	assertTrue (sm.contains(ss1));
	assertTrue (!sm.contains(ss2));
	assertTrue (sm.find(ss1)->second & PollSet::POLL_WRITE);
	assertTrue (sw.elapsed() < 1100000);

	ps.add(ss1, PollSet::POLL_READ);

	ss1.setBlocking(true);
	ss1.sendBytes("hello", 5);
	while (!ss1.poll(Timespan(0, 10000), Socket::SELECT_READ))
		Poco::Thread::sleep(10);
	sw.restart();
	sm = ps.poll(timeout);
	assertTrue (sm.contains(ss1));
	assertTrue (!sm.contains(ss2));
	assertTrue (sm.find(ss1)->second & PollSet::POLL_READ);
	assertTrue (sw.elapsed() < 1100000);

	char buffer[256];
	int n = ss1.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");

	ss2.setBlocking(true);
	ss2.sendBytes("HELLO", 5);
	sw.restart();
	ps.remove(ss1);
	sm = ps.poll(timeout);
	assertTrue (!sm.contains(ss1));
	assertTrue (sm.contains(ss2));
	assertTrue (sm.find(ss2)->second & PollSet::POLL_READ);
	assertTrue (sw.elapsed() < 1100000);

	n = ss2.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "HELLO");

	ps.remove(ss2);
	assertTrue(ps.empty());
	assertTrue(!ps.has(ss1));
	assertTrue(!ps.has(ss2));

	ss2.sendBytes("HELLO", 5);
	sw.restart();
	sm = ps.poll(timeout);
	assertTrue (sm.empty());

	n = ss2.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "HELLO");

	ss1.close();
	ss2.close();
}


void PollSetTest::testTimeout()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	PollSet ps;
	ps.add(ss, PollSet::POLL_READ);
	Timespan timeout(1000000);
	Stopwatch sw; sw.start();
	PollSet::SocketModeMap sm = ps.poll(timeout);
	sw.stop();
	assertTrue(sm.empty());
	assertTrue(sw.elapsed() >= 900000);

	ss.sendBytes("hello", 5);
	sw.restart();
	sm = ps.poll(timeout);
	sw.stop();
	assertTrue(ps.poll(timeout).size() == 1);

	char buffer[5];
	ss.receiveBytes(buffer, sizeof(buffer));

	sw.restart();
	sm = ps.poll(timeout);
	sw.stop();
	assertTrue(sm.empty());
	assertTrue(sw.elapsed() >= 900000);
}


void PollSetTest::testPollNB()
{
	EchoServer echoServer1;
	StreamSocket ss1;

	ss1.connectNB(SocketAddress("127.0.0.1", echoServer1.port()));

	PollSet ps;
	assertTrue(ps.empty());
	ps.add(ss1, PollSet::POLL_READ);
	ps.add(ss1, PollSet::POLL_WRITE);
	assertTrue(!ps.empty());
	assertTrue(ps.has(ss1));

	while (!ss1.poll(Timespan(0, 10000), Socket::SELECT_WRITE))
		Poco::Thread::sleep(10);

	Timespan timeout(1000000);
	PollSet::SocketModeMap sm;
	while (sm.empty()) sm = ps.poll(timeout);
	assertTrue(sm.contains(ss1));
	assertTrue(sm.find(ss1)->second & PollSet::POLL_WRITE);

	ss1.setBlocking(true);
	ss1.sendBytes("hello", 5);
	while (!ss1.poll(Timespan(0, 10000), Socket::SELECT_READ))
		Poco::Thread::sleep(10);
	char buffer[256];
	sm = ps.poll(timeout);
	assertTrue(sm.contains(ss1));
	assertTrue(sm.find(ss1)->second & PollSet::POLL_READ);

	int n = ss1.receiveBytes(buffer, sizeof(buffer));
	assertTrue(n == 5);
	assertTrue(std::string(buffer, n) == "hello");
}


void PollSetTest::testPoll()
{
	EchoServer echoServer1;
	EchoServer echoServer2;
	StreamSocket ss1;
	StreamSocket ss2;

	ss1.connect(SocketAddress("127.0.0.1", echoServer1.port()));
	ss2.connect(SocketAddress("127.0.0.1", echoServer2.port()));

	PollSet ps;
	assertTrue(ps.empty());
	ps.add(ss1, PollSet::POLL_READ);
	assertTrue(!ps.empty());
	assertTrue(ps.has(ss1));
	assertTrue(!ps.has(ss2));

	// nothing readable
	Stopwatch sw;
	sw.start();
	Timespan timeout(1000000);
	assertTrue (ps.poll(timeout).empty());
	assertTrue (sw.elapsed() >= 900000);
	sw.restart();

	ps.add(ss2, PollSet::POLL_READ);
	assertTrue(!ps.empty());
	assertTrue(ps.has(ss1));
	assertTrue(ps.has(ss2));

	// ss1 must be writable, if polled for
	ps.update(ss1, PollSet::POLL_READ | PollSet::POLL_WRITE);
	PollSet::SocketModeMap sm = ps.poll(timeout);
	assertTrue (sm.contains(ss1));
	assertTrue (!sm.contains(ss2));
	assertTrue (sm.find(ss1)->second | PollSet::POLL_WRITE);
	assertTrue (sw.elapsed() < 1100000);

	ps.update(ss1, PollSet::POLL_READ);

	ss1.setBlocking(true);
	ss1.sendBytes("hello", 5);
	while (!ss1.poll(Timespan(0, 10000), Socket::SELECT_READ))
		Poco::Thread::sleep(10);
	char buffer[256];
	sw.restart();
	sm = ps.poll(timeout);
	assertTrue (sm.contains(ss1));
	assertTrue (!sm.contains(ss2));
	assertTrue (sm.find(ss1)->second & PollSet::POLL_READ);
	assertTrue (sw.elapsed() < 1100000);

	int n = ss1.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");

	ss2.setBlocking(true);
	ss2.sendBytes("HELLO", 5);
	while (!ss2.poll(Timespan(0, 10000), Socket::SELECT_READ))
		Poco::Thread::sleep(10);
	sw.restart();
	sm = ps.poll(timeout);
	assertTrue (!sm.contains(ss1));
	assertTrue (sm.contains(ss2));
	assertTrue (sm.find(ss2)->second & PollSet::POLL_READ);
	assertTrue (sw.elapsed() < 1100000);

	n = ss2.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "HELLO");

	ps.remove(ss2);
	ps.update(ss1, Socket::SELECT_READ);
	assertTrue(!ps.empty());
	assertTrue(ps.has(ss1));
	assertTrue(!ps.has(ss2));

	ss2.sendBytes("HELLO", 5);
	sw.restart();
	sm = ps.poll(timeout);
	assertTrue (sm.empty());

	n = ss2.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "HELLO");

	ss1.close();
	ss2.close();
}


void PollSetTest::testPollNoServer()
{
	StreamSocket ss1(SocketAddress::IPv4);
	StreamSocket ss2(SocketAddress::IPv4);

	PollSet ps;
	assertTrue(ps.empty());
	ps.add(ss1, PollSet::POLL_READ | PollSet::POLL_WRITE | PollSet::POLL_ERROR);
	ps.add(ss2, PollSet::POLL_READ | PollSet::POLL_WRITE | PollSet::POLL_ERROR);
	assertTrue(!ps.empty());
	assertTrue(ps.has(ss1));
	assertTrue(ps.has(ss2));

	// should be like this, but Linux epoll disagrees ...
	//assertEqual(0, static_cast<int>(ps.poll(Timespan(100)).size()));

	ss1.setBlocking(true);
	ss2.setBlocking(true);
	try
	{
		ss1.connect(SocketAddress("127.0.0.1", 0xFFFF));
		fail("connection must fail", __LINE__, __FILE__);
	}
	catch (Poco::Net::ConnectionRefusedException&) {}
	catch (Poco::Net::NetException&) {}
	catch (Poco::Exception&) {}

	try
	{
		ss2.connect(SocketAddress("127.0.0.1", 0xFFFF));
		fail("connection must fail", __LINE__, __FILE__);
	}
	catch (Poco::Net::ConnectionRefusedException&) {}
	catch (Poco::Net::NetException&) {}
	catch (Poco::Exception&) {}

	assertEqual(2, ps.poll(Timespan(1000000)).size());
}


void PollSetTest::testPollClosedServer()
{
	EchoServer echoServer1;
	EchoServer echoServer2;

	StreamSocket ss1(SocketAddress::IPv4);
	StreamSocket ss2(SocketAddress::IPv4);

	PollSet ps;
	assertTrue(ps.empty());
	ps.add(ss1, PollSet::POLL_READ);
	ps.add(ss2, PollSet::POLL_READ);
	assertTrue(!ps.empty());
	assertTrue(ps.has(ss1));
	assertTrue(ps.has(ss2));

	//assertEqual(0, static_cast<int>(ps.poll(Timespan(100)).size()));

	ss1.connect(SocketAddress("127.0.0.1", echoServer1.port()));
	ss2.connect(SocketAddress("127.0.0.1", echoServer2.port()));

	std::string str = "HELLO";
	int len = static_cast<int>(str.length());

	echoServer1.stop();
	// echoServer is blocked waiting for data, send some
	assertTrue (len == ss1.sendBytes(str.data(), len));
	// the stop flag should kick in, wait for it ...
	Stopwatch sw; sw.start();
	while (!echoServer1.done())
	{
		Thread::sleep(10);
		int secs = sw.elapsedSeconds();
		if (secs > 10)
		{
			fail(Poco::format("testPollClosedServer(1) timed out "
				"waiting on server after %ds", secs), __LINE__);
		}
	}
	char buffer[5];
	int n = ss1.receiveBytes(buffer, sizeof(buffer));
	assertTrue(n == 0);
	auto smm = ps.poll(Timespan(1000000));
	assertEqual(1, smm.size());
	assertTrue(ss1 == smm.begin()->first);
	ps.remove(ss1);
	assertTrue(!ps.empty());
	assertTrue(!ps.has(ss1));
	assertTrue(ps.has(ss2));
	echoServer2.stop();
	assertTrue (len == ss2.sendBytes(str.data(), len));
	sw.restart();
	while (!echoServer2.done())
	{
		Thread::sleep(10);
		int secs = sw.elapsedSeconds();
		if (secs > 10)
		{
			fail(Poco::format("testPollClosedServer(2) timed out "
				"waiting on server after %ds", secs), __LINE__);
		}
	}
	n = ss2.receiveBytes(buffer, sizeof(buffer));
	assertTrue(n == 0);
	smm = ps.poll(Timespan(1000000));
	assertEqual(1, smm.size());
	assertTrue(ss2 == smm.begin()->first);

	// socket closed or error
	assertTrue(0 >= ss1.receiveBytes(nullptr, 0));
	assertTrue(0 >= ss2.receiveBytes(nullptr, 0));
}


void PollSetTest::testPollSetWakeUp()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined (POCO_HAVE_FD_POLL)
	PollSet ps;
	Timespan timeout(100000000); // 100 seconds
	Poller poller(ps, timeout);
	Thread t;
	Stopwatch sw;
	sw.start();
	t.start(poller);
	while (!poller.isRunning()) Thread::sleep(100);
	ps.wakeUp();
	t.join();
	sw.stop();
	assertFalse (poller.isRunning());
	assertTrue(sw.elapsedSeconds() < 1);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_EPOLL
}


void PollSetTest::testClear()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	PollSet ps;

	ps.add(ss, PollSet::POLL_READ);
	PollSet::SocketModeMap sm = ps.poll(0);
	assertTrue(sm.empty());

	ss.sendBytes("hello", 5);
	assertTrue(ps.poll(100000).size() == 1);

	char buffer[5];
	ss.receiveBytes(buffer, sizeof(buffer));

	ps.clear();
	ps.add(ss, PollSet::POLL_READ);
	sm = ps.poll(0);
	assertTrue(sm.empty());

	ss.sendBytes(buffer, 5);
	assertTrue(ps.poll(100000).size() == 1);

	ss.receiveBytes(buffer, sizeof(buffer));
}


void PollSetTest::testCloseOnExec()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// Windows has no table of descriptors to walk through.
	const std::set<int> before = inheritableDescriptors();

	PollSet ps;
	assertTrue (inheritableDescriptors() == before);

	ps.clear();
	assertTrue (inheritableDescriptors() == before);
#endif
}


void PollSetTest::testClosedSocketIsRejected()
{
	StreamSocket ss(SocketAddress::IPv4);
	ss.close();

	PollSet ps;
	try
	{
		ps.add(ss, PollSet::POLL_READ);
		fail("closed socket - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
	assertTrue (ps.empty());

	try
	{
		ps.update(ss, PollSet::POLL_READ);
		fail("closed socket - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
	assertTrue (ps.empty());
}


void PollSetTest::testSocketWithoutImpl()
{
	PollSet ps;

	StreamSocket ss(SocketAddress::IPv4);
	const StreamSocket moved(std::move(ss));
	try
	{
		ps.add(ss, PollSet::POLL_READ); // NOLINT(bugprone-use-after-move)
		fail("socket without SocketImpl - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
	try
	{
		ps.update(ss, PollSet::POLL_READ);
		fail("socket without SocketImpl - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
	ps.remove(ss);
	assertTrue (!ps.has(ss));
	assertTrue (ps.empty());

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket a(server.address());
	ps.add(a, PollSet::POLL_READ);
	StreamSocket b(std::move(a));
	assertTrue (ps.has(b));
	assertTrue (!ps.has(a));
	ps.remove(a); // NOLINT(bugprone-use-after-move)
	assertTrue (ps.has(b));
	ps.remove(b);
	assertTrue (!ps.has(b));
	assertTrue (ps.empty());
}


void PollSetTest::testClosedSocketIsNotReported()
{
	// The peers are accepted before the close, so that no new descriptor
	// takes over the number of the closed one.
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss1(server.address());
	StreamSocket peer1 = server.acceptConnection();
	StreamSocket ss2(server.address());
	StreamSocket peer2 = server.acceptConnection();

	PollSet ps;
	ps.add(ss1, PollSet::POLL_READ);
	ps.add(ss2, PollSet::POLL_READ);
	assertTrue (ps.poll(0).empty());

	ss1.close();
	Timespan timeout(1000000);
	Stopwatch sw; sw.start();
	PollSet::SocketModeMap sm = ps.poll(timeout);
	sw.stop();
	assertTrue (sm.empty());
	assertTrue (sw.elapsed() >= 900000);
	assertTrue (ps.has(ss1));
	assertTrue (ps.size() == 2);

	peer2.sendBytes("hello", 5);
	sm = ps.poll(timeout);
	assertTrue (sm.size() == 1);
	assertTrue (sm.contains(ss2));

	ss2.close();
	sw.restart();
	sm = ps.poll(timeout);
	sw.stop();
	assertTrue (sm.empty());
	assertTrue (sw.elapsed() >= 900000);
}


void PollSetTest::testReusedDescriptorIsNotReported()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(ss, PollSet::POLL_READ);
	assertTrue (ps.poll(0).empty());

	ss.close();
	// On POSIX systems this socket gets the number of the closed descriptor.
	StreamSocket other(server.address());
	StreamSocket otherPeer = server.acceptConnection();
	otherPeer.sendBytes("hello", 5);

	Timespan timeout(1000000);
	Stopwatch sw; sw.start();
	PollSet::SocketModeMap sm = ps.poll(timeout);
	sw.stop();
	assertTrue (sm.empty());
	assertTrue (sw.elapsed() >= 900000);
}


void PollSetTest::testReusedDescriptorGetsNewMode()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	for (bool pollBeforeClose: {false, true})
	{
		StreamSocket ss(server.address());
		StreamSocket peer = server.acceptConnection();

		PollSet ps;
		ps.add(ss, PollSet::POLL_WRITE);
		if (pollBeforeClose) assertTrue (ps.poll(0).size() == 1);

		ss.close();
		// On POSIX systems this socket gets the number of the closed descriptor.
		StreamSocket other(server.address());
		StreamSocket otherPeer = server.acceptConnection();
		ps.add(other, PollSet::POLL_READ);
		// A second add() keeps the mode of the closed socket out as well.
		ps.add(other, PollSet::POLL_READ);
		assertTrue (ps.poll(Timespan(200000)).empty());

		otherPeer.sendBytes("hello", 5);
		PollSet::SocketModeMap sm = ps.poll(Timespan(1000000));
		assertTrue (sm.size() == 1);
		assertTrue (sm.contains(other));
		assertTrue (sm.find(other)->second == PollSet::POLL_READ);
	}
}


void PollSetTest::testAddAfterRemove()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(ss, PollSet::POLL_WRITE);
	assertTrue (ps.poll(0).size() == 1);

	ps.remove(ss);
	ps.add(ss, PollSet::POLL_READ);
	assertTrue (ps.poll(Timespan(200000)).empty());
}


void PollSetTest::testAddAfterClear()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(ss, PollSet::POLL_WRITE);
	assertTrue (ps.poll(0).size() == 1);

	ps.clear();
	ps.add(ss, PollSet::POLL_READ);
	assertTrue (ps.poll(Timespan(200000)).empty());
}


void PollSetTest::testAddReopenedSocket()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(ss, PollSet::POLL_READ);
	ss.close();
	// The socket gets a new descriptor.
	ss.connect(server.address());
	StreamSocket newPeer = server.acceptConnection();
	ps.add(ss, PollSet::POLL_READ);

	newPeer.sendBytes("hello", 5);
	PollSet::SocketModeMap sm = ps.poll(Timespan(1, 0));
	assertTrue (sm.size() == 1);
	assertTrue (sm.contains(ss));
	assertTrue (sm.find(ss)->second == PollSet::POLL_READ);
}


void PollSetTest::testHas()
{
	StreamSocket ss1(SocketAddress::IPv4);
	StreamSocket ss2(SocketAddress::IPv4);

	PollSet ps;
	ps.add(ss1, PollSet::POLL_READ);
	assertTrue (ps.has(ss1));
	assertTrue (!ps.has(ss2));

	ss1.close();
	ss2.close();
	assertTrue (ps.has(ss1));
	assertTrue (!ps.has(ss2));
}


void PollSetTest::testRemoveClosedSocket()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());

	PollSet ps;
	ps.add(ss, PollSet::POLL_READ);
	assertTrue (ps.poll(0).empty());

	ss.close();
	// On POSIX systems this socket gets the number of the closed descriptor.
	StreamSocket other(server.address());
	assertTrue (!ps.has(other));

	ps.remove(ss);
	assertTrue (!ps.has(ss));
	assertTrue (ps.empty());
}


void PollSetTest::testRemoveSocketWithSharedDescriptor()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket first(server.address());
	StreamSocket peer = server.acceptConnection();
	StreamSocket second(new StreamSocketImpl(first.impl()->sockfd()));

	PollSet ps;
	ps.add(first, PollSet::POLL_READ);
	ps.add(second, PollSet::POLL_READ);
	ps.remove(first);
	// Pausing a removed socket must leave the other socket's registration intact.
	bool rejected = false;
	try
	{
		ps.update(first, 0);
	}
	catch (IOException&)
	{
		rejected = true;
	}
	// From here on, only the second socket closes the descriptor.
	const bool released = first.impl()->releaseSocket() == second.impl()->sockfd();
	assertTrue (released);
	assertTrue (rejected);

	peer.sendBytes("hello", 5);
	PollSet::SocketModeMap sm = ps.poll(Timespan(1, 0));
	assertTrue (sm.size() == 1);
	assertTrue (sm.contains(second));
	assertTrue (sm.find(second)->second == PollSet::POLL_READ);
}


void PollSetTest::testUpdateSocketWithSharedDescriptor()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket first(server.address());
	StreamSocket peer = server.acceptConnection();
	StreamSocket second(new StreamSocketImpl(first.impl()->sockfd()));

	PollSet ps;
	ps.add(first, PollSet::POLL_READ | PollSet::POLL_WRITE);
	ps.add(second, PollSet::POLL_READ);
	// Where PollSet uses poll(), the second socket has replaced the first one.
	if (ps.has(first)) ps.update(first, PollSet::POLL_READ);
	const bool idle = ps.poll(Timespan(200000)).empty();

	peer.sendBytes("hello", 5);
	const bool reportedAfterUpdate = ps.poll(Timespan(1, 0)).contains(second);
	ps.remove(first);
	const bool reportedAfterRemove = ps.poll(Timespan(1, 0)).contains(second);
	// From here on, only the second socket closes the descriptor.
	assertTrue (first.impl()->releaseSocket() == second.impl()->sockfd());

	assertTrue (idle);
	assertTrue (reportedAfterUpdate);
	assertTrue (reportedAfterRemove);
}


void PollSetTest::testUpdateReopenedSocketWithReusedDescriptor()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_KQUEUE)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	for (bool removeClosed: {false, true})
	{
		StreamSocket closed(server.address());
		StreamSocket closedPeer = server.acceptConnection();
		StreamSocket ss(server.address());
		StreamSocket peer = server.acceptConnection();

		PollSet ps;
		ps.add(closed, PollSet::POLL_READ);
		ps.add(ss, PollSet::POLL_READ);
		closed.close();
		ss.close();
		if (removeClosed) ps.remove(closed);
		// On POSIX systems the socket gets the number of the descriptor closed first.
		ss.connect(server.address());
		ps.update(ss, PollSet::POLL_WRITE);

		PollSet::SocketModeMap sm = ps.poll(Timespan(1, 0));
		assertTrue (sm.size() == 1);
		assertTrue (sm.contains(ss));
		assertTrue (sm.find(ss)->second == PollSet::POLL_WRITE);
	}
#else
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_KQUEUE
}


void PollSetTest::testUpdateWhilePolling()
{
	// ThreadSanitizer reports a data race if update() changes the
	// descriptors that poll() waits on in the other thread. On macOS,
	// ::poll() also writes them back when it returns, so the new mode
	// is lost.
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(ss, PollSet::POLL_READ);
	Poller poller(ps, Timespan(10, 0));
	Thread t;
	t.start(poller);
	while (!poller.isRunning()) Thread::sleep(10);
	Stopwatch sw;
	sw.start();
	while (sw.elapsed() < 100000)
	{
		ps.update(ss, PollSet::POLL_WRITE);
	}
	ps.wakeUp();
	t.join();
	assertFalse (poller.isRunning());

	PollSet::SocketModeMap sm = ps.poll(Timespan(1000000));
	assertTrue (sm.size() == 1);
	assertTrue (sm.contains(ss));
	assertTrue (sm.find(ss)->second == PollSet::POLL_WRITE);
}


void PollSetTest::testRemoveWhileUpdated()
{
	static constexpr int ROUNDS = 20000;
	static constexpr std::chrono::seconds MAX_DURATION(2);

	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket sock(ss.address());
	PollSet ps;
	std::barrier sync(2);
	std::atomic<bool> stop{false};
	std::atomic<int> rounds{ROUNDS};
	Thread reader;
	// Contends for the lock of the set, so that the changes meet between their steps.
	reader.startFunc([&ps, &sock, &stop]
	{
		while (!stop)
		{
			static_cast<void>(ps.has(sock));
			Thread::yield();
		}
	});
	Thread updater;
	updater.startFunc([&ps, &sock, &sync, &rounds]
	{
		for (int i = 0; i < rounds; ++i)
		{
			sync.arrive_and_wait();
			try
			{
				ps.update(sock, PollSet::POLL_WRITE);
			}
			catch (const Poco::Exception&)
			{
				// Removed before the update.
			}
			sync.arrive_and_wait();
		}
	});
	int leftInSet = 0;
	const auto deadline = std::chrono::steady_clock::now() + MAX_DURATION;
	for (int i = 0; i < rounds; ++i)
	{
		// Set while the updater waits for this round, so that both threads end with it.
		if (std::chrono::steady_clock::now() >= deadline) rounds = i + 1;
		ps.add(sock, PollSet::POLL_READ);
		sync.arrive_and_wait();
		ps.remove(sock);
		sync.arrive_and_wait();
		if (ps.has(sock))
		{
			++leftInSet;
			ps.remove(sock);
		}
	}
	updater.join();
	stop = true;
	reader.join();
	assertEqual (0, leftInSet);
}


void PollSetTest::testUpdateBeforePoll()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(ss, PollSet::POLL_WRITE);
	ps.update(ss, PollSet::POLL_READ);
	assertTrue (ps.poll(Timespan(200000)).empty());

	peer.sendBytes("hello", 5);
	PollSet::SocketModeMap sm = ps.poll(Timespan(1000000));
	assertTrue (sm.size() == 1);
	assertTrue (sm.contains(ss));
	assertTrue (sm.find(ss)->second == PollSet::POLL_READ);
}


void PollSetTest::testUpdateNotInSet()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	try
	{
		ps.update(ss, PollSet::POLL_WRITE);
		fail("socket not in the set - must throw");
	}
	catch (IOException&)
	{
	}
	assertTrue (!ps.has(ss));
	assertTrue (ps.empty());

	ps.add(ss, PollSet::POLL_WRITE);
	assertTrue (ps.poll(0).size() == 1);
	ps.remove(ss);
	try
	{
		ps.update(ss, PollSet::POLL_WRITE);
		fail("removed socket - must throw");
	}
	catch (IOException&)
	{
	}
	assertTrue (ps.poll(Timespan(200000)).empty());
}


void PollSetTest::testReplacedSocketGetsNoEventOfPredecessor()
{
	// While one thread polls, this one replaces a socket polled for writing by
	// one polled for reading only, which usually gets the descriptor and the
	// address of the one it replaces. A datagram socket is always writable and
	// the stream socket is never connected, so a POLL_WRITE for a stream socket
	// is an event of the socket it replaced.
	static constexpr int ITERATIONS = 5000;

	PollSet ps;
	std::atomic<bool> stop(false);
	std::atomic<int> foreignEvents(0);
	Poco::Event polled;
	Thread poller;
	poller.startFunc([&ps, &stop, &foreignEvents, &polled]
	{
		while (!stop)
		{
			for (const auto& [socket, mode]: ps.poll(0))
			{
				// A socket in the result may be closed already, so its type is not queried.
				if (dynamic_cast<StreamSocketImpl*>(socket.impl()) != nullptr && (mode & PollSet::POLL_WRITE) != 0)
					++foreignEvents;
			}
			polled.set();
		}
	});

	// Calls from a third thread make the poller wait for the lock after the
	// system call has returned, which widens the window for a replacement.
	Thread contender;
	contender.startFunc([&ps, &stop]
	{
		while (!stop)
		{
			static_cast<void>(ps.size());
		}
	});

	std::optional<StreamSocket> reader;
	bool polling = true;
	for (int i = 0; i < ITERATIONS && polling; ++i)
	{
		if (reader)
		{
			ps.remove(*reader);
			reader->close();
			reader.reset();
		}
		std::optional<DatagramSocket> writer(std::in_place, SocketAddress("127.0.0.1", 0), false);
		ps.add(*writer, PollSet::POLL_WRITE);
		// After one more poll(), the writer is in the descriptors polled next.
		polled.reset();
		polling = polled.tryWait(10000);
		ps.remove(*writer);
		writer->close();
		writer.reset();
		reader.emplace(SocketAddress::IPv4);
		ps.add(*reader, PollSet::POLL_READ);
	}
	stop = true;
	poller.join();
	contender.join();
	assertTrue (polling);
	assertEqual (0, foreignEvents.load());
}


void PollSetTest::testPollInterruptedNoTimeout()
{
#if defined(POCO_OS_FAMILY_UNIX)
	static constexpr long INTERRUPT_AFTER_MS = 100;
	static constexpr long SEND_AFTER_MS = 300;
	static constexpr long MIN_ELAPSED_MS = 250;

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();
	PollSet ps;
	ps.add(ss, PollSet::POLL_READ);

	const InterruptingSignal signal;

	// the peer sends only after the poll was interrupted
	const pthread_t poller = pthread_self();
	Stopwatch sw;
	sw.start();
	Thread peerThread;
	peerThread.startFunc([&peer, poller]
		{
			Thread::sleep(INTERRUPT_AFTER_MS);
			pthread_kill(poller, SIGUSR1);
			Thread::sleep(SEND_AFTER_MS - INTERRUPT_AFTER_MS);
			try
			{
				peer.sendBytes("x", 1);
			}
			catch (Poco::Exception&)
			{
				peer.close();
			}
		});

	PollSet::SocketModeMap sm;
	std::string pollError;
	try
	{
		sm = ps.poll(Timespan(-1, 0));
	}
	catch (const Poco::Exception& exc)
	{
		pollError = exc.displayText();
	}
	sw.stop();
	peerThread.join();

	if (!pollError.empty()) failmsg(pollError);
	// the signal does not end a poll without a timeout
	assertTrue (sm.contains(ss));
	assertTrue (Timespan(sw.elapsed()).totalMilliseconds() >= MIN_ELAPSED_MS);
#endif
}


void PollSetTest::testPollNegativeTimeoutBelowOneMillisecond()
{
	static constexpr long SEND_AFTER_MS = 200;
	static constexpr long MIN_ELAPSED_MS = 150;

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();
	PollSet ps;
	ps.add(ss, PollSet::POLL_READ);

	Stopwatch sw;
	sw.start();
	Thread peerThread;
	peerThread.startFunc([&peer]
		{
			Thread::sleep(SEND_AFTER_MS);
			try
			{
				peer.sendBytes("x", 1);
			}
			catch (Poco::Exception&)
			{
				peer.close();
			}
		});

	PollSet::SocketModeMap sm;
	std::string pollError;
	try
	{
		sm = ps.poll(Timespan(-1));
	}
	catch (const Poco::Exception& exc)
	{
		pollError = exc.displayText();
	}
	sw.stop();
	peerThread.join();

	if (!pollError.empty()) failmsg(pollError);
	// a negative timeout of less than one millisecond also waits without limit
	assertTrue (sm.contains(ss));
	assertTrue (Timespan(sw.elapsed()).totalMilliseconds() >= MIN_ELAPSED_MS);
}


void PollSetTest::testPollTimeoutBeyondIntMilliseconds()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined (POCO_HAVE_FD_POLL)
	// 2^32 milliseconds, which is 0 when it is converted to int without a limit
	static constexpr Timespan::TimeDiff TIMEOUT = (static_cast<Timespan::TimeDiff>(1) << 32) * Timespan::MILLISECONDS;
	static constexpr long WAKE_UP_AFTER_MS = 200;
	static constexpr long MIN_ELAPSED_MS = 150;

	// With epoll (Linux, Windows, Android), the poll loop keeps waiting after a timeout of 0, so the
	// test passes there either way; it detects the defect where poll() is used (Emscripten).
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();
	PollSet ps;
	ps.add(ss, PollSet::POLL_READ);

	Stopwatch sw;
	sw.start();
	Thread wakeUpThread;
	wakeUpThread.startFunc([&ps, &peer]
		{
			Thread::sleep(WAKE_UP_AFTER_MS);
			try
			{
				ps.wakeUp();
			}
			catch (Poco::Exception&)
			{
				peer.close();
			}
		});

	std::string pollError;
	try
	{
		ps.poll(Timespan(TIMEOUT));
	}
	catch (const Poco::Exception& exc)
	{
		pollError = exc.displayText();
	}
	sw.stop();
	wakeUpThread.join();

	if (!pollError.empty()) failmsg(pollError);
	assertTrue (Timespan(sw.elapsed()).totalMilliseconds() >= MIN_ELAPSED_MS);
#endif
}


void PollSetTest::testPollTimeoutWithFractionOfMillisecond()
{
	// On Windows, waits are measured in steps of the system timer.
#if (defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_POLL)) && !defined(POCO_OS_FAMILY_WINDOWS)
	// epoll_wait() and poll() take whole milliseconds
	static constexpr Timespan::TimeDiff TIMEOUT_US = 1500;

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();
	PollSet ps;
	ps.add(ss, PollSet::POLL_READ);

	Stopwatch sw;
	sw.start();
	const PollSet::SocketModeMap sm = ps.poll(Timespan(TIMEOUT_US));
	sw.stop();

	assertTrue (sm.empty());
	assertTrue (sw.elapsed() >= TIMEOUT_US);
#endif
}


void PollSetTest::testSocketAddedWhilePollingIsPolled()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined (POCO_HAVE_FD_POLL)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket idle(server.address());
	StreamSocket idlePeer = server.acceptConnection();
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();
	ss.sendBytes("x", 1);

	PollSet ps;
	ps.add(idlePeer, PollSet::POLL_READ);
	Poco::Event pollStarted;
	PollSet::SocketModeMap sm;
	Thread poller;
	poller.startFunc([&ps, &pollStarted, &sm]
		{
			pollStarted.set();
			sm = ps.poll(Timespan(10, 0));
		});

	// The test also passes when add() comes before poll() starts to wait.
	const bool started = pollStarted.tryWait(10000);
	Stopwatch sw;
	sw.start();
	ps.add(peer, PollSet::POLL_READ);
	poller.join();
	sw.stop();

	assertTrue (started);
	const auto it = sm.find(peer);
	assertTrue (it != sm.end());
	assertTrue ((it->second & PollSet::POLL_READ) != 0);
	assertTrue (sw.elapsedSeconds() < 5);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_POLL
}


void PollSetTest::testSocketAddedWhilePollingIsAlwaysReported()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_KQUEUE)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket idle(server.address());
	StreamSocket idlePeer = server.acceptConnection();
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();
	ss.sendBytes("x", 1);

	// The event of the added socket can be reported before add() returns;
	// repeated, because that happens rarely.
	int missed = 0;
	for (int i = 0; i < 20000; ++i)
	{
		PollSet ps;
		ps.add(idlePeer, PollSet::POLL_READ);
		Poco::Event pollStarted;
		PollSet::SocketModeMap sm;
		Thread poller;
		poller.startFunc([&ps, &pollStarted, &sm]
			{
				pollStarted.set();
				sm = ps.poll(Timespan(10, 0));
			});
		pollStarted.wait();
		ps.add(peer, PollSet::POLL_READ);
		poller.join();
		if (!sm.contains(peer)) ++missed;
	}
	assertEqual (0, missed);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_KQUEUE
}


void PollSetTest::testChangeWhilePollingDoesNotEndPoll()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined (POCO_HAVE_FD_POLL)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket idle(server.address());
	StreamSocket idlePeer = server.acceptConnection();
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(idlePeer, PollSet::POLL_READ);
	Poco::Event pollStarted;
	PollSet::SocketModeMap sm;
	Stopwatch sw;
	Thread poller;
	poller.startFunc([&ps, &pollStarted, &sm, &sw]
		{
			pollStarted.set();
			sw.start();
			sm = ps.poll(Timespan(1, 0));
			sw.stop();
		});

	const bool started = pollStarted.tryWait(10000);
	ps.add(peer, PollSet::POLL_READ);
	// The updates also reach the wait when add() comes before it.
	Stopwatch updating;
	updating.start();
	while (updating.elapsed() < 300000)
	{
		ps.update(peer, PollSet::POLL_READ);
	}
	poller.join();

	assertTrue (started);
	assertTrue (sm.empty());
	assertTrue (sw.elapsed() >= 900000);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_POLL
}


void PollSetTest::testWakeUpAfterAddWhilePolling()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined (POCO_HAVE_FD_POLL)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket idle(server.address());
	StreamSocket idlePeer = server.acceptConnection();
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(idlePeer, PollSet::POLL_READ);
	Poco::Event pollStarted;
	Thread poller;
	poller.startFunc([&ps, &pollStarted]
		{
			pollStarted.set();
			ps.poll(Timespan(10, 0));
		});

	const bool started = pollStarted.tryWait(10000);
	Stopwatch sw;
	sw.start();
	ps.add(peer, PollSet::POLL_READ);
	ps.wakeUp();
	poller.join();
	sw.stop();

	assertTrue (started);
	assertTrue (sw.elapsedSeconds() < 5);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_POLL
}


void PollSetTest::testResetIsReportedAsError()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined (POCO_HAVE_FD_POLL)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(ss, PollSet::POLL_READ);
	peer.setLinger(true, 0);
	peer.close();

	PollSet::SocketModeMap sm = ps.poll(Timespan(1, 0));
	const auto it = sm.find(ss);
	assertTrue (it != sm.end());
	assertTrue ((it->second & PollSet::POLL_READ) != 0);
#if POCO_OS != POCO_OS_NET_BSD
	// the poll() of NetBSD reports a reset as POLLIN alone
	assertTrue ((it->second & PollSet::POLL_ERROR) != 0);
#endif
#if defined(POCO_HAVE_FD_EPOLL)
	Socket::SocketList readList{ss};
	Socket::SocketList writeList;
	Socket::SocketList exceptList;
	assertTrue (Socket::select(readList, writeList, exceptList, Timespan(1, 0)) > 0);
	assertEqual (1, exceptList.size());
	assertTrue (exceptList.front() == ss);
#endif
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_POLL
}


void PollSetTest::testHalfCloseIsNotReportedAsError()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined (POCO_HAVE_FD_POLL)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(ss, PollSet::POLL_READ | PollSet::POLL_ERROR);
	peer.sendBytes("x", 1);
	peer.shutdownSend();

	// First with the data unread, then at the end of input.
	char c = 0;
	for (int expected = 1; expected >= 0; --expected)
	{
		PollSet::SocketModeMap sm = ps.poll(Timespan(1, 0));
		const auto it = sm.find(ss);
		assertTrue (it != sm.end());
		assertTrue (it->second == PollSet::POLL_READ);
		assertTrue (ss.receiveBytes(&c, 1) == expected);
	}

	// The connection still takes output.
	for (const int mode : {0, static_cast<int>(PollSet::POLL_READ)})
	{
		ps.update(ss, mode | PollSet::POLL_WRITE | PollSet::POLL_ERROR);
		PollSet::SocketModeMap sm = ps.poll(Timespan(1, 0));
		const auto it = sm.find(ss);
		assertTrue (it != sm.end());
		assertTrue (it->second == (mode | PollSet::POLL_WRITE));
	}
	assertTrue (ss.sendBytes("y", 1) == 1);
	assertTrue (peer.receiveBytes(&c, 1) == 1);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_POLL
}


void PollSetTest::testShutdownSendIsNotReportedAsError()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined (POCO_HAVE_FD_POLL)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(ss, PollSet::POLL_READ | PollSet::POLL_WRITE | PollSet::POLL_ERROR);
	ss.shutdownSend();

	PollSet::SocketModeMap sm = ps.poll(Timespan(1, 0));
	const auto it = sm.find(ss);
	assertTrue (it != sm.end());
	assertTrue (it->second == PollSet::POLL_WRITE);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_POLL
}


void PollSetTest::testReadableAndWritableIsOneEntry()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined (POCO_HAVE_FD_POLL)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();
	peer.sendBytes("hello", 5);
	assertTrue (ss.poll(Timespan(1, 0), Socket::SELECT_READ));

	PollSet ps;
	ps.add(ss, PollSet::POLL_READ | PollSet::POLL_WRITE);
	PollSet::SocketModeMap sm = ps.poll(Timespan(1, 0));
	assertTrue (sm.size() == 1);
	assertTrue (sm.contains(ss));
	assertTrue (sm.find(ss)->second == (PollSet::POLL_READ | PollSet::POLL_WRITE));
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_POLL
}


void PollSetTest::testRemoveDeletesBothFilters()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined (POCO_HAVE_FD_POLL)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();
	peer.sendBytes("hello", 5);
	assertTrue (ss.poll(Timespan(1, 0), Socket::SELECT_READ));

	PollSet ps;
	ps.add(ss, PollSet::POLL_READ | PollSet::POLL_WRITE);
	ps.remove(ss);
	// A read event that remove() left behind would be reported for the socket added again.
	ps.add(ss, PollSet::POLL_WRITE);
	PollSet::SocketModeMap sm = ps.poll(Timespan(1, 0));
	assertTrue (sm.size() == 1);
	assertTrue (sm.contains(ss));
	assertTrue (sm.find(ss)->second == PollSet::POLL_WRITE);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_POLL
}


void PollSetTest::testModeZeroIsNotPolled()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();
	StreamSocket added(server.address());
	StreamSocket addedPeer = server.acceptConnection();

	PollSet ps;
	ps.add(ss, PollSet::POLL_READ);
	ps.update(ss, 0);
	ps.add(added, 0);
	// The wait must last for its timeout both before and after the resets.
	const auto checkTimeout = [this, &ps]
	{
		const Poco::Clock start;
		assertTrue (ps.poll(Timespan(200000)).empty());
		assertTrue (start.elapsed() >= 150000);
	};
	checkTimeout();

	for (auto* pPeer: {&peer, &addedPeer})
	{
		pPeer->setLinger(true, 0);
		pPeer->close();
	}
	assertTrue (ss.poll(Timespan(1, 0), Socket::SELECT_READ));
	assertTrue (added.poll(Timespan(1, 0), Socket::SELECT_READ));

	checkTimeout();
	assertTrue (ps.has(ss));
	assertTrue (ps.has(added));
	assertEqual (2, ps.size());

	ps.update(ss, PollSet::POLL_READ);
	ps.add(added, PollSet::POLL_READ);
	bool ssReadable = false;
	bool addedReadable = false;
	const Poco::Clock resumed;
	while (!(ssReadable && addedReadable) && !resumed.isElapsed(5000000))
	{
		for (const auto& [socket, mode]: ps.poll(Timespan(1, 0)))
		{
			if ((mode & PollSet::POLL_READ) == 0) continue;
			if (socket == ss) ssReadable = true;
			if (socket == added) addedReadable = true;
		}
	}
	assertTrue (ssReadable);
	assertTrue (addedReadable);

	ps.update(ss, 0);
	ps.remove(ss);
	assertTrue (!ps.has(ss));
}


void PollSetTest::testModeZeroWhilePolling()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_POLL)
	static constexpr int ITERATIONS = 10000;

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();
	PollSet ps;
	ps.add(server, PollSet::POLL_READ);
	ps.add(ss, 0);
	peer.setLinger(true, 0);
	peer.close();
	assertTrue (ss.poll(Timespan(1, 0), Socket::SELECT_READ));

	Poco::Event pollStarted;
	auto poller = std::async(std::launch::async, [&ps, &pollStarted]
	{
		pollStarted.set();
		return ps.poll(Timespan(10, 0));
	});

	// Even a brief registration can deliver the reset to the waiting thread.
	const bool started = pollStarted.tryWait(10000);
	for (int i = 0; i < ITERATIONS; ++i)
	{
		ps.add(ss, 0);
		ps.update(ss, 0);
	}
	StreamSocket next(server.address());
	const PollSet::SocketModeMap sm = poller.get();

	assertTrue (started);
	assertFalse (sm.contains(ss));
	assertTrue (sm.contains(server));
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_POLL
}


void PollSetTest::testErrorOnlyThenRead()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined (POCO_HAVE_FD_POLL)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();

	PollSet ps;
	ps.add(ss, PollSet::POLL_ERROR);
	peer.sendBytes("hello", 5);
	assertTrue (ss.poll(Timespan(1, 0), Socket::SELECT_READ));
	assertTrue (ps.poll(Timespan(200000)).empty());

	ps.update(ss, PollSet::POLL_READ | PollSet::POLL_ERROR);
	PollSet::SocketModeMap sm = ps.poll(Timespan(1, 0));
	const auto it = sm.find(ss);
	assertTrue (it != sm.end());
	assertTrue ((it->second & PollSet::POLL_READ) != 0);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_POLL
}


void PollSetTest::testClearWhilePolling()
{
#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_POLL)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket old(server.address());
	StreamSocket oldPeer = server.acceptConnection();
	StreamSocket fresh(server.address());
	StreamSocket freshPeer = server.acceptConnection();
	freshPeer.sendBytes("x", 1);
	assertTrue (fresh.poll(Timespan(1, 0), Socket::SELECT_READ));

	PollSet ps;
	ps.add(old, PollSet::POLL_READ);
	Poco::Event pollStarted;
	PollSet::SocketModeMap sm;
	Thread poller;
	poller.startFunc([&ps, &pollStarted, &sm]
		{
			pollStarted.set();
			sm = ps.poll(Timespan(10, 0));
		});

	const bool started = pollStarted.tryWait(10000);
	Stopwatch sw;
	sw.start();
	// Repeated, so that clear() also runs while poll() waits.
	Stopwatch clearing;
	clearing.start();
	while (clearing.elapsed() < 300000)
	{
		ps.clear();
		ps.add(old, PollSet::POLL_READ);
	}
	ps.clear();
	ps.add(fresh, PollSet::POLL_READ);
	poller.join();
	sw.stop();

	assertTrue (started);
	const auto it = sm.find(fresh);
	assertTrue (it != sm.end());
	assertTrue ((it->second & PollSet::POLL_READ) != 0);
	assertTrue (sw.elapsedSeconds() < 5);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif // POCO_HAVE_FD_EPOLL || POCO_HAVE_FD_POLL
}


void PollSetTest::testDestroyInChildProcess()
{
	// The implementations with descriptors of their own, where fork() exists
#if (defined(POCO_HAVE_FD_EPOLL) && !defined(POCO_OS_FAMILY_WINDOWS)) || defined(POCO_HAVE_FD_KQUEUE)
	static constexpr int MAX_DESCRIPTOR = 1024;

	auto pPollSet = std::make_unique<PollSet>();
	std::vector<int> taken;
	taken.reserve(MAX_DESCRIPTOR);
	const pid_t pid = ::fork();
	assertTrue (pid != -1);
	if (pid == 0)
	{
		// The child takes every free descriptor number, also the number of a
		// descriptor of the PollSet that it does not inherit.
		const int devNull = ::open("/dev/null", O_RDONLY);
		if (devNull == -1) ::_exit(2);
		taken.push_back(devNull);
		for (int fd = 0; fd < MAX_DESCRIPTOR; ++fd)
		{
			if (::fcntl(fd, F_GETFD) == -1 && ::dup2(devNull, fd) == fd) taken.push_back(fd);
		}
		pPollSet.reset();
		const bool allOpen = std::ranges::all_of(taken, [](int fd) { return ::fcntl(fd, F_GETFD) != -1; });
		::_exit(allOpen ? 0 : 1);
	}
	int status = 0;
	assertTrue (::waitpid(pid, &status, 0) == pid);
	assertTrue (WIFEXITED(status));
	assertTrue (WEXITSTATUS(status) == 0);
#endif
}


void PollSetTest::testDestroyWhilePolling()
{
#if POCO_OS == POCO_OS_LINUX && defined(POCO_HAVE_FD_EPOLL)
	const DatagramSocket idle(SocketAddress("127.0.0.1", 0), false);
	auto pPollSet = std::make_unique<PollSet>();
	pPollSet->add(idle, PollSet::POLL_READ);

	std::atomic<long> threadId = 0;
	Thread poller;
	poller.startFunc([&threadId, pSet = pPollSet.get()]
		{
			threadId = ::syscall(SYS_gettid);
			threadId.notify_one();
			pSet->poll(Timespan(10, 0));
		});
	threadId.wait(0);
	const bool blocked = waitUntilBlocked(threadId);
	Stopwatch sw;
	sw.start();
	pPollSet.reset();
	sw.stop();
	poller.join();

	assertTrue (blocked);
	assertTrue (sw.elapsedSeconds() < 5);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif
}


void PollSetTest::testDestroyWhileWakingUp()
{
#if POCO_OS == POCO_OS_LINUX && defined(POCO_HAVE_FD_EPOLL)
	std::set<int> ignored;
	for (int fd = openEventDescriptor(ignored); fd != -1; fd = openEventDescriptor(ignored)) ignored.insert(fd);
	auto pPollSet = std::make_unique<PollSet>();
	const int eventDescriptor = openEventDescriptor(ignored);
	assertTrue (eventDescriptor != -1);

	// Reads the eventfd also if its descriptor is closed.
	const int reader = ::dup(eventDescriptor);
	assertTrue (reader != -1);

	// A write to an eventfd with the largest count blocks until the count is read.
	std::uint64_t count = std::numeric_limits<std::uint64_t>::max() - 1;
	assertTrue (::write(eventDescriptor, &count, sizeof(count)) == sizeof(count));
	std::atomic<long> threadId = 0;
	Thread waker;
	waker.startFunc([&threadId, pSet = pPollSet.get()]
		{
			threadId = ::syscall(SYS_gettid);
			threadId.notify_one();
			pSet->wakeUp();
		});
	threadId.wait(0);
	const bool blocked = waitUntilBlocked(threadId);

	Poco::Event destroyed;
	Thread destroyer;
	destroyer.startFunc([&pPollSet, &destroyed]
		{
			pPollSet.reset();
			destroyed.set();
		});
	const bool destroyedEarly = destroyed.tryWait(200);
	const bool open = ::fcntl(eventDescriptor, F_GETFD) != -1;
	// Lets the wake-up return.
	const bool taken = ::read(reader, &count, sizeof(count)) == sizeof(count);
	waker.join();
	destroyer.join();
	::close(reader);

	assertTrue (blocked);
	assertTrue (taken);
	assertTrue (!destroyedEarly);
	assertTrue (open);
#else // TODO: other implementations
	std::cout << "not implemented";
#endif
}


void PollSetTest::testWakeUpSocketIsNotShared()
{
#if defined(POCO_OS_FAMILY_WINDOWS)
	const std::set<Poco::UInt16> ignored = loopbackDatagramPorts();
	PollSet ps;
	std::vector<Poco::UInt16> ports;
	std::ranges::set_difference(loopbackDatagramPorts(), ignored, std::back_inserter(ports));
	assertTrue (!ports.empty());

	const DatagramSocket idle(SocketAddress("127.0.0.1", 0), false);
	ps.add(idle, PollSet::POLL_READ);
	DatagramSocket other(SocketAddress("127.0.0.1", 0), false);
	for (const Poco::UInt16 port: ports)
	{
		const SocketAddress address("127.0.0.1", port);
		other.sendTo("x", 1, address);
		try
		{
			const DatagramSocket second(address, true);
			fail("address of the wake-up socket is shared", __LINE__, __FILE__);
		}
		catch (const Poco::Net::NetException&)
		{
		}
		catch (const IOException&)
		{
		}
	}
	const Poco::Clock start;
	assertTrue (ps.poll(Timespan(300*Timespan::MILLISECONDS)).empty());
	assertTrue (start.isElapsed(250*Timespan::MILLISECONDS));

	// The PollSet still takes its own datagrams.
	ps.wakeUp();
	Stopwatch sw;
	sw.start();
	assertTrue (ps.poll(Timespan(10, 0)).empty());
	assertTrue (sw.elapsedSeconds() < 5);
#endif
}


void PollSetTest::testDescriptorNotBelowSetSize()
{
#if defined(POCO_OS_FAMILY_UNIX)
	const DescriptorLimit limit(FD_SETSIZE + 16);
	if (!limit.sufficient())
	{
		std::cout << "limit of open descriptors too low";
		return;
	}
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();
	peer.sendBytes("x", 1);
	const int fd = ::fcntl(ss.impl()->sockfd(), F_DUPFD, FD_SETSIZE);
	assertTrue (fd >= FD_SETSIZE);
	StreamSocket high(new StreamSocketImpl(fd));
	PollSet ps;
	Socket::SocketList readList{high};
	Socket::SocketList writeList;
	Socket::SocketList exceptList;
#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_KQUEUE) || defined(POCO_HAVE_FD_POLL)
	ps.add(high, PollSet::POLL_READ);
	assertEqual (1, ps.poll(Timespan(1, 0)).size());
#else
	try
	{
		ps.add(high, PollSet::POLL_READ);
		fail("descriptor not below FD_SETSIZE - must throw", __LINE__, __FILE__);
	}
	catch (const InvalidSocketException&)
	{
	}
	assertTrue (ps.empty());
#endif
#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_POLL)
	assertEqual (1, Socket::select(readList, writeList, exceptList, Timespan(1, 0)));
	assertTrue (high.poll(Timespan(1, 0), Socket::SELECT_READ));
#else
	try
	{
		Socket::select(readList, writeList, exceptList, Timespan(1, 0));
		fail("descriptor not below FD_SETSIZE - must throw", __LINE__, __FILE__);
	}
	catch (const InvalidSocketException&)
	{
	}
	try
	{
		static_cast<void>(high.poll(Timespan(1, 0), Socket::SELECT_READ));
		fail("descriptor not below FD_SETSIZE - must throw", __LINE__, __FILE__);
	}
	catch (const InvalidSocketException&)
	{
	}
#endif
#endif
}


void PollSetTest::setUp()
{
}


void PollSetTest::tearDown()
{
}


CppUnit::Test* PollSetTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("PollSetTest");

	CppUnit_addTest(pSuite, PollSetTest, testAddUpdate);
	CppUnit_addTest(pSuite, PollSetTest, testTimeout);
	CppUnit_addTest(pSuite, PollSetTest, testPollNB);
	CppUnit_addTest(pSuite, PollSetTest, testPoll);
	CppUnit_addTest(pSuite, PollSetTest, testPollNoServer);
	CppUnit_addTest(pSuite, PollSetTest, testPollClosedServer);
	CppUnit_addTest(pSuite, PollSetTest, testPollSetWakeUp);
	CppUnit_addTest(pSuite, PollSetTest, testClear);
	CppUnit_addTest(pSuite, PollSetTest, testCloseOnExec);
	CppUnit_addTest(pSuite, PollSetTest, testClosedSocketIsRejected);
	CppUnit_addTest(pSuite, PollSetTest, testSocketWithoutImpl);
	CppUnit_addTest(pSuite, PollSetTest, testClosedSocketIsNotReported);
	CppUnit_addTest(pSuite, PollSetTest, testReusedDescriptorIsNotReported);
	CppUnit_addTest(pSuite, PollSetTest, testReusedDescriptorGetsNewMode);
	CppUnit_addTest(pSuite, PollSetTest, testAddAfterRemove);
	CppUnit_addTest(pSuite, PollSetTest, testAddAfterClear);
	CppUnit_addTest(pSuite, PollSetTest, testAddReopenedSocket);
	CppUnit_addTest(pSuite, PollSetTest, testHas);
	CppUnit_addTest(pSuite, PollSetTest, testRemoveClosedSocket);
	CppUnit_addTest(pSuite, PollSetTest, testRemoveSocketWithSharedDescriptor);
	CppUnit_addTest(pSuite, PollSetTest, testUpdateSocketWithSharedDescriptor);
	CppUnit_addTest(pSuite, PollSetTest, testUpdateReopenedSocketWithReusedDescriptor);
	CppUnit_addTest(pSuite, PollSetTest, testUpdateWhilePolling);
	CppUnit_addTest(pSuite, PollSetTest, testRemoveWhileUpdated);
	CppUnit_addTest(pSuite, PollSetTest, testUpdateBeforePoll);
	CppUnit_addTest(pSuite, PollSetTest, testUpdateNotInSet);
	CppUnit_addTest(pSuite, PollSetTest, testReplacedSocketGetsNoEventOfPredecessor);
	CppUnit_addTest(pSuite, PollSetTest, testPollInterruptedNoTimeout);
	CppUnit_addTest(pSuite, PollSetTest, testPollNegativeTimeoutBelowOneMillisecond);
	CppUnit_addTest(pSuite, PollSetTest, testPollTimeoutBeyondIntMilliseconds);
	CppUnit_addTest(pSuite, PollSetTest, testPollTimeoutWithFractionOfMillisecond);
	CppUnit_addTest(pSuite, PollSetTest, testSocketAddedWhilePollingIsPolled);
	CppUnit_addTest(pSuite, PollSetTest, testSocketAddedWhilePollingIsAlwaysReported);
	CppUnit_addTest(pSuite, PollSetTest, testChangeWhilePollingDoesNotEndPoll);
	CppUnit_addTest(pSuite, PollSetTest, testWakeUpAfterAddWhilePolling);
	CppUnit_addTest(pSuite, PollSetTest, testResetIsReportedAsError);
	CppUnit_addTest(pSuite, PollSetTest, testHalfCloseIsNotReportedAsError);
	CppUnit_addTest(pSuite, PollSetTest, testShutdownSendIsNotReportedAsError);
	CppUnit_addTest(pSuite, PollSetTest, testReadableAndWritableIsOneEntry);
	CppUnit_addTest(pSuite, PollSetTest, testRemoveDeletesBothFilters);
	CppUnit_addTest(pSuite, PollSetTest, testModeZeroIsNotPolled);
	CppUnit_addTest(pSuite, PollSetTest, testModeZeroWhilePolling);
	CppUnit_addTest(pSuite, PollSetTest, testErrorOnlyThenRead);
	CppUnit_addTest(pSuite, PollSetTest, testClearWhilePolling);
	CppUnit_addTest(pSuite, PollSetTest, testDestroyInChildProcess);
	CppUnit_addTest(pSuite, PollSetTest, testDestroyWhilePolling);
	CppUnit_addTest(pSuite, PollSetTest, testDestroyWhileWakingUp);
	CppUnit_addTest(pSuite, PollSetTest, testWakeUpSocketIsNotShared);
	CppUnit_addTest(pSuite, PollSetTest, testDescriptorNotBelowSetSize);

	return pSuite;
}
