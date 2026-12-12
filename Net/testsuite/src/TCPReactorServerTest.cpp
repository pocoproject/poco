//
// TCPReactorServerTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TCPReactorServerTest.h"
#include "SendAll.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/TCPReactorServer.h"
#include "Poco/Net/TCPReactorServerConnection.h"
#include "Poco/Net/TCPServerParams.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/StreamSocketImpl.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketReactor.h"
#include "Poco/Net/SocketNotification.h"
#include "Poco/Net/NetException.h"
#include "Poco/Exception.h"
#include "Poco/Event.h"
#include "Poco/Timespan.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>


using Poco::Net::TCPReactorServer;
using Poco::Net::TCPReactorServerConnection;
using Poco::Net::TcpReactorConnectionPtr;
using Poco::Net::TCPServerParams;
using Poco::Net::ServerSocket;
using Poco::Net::StreamSocket;
using Poco::Net::SocketAddress;


namespace
{
	constexpr std::chrono::seconds ACCEPT_WAIT_LIMIT{10};


	class Recorder
		/// Keeps what the callbacks of the connections were given,
		/// and lets a test wait for it.
	{
	public:
		void received(const TcpReactorConnectionPtr& pConnection)
			/// Takes what the connection has in its buffer.
		{
			std::lock_guard<std::mutex> lock(_mutex);
			++_receives;
			_data += pConnection->buffer();
			pConnection->buffer().clear();
			_changed.notify_all();
		}

		void seen(const TcpReactorConnectionPtr& pConnection)
			/// Counts the call and leaves the buffer of the connection as it is.
		{
			std::lock_guard<std::mutex> lock(_mutex);
			++_receives;
			_changed.notify_all();
		}

		void closed(const TcpReactorConnectionPtr& pConnection)
		{
			std::lock_guard<std::mutex> lock(_mutex);
			++_closes[pConnection.get()];
			// keeps the address from being given to a later connection,
			// which would then be counted as this one
			_seen.push_back(pConnection);
			_left.push_back(pConnection->buffer());
			_changed.notify_all();
		}

		bool waitForData(std::size_t size, int milliseconds = 10000)
			/// Waits until size bytes were received in all.
		{
			std::unique_lock<std::mutex> lock(_mutex);
			return _changed.wait_for(lock, std::chrono::milliseconds(milliseconds), [this, size] { return _data.size() >= size; });
		}

		bool waitForReceives(int count, int milliseconds = 10000)
			/// Waits until the receive callback was called count times in all.
		{
			std::unique_lock<std::mutex> lock(_mutex);
			return _changed.wait_for(lock, std::chrono::milliseconds(milliseconds), [this, count] { return _receives >= count; });
		}

		bool waitForCloses(std::size_t connections, int milliseconds = 10000)
			/// Waits until the given number of connections have closed.
		{
			std::unique_lock<std::mutex> lock(_mutex);
			return _changed.wait_for(lock, std::chrono::milliseconds(milliseconds), [this, connections] { return _closes.size() >= connections; });
		}

		std::string data() const
		{
			std::lock_guard<std::mutex> lock(_mutex);
			return _data;
		}

		int receives() const
		{
			std::lock_guard<std::mutex> lock(_mutex);
			return _receives;
		}

		std::size_t closedConnections() const
		{
			std::lock_guard<std::mutex> lock(_mutex);
			return _closes.size();
		}

		bool everyCloseOnce() const
			/// Returns true if no connection reported its close more than once.
		{
			std::lock_guard<std::mutex> lock(_mutex);
			for (const auto& c: _closes)
			{
				if (c.second != 1) return false;
			}
			return true;
		}

		std::vector<std::string> leftAtClose() const
			/// Returns what the buffers of the connections held when they closed.
		{
			std::lock_guard<std::mutex> lock(_mutex);
			return _left;
		}

	private:
		std::string _data;
		int _receives = 0;
		std::map<const TCPReactorServerConnection*, int> _closes;
		std::vector<std::weak_ptr<TCPReactorServerConnection>> _seen;
		std::vector<std::string> _left;
		mutable std::mutex _mutex;
		std::condition_variable _changed;
	};


	class ManualReactor: public Poco::Net::SocketReactor
		/// A reactor that is not run: the test delivers the events itself,
		/// one at a time, and so knows what a connection does with each.
	{
	public:
		void readable(const Poco::Net::Socket& socket)
		{
			dispatch(socket, static_cast<Poco::Net::SocketNotification*>(getReadableNotification()));
		}

		using Poco::Net::SocketReactor::onError;
	};


	class HoldingSocketImpl: public Poco::Net::StreamSocketImpl
		/// A socket that hands out data it holds already, so that a test
		/// knows what every read finds without waiting for a network.
		/// A TLS socket holds what it has decrypted in this way: none
		/// of it is on the network, and the socket does not become
		/// readable for it.
	{
	public:
		enum End
			/// What a read finds once the data is used up.
		{
			END_NOTHING, /// nothing for now
			END_CLOSED,  /// the peer has closed the connection
			END_RESET    /// the peer has reset the connection
		};

		HoldingSocketImpl(const std::string& data, bool blocking, bool secure = false, End end = END_NOTHING):
			_data(data),
			_blocking(blocking),
			_secure(secure),
			_end(end)
		{
			init(AF_INET);
		}

		int receiveBytes(void* buffer, int length, int flags = 0) override
		{
			if (_pos == _data.size())
			{
				if (_end == END_RESET) throw Poco::Net::ConnectionResetException();
				if (_end == END_NOTHING && _blocking) _waited = true;
				return _end == END_CLOSED ? 0 : -1;
			}
			const std::size_t n = std::min(static_cast<std::size_t>(length), _data.size() - _pos);
			std::memcpy(buffer, _data.data() + _pos, n);
			_pos += n;
			return static_cast<int>(n);
		}

		int available() override
		{
			return static_cast<int>(_data.size() - _pos);
		}

		bool secure() const override
		{
			return _secure;
		}

		bool getBlocking() const override
		{
			return _blocking;
		}

		[[nodiscard]] bool waited() const
			/// Returns true if a blocking read found nothing, where a real
			/// blocking socket would have waited.
		{
			return _waited;
		}

	private:
		std::string _data;
		std::size_t _pos = 0;
		bool _blocking;
		bool _secure;
		End _end;
		bool _waited = false;
	};


	TCPServerParams::Ptr params(bool nonBlocking)
	{
		TCPServerParams::Ptr pParams = new TCPServerParams;
		pParams->setReactorMode(true);
		pParams->setUseSelfReactor(true);
		pParams->setNonBlocking(nonBlocking);
		return pParams;
	}


	std::string pattern(std::size_t size)
	{
		std::string data(size, '\0');
		for (std::size_t i = 0; i < size; ++i) data[i] = static_cast<char>('!' + i % 89);
		return data;
	}


	bool closedByPeer(StreamSocket& socket, int milliseconds = 10000)
		/// Returns true if the peer closes or resets the connection
		/// within the given time.
	{
		// No socket option is set for the waiting: a connection that
		// was reset may not take one any more.
		try
		{
			if (!socket.poll(Poco::Timespan(Poco::Timespan::TimeDiff(milliseconds)*1000), Poco::Net::Socket::SELECT_READ)) return false;
			char buffer[256];
			return socket.receiveBytes(buffer, sizeof(buffer)) == 0;
		}
		catch (const Poco::TimeoutException&)
		{
			return false;
		}
		catch (const Poco::IOException&)
		{
			return true;
		}
	}
}


TCPReactorServerTest::TCPReactorServerTest(const std::string& name): CppUnit::TestCase(name)
{
}


TCPReactorServerTest::~TCPReactorServerTest()
{
}


void TCPReactorServerTest::testSuppliedSocket()
{
	Recorder recorder;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(false));
	server.setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.received(pConnection); });
	server.start();
	assertTrue (server.port() == ss.address().port());

	StreamSocket client(ss.address());
	const std::string hello("hello");
	sendAll(client, hello);
	bool arrived = recorder.waitForData(hello.size());
	server.stop();
	assertTrue (arrived);
	assertTrue (recorder.data() == hello);
}


void TCPReactorServerTest::testNonBlockingRead()
{
	Recorder recorder;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(true));
	server.setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.received(pConnection); });
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	// Far more than is read for one event, and more than the socket buffers
	// hold: the reads that find nothing must leave the connection open.
	const std::string data = pattern(1024*1024);
	StreamSocket client(ss.address());
	// a server that stopped reading would fail the test, not hold it up
	client.setSendTimeout(Poco::Timespan(30, 0));
	sendAll(client, data);
	bool arrived = recorder.waitForData(data.size());
	std::size_t closedBefore = recorder.closedConnections();
	client.close();
	bool closed = recorder.waitForCloses(1);
	server.stop();
	assertTrue (arrived);
	assertTrue (closedBefore == 0);
	assertTrue (closed);
	assertTrue (recorder.data() == data);
	assertTrue (recorder.everyCloseOnce());
}


void TCPReactorServerTest::testReadsPerEvent()
{
	// The reactor is not run and the socket holds its data: what a
	// connection reads for one event is seen exactly. The data is several
	// times what one read takes.
	const std::string data = pattern(32*1024);
	for (int blocking = 0; blocking < 2; ++blocking)
	{
		Recorder recorder;
		ManualReactor reactor;
		StreamSocket socket(new HoldingSocketImpl(data, blocking != 0));
		auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
		pConnection->setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConn) { recorder.received(pConn); });
		pConnection->setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConn) { recorder.closed(pConn); });
		pConnection->initialize();

		reactor.readable(socket);
		if (blocking)
		{
			// one read, since a second one could wait
			assertTrue (recorder.receives() == 1);
			const std::string first = recorder.data();
			assertTrue (!first.empty());
			assertTrue (first.size() < data.size());
			assertTrue (data.compare(0, first.size(), first) == 0);
			reactor.readable(socket);
			assertTrue (recorder.receives() == 2);
			assertTrue (recorder.data().size() > first.size());
			assertTrue (recorder.data().size() < data.size());
			assertTrue (data.compare(0, recorder.data().size(), recorder.data()) == 0);
		}
		else
		{
			// read until nothing was left, and still open
			assertTrue (recorder.receives() > 1);
			assertTrue (recorder.data() == data);
			reactor.readable(socket);
			assertTrue (recorder.data() == data);
		}
		assertTrue (recorder.closedConnections() == 0);

		pConnection->handleClose();
		assertTrue (recorder.closedConnections() == 1);
	}
}


void TCPReactorServerTest::testReadsHeldData()
{
	// Reading for one event ends after a number of reads, since what is
	// left on the network is signalled again. What a secure socket holds
	// itself is not, and has to be read to the end. The data is more than
	// those reads take.
	const std::string data = pattern(100*1024);
	for (int secure = 0; secure < 2; ++secure)
	{
		Recorder recorder;
		ManualReactor reactor;
		StreamSocket socket(new HoldingSocketImpl(data, false, secure != 0));
		auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
		pConnection->setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConn) { recorder.received(pConn); });
		pConnection->setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConn) { recorder.closed(pConn); });
		pConnection->initialize();

		reactor.readable(socket);
		if (secure)
		{
			assertTrue (recorder.data() == data);
		}
		else
		{
			assertTrue (!recorder.data().empty());
			assertTrue (recorder.data().size() < data.size());
			// the rest with the events that follow
			for (int i = 0; i < 100 && recorder.data().size() < data.size(); ++i)
			{
				reactor.readable(socket);
			}
			assertTrue (recorder.data() == data);
		}
		// reads that find nothing leave the connection open
		reactor.readable(socket);
		assertTrue (recorder.closedConnections() == 0);

		pConnection->handleClose();
		assertTrue (recorder.closedConnections() == 1);
	}
}


void TCPReactorServerTest::dataBeforeErrorIsDelivered(bool blocking)
{
	// A peer that closes or is lost may be reported as an error, together
	// with its last data being readable. The data is more than is read for
	// one event: the rest must reach the receive callback before the
	// connection closes. Such an error may also come while the peer is still
	// there; a blocking socket is then read only for what it holds.
	const std::string data = pattern(100*1024);
	const HoldingSocketImpl::End ends[] = {HoldingSocketImpl::END_CLOSED, HoldingSocketImpl::END_RESET, HoldingSocketImpl::END_NOTHING};
	for (HoldingSocketImpl::End end: ends)
	{
		Recorder recorder;
		ManualReactor reactor;
		StreamSocket socket(new HoldingSocketImpl(data, blocking, false, end));
		auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
		pConnection->setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConn) { recorder.received(pConn); });
		pConnection->setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConn) { recorder.closed(pConn); });
		pConnection->initialize();

		reactor.readable(socket);
		assertTrue (!recorder.data().empty());
		assertTrue (recorder.data().size() < data.size());
		assertTrue (recorder.closedConnections() == 0);

		reactor.onError(0, "simulated error");
		assertTrue (!static_cast<HoldingSocketImpl*>(socket.impl())->waited());
		assertTrue (recorder.data() == data);
		assertTrue (recorder.closedConnections() == 1);
		assertTrue (recorder.everyCloseOnce());

		// closed: nothing more is delivered, and nothing is reported twice
		reactor.onError(0, "simulated error");
		reactor.readable(socket);
		pConnection->handleClose();
		assertTrue (recorder.data() == data);
		assertTrue (recorder.closedConnections() == 1);
		assertTrue (recorder.everyCloseOnce());
	}
}


void TCPReactorServerTest::testDataBeforeErrorIsDelivered()
{
	dataBeforeErrorIsDelivered(false);
	dataBeforeErrorIsDelivered(true);
}


void TCPReactorServerTest::testCloseCallbackOnce()
{
	Recorder recorder;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(true));
	server.setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConnection)
	{
		if (pConnection->buffer() == "throw") throw Poco::ApplicationException("thrown by the receive callback");
		if (pConnection->buffer() == "keep")
			recorder.seen(pConnection);
		else
			recorder.received(pConnection);
	});
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	// One connection is closed by its peer, one because the receive callback
	// throws, and one by the server when it stops.
	StreamSocket byPeer(ss.address());
	sendAll(byPeer, "keep");
	byPeer.close();
	StreamSocket byException(ss.address());
	sendAll(byException, "throw");
	bool twoClosed = recorder.waitForCloses(2);
	StreamSocket byStop(ss.address());
	sendAll(byStop, "taken");
	bool arrived = recorder.waitForData(5);
	server.stop();

	assertTrue (twoClosed);
	assertTrue (arrived);
	assertTrue (recorder.closedConnections() == 3);
	assertTrue (recorder.everyCloseOnce());

	// what was not taken out of a buffer is still there at the close
	std::vector<std::string> left = recorder.leftAtClose();
	assertTrue (left.size() == 3);
	int kept = 0;
	int thrown = 0;
	int empty = 0;
	for (const auto& l: left)
	{
		if (l == "keep") ++kept;
		else if (l == "throw") ++thrown;
		else if (l.empty()) ++empty;
	}
	assertTrue (kept == 1);
	assertTrue (thrown == 1);
	assertTrue (empty == 1);
}


void TCPReactorServerTest::callbackCloses(bool nonBlocking)
{
	Recorder recorder;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(nonBlocking));
	server.setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConnection)
	{
		recorder.received(pConnection);
		pConnection->handleClose();
		pConnection->handleClose();
	});
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	// More than one read takes: reading must end with the close.
	StreamSocket client(ss.address());
	try
	{
		sendAll(client, pattern(64*1024));
	}
	catch (const Poco::Exception&)
	{
		// the server may close before everything is sent
	}
	bool closed = recorder.waitForCloses(1);
	bool seenByPeer = closedByPeer(client);
	server.stop();

	assertTrue (closed);
	assertTrue (seenByPeer);
	assertTrue (recorder.receives() == 1);
	assertTrue (recorder.closedConnections() == 1);
	assertTrue (recorder.everyCloseOnce());
}


void TCPReactorServerTest::testCallbackCloses()
{
	callbackCloses(false);
	callbackCloses(true);
}


void TCPReactorServerTest::closeAfterResponseDiscards(bool nonBlocking)
{
	Recorder recorder;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(nonBlocking));
	server.setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConnection)
	{
		recorder.received(pConnection);
		pConnection->closeAfterResponse();
	});
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	StreamSocket client(ss.address());
	sendAll(client, "first");
	// the server has shut down its sending side
	bool shutDown = closedByPeer(client);
	// read and discarded: no reset
	sendAll(client, pattern(64*1024));
	bool openAfterData = !recorder.waitForCloses(1, 200);
	client.shutdownSend();
	bool closed = recorder.waitForCloses(1);
	server.stop();

	assertTrue (shutDown);
	assertTrue (openAfterData);
	assertTrue (closed);
	assertTrue (recorder.receives() == 1);
	assertTrue (recorder.data() == "first");
	// what was discarded is not in the buffer
	assertTrue (recorder.leftAtClose().size() == 1);
	assertTrue (recorder.leftAtClose()[0].empty());
}


void TCPReactorServerTest::testCloseAfterResponseDiscardsUntilClose()
{
	closeAfterResponseDiscards(false);
	closeAfterResponseDiscards(true);
}


void TCPReactorServerTest::closeAfterResponseNotConnected(bool reset)
{
	Recorder recorder;
	Poco::Event entered;
	Poco::Event resetDone;
	std::atomic<bool> thrown {false};
	std::atomic<bool> resetSeen {false};
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(false));
	// An assertion in the callback would throw on the reactor thread, so
	// what it finds is asserted in the test thread.
	server.setRecvMessageCallback([&recorder, &entered, &resetDone, &thrown, &resetSeen, reset](const TcpReactorConnectionPtr& pConnection)
	{
		recorder.received(pConnection);
		entered.set();
		try
		{
			if (reset)
			{
				resetSeen = resetDone.tryWait(10000) && pConnection->socket().poll(Poco::Timespan(10, 0), Poco::Net::Socket::SELECT_READ);
			}
			else
			{
				// as the stream of a response without a length does
				StreamSocket socket = pConnection->socket();
				socket.shutdownSend();
			}
			pConnection->closeAfterResponse();
		}
		catch (const Poco::Exception&)
		{
			thrown = true;
		}
	});
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	StreamSocket client(ss.address());
	sendAll(client, "x");
	assertTrue (entered.tryWait(10000));
	if (reset)
	{
		client.setLinger(true, 0);
		client.close();
		resetDone.set();
	}
	else
	{
		assertTrue (closedByPeer(client));
		client.shutdownSend();
	}
	assertTrue (recorder.waitForCloses(1));
	server.stop();
	// otherwise the shutdown after a reset was not exercised
	if (reset) assertTrue (resetSeen);
	assertTrue (!thrown);
}


void TCPReactorServerTest::testCloseAfterResponseIgnoresNotConnected()
{
	closeAfterResponseNotConnected(true);
	closeAfterResponseNotConnected(false);
}


void TCPReactorServerTest::testCloseAfterResponseDiscardLimit()
{
	Recorder recorder;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPServerParams::Ptr pParams = params(false);
	pParams->setMaxPendingRequestSize(1024);
	TCPReactorServer server(ss, pParams);
	server.setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConnection)
	{
		recorder.received(pConnection);
		pConnection->closeAfterResponse();
	});
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	StreamSocket client(ss.address());
	sendAll(client, "first");
	bool shutDown = closedByPeer(client);
	// The client does not close: the server closes once the limit is exceeded.
	try
	{
		sendAll(client, pattern(64*1024));
	}
	catch (const Poco::IOException&)
	{
		// the server may close before all of it is sent
	}
	bool closed = recorder.waitForCloses(1);
	server.stop();

	assertTrue (shutDown);
	assertTrue (closed);
	assertTrue (recorder.everyCloseOnce());
	assertTrue (recorder.receives() == 1);
	assertTrue (recorder.data() == "first");
}


bool TCPReactorServerTest::acceptedNoDelay(const TCPServerParams::Ptr& pParams)
{
	std::promise<bool> noDelay;
	std::future<bool> result = noDelay.get_future();
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, pParams);
	server.setAcceptCallback([&noDelay](const TcpReactorConnectionPtr& pConnection)
	{
		noDelay.set_value(pConnection->socket().getNoDelay());
		return false;
	});
	server.start();

	StreamSocket client(ss.address());
	bool accepted = result.wait_for(ACCEPT_WAIT_LIMIT) == std::future_status::ready;
	server.stop();
	assertTrue (accepted);
	return result.get();
}


void TCPReactorServerTest::testNoDelay()
{
	assertTrue (acceptedNoDelay(params(false)));

	TCPServerParams::Ptr pParams = params(false);
	pParams->setNoDelay(false);
	assertTrue (!acceptedNoDelay(pParams));
}


void TCPReactorServerTest::setUp()
{
}


void TCPReactorServerTest::tearDown()
{
}


CppUnit::Test* TCPReactorServerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("TCPReactorServerTest");

	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuppliedSocket);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testNonBlockingRead);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testReadsPerEvent);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testReadsHeldData);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testDataBeforeErrorIsDelivered);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseCallbackOnce);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCallbackCloses);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testNoDelay);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseAfterResponseDiscardsUntilClose);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseAfterResponseIgnoresNotConnected);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseAfterResponseDiscardLimit);

	return pSuite;
}
