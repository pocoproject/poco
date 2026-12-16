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
#include "CountingErrorHandler.h"
#include "ErrorHandlerGuard.h"
#include "TextErrorHandler.h"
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
#include "Poco/Thread.h"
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

		void writable(const Poco::Net::Socket& socket)
		{
			dispatch(socket, static_cast<Poco::Net::SocketNotification*>(getWritableNotification()));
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


	class SuspendedConnection
		/// A connection of a ManualReactor and its client. The receive
		/// callback takes what the first call finds and suspends the
		/// connection, or holds its buffer; the data of later calls goes
		/// to the recorder.
	{
	public:
		SuspendedConnection() = delete;
		SuspendedConnection(const SuspendedConnection&) = delete;
		SuspendedConnection& operator = (const SuspendedConnection&) = delete;

		SuspendedConnection(Recorder& recorder, std::size_t maxPendingRequestSize, bool holdBuffer = false):
			_server(SocketAddress("127.0.0.1", 0)),
			_client(_server.address()),
			_socket(_server.acceptConnection())
		{
			_pConnection = std::make_shared<TCPReactorServerConnection>(_socket, _reactor);
			_pConnection->setRecvMessageCallback([this, &recorder, holdBuffer](const TcpReactorConnectionPtr& pConnection)
			{
				if (_first)
				{
					_first = false;
					pConnection->buffer().clear();
					if (holdBuffer) pConnection->holdBuffer();
					else pConnection->suspendUntilWritable();
				}
				else recorder.received(pConnection);
			});
			_pConnection->setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
			_pConnection->setMaxPendingRequestSize(maxPendingRequestSize);
			_pConnection->initialize();
		}

		~SuspendedConnection()
		{
			try
			{
				_pConnection->handleClose();
			}
			catch (...)
			{
			}
		}

		[[nodiscard]] bool suspend()
			/// Sends a first message and lets the connection read it. Returns
			/// false if it did not arrive.
		{
			sendAll(_client, "start");
			return deliverReadable() && !_first;
		}

		[[nodiscard]] bool deliverReadable()
			/// Waits, at most 500 ms, until the socket of the connection is
			/// readable and lets the connection read once. Returns false if
			/// the socket did not become readable.
		{
			if (!_socket.poll(Poco::Timespan(500*1000), Poco::Net::Socket::SELECT_READ)) return false;
			_reactor.readable(_socket);
			return true;
		}

		void deliverWritable()
		{
			_reactor.writable(_socket);
		}

		[[nodiscard]] StreamSocket& client()
		{
			return _client;
		}

		[[nodiscard]] TCPReactorServerConnection& connection()
		{
			return *_pConnection;
		}

	private:
		ManualReactor _reactor;
		ServerSocket _server;
		StreamSocket _client;
		StreamSocket _socket;
		TcpReactorConnectionPtr _pConnection;
		bool _first = true;
	};


	[[nodiscard]] std::vector<std::string> partsPassedOn(bool holdBuffer, const std::string& data, std::size_t sendSize)
		/// Sends data in pieces of sendSize bytes, each read on its own while
		/// the connection is suspended, or while its buffer is held. Returns the
		/// parts passed on afterwards, or none if a piece was not received.
	{
		std::vector<std::string> parts;
		Recorder recorder;
		SuspendedConnection suspended(recorder, 0, holdBuffer);
		if (!suspended.suspend()) return parts;

		TCPReactorServerConnection& connection = suspended.connection();
		connection.setRecvMessageCallback([&parts](const TcpReactorConnectionPtr& pConnection)
		{
			parts.push_back(pConnection->buffer());
			pConnection->buffer().clear();
		});
		for (std::size_t pos = 0; pos < data.size(); pos += sendSize)
		{
			sendAll(suspended.client(), data.substr(pos, sendSize));
			if (!suspended.deliverReadable()) return parts;
		}
		if (!holdBuffer)
		{
			suspended.deliverWritable();
			return parts;
		}
		while (connection.appendReceivedOrRelease())
		{
			parts.push_back(connection.buffer());
			connection.buffer().clear();
		}
		return parts;
	}


	class ReadingErrorHandler: public TextErrorHandler
		/// While it handles its first report, lets the connection read
		/// once on another thread.
	{
	public:
		ReadingErrorHandler() = delete;

		explicit ReadingErrorHandler(SuspendedConnection& connection):
			_connection(connection)
		{
		}

		~ReadingErrorHandler() override
		{
			try
			{
				_reader.join();
			}
			catch (...)
			{
				poco_unexpected();
			}
		}

		[[nodiscard]] bool joinReader()
			/// Waits for the read and returns true if the socket was readable.
		{
			_reader.join();
			return _read;
		}

	protected:
		void reported() override
		{
			if (reports() != 1) return;
			_reader.startFunc([this] { _read = _connection.deliverReadable(); });
			// Bounded: a report of the read waits until this one is handled.
			static_cast<void>(_reader.tryJoin(1000));
		}

	private:
		SuspendedConnection& _connection;
		Poco::Thread _reader;
		bool _read = false;
	};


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


	[[nodiscard]] std::size_t fillUnread(StreamSocket& socket, std::size_t maxWritten)
		/// Writes to the socket, whose peer does not read, until the socket
		/// stays unwritable for 200 ms or maxWritten bytes are written.
		/// Returns the number of bytes written.
	{
		// The socket can be unwritable for a moment while what was written
		// moves on to the peer.
		const Poco::Timespan wait(Poco::Timespan::TimeDiff(200)*1000);
		const std::string chunk(1024, 'w');
		std::size_t written = 0;
		while (written < maxWritten && (socket.poll(Poco::Timespan(0), Poco::Net::Socket::SELECT_WRITE)
			|| socket.poll(wait, Poco::Net::Socket::SELECT_WRITE)))
		{
			written += static_cast<std::size_t>(socket.sendBytes(chunk.data(), static_cast<int>(chunk.size())));
		}
		return written;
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


void TCPReactorServerTest::holdAndGiveBackBuffer(bool takeFirst)
{
	// What arrives while the buffer is held is kept apart and appended in order.
	Poco::Event holding;
	Poco::Event closed;
	std::atomic<int> receives {0};
	std::atomic<int> closes {0};
	TcpReactorConnectionPtr pHeld;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(false));
	server.setRecvMessageCallback([&receives, &holding, &pHeld, takeFirst](const TcpReactorConnectionPtr& pConnection)
	{
		++receives;
		if (takeFirst) pConnection->buffer().clear();
		pConnection->holdBuffer();
		pHeld = pConnection;
		holding.set();
	});
	server.setCloseCallback([&closes, &closed](const TcpReactorConnectionPtr&)
	{
		++closes;
		closed.set();
	});
	server.start();

	StreamSocket client(ss.address());
	sendAll(client, "first");
	assertTrue (holding.tryWait(10000));
	sendAll(client, "second");
	sendAll(client, "third");
	client.close();
	bool closedByClient = closed.tryWait(10000);
	server.stop();
	assertTrue (closedByClient);

	int appended = 0;
	while (pHeld->appendReceivedOrRelease()) ++appended;
	// The two sends can arrive in one read.
	assertTrue (appended >= 1 && appended <= 2);
	assertTrue (pHeld->buffer() == std::string(takeFirst ? "" : "first") + "secondthird");
	assertTrue (receives == 1);
	assertTrue (closes == 1);
}


void TCPReactorServerTest::testHoldAndGiveBackBuffer()
{
	holdAndGiveBackBuffer(false);
	holdAndGiveBackBuffer(true);
}


void TCPReactorServerTest::testDiscardLimitAfterResponseFromHolderThread()
{
	// The holder of the buffer ends the connection after a response.
	TextErrorHandler handler;
	ErrorHandlerGuard guard(handler);
	Poco::Event holding;
	Poco::Event closed;
	std::atomic<int> closes {0};
	TcpReactorConnectionPtr pHeld;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPServerParams::Ptr pParams = params(false);
	pParams->setMaxPendingRequestSize(1024);
	TCPReactorServer server(ss, pParams);
	server.setRecvMessageCallback([&holding, &pHeld](const TcpReactorConnectionPtr& pConnection)
	{
		pConnection->holdBuffer();
		pHeld = pConnection;
		holding.set();
	});
	server.setCloseCallback([&closes, &closed](const TcpReactorConnectionPtr&)
	{
		++closes;
		closed.set();
	});
	server.start();

	StreamSocket client(ss.address());
	sendAll(client, "first");
	assertTrue (holding.tryWait(10000));
	// dropped or discarded, depending on when it is read
	sendAll(client, "second");
	pHeld->closeAfterResponse();
	bool shutDown = closedByPeer(client);
	try
	{
		sendAll(client, pattern(64*1024));
	}
	catch (const Poco::IOException&)
	{
		// the server may close before all of it is sent
	}
	bool closedByServer = closed.tryWait(10000);
	server.stop();

	assertTrue (shutDown);
	assertTrue (closedByServer);
	assertTrue (closes == 1);
	assertTrue (handler.reports() == 1);
	assertTrue (handler.text().find("after the last response") != std::string::npos);
}


void TCPReactorServerTest::testHeldBufferLimitOnAppend()
{
	// Within the limit on its own, but not together with the held buffer.
	static constexpr std::size_t LIMIT {1024};
	TextErrorHandler handler;
	ErrorHandlerGuard guard(handler);
	Poco::Event holding;
	Poco::Event barrierReceived;
	TcpReactorConnectionPtr pHeld;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPServerParams::Ptr pParams = params(false);
	pParams->setMaxPendingRequestSize(LIMIT);
	TCPReactorServer server(ss, pParams);
	// Later callbacks are for the barrier connection.
	server.setRecvMessageCallback([&holding, &barrierReceived, &pHeld](const TcpReactorConnectionPtr& pConnection)
	{
		if (pHeld == nullptr)
		{
			pConnection->holdBuffer();
			pHeld = pConnection;
			holding.set();
		}
		else
		{
			pConnection->buffer().clear();
			barrierReceived.set();
		}
	});
	server.start();

	StreamSocket client(ss.address());
	sendAll(client, pattern(LIMIT/2 + 1));
	assertTrue (holding.tryWait(10000));
	sendAll(client, pattern(LIMIT/2));
	// One reactor thread: after the second round trip the client data is read.
	StreamSocket barrier(ss.address());
	for (int i = 0; i < 2; ++i)
	{
		sendAll(barrier, "b");
		assertTrue (barrierReceived.tryWait(10000));
	}
	const bool appended = pHeld->appendReceivedOrRelease();
	const bool closedByServer = closedByPeer(client);
	server.stop();

	assertTrue (!appended);
	assertTrue (closedByServer);
	assertTrue (handler.reports() == 1);
	assertTrue (handler.text().find("incomplete request exceeds") != std::string::npos);
}


void TCPReactorServerTest::testHeldBufferLimitReportedOnce()
{
	// The reactor thread reads while the holder reports the limit.
	static constexpr std::size_t LIMIT {8192};
	static constexpr std::size_t KEPT_APART[] {1000, 4096, 3000};
	Recorder recorder;
	SuspendedConnection held(recorder, LIMIT, true);
	ReadingErrorHandler handler(held);
	ErrorHandlerGuard guard(handler);
	if (!held.suspend()) fail("buffer not held");

	held.connection().buffer().assign(LIMIT - 500, '-');
	for (const std::size_t size: KEPT_APART)
	{
		sendAll(held.client(), pattern(size));
		if (!held.deliverReadable()) fail("data not received");
	}
	// Read while the limit is reported.
	sendAll(held.client(), pattern(4096));
	const bool appended = held.connection().appendReceivedOrRelease();
	const bool read = handler.joinReader();

	assertTrue (!appended);
	assertTrue (read);
	assertTrue (handler.reports() == 1);
	assertTrue (handler.text().find("incomplete request exceeds 8192 bytes") != std::string::npos);
	assertTrue (recorder.closedConnections() == 1);
	assertTrue (recorder.everyCloseOnce());
}


void TCPReactorServerTest::appendKeptApartInParts(std::size_t limit, std::size_t heldSize, std::size_t sentSize)
{
	// A holder that empties the buffer takes more than the limit in parts.
	static constexpr std::size_t READ_SIZE {4096};
	CountingErrorHandler handler;
	ErrorHandlerGuard guard(handler);
	Recorder recorder;
	SuspendedConnection held(recorder, limit, true);
	if (!held.suspend()) fail("buffer not held");

	std::string& buffer = held.connection().buffer();
	buffer.assign(heldSize, '-');
	const std::string sent = pattern(sentSize);
	sendAll(held.client(), sent);
	while (recorder.closedConnections() == 0 && held.deliverReadable())
	{
	}
	std::string appended;
	std::size_t appends = 0;
	std::size_t before = heldSize;
	while (held.connection().appendReceivedOrRelease())
	{
		const std::size_t grown = buffer.size() - before;
		assertTrue (grown > 0 && grown <= READ_SIZE);
		appended.append(buffer, before);
		// a handler that consumed a request
		buffer.clear();
		before = 0;
		++appends;
	}

	// A read can return less than READ_SIZE.
	assertTrue (appends >= (sentSize + READ_SIZE - 1)/READ_SIZE);
	assertTrue (appended == sent);
	assertTrue (recorder.closedConnections() == 0);
	assertTrue (handler.reports() == 0);
}


void TCPReactorServerTest::testHeldBufferAppendWithinLimit()
{
	appendKeptApartInParts(10000, 5000, 6000);
}


void TCPReactorServerTest::testHeldBufferAppendsInParts()
{
	appendKeptApartInParts(64*1024, 0, 10*4096 + 123);
}


void TCPReactorServerTest::smallReadsJoined(bool holdBuffer)
{
	static constexpr std::size_t PART_SIZE {4096};
	const std::string few = pattern(100);
	assertTrue (partsPassedOn(holdBuffer, few, 1) == std::vector<std::string>{few});

	// not a divisor of PART_SIZE
	static constexpr std::size_t SEND_SIZE {1000};
	const std::string many = pattern(10*SEND_SIZE);
	const std::vector<std::string> parts = partsPassedOn(holdBuffer, many, SEND_SIZE);
	assertTrue (parts.size() > 1 && parts.size() < many.size()/SEND_SIZE);
	std::string joined;
	for (const std::string& part: parts)
	{
		assertTrue (part.size() <= PART_SIZE);
		joined += part;
	}
	assertTrue (joined == many);
}


void TCPReactorServerTest::testHeldBufferJoinsSmallReads()
{
	smallReadsJoined(true);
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


void TCPReactorServerTest::testSuspendCallsAgainWhenWritable()
{
	Recorder recorder;
	std::atomic<int> calls {0};
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(false));
	server.setRecvMessageCallback([&recorder, &calls](const TcpReactorConnectionPtr& pConnection)
	{
		// the socket can take output: the callback is called again at once
		if (++calls == 1)
		{
			recorder.seen(pConnection);
			pConnection->suspendUntilWritable();
		}
		else recorder.received(pConnection);
	});
	server.start();

	StreamSocket client(ss.address());
	sendAll(client, "hello");
	const bool calledAgain = recorder.waitForReceives(2);
	server.stop();

	assertTrue (calledAgain);
	assertTrue (recorder.receives() == 2);
	assertTrue (recorder.data() == "hello");
}


void TCPReactorServerTest::testSuspendKeepsReceivedData()
{
	// What is read while the connection is suspended reaches the receive
	// callback only when the socket is writable, in the order it was sent.
	// The test delivers the events, so that no event comes from the network.
	Recorder recorder;
	SuspendedConnection connection(recorder, 0);
	if (!connection.suspend()) fail("connection not suspended");

	// more than one read takes
	const std::string data = pattern(32*1024);
	sendAll(connection.client(), data);
	int reads = 0;
	while (reads < 1000 && connection.deliverReadable()) ++reads;
	assertTrue (reads > 1);
	assertTrue (recorder.receives() == 0);

	connection.deliverWritable();
	assertTrue (recorder.data() == data);
	// small reads are passed on together
	assertTrue (recorder.receives() > 1 && recorder.receives() <= reads);
	assertTrue (recorder.closedConnections() == 0);
}


void TCPReactorServerTest::testSuspendJoinsSmallReads()
{
	smallReadsJoined(false);
}


void TCPReactorServerTest::testSuspendedConnectionReset()
{
	Recorder recorder;
	SuspendedConnection connection(recorder, 0);
	if (!connection.suspend()) fail("connection not suspended");

	connection.client().setLinger(true, 0);
	connection.client().close();
	if (!connection.deliverReadable()) fail("reset not seen by the server");
	assertTrue (recorder.closedConnections() == 1);
	assertTrue (recorder.receives() == 0);
}


void TCPReactorServerTest::testSuspendedConnectionResetInReactor()
{
	// The reactor serves every connection. A suspended connection that the
	// client resets is closed through the readable observer it keeps, and
	// the reactor goes on serving the other connections.
	static constexpr std::size_t MAX_WRITTEN = 64*1024*1024;
	Recorder recorder;
	Poco::Event suspended;
	std::atomic<bool> first {true};
	std::atomic<bool> overflowed {false};
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(false));
	// An assertion would throw on the reactor thread; the test checks overflowed instead.
	server.setRecvMessageCallback([&recorder, &suspended, &first, &overflowed](const TcpReactorConnectionPtr& pConnection)
	{
		if (!first.exchange(false))
		{
			recorder.received(pConnection);
			return;
		}
		pConnection->buffer().clear();
		StreamSocket socket = pConnection->socket();
		overflowed = fillUnread(socket, MAX_WRITTEN) >= MAX_WRITTEN;
		if (!overflowed) pConnection->suspendUntilWritable();
		suspended.set();
	});
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	StreamSocket client1(Poco::Net::IPAddress::IPv4);
	client1.setReceiveBufferSize(8192);
	client1.connect(ss.address());
	sendAll(client1, "first");
	const bool suspendedInTime = suspended.tryWait(10000);
	client1.setLinger(true, 0);
	client1.close();
	const bool closed = recorder.waitForCloses(1);
	StreamSocket client2(ss.address());
	const std::string second("second");
	sendAll(client2, second);
	const bool arrived = recorder.waitForData(second.size());
	server.stop();

	if (!suspendedInTime) fail("first connection not suspended");
	if (overflowed) fail("socket took more than 64 MB without a reader");
	if (!closed) fail("suspended connection not closed after the reset");
	if (!arrived) fail("second connection not served after the reset");
	assertTrue (recorder.data() == second);
	assertTrue (recorder.everyCloseOnce());
}


void TCPReactorServerTest::testSuspendedConnectionPendingLimit()
{
	constexpr std::size_t LIMIT = 64*1024;
	Recorder recorder;
	SuspendedConnection connection(recorder, LIMIT);
	if (!connection.suspend()) fail("connection not suspended");

	// sent in a thread of its own, since the server reads only when the test lets it
	Poco::Thread sender;
	StreamSocket client = connection.client();
	sender.startFunc([client]() mutable
	{
		try
		{
			sendAll(client, pattern(1024*1024));
		}
		catch (const Poco::IOException&)
		{
			// the server closes before all of it is sent
		}
	});
	int reads = 0;
	while (reads < 1000 && recorder.closedConnections() == 0 && connection.deliverReadable()) ++reads;
	const bool closed = recorder.closedConnections() == 1;
	// ends a send of the thread that waits, before the socket is closed
	try
	{
		connection.client().shutdown();
	}
	catch (const Poco::Exception&)
	{
	}
	sender.join();
	connection.client().setLinger(true, 0);
	connection.client().close();

	if (!closed) fail("connection not closed at the maximum pending request size");
	assertTrue (recorder.receives() == 0);
}


void TCPReactorServerTest::testCanSendPollsAfterBudget()
{
	static constexpr std::size_t SEND_BUDGET = 1024;
	static constexpr std::size_t MAX_WRITTEN = 64*1024*1024;
	ManualReactor reactor;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket client(ss.address());
	StreamSocket socket = ss.acceptConnection();
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);

	// the client does not read
	const std::size_t written = fillUnread(socket, MAX_WRITTEN);
	if (written >= MAX_WRITTEN) fail("socket took more than 64 MB without a reader");

	// without counted output the socket is not polled
	assertTrue (pConnection->canSend());
	pConnection->addSent(SEND_BUDGET);
	assertTrue (!pConnection->canSend());

	client.setReceiveTimeout(Poco::Timespan(10, 0));
	char buffer[16384];
	std::size_t received = 0;
	while (received < written)
	{
		const int n = client.receiveBytes(buffer, sizeof(buffer));
		if (n <= 0) fail("connection closed before everything written was received");
		received += static_cast<std::size_t>(n);
	}

	if (!socket.poll(Poco::Timespan(10, 0), Poco::Net::Socket::SELECT_WRITE)) fail("socket not writable after the client read everything");
	assertTrue (pConnection->canSend());
	assertTrue (pConnection->canSend());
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
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendCallsAgainWhenWritable);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendKeepsReceivedData);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendJoinsSmallReads);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseAfterResponseDropsReceivedParts);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendedConnectionReset);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendedConnectionResetInReactor);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendedConnectionPendingLimit);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCanSendPollsAfterBudget);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHoldAndGiveBackBuffer);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testDiscardLimitAfterResponseFromHolderThread);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHeldBufferLimitOnAppend);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHeldBufferLimitReportedOnce);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHeldBufferAppendWithinLimit);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHeldBufferAppendsInParts);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHeldBufferJoinsSmallReads);

	return pSuite;
}
