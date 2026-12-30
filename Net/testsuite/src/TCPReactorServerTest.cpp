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
#include "FillFull.h"
#include "TextErrorHandler.h"
#include "CollectingChannel.h"
#include "JoinGuard.h"
#include "LoggerGuard.h"
#include "Throws.h"
#include "TimeoutCounter.h"
#include "WriteFile.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/TCPReactorServer.h"
#include "Poco/Net/TCPReactorAcceptor.h"
#include "Poco/Net/TCPReactorServerConnection.h"
#include "Poco/Net/TCPServerParams.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/StreamSocketImpl.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketDefs.h"
#include "Poco/Net/SocketReactor.h"
#include "Poco/Net/SocketNotification.h"
#include "Poco/Net/NetException.h"
#include "Poco/AbstractObserver.h"
#include "Poco/AutoPtr.h"
#include "Poco/Bugcheck.h"
#include "Poco/Clock.h"
#include "Poco/Exception.h"
#include "Poco/Event.h"
#include "Poco/FileStream.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include "Poco/NObserver.h"
#include "Poco/Notification.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Thread.h"
#include "Poco/Timespan.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <exception>
#include <functional>
#include <future>
#include <ios>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>


using Poco::Net::TCPReactorServer;
using Poco::Net::TCPReactorServerConnection;
using Poco::Net::TcpReactorConnectionPtr;
using Poco::Net::TCPServerParams;
using Poco::Net::OutputLimitException;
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
			std::scoped_lock lock(_mutex);
			++_receives;
			_data += pConnection->buffer();
			pConnection->buffer().clear();
			_changed.notify_all();
		}

		void seen(const TcpReactorConnectionPtr& pConnection)
			/// Counts the call and leaves the buffer of the connection as it is.
		{
			std::scoped_lock lock(_mutex);
			++_receives;
			_changed.notify_all();
		}

		void closed(const TcpReactorConnectionPtr& pConnection)
		{
			std::scoped_lock lock(_mutex);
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
			std::unique_lock lock(_mutex);
			return _changed.wait_for(lock, std::chrono::milliseconds(milliseconds), [this, size] { return _data.size() >= size; });
		}

		bool waitForReceives(int count, int milliseconds = 10000)
			/// Waits until the receive callback was called count times in all.
		{
			std::unique_lock lock(_mutex);
			return _changed.wait_for(lock, std::chrono::milliseconds(milliseconds), [this, count] { return _receives >= count; });
		}

		bool waitForCloses(std::size_t connections, int milliseconds = 10000)
			/// Waits until the given number of connections have closed.
		{
			std::unique_lock lock(_mutex);
			return _changed.wait_for(lock, std::chrono::milliseconds(milliseconds), [this, connections] { return _closes.size() >= connections; });
		}

		std::string data() const
		{
			std::scoped_lock lock(_mutex);
			return _data;
		}

		int receives() const
		{
			std::scoped_lock lock(_mutex);
			return _receives;
		}

		std::size_t closedConnections() const
		{
			std::scoped_lock lock(_mutex);
			return _closes.size();
		}

		bool everyCloseOnce() const
			/// Returns true if no connection reported its close more than once.
		{
			std::scoped_lock lock(_mutex);
			for (const auto& c: _closes)
			{
				if (c.second != 1) return false;
			}
			return true;
		}

		std::vector<std::string> leftAtClose() const
			/// Returns what the buffers of the connections held when they closed.
		{
			std::scoped_lock lock(_mutex);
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


	void record(TCPReactorServerConnection& connection, Recorder& recorder)
		/// Passes what the connection receives and its close to the recorder.
	{
		connection.setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.received(pConnection); });
		connection.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	}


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
		using Poco::Net::SocketReactor::onTimeout;
	};


	class HoldingSocketImpl: public Poco::Net::StreamSocketImpl
		/// A socket that hands out data it holds already, so that a test
		/// knows what every read finds without waiting for a network.
		/// A TLS socket holds what it has decrypted in this way: none
		/// of it is on the network, and the socket does not become
		/// readable for it.
	{
	public:
		enum class End
			/// What a read finds once the data is used up.
		{
			END_NOTHING, /// nothing for now
			END_CLOSED,  /// the peer has closed the connection
			END_RESET    /// the peer has reset the connection
		};

		using enum End;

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
			if (!socket.poll(Poco::Timespan(static_cast<Poco::Timespan::TimeDiff>(milliseconds)*1000),
				Poco::Net::Socket::SELECT_READ)) return false;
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
		const Poco::Timespan wait(static_cast<Poco::Timespan::TimeDiff>(200)*1000);
		const std::string chunk(1024, 'w');
		std::size_t written = 0;
		while (written < maxWritten && (socket.poll(Poco::Timespan(0), Poco::Net::Socket::SELECT_WRITE)
			|| socket.poll(wait, Poco::Net::Socket::SELECT_WRITE)))
		{
			written += static_cast<std::size_t>(socket.sendBytes(chunk.data(), static_cast<int>(chunk.size())));
		}
		return written;
	}


	// Both ends of a connection whose output is kept get buffers of this size.
	constexpr int SMALL_BUFFER = 8192;

	// A third of this is more than readSlowlyUntil() reads in a few seconds.
	constexpr int LARGE_BUFFER = 512*1024;

	// A socket that takes more than this without a reader is broken.
	constexpr std::size_t FILL_LIMIT = 64*1024*1024;


	[[nodiscard]] std::string receiveUpTo(StreamSocket& socket, std::size_t size)
		/// Receives until size bytes have arrived, the data ends or the
		/// receive timeout of the socket expires. Returns what arrived.
	{
		std::string data;
		char buffer[16384];
		try
		{
			while (data.size() < size)
			{
				const std::size_t wanted = std::min(sizeof(buffer), size - data.size());
				const int n = socket.receiveBytes(buffer, static_cast<int>(wanted));
				if (n <= 0) break;
				data.append(buffer, static_cast<std::size_t>(n));
			}
		}
		catch (const Poco::Exception&)
		{
			// what arrived before the timeout or the reset is returned
		}
		return data;
	}


	[[nodiscard]] std::chrono::milliseconds elapsedSince(std::chrono::steady_clock::time_point start)
	{
		return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);
	}


	void readSlowlyUntil(StreamSocket& socket, const std::function<bool()>& done, std::chrono::milliseconds timeout)
		/// Receives a little at a time until done() returns true or the given
		/// time is over. The peer of the socket gets some space within a second,
		/// but not enough for Linux to report it as writable.
	{
		static constexpr std::chrono::milliseconds PAUSE {20};
		const auto start = std::chrono::steady_clock::now();
		char buffer[1024];
		while (!done() && elapsedSince(start) < timeout)
		{
			if (socket.receiveBytes(buffer, sizeof(buffer)) <= 0) return;
			std::this_thread::sleep_for(PAUSE);
		}
	}


	class PeerReader
		/// Receives on a thread of its own, see receiveUpTo().
	{
	public:
		PeerReader() = delete;

		PeerReader(StreamSocket& socket, std::size_t size):
			_joinGuard(_thread)
		{
			_thread.startFunc([this, &socket, size] { _received = receiveUpTo(socket, size); });
		}

		[[nodiscard]] const std::string& received()
			/// Waits until the thread has ended. Returns what arrived.
		{
			_thread.join();
			return _received;
		}

	private:
		std::string _received;
		Poco::Thread _thread;
		JoinGuard _joinGuard;
	};


	[[nodiscard]] bool endOfData(StreamSocket& socket)
		/// Returns true if the peer has closed the connection gracefully.
	{
		try
		{
			char c = 0;
			return socket.receiveBytes(&c, 1) == 0;
		}
		catch (const Poco::Exception&)
		{
			return false;
		}
	}


	[[nodiscard]] std::string allBytes(std::size_t size)
		/// Returns size bytes that take every value, zero included.
	{
		std::string data(size, '\0');
		for (std::size_t i = 0; i < size; ++i) data[i] = static_cast<char>(i % 256);
		return data;
	}


	[[nodiscard]] std::unique_ptr<Poco::FileInputStream> openFile(const std::string& path)
	{
		return std::make_unique<Poco::FileInputStream>(path);
	}


	[[nodiscard]] std::string ioErrorMessage(const std::function<void()>& function)
		/// Returns the message of the IOException that function throws, or an
		/// empty string if it returns.
	{
		try
		{
			function();
		}
		catch (const Poco::IOException& exc)
		{
			return exc.message();
		}
		return std::string();
	}


	[[nodiscard]] StreamSocket connectSmall(const SocketAddress& address)
		/// Connects a peer with a small receive buffer.
	{
		StreamSocket peer(Poco::Net::IPAddress::IPv4);
		peer.setReceiveBufferSize(SMALL_BUFFER);
		peer.connect(address);
		peer.setReceiveTimeout(Poco::Timespan(10, 0));
		return peer;
	}


	class OutputKeeper
		/// Lets a connection keep output from its receive callback, and gives
		/// what the callback found to the test thread.
	{
	public:
		OutputKeeper() = default;

		void keep(const TcpReactorConnectionPtr& pConnection, const std::function<void()>& send)
			/// Discards what was received, fills the socket with fillFull() and
			/// calls send, which sends on the connection.
		{
			pConnection->buffer().clear();
			try
			{
				StreamSocket socket = pConnection->socket();
				_filled = fillFull(socket, FILL_LIMIT);
				send();
				_keptOutput = _filled <= FILL_LIMIT && pConnection->hasPendingOutput();
			}
			catch (const Poco::Exception&)
			{
				_keptOutput = false;
			}
			_kept.set();
		}

		[[nodiscard]] bool waitKept()
			/// Waits, at most 30 s, until keep() has ended. Returns true if it
			/// filled the socket, send did not throw and output is kept.
		{
			return _kept.tryWait(30000) && _keptOutput;
		}

		[[nodiscard]] std::size_t filled() const
			/// Returns the number of bytes that filled the socket.
		{
			return _filled;
		}

	private:
		Poco::Event _kept;
		std::atomic<std::size_t> _filled {0};
		std::atomic<bool> _keptOutput {false};
	};


	template <typename N>
	class ObserverProbe: public Poco::AbstractObserver
		/// Equals every observer that accepts N. With hidden symbols, an observer
		/// that the library has created equals none that is created here.
	{
	public:
		void notify(Poco::Notification*) const override
		{
		}

		[[nodiscard]] bool equals(const Poco::AbstractObserver& observer) const override
		{
			return observer.accepts(Poco::makeAuto<N>(nullptr));
		}

		[[nodiscard]] bool accepts(const Poco::Notification::Ptr&) const override
		{
			return false;
		}

		[[nodiscard]] Poco::AbstractObserver* clone() const override
		{
			return new ObserverProbe(*this);
		}

		void disable() override
		{
		}
	};


	template <typename N>
	[[nodiscard]] bool observes(Poco::Net::SocketReactor& reactor, const TcpReactorConnectionPtr& pConnection,
		void (TCPReactorServerConnection::*)(const Poco::AutoPtr<N>&))
		/// Returns true if an observer of the socket of the connection accepts N,
		/// the notification of the given handler.
	{
		return reactor.hasEventHandler(pConnection->socket(), ObserverProbe<N>());
	}


	class OutputConnection
		/// A non-blocking connection of a ManualReactor and its peer, which
		/// reads only when the test lets it. The test is the reactor thread.
	{
	public:
		OutputConnection() = delete;
		OutputConnection(const OutputConnection&) = delete;
		OutputConnection(OutputConnection&&) = delete;
		OutputConnection& operator = (const OutputConnection&) = delete;
		OutputConnection& operator = (OutputConnection&&) = delete;

		OutputConnection(Recorder& recorder, std::size_t maxPendingOutputSize, bool blocking = false):
			_server(SocketAddress("127.0.0.1", 0)),
			_peer(connectSmall(_server.address()))
		{
			_socket = _server.acceptConnection();
			_socket.setSendBufferSize(SMALL_BUFFER);
			_socket.setBlocking(blocking);
			_pConnection = std::make_shared<TCPReactorServerConnection>(_socket, _reactor);
			record(*_pConnection, recorder);
			_pConnection->setMaxPendingOutputSize(maxPendingOutputSize);
			_pConnection->initialize();
		}

		~OutputConnection()
		{
			try
			{
				if (_pConnection != nullptr) _pConnection->handleClose();
			}
			catch (...)
			{
				poco_unexpected();
			}
		}

		std::size_t fill()
			/// Fills the socket and the peer, see fillFull(). Returns the number
			/// of bytes written. Throws if the socket does not become full.
		{
			const std::size_t filled = fillFull(_socket, FILL_LIMIT);
			if (filled > FILL_LIMIT) throw Poco::IllegalStateException("the socket takes output without a reader");
			return filled;
		}

		[[nodiscard]] bool deliverReadable()
			/// Waits, at most 5 s, until the socket is readable and lets the
			/// connection read. Returns false if it did not become readable.
		{
			if (!_socket.poll(Poco::Timespan(5, 0), Poco::Net::Socket::SELECT_READ)) return false;
			_reactor.readable(_socket);
			return true;
		}

		[[nodiscard]] bool deliverWritableUntil(const std::function<bool()>& done, std::chrono::milliseconds timeout)
			/// Delivers a writable event each time the socket is writable, until
			/// done() returns true. Returns false if it does not within the
			/// given time.
		{
			const auto deadline = std::chrono::steady_clock::now() + timeout;
			while (!done())
			{
				if (std::chrono::steady_clock::now() >= deadline) return false;
				if (_socket.poll(Poco::Timespan(100*1000), Poco::Net::Socket::SELECT_WRITE)) _reactor.writable(_socket);
			}
			return true;
		}

		void deliverTimeout()
		{
			_reactor.onTimeout();
		}

		[[nodiscard]] std::string drain(std::size_t size)
			/// Delivers writable events until no output is kept, while the peer
			/// reads up to size bytes. Returns what the peer received, or an
			/// empty string if output is still kept after 10 s.
		{
			PeerReader reader(_peer, size);
			const bool drained = deliverWritableUntil([this] { return !_pConnection->hasPendingOutput(); }, std::chrono::seconds(10));
			return drained ? reader.received() : std::string();
		}

		[[nodiscard]] std::string waitForOutputSpace(std::size_t space, std::size_t size)
			/// Lets the connection wait for space bytes, while the peer reads up
			/// to size bytes. Returns what the peer received.
		{
			PeerReader reader(_peer, size);
			_pConnection->waitForOutputSpace(space);
			return reader.received();
		}

		[[nodiscard]] bool writableObserved()
		{
			return observes(_reactor, _pConnection, &TCPReactorServerConnection::onWritable);
		}

		[[nodiscard]] bool readableObserved()
		{
			return observes(_reactor, _pConnection, &TCPReactorServerConnection::onRead);
		}

		void release()
			/// Releases the connection and closes the socket.
		{
			_pConnection.reset();
			_socket.close();
		}

		[[nodiscard]] TCPReactorServerConnection& connection()
		{
			return *_pConnection;
		}

		[[nodiscard]] StreamSocket& socket()
		{
			return _socket;
		}

		[[nodiscard]] StreamSocket& peer()
		{
			return _peer;
		}

	private:
		ManualReactor _reactor;
		ServerSocket _server;
		StreamSocket _peer;
		StreamSocket _socket;
		TcpReactorConnectionPtr _pConnection;
	};


	class FileTakingSocketImpl: public HoldingSocketImpl
		/// A non-blocking socket that takes all it is offered of a file, and
		/// records each call.
	{
	public:
		using HoldingSocketImpl::HoldingSocketImpl;

		struct Call
		{
			std::streamoff offset;
			std::streamsize count;
		};

		std::streamsize sendFile(Poco::FileInputStream&, std::streamoff offset, std::streamsize count) override
		{
			_calls.push_back({offset, count});
			return count;
		}

		[[nodiscard]] const std::vector<Call>& calls() const
		{
			return _calls;
		}

	private:
		std::vector<Call> _calls;
	};


	class RefusingSocketImpl: public HoldingSocketImpl
		/// A non-blocking socket that takes no output.
	{
	public:
		using HoldingSocketImpl::HoldingSocketImpl;
		using HoldingSocketImpl::sendBytes;

		int sendBytes(const void*, int, int = 0) override
		{
			return -1;
		}
	};


	class FailingSocketImpl: public HoldingSocketImpl
		/// A non-blocking socket at the end of input. A send fails, or
		/// its send timeout cannot be read.
	{
	public:
		enum class Failure
		{
			SEND,
			SEND_TIMEOUT
		};

		using HoldingSocketImpl::sendBytes;

		explicit FailingSocketImpl(Failure failure):
			HoldingSocketImpl(std::string(), false, false, END_CLOSED),
			_failure(failure)
		{
		}

		int sendBytes(const void*, int, int = 0) override
		{
			if (_failure == Failure::SEND) error(POCO_ENOTCONN);
			return -1;
		}

		[[nodiscard]] Poco::Timespan getSendTimeout() override
		{
			if (_failure == Failure::SEND_TIMEOUT) error(POCO_ENOTCONN);
			return HoldingSocketImpl::getSendTimeout();
		}

	private:
		const Failure _failure;
	};


	class NotConnectedSocketImpl: public HoldingSocketImpl
		/// A socket whose peer has left: its addresses cannot be queried.
	{
	public:
		using HoldingSocketImpl::HoldingSocketImpl;

		[[nodiscard]] SocketAddress address() override
		{
			error(POCO_ENOTCONN);
			return SocketAddress();
		}

		[[nodiscard]] SocketAddress peerAddress() override
		{
			error(POCO_ENOTCONN);
			return SocketAddress();
		}
	};


	class ThrottledSocketImpl: public HoldingSocketImpl
		/// A non-blocking socket that takes output only as far as the test
		/// allows, and polls writable only then. Keeps the output it takes.
	{
	public:
		using HoldingSocketImpl::HoldingSocketImpl;
		using HoldingSocketImpl::sendBytes;

		void allow(int bytes)
			/// Adds to the output the socket takes.
		{
			_allowed += bytes;
		}

		int sendBytes(const void* buffer, int length, int = 0) override
		{
			if (_allowed == 0) return -1;
			const int n = std::min(length, _allowed);
			_allowed -= n;
			_taken.append(static_cast<const char*>(buffer), static_cast<std::size_t>(n));
			return n;
		}

		std::streamsize sendFile(Poco::FileInputStream&, std::streamoff, std::streamsize count) override
		{
			if (_allowed == 0) return -1;
			const int n = static_cast<int>(std::min<std::streamsize>(count, _allowed));
			_allowed -= n;
			return n;
		}

		[[nodiscard]] const std::string& taken() const
		{
			return _taken;
		}

		[[nodiscard]] bool poll(const Poco::Timespan&, int mode) override
		{
			return mode == Poco::Net::Socket::SELECT_WRITE && _allowed > 0;
		}

	private:
		int _allowed {0};
		std::string _taken;
	};


	class ContinuingConnection
		/// A connection of a ManualReactor. Each read finds one part of PART_SIZE
		/// bytes, the read after the last part finds the end of input. The first
		/// call of the receive callback drops its part and does what the test
		/// asks for; the later parts go to the recorder. The connection reads
		/// once per event.
	{
	public:
		enum class FirstCall
		{
			SEND_AND_SUSPEND, /// keep output, then suspend the connection
			SUSPEND,          /// suspend the connection
			HOLD              /// hold the buffer
		};

		static constexpr std::size_t PART_SIZE = 4096;

		ContinuingConnection() = delete;
		ContinuingConnection(const ContinuingConnection&) = delete;
		ContinuingConnection(ContinuingConnection&&) = delete;
		ContinuingConnection& operator = (const ContinuingConnection&) = delete;
		ContinuingConnection& operator = (ContinuingConnection&&) = delete;

		ContinuingConnection(Recorder& recorder, FirstCall firstCall, int parts, const Poco::Timespan& sendTimeout = Poco::Timespan()):
			_data(pattern(static_cast<std::size_t>(parts)*PART_SIZE)),
			_socket(new ThrottledSocketImpl(_data, false, false, HoldingSocketImpl::END_CLOSED))
		{
			_socket.setSendTimeout(sendTimeout);
			_pConnection = std::make_shared<TCPReactorServerConnection>(_socket, _reactor);
			record(*_pConnection, recorder);
			_pConnection->setRecvMessageCallback([this, &recorder, firstCall](const TcpReactorConnectionPtr& pConnection)
			{
				if (!_first)
				{
					recorder.received(pConnection);
					return;
				}
				_first = false;
				pConnection->buffer().clear();
				if (firstCall == FirstCall::HOLD)
				{
					pConnection->holdBuffer();
					return;
				}
				if (firstCall == FirstCall::SEND_AND_SUSPEND) pConnection->send(std::string(KEPT_SIZE, 'k'));
				pConnection->suspendUntilWritable();
			});
			_pConnection->setMaxReadsPerEvent(1);
			_pConnection->initialize();
		}

		~ContinuingConnection()
		{
			try
			{
				_pConnection->handleClose();
			}
			catch (...)
			{
				poco_unexpected();
			}
		}

		void deliverReadable(int events = 1)
		{
			for (int i = 0; i < events; ++i) _reactor.readable(_socket);
		}

		void deliverWritable()
		{
			_reactor.writable(_socket);
		}

		void deliverTimeout()
		{
			_reactor.onTimeout();
		}

		void allowKeptOutput()
			/// Lets the socket take the output of the first call, and no more.
		{
			socketImpl().allow(static_cast<int>(KEPT_SIZE));
		}

		[[nodiscard]] ThrottledSocketImpl& socketImpl()
		{
			return static_cast<ThrottledSocketImpl&>(*_socket.impl());
		}

		[[nodiscard]] std::string partsAfterFirst(int count) const
			/// Returns the given number of parts behind the one that the first
			/// call drops.
		{
			return _data.substr(PART_SIZE, static_cast<std::size_t>(count)*PART_SIZE);
		}

		[[nodiscard]] bool writableObserved()
		{
			return observes(_reactor, _pConnection, &TCPReactorServerConnection::onWritable);
		}

		[[nodiscard]] bool readableObserved()
		{
			return observes(_reactor, _pConnection, &TCPReactorServerConnection::onRead);
		}

		[[nodiscard]] TCPReactorServerConnection& connection()
		{
			return *_pConnection;
		}

	private:
		static constexpr std::size_t KEPT_SIZE = 100;

		const std::string _data;
		ManualReactor _reactor;
		StreamSocket _socket;
		TcpReactorConnectionPtr _pConnection;
		bool _first = true;
	};


	class TimeoutProbe
		/// Counts the timeout notifications of a reactor. Its listening
		/// socket, which nothing connects to, keeps the reactor polling.
	{
	public:
		TimeoutProbe():
			_socket(SocketAddress("127.0.0.1", 0))
		{
		}

		void observe(Poco::Net::SocketReactor& reactor)
		{
			reactor.addEventHandler(_socket, Poco::NObserver<TimeoutCounter, Poco::Net::ReadableNotification>(_counter, &TimeoutCounter::onReadable));
			reactor.addEventHandler(_socket, Poco::NObserver<TimeoutCounter, Poco::Net::TimeoutNotification>(_counter, &TimeoutCounter::onTimeout));
		}

		[[nodiscard]] int timeouts() const
		{
			return _counter.timeouts();
		}

	private:
		ServerSocket _socket;
		TimeoutCounter _counter;
	};


	[[nodiscard]] bool keepAllOutput(const TcpReactorConnectionPtr& pConnection)
		/// An accept callback: the connection keeps output without a limit,
		/// and its socket takes little.
	{
		pConnection->setMaxPendingOutputSize(0);
		StreamSocket socket = pConnection->socket();
		socket.setSendBufferSize(SMALL_BUFFER);
		return true;
	}


	class KeepingServer
		/// A server on the reactor of its acceptor, or on one worker reactor,
		/// whose connections have a send timeout of SEND_TIMEOUT. The connection
		/// that receives "start" fills its socket with fillFull() and keeps the
		/// given number of bytes. A connection that receives "h" holds the reactor
		/// thread for HOLD_TIME. What the other connections receive is counted.
	{
	public:
		static constexpr std::chrono::milliseconds HOLD_TIME {2000};
		static constexpr std::chrono::seconds SEND_TIMEOUT {1};

		KeepingServer() = delete;
		KeepingServer(const KeepingServer&) = delete;
		KeepingServer(KeepingServer&&) = delete;
		KeepingServer& operator = (const KeepingServer&) = delete;
		KeepingServer& operator = (KeepingServer&&) = delete;

		KeepingServer(std::size_t keptSize, bool workerReactors):
			_data(allBytes(keptSize)),
			_socket(SocketAddress("127.0.0.1", 0)),
			_server(_socket, makeParams(workerReactors))
		{
			_server.setAcceptCallback(keepAllOutput);
			_server.setRecvMessageCallback([this](const TcpReactorConnectionPtr& pConnection) { received(pConnection); });
			_server.setCloseCallback([this](const TcpReactorConnectionPtr& pConnection) { closed(pConnection); });
			_server.start();
		}

		~KeepingServer() = default;

		[[nodiscard]] SocketAddress address() const
		{
			return _socket.address();
		}

		[[nodiscard]] bool waitKept()
			/// Waits, at most 30 s, until the connection that received "start"
			/// has sent. Returns false if it did not, or if it keeps nothing.
		{
			return _keeper.waitKept();
		}

		[[nodiscard]] bool waitKeepingClosed(std::chrono::milliseconds timeout)
			/// Waits until the connection that keeps output has closed.
			/// Returns false if it does not within the given time.
		{
			return _closed.tryWait(static_cast<long>(timeout.count()));
		}

		[[nodiscard]] bool waitHolding(std::chrono::milliseconds timeout)
			/// Waits until the hold of the reactor thread has started. Returns
			/// false if it does not within the given time.
		{
			return _holding.tryWait(static_cast<long>(timeout.count()));
		}

		[[nodiscard]] bool waitHeld(std::chrono::milliseconds timeout)
			/// Waits until the hold of the reactor thread has ended. Returns
			/// false if it does not within the given time.
		{
			return _held.tryWait(static_cast<long>(timeout.count()));
		}

		[[nodiscard]] std::size_t filled() const
		{
			return _keeper.filled();
		}

		[[nodiscard]] const std::string& keptData() const
		{
			return _data;
		}

		[[nodiscard]] bool keepingClosed() const
		{
			return _keepingClosed;
		}

		[[nodiscard]] bool keptAfterHold() const
			/// Returns true if the connection that received "start" still kept
			/// output when the hold of the reactor thread ended.
		{
			return _keptAfterHold;
		}

		[[nodiscard]] std::size_t counted() const
			/// Returns the number of bytes that the other connections received.
		{
			return _counted;
		}

		[[nodiscard]] int othersClosed() const
		{
			return _othersClosed;
		}

	private:
		[[nodiscard]] static TCPServerParams::Ptr makeParams(bool workerReactors)
		{
			TCPServerParams::Ptr pParams = params(true);
			pParams->setSendTimeout(Poco::Timespan(SEND_TIMEOUT));
			if (workerReactors)
			{
				pParams->setUseSelfReactor(false);
				pParams->setMaxThreads(1);
			}
			return pParams;
		}

		void received(const TcpReactorConnectionPtr& pConnection)
		{
			std::string& buffer = pConnection->buffer();
			if (buffer == "start")
			{
				_pKeeping = pConnection;
				_keeper.keep(pConnection, [this, &pConnection] { pConnection->send(_data); });
			}
			else if (buffer == "h")
			{
				buffer.clear();
				_holding.set();
				std::this_thread::sleep_for(HOLD_TIME);
				const TcpReactorConnectionPtr pKeeping = _pKeeping.lock();
				_keptAfterHold = pKeeping != nullptr && pKeeping->hasPendingOutput();
				_held.set();
			}
			else
			{
				_counted += buffer.size();
				buffer.clear();
			}
		}

		void closed(const TcpReactorConnectionPtr& pConnection)
		{
			if (pConnection == _pKeeping.lock())
			{
				_keepingClosed = true;
				_closed.set();
			}
			else ++_othersClosed;
		}

		const std::string _data;
		OutputKeeper _keeper;
		Poco::Event _closed;
		Poco::Event _holding;
		Poco::Event _held;
		std::atomic<bool> _keepingClosed {false};
		std::atomic<bool> _keptAfterHold {false};
		std::atomic<std::size_t> _counted {0};
		std::atomic<int> _othersClosed {0};
		std::weak_ptr<TCPReactorServerConnection> _pKeeping;
			/// Used on the reactor thread only.
		ServerSocket _socket;
		TCPReactorServer _server;
	};
}


TCPReactorServerTest::TCPReactorServerTest(const std::string& name): CppUnit::TestCase(name)
{
}


TCPReactorServerTest::~TCPReactorServerTest() = default;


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
			assertTrue (data.starts_with(first));
			reactor.readable(socket);
			assertTrue (recorder.receives() == 2);
			assertTrue (recorder.data().size() > first.size());
			assertTrue (recorder.data().size() < data.size());
			assertTrue (data.starts_with(recorder.data()));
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


void TCPReactorServerTest::testCloseCallbackThrows()
{
	CountingErrorHandler handler;
	ErrorHandlerGuard guard(handler);
	ManualReactor reactor;
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket client(server.address());
	TcpReactorConnectionPtr pConnection = std::make_shared<TCPReactorServerConnection>(server.acceptConnection(), reactor);
	pConnection->setCloseCallback([](const TcpReactorConnectionPtr&)
	{
		throw Poco::ApplicationException("thrown by the close callback");
	});
	pConnection->initialize();
	assertTrue (reactor.has(pConnection->socket()));

	pConnection->handleClose();

	assertTrue (handler.reports() == 1);
	assertTrue (handler.pocoExceptions() == 1);
	assertTrue (!reactor.has(pConnection->socket()));
}


void TCPReactorServerTest::testCloseRemovesAllObservers()
{
	ManualReactor reactor;
	TimeoutCounter counter;
	const Poco::NObserver<TimeoutCounter, Poco::Net::ReadableNotification> before(counter, &TimeoutCounter::onReadable);
	const Poco::NObserver<TimeoutCounter, Poco::Net::TimeoutNotification> inCallback(counter, &TimeoutCounter::onTimeout);
	StreamSocket socket(new HoldingSocketImpl("unread", false));
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
	bool observedInCallback = true;
	pConnection->setCloseCallback([&](const TcpReactorConnectionPtr& pConn)
	{
		observedInCallback = observes(reactor, pConn, &TCPReactorServerConnection::onRead);
		reactor.addEventHandler(socket, inCallback);
	});
	pConnection->initialize();
	reactor.addEventHandler(socket, before);
	assertTrue (reactor.hasEventHandler(socket, before));

	pConnection->handleClose();
	assertTrue (!observedInCallback);
	assertTrue (!reactor.hasEventHandler(socket, before));
	assertTrue (!reactor.hasEventHandler(socket, inCallback));
	assertTrue (!reactor.has(socket));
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
				// as a callback that uses the socket directly can do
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


void TCPReactorServerTest::testCloseAfterResponseDropsReceivedParts()
{
	Recorder recorder;
	SuspendedConnection connection(recorder, 0);
	if (!connection.suspend()) fail("connection not suspended");
	int calls = 0;
	connection.connection().setRecvMessageCallback([&calls](const TcpReactorConnectionPtr& pConnection)
	{
		++calls;
		pConnection->closeAfterResponse();
	});

	// more than one read takes
	sendAll(connection.client(), pattern(32*1024));
	int reads = 0;
	while (reads < 1000 && connection.deliverReadable()) ++reads;
	assertTrue (reads > 1);
	assertEqual (0, calls);

	connection.deliverWritable();
	assertEqual (1, calls);
}


void TCPReactorServerTest::testClosedInAcceptCallback()
{
	Recorder recorder;
	ManualReactor reactor;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TcpReactorConnectionPtr pAccepted;
	Poco::Net::TCPReactorAcceptor acceptor(ss, reactor, params(true));
	acceptor.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	acceptor.setAcceptCallback([&pAccepted](const TcpReactorConnectionPtr& pConnection)
	{
		pAccepted = pConnection;
		pConnection->handleClose();
		return true;
	});
	const StreamSocket client(ss.address());
	reactor.readable(ss);

	assertTrue (pAccepted != nullptr);
	assertEqual (1, recorder.closedConnections());
	assertTrue (!observes(reactor, pAccepted, &TCPReactorServerConnection::onRead));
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


void TCPReactorServerTest::testResetDuringRegistration()
{
	// As with worker reactors, the connections are registered on other threads
	// than that of their reactor, and the peer has already gone. More threads than
	// processors make it likely that a registration is interrupted.
	static constexpr int MAX_CONNECTIONS = 40000;
	static constexpr std::chrono::seconds RUN_LIMIT{2};
	static constexpr std::chrono::seconds CLOSE_LIMIT{5};
	using Clock = std::chrono::steady_clock;

	// A reactor without sockets sleeps between its rounds.
	ServerSocket idleServer(SocketAddress("127.0.0.1", 0));
	StreamSocket idleClient(idleServer.address());
	Poco::Net::ScopedSocketReactor reactor({.pollTimeout = Poco::Timespan(0)});
	const auto pIdle = std::make_shared<TCPReactorServerConnection>(idleServer.acceptConnection(), *reactor);
	pIdle->initialize();

	std::atomic<int> connections {0};
	std::atomic<int> failedRegistrations {0};
	std::atomic<int> leftRegistered {0};
	std::atomic<int> otherErrors {0};
	const Clock::time_point end = Clock::now() + RUN_LIMIT;
	const unsigned count = 2*std::max(1U, std::thread::hardware_concurrency());
	std::vector<Poco::Thread> threads(count);
	std::deque<JoinGuard> joinGuards;
	for (Poco::Thread& thread: threads)
	{
		joinGuards.emplace_back(thread);
		thread.startFunc([&]
		{
			try
			{
				ServerSocket server(SocketAddress("127.0.0.1", 0));
				while (failedRegistrations == 0 && leftRegistered == 0 && connections++ < MAX_CONNECTIONS && Clock::now() < end)
				{
					StreamSocket client(server.address());
					auto pConnection = std::make_shared<TCPReactorServerConnection>(server.acceptConnection(), *reactor);
					client.setLinger(true, 0);
					client.close();
					try
					{
						pConnection->initialize();
					}
					catch (const Poco::Exception&)
					{
						++failedRegistrations;
					}
					const std::weak_ptr<TCPReactorServerConnection> pWatched = pConnection;
					pConnection.reset();
					const Clock::time_point closeEnd = Clock::now() + CLOSE_LIMIT;
					while (!pWatched.expired() && Clock::now() < closeEnd) std::this_thread::yield();
					if (!pWatched.expired()) ++leftRegistered;
				}
			}
			catch (const Poco::Exception&)
			{
				++otherErrors;
			}
		});
	}
	joinGuards.clear();

	assertTrue (otherErrors == 0);
	assertTrue (failedRegistrations == 0);
	assertTrue (leftRegistered == 0);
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


void TCPReactorServerTest::testSendKeepsOutput()
{
	const std::string data = allBytes(256*1024);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	const std::size_t filled = c.fill();

	c.connection().send(data);
	assertTrue (c.connection().hasPendingOutput());

	const std::string received = c.drain(filled + data.size());
	assertEqual (filled + data.size(), received.size());
	assertTrue (received.ends_with(data));
	assertTrue (!c.writableObserved());
}


void TCPReactorServerTest::testSendAboveLimitIsRefused()
{
	static constexpr std::size_t LIMIT = 64*1024;
	const std::string data(LIMIT + 1, 'd');
	Recorder recorder;
	OutputConnection c(recorder, LIMIT);
	c.socket().setSendTimeout(Poco::Timespan(1, 0));
	const std::size_t filled = c.fill();

	// The peer does not read: a wait would end with a TimeoutException.
	c.connection().send(data);
	assertTrue (c.connection().hasPendingOutput());

	assertTrue (throws<OutputLimitException>([&c] { c.connection().send("r"); }));
	assertTrue (c.connection().hasPendingOutput());

	const std::string received = c.drain(filled + data.size());
	assertEqual (filled + data.size(), received.size());
	assertTrue (received.ends_with(data));
	// Refused data that was sent or kept would arrive before this.
	c.connection().send("a");
	assertTrue (receiveUpTo(c.peer(), 1) == "a");
}


void TCPReactorServerTest::testWaitForOutputSpaceReturnsAtOnce()
{
	static constexpr std::size_t LIMIT = 64*1024;
	Recorder recorder;

	// No peer reads: a wait would end with a TimeoutException.
	OutputConnection nothingKept(recorder, LIMIT);
	nothingKept.socket().setSendTimeout(Poco::Timespan(1, 0));
	nothingKept.fill();
	nothingKept.connection().waitForOutputSpace(LIMIT + 1);

	OutputConnection unlimited(recorder, 0);
	unlimited.socket().setSendTimeout(Poco::Timespan(1, 0));
	unlimited.fill();
	unlimited.connection().send("k");
	unlimited.connection().waitForOutputSpace(LIMIT + 1);
	assertTrue (unlimited.connection().hasPendingOutput());

	// After the close, only a non-blocking socket refuses the call.
	OutputConnection blocking(recorder, LIMIT, true);
	blocking.connection().handleClose();
	blocking.connection().waitForOutputSpace(LIMIT + 1);
}


void TCPReactorServerTest::testWaitForOutputSpaceTimesOut()
{
	static constexpr std::size_t LIMIT = 64*1024;
	Recorder recorder;
	OutputConnection c(recorder, LIMIT);
	c.socket().setSendTimeout(Poco::Timespan(1, 0));
	c.fill();
	c.connection().send(std::string(LIMIT, 'k'));

	const auto start = std::chrono::steady_clock::now();
	const bool timedOut = throws<Poco::TimeoutException>([&c] { c.connection().waitForOutputSpace(1); });
	const std::chrono::milliseconds waited = elapsedSince(start);
	assertTrue (timedOut);
	assertTrue (waited >= std::chrono::milliseconds(950));
	const std::string message = ioErrorMessage([&c] { c.connection().send("x"); });
	assertTrue (message.find("earlier send") != std::string::npos);
}


void TCPReactorServerTest::testWaitForOutputSpaceWhilePeerReadsSlowly()
{
	static constexpr std::size_t LIMIT = 64*1024;
	static constexpr std::chrono::milliseconds READ_TIME {2000};
	Recorder recorder;
	OutputConnection c(recorder, LIMIT);
	c.socket().setSendBufferSize(LARGE_BUFFER);
	c.socket().setSendTimeout(Poco::Timespan(1, 0));
	c.fill();
	c.connection().send(std::string(LIMIT, 'k'));

	std::atomic<bool> spaceFound {false};
	Poco::Thread reader;
	JoinGuard joinGuard(reader);
	reader.startFunc([&c, &spaceFound]
	{
		readSlowlyUntil(c.peer(), [&spaceFound] { return spaceFound.load(); }, READ_TIME);
		// The rest at once: the wait ends.
		if (!spaceFound) static_cast<void>(receiveUpTo(c.peer(), FILL_LIMIT));
	});
	const bool timedOut = throws<Poco::TimeoutException>([&c] { c.connection().waitForOutputSpace(1); });
	spaceFound = true;
	c.socket().shutdownSend();
	reader.join();

	assertTrue (!timedOut);
}


void TCPReactorServerTest::testWaitForOutputSpaceWhilePeerReads()
{
	static constexpr std::size_t LIMIT = 64*1024;
	const std::string first = allBytes(LIMIT);
	const std::string second = pattern(LIMIT);
	Recorder recorder;
	OutputConnection c(recorder, LIMIT);
	const std::size_t filled = c.fill();
	c.connection().send(first);
	assertTrue (throws<Poco::IOException>([&c, &second] { c.connection().send(second); }));

	// Without a send timeout the wait has no limit.
	const std::string received = c.waitForOutputSpace(LIMIT, filled + first.size());
	c.connection().send(second);
	assertEqual (filled + first.size(), received.size());
	assertTrue (received.ends_with(first));
	assertTrue (c.drain(second.size()) == second);
}


void TCPReactorServerTest::testWaitForOutputSpaceBehindFile()
{
	static constexpr std::size_t LIMIT = 64*1024;
	const std::string content = pattern(1024*1024);
	const std::string behind(LIMIT, 'b');
	Poco::TemporaryFile file;
	writeFile(file.path(), content);
	Recorder recorder;
	OutputConnection c(recorder, LIMIT);
	c.socket().setSendTimeout(Poco::Timespan(10, 0));
	const std::size_t filled = c.fill();
	const std::streamsize sent = c.connection().sendFile(openFile(file.path()), file.path(), static_cast<std::streamsize>(content.size()));
	assertEqual (content.size(), sent);
	c.connection().send(behind);
	assertTrue (throws<Poco::IOException>([&c] { c.connection().send("x"); }));

	std::string received = c.waitForOutputSpace(1, filled + content.size());
	c.connection().send("x");
	received += c.drain(behind.size() + 1);
	const std::string expected = content + behind + "x";
	assertEqual (filled + expected.size(), received.size());
	assertTrue (received.ends_with(expected));
}


void TCPReactorServerTest::testWaitForOutputSpaceRefused()
{
	static constexpr std::size_t LIMIT = 64*1024;
	Recorder recorder;
	OutputConnection failed(recorder, LIMIT);
	failed.socket().setSendTimeout(Poco::Timespan(0, 200000));
	failed.fill();
	failed.connection().send("k");
	// More than the limit never fits: waits until nothing is kept.
	assertTrue (throws<Poco::TimeoutException>([&failed] { failed.connection().waitForOutputSpace(std::numeric_limits<std::size_t>::max()); }));
	const std::string message = ioErrorMessage([&failed] { failed.connection().waitForOutputSpace(1); });
	assertTrue (message.find("earlier send") != std::string::npos);

	OutputConnection closed(recorder, LIMIT);
	closed.connection().handleClose();
	assertTrue (throws<Poco::IOException>([&closed] { closed.connection().waitForOutputSpace(1); }));
}


void TCPReactorServerTest::testSendAfterFailedSend()
{
	Recorder recorder;
	OutputConnection c(recorder, 0, true);
	c.socket().setSendTimeout(Poco::Timespan(10, 0));
	c.peer().setLinger(true, 0);
	c.peer().close();
	assertTrue (c.socket().poll(Poco::Timespan(5, 0), Poco::Net::Socket::SELECT_READ));
	const bool failed = throws<Poco::Exception>([&c] { c.connection().send("x"); });
	const auto start = std::chrono::steady_clock::now();
	const std::string message = ioErrorMessage([&c] { c.connection().send("y"); });
	assertTrue (failed);
	assertTrue (elapsedSince(start) < std::chrono::seconds(5));
	// refused without a send, which would report the reset again
	assertTrue (message.find("earlier send") != std::string::npos);
}


void TCPReactorServerTest::testSendAfterClose()
{
	Poco::TemporaryFile file;
	writeFile(file.path(), "file");
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.connection().handleClose();

	assertTrue (throws<Poco::IOException>([&c] { c.connection().send("x"); }));
	assertTrue (throws<Poco::IOException>([&c, &file] { return c.connection().sendFile(openFile(file.path()), file.path(), 4); }));
	assertTrue (!c.writableObserved());

	// The close is reported, not the call while the buffer is held.
	OutputConnection held(recorder, 0);
	held.connection().holdBuffer();
	held.connection().handleClose();
	assertTrue (throws<Poco::IOException>([&held] { held.connection().send("x"); }));
}


void TCPReactorServerTest::testBlockingSendAfterClose()
{
	// An upgraded connection and a handler thread send after the close.
	Recorder recorder;
	OutputConnection c(recorder, 0, true);
	c.connection().handleClose();

	c.connection().send("x");
	assertTrue (receiveUpTo(c.peer(), 1) == "x");
}


void TCPReactorServerTest::testSendFileKeepsRegion()
{
	const std::string first = allBytes(64*1024);
	const std::string content = pattern(1024*1024);
	const std::string last(64*1024, 'z');
	Poco::TemporaryFile file;
	writeFile(file.path(), content);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	const std::size_t filled = c.fill();

	c.connection().send(first);
	const std::streamsize sent = c.connection().sendFile(openFile(file.path()), file.path(), static_cast<std::streamsize>(content.size()));
	c.connection().send(last);
	assertEqual (content.size(), sent);
	assertTrue (c.connection().hasPendingOutput());

	const std::string expected = first + content + last;
	const std::string received = c.drain(filled + expected.size());
	assertEqual (filled + expected.size(), received.size());
	assertTrue (received.ends_with(expected));
}


void TCPReactorServerTest::testFileIsSentInParts()
{
	static constexpr std::streamsize FILE_SIZE = 9*1024*1024;
	Poco::TemporaryFile file;
	writeFile(file.path(), pattern(FILE_SIZE));
	ManualReactor reactor;
	StreamSocket socket(new FileTakingSocketImpl(std::string(), false));
	const auto& calls = static_cast<const FileTakingSocketImpl&>(*socket.impl()).calls();
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
	pConnection->initialize();

	const std::streamsize sent = pConnection->sendFile(openFile(file.path()), file.path(), FILE_SIZE);
	assertEqual (FILE_SIZE, sent);
	assertEqual (1, calls.size());
	assertTrue (pConnection->hasPendingOutput());

	std::size_t events = 0;
	while (pConnection->hasPendingOutput())
	{
		reactor.writable(socket);
		++events;
		assertEqual (events + 1, calls.size());
	}

	std::streamoff offset = 0;
	for (const auto& call: calls)
	{
		assertEqual (offset, call.offset);
		// no event sends more than the first call
		assertTrue (call.count <= calls.front().count);
		offset += call.count;
	}
	assertEqual (FILE_SIZE, offset);
	assertTrue (events > 1);
	assertTrue (!observes(reactor, pConnection, &TCPReactorServerConnection::onWritable));

	pConnection->handleClose();
}


void TCPReactorServerTest::testDrainErrorClosesOnce()
{
	static constexpr std::size_t FILE_SIZE = 1024*1024;
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Poco::TemporaryFile file;
	writeFile(file.path(), pattern(FILE_SIZE));
	Recorder recorder;
	OutputKeeper keeper;
	Poco::Event closed;
	std::atomic<int> timeouts {0};
	std::atomic<int> timeoutsAtClose {0};
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(true));
	server.setAcceptCallback(keepAllOutput);
	server.setRecvMessageCallback([&file, &keeper](const TcpReactorConnectionPtr& pConnection)
	{
		keeper.keep(pConnection, [&file, &pConnection]
		{
			const std::streamsize sent = pConnection->sendFile(openFile(file.path()), file.path(), static_cast<std::streamsize>(FILE_SIZE));
			if (sent != static_cast<std::streamsize>(FILE_SIZE)) throw Poco::IllegalStateException("a part of the file is not kept");
			file.setSize(1000);
		});
	});
	server.setCloseCallback([&recorder, &closed, &timeouts, &timeoutsAtClose](const TcpReactorConnectionPtr& pConnection)
	{
		timeoutsAtClose = timeouts.load();
		recorder.closed(pConnection);
		closed.set();
	});
	server.setTimeoutCallback([&timeouts] { ++timeouts; });
	server.start();

	StreamSocket client = connectSmall(ss.address());
	sendAll(client, "start");
	const bool kept = keeper.waitKept();
	// until the end of the data
	const std::string received = receiveUpTo(client, 2*FILL_LIMIT);
	const bool closedInTime = closed.tryWait(10000);
	const bool idle = CppUnit::waitForCondition([&timeouts, &timeoutsAtClose] { return timeouts > timeoutsAtClose; }, 10000);
	server.stop();

	assertTrue (kept);
	assertTrue (received.size() < keeper.filled() + FILE_SIZE);
	assertTrue (closedInTime);
	assertEqual (1, recorder.closedConnections());
	assertTrue (recorder.everyCloseOnce());
	assertTrue (idle);
	assertEqual (1, pChannel->count(Poco::Message::PRIO_ERROR, ""));
	assertEqual (1, pChannel->count(Poco::Message::PRIO_ERROR, file.path()));
}


void TCPReactorServerTest::testResetWithKeptOutput()
{
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.fill();
	c.connection().send(std::string(64*1024, 'k'));
	assertTrue (c.connection().hasPendingOutput());

	c.peer().setLinger(true, 0);
	c.peer().close();
	assertTrue (c.deliverReadable());
	assertTrue (recorder.closedConnections() == 1);
	assertTrue (recorder.everyCloseOnce());
	assertTrue (!c.writableObserved());
	assertTrue (!c.readableObserved());
}


void TCPReactorServerTest::testHandleCloseDiscardsOutput()
{
	Recorder recorder;
	OutputConnection c(recorder, 0);
	const std::size_t filled = c.fill();
	c.connection().send(std::string(64*1024, 'k'));
	assertTrue (c.connection().hasPendingOutput());

	c.connection().handleClose();
	assertTrue (!c.writableObserved());
	assertTrue (!c.readableObserved());
	c.release();

	c.peer().setReceiveTimeout(Poco::Timespan(1, 0));
	assertEqual (filled, receiveUpTo(c.peer(), filled).size());
	assertTrue (endOfData(c.peer()));
}


void TCPReactorServerTest::detachSendsKeptOutput(std::size_t dataSize, std::size_t fileSize)
{
	const std::string data = allBytes(dataSize);
	const std::string content = pattern(fileSize);
	const std::string last = "after";
	Poco::TemporaryFile file;
	writeFile(file.path(), content);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.socket().setSendTimeout(Poco::Timespan(10, 0));
	const std::size_t filled = c.fill();
	if (!data.empty()) c.connection().send(data);
	const std::streamsize sent = c.connection().sendFile(openFile(file.path()), file.path(), static_cast<std::streamsize>(content.size()));
	assertEqual (content.size(), sent);
	assertTrue (c.connection().hasPendingOutput());

	const std::string expected = data + content + last;
	PeerReader reader(c.peer(), filled + expected.size());
	c.connection().detach();
	c.socket().sendBytes(last.data(), static_cast<int>(last.size()));
	const std::string received = reader.received();

	assertTrue (c.socket().getBlocking());
	assertTrue (!c.connection().hasPendingOutput());
	assertTrue (!c.writableObserved());
	assertTrue (!c.readableObserved());
	assertEqual (1, recorder.closedConnections());
	assertTrue (recorder.everyCloseOnce());
	assertEqual (filled + expected.size(), received.size());
	assertTrue (received.ends_with(expected));
}


void TCPReactorServerTest::testDetachSendsKeptOutput()
{
	detachSendsKeptOutput(256*1024, 100000);
}


void TCPReactorServerTest::testDetachSendsLargeFile()
{
	detachSendsKeptOutput(256*1024, 5*1024*1024);
}


void TCPReactorServerTest::testDetachSendsFileKeptFirst()
{
	// The full socket takes nothing of the block that is read from the file.
	detachSendsKeptOutput(0, 5*1024*1024);
}


void TCPReactorServerTest::testDetachTimesOut()
{
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.socket().setSendTimeout(Poco::Timespan(1, 0));
	c.fill();
	c.connection().send(allBytes(256*1024));
	assertTrue (c.connection().hasPendingOutput());

	assertTrue (throws<Poco::TimeoutException>([&c] { c.connection().detach(); }));
	assertTrue (!c.connection().hasPendingOutput());
	assertTrue (!c.readableObserved());
	assertTrue (recorder.closedConnections() == 1);
	assertTrue (recorder.everyCloseOnce());
}


void TCPReactorServerTest::testDetachTimesOutWithFile()
{
	const std::string content = pattern(5*1024*1024);
	Poco::TemporaryFile file;
	writeFile(file.path(), content);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.socket().setSendTimeout(Poco::Timespan(1, 0));
	const std::streamsize sent = c.connection().sendFile(openFile(file.path()), file.path(), static_cast<std::streamsize>(content.size()));
	assertEqual (content.size(), sent);
	assertTrue (c.connection().hasPendingOutput());

	assertTrue (throws<Poco::TimeoutException>([&c] { c.connection().detach(); }));
	assertTrue (!c.connection().hasPendingOutput());
	assertEqual (1, recorder.closedConnections());
}


void TCPReactorServerTest::testDetachAfterFailedSend()
{
	static constexpr std::size_t LIMIT = 64*1024;
	Recorder recorder;
	OutputConnection c(recorder, LIMIT);
	c.socket().setSendTimeout(Poco::Timespan(0, 200000));
	c.fill();
	c.connection().send(std::string(LIMIT, 'd'));
	assertTrue (throws<Poco::TimeoutException>([&c] { c.connection().waitForOutputSpace(1); }));
	assertTrue (c.connection().hasPendingOutput());

	// A further send of the kept output would wait for this timeout.
	c.socket().setSendTimeout(Poco::Timespan(10, 0));
	const auto start = std::chrono::steady_clock::now();
	const std::string message = ioErrorMessage([&c] { c.connection().detach(); });
	assertTrue (elapsedSince(start) < std::chrono::seconds(5));
	assertTrue (message.find("earlier send") != std::string::npos);
	assertTrue (!c.connection().hasPendingOutput());
	assertTrue (!c.readableObserved());
	assertTrue (recorder.closedConnections() == 1);
	assertTrue (recorder.everyCloseOnce());
}


void TCPReactorServerTest::testMaxReadsPerEvent()
{
	const std::string data = pattern(32*1024);
	Recorder recorder;
	ManualReactor reactor;
	StreamSocket socket(new HoldingSocketImpl(data, false));
	auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
	record(*pConnection, recorder);
	pConnection->setMaxPendingOutputSize(0);
	pConnection->setMaxReadsPerEvent(1);
	pConnection->initialize();

	reactor.readable(socket);
	assertTrue (recorder.receives() == 1);
	const std::string first = recorder.data();
	assertTrue (!first.empty());
	assertTrue (first.size() < data.size());
	assertTrue (data.starts_with(first));

	pConnection->handleClose();
}


void TCPReactorServerTest::testContinuesInParts()
{
	static constexpr int PARTS = 6;
	Recorder recorder;
	ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SEND_AND_SUSPEND, PARTS);
	c.deliverReadable(PARTS);
	assertTrue (c.connection().hasPendingOutput());
	assertEqual (0, recorder.receives());

	c.allowKeptOutput();
	for (int passedOn = 1; passedOn < PARTS; ++passedOn)
	{
		assertTrue (c.writableObserved());
		c.deliverWritable();
		assertEqual (passedOn, recorder.receives());
		assertTrue (recorder.data() == c.partsAfterFirst(passedOn));
	}
	assertTrue (!c.writableObserved());
	assertTrue (c.readableObserved());
	assertEqual (0, recorder.closedConnections());
}


void TCPReactorServerTest::testEndOfInputWhileContinuing()
{
	static constexpr int PARTS = 6;
	Recorder recorder;
	ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SEND_AND_SUSPEND, PARTS);
	c.deliverReadable(PARTS);
	c.allowKeptOutput();
	c.deliverWritable();
	assertTrue (!c.connection().hasPendingOutput());

	c.deliverReadable();
	assertTrue (!c.readableObserved());
	for (int passedOn = 2; passedOn < PARTS; ++passedOn)
	{
		assertEqual (0, recorder.closedConnections());
		c.deliverWritable();
		assertEqual (passedOn, recorder.receives());
	}
	assertTrue (recorder.data() == c.partsAfterFirst(PARTS - 1));
	assertEqual (1, recorder.closedConnections());
	assertTrue (recorder.everyCloseOnce());
	assertTrue (!c.writableObserved());
}


void TCPReactorServerTest::testStalledWhileContinuing()
{
	static constexpr int PARTS = 6;
	static constexpr std::chrono::milliseconds STALL_AFTER {1200};
	const Poco::Timespan sendTimeout(1, 0);
	// The end of input does not close a connection that was suspended without
	// kept output either.
	for (const bool endOfInput: {false, true})
	{
		Recorder recorder;
		ContinuingConnection c(recorder,
			endOfInput ? ContinuingConnection::FirstCall::SUSPEND : ContinuingConnection::FirstCall::SEND_AND_SUSPEND, PARTS, sendTimeout);
		c.deliverReadable(PARTS);
		if (!endOfInput) c.allowKeptOutput();
		c.deliverWritable();
		const auto continued = std::chrono::steady_clock::now();
		assertEqual (1, recorder.receives());
		assertTrue (!c.connection().hasPendingOutput());
		if (endOfInput) c.deliverReadable();
		assertEqual (0, recorder.closedConnections());

		std::this_thread::sleep_until(continued + STALL_AFTER);
		c.deliverTimeout();
		assertEqual (1, recorder.closedConnections());
		assertEqual (1, recorder.receives());
		assertTrue (!c.writableObserved());
	}
}


void TCPReactorServerTest::testStalledWhileContinuingWithConnectionWatch()
{
	static constexpr int PARTS = 3;
	static constexpr int PART_SIZE = 4096;
	static constexpr std::chrono::seconds SEND_TIMEOUT {1};
	static constexpr std::chrono::milliseconds FIRST_CHECK_AFTER {200};
	static constexpr std::chrono::milliseconds STALL_AFTER {1200};
	Recorder recorder;
	ManualReactor reactor;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPServerParams::Ptr pParams = params(true);
	pParams->setSendTimeout(SEND_TIMEOUT);
	TcpReactorConnectionPtr pConnection;
	Poco::Net::TCPReactorAcceptor acceptor(ss, reactor, pParams);
	acceptor.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConn) { recorder.closed(pConn); });
	acceptor.setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConn)
	{
		recorder.received(pConn);
		if (recorder.receives() == 1) pConn->suspendUntilWritable();
	});
	acceptor.setAcceptCallback([&pConnection](const TcpReactorConnectionPtr& pConn)
	{
		pConnection = pConn;
		pConn->setMaxReadsPerEvent(1);
		return keepAllOutput(pConn);
	});
	StreamSocket peer = connectSmall(ss.address());
	reactor.readable(ss);
	assertTrue (pConnection != nullptr);
	StreamSocket socket = pConnection->socket();
	sendAll(peer, pattern(PARTS*PART_SIZE));
	assertTrue (CppUnit::waitForCondition([&socket] { return socket.available() == PARTS*PART_SIZE; }, 10000));
	for (int i = 0; i < PARTS; ++i) reactor.readable(socket);
	assertEqual (1, recorder.receives());

	assertTrue (fillFull(socket, FILL_LIMIT) <= FILL_LIMIT);
	reactor.writable(socket);
	const auto continued = std::chrono::steady_clock::now();
	assertEqual (2, recorder.receives());

	// A check before the send timeout keeps the entry of the connection.
	std::this_thread::sleep_until(continued + FIRST_CHECK_AFTER);
	reactor.onTimeout();
	const bool inTime = std::chrono::steady_clock::now() - continued < SEND_TIMEOUT;
	assertTrue (recorder.closedConnections() == 0 || !inTime);

	std::this_thread::sleep_until(continued + STALL_AFTER);
	reactor.onTimeout();
	assertEqual (1, recorder.closedConnections());
	assertEqual (2, recorder.receives());
}


void TCPReactorServerTest::testQueueEmptiedBySend()
{
	// The size of a block of kept output: the second send tries the kept output first.
	static constexpr int SIZE = 64*1024;
	static constexpr std::chrono::milliseconds STALL_AFTER {1200};
	const std::string data(SIZE, 'd');
	for (const bool endOfInput: {false, true})
	{
		Recorder recorder;
		ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SUSPEND, 0, Poco::Timespan(1, 0));
		c.connection().send(data);
		assertTrue (c.connection().hasPendingOutput());
		c.socketImpl().allow(2*SIZE);
		c.connection().send(data);
		const auto sent = std::chrono::steady_clock::now();
		assertTrue (!c.connection().hasPendingOutput());

		if (endOfInput)
		{
			c.deliverReadable();
			assertEqual (1, recorder.closedConnections());
		}
		else
		{
			std::this_thread::sleep_until(sent + STALL_AFTER);
			c.deliverTimeout();
			assertEqual (0, recorder.closedConnections());
		}
	}
}


void TCPReactorServerTest::testReadsWhileContinuing()
{
	static constexpr int PARTS = 6;
	static constexpr int PENDING_PARTS = 3;
	Recorder recorder;
	ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SEND_AND_SUSPEND, PARTS);
	c.connection().setMaxPendingRequestSize(PENDING_PARTS*ContinuingConnection::PART_SIZE);
	c.deliverReadable(PENDING_PARTS);
	c.allowKeptOutput();

	int passedOn = 0;
	for (int read = PENDING_PARTS; read < PARTS; ++read)
	{
		c.deliverWritable();
		assertEqual (++passedOn, recorder.receives());
		c.deliverReadable();
		assertEqual (passedOn, recorder.receives());
	}
	while (passedOn < PARTS - 1)
	{
		c.deliverWritable();
		assertEqual (++passedOn, recorder.receives());
	}
	assertTrue (recorder.data() == c.partsAfterFirst(PARTS - 1));
	assertTrue (!c.writableObserved());
	assertEqual (0, recorder.closedConnections());
}


void TCPReactorServerTest::testEndOfInputWhileHeld()
{
	static constexpr int PARTS = 2;
	Recorder recorder;
	ContinuingConnection c(recorder, ContinuingConnection::FirstCall::HOLD, PARTS);
	c.deliverReadable(PARTS);
	assertEqual (0, recorder.closedConnections());

	c.deliverReadable();
	assertEqual (1, recorder.closedConnections());
	assertTrue (recorder.everyCloseOnce());
	assertEqual (0, recorder.receives());
	assertTrue (!c.readableObserved());
}


void TCPReactorServerTest::testOutputSentCallback()
{
	static constexpr int SIZE = 100;
	const std::string data(SIZE, 'd');
	Recorder recorder;
	ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SUSPEND, 0);
	int calls = 0;
	c.connection().setOutputSentCallback([&calls](const TcpReactorConnectionPtr&) { ++calls; });

	c.connection().send(data);
	c.connection().send(data);
	c.socketImpl().allow(SIZE + 1);
	c.deliverWritable();
	assertTrue (c.connection().hasPendingOutput());
	assertEqual (0, calls);
	c.socketImpl().allow(SIZE - 1);
	c.deliverWritable();
	assertTrue (!c.connection().hasPendingOutput());
	assertEqual (1, calls);
	assertTrue (!c.writableObserved());
	c.connection().send(std::string_view());
	assertTrue (!c.writableObserved());

	c.socketImpl().allow(SIZE);
	c.connection().send(data);
	assertTrue (!c.connection().hasPendingOutput());
	assertEqual (1, calls);
	c.deliverWritable();
	assertEqual (2, calls);
	assertTrue (!c.writableObserved());

	Poco::TemporaryFile file;
	writeFile(file.path(), data);
	ManualReactor reactor;
	StreamSocket socket(new FileTakingSocketImpl(std::string(), false));
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
	pConnection->setOutputSentCallback([&calls](const TcpReactorConnectionPtr&) { ++calls; });
	pConnection->initialize();
	assertEqual (SIZE, pConnection->sendFile(openFile(file.path()), file.path(), SIZE));
	reactor.writable(socket);
	assertEqual (3, calls);
	pConnection->handleClose();
}


void TCPReactorServerTest::testOutputSentCallbackSendsStream()
{
	static constexpr int PART_SIZE = 1000;
	static constexpr int PARTS = 20;
	const std::string data = allBytes(PARTS*PART_SIZE);
	Recorder recorder;
	ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SUSPEND, 0);
	std::size_t offset = 0;
	int partsKept = 0;
	int partsTaken = 0;
	c.connection().setOutputSentCallback([&](const TcpReactorConnectionPtr& pConnection)
	{
		if (offset == data.size()) return;
		pConnection->send(std::string_view(data).substr(offset, PART_SIZE));
		offset += PART_SIZE;
		if (pConnection->hasPendingOutput()) ++partsKept;
		else ++partsTaken;
	});
	c.connection().send(std::string_view(data).substr(0, PART_SIZE));
	offset = PART_SIZE;

	// The socket takes less than a part in two events, then more than one in two.
	for (int event = 0; event < 4*PARTS && c.writableObserved(); ++event)
	{
		c.socketImpl().allow(event % 4 < 2 ? PART_SIZE/2 : PART_SIZE*3/2);
		c.deliverWritable();
	}
	assertTrue (c.socketImpl().taken() == data);
	assertTrue (partsKept > 0);
	assertTrue (partsTaken > 0);
	assertTrue (!c.writableObserved());
	assertEqual (0, recorder.closedConnections());
}


void TCPReactorServerTest::testOutputSentCallbackNotAfterResponse()
{
	// The size of a block of kept output: the second send tries the kept output first.
	static constexpr int SIZE = 64*1024;
	const std::string data(SIZE, 'd');
	for (const bool kept: {true, false})
	{
		Recorder recorder;
		ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SUSPEND, 0);
		int calls = 0;
		c.connection().setOutputSentCallback([&calls](const TcpReactorConnectionPtr&) { ++calls; });
		c.connection().send(data);
		assertTrue (c.connection().hasPendingOutput());
		if (!kept) c.socketImpl().allow(2*SIZE);
		c.connection().send(data);
		assertEqual (kept, c.connection().hasPendingOutput());

		c.connection().closeAfterResponse();
		if (kept) c.socketImpl().allow(2*SIZE);
		c.deliverWritable();
		assertEqual (0, calls);
		assertEqual (2*SIZE, c.socketImpl().taken().size());
		assertTrue (!c.writableObserved());
	}
}


void TCPReactorServerTest::testOutputSentCallbackBeforeSuspendedInput()
{
	static constexpr int PARTS = 3;
	static constexpr int SENDS = 2;
	static constexpr int ALLOWED = 1024;
	Recorder recorder;
	ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SEND_AND_SUSPEND, PARTS);
	int calls = 0;
	c.connection().setOutputSentCallback([&calls](const TcpReactorConnectionPtr& pConnection)
	{
		if (++calls <= SENDS) pConnection->send("next");
	});
	c.deliverReadable(PARTS);
	c.socketImpl().allow(ALLOWED);

	for (int sends = 1; sends <= SENDS; ++sends)
	{
		c.deliverWritable();
		assertEqual (sends, calls);
		assertTrue (!c.connection().hasPendingOutput());
		assertEqual (0, recorder.receives());
	}
	for (int passedOn = 1; passedOn < PARTS; ++passedOn)
	{
		c.deliverWritable();
		assertEqual (SENDS + 1, calls);
		assertEqual (passedOn, recorder.receives());
	}
	assertTrue (recorder.data() == c.partsAfterFirst(PARTS - 1));
	assertTrue (!c.writableObserved());
	assertEqual (0, recorder.closedConnections());
}


void TCPReactorServerTest::testOutputSentCallbackAtEndOfInput()
{
	static constexpr std::size_t PART_SIZE = 1000;
	static constexpr std::size_t PARTS = 3;
	static constexpr int MAX_EVENTS = 20;
	const std::string data = pattern(PARTS*PART_SIZE);

	struct Case
	{
		int requests;
		int suspends; /// the first requests, which suspend the connection
	};
	// A second request is handled after the end of input.
	static constexpr Case CASES[] = {{1, 0}, {1, 1}, {2, 1}, {2, 2}};
	for (const Case& testCase: CASES)
	{
		Recorder recorder;
		ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SUSPEND, testCase.requests);
		int requests = 0;
		std::size_t offset = 0;
		const auto sendPart = [&data, &offset](const TcpReactorConnectionPtr& pConnection)
		{
			if (offset == data.size()) return;
			pConnection->send(std::string_view(data).substr(offset, PART_SIZE));
			offset += PART_SIZE;
		};
		c.connection().setOutputSentCallback(sendPart);
		c.connection().setRecvMessageCallback([&requests, &offset, &sendPart, &testCase](const TcpReactorConnectionPtr& pConnection)
		{
			pConnection->buffer().clear();
			offset = 0;
			sendPart(pConnection);
			if (++requests <= testCase.suspends) pConnection->suspendUntilWritable();
		});
		c.socketImpl().allow(static_cast<int>(2*data.size()));

		c.deliverReadable(testCase.requests + 1);
		assertTrue (!c.connection().hasPendingOutput());
		assertTrue (!c.readableObserved());
		assertEqual (0, recorder.closedConnections());
		for (int event = 0; event < MAX_EVENTS && c.writableObserved(); ++event) c.deliverWritable();

		assertEqual (testCase.requests, requests);
		assertTrue (c.socketImpl().taken() == (testCase.requests == 1 ? data : data + data));
		assertEqual (1, recorder.closedConnections());
		assertTrue (recorder.everyCloseOnce());
	}
}


void TCPReactorServerTest::testOutputSentCallbackCloses()
{
	static constexpr int PARTS = 3;
	Recorder recorder;
	ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SEND_AND_SUSPEND, PARTS);
	c.connection().setOutputSentCallback([](const TcpReactorConnectionPtr& pConnection) { pConnection->handleClose(); });
	c.deliverReadable(PARTS);
	c.allowKeptOutput();
	c.deliverWritable();
	assertEqual (1, recorder.closedConnections());
	assertTrue (recorder.everyCloseOnce());
	assertEqual (0, recorder.receives());
	assertTrue (!c.writableObserved());
}


void TCPReactorServerTest::testOutputSentCallbackNotAfterFailedSend()
{
	for (const FailingSocketImpl::Failure failure: {FailingSocketImpl::Failure::SEND, FailingSocketImpl::Failure::SEND_TIMEOUT})
	{
		Recorder recorder;
		ManualReactor reactor;
		StreamSocket socket(new FailingSocketImpl(failure));
		const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
		record(*pConnection, recorder);
		int calls = 0;
		pConnection->setOutputSentCallback([&calls](const TcpReactorConnectionPtr&) { ++calls; });
		pConnection->initialize();
		assertTrue (throws<Poco::IOException>([&pConnection] { pConnection->send("data"); }));

		reactor.writable(socket);
		assertEqual (0, calls);
		assertFalse (observes(reactor, pConnection, &TCPReactorServerConnection::onWritable));
		reactor.readable(socket);
		assertEqual (1, recorder.closedConnections());
		assertTrue (recorder.everyCloseOnce());
	}
}


void TCPReactorServerTest::testOutputSentCallbackThrows()
{
	static constexpr int SIZE = 100;
	const std::string data(SIZE, 'd');
	for (const bool kept: {false, true})
	{
		Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
		LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
		Recorder recorder;
		ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SUSPEND, 0);
		int calls = 0;
		c.connection().setOutputSentCallback([&calls, &data, kept](const TcpReactorConnectionPtr& pConnection)
		{
			++calls;
			if (kept) pConnection->send(data);
			throw Poco::Exception("the callback failed");
		});
		c.socketImpl().allow(SIZE);
		c.connection().send(data);
		c.deliverWritable();
		assertEqual (kept, c.connection().hasPendingOutput());
		assertEqual (kept ? 0 : 1, recorder.closedConnections());
		if (kept)
		{
			c.socketImpl().allow(SIZE);
			c.deliverWritable();
			assertEqual (2*SIZE, c.socketImpl().taken().size());
			c.deliverReadable();
			assertEqual (1, recorder.closedConnections());
		}
		assertEqual (1, calls);
		assertTrue (recorder.everyCloseOnce());
		assertTrue (!c.writableObserved());
		assertEqual (1, pChannel->messages().size());
		assertEqual (1, pChannel->count(Poco::Message::PRIO_ERROR, "the callback failed"));
	}
}


void TCPReactorServerTest::testOutputSentCallbackAfterHold()
{
	static constexpr int SIZE = 100;
	const std::string data(SIZE, 'd');
	Recorder recorder;
	ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SUSPEND, 0);
	int calls = 0;
	c.connection().setOutputSentCallback([&calls](const TcpReactorConnectionPtr&) { ++calls; });
	c.socketImpl().allow(2*SIZE);

	c.connection().send(data);
	c.connection().holdBuffer();
	assertTrue (!c.writableObserved());
	assertTrue (!c.connection().appendReceivedOrRelease());
	c.connection().send(data);
	assertTrue (!c.connection().hasPendingOutput());
	c.deliverWritable();
	assertEqual (1, calls);
	assertTrue (!c.writableObserved());
}


void TCPReactorServerTest::testStalledBeforeOutputSentCallback()
{
	static constexpr int SIZE = 100;
	static constexpr std::chrono::milliseconds STALL_AFTER {1200};
	Recorder recorder;
	ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SUSPEND, 0, Poco::Timespan(1, 0));
	int calls = 0;
	c.connection().setOutputSentCallback([&calls](const TcpReactorConnectionPtr&) { ++calls; });
	c.socketImpl().allow(SIZE);
	c.connection().send(std::string(SIZE, 'd'));
	const auto sent = std::chrono::steady_clock::now();
	assertTrue (!c.connection().hasPendingOutput());
	c.connection().suspendUntilWritable();

	std::this_thread::sleep_until(sent + STALL_AFTER);
	c.deliverTimeout();
	assertEqual (1, recorder.closedConnections());
	assertEqual (0, calls);
}


void TCPReactorServerTest::testSlowReaderBeforeOutputSentCallback()
{
	// A socket that is no longer writable still takes this, and the peer reads less within the send timeout.
	static constexpr std::streamsize SIZE = 64*1024;
	static constexpr std::chrono::milliseconds READ_TIME {2000};
	const std::string content = pattern(SIZE);
	Poco::TemporaryFile file;
	writeFile(file.path(), content);
	for (const bool sendsFile: {false, true})
	{
		Recorder recorder;
		OutputConnection c(recorder, 0);
		c.connection().setOutputSentCallback([](const TcpReactorConnectionPtr&) {});
		c.socket().setSendBufferSize(LARGE_BUFFER);
		c.socket().setSendTimeout(Poco::Timespan(1, 0));
		assertTrue (fillUnread(c.socket(), FILL_LIMIT) < FILL_LIMIT);
		if (sendsFile) assertEqual (SIZE, c.connection().sendFile(openFile(file.path()), file.path(), SIZE));
		else c.connection().send(content);
		assertTrue (!c.connection().hasPendingOutput());

		const auto closed = [&c, &recorder]
		{
			c.deliverTimeout();
			return recorder.closedConnections() == 1;
		};
		readSlowlyUntil(c.peer(), closed, READ_TIME);
		assertEqual (0, recorder.closedConnections());
	}
}


void TCPReactorServerTest::testHoldBufferWithKeptOutput()
{
	static constexpr std::streamsize FILE_SIZE = 1000;
	Poco::TemporaryFile file;
	writeFile(file.path(), pattern(FILE_SIZE));
	Recorder recorder;
	OutputConnection c(recorder, 0);
	Poco::Thread peer;
	JoinGuard joinGuard(peer);
	Poco::Event peerRead;
	std::size_t filled = 0;
	std::size_t peerReceived = 0;
	bool fileKept = false;
	bool holdRefused = false;
	bool writable = false;
	bool observedAfterDrain = false;
	bool keptAfterDrain = true;
	bool observedWhileHeld = true;
	bool sendRefused = false;
	bool sendFileRefused = false;
	bool givenBack = false;
	// What the callback finds is asserted afterwards.
	c.connection().setRecvMessageCallback([&](const TcpReactorConnectionPtr& pConnection)
	{
		pConnection->buffer().clear();
		try
		{
			filled = fillFull(c.socket(), FILL_LIMIT);
			pConnection->send(std::string(100, 'd'));
			fileKept = pConnection->sendFile(openFile(file.path()), file.path(), FILE_SIZE) == FILE_SIZE;
			holdRefused = throws<Poco::AssertionViolationException>([&pConnection] { pConnection->holdBuffer(); });
			peer.startFunc([&c, &peerRead, &peerReceived, filled]
			{
				peerReceived = receiveUpTo(c.peer(), filled).size();
				peerRead.set();
			});
			writable = peerRead.tryWait(5000) && c.socket().poll(Poco::Timespan(5, 0), Poco::Net::Socket::SELECT_WRITE);
			// sends what was kept, then this
			pConnection->send("x");
			observedAfterDrain = c.writableObserved();
			keptAfterDrain = pConnection->hasPendingOutput();
			pConnection->holdBuffer();
			observedWhileHeld = c.writableObserved();
			sendRefused = throws<Poco::AssertionViolationException>([&pConnection] { pConnection->send("y"); });
			sendFileRefused = throws<Poco::AssertionViolationException>([&pConnection, &file]
			{
				return pConnection->sendFile(openFile(file.path()), file.path(), FILE_SIZE);
			});
			while (pConnection->appendReceivedOrRelease())
			{
			}
			givenBack = true;
		}
		catch (const Poco::Exception&)
		{
			givenBack = false;
		}
	});

	sendAll(c.peer(), "start");
	assertTrue (c.deliverReadable());
	peer.join();

	assertTrue (filled <= FILL_LIMIT);
	assertTrue (fileKept);
	assertTrue (holdRefused);
	assertEqual (filled, peerReceived);
	assertTrue (writable);
	assertTrue (observedAfterDrain);
	assertTrue (!keptAfterDrain);
	assertTrue (!observedWhileHeld);
	assertTrue (sendRefused);
	assertTrue (sendFileRefused);
	assertTrue (givenBack);
}


void TCPReactorServerTest::testSmallSendsWhileKept()
{
	const std::string data = allBytes(64*1024);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	const std::size_t filled = c.fill();

	for (std::size_t i = 0; i < data.size(); ++i) c.connection().send(std::string_view(data).substr(i, 1));
	assertTrue (c.connection().hasPendingOutput());

	const std::string received = c.drain(filled + data.size());
	assertEqual (filled + data.size(), received.size());
	assertTrue (received.ends_with(data));
}


void TCPReactorServerTest::testLargeSendWhileKept()
{
	const std::string first(64*1024, 'k');
	const std::string large = allBytes(1024*1024);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	const std::size_t filled = c.fill();

	c.connection().send(first);
	c.connection().send(large);
	assertTrue (c.connection().hasPendingOutput());

	// Events end once nothing is kept: what was kept must have reached the socket by then.
	const std::string expected = first + large;
	const std::string received = c.drain(filled + expected.size());
	assertEqual (filled + expected.size(), received.size());
	assertTrue (received.ends_with(expected));
}


void TCPReactorServerTest::testEmptySend()
{
	Recorder recorder;
	OutputConnection c(recorder, 0);

	c.connection().send({});
	assertTrue (!c.writableObserved());
	assertTrue (!c.connection().hasPendingOutput());

	const std::size_t filled = c.fill();
	c.connection().send("x");
	assertTrue (c.connection().hasPendingOutput());
	c.connection().send({});
	assertTrue (c.connection().hasPendingOutput());

	const std::string received = c.drain(filled + 1);
	assertEqual (filled + 1, received.size());
	assertTrue (received.ends_with('x'));
	assertTrue (!c.writableObserved());
}


void TCPReactorServerTest::testSendFreesSpaceBeforeRefusal()
{
	// Less than a block of kept output, so that only the limit makes send() try the socket.
	static constexpr std::size_t LIMIT = 32*1024;
	const std::string second(LIMIT - 1, '2');
	Recorder recorder;
	OutputConnection c(recorder, LIMIT);
	c.socket().setSendTimeout(Poco::Timespan(1, 0));
	const std::size_t filled = c.fill();

	c.connection().send("1");
	assertTrue (c.connection().hasPendingOutput());
	// exactly up to the limit
	c.connection().send(second);

	// No writable event is delivered: send() itself sends kept output first.
	assertEqual (filled, receiveUpTo(c.peer(), filled).size());
	assertTrue (c.socket().poll(Poco::Timespan(5, 0), Poco::Net::Socket::SELECT_WRITE));
	c.connection().send("3");
	assertTrue (c.drain(LIMIT + 1) == "1" + second + "3");
}


void TCPReactorServerTest::testSendFileShorterThanCount()
{
	struct Case
	{
		const char* name;
		std::size_t fileSize;
		std::streamsize count;
		bool fill;
		bool taken; // the socket takes the whole file at once
		bool blocking;
	};
	static constexpr Case CASES[] =
	{
		{.name = "small file", .fileSize = 1024, .count = 64*1024, .fill = false, .taken = true, .blocking = false},
		{.name = "full socket", .fileSize = 64*1024, .count = 1024*1024, .fill = true, .taken = false, .blocking = false},
		{.name = "large file", .fileSize = 4*1024*1024, .count = 8*1024*1024, .fill = false, .taken = false, .blocking = false},
		{.name = "blocking socket", .fileSize = 1024, .count = 64*1024, .fill = false, .taken = true, .blocking = true}
	};
	for (const Case& testCase: CASES)
	{
		// names the case in the message of a failed assertion
		const auto labelled = [&testCase](auto value) { return std::string(testCase.name) + ": " + std::to_string(value); };
		const std::string content = pattern(testCase.fileSize);
		Poco::TemporaryFile file;
		writeFile(file.path(), content);
		Recorder recorder;
		OutputConnection c(recorder, 0, testCase.blocking);
		const std::size_t filled = testCase.fill ? c.fill() : 0;

		const std::streamsize sent = c.connection().sendFile(openFile(file.path()), file.path(), testCase.count);
		assertEqual (labelled(content.size()), labelled(sent));
		if (testCase.fill) assertEqual (labelled(true), labelled(c.connection().hasPendingOutput()));
		if (testCase.taken) assertEqual (labelled(false), labelled(c.connection().hasPendingOutput()));

		const std::string received = c.drain(filled + content.size());
		assertEqual (labelled(filled + content.size()), labelled(received.size()));
		assertEqual (labelled(true), labelled(received.ends_with(content)));
		assertEqual (labelled(0), labelled(recorder.closedConnections()));
		c.socket().shutdownSend();
		assertEqual (labelled(true), labelled(endOfData(c.peer())));
	}
}


void TCPReactorServerTest::testCloseAfterResponseSendsOutput()
{
	Poco::TemporaryFile file;
	writeFile(file.path(), "file");
	const std::string data = allBytes(1024*1024);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	const std::size_t filled = c.fill();
	c.connection().send(data);
	assertTrue (c.connection().hasPendingOutput());

	c.connection().closeAfterResponse();
	c.connection().closeAfterResponse();
	assertTrue (c.connection().hasPendingOutput());
	assertTrue (throws<Poco::IOException>([&c] { c.connection().send("x"); }));
	assertTrue (throws<Poco::IOException>([&c, &file] { return c.connection().sendFile(openFile(file.path()), file.path(), 4); }));

	const std::string received = c.drain(filled + data.size());
	assertEqual (filled + data.size(), received.size());
	assertTrue (received.ends_with(data));
	assertTrue (endOfData(c.peer()));
	assertEqual (0, recorder.closedConnections());
}


void TCPReactorServerTest::testCloseAfterResponseWithHalfClose()
{
	static constexpr std::size_t READ_SIZE = 64*1024;
	const std::string data = allBytes(1024*1024);
	Recorder recorder;
	OutputKeeper keeper;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(true));
	server.setAcceptCallback(keepAllOutput);
	server.setRecvMessageCallback([&data, &keeper](const TcpReactorConnectionPtr& pConnection)
	{
		keeper.keep(pConnection, [&data, &pConnection]
		{
			pConnection->send(data);
			pConnection->closeAfterResponse();
		});
	});
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	StreamSocket client = connectSmall(ss.address());
	sendAll(client, "start");
	const bool kept = keeper.waitKept();
	client.shutdownSend();
	std::string received;
	for (;;)
	{
		const std::string part = receiveUpTo(client, READ_SIZE);
		received += part;
		if (part.size() < READ_SIZE) break;
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	const bool ended = endOfData(client);
	const bool closed = recorder.waitForCloses(1);
	server.stop();

	assertTrue (kept);
	assertEqual (keeper.filled() + data.size(), received.size());
	assertTrue (received.compare(keeper.filled(), std::string::npos, data) == 0);
	assertTrue (ended);
	assertTrue (closed);
	assertEqual (1, recorder.closedConnections());
	assertTrue (recorder.everyCloseOnce());
}


void TCPReactorServerTest::testEndOfInputSendsOutput()
{
	const std::string data = allBytes(1024*1024);
	Recorder recorder;
	OutputKeeper keeper;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(true));
	server.setAcceptCallback(keepAllOutput);
	server.setRecvMessageCallback([&data, &keeper](const TcpReactorConnectionPtr& pConnection)
	{
		keeper.keep(pConnection, [&data, &pConnection] { pConnection->send(data); });
	});
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	StreamSocket client = connectSmall(ss.address());
	sendAll(client, "start");
	const bool kept = keeper.waitKept();
	client.shutdownSend();
	const std::string received = receiveUpTo(client, keeper.filled() + data.size());
	const bool ended = endOfData(client);
	const bool closed = recorder.waitForCloses(1);
	server.stop();

	assertTrue (kept);
	assertEqual (keeper.filled() + data.size(), received.size());
	assertTrue (received.compare(keeper.filled(), std::string::npos, data) == 0);
	assertTrue (ended);
	assertTrue (closed);
	assertTrue (recorder.everyCloseOnce());
}


void TCPReactorServerTest::testEndOfInputWhileSuspended()
{
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.connection().setRecvMessageCallback([](const TcpReactorConnectionPtr& pConnection)
	{
		pConnection->buffer().clear();
		pConnection->suspendUntilWritable();
	});
	sendAll(c.peer(), "start");
	assertTrue (c.deliverReadable());
	assertTrue (c.writableObserved());

	c.peer().shutdownSend();
	assertTrue (c.deliverReadable());
	assertTrue (recorder.closedConnections() == 1);
	assertTrue (!c.writableObserved());
	assertTrue (!c.readableObserved());
}


void TCPReactorServerTest::testResetAfterHalfCloseWithKeptOutput()
{
	Recorder recorder;
	OutputKeeper keeper;
	std::atomic<int> timeoutsAtClose {0};
	TimeoutProbe probe;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket peer = connectSmall(ss.address());
	StreamSocket socket = ss.acceptConnection();
	socket.setSendBufferSize(SMALL_BUFFER);
	socket.setBlocking(false);
	Poco::Net::ScopedSocketReactor reactor;
	probe.observe(*reactor);
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, *reactor);
	pConnection->setMaxPendingOutputSize(0);
	pConnection->setRecvMessageCallback([&keeper](const TcpReactorConnectionPtr& pConn)
	{
		keeper.keep(pConn, [&pConn] { pConn->send(std::string(64*1024, 'k')); });
	});
	pConnection->setCloseCallback([&recorder, &probe, &timeoutsAtClose](const TcpReactorConnectionPtr& pConn)
	{
		timeoutsAtClose = probe.timeouts();
		recorder.closed(pConn);
	});
	pConnection->initialize();

	sendAll(peer, "start");
	const bool kept = keeper.waitKept();
	peer.shutdownSend();
	const bool readableRemoved = CppUnit::waitForCondition([&reactor, &pConnection]
	{
		return !observes(*reactor, pConnection, &TCPReactorServerConnection::onRead);
	}, 10000);
	const int timeoutsAtHalfClose = probe.timeouts();
	const bool idleAfterHalfClose = CppUnit::waitForCondition([&probe, timeoutsAtHalfClose] { return probe.timeouts() > timeoutsAtHalfClose; }, 10000);
	const std::size_t closesBeforeReset = recorder.closedConnections();
	peer.setLinger(true, 0);
	peer.close();
	const bool closed = recorder.waitForCloses(1);
	const bool idle = CppUnit::waitForCondition([&probe, &timeoutsAtClose] { return probe.timeouts() > timeoutsAtClose; }, 10000);

	assertTrue (kept);
	assertTrue (readableRemoved);
	assertTrue (idleAfterHalfClose);
	assertTrue (closesBeforeReset == 0);
	assertTrue (closed);
	assertTrue (recorder.everyCloseOnce());
	assertTrue (idle);
}


void TCPReactorServerTest::testCallbackExceptionSendsKeptOutput()
{
	const std::string data = allBytes(1024*1024);
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	std::size_t filled = 0;
	c.connection().setRecvMessageCallback([&c, &data, &filled](const TcpReactorConnectionPtr& pConnection)
	{
		pConnection->buffer().clear();
		filled = fillFull(c.socket(), FILL_LIMIT);
		pConnection->send(data);
		throw Poco::Exception("the handler failed");
	});
	sendAll(c.peer(), "start");
	assertTrue (c.deliverReadable());
	assertTrue (filled <= FILL_LIMIT);
	assertTrue (c.connection().hasPendingOutput());

	const std::string received = c.drain(filled + data.size());
	assertEqual (filled + data.size(), received.size());
	assertTrue (received.ends_with(data));
	assertTrue (endOfData(c.peer()));
	assertEqual (1, pChannel->count(Poco::Message::PRIO_ERROR, ""));
	assertEqual (1, pChannel->count(Poco::Message::PRIO_ERROR, "the handler failed"));
}


void TCPReactorServerTest::testReceiveErrorDiscardsKeptOutput()
{
	Recorder recorder;
	ManualReactor reactor;
	StreamSocket socket(new RefusingSocketImpl(std::string(), false, false, HoldingSocketImpl::END_RESET));
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
	record(*pConnection, recorder);
	pConnection->setMaxPendingOutputSize(0);
	pConnection->initialize();
	pConnection->send(std::string(64*1024, 'k'));
	assertTrue (pConnection->hasPendingOutput());

	reactor.readable(socket);
	assertTrue (recorder.closedConnections() == 1);
	assertTrue (recorder.receives() == 0);
	assertTrue (!pConnection->hasPendingOutput());
	assertTrue (!observes(reactor, pConnection, &TCPReactorServerConnection::onWritable));
	assertTrue (!observes(reactor, pConnection, &TCPReactorServerConnection::onRead));
}


void TCPReactorServerTest::testCallbackExceptionAfterFailedSend()
{
	static constexpr std::size_t LIMIT = 64*1024;
	Recorder recorder;
	OutputConnection c(recorder, LIMIT);
	c.socket().setSendTimeout(Poco::Timespan(1, 0));
	std::size_t filled = 0;
	bool timedOut = false;
	bool keptAtFailure = false;
	c.connection().setRecvMessageCallback([&c, &filled, &timedOut, &keptAtFailure](const TcpReactorConnectionPtr& pConnection)
	{
		pConnection->buffer().clear();
		filled = fillFull(c.socket(), FILL_LIMIT);
		pConnection->send(std::string(LIMIT, 'k'));
		try
		{
			pConnection->waitForOutputSpace(1);
		}
		catch (const Poco::TimeoutException&)
		{
			timedOut = true;
			keptAtFailure = pConnection->hasPendingOutput();
			throw;
		}
	});
	sendAll(c.peer(), "start");
	assertTrue (c.deliverReadable());

	assertTrue (filled <= FILL_LIMIT);
	assertTrue (timedOut);
	assertTrue (keptAtFailure);
	assertTrue (recorder.closedConnections() == 1);
	assertTrue (!c.writableObserved());
	assertTrue (!c.readableObserved());
}


void TCPReactorServerTest::callbackExceptionIsLoggedAsError(const Poco::Exception& exc)
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.connection().setRecvMessageCallback([&exc](const TcpReactorConnectionPtr&) { exc.rethrow(); });
	sendAll(c.peer(), "start");
	assertTrue (c.deliverReadable());

	assertEqual (1, recorder.closedConnections());
	assertEqual (1, pChannel->messages().size());
	assertEqual (1, pChannel->count(Poco::Message::PRIO_ERROR, exc.message()));
}


void TCPReactorServerTest::testCallbackTimeoutIsLoggedAsError()
{
	callbackExceptionIsLoggedAsError(Poco::TimeoutException("the database did not answer"));
}


void TCPReactorServerTest::testCallbackResetIsLoggedAsError()
{
	callbackExceptionIsLoggedAsError(Poco::Net::ConnectionResetException("the database has closed the connection"));
}


void TCPReactorServerTest::testCallbackThrowsAfterClose()
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.connection().setRecvMessageCallback([](const TcpReactorConnectionPtr& pConnection)
	{
		pConnection->handleClose();
		throw Poco::TimeoutException("the client did not answer");
	});
	sendAll(c.peer(), "start");
	assertTrue (c.deliverReadable());

	assertEqual (1, recorder.closedConnections());
	assertTrue (recorder.everyCloseOnce());
	assertEqual (1, pChannel->messages().size());
	assertEqual (1, pChannel->count(Poco::Message::PRIO_DEBUG, "the client did not answer"));
}


void TCPReactorServerTest::testAddressQueryAfterResetIsNoError()
{
	for (const bool peer: {true, false})
	{
		Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
		LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
		Recorder recorder;
		ManualReactor reactor;
		StreamSocket socket(new NotConnectedSocketImpl("start", false));
		const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
		record(*pConnection, recorder);
		pConnection->setRecvMessageCallback([peer](const TcpReactorConnectionPtr& pConn)
		{
			static_cast<void>(peer ? pConn->peerAddress() : pConn->address());
		});
		pConnection->initialize();
		reactor.readable(socket);

		assertEqual (1, recorder.closedConnections());
		assertEqual (1, pChannel->messages().size());
		assertEqual (1, pChannel->count(Poco::Message::PRIO_DEBUG, "Socket is not connected"));
	}
}


void TCPReactorServerTest::testCallbackThrowsOnError()
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Recorder recorder;
	ManualReactor reactor;
	StreamSocket socket(new RefusingSocketImpl("start", false));
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
	record(*pConnection, recorder);
	pConnection->setRecvMessageCallback([](const TcpReactorConnectionPtr&) { throw Poco::Exception("the handler failed"); });
	pConnection->initialize();
	pConnection->send(std::string(64*1024, 'k'));
	assertTrue (pConnection->hasPendingOutput());

	reactor.onError(0, "simulated error");
	assertEqual (1, recorder.closedConnections());
	assertTrue (recorder.everyCloseOnce());
	assertTrue (recorder.leftAtClose() == std::vector<std::string>{"start"});
	assertEqual (1, pChannel->messages().size());
	assertEqual (1, pChannel->count(Poco::Message::PRIO_ERROR, "connection closed: Exception: the handler failed"));
}


void TCPReactorServerTest::testSuspendedCallbackException()
{
	const std::string data = allBytes(64*1024);
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	int calls = 0;
	std::size_t filled = 0;
	// The request stays in the buffer, so that a resume would call the callback again.
	c.connection().setRecvMessageCallback([&c, &data, &calls, &filled](const TcpReactorConnectionPtr& pConnection)
	{
		if (++calls > 1) return;
		filled = fillFull(c.socket(), FILL_LIMIT);
		pConnection->send(data);
		pConnection->suspendUntilWritable();
		throw Poco::Exception("the handler failed");
	});
	sendAll(c.peer(), "start");
	assertTrue (c.deliverReadable());
	assertTrue (filled <= FILL_LIMIT);
	assertTrue (c.connection().hasPendingOutput());

	const std::string received = c.drain(filled + data.size());
	assertEqual (filled + data.size(), received.size());
	assertTrue (received.ends_with(data));
	assertTrue (endOfData(c.peer()));
	assertEqual (1, calls);
}


void TCPReactorServerTest::testSuspendAfterEndOfInputCloses()
{
	const std::string data = allBytes(64*1024);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	int calls = 0;
	std::size_t filled = 0;
	std::size_t closesAfterSuspend = 0;
	c.connection().setRecvMessageCallback([&c, &recorder, &data, &calls, &filled, &closesAfterSuspend](const TcpReactorConnectionPtr& pConnection)
	{
		pConnection->buffer().clear();
		if (++calls == 1)
		{
			filled = fillFull(c.socket(), FILL_LIMIT);
			pConnection->send(data);
		}
		pConnection->suspendUntilWritable();
		if (calls == 2) closesAfterSuspend = recorder.closedConnections();
	});
	sendAll(c.peer(), "start");
	assertTrue (c.deliverReadable());
	assertTrue (filled <= FILL_LIMIT);
	assertTrue (c.connection().hasPendingOutput());

	// kept apart while suspended, then the end of input
	sendAll(c.peer(), "next");
	c.peer().shutdownSend();
	int events = 0;
	while (events < 100 && c.readableObserved() && c.deliverReadable()) ++events;
	assertTrue (!c.readableObserved());
	assertEqual (0, recorder.closedConnections());

	PeerReader reader(c.peer(), filled + data.size());
	const bool closed = c.deliverWritableUntil([&recorder] { return recorder.closedConnections() == 1; }, std::chrono::seconds(10));
	const std::string received = reader.received();

	assertTrue (closed);
	assertEqual (2, calls);
	assertEqual (1, closesAfterSuspend);
	assertTrue (recorder.everyCloseOnce());
	assertEqual (filled + data.size(), received.size());
}


void TCPReactorServerTest::testHandleCloseResetsAfterResponse()
{
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.fill();
	c.connection().send(allBytes(1024*1024));
	assertTrue (c.connection().hasPendingOutput());
	c.connection().closeAfterResponse();

	c.connection().handleClose();
	c.release();

	// A body that ends with the connection must not look complete.
	c.peer().setReceiveTimeout(Poco::Timespan(1, 0));
	const auto readToEnd = [&c]
	{
		char buffer[16384];
		while (c.peer().receiveBytes(buffer, sizeof(buffer)) > 0)
		{
		}
	};
	bool reset = false;
	try
	{
		try
		{
			readToEnd();
		}
		catch (const Poco::TimeoutException&)
		{
			// macOS drops a reset that arrives while the peer's window is closed;
			// a segment of the peer gets it again.
			sendAll(c.peer(), "x");
			readToEnd();
		}
	}
	catch (const Poco::Net::ConnectionResetException&)
	{
		reset = true;
	}
	assertTrue (reset);
}


void TCPReactorServerTest::testStalledOutputClosedOnBusyReactor()
{
	closesStalledOutputOnBusyReactor(false);
}


void TCPReactorServerTest::testStalledOutputClosedOnWorkerReactor()
{
	closesStalledOutputOnBusyReactor(true);
}


void TCPReactorServerTest::testStalledOutputClosedOnIdleReactor()
{
	closesStalledOutputOnIdleReactor(false);
}


void TCPReactorServerTest::testStalledFileOutputClosedOnIdleReactor()
{
	closesStalledOutputOnIdleReactor(true);
}


void TCPReactorServerTest::testSlowProgressKeepsConnection()
{
	slowProgressKeepsConnection(false);
	slowProgressKeepsConnection(true);
}


void TCPReactorServerTest::testSlowReaderKeepsConnection()
{
	static constexpr std::chrono::milliseconds READ_TIME {2000};
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.socket().setSendBufferSize(LARGE_BUFFER);
	c.socket().setSendTimeout(Poco::Timespan(1, 0));
	c.fill();
	c.connection().send(std::string(64*1024, 'k'));
	assertTrue (c.connection().hasPendingOutput());

	const auto closed = [&c, &recorder]
	{
		c.deliverTimeout();
		return recorder.closedConnections() == 1;
	};
	readSlowlyUntil(c.peer(), closed, READ_TIME);
	assertEqual (0, recorder.closedConnections());

	assertTrue (CppUnit::waitForCondition(closed, 10000));
}


void TCPReactorServerTest::slowProgressKeepsConnection(bool file)
{
	static constexpr std::size_t KEPT_SIZE = 128*1024;
	static constexpr std::chrono::milliseconds PROGRESS_AFTER {1200};
	static constexpr std::chrono::milliseconds STALL_AFTER {1200};
	static constexpr int ALLOWED = 1024;
	Recorder recorder;
	ManualReactor reactor;
	StreamSocket socket(new ThrottledSocketImpl(std::string(), false));
	auto& impl = static_cast<ThrottledSocketImpl&>(*socket.impl());
	socket.setSendTimeout(Poco::Timespan(1, 0));
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
	pConnection->setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConn) { recorder.closed(pConn); });
	pConnection->setMaxPendingOutputSize(0);
	pConnection->initialize();
	const std::string output(KEPT_SIZE, 'k');
	Poco::TemporaryFile outputFile;
	if (file)
	{
		writeFile(outputFile.path(), output);
		const std::streamsize sent = pConnection->sendFile(openFile(outputFile.path()), outputFile.path(), static_cast<std::streamsize>(KEPT_SIZE));
		assertTrue (sent == static_cast<std::streamsize>(KEPT_SIZE));
	}
	else pConnection->send(output);
	const auto start = std::chrono::steady_clock::now();
	assertTrue (pConnection->hasPendingOutput());
	assertTrue (observes(reactor, pConnection, &TCPReactorServerConnection::onTimeout));

	std::this_thread::sleep_until(start + PROGRESS_AFTER);
	impl.allow(ALLOWED);
	reactor.writable(socket);
	const auto progress = std::chrono::steady_clock::now();
	assertTrue (pConnection->hasPendingOutput());
	assertTrue (!socket.poll(Poco::Timespan(0), Poco::Net::Socket::SELECT_WRITE));

	// The output is older than the send timeout, but the drain made progress.
	reactor.onTimeout();
	assertEqual (0, recorder.closedConnections());

	std::this_thread::sleep_until(progress + STALL_AFTER);
	reactor.onTimeout();
	assertEqual (1, recorder.closedConnections());
	assertTrue (!observes(reactor, pConnection, &TCPReactorServerConnection::onTimeout));
	assertTrue (!observes(reactor, pConnection, &TCPReactorServerConnection::onWritable));
	assertTrue (!pConnection->hasPendingOutput());
}


void TCPReactorServerTest::testOutputWithoutSendTimeoutDoesNotStall()
{
	static constexpr std::size_t KEPT_SIZE = 64*1024;
	const std::string data(KEPT_SIZE, 'k');
	Recorder recorder;
	ManualReactor reactor;
	StreamSocket socket(new ThrottledSocketImpl(std::string(), false));
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
	pConnection->setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConn) { recorder.closed(pConn); });
	pConnection->setMaxPendingOutputSize(0);
	pConnection->initialize();

	pConnection->send(data);
	reactor.onTimeout();
	assertEqual (0, recorder.closedConnections());
	assertTrue (pConnection->hasPendingOutput());
}


void TCPReactorServerTest::testLaterSendTimeoutAppliesToNextOutput()
{
	static constexpr std::size_t KEPT_SIZE = 64*1024;
	// Longer than the clock tick to which a system rounds the send timeout.
	static constexpr std::chrono::milliseconds STALL_AFTER {50};
	const std::string data(KEPT_SIZE, 'k');
	Recorder recorder;
	ManualReactor reactor;
	StreamSocket socket(new ThrottledSocketImpl(std::string(), false));
	auto& impl = static_cast<ThrottledSocketImpl&>(*socket.impl());
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
	pConnection->setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConn) { recorder.closed(pConn); });
	pConnection->setMaxPendingOutputSize(0);
	pConnection->initialize();

	pConnection->send(data);
	assertTrue (pConnection->hasPendingOutput());
	impl.allow(static_cast<int>(KEPT_SIZE));
	reactor.writable(socket);
	assertTrue (!pConnection->hasPendingOutput());

	socket.setSendTimeout(Poco::Timespan(0, 1000));
	pConnection->send(data);
	std::this_thread::sleep_for(STALL_AFTER);
	reactor.onTimeout();
	assertEqual (1, recorder.closedConnections());
}


void TCPReactorServerTest::testConnectionWatchKeepsEntriesAfterDrain()
{
	static constexpr std::size_t KEPT_SIZE = 100;
	static constexpr std::chrono::milliseconds FIRST_CHECK_AFTER {200};
	static constexpr std::chrono::milliseconds STALL_AFTER {1200};
	Recorder recorder;
	ManualReactor reactor;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPServerParams::Ptr pParams = params(true);
	pParams->setSendTimeout(Poco::Timespan(1, 0));
	std::vector<TcpReactorConnectionPtr> connections;
	Poco::Net::TCPReactorAcceptor acceptor(ss, reactor, pParams);
	acceptor.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	acceptor.setAcceptCallback([&connections](const TcpReactorConnectionPtr& pConnection)
	{
		connections.push_back(pConnection);
		return keepAllOutput(pConnection);
	});
	StreamSocket firstPeer = connectSmall(ss.address());
	reactor.readable(ss);
	const StreamSocket secondPeer = connectSmall(ss.address());
	reactor.readable(ss);
	assertTrue (connections.size() == 2);
	const TcpReactorConnectionPtr pFirst = connections[0];
	const TcpReactorConnectionPtr pSecond = connections[1];
	StreamSocket firstSocket = pFirst->socket();
	StreamSocket secondSocket = pSecond->socket();

	const std::size_t filled = fillFull(firstSocket, FILL_LIMIT);
	assertTrue (filled <= FILL_LIMIT);
	pFirst->send(std::string(KEPT_SIZE, 'k'));
	assertTrue (pFirst->hasPendingOutput());
	assertEqual (filled, receiveUpTo(firstPeer, filled).size());
	assertTrue (firstSocket.poll(Poco::Timespan(5, 0), Poco::Net::Socket::SELECT_WRITE));
	reactor.writable(firstSocket);
	const auto drained = std::chrono::steady_clock::now();
	assertTrue (!pFirst->hasPendingOutput());

	assertTrue (fillFull(secondSocket, FILL_LIMIT) <= FILL_LIMIT);
	pSecond->send(std::string(KEPT_SIZE, 'k'));
	assertTrue (pSecond->hasPendingOutput());
	// onWritable() can run the watch check before it drains; the watch then
	// skips checks for 100 ms, so the check after the sleep is due.
	std::this_thread::sleep_until(drained + FIRST_CHECK_AFTER);
	// The check keeps the entry of the drained connection too.
	reactor.onTimeout();
	assertEqual (0, recorder.closedConnections());

	assertTrue (fillFull(firstSocket, FILL_LIMIT) <= FILL_LIMIT);
	pFirst->send(std::string(KEPT_SIZE, 'k'));
	const auto rekept = std::chrono::steady_clock::now();
	assertTrue (pFirst->hasPendingOutput());

	std::this_thread::sleep_until(rekept + STALL_AFTER);
	reactor.onTimeout();
	assertEqual (2, recorder.closedConnections());
	assertTrue (!pFirst->hasPendingOutput());
	assertTrue (!pSecond->hasPendingOutput());
}


void TCPReactorServerTest::testWritableConnectionClosesStalledOne()
{
	static constexpr std::size_t KEPT_SIZE = 100;
	static constexpr std::chrono::milliseconds STALL_AFTER {1200};
	Recorder recorder;
	ManualReactor reactor;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPServerParams::Ptr pParams = params(true);
	pParams->setSendTimeout(Poco::Timespan(1, 0));
	std::vector<TcpReactorConnectionPtr> connections;
	Poco::Net::TCPReactorAcceptor acceptor(ss, reactor, pParams);
	acceptor.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	acceptor.setAcceptCallback([&connections](const TcpReactorConnectionPtr& pConnection)
	{
		connections.push_back(pConnection);
		return keepAllOutput(pConnection);
	});
	const StreamSocket stalledPeer = connectSmall(ss.address());
	reactor.readable(ss);
	const StreamSocket otherPeer = connectSmall(ss.address());
	reactor.readable(ss);
	assertTrue (connections.size() == 2);
	const TcpReactorConnectionPtr pStalled = connections[0];
	const TcpReactorConnectionPtr pOther = connections[1];
	StreamSocket stalledSocket = pStalled->socket();
	StreamSocket otherSocket = pOther->socket();

	assertTrue (fillFull(otherSocket, FILL_LIMIT) <= FILL_LIMIT);
	assertTrue (fillFull(stalledSocket, FILL_LIMIT) <= FILL_LIMIT);
	pStalled->send(std::string(KEPT_SIZE, 'k'));
	assertTrue (pStalled->hasPendingOutput());
	std::this_thread::sleep_for(STALL_AFTER);
	pOther->send(std::string(KEPT_SIZE, 'k'));
	assertTrue (pOther->hasPendingOutput());
	assertEqual (0, recorder.closedConnections());

	reactor.writable(otherSocket);
	assertEqual (1, recorder.closedConnections());
	assertTrue (!pStalled->hasPendingOutput());
	pOther->handleClose();
}


void TCPReactorServerTest::testAcceptorStopRemovesTimeoutHandler()
{
	ManualReactor reactor;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	{
		Poco::Net::TCPReactorAcceptor acceptor(ss, reactor, params(true));
		assertTrue (reactor.has(ss));
		acceptor.stop();
	}
	// A handler that is left keeps the socket in the reactor.
	assertTrue (!reactor.has(ss));
}


void TCPReactorServerTest::testHeldReactorKeepsReadingConnection()
{
	static constexpr std::size_t KEPT_SIZE = 128*1024;
	static constexpr std::size_t READ_SIZE = 8*1024;
	KeepingServer server(KEPT_SIZE, false);
	StreamSocket peer = connectSmall(server.address());
	StreamSocket holder(server.address());
	sendAll(peer, "start");
	const bool kept = server.waitKept();
	const auto start = std::chrono::steady_clock::now();
	const std::size_t size = server.filled() + KEPT_SIZE;
	sendAll(holder, "h");
	// The reads start in the hold: before it, a read can let the kept output
	// drain into a socket that takes a whole block at once (Winsock).
	const bool holding = server.waitHolding(std::chrono::seconds(10));
	// The slow reads go on for the send timeout after the hold.
	std::string received;
	while (received.size() < size && elapsedSince(start) < KeepingServer::HOLD_TIME + KeepingServer::SEND_TIMEOUT)
	{
		const std::string part = receiveUpTo(peer, std::min(READ_SIZE, size - received.size()));
		if (part.empty()) break;
		received += part;
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	}
	const bool held = server.waitHeld(std::chrono::seconds(10));
	received += receiveUpTo(peer, size - received.size());
	const std::chrono::milliseconds elapsed = elapsedSince(start);

	assertTrue (kept);
	assertTrue (holding);
	assertTrue (held);
	assertTrue (server.keptAfterHold());
	assertTrue (!server.keepingClosed());
	assertEqual (size, received.size());
	assertTrue (received.compare(server.filled(), std::string::npos, server.keptData()) == 0);
	assertTrue (elapsed < std::chrono::seconds(15));
}


void TCPReactorServerTest::testAcceptsDoNotHideStall()
{
	KeepingServer server(64*1024, false);
	StreamSocket peer = connectSmall(server.address());
	sendAll(peer, "start");
	const bool kept = server.waitKept();
	// Each accept is a round of the reactor, so that it never finds nothing to do.
	std::vector<StreamSocket> idle;
	const auto start = std::chrono::steady_clock::now();
	bool closedInTime = false;
	while (!closedInTime && elapsedSince(start) < std::chrono::seconds(5))
	{
		idle.emplace_back(server.address());
		closedInTime = server.waitKeepingClosed(std::chrono::milliseconds(50));
	}

	assertTrue (kept);
	assertTrue (closedInTime);
}


void TCPReactorServerTest::testAcceptorSetsOutputLimit()
{
	static constexpr std::size_t LIMIT = 64*1024;
	OutputKeeper keeper;
	std::atomic<bool> refusedAboveLimit {false};
	TCPServerParams::Ptr pParams = params(true);
	pParams->setSendTimeout(Poco::Timespan(1, 0));
	pParams->setMaxPendingOutputSize(LIMIT);
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, pParams);
	server.setAcceptCallback([](const TcpReactorConnectionPtr& pConnection)
	{
		StreamSocket socket = pConnection->socket();
		socket.setSendBufferSize(SMALL_BUFFER);
		return true;
	});
	server.setRecvMessageCallback([&keeper, &refusedAboveLimit](const TcpReactorConnectionPtr& pConnection)
	{
		keeper.keep(pConnection, [&pConnection, &refusedAboveLimit]
		{
			pConnection->send(std::string(LIMIT, 'k'));
			// A wait would end with a TimeoutException.
			refusedAboveLimit = throws<Poco::IOException>([&pConnection] { pConnection->send(std::string(LIMIT, 'k')); });
		});
	});
	server.start();

	StreamSocket client = connectSmall(ss.address());
	sendAll(client, "start");
	const bool kept = keeper.waitKept();
	server.stop();

	assertTrue (kept);
	assertTrue (refusedAboveLimit);

	TCPServerParams::Ptr pDefaults = new TCPServerParams;
	assertTrue (pDefaults->getMaxPendingOutputSize() == 1024 * 1024);
}


void TCPReactorServerTest::testInputTimeoutClosesIdleConnection()
{
	static constexpr std::chrono::milliseconds INPUT_TIMEOUT {300};
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Recorder recorder;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(true));
	server.setAcceptCallback([](const TcpReactorConnectionPtr& pConnection)
	{
		pConnection->setInputTimeout(INPUT_TIMEOUT);
		return true;
	});
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	const auto start = std::chrono::steady_clock::now();
	StreamSocket client(ss.address());
	const bool closed = recorder.waitForCloses(1);
	const std::chrono::milliseconds elapsed = elapsedSince(start);
	server.stop();

	assertTrue (closed);
	assertTrue (elapsed >= INPUT_TIMEOUT);
	assertTrue (recorder.everyCloseOnce());
	assertEqual (1, pChannel->messages().size());
	assertEqual (1, pChannel->count(Poco::Message::PRIO_DEBUG, "input timeout"));
}


void TCPReactorServerTest::testInputTimeoutKeepsConnectionWithWaitingData()
{
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.connection().setInputTimeout(Poco::Timespan(0));
	sendAll(c.peer(), "x");
	assertTrue (c.socket().poll(Poco::Timespan(5, 0), Poco::Net::Socket::SELECT_READ));
	c.deliverTimeout();
	assertEqual (0, recorder.closedConnections());

	assertTrue (c.deliverReadable());
	assertTrue (recorder.data() == "x");
	assertEqual (1, recorder.closedConnections());
}


void TCPReactorServerTest::testInputTimeoutEndsSlowSender()
{
	for (const Poco::Timespan& timeout: {Poco::Timespan(0), Poco::Timespan(0, 200000)})
	{
		Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
		LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
		Recorder recorder;
		ServerSocket ss(SocketAddress("127.0.0.1", 0));
		TCPReactorServer server(ss, params(true));
		int callbacks = 0;
		server.setRecvMessageCallback([&callbacks, &timeout](const TcpReactorConnectionPtr& pConnection)
		{
			if (++callbacks == 1) pConnection->setInputTimeout(timeout);
		});
		server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
		server.start();

		StreamSocket client(ss.address());
		const Poco::Clock start;
		const bool ended = sendSlowly(client, Poco::Timespan(0, 20000), Poco::Timespan(10, 0));
		const Poco::Clock::ClockDiff elapsed = start.elapsed();
		server.stop();

		assertTrue (ended);
		assertTrue (elapsed >= timeout.totalMicroseconds());
		assertEqual (1, recorder.closedConnections());
		assertEqual (1, pChannel->messages().size());
		assertEqual (1, pChannel->count(Poco::Message::PRIO_DEBUG, "input timeout"));
	}
}


void TCPReactorServerTest::testNegativeInputTimeoutSetsNoLimit()
{
	Recorder recorder;
	OutputConnection c(recorder, 0);
	c.deliverTimeout();
	assertEqual (0, recorder.closedConnections());

	c.connection().setInputTimeout(Poco::Timespan(0));
	c.connection().setInputTimeout(Poco::Timespan(-1));
	c.deliverTimeout();
	assertEqual (0, recorder.closedConnections());
}


void TCPReactorServerTest::testInputTimeoutRunsFromEndOfKeptOutput()
{
	static constexpr std::chrono::milliseconds INPUT_TIMEOUT {500};
	static constexpr std::chrono::milliseconds PASSED_AFTER {600};
	static constexpr int KEPT_SIZE = 100;
	enum class Drain
	{
		WRITABLE_EVENT,
		WAIT_FOR_SPACE,
		NEXT_SEND
	};
	const std::string data(KEPT_SIZE, 'k');
	for (const Drain drain: {Drain::WRITABLE_EVENT, Drain::WAIT_FOR_SPACE, Drain::NEXT_SEND})
	{
		Recorder recorder;
		ManualReactor reactor;
		StreamSocket socket(new ThrottledSocketImpl(std::string(), false));
		auto& impl = static_cast<ThrottledSocketImpl&>(*socket.impl());
		const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
		record(*pConnection, recorder);
		pConnection->setMaxPendingOutputSize(KEPT_SIZE);
		pConnection->initialize();
		pConnection->send(data);
		pConnection->setInputTimeout(INPUT_TIMEOUT);
		const auto start = std::chrono::steady_clock::now();
		assertTrue (pConnection->hasPendingOutput());

		std::this_thread::sleep_until(start + PASSED_AFTER);
		reactor.onTimeout();
		assertEqual (0, recorder.closedConnections());

		impl.allow(2*KEPT_SIZE);
		if (drain == Drain::WRITABLE_EVENT) reactor.writable(socket);
		else if (drain == Drain::WAIT_FOR_SPACE) pConnection->waitForOutputSpace(1);
		else pConnection->send(data);
		const auto drained = std::chrono::steady_clock::now();
		assertTrue (!pConnection->hasPendingOutput());
		reactor.onTimeout();
		assertEqual (0, recorder.closedConnections());

		std::this_thread::sleep_until(drained + PASSED_AFTER);
		reactor.onTimeout();
		assertEqual (1, recorder.closedConnections());
	}
}


void TCPReactorServerTest::testInputTimeoutSetAgainAfterEmptyRead()
{
	Recorder recorder;
	ManualReactor reactor;
	// Every read finds nothing, as for a part of a TLS record.
	StreamSocket socket(new ThrottledSocketImpl(std::string(), false));
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
	record(*pConnection, recorder);
	pConnection->initialize();

	// The second such read after the limit closes the connection, counted from the last setInputTimeout().
	pConnection->setInputTimeout(Poco::Timespan(0));
	reactor.readable(socket);
	pConnection->setInputTimeout(Poco::Timespan(0));
	reactor.readable(socket);
	assertEqual (0, recorder.closedConnections());
	reactor.readable(socket);
	assertEqual (1, recorder.closedConnections());
}


void TCPReactorServerTest::testInputTimeoutNotWhileSuspendedOrHeld()
{
	for (const bool hold: {false, true})
	{
		Recorder recorder;
		ContinuingConnection c(recorder, hold ? ContinuingConnection::FirstCall::HOLD : ContinuingConnection::FirstCall::SUSPEND, 1);
		c.deliverReadable();
		c.connection().setInputTimeout(Poco::Timespan(0));
		c.deliverTimeout();
		assertEqual (0, recorder.closedConnections());

		if (hold) assertTrue (!c.connection().appendReceivedOrRelease());
		else c.deliverWritable();
		assertEqual (0, recorder.closedConnections());
		c.deliverTimeout();
		assertEqual (1, recorder.closedConnections());
	}
}


void TCPReactorServerTest::testInputTimeoutWhileConnectionsArrive()
{
	static constexpr std::chrono::milliseconds INPUT_TIMEOUT {50};
	static constexpr std::size_t CONNECTIONS = 100;
	// Spreads the connections over several checks of the reactors.
	static constexpr std::chrono::milliseconds CONNECT_INTERVAL {4};
	Recorder recorder;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPServerParams::Ptr pParams = params(true);
	pParams->setUseSelfReactor(false);
	pParams->setMaxThreads(2);
	TCPReactorServer server(ss, pParams);
	server.setAcceptCallback([](const TcpReactorConnectionPtr& pConnection)
	{
		pConnection->setInputTimeout(INPUT_TIMEOUT);
		return true;
	});
	server.setRecvMessageCallback([&recorder](const TcpReactorConnectionPtr& pConnection)
	{
		recorder.received(pConnection);
		pConnection->setInputTimeout(INPUT_TIMEOUT);
	});
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	std::vector<StreamSocket> clients;
	while (clients.size() < CONNECTIONS)
	{
		clients.emplace_back(ss.address());
		if (clients.size() % 2 == 0) sendAll(clients.back(), "x");
		std::this_thread::sleep_for(CONNECT_INTERVAL);
	}
	const bool closed = recorder.waitForCloses(CONNECTIONS);
	server.stop();

	assertTrue (closed);
	assertTrue (recorder.everyCloseOnce());
}


void TCPReactorServerTest::testAcceptorDestroyedInCloseCallback()
{
	// AddressSanitizer reports a use of the acceptor or its connection watch afterwards.
	static constexpr std::chrono::milliseconds CHECK_AFTER {200};
	for (const bool accepting: {false, true})
	{
		Recorder recorder;
		ManualReactor reactor;
		ServerSocket ss(SocketAddress("127.0.0.1", 0));
		auto pAcceptor = std::make_unique<Poco::Net::TCPReactorAcceptor>(ss, reactor, params(true));
		pAcceptor->setAcceptCallback([](const TcpReactorConnectionPtr& pConnection)
		{
			pConnection->setInputTimeout(Poco::Timespan(0));
			return true;
		});
		pAcceptor->setCloseCallback([&recorder, &pAcceptor](const TcpReactorConnectionPtr& pConnection)
		{
			recorder.closed(pConnection);
			pAcceptor.reset();
		});
		const StreamSocket firstPeer(ss.address());
		reactor.readable(ss);
		const StreamSocket secondPeer(ss.address());

		std::this_thread::sleep_for(CHECK_AFTER);
		if (accepting) reactor.readable(ss);
		else reactor.onTimeout();
		assertTrue (pAcceptor == nullptr);
		assertTrue (recorder.closedConnections() > 0);
		assertTrue (recorder.everyCloseOnce());
	}
}


void TCPReactorServerTest::testCloseAfterResponseTimeLimit()
{
	static constexpr std::chrono::milliseconds INPUT_AFTER {2000};
	static constexpr std::chrono::milliseconds SECOND_CALL_AFTER {3000};
	static constexpr std::chrono::milliseconds CLOSED_AFTER {5200};
	const std::string kept("kept");
	Recorder recorder;
	Recorder keepingRecorder;
	OutputConnection c(recorder, 0);
	OutputConnection keeping(keepingRecorder, 0);
	const std::size_t filled = keeping.fill();
	keeping.connection().send(kept);
	assertTrue (keeping.connection().hasPendingOutput());
	keeping.connection().closeAfterResponse();
	c.connection().closeAfterResponse();
	const auto start = std::chrono::steady_clock::now();

	// Input and the end of the kept output start the time again, a second call does not.
	std::this_thread::sleep_until(start + INPUT_AFTER);
	sendAll(c.peer(), "x");
	assertTrue (c.deliverReadable());
	assertEqual (filled + kept.size(), keeping.drain(filled + kept.size()).size());
	const auto restarted = std::chrono::steady_clock::now();
	std::this_thread::sleep_until(start + SECOND_CALL_AFTER);
	c.connection().closeAfterResponse();

	std::this_thread::sleep_until(start + CLOSED_AFTER);
	c.deliverTimeout();
	keeping.deliverTimeout();
	assertEqual (0, recorder.closedConnections());
	assertEqual (0, keepingRecorder.closedConnections());

	std::this_thread::sleep_until(restarted + CLOSED_AFTER);
	c.deliverTimeout();
	keeping.deliverTimeout();
	assertEqual (1, recorder.closedConnections());
	assertEqual (1, keepingRecorder.closedConnections());
}


void TCPReactorServerTest::testCloseAfterResponseMaxTime()
{
	static constexpr std::chrono::seconds MAX_TIME {30};
	static constexpr std::chrono::seconds INPUT_INTERVAL {2};
	static constexpr int INPUTS = 20;
	Recorder recorder;
	Recorder idleRecorder;
	OutputConnection c(recorder, 0);
	OutputConnection idle(idleRecorder, 0);
	const auto start = std::chrono::steady_clock::now();
	c.connection().closeAfterResponse();
	for (int i = 0; i < INPUTS && recorder.closedConnections() == 0; ++i)
	{
		sendAll(c.peer(), "x");
		assertTrue (c.deliverReadable());
		std::this_thread::sleep_for(INPUT_INTERVAL);
		c.deliverTimeout();
	}
	assertEqual (1, recorder.closedConnections());
	assertTrue (std::chrono::steady_clock::now() - start >= MAX_TIME);

	// The time runs from the call: a connection that was idle for longer is not closed at once.
	idle.connection().closeAfterResponse();
	idle.deliverTimeout();
	assertEqual (0, idleRecorder.closedConnections());
}


void TCPReactorServerTest::testExceptionEndsConnectionAfterResponse()
{
	Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
	LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
	Recorder recorder;
	OutputConnection c(recorder, 0);
	const std::string answer("answer");
	c.connection().setRecvMessageCallback([&recorder, &answer](const TcpReactorConnectionPtr& pConnection)
	{
		recorder.received(pConnection);
		pConnection->send(answer);
		pConnection->closeAfterException(std::make_exception_ptr(Poco::Exception("the handler failed")));
	});
	sendAll(c.peer(), "start");
	assertTrue (c.deliverReadable());
	assertTrue (receiveUpTo(c.peer(), answer.size()) == answer);
	assertTrue (endOfData(c.peer()));
	assertEqual (0, recorder.closedConnections());
	assertEqual (1, pChannel->messages().size());
	assertEqual (1, pChannel->count(Poco::Message::PRIO_ERROR, "connection ends: Exception: the handler failed"));

	// What follows is discarded until the peer closes.
	sendAll(c.peer(), "next");
	c.peer().shutdownSend();
	int events = 0;
	while (events < 100 && recorder.closedConnections() == 0 && c.deliverReadable()) ++events;
	assertEqual (1, recorder.closedConnections());
	assertEqual (1, recorder.receives());
	assertTrue (recorder.leftAtClose() == std::vector<std::string>{""});
}


void TCPReactorServerTest::testExceptionClosesConnectionAtOnce()
{
	enum class Case
	{
		FAILED_SEND,
		TLS,
		CLOSED
	};
	for (const Case reason: {Case::FAILED_SEND, Case::TLS, Case::CLOSED})
	{
		Poco::AutoPtr<CollectingChannel> pChannel = new CollectingChannel;
		LoggerGuard loggerGuard(Poco::Logger::get("Poco.Net.TCPReactorServer"), pChannel);
		Recorder recorder;
		ManualReactor reactor;
		StreamSocket socket(reason == Case::FAILED_SEND ? new FailingSocketImpl(FailingSocketImpl::Failure::SEND)
			: new HoldingSocketImpl(std::string(), false, reason == Case::TLS));
		const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, reactor);
		record(*pConnection, recorder);
		pConnection->initialize();
		if (reason == Case::FAILED_SEND) assertTrue (throws<Poco::IOException>([&pConnection] { pConnection->send("x"); }));
		if (reason == Case::CLOSED) pConnection->handleClose();

		pConnection->closeAfterException(std::make_exception_ptr(Poco::TimeoutException("the client did not answer")));
		assertEqual (1, recorder.closedConnections());
		assertTrue (recorder.everyCloseOnce());
		assertTrue (!observes(reactor, pConnection, &TCPReactorServerConnection::onRead));
		assertEqual (1, pChannel->messages().size());
		const auto priority = reason == Case::TLS ? Poco::Message::PRIO_ERROR : Poco::Message::PRIO_DEBUG;
		assertEqual (1, pChannel->count(priority, "connection closed: Timeout: the client did not answer"));
	}
}


void TCPReactorServerTest::testExceptionAfterEndOfInputWithKeptOutput()
{
	static constexpr int SIZE = 100;
	static constexpr int PARTS = 2;
	const std::string data(SIZE, 'd');
	for (const bool answered: {true, false})
	{
		Recorder recorder;
		ContinuingConnection c(recorder, ContinuingConnection::FirstCall::SEND_AND_SUSPEND, PARTS);
		c.deliverReadable(PARTS + 1);
		assertTrue (!c.readableObserved());
		assertEqual (0, recorder.closedConnections());

		c.connection().setRecvMessageCallback([&recorder, &data, answered](const TcpReactorConnectionPtr& pConnection)
		{
			recorder.received(pConnection);
			if (answered) pConnection->send(data);
			pConnection->closeAfterException(std::make_exception_ptr(Poco::Exception("the handler failed")));
		});
		c.allowKeptOutput();
		c.deliverWritable();
		assertEqual (1, recorder.receives());
		assertEqual (answered ? 0 : 1, recorder.closedConnections());
		if (answered)
		{
			c.socketImpl().allow(SIZE);
			c.deliverWritable();
			assertTrue (c.socketImpl().taken().ends_with(data));
		}
		assertEqual (1, recorder.closedConnections());
		assertTrue (recorder.everyCloseOnce());
		assertTrue (!c.writableObserved());
	}
}


void TCPReactorServerTest::testCallbackThrowsAfterPassingBufferOn()
{
	const std::string answer("answer of the holder");
	Recorder recorder;
	Poco::Event closed;
	Poco::Thread holder;
	JoinGuard joinGuard(holder);
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(false));
	server.setRecvMessageCallback([&answer, &closed, &holder](const TcpReactorConnectionPtr& pConnection)
	{
		pConnection->holdBuffer();
		holder.startFunc([&answer, &closed, pConnection]
		{
			// The exception of the callback has closed the connection by then.
			if (closed.tryWait(10000)) pConnection->send(answer);
			pConnection->closeAfterResponse();
		});
		throw Poco::Exception("the callback failed");
	});
	server.setCloseCallback([&recorder, &closed](const TcpReactorConnectionPtr& pConnection)
	{
		recorder.closed(pConnection);
		closed.set();
	});
	server.start();

	StreamSocket client(ss.address());
	client.setReceiveTimeout(Poco::Timespan(10, 0));
	sendAll(client, "start");
	const std::string received = receiveUpTo(client, answer.size());
	const bool ended = endOfData(client);
	holder.join();
	server.stop();

	assertTrue (received == answer);
	assertTrue (ended);
	assertEqual (1, recorder.closedConnections());
	assertTrue (recorder.everyCloseOnce());
}


void TCPReactorServerTest::testHolderFailsWhileCallbackThrows()
{
	Recorder recorder;
	// Relaxed: an ordering would hide a data race of the two threads from ThreadSanitizer.
	std::atomic<bool> sendFailed {false};
	Poco::Thread holder;
	JoinGuard joinGuard(holder);
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	TCPReactorServer server(ss, params(false));
	server.setRecvMessageCallback([&sendFailed, &holder](const TcpReactorConnectionPtr& pConnection)
	{
		pConnection->holdBuffer();
		holder.startFunc([&sendFailed, pConnection]
		{
			StreamSocket socket = pConnection->socket();
			socket.shutdownSend();
			const bool failed = throws<Poco::IOException>([&pConnection] { pConnection->send("x"); });
			sendFailed.store(failed, std::memory_order_relaxed);
			pConnection->closeAfterException(std::make_exception_ptr(Poco::Exception("the holder failed")));
		});
		CppUnit::waitForCondition([&sendFailed] { return sendFailed.load(std::memory_order_relaxed); }, 10000, 1);
		throw Poco::Exception("the callback failed");
	});
	server.setCloseCallback([&recorder](const TcpReactorConnectionPtr& pConnection) { recorder.closed(pConnection); });
	server.start();

	StreamSocket client(ss.address());
	sendAll(client, "start");
	const bool closed = recorder.waitForCloses(1);
	holder.join();
	server.stop();

	assertTrue (sendFailed);
	assertTrue (closed);
	assertTrue (recorder.everyCloseOnce());
}


void TCPReactorServerTest::closesStalledOutputOnBusyReactor(bool workerReactors)
{
	static constexpr std::chrono::seconds MAX_TICKING {30};
	KeepingServer server(64*1024, workerReactors);
	StreamSocket peer = connectSmall(server.address());
	StreamSocket ticking(server.address());
	std::atomic<bool> stopTicking {false};
	std::atomic<std::size_t> ticksSent {0};
	Poco::Thread ticker;
	JoinGuard joinGuard(ticker);
	// Sends a byte every 10 ms until it is stopped or the server closes the connection.
	ticker.startFunc([&ticking, &stopTicking, &ticksSent]
	{
		const auto start = std::chrono::steady_clock::now();
		try
		{
			while (!stopTicking && elapsedSince(start) < MAX_TICKING)
			{
				if (ticking.sendBytes("t", 1) == 1) ++ticksSent;
				std::this_thread::sleep_for(std::chrono::milliseconds(10));
			}
		}
		catch (const Poco::Exception&)
		{
			// the server has closed the connection
		}
	});
	sendAll(peer, "start");
	const bool kept = server.waitKept();
	const bool closedInTime = server.waitKeepingClosed(std::chrono::seconds(10));
	const std::size_t countedAtClose = server.counted();
	const bool stillArriving = CppUnit::waitForCondition([&server, countedAtClose] { return server.counted() > countedAtClose; }, 10000);
	stopTicking = true;
	ticker.join();
	const bool allArrived = CppUnit::waitForCondition([&server, &ticksSent] { return server.counted() == ticksSent; }, 10000);

	assertTrue (kept);
	assertTrue (closedInTime);
	assertTrue (stillArriving);
	assertTrue (allArrived);
	assertTrue (server.othersClosed() == 0);
}


void TCPReactorServerTest::closesStalledOutputOnIdleReactor(bool file)
{
	static constexpr std::streamsize FILE_SIZE = 1024*1024;
	Poco::TemporaryFile keptFile;
	if (file) writeFile(keptFile.path(), pattern(FILE_SIZE));
	OutputKeeper keeper;
	Poco::Event closed;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket peer = connectSmall(ss.address());
	StreamSocket socket = ss.acceptConnection();
	socket.setSendBufferSize(SMALL_BUFFER);
	socket.setSendTimeout(Poco::Timespan(1, 0));
	socket.setBlocking(false);
	Poco::Net::ScopedSocketReactor reactor;
	const auto pConnection = std::make_shared<TCPReactorServerConnection>(socket, *reactor);
	pConnection->setMaxPendingOutputSize(0);
	pConnection->setRecvMessageCallback([&keeper, &keptFile, file](const TcpReactorConnectionPtr& pConn)
	{
		keeper.keep(pConn, [&keptFile, &pConn, file]
		{
			if (!file) pConn->send(std::string(64*1024, 'k'));
			else if (pConn->sendFile(openFile(keptFile.path()), keptFile.path(), FILE_SIZE) != FILE_SIZE)
			{
				throw Poco::IllegalStateException("a part of the file is not kept");
			}
		});
	});
	pConnection->setCloseCallback([&closed](const TcpReactorConnectionPtr&) { closed.set(); });
	pConnection->initialize();

	sendAll(peer, "start");
	const bool kept = keeper.waitKept();
	const bool closedInTime = closed.tryWait(10000);

	assertTrue (kept);
	assertTrue (closedInTime);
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
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseCallbackThrows);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseRemovesAllObservers);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCallbackCloses);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testNoDelay);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseAfterResponseDiscardsUntilClose);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseAfterResponseIgnoresNotConnected);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseAfterResponseDiscardLimit);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendCallsAgainWhenWritable);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendKeepsReceivedData);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendJoinsSmallReads);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseAfterResponseDropsReceivedParts);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testClosedInAcceptCallback);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendedConnectionReset);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendedConnectionResetInReactor);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testResetDuringRegistration);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendedConnectionPendingLimit);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHoldAndGiveBackBuffer);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testDiscardLimitAfterResponseFromHolderThread);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHeldBufferLimitOnAppend);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHeldBufferLimitReportedOnce);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHeldBufferAppendWithinLimit);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHeldBufferAppendsInParts);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHeldBufferJoinsSmallReads);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSendKeepsOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSendAboveLimitIsRefused);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testWaitForOutputSpaceReturnsAtOnce);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testWaitForOutputSpaceTimesOut);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testWaitForOutputSpaceWhilePeerReads);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testWaitForOutputSpaceBehindFile);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testWaitForOutputSpaceRefused);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSendAfterFailedSend);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSendAfterClose);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testBlockingSendAfterClose);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSendFileKeepsRegion);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testFileIsSentInParts);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testDrainErrorClosesOnce);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testResetWithKeptOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHandleCloseDiscardsOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testDetachSendsKeptOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testDetachSendsLargeFile);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testDetachSendsFileKeptFirst);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testDetachTimesOut);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testDetachTimesOutWithFile);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testDetachAfterFailedSend);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testMaxReadsPerEvent);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testContinuesInParts);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testEndOfInputWhileContinuing);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testStalledWhileContinuing);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testStalledWhileContinuingWithConnectionWatch);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testQueueEmptiedBySend);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testReadsWhileContinuing);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testEndOfInputWhileHeld);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testOutputSentCallback);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testOutputSentCallbackSendsStream);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testOutputSentCallbackNotAfterResponse);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testOutputSentCallbackBeforeSuspendedInput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testOutputSentCallbackAtEndOfInput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testOutputSentCallbackCloses);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testOutputSentCallbackNotAfterFailedSend);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testOutputSentCallbackThrows);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testOutputSentCallbackAfterHold);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testStalledBeforeOutputSentCallback);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHoldBufferWithKeptOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSmallSendsWhileKept);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testLargeSendWhileKept);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testEmptySend);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSendFreesSpaceBeforeRefusal);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSendFileShorterThanCount);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseAfterResponseSendsOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseAfterResponseWithHalfClose);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testEndOfInputSendsOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testEndOfInputWhileSuspended);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testResetAfterHalfCloseWithKeptOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCallbackExceptionSendsKeptOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testReceiveErrorDiscardsKeptOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCallbackExceptionAfterFailedSend);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCallbackTimeoutIsLoggedAsError);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCallbackResetIsLoggedAsError);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCallbackThrowsAfterClose);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testAddressQueryAfterResetIsNoError);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCallbackThrowsOnError);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendedCallbackException);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSuspendAfterEndOfInputCloses);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHandleCloseResetsAfterResponse);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testStalledOutputClosedOnBusyReactor);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testStalledOutputClosedOnWorkerReactor);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testStalledOutputClosedOnIdleReactor);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testStalledFileOutputClosedOnIdleReactor);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSlowProgressKeepsConnection);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testOutputWithoutSendTimeoutDoesNotStall);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testLaterSendTimeoutAppliesToNextOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testConnectionWatchKeepsEntriesAfterDrain);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testAcceptorStopRemovesTimeoutHandler);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHeldReactorKeepsReadingConnection);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testAcceptsDoNotHideStall);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testWritableConnectionClosesStalledOne);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testAcceptorSetsOutputLimit);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testInputTimeoutClosesIdleConnection);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testInputTimeoutKeepsConnectionWithWaitingData);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testInputTimeoutEndsSlowSender);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testNegativeInputTimeoutSetsNoLimit);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testInputTimeoutRunsFromEndOfKeptOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testInputTimeoutSetAgainAfterEmptyRead);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testInputTimeoutNotWhileSuspendedOrHeld);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testInputTimeoutWhileConnectionsArrive);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testAcceptorDestroyedInCloseCallback);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCloseAfterResponseTimeLimit);
	CppUnit_addLongTest(pSuite, TCPReactorServerTest, testCloseAfterResponseMaxTime);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testExceptionEndsConnectionAfterResponse);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testExceptionClosesConnectionAtOnce);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testExceptionAfterEndOfInputWithKeptOutput);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testCallbackThrowsAfterPassingBufferOn);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testHolderFailsWhileCallbackThrows);

	// Only Linux tells how much a peer took while the socket is not writable.
#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_ANDROID
	CppUnit_addTest(pSuite, TCPReactorServerTest, testWaitForOutputSpaceWhilePeerReadsSlowly);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSlowReaderKeepsConnection);
	CppUnit_addTest(pSuite, TCPReactorServerTest, testSlowReaderBeforeOutputSentCallback);
#endif

	return pSuite;
}
