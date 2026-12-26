//
// SocketProactorTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SocketProactorTest.h"
#include "CountingErrorHandler.h"
#include "ErrorHandlerGuard.h"
#include "UDPEchoServer.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/DatagramSocket.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/NetException.h"
#include "Poco/Event.h"
#include "Poco/Exception.h"
#include "Poco/Process.h"
#include "Poco/ThreadPool.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/Stopwatch.h"
#include <atomic>
#include <iostream>
#include <algorithm>
#include <chrono>
#include <limits>
#include <memory>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

using Poco::Net::SocketProactor;
using Poco::Net::StreamSocket;
using Poco::Net::DatagramSocket;
using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::InvalidSocketException;
using Poco::Thread;
using Poco::Timespan;
using Poco::Timestamp;
using Poco::Stopwatch;


namespace
{
	constexpr long WAIT_TIMEOUT_MS = 10000;
	constexpr long POLL_INTERVAL_MS = 1;

	// run() can start a second one before the first is back in the pool
	constexpr int THREADS_PER_PROACTOR = 2;

	using Clock = std::chrono::steady_clock;
	using std::chrono::nanoseconds;


	[[nodiscard]] bool waitForPoolThreads()
		/// Waits until the default thread pool has threads for another
		/// proactor: a proactor does not wait until its own ones are back
		/// there. Returns false if that takes too long.
	{
		return CppUnit::waitForCondition([]
		{
			return Poco::ThreadPool::defaultPool().available() >= THREADS_PER_PROACTOR;
		}, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS);
	}


	[[nodiscard]] bool pollUntilHandled(SocketProactor& proactor)
		/// Polls until an I/O is done. Returns false if that takes too long.
	{
		return CppUnit::waitForCondition([&proactor]
		{
			int handled = 0;
			static_cast<void>(proactor.poll(&handled));
			return handled > 0;
		}, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS);
	}


	[[nodiscard]] bool startAndWait(Thread& runner, SocketProactor& proactor)
		/// Runs the proactor in the thread. Returns false if it does not
		/// get to run.
	{
		runner.start(proactor);
		return CppUnit::waitForCondition([&proactor] { return proactor.isRunning(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS);
	}


	[[nodiscard]] bool runEndsAtOnce(SocketProactor& proactor)
		/// Runs the proactor. Returns false if that does not end without
		/// another stop().
	{
		Thread runner;
		runner.start(proactor);
		const bool ended = runner.tryJoin(WAIT_TIMEOUT_MS);
		if (!ended)
		{
			proactor.stop();
			runner.join();
		}
		return ended;
	}


	[[nodiscard]] Poco::Int64 cpuTime()
		/// Returns the CPU time this process has used, in microseconds.
	{
		Poco::Int64 userTime = 0;
		Poco::Int64 kernelTime = 0;
		Poco::Process::timesMicroseconds(userTime, kernelTime);
		return userTime + kernelTime;
	}


	[[nodiscard]] bool isIdle()
		/// Returns true if this process uses next to no CPU time while the
		/// calling thread sleeps. A thread that waits uses none, however busy
		/// the machine is.
	{
		constexpr long INTERVAL_MS = 300;
		constexpr Poco::Int64 MAX_CPU_TIME = INTERVAL_MS*Timespan::MILLISECONDS/10;

		const Poco::Int64 before = cpuTime();
		Thread::sleep(INTERVAL_MS);
		return cpuTime() - before < MAX_CPU_TIME;
	}
}


SocketProactorTest::SocketProactorTest(const std::string& name): CppUnit::TestCase(name)
{
}


SocketProactorTest::~SocketProactorTest() = default;


void SocketProactorTest::testTCPSocketProactor()
{
	EchoServer echoServer;
	SocketProactor proactor(false);
	StreamSocket s;
	s.connect(SocketAddress("127.0.0.1", echoServer.port()));
	int mode = SocketProactor::POLL_READ | SocketProactor::POLL_WRITE | SocketProactor::POLL_ERROR;
	proactor.addSocket(s, mode);
	std::string hello = "hello proactor world";
	bool sent = false, sendPassed = false;
	auto onSendCompletion = [&](std::error_code err, int bytes)
	{
		sendPassed = (err.value() == 0) && (bytes == hello.length());
		sent = true;
	};
	proactor.addSend(s, SocketProactor::Buffer(hello.begin(), hello.end()), onSendCompletion);
	SocketProactor::Buffer buf(hello.size(), 0);
	std::atomic<bool> received(false), receivePassed(false);
	auto onRecvCompletion = [&](std::error_code err, int bytes)
	{
		receivePassed = (err.value() == 0) &&
						(bytes == hello.length()) &&
						(std::string(buf.begin(), buf.end()) == hello);
		received = true;
	};
	proactor.addReceive(s, buf, onRecvCompletion);
	Stopwatch sw;
	sw.start();
	while (!received)
	{
		if (sw.elapsedSeconds() > 1)
			fail("SocketProactor receive completion timed out.", __LINE__, __FILE__);
		static_cast<void>(proactor.poll());
	}

	assertTrue (sent);
	assertTrue (sendPassed);
	assertTrue (received);
	assertTrue (receivePassed);

	buf.clear();
	buf.resize(hello.size());
	assertFalse(std::string(buf.begin(), buf.end()) == hello);

	sent = false;
	sendPassed = false;
	received = false;
	receivePassed = false;

	proactor.addSend(s, SocketProactor::Buffer(hello.begin(), hello.end()), nullptr);
	proactor.addReceive(s, buf, nullptr);
	int handled = 0, handledTot = 0;
	sw.restart();
	do
	{
		if (sw.elapsedSeconds() > 1)
			fail("SocketProactor receive completion timed out.", __LINE__, __FILE__);
		static_cast<void>(proactor.poll(&handled));
		handledTot += handled;
	}
	while (handledTot < 2);

	assertTrue(std::string(buf.begin(), buf.end()) == hello);
	assertFalse (sent);
	assertFalse (sendPassed);
	assertFalse (received);
	assertFalse (receivePassed);

	std::atomic<bool> error(false);
	std::atomic<bool> errorPassed(false);
	auto onError = [&](std::error_code err, int bytes)
	{
		errorPassed = (err.value() != 0) && (bytes == 0);
		error = true;
	};

	StreamSocket errSock(SocketAddress::IPv4);
	errSock.connectNB(SocketAddress("127.0.0.1", 0xFFEE));
	proactor.addSend(errSock, SocketProactor::Buffer(hello.begin(), hello.end()), onError);
	Thread::sleep(100);
	sw.restart();
	while (!error)
	{
		// Windows repeats a refused SYN, by default 4 times, 500 ms apart.
		if (sw.elapsedSeconds() > 9)
			fail("SocketProactor send completion timed out.", __LINE__, __FILE__);
		static_cast<void>(proactor.poll());
	}
	assertTrue (error);
	assertTrue(errorPassed);
}


void SocketProactorTest::testUDPSocketProactor()
{
	UDPEchoServer echoServer;
	DatagramSocket s(SocketAddress::IPv4);
	SocketProactor proactor(false);
	int mode = SocketProactor::POLL_READ | SocketProactor::POLL_WRITE;
	proactor.addSocket(s, mode);
	std::string hello = "hello proactor world";
	bool sent = false, sendPassed = false;
	auto onSendCompletion = [&](std::error_code err, int bytes)
	{
		sendPassed = (err.value() == 0) &&
			(bytes == hello.length());
		sent = true;
	};
	proactor.addSendTo(s,
		SocketProactor::Buffer(hello.begin(), hello.end()),
		SocketAddress("127.0.0.1", echoServer.port()),
		onSendCompletion);
	Poco::Net::SocketProactor::Buffer buf(hello.size(), 0);
	std::atomic<bool> received(false), receivePassed(false);
	SocketAddress sa;
	auto onRecvCompletion = [&](std::error_code err, int bytes)
	{
		receivePassed = (err.value() == 0) &&
			(bytes == hello.length()) &&
			(sa.host().toString() == "127.0.0.1") &&
			(sa.port() == echoServer.port()) &&
			(std::string(buf.begin(), buf.end()) == hello);
		received = true;
	};
	proactor.addReceiveFrom(s, buf, sa, onRecvCompletion);
	Stopwatch sw;
	sw.start();
	while (!received)
	{
		if (sw.elapsedSeconds() > 1)
			fail("SocketProactor receive completion timed out.", __LINE__, __FILE__);
		static_cast<void>(proactor.poll());
	}

	assertTrue (sent);
	assertTrue (sendPassed);
	assertTrue (received);
	assertTrue (receivePassed);

	buf.clear();
	buf.resize(hello.size());
	assertFalse(std::string(buf.begin(), buf.end()) == hello);

	sent = false;
	sendPassed = false;
	received = false;
	receivePassed = false;

	proactor.addSendTo(s,
		SocketProactor::Buffer(hello.begin(), hello.end()),
		SocketAddress("127.0.0.1", echoServer.port()),
		nullptr);
	proactor.addReceiveFrom(s, buf, sa, nullptr);
	int handled = 0, handledTot = 0;
	sw.restart();
	do
	{
		if (sw.elapsedSeconds() > 1)
			fail("SocketProactor receiveFrom timed out.", __LINE__, __FILE__);
		static_cast<void>(proactor.poll(&handled));
		handledTot += handled;
	} while (handledTot < 2);

	assertTrue(std::string(buf.begin(), buf.end()) == hello);
	assertFalse (sent);
	assertFalse (sendPassed);
	assertFalse (received);
	assertFalse (receivePassed);
}


void SocketProactorTest::testSocketProactorStartStop()
{
	UDPEchoServer echoServer;
	DatagramSocket s(SocketAddress::IPv4);
	SocketProactor proactor(false);
	int mode = SocketProactor::POLL_READ | SocketProactor::POLL_WRITE;
	proactor.addSocket(s, mode);
	std::string hello = "hello proactor world";
	bool sent = false, sendPassed = false;
	auto onSendCompletion = [&](std::error_code err, int bytes)
	{
		sendPassed = (err.value() == 0) &&
			(bytes == hello.length());
		sent = true;
	};
	proactor.addSendTo(s,
		SocketProactor::Buffer(hello.begin(), hello.end()),
		SocketAddress("127.0.0.1", echoServer.port()),
		onSendCompletion);
	Poco::Net::SocketProactor::Buffer buf(hello.size(), 0);
	std::atomic<bool> received(false), receivePassed(false);
	SocketAddress sa;
	auto onRecvCompletion = [&](std::error_code err, int bytes)
	{
		receivePassed = (err.value() == 0) &&
			(bytes == hello.length()) &&
			(sa.host().toString() == "127.0.0.1") &&
			(sa.port() == echoServer.port()) &&
			(std::string(buf.begin(), buf.end()) == hello);
		received = true;
		proactor.stop();
	};
	proactor.addReceiveFrom(s, buf, sa, onRecvCompletion);

	Stopwatch sw;
	sw.start();
	while (!received)
	{
		if (sw.elapsedSeconds() > 1)
			fail("SocketProactor receiveFrom timed out.", __LINE__, __FILE__);
		static_cast<void>(proactor.poll());
	}

	assertTrue (sent);
	assertTrue (sendPassed);
	assertTrue (received);
	assertTrue (receivePassed);

	buf.clear();
	buf.resize(hello.size());
	assertFalse(std::string(buf.begin(), buf.end()) == hello);

	sent = false;
	sendPassed = false;
	received = false;
	receivePassed = false;

	assertFalse (sent);
	assertFalse (sendPassed);
	assertFalse (received);
	assertFalse (receivePassed);

	proactor.addSendTo(s,
		SocketProactor::Buffer(hello.begin(), hello.end()),
		SocketAddress("127.0.0.1", echoServer.port()),
		onSendCompletion);
	proactor.addReceiveFrom(s, buf, sa, onRecvCompletion);
	sw.restart();
	while (!received)
	{
		if (sw.elapsedSeconds() > 1)
			fail("SocketProactor receiveFrom timed out.", __LINE__, __FILE__);
		static_cast<void>(proactor.poll());
	}

	assertTrue(std::string(buf.begin(), buf.end()) == hello);
	assertTrue (sent);
	assertTrue (sendPassed);
	assertTrue (received);
	assertTrue (receivePassed);
}


void SocketProactorTest::testWork()
{
	SocketProactor proactor;
	int executed = 0;
	SocketProactor::Work work = [&]() { ++executed; };
	proactor.addWork(work);
	assertTrue (proactor.runOne() == 1);
	assertEquals (executed, 1);
	assertTrue (proactor.poll() == 0);
	assertEquals (executed, 1);

	UDPEchoServer echoServer;
	DatagramSocket s(SocketAddress::IPv4);
	int mode = SocketProactor::POLL_READ | SocketProactor::POLL_WRITE;
	proactor.addSocket(s, mode);
	proactor.addSendTo(s,
		SocketProactor::Buffer(1, 0),
		SocketAddress("127.0.0.1", echoServer.port()),
		nullptr);
	assertTrue (proactor.poll() == 1);
	assertEquals (executed, 2);
}


void SocketProactorTest::testTimedWork()
{
	SocketProactor proactor;
	int executed = 0;
	SocketProactor::Work work = [&]() { ++executed; };
	proactor.addWork(work, 0);
	proactor.addWork(work, 1000);
	assertTrue (proactor.poll() == 1);
	assertEquals (executed, 1);
	Thread::sleep(1000);
	assertTrue (proactor.poll() == 1);
	assertEquals (executed, 2);
}


void SocketProactorTest::testReleasesThrowingHandler()
{
	CountingErrorHandler errorHandler;
	const ErrorHandlerGuard guard(errorHandler);
	DatagramSocket receiver(SocketAddress("127.0.0.1", 0), false);
	DatagramSocket sender(SocketAddress("127.0.0.1", 0), false);
	const auto pHeld = std::make_shared<int>(0);
	{
		SocketProactor proactor(false);
		proactor.addSendTo(sender, SocketProactor::Buffer(1, 0), receiver.address(),
			[pHeld](std::error_code, int) { throw Poco::RuntimeException("completion handler"); });
		assertTrue (pollUntilHandled(proactor));
		assertTrue (CppUnit::waitForCondition([&errorHandler] { return errorHandler.reports() > 0; }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS));
	}
	assertEqual (1L, pHeld.use_count());
}


void SocketProactorTest::testStopLosesNoCompletion()
{
	constexpr int ROUNDS = 100;

	DatagramSocket receiver(SocketAddress("127.0.0.1", 0), false);
	DatagramSocket sender(SocketAddress("127.0.0.1", 0), false);
	for (int i = 0; i < ROUNDS; ++i)
	{
		assertTrue (waitForPoolThreads());
		std::atomic<bool> called(false);
		SocketProactor proactor;
		// The proactor does this work right after the I/O. run() then ends while the
		// thread that calls the handlers takes the completion from its queue.
		proactor.addWork([&proactor] { proactor.stop(); });
		proactor.addSendTo(sender, SocketProactor::Buffer(1, 0), receiver.address(),
			[&called](std::error_code, int) { called = true; });
		assertTrue (runEndsAtOnce(proactor));
		assertTrue (called || proactor.ioCompletionInProgress());
	}
}


void SocketProactorTest::testDestructorCallsNoHandler()
{
	constexpr int UNCALLED = 2;

	DatagramSocket receiver(SocketAddress("127.0.0.1", 0), false);
	DatagramSocket sender(SocketAddress("127.0.0.1", 0), false);
	const auto pHeld = std::make_shared<int>(0);
	Poco::Event nextQueued;
	Poco::Event pausing;
	Poco::Event restQueued;
	std::atomic<bool> restTaken(false);
	std::atomic<bool> restKept(false);
	std::atomic<int> called(0);
	{
		SocketProactor proactor(false);
		const auto addUncalled = [&]
		{
			proactor.addSendTo(sender, SocketProactor::Buffer(1, 0), receiver.address(), [&called, pHeld](std::error_code, int) { ++called; });
			return pollUntilHandled(proactor);
		};

		// The thread that calls the handlers releases a completion after it has taken
		// the next one out of the queue. What the first handler holds makes it pause
		// there until the destructor has taken the rest, but not released it yet.
		std::shared_ptr<void> pPause(nullptr, [&](void*)
		{
			pausing.set();
			if (!restQueued.tryWait(WAIT_TIMEOUT_MS)) return;
			restTaken = CppUnit::waitForCondition([&proactor] { return !proactor.ioCompletionInProgress(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS);
			restKept = pHeld.use_count() > UNCALLED; // the test itself holds it, too
		});
		proactor.addSendTo(sender, SocketProactor::Buffer(1, 0), receiver.address(),
			[&nextQueued, pPause = std::move(pPause)](std::error_code, int) { nextQueued.tryWait(WAIT_TIMEOUT_MS); });
		assertTrue (pollUntilHandled(proactor));
		assertTrue (addUncalled());
		nextQueued.set();
		assertTrue (pausing.tryWait(WAIT_TIMEOUT_MS));
		const bool nextTaken = !proactor.ioCompletionInProgress();
		const bool restAdded = addUncalled();
		restQueued.set();
		assertTrue (nextTaken);
		assertTrue (restAdded);
	}
	assertTrue (restTaken);
	assertTrue (restKept);
	assertEqual (0, called.load());
	assertEqual (1L, pHeld.use_count());
}


void SocketProactorTest::testRunsAgainAfterStop()
{
	constexpr int RUNS = 3;

	SocketProactor proactor(false);
	Thread runner;
	for (int i = 0; i < RUNS; ++i)
	{
		const bool started = startAndWait(runner, proactor);
		proactor.stop();
		runner.join();
		assertTrue (started);
	}

	// a stop() before run() ends that run
	proactor.stop();
	assertTrue (runEndsAtOnce(proactor));
}


void SocketProactorTest::testStopBeforeRunCallsNoHandler()
{
	constexpr int ROUNDS = 10000;

	DatagramSocket receiver(SocketAddress("127.0.0.1", 0), false);
	DatagramSocket sender(SocketAddress("127.0.0.1", 0), false);
	std::atomic<int> called(0);
	SocketProactor proactor(false);
	// ends the thread that the constructor has started to call the handlers
	proactor.stop();
	assertTrue (runEndsAtOnce(proactor));

	proactor.addSendTo(sender, SocketProactor::Buffer(1, 0), receiver.address(), [&called](std::error_code, int) { ++called; });
	assertTrue (pollUntilHandled(proactor));
	for (int i = 0; i < ROUNDS && called == 0; ++i)
	{
		proactor.stop();
		proactor.run();
	}
	assertEqual (0, called.load());
	assertTrue (proactor.ioCompletionInProgress());

	Thread runner;
	const bool started = startAndWait(runner, proactor);
	const bool calledNow = CppUnit::waitForCondition([&called] { return called > 0; }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS);
	proactor.stop();
	runner.join();
	assertTrue (started);
	assertTrue (calledNow);
	assertEqual (1, called.load());
	assertTrue (!proactor.ioCompletionInProgress());
}


void SocketProactorTest::testStopWhileStopping()
{
	DatagramSocket receiver(SocketAddress("127.0.0.1", 0), false);
	DatagramSocket sender(SocketAddress("127.0.0.1", 0), false);
	SocketProactor proactor(false);
	Poco::Event handlerCalled;
	Poco::Event runEnds;
	proactor.addSendTo(sender, SocketProactor::Buffer(1, 0), receiver.address(),
		[&handlerCalled, &proactor, &runEnds](std::error_code, int)
		{
			handlerCalled.set();
			runEnds.wait();
			proactor.stop();
		});

	Thread runner;
	const bool started = startAndWait(runner, proactor);
	const bool called = handlerCalled.tryWait(WAIT_TIMEOUT_MS);
	proactor.stop();
	const bool ends = CppUnit::waitForCondition([&proactor] { return !proactor.isRunning(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS);
	runEnds.set();
	runner.join();

	const bool startedAgain = startAndWait(runner, proactor);
	proactor.stop();
	runner.join();

	assertTrue (started);
	assertTrue (called);
	assertTrue (ends);
	assertTrue (startedAgain);
}


void SocketProactorTest::testNoCompletionWithoutIO()
{
	constexpr int ROUNDS = 100;
	constexpr int LOOKS = 1000;
	const Timespan timeout(Timespan::MILLISECONDS);

	int reports = 0;
	for (int i = 0; i < ROUNDS; ++i)
	{
		assertTrue (waitForPoolThreads());
		SocketProactor proactor(timeout, false);
		const auto look = [&proactor, &reports] { if (proactor.ioCompletionInProgress()) ++reports; };
		for (int l = 0; l < LOOKS; ++l) look();

		// The first run() ends the thread that the constructor has started to
		// call the handlers. The second one starts it again.
		proactor.stop();
		assertTrue (runEndsAtOnce(proactor));
		Thread runner;
		runner.start(proactor);
		const bool started = CppUnit::waitForCondition([&look, &proactor]
		{
			look();
			return proactor.isRunning();
		}, WAIT_TIMEOUT_MS, 0);
		proactor.stop();
		runner.join();
		assertTrue (started);
	}
	assertEqual (0, reports);
}


void SocketProactorTest::testIdleAfterCompletion()
{
	DatagramSocket receiver(SocketAddress("127.0.0.1", 0), false);
	DatagramSocket sender(SocketAddress("127.0.0.1", 0), false);
	SocketProactor::Buffer buf(1, 0);
	SocketAddress from;
	std::atomic<int> completed(0);
	const auto onCompletion = [&completed](std::error_code, int) { ++completed; };
	SocketProactor proactor(false);
	const auto pollUntilCompleted = [&completed, &proactor](int count)
	{
		return CppUnit::waitForCondition([&completed, &proactor, count]
		{
			static_cast<void>(proactor.poll());
			return completed == count;
		}, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS);
	};

	proactor.addSendTo(sender, SocketProactor::Buffer(1, 0), receiver.address(), onCompletion);
	assertTrue (pollUntilCompleted(1));
	assertTrue (isIdle());

	proactor.addReceiveFrom(receiver, buf, from, onCompletion);
	assertTrue (pollUntilCompleted(2));
	assertTrue (isIdle());

	// a connection that is refused
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	const SocketAddress address = server.address();
	server.close();
	StreamSocket refused(SocketAddress::IPv4);
	refused.connectNB(address);
	proactor.addSend(refused, SocketProactor::Buffer(1, 0), onCompletion);
	assertTrue (pollUntilCompleted(3));
	assertTrue (isIdle());
}


void SocketProactorTest::testIdleWhileRunning()
{
	SocketProactor proactor(false);
	Thread runner;
	const auto stop = [&proactor, &runner]
	{
		proactor.stop();
		runner.join();
	};

	const bool started = startAndWait(runner, proactor);
	Thread waiter;
	waiter.startFunc([&proactor] { proactor.wait(); });
	const bool idleDuringWait = isIdle();
	stop();
	waiter.join();

	const bool startedAgain = startAndWait(runner, proactor);
	const bool idleInSecondRun = isIdle();
	stop();

	assertTrue (started);
	assertTrue (idleDuringWait);
	assertTrue (startedAgain);
	assertTrue (idleInSecondRun);
}


void SocketProactorTest::testReleasesUnsentDatagram()
{
	// Only a leak checker shows whether the message and its address are
	// released, too.
	DatagramSocket sender(SocketAddress("127.0.0.1", 0), false);
	const auto pHeld = std::make_shared<int>(0);
	{
		SocketProactor proactor(false);
		proactor.addSendTo(sender, SocketProactor::Buffer(1, 0), sender.address(), [pHeld](std::error_code, int) {});
	}
	assertEqual (1L, pHeld.use_count());
}


void SocketProactorTest::testTimeout()
{
	constexpr Timespan::TimeDiff FRACTIONAL_TIMEOUT = 1500;
	constexpr Timespan::TimeDiff SHORT_TIMEOUT = 500;
	constexpr Timespan::TimeDiff NEGATIVE_TIMEOUT = -1000;

	const Timespan defaultTimeout(250*Timespan::MILLISECONDS);
	const Timespan timeout(50*Timespan::MILLISECONDS);
	assertTrue (SocketProactor(false).getTimeout() == defaultTimeout);
	assertTrue (SocketProactor(timeout, false).getTimeout() == timeout);
	for (const Timespan::TimeDiff microseconds: {FRACTIONAL_TIMEOUT, SHORT_TIMEOUT, NEGATIVE_TIMEOUT, std::numeric_limits<Timespan::TimeDiff>::max()})
	{
		const Timespan unusual(microseconds);
		SocketProactor unusualProactor(unusual, false);
		assertTrue (unusualProactor.getTimeout() == unusual);
		unusualProactor.setTimeout(timeout);
		unusualProactor.setTimeout(unusual);
		assertTrue (unusualProactor.getTimeout() == unusual);
	}

	// Without a timeout, run() polls all the time.
	SocketProactor proactor(Timespan(0), false);
	Thread runner;
	const bool started = startAndWait(runner, proactor);
	proactor.setTimeout(timeout);

	DatagramSocket sender(SocketAddress("127.0.0.1", 0), false);
	Poco::Event sent;
	proactor.addSendTo(sender, SocketProactor::Buffer(1, 0), sender.address(), [&sent](std::error_code, int) { sent.set(); });
	const bool completed = sent.tryWait(WAIT_TIMEOUT_MS);
	const bool idleAfterCompletion = isIdle();
	proactor.stop();
	runner.join();

	assertTrue (started);
	assertTrue (completed);
	assertTrue (proactor.getTimeout() == timeout);
	assertTrue (idleAfterCompletion);

	// With a negative timeout, run() does not wait for a socket without a limit.
	SocketProactor noSockets(false);
	noSockets.setTimeout(Timespan(NEGATIVE_TIMEOUT));
	const bool runs = startAndWait(runner, noSockets);
	noSockets.stop();
	if (!runs) noSockets.addSocket(sender, SocketProactor::POLL_WRITE); // ends the wait
	runner.join();
	assertTrue (runs);
}


void SocketProactorTest::testLowerTimeoutWhileIdle()
{
	constexpr std::chrono::seconds SEARCH_TIME(1);
	constexpr int HAS_WORK = -1;
	constexpr int CALLS_BEFORE_SLEEP = 2;
	constexpr Timespan::TimeDiff SHORTEST_SLEEP = Timespan::MILLISECONDS/2;
	constexpr nanoseconds LARGEST_STEP(1000);
	constexpr nanoseconds SMALLEST_STEP(20);
	const Timespan timeout(2*Timespan::MILLISECONDS);

	CountingErrorHandler errorHandler;
	const ErrorHandlerGuard guard(errorHandler);
	SocketProactor proactor(Timespan(0));

	// run() calls this function between two polls. A call that throws does not count
	// as work. After one that counts, there is another call before the next poll.
	std::atomic<int> idleCalls(0); // since the last work
	std::atomic<bool> slept(false);
	std::atomic<bool> tooLate(false);
	Stopwatch sinceLastCall;
	SocketProactor::Work work = [&]
	{
		proactor.addWork(work, 0);
		slept = sinceLastCall.elapsed() >= SHORTEST_SLEEP;
		sinceLastCall.restart();
		if (idleCalls == CALLS_BEFORE_SLEEP) tooLate = slept.load();
		if (idleCalls++ != HAS_WORK) throw std::runtime_error("nothing to do");
		proactor.setTimeout(timeout);
	};
	const auto waitFor = [](const auto& condition) { return CppUnit::waitForCondition(condition, WAIT_TIMEOUT_MS, 0); };

	proactor.addWork(work, 0);
	Thread runner;
	runner.start(proactor);
	bool startsSleeping = false;
	bool stopsSleeping = true;
	nanoseconds delay(0);
	nanoseconds step(LARGEST_STEP);
	for (const auto end = Clock::now() + SEARCH_TIME; stopsSleeping && Clock::now() < end;)
	{
		idleCalls = HAS_WORK;
		const bool worked = waitFor([&] { return idleCalls >= CALLS_BEFORE_SLEEP; });

		// Lowers the timeout at the moment at which run() begins to sleep: a bit
		// earlier than in the last round if run() slept then, else a bit later.
		const auto moment = Clock::now() + delay;
		while (Clock::now() < moment) {}
		proactor.setTimeout(Timespan(0));
		const bool called = waitFor([&] { return idleCalls > CALLS_BEFORE_SLEEP; });
		step = tooLate ? std::max(step/2, SMALLEST_STEP) : std::min(2*step, LARGEST_STEP);
		delay = tooLate ? std::max(delay - step, nanoseconds(0)) : delay + step;
		startsSleeping = startsSleeping || tooLate;
		stopsSleeping = worked && called && waitFor([&] { return !slept; });
	}
	proactor.stop();
	runner.join();
	assertTrue (startsSleeping);
	assertTrue (stopsSleeping);
}


void SocketProactorTest::testSocketWithoutImpl()
{
	SocketProactor proactor(false);
	StreamSocket ss(SocketAddress::IPv4);
	const StreamSocket moved(std::move(ss));
	SocketProactor::Buffer buf(1, 0);
	try
	{
		proactor.addReceive(ss, buf, nullptr); // NOLINT(bugprone-use-after-move)
		fail("socket without SocketImpl - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
	try
	{
		proactor.addSend(ss, buf, nullptr);
		fail("socket without SocketImpl - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
	try
	{
		proactor.addSend(ss, new SocketProactor::Buffer(1, 0), new SocketAddress("127.0.0.1", 0), nullptr, true);
		fail("socket without SocketImpl - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
}


void SocketProactorTest::testResetReportsError()
{
#if (defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_POLL)) && (POCO_OS != POCO_OS_NET_BSD)
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket s;
	s.connect(server.address());
	StreamSocket peer = server.acceptConnection();

	std::atomic<int> receiveError(-1);
	std::atomic<int> sendError(-1);
	SocketProactor::Buffer buf(1, 0);
	SocketProactor proactor(false);
	proactor.addReceive(s, buf, [&](std::error_code err, int) { receiveError = err.value(); });
	// The socket is polled for reading only: the reset completes the send.
	proactor.addSend(s, SocketProactor::Buffer(1, 0), [&](std::error_code err, int) { sendError = err.value(); });
	peer.setLinger(true, 0);
	peer.close();

	Stopwatch sw;
	sw.start();
	while (receiveError < 0 || sendError < 0)
	{
		if (sw.elapsedSeconds() > 4)
			fail("SocketProactor error completion timed out.", __LINE__, __FILE__);
		static_cast<void>(proactor.poll());
	}
	assertEqual (POCO_ECONNRESET, receiveError.load());
	assertEqual (POCO_ECONNRESET, sendError.load());
#else // the PollSet does not report a reset as an error
	std::cout << "not supported";
#endif
}


void SocketProactorTest::testHandlersAddedWhilePolling()
{
	static constexpr int SOCKET_COUNT = 50;

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	std::vector<StreamSocket> sockets;
	std::vector<StreamSocket> peers;
	for (int i = 0; i < SOCKET_COUNT; ++i)
	{
		sockets.emplace_back(server.address());
		peers.push_back(server.acceptConnection());
		peers.back().sendBytes("x", 1);
	}

	std::atomic<int> received(0);
	std::atomic<int> sent(0);
	std::atomic<int> errors(0);
	const auto onReceived = [&](std::error_code err, int bytes)
	{
		if (err.value() != 0 || bytes != 1) ++errors;
		++received;
	};
	const auto onSent = [&](std::error_code err, int bytes)
	{
		if (err.value() != 0 || bytes != 1) ++errors;
		++sent;
	};
	std::vector<SocketProactor::Buffer> buffers(SOCKET_COUNT, SocketProactor::Buffer(1, 0));
	SocketProactor proactor;
	std::atomic<bool> stop(false);
	Thread thread;
	thread.startFunc([&]
	{
		while (!stop) static_cast<void>(proactor.poll());
	});
	for (int i = 0; i < SOCKET_COUNT; ++i)
	{
		proactor.addSocket(sockets[i], SocketProactor::POLL_READ | SocketProactor::POLL_WRITE);
		proactor.addReceive(sockets[i], buffers[i], onReceived);
		proactor.addSend(sockets[i], SocketProactor::Buffer(1, 0), onSent);
	}
	const bool completed = CppUnit::waitForCondition([&] { return received == SOCKET_COUNT && sent == SOCKET_COUNT; }, 10000);

	stop = true;
	thread.join();
	assertTrue (completed);
	assertEqual (0, errors.load());
}


void SocketProactorTest::setUp()
{
}


void SocketProactorTest::tearDown()
{
}


CppUnit::Test* SocketProactorTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("SocketProactorTest");

	CppUnit_addTest(pSuite, SocketProactorTest, testTCPSocketProactor);
	CppUnit_addTest(pSuite, SocketProactorTest, testUDPSocketProactor);
	CppUnit_addTest(pSuite, SocketProactorTest, testSocketProactorStartStop);
	CppUnit_addTest(pSuite, SocketProactorTest, testWork);
	CppUnit_addTest(pSuite, SocketProactorTest, testTimedWork);
	CppUnit_addTest(pSuite, SocketProactorTest, testReleasesThrowingHandler);
	CppUnit_addTest(pSuite, SocketProactorTest, testStopLosesNoCompletion);
	CppUnit_addTest(pSuite, SocketProactorTest, testDestructorCallsNoHandler);
	CppUnit_addTest(pSuite, SocketProactorTest, testRunsAgainAfterStop);
	CppUnit_addTest(pSuite, SocketProactorTest, testStopBeforeRunCallsNoHandler);
	CppUnit_addTest(pSuite, SocketProactorTest, testStopWhileStopping);
	CppUnit_addTest(pSuite, SocketProactorTest, testNoCompletionWithoutIO);
	CppUnit_addTest(pSuite, SocketProactorTest, testIdleAfterCompletion);
	CppUnit_addTest(pSuite, SocketProactorTest, testIdleWhileRunning);
	CppUnit_addTest(pSuite, SocketProactorTest, testReleasesUnsentDatagram);
	CppUnit_addTest(pSuite, SocketProactorTest, testTimeout);
	CppUnit_addTest(pSuite, SocketProactorTest, testLowerTimeoutWhileIdle);
	CppUnit_addTest(pSuite, SocketProactorTest, testSocketWithoutImpl);
	CppUnit_addTest(pSuite, SocketProactorTest, testResetReportsError);
	CppUnit_addTest(pSuite, SocketProactorTest, testHandlersAddedWhilePolling);

	return pSuite;
}
