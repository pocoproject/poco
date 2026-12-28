//
// SocketTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SocketTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "EchoServer.h"
#include "JoinGuard.h"
#include "Throws.h"
#include "WriteFile.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/SocketDefs.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/StreamSocketImpl.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/DatagramSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/SocketImpl.h"
#include "Poco/Net/StreamSocketImpl.h"
#include "Poco/Net/TCPServerConnection.h"
#include "Poco/Net/TCPServerConnectionFactory.h"
#include "Poco/Net/TCPServer.h"
#include "Poco/Net/NetException.h"
#include "Poco/AutoPtr.h"
#include "Poco/Exception.h"
#include "Poco/Timespan.h"
#include "Poco/Stopwatch.h"
#include "Poco/Buffer.h"
#include "Poco/FIFOBuffer.h"
#include "Poco/Delegate.h"
#include "Poco/File.h"
#include "Poco/TemporaryFile.h"
#include "Poco/FileStream.h"
#include "Poco/Path.h"
#include "Poco/Thread.h"
#include "Poco/Event.h"
#include "Poco/Clock.h"
#include "Poco/Runnable.h"
#include <iostream>
#include <functional>
#include <algorithm>
#include <array>
#include <atomic>
#include <concepts>
#include <cstddef>
#include <cstring>
#include <type_traits>
#include <utility>
#include <vector>
#if defined(POCO_OS_FAMILY_UNIX)
#include "InterruptingSignal.h"
#include <csignal>
#include <pthread.h>
#include <sys/resource.h>
#include <unistd.h>
#endif


using Poco::Net::Socket;
using Poco::Net::StreamSocket;
using Poco::Net::StreamSocketImpl;
using Poco::Net::ServerSocket;
using Poco::Net::DatagramSocket;
using Poco::Net::SocketAddress;
using Poco::Net::IPAddress;
using Poco::Net::SocketImpl;
using Poco::Net::StreamSocketImpl;
using Poco::Net::NetException;
using Poco::Net::ConnectionAbortedException;
using Poco::Net::ConnectionRefusedException;
using Poco::Net::ConnectionResetException;
using Poco::Net::InvalidSocketException;
using Poco::Net::TCPServerConnection;
using Poco::Net::TCPServerConnectionFactoryImpl;
using Poco::Net::TCPServer;
using Poco::Timespan;
using Poco::Stopwatch;
using Poco::TimeoutException;
using Poco::InvalidArgumentException;
using Poco::Buffer;
using Poco::FIFOBuffer;
using Poco::Path;
using Poco::File;
using Poco::delegate;


namespace
{
#if defined(POCO_OS_FAMILY_UNIX)
	class PipeSignalCounter
		/// Lets SIGPIPE through to the calling thread and counts it
		/// while the object lives.
	{
	public:
		PipeSignalCounter()
		{
			struct sigaction action = {};
			action.sa_handler = [](int) { _count = _count + 1; };
			sigemptyset(&action.sa_mask);
			sigaction(SIGPIPE, &action, &_savedAction);

			sigset_t pipeSignal;
			sigemptyset(&pipeSignal);
			sigaddset(&pipeSignal, SIGPIPE);
			pthread_sigmask(SIG_UNBLOCK, &pipeSignal, &_savedMask);

			// a signal that was already pending does not count
			_count = 0;
		}

		~PipeSignalCounter()
		{
			pthread_sigmask(SIG_SETMASK, &_savedMask, nullptr);
			sigaction(SIGPIPE, &_savedAction, nullptr);
		}

		[[nodiscard]] int count() const
		{
			return _count;
		}

	private:
		inline static volatile std::sig_atomic_t _count = 0;
		struct sigaction _savedAction;
		sigset_t _savedMask;
	};

	class Interrupter: public Poco::Runnable
		/// Sends a signal to a thread every 50 milliseconds, to interrupt
		/// its blocking system calls, until it is stopped or three seconds
		/// have passed. Counts the signals.
	{
	public:
		explicit Interrupter(pthread_t target):
			_target(target)
		{
		}

		void stop()
		{
			_stop.set();
		}

		[[nodiscard]] int count() const
		{
			return _count;
		}

		void run() override
		{
			for (int i = 0; i < 60 && !_stop.tryWait(50); i++)
			{
				pthread_kill(_target, SIGUSR1);
				++_count;
			}
		}

	private:
		pthread_t _target;
		Poco::Event _stop;
		std::atomic<int> _count {0};
	};

	bool timesOutWhileInterrupted(const std::function<void()>& blockingCall, Timespan& elapsed)
		/// Runs the call while signals interrupt the calling thread.
		/// Returns true if the call ended with a TimeoutException; stores
		/// the time the call took in elapsed.
	{
		InterruptingSignal signal;
		Interrupter interrupter(pthread_self());
		Poco::Thread interrupterThread;
		interrupterThread.start(interrupter);

		bool timedOut = false;
		Poco::Clock start;
		try
		{
			blockingCall();
		}
		catch (TimeoutException&)
		{
			timedOut = true;
		}
		catch (Poco::Exception&)
		{
		}
		elapsed = start.elapsed();

		interrupter.stop();
		interrupterThread.join();
		return timedOut;
	}

	class NoFreeDescriptor
		/// Uses up the file descriptors of the process for the
		/// lifetime of the object, with duplicates of the given one.
	{
	public:
		explicit NoFreeDescriptor(int descriptor)
		{
			// a low limit keeps the number of duplicates small
			getrlimit(RLIMIT_NOFILE, &_previous);
			struct rlimit lowered = _previous;
			lowered.rlim_cur = std::min<rlim_t>(_previous.rlim_cur, 256);
			setrlimit(RLIMIT_NOFILE, &lowered);

			for (int fd = ::dup(descriptor); fd >= 0; fd = ::dup(descriptor))
			{
				_duplicates.push_back(fd);
			}
		}

		~NoFreeDescriptor()
		{
			for (int fd: _duplicates)
			{
				::close(fd);
			}
			setrlimit(RLIMIT_NOFILE, &_previous);
		}

	private:
		struct rlimit _previous;
		std::vector<int> _duplicates;
	};
#endif

	class CopyToStringConnection: public TCPServerConnection
	{
	public:
		explicit CopyToStringConnection(const StreamSocket& s):
			TCPServerConnection(s)
		{
		}

		void run() override
		{
			{
				Poco::FastMutex::ScopedLock lock(_mutex);
				_data.clear();
			}
			StreamSocket& ss = socket();
			try
			{
				char buffer[256];
				int n = ss.receiveBytes(buffer, sizeof(buffer));
				while (n > 0)
				{
					{
						Poco::FastMutex::ScopedLock lock(_mutex);
						_data.append(buffer, n);
					}
					n = ss.receiveBytes(buffer, sizeof(buffer));
				}
			}
			catch (Poco::Exception& exc)
			{
				std::cerr << "CopyToStringConnection: " << exc.displayText() << std::endl;
			}
		}

		static const std::string data()
		{
			Poco::FastMutex::ScopedLock lock(_mutex);
			return _data;
		}

	private:
		static Poco::FastMutex _mutex;
		static std::string _data;
	};

	Poco::FastMutex CopyToStringConnection::_mutex;
	std::string CopyToStringConnection::_data;

	bool isInheritedByChildProcess(const Socket& socket)
	{
#if defined(POCO_OS_FAMILY_WINDOWS)
		DWORD flags = 0;
		if (GetHandleInformation(reinterpret_cast<HANDLE>(socket.impl()->sockfd()), &flags) == 0)
			throw Poco::SystemException("GetHandleInformation");
		return (flags & HANDLE_FLAG_INHERIT) != 0;
#else
		int flags = ::fcntl(socket.impl()->sockfd(), F_GETFD);
		if (flags == -1)
			throw Poco::SystemException("fcntl(F_GETFD)");
		return (flags & FD_CLOEXEC) == 0;
#endif
	}

	class SocketErrorReporter: public SocketImpl
		/// Makes the protected static SocketImpl::error() callable from the tests.
	{
	public:
		using SocketImpl::error;

		SocketErrorReporter() = delete;

	protected:
		~SocketErrorReporter() override = default;
	};

	class FailedSecureSocketImpl: public StreamSocketImpl
		/// A blocking secure socket that sends nothing, as after an error of its connection.
	{
	public:
		using StreamSocketImpl::sendBytes;

		int sendBytes(const void* buffer, int length, int flags) override;
		[[nodiscard]] bool secure() const override;

	protected:
		~FailedSecureSocketImpl() override = default;
	};

	int FailedSecureSocketImpl::sendBytes(const void*, int, int)
	{
		return 0;
	}

	bool FailedSecureSocketImpl::secure() const
	{
		return true;
	}

	class ImplChecker: public Socket
		/// Makes the protected templates of Socket callable from the tests.
	{
	public:
		using Socket::checkImpl;
		using Socket::moveChecked;

		ImplChecker() = delete;
	};

	class PrivatelyDerivedImpl: private SocketImpl
	{
	};

	template <typename T>
	concept IsCheckedImpl = requires (const Socket& socket) { ImplChecker::checkImpl<T>(socket); };

	static_assert(IsCheckedImpl<StreamSocketImpl>);
	static_assert(!IsCheckedImpl<StreamSocket>);
	static_assert(!IsCheckedImpl<PrivatelyDerivedImpl>);

	template <typename T>
	concept IsMovedImpl = requires (Socket&& socket) { ImplChecker::moveChecked<T>(std::move(socket)); };

	static_assert(IsMovedImpl<StreamSocketImpl>);
	static_assert(!IsMovedImpl<StreamSocket>);
	static_assert(!IsMovedImpl<PrivatelyDerivedImpl>);

	[[nodiscard]] bool echoes(StreamSocket& client, StreamSocket& peer)
		/// Returns true if a byte sent on each end arrives at the other end.
	{
		try
		{
			char c = 0;
			return client.sendBytes("a", 1) == 1 && peer.receiveBytes(&c, 1) == 1 && c == 'a' &&
				peer.sendBytes("b", 1) == 1 && client.receiveBytes(&c, 1) == 1 && c == 'b';
		}
		catch (Poco::Exception&)
		{
			return false;
		}
	}

	[[nodiscard]] bool openConnection(ServerSocket& listener, StreamSocket& client, StreamSocket& peer)
		/// Returns false if a step fails; each has a timeout, so that a socket shut down
		/// by mistake fails the test instead of blocking it.
	{
		const Timespan timeout(5, 0);
		try
		{
			client.connect(listener.address(), timeout);
			if (!listener.poll(timeout, Socket::SELECT_READ)) return false;
			peer = listener.acceptConnection();
			client.setReceiveTimeout(timeout);
			peer.setReceiveTimeout(timeout);
			// a close that resets the connection leaves no port in TIME_WAIT
			client.setLinger(true, 0);
			peer.setLinger(true, 0);
			return true;
		}
		catch (Poco::Exception&)
		{
			return false;
		}
	}

	struct AbortedCall
		/// How a call ended whose connection another thread aborted.
	{
		bool ended = false;
			/// The call ended within a second.
		bool timedOut = false;
			/// The call threw a TimeoutException.
		Timespan abortTime;
			/// The time the abort took.
	};

	constexpr std::array<long, 4> ABORT_DELAYS{0, 1, 5, 50};
		/// The time in milliseconds between a call and the abort: an abort
		/// ends the call also when it meets its beginning.

	[[nodiscard]] AbortedCall abortDuring(StreamSocket& socket, const std::function<void()>& call, long delay)
		/// Runs a call that waits on the socket on another thread, and
		/// aborts the connection after that many milliseconds.
	{
		AbortedCall result;
		Poco::Event calling;
		Poco::Thread caller;
		caller.startFunc([&call, &calling, &result]()
		{
			calling.set();
			try
			{
				call();
			}
			catch (TimeoutException&)
			{
				result.timedOut = true;
			}
			catch (Poco::Exception&)
			{
			}
		});
		calling.wait();
		if (delay > 0) Poco::Thread::sleep(delay);

		const Poco::Clock start;
		socket.impl()->abortConnection();
		result.abortTime = start.elapsed();
		result.ended = caller.tryJoin(1000);
		caller.join();
		return result;
	}

	[[nodiscard]] bool abortUntilEnded(Socket& socket, Poco::Thread& caller, const std::function<void()>& release = {})
		/// Aborts the connection every 10 milliseconds until the call of the
		/// thread has ended, as an abort before the call ends nothing.
		/// Returns false if the call did not end within a second; then
		/// release ends a call that has no timeout.
	{
		const Poco::Clock start;
		bool ended = false;
		while (!ended && !start.isElapsed(1000000))
		{
			socket.impl()->abortConnection();
			ended = caller.tryJoin(10);
		}
		if (!ended && release != nullptr) release();
		caller.join();
		return ended;
	}

	[[nodiscard]] bool fillBacklog(const ServerSocket& listener, std::vector<StreamSocket>& backlog)
		/// Connects until the backlog of the listening socket is full: the
		/// next connect gets no answer. Returns false if every connect gets
		/// one: a system may reset those that are too many (seen on macOS 27).
	{
		constexpr std::size_t MAX_BACKLOG = 64;
		bool full = false;
		while (!full && backlog.size() < MAX_BACKLOG)
		{
			StreamSocket ss;
			try
			{
				ss.connect(listener.address(), Timespan(0, 200000));
				backlog.push_back(ss);
			}
			catch (TimeoutException&)
			{
				full = true;
			}
			catch (ConnectionResetException&)
			{
				break;
			}
		}
		if (!full) std::cout << "Every connect gets an answer, test skipped." << std::endl;
		return full;
	}

#if defined(POCO_OS_FAMILY_UNIX)
	[[nodiscard]] bool openSmallConnection(StreamSocket& client, StreamSocket& peer)
		/// As openConnection(), with buffers of 8 KB: a long send waits for the reader.
	{
		ServerSocket server(SocketAddress("127.0.0.1", 0));
		// the accepted peer inherits the receive buffer
		server.setReceiveBufferSize(8192);
		client = StreamSocket(IPAddress::IPv4);
		client.setSendBufferSize(8192);
		return openConnection(server, client, peer);
	}
#endif

	[[nodiscard]] std::string patternedContent(std::size_t size)
		/// Returns data in which a lost, repeated or misplaced part is noticed.
	{
		std::string content(size, '\0');
		for (std::size_t i = 0; i < content.size(); ++i)
		{
			content[i] = static_cast<char>(i % 251);
		}
		return content;
	}

	[[nodiscard]] std::string receiveAll(StreamSocket& socket)
		/// Returns what arrives until the other end shuts down its sending
		/// side or a receive fails.
	{
		std::string received;
		try
		{
			char buffer[8192];
			int n = socket.receiveBytes(buffer, sizeof(buffer));
			while (n > 0)
			{
				received.append(buffer, n);
				n = socket.receiveBytes(buffer, sizeof(buffer));
			}
		}
		catch (Poco::Exception&)
		{
		}
		return received;
	}

	[[nodiscard]] bool raceShutdownAndClose(std::vector<StreamSocket>& published, Poco::FastMutex& mutex, std::size_t index, int connections)
		/// Shuts down the connection another thread published while closing its own, so
		/// that a shutdown meets a close; returns false if a connection carries no data.
	{
		ServerSocket listener(SocketAddress("127.0.0.1", 0));
		for (int i = 0; i < connections; ++i)
		{
			StreamSocket client;
			StreamSocket peer;
			if (!openConnection(listener, client, peer) || !echoes(client, peer)) return false;

			StreamSocket other;
			{
				Poco::FastMutex::ScopedLock lock(mutex);
				published[index] = client;
				other = published[(index + 1) % published.size()];
			}
			try
			{
				other.shutdown();
			}
			catch (Poco::Exception&)
			{
				// closed by the other thread already
			}
			client.close();
			peer.close();
		}
		return true;
	}


	[[nodiscard]] bool throwsInvalidSocket(const std::function<void()>& call)
		/// Returns true if the call throws an InvalidSocketException.
	{
		try
		{
			call();
		}
		catch (InvalidSocketException&)
		{
			return true;
		}
		return false;
	}


	class DescriptorSocket: public StreamSocket
		/// Makes the protected Socket::sockfd() callable from the tests.
	{
	public:
		using Socket::sockfd;

		explicit DescriptorSocket(const SocketAddress& address);
		DescriptorSocket() = delete;
		~DescriptorSocket() override = default;
	};


	DescriptorSocket::DescriptorSocket(const SocketAddress& address):
		StreamSocket(address)
	{
	}


	class Conn
		/// Holds a socket with defaulted move operations and closes it in its destructor.
	{
	public:
		explicit Conn(const StreamSocket& s);
		Conn() = delete;
		Conn(const Conn&) = delete;
		Conn(Conn&&) noexcept = default;
		~Conn();
		Conn& operator = (const Conn&) = delete;
		Conn& operator = (Conn&&) noexcept = default;
		[[nodiscard]] StreamSocket socket() const;

	private:
		StreamSocket _socket;
	};


	Conn::Conn(const StreamSocket& s):
		_socket(s)
	{
	}


	Conn::~Conn()
	{
		_socket.close();
	}


	StreamSocket Conn::socket() const
	{
		return _socket;
	}


	class PlainSocket: public StreamSocket
		/// Declares a destructor and no move operations.
	{
	public:
		PlainSocket() = default;
		~PlainSocket() override = default;
	};


	class MovableSocket: public StreamSocket
		/// Declares defaulted copy and move operations.
	{
	public:
		MovableSocket() = default;
		MovableSocket(const MovableSocket& socket) = default;
		MovableSocket(MovableSocket&& socket) noexcept = default;
		~MovableSocket() override = default;
		MovableSocket& operator = (const MovableSocket& socket) = default;
		MovableSocket& operator = (MovableSocket&& socket) noexcept = default;
	};
}


SocketTest::SocketTest(const std::string& name): CppUnit::TestCase(name)
{
}


SocketTest::~SocketTest() = default;


void SocketTest::testEcho()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	int n = ss.sendBytes("hello", 5);
	assertTrue (n == 5);
	char buffer[256];
	n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");
	ss.close();
}


void SocketTest::testPeek()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	int n = ss.sendBytes("hello, world!", 13);
	assertTrue (n == 13);
	char buffer[256];
	n = ss.receiveBytes(buffer, 5, MSG_PEEK);
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");
	n = ss.receiveBytes(buffer, sizeof(buffer), MSG_PEEK);
	assertTrue (n == 13);
	assertTrue (std::string(buffer, n) == "hello, world!");
	n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 13);
	assertTrue (std::string(buffer, n) == "hello, world!");
	ss.close();
}


void SocketTest::testMoveSocket()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	Socket a;
	{
		const StreamSocket ss(server.address());
		a = ss;
	}
	StreamSocket peer = server.acceptConnection();
	const SocketImpl* pImpl = a.impl();
	Socket b(std::move(a));
	assertTrue (a.isNull());
	assertTrue (b.impl() == pImpl);
	assertTrue (pImpl->referenceCount() == 1);
	assertTrue (b.peerAddress() == peer.address());

	Socket c;
	{
		const StreamSocket ss(server.address());
		c = ss;
	}
	StreamSocket otherPeer = server.acceptConnection();
	otherPeer.setReceiveTimeout(Timespan(5, 0));
	c = std::move(b);
	assertTrue (c.impl() == pImpl);
	assertTrue (b.isNull()); // NOLINT(bugprone-use-after-move)
	assertTrue (pImpl->referenceCount() == 1);
	char ch = 0;
	assertTrue (otherPeer.receiveBytes(&ch, 1) == 0);

	Socket& self = c;
	c = std::move(self);
	assertTrue (c.impl() == pImpl);
	assertTrue (pImpl->referenceCount() == 1);

	const Socket copy(a); // NOLINT(bugprone-use-after-move)
	assertTrue (copy.isNull());
	a = c;
	assertTrue (a.impl() == pImpl);
	assertTrue (pImpl->referenceCount() == 2);
}


void SocketTest::testMoveStreamSocket()
{
	static_assert(std::is_nothrow_copy_constructible_v<Socket> && std::is_nothrow_copy_assignable_v<Socket>);
	static_assert(std::is_nothrow_move_constructible_v<Socket> && std::is_nothrow_move_assignable_v<Socket>);
	static_assert(std::is_nothrow_copy_constructible_v<StreamSocket> && std::is_nothrow_copy_assignable_v<StreamSocket>);
	static_assert(std::is_nothrow_move_constructible_v<StreamSocket> && std::is_nothrow_move_assignable_v<StreamSocket>);
	static_assert(std::is_nothrow_copy_constructible_v<ServerSocket> && std::is_nothrow_copy_assignable_v<ServerSocket>);
	static_assert(std::is_nothrow_move_constructible_v<ServerSocket> && std::is_nothrow_move_assignable_v<ServerSocket>);

	EchoServer echoServer;
	StreamSocket ss0 = StreamSocket();
	ss0.connect(SocketAddress("127.0.0.1", echoServer.port()));
	const SocketImpl* pImpl = ss0.impl();
	StreamSocket ss(std::move(ss0));
	assertTrue (ss0.isNull());
	assertTrue (ss.impl() == pImpl);
	assertTrue (pImpl->referenceCount() == 1);

	char buffer[256];
	std::memset(buffer, 0, sizeof(buffer));
	int n = ss.sendBytes("hello", 5);
	assertTrue (n == 5);
	n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket target(server.address());
	StreamSocket peer = server.acceptConnection();
	peer.setReceiveTimeout(Timespan(5, 0));
	target = std::move(ss);
	assertTrue (target.impl() == pImpl);
	assertTrue (ss.isNull()); // NOLINT(bugprone-use-after-move)
	assertTrue (pImpl->referenceCount() == 1);
	char c = 0;
	assertTrue (peer.receiveBytes(&c, 1) == 0);

	StreamSocket& alias = target;
	target = std::move(alias);
	assertTrue (target.impl() == pImpl);
	assertTrue (pImpl->referenceCount() == 1);

	const StreamSocket copy(ss0); // NOLINT(bugprone-use-after-move)
	assertTrue (copy.isNull());
	ss0 = target;
	assertTrue (ss0.impl() == pImpl);
	assertTrue (pImpl->referenceCount() == 2);

	StreamSocket a;
	StreamSocket b;
	const StreamSocket keep(a);
	a = b;
	assertTrue (keep.impl()->referenceCount() == 1);
	assertTrue (a.impl() == b.impl());
	assertTrue (b.impl()->referenceCount() == 2);
	const StreamSocket& self = a;
	a = self;
	assertTrue (a.impl()->referenceCount() == 2);
}


void SocketTest::testMoveServerSocket()
{
	ServerSocket source(SocketAddress("127.0.0.1", 0));
	const SocketImpl* pImpl = source.impl();
	ServerSocket server(std::move(source));
	assertTrue (server.impl() == pImpl);
	assertTrue (source.isNull()); // NOLINT(bugprone-use-after-move)
	assertTrue (throwsInvalidSocket([&]() { source.acceptConnection(); }));

	ServerSocket target(SocketAddress("127.0.0.1", 0));
	target = std::move(server);
	assertTrue (target.impl() == pImpl);
	assertTrue (server.isNull()); // NOLINT(bugprone-use-after-move)

	Socket socket = ServerSocket(SocketAddress("127.0.0.1", 0));
	const SocketImpl* pSocketImpl = socket.impl();
	ServerSocket converted(std::move(socket));
	assertTrue (converted.impl() == pSocketImpl);
	assertTrue (socket.isNull()); // NOLINT(bugprone-use-after-move)
	StreamSocket stream(SocketAddress::IPv4);
	try
	{
		const ServerSocket incompatible(std::move(stream));
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (stream.isNull());
	const ServerSocket withoutImpl(std::move(socket));
	assertTrue (withoutImpl.isNull());

	try
	{
		converted = std::move(stream);
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (stream.isNull());
	assertTrue (converted.impl() == pSocketImpl);
	converted = std::move(socket);
	assertTrue (converted.isNull());
	Socket other = ServerSocket(SocketAddress("127.0.0.1", 0));
	const SocketImpl* pOtherImpl = other.impl();
	converted = std::move(other);
	assertTrue (converted.impl() == pOtherImpl);
	assertTrue (other.isNull()); // NOLINT(bugprone-use-after-move)
}


void SocketTest::testMovedFromSocketThrows()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	const StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();
	Socket s(ss);
	const Socket destination(std::move(s));
	assertTrue (s.isNull());
	assertTrue (destination.peerAddress() == peer.address());

	try
	{
		static_cast<void>(s.impl()); // NOLINT(bugprone-use-after-move)
		fail("must throw");
	}
	catch (InvalidSocketException& exc)
	{
		assertMessageEqual ("the socket has no SocketImpl", exc.message());
	}
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.type()); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.isStream()); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.isDatagram()); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.isRaw()); }));
	assertTrue (throwsInvalidSocket([&]() { s.poll(Timespan(0, 0), Socket::SELECT_READ); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.available()); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.getError()); }));
	assertTrue (throwsInvalidSocket([&]() { s.setSendBufferSize(1024); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.getSendBufferSize()); }));
	assertTrue (throwsInvalidSocket([&]() { s.setReceiveBufferSize(1024); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.getReceiveBufferSize()); }));
	assertTrue (throwsInvalidSocket([&]() { s.setSendTimeout(Timespan(1, 0)); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.getSendTimeout()); }));
	assertTrue (throwsInvalidSocket([&]() { s.setReceiveTimeout(Timespan(1, 0)); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.getReceiveTimeout()); }));
	assertTrue (throwsInvalidSocket([&]() { s.setOption(SOL_SOCKET, SO_KEEPALIVE, 1); }));
	assertTrue (throwsInvalidSocket([&]() { s.setOption(SOL_SOCKET, SO_KEEPALIVE, 1u); }));
	assertTrue (throwsInvalidSocket([&]() { s.setOption(SOL_SOCKET, SO_KEEPALIVE, static_cast<unsigned char>(1)); }));
	assertTrue (throwsInvalidSocket([&]() { s.setOption(SOL_SOCKET, SO_RCVTIMEO, Timespan(1, 0)); }));
	assertTrue (throwsInvalidSocket([&]() { s.setOption(IPPROTO_IP, IP_MULTICAST_IF, IPAddress()); }));
	int intValue = 0;
	unsigned unsignedValue = 0;
	unsigned char charValue = 0;
	Timespan timeValue;
	IPAddress addressValue;
	bool on = false;
	assertTrue (throwsInvalidSocket([&]() { s.getOption(SOL_SOCKET, SO_KEEPALIVE, intValue); }));
	assertTrue (throwsInvalidSocket([&]() { s.getOption(SOL_SOCKET, SO_KEEPALIVE, unsignedValue); }));
	assertTrue (throwsInvalidSocket([&]() { s.getOption(SOL_SOCKET, SO_KEEPALIVE, charValue); }));
	assertTrue (throwsInvalidSocket([&]() { s.getOption(SOL_SOCKET, SO_RCVTIMEO, timeValue); }));
	assertTrue (throwsInvalidSocket([&]() { s.getOption(IPPROTO_IP, IP_MULTICAST_IF, addressValue); }));
	assertTrue (throwsInvalidSocket([&]() { s.setLinger(true, 1); }));
	assertTrue (throwsInvalidSocket([&]() { s.getLinger(on, intValue); }));
	assertTrue (throwsInvalidSocket([&]() { s.setNoDelay(true); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.getNoDelay()); }));
	assertTrue (throwsInvalidSocket([&]() { s.setKeepAlive(true); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.getKeepAlive()); }));
	assertTrue (throwsInvalidSocket([&]() { s.setReuseAddress(true); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.getReuseAddress()); }));
	assertTrue (throwsInvalidSocket([&]() { s.setReusePort(true); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.getReusePort()); }));
	assertTrue (throwsInvalidSocket([&]() { s.setOOBInline(true); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.getOOBInline()); }));
	assertTrue (throwsInvalidSocket([&]() { s.setBlocking(false); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.getBlocking()); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.address()); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.peerAddress()); }));
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(s.secure()); }));
	assertTrue (throwsInvalidSocket([&]() { s.init(AF_INET); }));

	s.close();
	const Socket copy(s);
	assertTrue (copy.isNull());
	Socket moved(std::move(s));
	assertTrue (moved.isNull());
	swap(s, moved);
	assertTrue (s.isNull());
	assertTrue (s == copy);
	assertTrue (s != destination);

	DescriptorSocket ds(server.address());
	StreamSocket dsPeer = server.acceptConnection();
	const Socket dsDestination(std::move(ds));
	assertTrue (dsDestination.peerAddress() == dsPeer.address());
	assertTrue (throwsInvalidSocket([&]() { static_cast<void>(ds.sockfd()); })); // NOLINT(bugprone-use-after-move)

	StreamSocket a(server.address());
	StreamSocket aPeer = server.acceptConnection();
	const StreamSocket b(std::move(a));
	assertTrue (a.isNull()); // NOLINT(bugprone-use-after-move)
	assertTrue (b.peerAddress() == aPeer.address());

	const SocketAddress local("127.0.0.1", 0);
	char buffer[16] = {};
	Socket::BufVec bufVec = Socket::makeBufVec(1, sizeof(buffer));
	Buffer<char> charBuffer(sizeof(buffer));
	FIFOBuffer fifo(sizeof(buffer));
	Poco::TemporaryFile file;
	assertTrue (file.createFile());
	Poco::FileInputStream istr(file.path());
	assertTrue (throwsInvalidSocket([&]() { a.connect(local); }));
	assertTrue (throwsInvalidSocket([&]() { a.connect(local, Timespan(1, 0)); }));
	assertTrue (throwsInvalidSocket([&]() { a.connectNB(local); }));
	assertTrue (throwsInvalidSocket([&]() { a.bind(local); }));
	assertTrue (throwsInvalidSocket([&]() { a.shutdownReceive(); }));
	assertTrue (throwsInvalidSocket([&]() { a.shutdownSend(); }));
	assertTrue (throwsInvalidSocket([&]() { a.shutdown(); }));
	assertTrue (throwsInvalidSocket([&]() { a.sendBytes(buffer, sizeof(buffer)); }));
	assertTrue (throwsInvalidSocket([&]() { a.sendBytes(bufVec); }));
	assertTrue (throwsInvalidSocket([&]() { a.sendBytes(fifo); }));
	assertTrue (throwsInvalidSocket([&]() { a.receiveBytes(buffer, sizeof(buffer)); }));
	assertTrue (throwsInvalidSocket([&]() { a.receiveBytes(bufVec); }));
	assertTrue (throwsInvalidSocket([&]() { a.receiveBytes(charBuffer); }));
	assertTrue (throwsInvalidSocket([&]() { a.receiveBytes(fifo); }));
	assertTrue (throwsInvalidSocket([&]() { a.sendUrgent(1); }));
	assertTrue (throwsInvalidSocket([&]() { a.sendFile(istr); }));
	Socket::destroyBufVec(bufVec);
}


void SocketTest::testCloseMovedFromSocket()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket a(server.address());
	StreamSocket peer = server.acceptConnection();
	peer.setReceiveTimeout(Timespan(5, 0));

	StreamSocket b(std::move(a));
	a.close(); // NOLINT(bugprone-use-after-move)
	assertEqual (1, b.sendBytes("x", 1));
	char c = 0;
	assertEqual (1, peer.receiveBytes(&c, 1));
	assertTrue (c == 'x');
}


void SocketTest::testMoveHolderInVector()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	std::vector<Conn> conns;
	std::vector<StreamSocket> peers;
	for (int i = 0; i < 4; ++i)
	{
		const StreamSocket s(server.address());
		conns.emplace_back(s);
		peers.push_back(server.acceptConnection());
		peers.back().setReceiveTimeout(Timespan(5, 0));
	}
	for (std::size_t i = 0; i < conns.size(); ++i)
	{
		assertTrue (conns[i].socket().sendBytes("x", 1) == 1);
		char c = 0;
		assertTrue (peers[i].receiveBytes(&c, 1) == 1);
	}
}


void SocketTest::testMoveConversion()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	const StreamSocket ss(server.address());
	Socket s(ss);
	const SocketImpl* pImpl = s.impl();
	const StreamSocket b(std::move(s));
	assertTrue (b.impl() == pImpl);
	assertTrue (s.isNull()); // NOLINT(bugprone-use-after-move)

	DatagramSocket ds;
	Socket& ref = ds;
	try
	{
		const StreamSocket bad(std::move(ref));
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (ds.isNull());
	const StreamSocket withoutImpl(std::move(s));
	assertTrue (withoutImpl.isNull());

	StreamSocket target(server.address());
	const SocketImpl* pTargetImpl = target.impl();
	try
	{
		target = std::move(ref);
		fail("must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
	assertFalse (ds.isNull());
	assertTrue (target.impl() == pTargetImpl);
	target = std::move(s);
	assertTrue (target.isNull());
	Socket s3(ss);
	target = std::move(s3);
	assertTrue (target.impl() == pImpl);
	assertTrue (s3.isNull()); // NOLINT(bugprone-use-after-move)

	const StreamSocket copied(s);
	assertTrue (copied.isNull());
	target = s;
	assertTrue (target.isNull());
}


void SocketTest::testMoveSubclass()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	PlainSocket p;
	p.connect(server.address());
	const SocketImpl* pImpl = p.impl();
	const PlainSocket q(std::move(p));
	assertTrue (q.impl() == pImpl);
	assertFalse (p.isNull()); // NOLINT(bugprone-use-after-move)

	MovableSocket m;
	m.connect(server.address());
	const SocketImpl* pMovableImpl = m.impl();
	const MovableSocket n(std::move(m));
	assertTrue (n.impl() == pMovableImpl);
	assertTrue (m.isNull()); // NOLINT(bugprone-use-after-move)
}


void SocketTest::testConversionsAreExplicit()
{
	static_assert(std::constructible_from<StreamSocket, const Socket&> && !std::convertible_to<const Socket&, StreamSocket>);
	static_assert(std::constructible_from<StreamSocket, Socket> && !std::convertible_to<Socket, StreamSocket>);
	static_assert(std::constructible_from<ServerSocket, const Socket&> && !std::convertible_to<const Socket&, ServerSocket>);
	static_assert(std::constructible_from<ServerSocket, Socket> && !std::convertible_to<Socket, ServerSocket>);
	static_assert(std::constructible_from<DatagramSocket, const Socket&> && !std::convertible_to<const Socket&, DatagramSocket>);
	static_assert(std::constructible_from<DatagramSocket, Socket> && !std::convertible_to<Socket, DatagramSocket>);
	static_assert(std::convertible_to<StreamSocket, Socket>);
}


void SocketTest::testSocketWithoutImpl()
{
	StreamSocket first(SocketAddress::IPv4);
	const Socket firstDestination(std::move(first));
	StreamSocket second(SocketAddress::IPv4);
	const Socket base(std::move(second));
	assertTrue (second.isNull()); // NOLINT(bugprone-use-after-move)
	assertFalse (base.isNull());

	assertTrue (first == second);
	assertTrue (first <= second);
	assertTrue (first >= second);
	assertFalse (first != second);
	assertFalse (first < second);
	assertFalse (first > second);
	assertFalse (first == base);
	assertTrue (first != base);

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	Socket target;
	{
		const StreamSocket ss(server.address());
		target = ss;
	}
	StreamSocket peer = server.acceptConnection();
	peer.setReceiveTimeout(Timespan(5, 0));
	target = first; // NOLINT(bugprone-use-after-move)
	assertTrue (target.isNull());
	char c = 0;
	assertTrue (peer.receiveBytes(&c, 1) == 0);

	Socket::SocketList readList{target};
	Socket::SocketList writeList;
	Socket::SocketList exceptList;
	try
	{
		Socket::select(readList, writeList, exceptList, Timespan(0, 0));
		fail("must throw");
	}
	catch (InvalidSocketException&)
	{
	}

	const Socket moveConstructed(std::move(target));
	assertTrue (moveConstructed.isNull());
	Socket moveAssigned(base);
	moveAssigned = std::move(second);
	assertTrue (moveAssigned.isNull());
}


void SocketTest::testSwap()
{
	static_assert(std::is_nothrow_swappable_v<Socket>);
	static_assert(noexcept(swap(std::declval<StreamSocket&>(), std::declval<StreamSocket&>())));
	static_assert(!std::is_swappable_with_v<StreamSocket&, DatagramSocket&>);
	static_assert(!std::is_swappable_with_v<Socket&, StreamSocket&>);

	EchoServer echoServer;
	StreamSocket ss1;
	ss1.connect(SocketAddress("127.0.0.1", echoServer.port()));
	StreamSocket ss2;
	const SocketImpl* pImpl1 = ss1.impl();
	const SocketImpl* pImpl2 = ss2.impl();
	swap(ss1, ss2);
	assertTrue (ss1.impl() == pImpl2);
	assertTrue (ss2.impl() == pImpl1);

	char buffer[256];
	int n = ss2.sendBytes("hello", 5);
	assertTrue (n == 5);
	n = ss2.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");
	ss2.close();

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket connected(server.address());
	const SocketImpl* pConnectedImpl = connected.impl();
	StreamSocket source(server.address());
	const StreamSocket destination(std::move(source));
	swap(connected, source);
	assertTrue (source.impl() == pConnectedImpl);
	assertTrue (connected.isNull());
	swap(source, connected);
	assertTrue (connected.impl() == pConnectedImpl);
	assertTrue (source.isNull());

	StreamSocket first(server.address());
	StreamSocket second(server.address());
	const SocketImpl* pFirstImpl = first.impl();
	const SocketImpl* pSecondImpl = second.impl();
	std::swap(first, second);
	assertTrue (first.impl() == pSecondImpl);
	assertTrue (second.impl() == pFirstImpl);

	ServerSocket listener(SocketAddress("127.0.0.1", 0));
	std::vector<StreamSocket> sockets;
	std::vector<StreamSocket> peers;
	for (int i = 0; i < 4; ++i)
	{
		sockets.emplace_back(listener.address());
		peers.push_back(listener.acceptConnection());
		peers.back().setReceiveTimeout(Timespan(5, 0));
	}
	std::reverse(sockets.begin(), sockets.end());
	std::sort(sockets.begin(), sockets.end());
	for (auto& socket: sockets)
	{
		assertTrue (socket.sendBytes("x", 1) == 1);
	}
	for (auto& peer: peers)
	{
		char c = 0;
		assertTrue (peer.receiveBytes(&c, 1) == 1);
	}
}


void SocketTest::testMovedFromAddress()
{
	SocketAddress movedFrom("127.0.0.1", 0);
	const SocketAddress target(std::move(movedFrom)); // NOLINT(performance-move-const-arg)
	const SocketAddress& moved = movedFrom; // NOLINT(bugprone-use-after-move)
	assertTrue (moved == target);

	ServerSocket srv;
	srv.bind(moved);
	srv.listen();
	assertTrue (srv.address().host() == target.host());

	StreamSocket ss;
	ss.connect(srv.address());
	assertTrue (ss.peerAddress() == srv.address());
}


void SocketTest::testPoll()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	Stopwatch sw;
	sw.start();
	Timespan timeout(1000000);
	assertTrue (!ss.poll(timeout, Socket::SELECT_READ));
	assertTrue (sw.elapsed() >= 900000);
	sw.restart();
	assertTrue (ss.poll(timeout, Socket::SELECT_WRITE));
	assertTrue (sw.elapsed() < 100000);
	ss.sendBytes("hello", 5);
	char buffer[256];
	sw.restart();
	assertTrue (ss.poll(timeout, Socket::SELECT_READ));
	assertTrue (sw.elapsed() < 100000);
	int n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");
	ss.close();
}


void SocketTest::testPollModes()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	assertTrue (server.poll(Timespan(5, 0), Socket::SELECT_READ));
	StreamSocket peer = server.acceptConnection();

	const Timespan noWait;
	assertTrue (ss.poll(noWait, Socket::SELECT_WRITE));
	assertFalse (ss.poll(noWait, Socket::SELECT_READ));
	assertFalse (ss.poll(noWait, Socket::SELECT_ERROR));
	assertTrue (ss.poll(noWait, Socket::SELECT_READ | Socket::SELECT_WRITE));

	peer.sendBytes("hello", 5);
	assertTrue (ss.poll(Timespan(5, 0), Socket::SELECT_READ));
	assertFalse (ss.poll(noWait, Socket::SELECT_ERROR));
	char buffer[256];
	assertEqual (5, ss.receiveBytes(buffer, sizeof(buffer)));
	assertFalse (ss.poll(noWait, Socket::SELECT_READ));

	// the end of the stream is readable
	peer.close();
	assertTrue (ss.poll(Timespan(5, 0), Socket::SELECT_READ));
	assertEqual (0, ss.receiveBytes(buffer, sizeof(buffer)));
}


void SocketTest::testPollStress()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());

	const Timespan noWait;
	for (int i = 0; i < 10000; i++)
	{
		assertTrue (ss.poll(noWait, Socket::SELECT_WRITE));
		assertFalse (ss.poll(noWait, Socket::SELECT_READ));
	}
}


void SocketTest::testAvailable()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	Timespan timeout(1000000);
	ss.sendBytes("hello", 5);
	char buffer[256];
	assertTrue (ss.poll(timeout, Socket::SELECT_READ));
	int av = ss.available();
	assertTrue (av > 0 && av <= 5);
	int n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");
	ss.close();
}


void SocketTest::testFIFOBuffer()
{
	Buffer<char> b(5);
	b[0] = 'h';
	b[1] = 'e';
	b[2] = 'l';
	b[3] = 'l';
	b[4] = 'o';

	FIFOBuffer f(5, true);

	f.readable += delegate(this, &SocketTest::onReadable);
	f.writable += delegate(this, &SocketTest::onWritable);

	assertTrue (0 == _notToReadable);
	assertTrue (0 == _readableToNot);
	assertTrue (0 == _notToWritable);
	assertTrue (0 == _writableToNot);
	f.write(b);
	assertTrue (1 == _notToReadable);
	assertTrue (0 == _readableToNot);
	assertTrue (0 == _notToWritable);
	assertTrue (1 == _writableToNot);

	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	int n = ss.sendBytes(f);
	assertTrue (n == 5);
	assertTrue (1 == _notToReadable);
	assertTrue (1 == _readableToNot);
	assertTrue (1 == _notToWritable);
	assertTrue (1 == _writableToNot);
	assertTrue (f.isEmpty());

	n = ss.receiveBytes(f);
	assertTrue (n == 5);

	assertTrue (2 == _notToReadable);
	assertTrue (1 == _readableToNot);
	assertTrue (1 == _notToWritable);
	assertTrue (2 == _writableToNot);

	assertTrue (f[0] == 'h');
	assertTrue (f[1] == 'e');
	assertTrue (f[2] == 'l');
	assertTrue (f[3] == 'l');
	assertTrue (f[4] == 'o');

	f.readable -= delegate(this, &SocketTest::onReadable);
	f.writable -= delegate(this, &SocketTest::onWritable);

	ss.close();
}


void SocketTest::testConnect()
{
	ServerSocket serv;
	serv.bind(SocketAddress());
	serv.listen();
	StreamSocket ss;
	Timespan timeout(250000);
	ss.connect(SocketAddress("127.0.0.1", serv.address().port()), timeout);
}


void SocketTest::testConnectRefused()
{
	ServerSocket serv;
	serv.bind(SocketAddress());
	serv.listen();
	Poco::UInt16 port = serv.address().port();
	serv.close();
	StreamSocket ss;
	Timespan timeout(250000);
	try
	{
		ss.connect(SocketAddress("127.0.0.1", port));
		fail("connection refused - must throw");
	}
	catch (ConnectionRefusedException&)
	{
	}
}


void SocketTest::testConnectRefusedNB()
{
	ServerSocket serv;
	serv.bind(SocketAddress());
	serv.listen();
	Poco::UInt16 port = serv.address().port();
	serv.close();
	StreamSocket ss;
	Timespan timeout(2, 0);
	try
	{
		ss.connect(SocketAddress("127.0.0.1", port), timeout);
		fail("connection refused - must throw");
	}
	catch (TimeoutException&)
	{
	}
	catch (ConnectionRefusedException&)
	{
	}
}


void SocketTest::testConnectRefusedWithTimeout()
{
	// longer than Windows takes to give up a connect to a closed local port
	const Timespan CONNECT_TIMEOUT(10, 0);
	ServerSocket serv;
	serv.bind(SocketAddress());
	serv.listen();
	const SocketAddress address("127.0.0.1", serv.address().port());
	serv.close();
	StreamSocket ss;
	try
	{
		ss.connect(address, CONNECT_TIMEOUT);
		fail("connection refused - must throw");
	}
	catch (ConnectionRefusedException&)
	{
	}
}


void SocketTest::testConnectTimeoutErrorNamesAddress()
{
	const Timespan CONNECT_TIMEOUT(2, 0);
	ServerSocket serv;
	serv.bind(SocketAddress());
	serv.listen();
	const SocketAddress address("127.0.0.1", serv.address().port());
	serv.close();
	StreamSocket ss;
	try
	{
		ss.connect(address, CONNECT_TIMEOUT);
		fail("connection refused - must throw");
	}
	catch (ConnectionRefusedException& exc)
	{
		assertTrue (exc.displayText().find(address.toString()) != std::string::npos);
	}
	catch (TimeoutException& exc)
	{
		assertTrue (exc.displayText().find(address.toString()) != std::string::npos);
	}
}


void SocketTest::testBindErrorNamesAddress()
{
	ServerSocket serv(SocketAddress("127.0.0.1", 0));
	const std::string address = serv.address().toString();
	ServerSocket other;
	try
	{
		other.bind(serv.address(), false);
		fail("address in use - must throw");
	}
	catch (NetException& exc)
	{
		assertTrue (exc.displayText().find(address) != std::string::npos);
	}
	try
	{
		serv.impl()->bind(serv.address(), false);
		fail("socket already bound - must throw");
	}
	catch (InvalidArgumentException& exc)
	{
		assertEqual (POCO_EINVAL, exc.code());
		assertTrue (exc.displayText().find(address) != std::string::npos);
		assertTrue (exc.displayText().find("Invalid argument: Invalid argument") == std::string::npos);
	}
}


void SocketTest::testErrorNamesArgument()
{
	const std::string address("192.0.2.1:80");
	assertSocketError(POCO_EINVAL, address, "Invalid argument", address);
	assertSocketError(POCO_ENETUNREACH, address, "Net Exception", "Network is unreachable: " + address);
	assertSocketError(POCO_ECONNRESET, address, "Connection reset by peer", address);
}


void SocketTest::testErrorWithoutArgumentKeepsText()
{
	try
	{
		SocketErrorReporter::error(POCO_EINVAL);
		fail("must throw");
	}
	catch (InvalidArgumentException& exc)
	{
		assertMessageEqual ("", exc.message());
	}
	assertSocketError(POCO_EINVAL, "", "Invalid argument", "");
	assertSocketError(POCO_ENETUNREACH, "", "Net Exception", "Network is unreachable");
}


void SocketTest::testNonBlocking()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	ss.setBlocking(false);

	Timespan timeout(1000000);
	assertTrue (ss.poll(timeout, Socket::SELECT_WRITE));
	int n = ss.sendBytes("hello", 5);
	assertTrue (n == 5);

	char buffer[256];
	assertTrue (ss.poll(timeout, Socket::SELECT_READ));
	n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");
	ss.close();
}



void SocketTest::testAddress()
{
	ServerSocket serv;
	serv.bind(SocketAddress());
	serv.listen();
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", serv.address().port()));
	StreamSocket css = serv.acceptConnection();
	assertTrue (css.peerAddress().host() == ss.address().host());
	assertTrue (css.peerAddress().port() == ss.address().port());
}


void SocketTest::testAssign()
{
	ServerSocket serv;
	StreamSocket ss1;
	StreamSocket ss2;

	assertTrue (ss1 != ss2);
	StreamSocket ss3(ss1);
	assertTrue (ss1 == ss3);
	ss3 = ss2;
	assertTrue (ss1 != ss3);
	assertTrue (ss2 == ss3);

	try
	{
		ss1 = serv;
		fail("incompatible assignment - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}

	try
	{
		StreamSocket ss4(serv);
		fail("incompatible assignment - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}

	try
	{
		serv = ss1;
		fail("incompatible assignment - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}

	try
	{
		ServerSocket serv2(ss1);
		fail("incompatible assignment - must throw");
	}
	catch (InvalidArgumentException&)
	{
	}
}


void SocketTest::testTimeout()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));

	Timespan timeout0 = ss.getReceiveTimeout();
	Timespan timeout(250000);
	ss.setReceiveTimeout(timeout);
	Timespan timeout1 = ss.getReceiveTimeout();
	std::cout << "original receive timeout:  " << timeout0.totalMicroseconds() << std::endl;
	std::cout << "requested receive timeout: " << timeout.totalMicroseconds() << std::endl;
	std::cout << "actual receive timeout:    " << timeout1.totalMicroseconds() << std::endl;

	// some socket implementations adjust the timeout value
	// assertTrue (ss.getReceiveTimeout() == timeout);
	Stopwatch sw;
	try
	{
		char buffer[256];
		sw.start();
		ss.receiveBytes(buffer, sizeof(buffer));
		fail("nothing to receive - must timeout");
	}
	catch (TimeoutException&)
	{
	}
	assertTrue (sw.elapsed() < 1000000);

	timeout0 = ss.getSendTimeout();
	ss.setSendTimeout(timeout);
	timeout1 = ss.getSendTimeout();
	std::cout << "original send timeout:  " << timeout0.totalMicroseconds() << std::endl;
	std::cout << "requested send timeout: " << timeout.totalMicroseconds() << std::endl;
	std::cout << "actual send timeout:    " << timeout1.totalMicroseconds() << std::endl;
	// assertTrue (ss.getSendTimeout() == timeout);
}


void SocketTest::testBufferSize()
{
	EchoServer echoServer;
	SocketAddress sa("127.0.0.1", 1234);
	StreamSocket ss(sa.family());

	int osz = ss.getSendBufferSize();
	int rsz = 32000;
	ss.setSendBufferSize(rsz);
	int asz = ss.getSendBufferSize();
	std::cout << "original send buffer size:  " << osz << std::endl;
	std::cout << "requested send buffer size: " << rsz << std::endl;
	std::cout << "actual send buffer size:    " << asz << std::endl;

	osz = ss.getReceiveBufferSize();
	ss.setReceiveBufferSize(rsz);
	asz = ss.getReceiveBufferSize();
	std::cout << "original recv buffer size:  " << osz << std::endl;
	std::cout << "requested recv buffer size: " << rsz << std::endl;
	std::cout << "actual recv buffer size:    " << asz << std::endl;
}


void SocketTest::testOptions()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));

	ss.setLinger(true, 20);
	bool f;
	int  t;
	ss.getLinger(f, t);
	assertTrue (f && t == 20);
	ss.setLinger(false, 0);
	ss.getLinger(f, t);
	assertTrue (!f);

	ss.setNoDelay(true);
	assertTrue (ss.getNoDelay());
	ss.setNoDelay(false);
	assertTrue (!ss.getNoDelay());

	ss.setKeepAlive(true);
	assertTrue (ss.getKeepAlive());
	ss.setKeepAlive(false);
	assertTrue (!ss.getKeepAlive());

	ss.setOOBInline(true);
	assertTrue (ss.getOOBInline());
	ss.setOOBInline(false);
	assertTrue (!ss.getOOBInline());
}


void SocketTest::testOptionsAfterShutdown()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));

	// A connection that its peer has reset, and one that this side has
	// shut down: an option set then is not a wrong option. A system may
	// say that the connection is gone; none may blame the argument.
	StreamSocket reset(server.address());
	{
		StreamSocket accepted = server.acceptConnection();
		accepted.setLinger(true, 0);
	}
	assertTrue (reset.poll(Timespan(10, 0), Socket::SELECT_READ | Socket::SELECT_ERROR));

	StreamSocket shutDown(server.address());
	StreamSocket accepted = server.acceptConnection();
	shutDown.shutdown();

	auto setOptions = [this](StreamSocket& socket)
	{
		try
		{
			socket.setReceiveTimeout(Timespan(1, 0));
			socket.setSendTimeout(Timespan(1, 0));
			socket.setNoDelay(true);
			socket.setKeepAlive(true);
		}
		catch (InvalidArgumentException&)
		{
			fail("the options are valid - must not throw InvalidArgumentException");
		}
		catch (Poco::IOException&)
		{
		}
	};
	setOptions(reset);
	setOptions(shutDown);

	// a wrong argument on a live socket is still reported
	try
	{
		int value = 0;
		accepted.impl()->setRawOption(SOL_SOCKET, SO_RCVBUF, &value, 1);
		fail("an option value of the wrong length - must throw");
	}
	catch (Poco::Exception&)
	{
	}
}


void SocketTest::testPeerAddressAfterPeerReset()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket reset(server.address());
	{
		StreamSocket accepted = server.acceptConnection();
		accepted.setLinger(true, 0);
	}
	assertTrue (reset.poll(Timespan(10, 0), Socket::SELECT_READ | Socket::SELECT_ERROR));

#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_MAC_OS_X
	try
	{
		static_cast<void>(reset.peerAddress());
		fail("the peer has reset the connection - must throw");
	}
	catch (const NetException& exc)
	{
		assertTrue (exc.code() == POCO_ENOTCONN);
	}
#else
	// Elsewhere getpeername() can report the reset itself, or still the address.
	try
	{
		static_cast<void>(reset.peerAddress());
	}
	catch (const InvalidArgumentException&)
	{
		fail("the peer has reset the connection - must not throw InvalidArgumentException");
	}
	catch (const NetException&)
	{
	}
#endif
}


void SocketTest::testKeepAliveParams()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));

	// The idle time is TCP_KEEPIDLE everywhere except macOS and iOS, which
	// spell it TCP_KEEPALIVE. Read it back through the same name it was set by.
#if defined(TCP_KEEPIDLE)
	const int idleOption = TCP_KEEPIDLE;
#elif defined(TCP_KEEPALIVE)
	const int idleOption = TCP_KEEPALIVE;
#endif

#if defined(TCP_KEEPIDLE) || defined(TCP_KEEPALIVE)
	// Enable before reading the baseline: not every stack reports the keepalive
	// timings on a socket whose SO_KEEPALIVE is still off.
	ss.setKeepAlive(true);
	assertTrue (ss.getKeepAlive());

	int sysIdle = 0;
	ss.getOption(IPPROTO_TCP, idleOption, sysIdle);

	// Asking again without timings must leave the system settings alone.
	ss.setKeepAlive(true);
	assertTrue (ss.getKeepAlive());
	int idle = 0;
	ss.getOption(IPPROTO_TCP, idleOption, idle);
	assertTrue (idle == sysIdle);

	// A short idle time so a peer that disappears without a FIN or RST is
	// noticed in seconds instead of the two hours the system defaults to.
	ss.setKeepAlive(true, 5, 1, 2);
	assertTrue (ss.getKeepAlive());
	ss.getOption(IPPROTO_TCP, idleOption, idle);
	assertTrue (idle == 5);

#if defined(TCP_KEEPINTVL)
	int interval = 0;
	ss.getOption(IPPROTO_TCP, TCP_KEEPINTVL, interval);
	assertTrue (interval == 1);
#endif

#if defined(TCP_KEEPCNT)
	int probes = 0;
	ss.getOption(IPPROTO_TCP, TCP_KEEPCNT, probes);
	assertTrue (probes == 2);
#endif

	// Zero means "keep what is there", so the short idle time must survive a
	// call that only re-enables the option.
	ss.setKeepAlive(true, 0, 0, 0);
	ss.getOption(IPPROTO_TCP, idleOption, idle);
	assertTrue (idle == 5);

	// Timings are only meaningful while keepalive is on; turning it off must
	// not fail, and turning it back on must still accept new timings.
	ss.setKeepAlive(false);
	assertTrue (!ss.getKeepAlive());
	ss.setKeepAlive(true, 7);
	ss.getOption(IPPROTO_TCP, idleOption, idle);
	assertTrue (idle == 7);
#else
	// Nothing to read back on a platform without the per-socket knobs, but the
	// timings must be skipped rather than refused: the call still succeeds and
	// still enables the option.
	ss.setKeepAlive(true, 5, 1, 2);
	assertTrue (ss.getKeepAlive());
#endif

	ss.close();
}

#if defined(POCO_TEST_DEPRECATED)

void SocketTest::testSelect()
{
	Timespan timeout(250000);

	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));

	Socket::SocketList readList;
	Socket::SocketList writeList;
	Socket::SocketList exceptList;

	readList.push_back(ss);
	assertTrue (Socket::select(readList, writeList, exceptList, timeout) == 0);
	assertTrue (readList.empty());
	assertTrue (writeList.empty());
	assertTrue (exceptList.empty());

	assertTrue (5 == ss.sendBytes("hello", 5));
	assertTrue (ss.poll(timeout, Socket::SELECT_READ));

	readList.push_back(ss);
	writeList.push_back(ss);
	assertTrue (Socket::select(readList, writeList, exceptList, timeout) == 2);
	assertTrue (!readList.empty());
	assertTrue (!writeList.empty());
	assertTrue (exceptList.empty());

	char buffer[256];
	int n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");
	ss.close();
}


void SocketTest::testSelect2()
{
	Timespan timeout(100000);

	EchoServer echoServer1;
	EchoServer echoServer2;
	StreamSocket ss1(SocketAddress("127.0.0.1", echoServer1.port()));
	StreamSocket ss2(SocketAddress("127.0.0.1", echoServer2.port()));

	Socket::SocketList readList;
	Socket::SocketList writeList;
	Socket::SocketList exceptList;

	readList.push_back(ss1);
	readList.push_back(ss2);
	assertTrue (Socket::select(readList, writeList, exceptList, timeout) == 0);
	assertTrue (readList.empty());
	assertTrue (writeList.empty());
	assertTrue (exceptList.empty());

	ss1.sendBytes("hello", 5);

	ss1.poll(timeout, Socket::SELECT_READ);

	readList.push_back(ss1);
	readList.push_back(ss2);
	assertTrue (Socket::select(readList, writeList, exceptList, timeout) == 1);

	assertTrue (readList.size() == 1);
	assertTrue (readList[0] == ss1);
	assertTrue (writeList.empty());
	assertTrue (exceptList.empty());

	char buffer[256];
	int n = ss1.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);

	readList.clear();
	writeList.clear();
	exceptList.clear();
	writeList.push_back(ss1);
	writeList.push_back(ss2);
	assertTrue (Socket::select(readList, writeList, exceptList, timeout) == 2);
	assertTrue (readList.empty());
	assertTrue (writeList.size() == 2);
	assertTrue (writeList[0] == ss1 || writeList[1] == ss1);
	assertTrue (writeList[0] == ss2 || writeList[1] == ss2);
	assertTrue (exceptList.empty());

	ss1.close();
	ss2.close();
}


void SocketTest::testSelect3()
{
	Socket::SocketList readList;
	Socket::SocketList writeList;
	Socket::SocketList exceptList;
	Timespan timeout(1000);

	int rc = Socket::select(readList, writeList, exceptList, timeout);
	assertTrue (rc == 0);
}

#endif

void SocketTest::testEchoUnixLocal()
{
#if defined(POCO_HAS_UNIX_SOCKET)
#if POCO_OS == POCO_OS_ANDROID
	File socketFile("/data/local/tmp/SocketTest.sock");
#elif defined(POCO_OS_FAMILY_WINDOWS)
	File socketFile(Path::tempHome() + "SocketTest.sock");
#else
	// a name of its own, removed at the end even if the test fails
	Poco::TemporaryFile socketFile;
#endif // POCO_OS == POCO_OS_ANDROID
	if (socketFile.exists()) socketFile.remove();
	SocketAddress localAddr(SocketAddress::UNIX_LOCAL, socketFile.path());
	EchoServer echoServer(localAddr);
	StreamSocket ss(SocketAddress::UNIX_LOCAL);
	ss.connect(localAddr);
	int n = ss.sendBytes("hello", 5);
	assertTrue (n == 5);
	char buffer[256];
	n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");
	ss.close();
	if (socketFile.exists()) socketFile.remove();
	echoServer.stop();
#else // POCO_HAS_UNIX_SOCKET
	#if POCO_OS == POCO_OS_WINDOWS_NT
		#pragma message("[UNIX LOCAL SOCKET DISABLED]")
	#endif
	std::cout << "[UNIX LOCAL SOCKET DISABLED]";
#endif
}


void SocketTest::testUnixLocalAbstract()
{
// abstract local sockets don't work on windows
// see https://github.com/microsoft/WSL/issues/4240
// they are a nonportable Linux extension
#if (POCO_OS == POCO_OS_LINUX) && defined(POCO_HAS_UNIX_SOCKET)
	std::string addr("\0look ma - no file!", 20);
	SocketAddress localAddr(SocketAddress::UNIX_LOCAL, addr);
	EchoServer echoServer(localAddr);
	StreamSocket ss(SocketAddress::UNIX_LOCAL);
	ss.connect(localAddr);
	assertTrue (ss.peerAddress().length() == localAddr.length());
	assertTrue (ss.peerAddress() == localAddr);
	int n = ss.sendBytes("hello", 5);
	assertTrue(n == 5);
	char buffer[256];
	n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue(n == 5);
	assertTrue(std::string(buffer, n) == "hello");

	// Keep the first connection open while checking the listening address.
	struct sockaddr_un native{};
	native.sun_family = AF_UNIX;
	std::memcpy(native.sun_path, addr.data(), addr.size());
	const auto length = static_cast<socklen_t>(offsetof(struct sockaddr_un, sun_path) + addr.size());
	const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
	assertTrue (fd >= 0);
	const int result = ::connect(fd, reinterpret_cast<const struct sockaddr*>(&native), length);
	::close(fd);
	assertTrue (result == 0);

	const int paddedFd = ::socket(AF_UNIX, SOCK_STREAM, 0);
	assertTrue (paddedFd >= 0);
	const int paddedResult = ::connect(paddedFd, reinterpret_cast<const struct sockaddr*>(&native), static_cast<socklen_t>(sizeof(native)));
	::close(paddedFd);
	assertTrue (paddedResult != 0);
	ss.close();
	echoServer.stop();
#else // POCO_HAS_UNIX_SOCKET
	#if POCO_OS == POCO_OS_WINDOWS_NT
		#pragma message("[ABSTRACT UNIX LOCAL SOCKET DISABLED]")
	#endif
	std::cout << "[ABSTRACT UNIX LOCAL SOCKET DISABLED]";
#endif
}


void SocketTest::testUseFd()
{
#ifdef POCO_OS_FAMILY_WINDOWS
	Poco::Net::initializeNetwork();
	struct addrinfo addr_hint = {};
	addr_hint.ai_family = AF_INET;
	addr_hint.ai_socktype = SOCK_STREAM;
	addr_hint.ai_protocol = IPPROTO_TCP;
	addr_hint.ai_flags = AI_PASSIVE;
	struct addrinfo* addr_result;
	getaddrinfo(nullptr, "0", &addr_hint, &addr_result);
	poco_socket_t listenfd = socket(addr_result->ai_family, addr_result->ai_socktype, addr_result->ai_protocol);
	bind(listenfd, addr_result->ai_addr, static_cast<int>(addr_result->ai_addrlen));
	freeaddrinfo(addr_result);
	listen(listenfd, SOMAXCONN);
	SOCKADDR_IN serv_addr;
	int addr_len = sizeof(serv_addr);
	getsockname(listenfd, reinterpret_cast<SOCKADDR*>(&serv_addr), &addr_len);
	auto server_port = ntohs(serv_addr.sin_port);
#elif defined(POCO_OS_FAMILY_UNIX)
	poco_socket_t listenfd = socket(AF_INET, SOCK_STREAM, 0);
	struct sockaddr_in serv_addr = {};
	serv_addr.sin_family = AF_INET;
	serv_addr.sin_addr.s_addr = htonl(INADDR_ANY);
	serv_addr.sin_port = htons(0);
	bind(listenfd, reinterpret_cast<struct sockaddr*>(&serv_addr), sizeof(serv_addr));
	listen(listenfd, 1);
	socklen_t len = sizeof(serv_addr);
	getsockname(listenfd, reinterpret_cast<struct sockaddr*>(&serv_addr), &len);
	auto server_port = ntohs(serv_addr.sin_port);
#else
	std::cout << "[USE FD TEST DISABLED]";
	return;
#endif
	EchoServer server(ServerSocket::fromFileDescriptor(listenfd));
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server_port));
	int n = ss.sendBytes("hello", 5);
	assertTrue (n == 5);
	char buffer[256];
	n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");
	ss.close();
}


void SocketTest::testReleaseSocket()
{
	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	const poco_socket_t fd = ss.impl()->releaseSocket();
	assertTrue (fd != POCO_INVALID_SOCKET);
	assertTrue (ss.impl()->sockfd() == POCO_INVALID_SOCKET);

	// closing and destroying the original socket must leave the released descriptor open
	ss.close();
	ss = StreamSocket();

	StreamSocket released(Socket::fromFileDescriptor(fd));
	int n = released.sendBytes("hello", 5);
	assertTrue (n == 5);
	char buffer[256];
	n = released.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");
	released.close();
}


void SocketTest::testSendFile()
{
	ServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<CopyToStringConnection>(), svs);
	srv.start();	

	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", srv.port()));

	std::string sentData = "Hello, world!";

	Poco::TemporaryFile file;
	Poco::FileOutputStream ostr(file.path());
	ostr.write(sentData.data(), sentData.size());
	ostr.close();
	
	Poco::FileInputStream istr(file.path());
	std::streamsize n = ss.sendFile(istr);
	assertTrue (n == file.getSize());

	istr.close();
	ss.close();

	Poco::Thread::sleep(200);
	while (srv.currentConnections() > 0) 
	{
		Poco::Thread::sleep(100);
	}
	srv.stop();

	assertTrue (CopyToStringConnection::data() == sentData);
}


void SocketTest::testSendFileLarge()
{
	ServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<CopyToStringConnection>(), svs);
	srv.start();	

	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", srv.port()));

	std::string sentData;

	Poco::TemporaryFile file;
	Poco::FileOutputStream ostr(file.path());
	std::string data("0123456789abcdef");
	for (int i = 0; i < 10000; i++)
	{
		ostr.write(data.data(), data.size());
		sentData += data;
	}
	ostr.close();
	
	Poco::FileInputStream istr(file.path());
	std::streamsize n = ss.sendFile(istr);
	assertTrue (n == file.getSize());
	
	istr.close();
	ss.close();

	Poco::Thread::sleep(200);
	while (srv.currentConnections() > 0) 
	{
		Poco::Thread::sleep(100);
	}
	srv.stop();

	assertTrue (CopyToStringConnection::data() == sentData);
}


void SocketTest::testSendFileRange()
{
	ServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<CopyToStringConnection>(), svs);
	srv.start();	

	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", srv.port()));

	std::string sentData;

	Poco::TemporaryFile file;
	Poco::FileOutputStream ostr(file.path());
	std::string data("0123456789abcdef");
	for (int i = 0; i < 1024; i++)
	{
		ostr.write(data.data(), data.size());
		sentData += data;
	}
	ostr.close();
	
	const std::streamoff offset = 4000;
	const std::streamsize count = 10000;

	Poco::FileInputStream istr(file.path());
	std::streamsize n = ss.sendFile(istr, offset, count);
	assertTrue (n == count);

	istr.close();
	ss.close();

	Poco::Thread::sleep(200);
	while (srv.currentConnections() > 0) 
	{
		Poco::Thread::sleep(100);
	}
	srv.stop();

	assertTrue (CopyToStringConnection::data() == sentData.substr(offset, count));
}


void SocketTest::testSendFileTruncated()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	assertTrue (server.poll(Timespan(5, 0), Socket::SELECT_READ));
	StreamSocket peer = server.acceptConnection();
	peer.setReceiveTimeout(Timespan(5, 0));

	const std::string fileData(8000, 'x');
	const std::string remainingData = fileData.substr(0, 3000);

	Poco::TemporaryFile file;
	Poco::FileOutputStream ostr(file.path());
	ostr.write(fileData.data(), fileData.size());
	ostr.close();

	Poco::FileInputStream istr(file.path());
	const auto count = static_cast<std::streamsize>(istr.size());
	file.setSize(remainingData.size());

	std::streamsize sent = -1;
	Poco::Event done;
	Poco::Thread sender;
	sender.startFunc([&ss, &istr, &sent, &done, count]
	{
		try
		{
			sent = ss.sendFile(istr, 0, count);
		}
		catch (Poco::Exception&)
		{
		}
		done.set();
	});
	const bool returned = done.tryWait(5000);
	// ends a send that does not return
	if (!returned) ss.close();
	sender.join();
	assertTrue (returned);
	assertTrue (sent == static_cast<std::streamsize>(remainingData.size()));

	ss.shutdownSend();
	std::string receivedData;
	char buffer[1024];
	int n = peer.receiveBytes(buffer, sizeof(buffer));
	while (n > 0)
	{
		receivedData.append(buffer, n);
		n = peer.receiveBytes(buffer, sizeof(buffer));
	}
	assertTrue (receivedData == remainingData);
}


void SocketTest::testSendFileNonBlocking()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	// the accepted peer inherits the receive buffer
	server.setReceiveBufferSize(8192);
	StreamSocket ss(IPAddress::IPv4);
	ss.setSendBufferSize(8192);
	ss.connect(server.address());
	assertTrue (server.poll(Timespan(5, 0), Socket::SELECT_READ));
	StreamSocket peer = server.acceptConnection();
	peer.setReceiveTimeout(Timespan(5, 0));

	const std::string content = patternedContent(4*1024*1024);
	Poco::TemporaryFile file;
	writeFile(file.path(), content);

	Poco::FileInputStream istr(file.path());
	const auto size = static_cast<std::streamsize>(content.size());
	// a send that waits by mistake ends with a TimeoutException
	ss.setSendTimeout(Timespan(5, 0));
	ss.setBlocking(false);
	std::streamsize n = ss.sendFile(istr, 0, size);
	assertTrue (n > 0 && n < size);
	std::streamoff offset = n;

	// The peer does not read, so one of the next calls is refused;
	// acknowledgements in flight can free a little space before.
	bool refused = false;
	for (int i = 0; i < 100 && !refused; ++i)
	{
		n = ss.sendFile(istr, offset, size - offset);
		assertTrue (n != 0);
		if (n < 0) refused = true;
		else offset += n;
	}
	assertTrue (refused);

	std::string received;
	{
		Poco::Thread reader;
		reader.startFunc([&peer, &received] { received = receiveAll(peer); });
		const JoinGuard joinReader(reader);

		Poco::Clock lastProgress;
		while (offset < size)
		{
			assertTrue (ss.poll(Timespan(5, 0), Socket::SELECT_WRITE));
			n = ss.sendFile(istr, offset, size - offset);
			// 0 would mean that the file ends before its size
			assertTrue (n != 0);
			if (n > 0)
			{
				offset += n;
				lastProgress.update();
			}
			else
			{
				// a socket that is writable but refuses every send must not hang the test
				assertTrue (!lastProgress.isElapsed(5*Timespan::SECONDS));
			}
		}
		assertTrue (ss.sendFile(istr, size, 0) == 0);
		ss.shutdownSend();
	}
	assertTrue (received == content);
}


void SocketTest::testSendFileTimeout()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	// the accepted peer inherits the receive buffer
	server.setReceiveBufferSize(8192);
	StreamSocket ss(IPAddress::IPv4);
	ss.setSendBufferSize(8192);
	ss.connect(server.address());
	assertTrue (server.poll(Timespan(5, 0), Socket::SELECT_READ));
	const StreamSocket peer = server.acceptConnection();

	constexpr std::size_t FILE_SIZE = 4*1024*1024;
	Poco::TemporaryFile file;
	Poco::FileOutputStream ostr(file.path());
	ostr << std::string(FILE_SIZE, 'x');
	ostr.close();

	Poco::FileInputStream istr(file.path());
	ss.setSendTimeout(Timespan(0, 200000));
	const Poco::Clock start;
	assertTrue (throws<TimeoutException>([&ss, &istr] { ss.sendFile(istr); }));
	assertTrue (!start.isElapsed(10*Timespan::SECONDS));
}


void SocketTest::testSendFileFromStartAfterRead()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	StreamSocket peer;
	assertTrue (openConnection(server, ss, peer));

	const std::string content = patternedContent(400000);
	Poco::TemporaryFile file;
	writeFile(file.path(), content);

	Poco::FileInputStream istr(file.path());
	std::string data(content.size() + 1, '\0');
	istr.read(data.data(), static_cast<std::streamsize>(data.size()));
	assertTrue (istr.eof());

	// more than two of the blocks in which a file is sent
	constexpr std::streamsize COUNT = 300000;
	std::streamsize sent = -1;
	std::string received;
	{
		Poco::Thread reader;
		reader.startFunc([&peer, &received] { received = receiveAll(peer); });
		const JoinGuard joinReader(reader);
		sent = ss.sendFile(istr, 0, COUNT);
		ss.shutdownSend();
	}
	assertTrue (sent == COUNT);
	assertTrue (received == content.substr(0, COUNT));
}


void SocketTest::testSendFileToSeveralPeers()
{
	const std::string content = patternedContent(4*1024*1024);
	Poco::TemporaryFile file;
	writeFile(file.path(), content);

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	std::array<StreamSocket, 3> clients;
	std::array<StreamSocket, 3> peers;
	for (std::size_t i = 0; i < clients.size(); ++i)
	{
		assertTrue (openConnection(server, clients[i], peers[i]));
	}

	std::array<std::streamsize, 3> sent {-1, -1, -1};
	const auto sendContent = [&clients, &sent, &file](std::size_t i)
	{
		try
		{
			Poco::FileInputStream istr(file.path());
			sent[i] = clients[i].sendFile(istr);
			clients[i].shutdownSend();
		}
		catch (Poco::Exception&)
		{
		}
	};

	// a transfer has started when its first data arrives
	std::array<Poco::Thread, 3> senders;
	senders[0].startFunc([&sendContent] { sendContent(0); });
	const bool firstStarted = peers[0].poll(Timespan(5, 0), Socket::SELECT_READ);
	senders[1].startFunc([&sendContent] { sendContent(1); });
	const bool secondStarted = peers[1].poll(Timespan(5, 0), Socket::SELECT_READ);

	std::array<std::string, 3> received;
	const Poco::Clock start;
	senders[2].startFunc([&sendContent] { sendContent(2); });
	received[2] = receiveAll(peers[2]);
	const bool inTime = !start.isElapsed(10*Timespan::SECONDS);
	// ends a transfer that is not complete
	peers[2].close();

	received[0] = receiveAll(peers[0]);
	peers[0].close();
	received[1] = receiveAll(peers[1]);
	peers[1].close();
	for (auto& sender: senders)
	{
		sender.join();
	}

	assertTrue (firstStarted);
	assertTrue (secondStarted);
	assertTrue (inTime);
	for (std::size_t i = 0; i < received.size(); ++i)
	{
		assertTrue (sent[i] == static_cast<std::streamsize>(content.size()));
		assertTrue (received[i] == content);
	}
}


void SocketTest::testSendFileFailedConnection()
{
	Poco::TemporaryFile file;
	writeFile(file.path(), "content");
	Poco::FileInputStream istr(file.path());
	Poco::AutoPtr<FailedSecureSocketImpl> pImpl(new FailedSecureSocketImpl);
	assertTrue (throws<NetException>([&pImpl, &istr] { pImpl->sendFile(istr); }));
}


void SocketTest::testCloseOnExec()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	assertFalse (isInheritedByChildProcess(server));

	StreamSocket client(server.address());
	assertFalse (isInheritedByChildProcess(client));

	assertTrue (server.poll(Timespan(5, 0), Socket::SELECT_READ));
	StreamSocket accepted = server.acceptConnection();
	assertFalse (isInheritedByChildProcess(accepted));

	DatagramSocket datagram(SocketAddress("127.0.0.1", 0), false);
	assertFalse (isInheritedByChildProcess(datagram));
}


void SocketTest::testReceiveNonBlockingIgnoresTimeout()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	ss.setReceiveTimeout(Timespan(0, 500000));
	ss.setBlocking(false);

	// a non-blocking receive does not wait for the receive timeout, nor throw a TimeoutException
	char buffer[256];
	const Poco::Clock start;
	const int n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n < 0);
	assertTrue (start.elapsed() < 250000);
}


void SocketTest::testPollNegativeTimeoutBelowOneMillisecond()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();

	const Poco::Clock start;
	Poco::Thread peerThread;
	peerThread.startFunc([&peer]
		{
			Poco::Thread::sleep(200);
			try
			{
				peer.sendBytes("pong", 4);
			}
			catch (Poco::Exception&)
			{
				peer.close();
			}
		});

	bool readable = false;
	try
	{
		readable = ss.poll(Timespan(-1), Socket::SELECT_READ);
	}
	catch (Poco::Exception&)
	{
	}
	const Timespan elapsed = start.elapsed();
	peerThread.join();

	// a negative timeout of less than one millisecond also waits without limit
	assertTrue (readable);
	assertTrue (elapsed >= Timespan(0, 150000));
}


void SocketTest::testSelectNegativeTimeoutBelowOneMillisecond()
{
	static constexpr long SEND_AFTER_MS = 200;
	static constexpr long MIN_ELAPSED_MS = 150;

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();

	const Poco::Clock start;
	Poco::Thread peerThread;
	peerThread.startFunc([&peer]
		{
			Poco::Thread::sleep(SEND_AFTER_MS);
			try
			{
				peer.sendBytes("x", 1);
			}
			catch (Poco::Exception&)
			{
				peer.close();
			}
		});

	Socket::SocketList readList{ss};
	Socket::SocketList writeList;
	Socket::SocketList exceptList;
	int ready = 0;
	std::string selectError;
	try
	{
		ready = Socket::select(readList, writeList, exceptList, Timespan(-1));
	}
	catch (const Poco::Exception& exc)
	{
		selectError = exc.displayText();
	}
	const Timespan elapsed = start.elapsed();
	peerThread.join();

	if (!selectError.empty()) failmsg(selectError);
	// a negative timeout of less than one millisecond also waits without limit
	assertEqual (1, ready);
	assertTrue (readList.size() == 1);
	assertTrue (readList[0] == ss);
	assertTrue (elapsed.totalMilliseconds() >= MIN_ELAPSED_MS);
}


void SocketTest::testSelectTimeoutBeyondIntMilliseconds()
{
	// 2^32 milliseconds, which is 0 when it is converted to int without a limit
	static constexpr Timespan::TimeDiff TIMEOUT = (static_cast<Timespan::TimeDiff>(1) << 32) * Timespan::MILLISECONDS;
	static constexpr long SEND_AFTER_MS = 200;
	static constexpr long MIN_ELAPSED_MS = 150;

	// With epoll (Linux, Windows, Android), select() runs the poll loop of PollSet, which keeps
	// waiting after a timeout of 0, so the test passes there either way; it detects the defect where
	// poll() is used (BSD, macOS).
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();

	Socket::SocketList readList{ss};
	Socket::SocketList writeList;
	Socket::SocketList exceptList;
	const Poco::Clock start;
	Poco::Thread peerThread;
	peerThread.startFunc([&peer]
		{
			Poco::Thread::sleep(SEND_AFTER_MS);
			try
			{
				peer.sendBytes("x", 1);
			}
			catch (Poco::Exception&)
			{
				peer.close();
			}
		});

	int ready = 0;
	std::string selectError;
	try
	{
		ready = Socket::select(readList, writeList, exceptList, Timespan(TIMEOUT));
	}
	catch (const Poco::Exception& exc)
	{
		selectError = exc.displayText();
	}
	const Timespan elapsed = start.elapsed();
	peerThread.join();

	if (!selectError.empty()) failmsg(selectError);
	assertEqual (1, ready);
	assertTrue (readList.size() == 1);
	assertTrue (readList[0] == ss);
	assertTrue (elapsed.totalMilliseconds() >= MIN_ELAPSED_MS);
}


void SocketTest::testSelectClosedSocket()
{
	// With epoll, select() adds the sockets to a PollSet, which rejects a closed socket; the test
	// detects the defect where poll() or select() is used (BSD, macOS), which ignored it.
	StreamSocket ss(SocketAddress::IPv4);
	ss.close();

	for (int list = 0; list < 2; ++list)
	{
		Socket::SocketList readList;
		Socket::SocketList writeList;
		Socket::SocketList exceptList;
		(list == 0 ? readList : writeList).push_back(ss);
		try
		{
			Socket::select(readList, writeList, exceptList, Timespan(0, 100000));
			fail("closed socket - must throw");
		}
		catch (InvalidSocketException&)
		{
		}
	}
}


void SocketTest::testShutdownDuringClose()
{
	// A thread that watches a connection shuts it down while the thread
	// that uses the connection closes it. The shutdown must not reach a
	// socket that was opened after the close began, which the operating
	// system can give the same descriptor.
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	StreamSocket peer = server.acceptConnection();
	StreamSocket watcher(ss);

	// The peer does not read: with data that cannot be sent, a close that
	// lingers stays in the system call.
	const std::vector<char> block(65536, 'x');
	ss.setBlocking(false);
	try
	{
		for (int i = 0; i < 4096; ++i)
		{
			if (ss.sendBytes(block.data(), static_cast<int>(block.size())) <= 0) break;
		}
	}
	catch (Poco::Exception&)
	{
	}
	ss.setBlocking(true);
#if defined(SO_LINGER_SEC)
	// SO_LINGER counts in clock ticks where SO_LINGER_SEC exists
	struct linger lingerSeconds;
	lingerSeconds.l_onoff = 1;
	lingerSeconds.l_linger = 5;
	ss.impl()->setRawOption(SOL_SOCKET, SO_LINGER_SEC, &lingerSeconds, sizeof(lingerSeconds));
#else
	ss.setLinger(true, 5);
#endif

	Poco::Event closing;
	Poco::Thread closer;
	closer.startFunc([&ss, &closing]()
	{
		closing.set();
		try
		{
			ss.close();
		}
		catch (Poco::Exception&)
		{
		}
	});

	// The close is under way once the socket object has no native socket
	// any more; the wait is shorter than the time the close lingers.
	closing.wait();
	const Poco::Clock start;
	while (watcher.impl()->initialized() && !start.isElapsed(2000000)) Poco::Thread::sleep(1);

	bool refused = false;
	bool alive = false;
	std::string error;
	try
	{
		StreamSocket other(server.address());
		StreamSocket otherPeer = server.acceptConnection();
		otherPeer.setReceiveTimeout(Timespan(5, 0));
		try
		{
			watcher.shutdown();
		}
		catch (Poco::Net::InvalidSocketException&)
		{
			refused = true;
		}
		char c = 0;
		alive = other.sendBytes("a", 1) == 1 && otherPeer.receiveBytes(&c, 1) == 1 && c == 'a';
	}
	catch (Poco::Exception& exc)
	{
		error = exc.displayText();
	}

	// Ends the wait of the close.
	peer.close();
	closer.join();

	assertEqual (std::string(), error);
	assertTrue (refused);
	assertTrue (alive);
}


void SocketTest::testShutdownCloseStress()
{
	// Connections opened meanwhile reuse the released descriptors; a shutdown that meets a close
	// must not reach them.
	constexpr std::size_t RACERS = 8;
	constexpr int CONNECTIONS_PER_RACER = 250;
	constexpr int KEPT_CONNECTIONS = 64;

	ServerSocket listener(SocketAddress("127.0.0.1", 0), KEPT_CONNECTIONS);
	std::vector<StreamSocket> published(RACERS);
	Poco::FastMutex mutex;
	std::array<bool, RACERS> carried{};
	std::array<Poco::Thread, RACERS> racers;
	for (std::size_t i = 0; i < RACERS; ++i)
	{
		racers[i].startFunc([&published, &mutex, &carried, i]()
		{
			carried[i] = raceShutdownAndClose(published, mutex, i, CONNECTIONS_PER_RACER);
		});
	}

	bool keptOpened = true;
	std::vector<std::pair<StreamSocket, StreamSocket>> kept;
	for (int i = 0; i < KEPT_CONNECTIONS && keptOpened; ++i)
	{
		StreamSocket client;
		StreamSocket peer;
		keptOpened = openConnection(listener, client, peer);
		if (keptOpened) kept.emplace_back(client, peer);
	}
	for (auto& racer: racers)
	{
		racer.join();
	}

	const bool keptCarry = std::ranges::all_of(kept, [](auto& connection)
	{
		return echoes(connection.first, connection.second);
	});

	assertTrue (keptOpened);
	assertTrue (std::ranges::all_of(carried, std::identity()));
	assertTrue (keptCarry);
}


void SocketTest::testAbortConnectionDuringReceive()
{
	// The peer sends nothing and keeps the connection, so that only the abort ends the receive.
	ServerSocket listener(SocketAddress("127.0.0.1", 0));
	for (const long delay: ABORT_DELAYS)
	{
		StreamSocket ss;
		StreamSocket peer;
		assertTrue (openConnection(listener, ss, peer));

		const AbortedCall receive = abortDuring(ss, [&ss]()
		{
			char c = 0;
			ss.receiveBytes(&c, 1);
		}, delay);

		assertTrue (receive.abortTime < Timespan(0, 100000));
		assertTrue (receive.ended);
		assertFalse (receive.timedOut);
	}
}


void SocketTest::testAbortConnectionDuringSend()
{
	// The peer reads nothing and keeps the connection, so that a send waits once the buffers are full.
	constexpr int BUFFER_SIZE = 64*1024;
	const std::string data(BUFFER_SIZE, 'x');
	ServerSocket listener(SocketAddress("127.0.0.1", 0));
	listener.setReceiveBufferSize(BUFFER_SIZE);
	for (const long delay: ABORT_DELAYS)
	{
		StreamSocket ss;
		StreamSocket peer;
		assertTrue (openConnection(listener, ss, peer));
		ss.setSendBufferSize(BUFFER_SIZE);
		ss.setSendTimeout(Timespan(5, 0));

		const AbortedCall send = abortDuring(ss, [&ss, &data]()
		{
			while (ss.sendBytes(data.data(), static_cast<int>(data.size())) > 0) {}
		}, delay);

		assertTrue (send.abortTime < Timespan(0, 100000));
		assertTrue (send.ended);
		assertFalse (send.timedOut);
	}
}


void SocketTest::testAbortConnectionDuringSendFile()
{
	// The peer reads nothing and keeps the connection, and the file does not fit into the buffers.
	constexpr int BUFFER_SIZE = 64*1024;
	Poco::TemporaryFile file;
	Poco::FileOutputStream ostr(file.path());
	ostr << std::string(4*1024*1024, 'x');
	ostr.close();

	ServerSocket listener(SocketAddress("127.0.0.1", 0));
	listener.setReceiveBufferSize(BUFFER_SIZE);
	for (const long delay: ABORT_DELAYS)
	{
		StreamSocket ss;
		StreamSocket peer;
		assertTrue (openConnection(listener, ss, peer));
		ss.setSendBufferSize(BUFFER_SIZE);
		ss.setSendTimeout(Timespan(5, 0));
		Poco::FileInputStream istr(file.path());

		const AbortedCall send = abortDuring(ss, [&ss, &istr]() { ss.sendFile(istr); }, delay);

		assertTrue (send.abortTime < Timespan(0, 100000));
		assertTrue (send.ended);
		assertFalse (send.timedOut);
	}
}


#if defined(POCO_OS_FAMILY_WINDOWS) || (POCO_OS == POCO_OS_LINUX)
// Not every other system ends an accept when the listening socket is shut down.
void SocketTest::testAbortConnectionDuringAccept()
{
	// No client connects, so that only the abort ends the accept.
	ServerSocket listener(SocketAddress("127.0.0.1", 0));
	const SocketAddress address = listener.address();
	Poco::Thread acceptor;
	acceptor.startFunc([&listener]()
	{
		try
		{
			listener.acceptConnection();
		}
		catch (Poco::Exception&)
		{
		}
	});

	assertTrue (abortUntilEnded(listener, acceptor, [&address]()
	{
		StreamSocket client;
		client.connect(address, Timespan(5, 0));
	}));
}
#endif


void SocketTest::testAbortConnectionDuringPoll()
{
	// The peer sends nothing and keeps the connection, so that only the abort ends the poll.
	ServerSocket listener(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	StreamSocket peer;
	assertTrue (openConnection(listener, ss, peer));

	Poco::Thread poller;
	poller.startFunc([&ss]()
	{
		try
		{
			ss.poll(Timespan(5, 0), Socket::SELECT_READ);
		}
		catch (Poco::Exception&)
		{
		}
	});

	assertTrue (abortUntilEnded(ss, poller));
}


void SocketTest::testAbortConnectionDuringConnect()
{
	ServerSocket listener(SocketAddress("127.0.0.1", 0), 1);
	std::vector<StreamSocket> backlog;
	if (!fillBacklog(listener, backlog)) return;

	StreamSocket ss;
	bool connected = false;
	bool timedOut = false;
	Poco::Thread connector;
	connector.startFunc([&ss, &listener, &connected, &timedOut]()
	{
		try
		{
			ss.connect(listener.address(), Timespan(5, 0));
			connected = true;
		}
		catch (TimeoutException&)
		{
			timedOut = true;
		}
		catch (Poco::Exception&)
		{
		}
	});

	assertTrue (abortUntilEnded(ss, connector));
	assertFalse (connected);
	assertFalse (timedOut);
}


#if defined(POCO_OS_FAMILY_WINDOWS) || (POCO_OS == POCO_OS_LINUX)
// Not every other system ends such a connect when its socket is shut down.
void SocketTest::testAbortConnectionDuringConnectNoTimeout()
{
	ServerSocket listener(SocketAddress("127.0.0.1", 0), 1);
	const SocketAddress address = listener.address();
	std::vector<StreamSocket> backlog;
	if (!fillBacklog(listener, backlog)) return;

	StreamSocket ss;
	Poco::Thread connector;
	connector.startFunc([&ss, &address]()
	{
		try
		{
			ss.connect(address);
		}
		catch (Poco::Exception&)
		{
		}
	});

	// without the listening socket the connect is refused
	assertTrue (abortUntilEnded(ss, connector, [&listener]() { listener.close(); }));
}
#endif


void SocketTest::testAbortConnectionBeforeConnect()
{
	// Like an abort that comes after connect() has created the native socket and
	// before the system call: neither overload returns as if it had connected.
	const Timespan timeout(5, 0);
	ServerSocket listener(SocketAddress("127.0.0.1", 0));
	for (const bool withTimeout: {false, true})
	{
		StreamSocket ss(SocketAddress::IPv4);
		ss.impl()->abortConnection();
		bool aborted = false;
		try
		{
			if (withTimeout) ss.connect(listener.address(), timeout);
			else ss.connect(listener.address());
		}
		catch (ConnectionAbortedException&)
		{
			aborted = true;
		}
		assertTrue (aborted);

		// a socket that was closed connects again
		ss.close();
		ss.connect(listener.address(), timeout);
		assertEqual (1, ss.sendBytes("x", 1));
	}

	// It does not wait for a server that does not answer, either.
	ServerSocket silent(SocketAddress("127.0.0.1", 0), 1);
	std::vector<StreamSocket> backlog;
	if (!fillBacklog(silent, backlog)) return;
	StreamSocket ss(SocketAddress::IPv4);
	ss.impl()->abortConnection();
	try
	{
		ss.connect(silent.address(), timeout);
		fail ("a connect after an abort must throw");
	}
	catch (ConnectionAbortedException&)
	{
	}
}


void SocketTest::testAbortConnectionConnectStress()
{
	// One abort in each round, at another moment of the connect, also between two of
	// its system calls. No server answers: only the abort ends the connect.
	constexpr int ROUNDS = 128;
	constexpr int DELAYS = 64;
	constexpr Poco::Clock::ClockDiff DELAY_STEP = 4;
	constexpr long END_TIMEOUT = 1000;
	ServerSocket listener(SocketAddress("127.0.0.1", 0), 1);
	std::vector<StreamSocket> backlog;
	if (!fillBacklog(listener, backlog)) return;
	for (int round = 0; round < ROUNDS; ++round)
	{
		StreamSocket ss;
		bool connected = false;
		Poco::Thread connector;
		connector.startFunc([&ss, &listener, &connected]()
		{
			try
			{
				ss.connect(listener.address(), Timespan(5, 0));
				connected = true;
			}
			catch (Poco::Exception&)
			{
			}
		});

		// there is nothing to abort before the connect has created the native socket
		while (connector.isRunning() && !ss.impl()->initialized()) Poco::Thread::yield();
		const Poco::Clock created;
		while (!created.isElapsed(DELAY_STEP*(round % DELAYS))) {}
		ss.impl()->abortConnection();
		const bool ended = connector.tryJoin(END_TIMEOUT);
		connector.join();
		assertTrue (ended);
		assertFalse (connected);
	}
}


void SocketTest::testAbortConnectionClosed()
{
	StreamSocket withoutNativeSocket;
	withoutNativeSocket.impl()->abortConnection();

	StreamSocket notConnected(SocketAddress::IPv4);
	notConnected.impl()->abortConnection();

	EchoServer echoServer;
	StreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", echoServer.port()));
	ss.impl()->abortConnection();
	ss.impl()->abortConnection();
	ss.close();
	ss.impl()->abortConnection();
}


#if defined(POCO_OS_FAMILY_UNIX)
void SocketTest::testSendRaisesNoSignal()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	ss.shutdownSend();

	char data[] = "data";
	const Poco::Net::SocketBufVec buffers{Poco::Net::Socket::makeBuffer(data, sizeof(data))};
	const SocketAddress address = server.address();
	const std::vector<std::function<void()>> sends =
	{
		[&] { ss.sendBytes(data, sizeof(data)); },
		[&] { ss.sendBytes(buffers); },
		[&] { ss.sendUrgent('x'); },
		[&] { ss.impl()->sendTo(data, sizeof(data), address); },
		[&] { ss.impl()->sendTo(buffers, address); }
	};

	PipeSignalCounter counter;
	for (const auto& send: sends)
	{
		try
		{
			send();
			fail("the sending side is shut down - must throw");
		}
		catch (Poco::IOException&)
		{
		}
		assertEqual (0, counter.count());
	}
}


// Not on Windows: Winsock does not end a blocked send at a shutdown.
void SocketTest::testShutdownEndsSendAfterPeerShutdownSend()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket client(server.address());
	StreamSocket ss = server.acceptConnection();
	ss.setReceiveTimeout(Timespan(5, 0));
	client.shutdownSend();
	char c = 0;
	assertTrue (ss.receiveBytes(&c, 1) == 0);

	std::atomic<int> sends{0};
	Poco::Thread sender;
	sender.startFunc([&ss, &sends]()
	{
		const std::vector<char> block(65536, 'x');
		try
		{
			while (ss.sendBytes(block.data(), static_cast<int>(block.size())) > 0) ++sends;
		}
		catch (Poco::Exception&)
		{
		}
	});

	// the client does not read, so the sender blocks
	int current = 0;
	const bool senderBlocked = CppUnit::waitForCondition([&sends, &current]
	{
		const int previous = std::exchange(current, sends.load());
		return previous > 0 && previous == current;
	}, 10000);

	bool isShutDown = true;
	try
	{
		ss.shutdown();
	}
	catch (Poco::Exception&)
	{
		isShutDown = false;
	}
	const bool senderEnded = sender.tryJoin(10000);

	// ends the sender if the shutdown did not
	client.setLinger(true, 0);
	client.close();
	sender.join();

	assertTrue (senderBlocked);
	assertTrue (isShutDown);
	assertTrue (senderEnded);
}


void SocketTest::testReceiveInterruptedWithTimeout()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	ss.setReceiveTimeout(Timespan(0, 500000));

	Timespan elapsed;
	const bool timedOut = timesOutWhileInterrupted([&ss]
		{
			char buffer[256];
			ss.receiveBytes(buffer, sizeof(buffer));
		}, elapsed);

	// the signals do not restart the receive timeout
	assertTrue (timedOut);
	assertTrue (elapsed < Timespan(2, 0));
}


void SocketTest::testReceiveWaitAllInterruptedKeepsTimeout()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();
	ss.setReceiveTimeout(Timespan(0, 500000));
	const Timespan configured = ss.getReceiveTimeout();

	InterruptingSignal signal;

	// the signal interrupts the receive, then only one of the two bytes arrives
	const pthread_t receiver = pthread_self();
	Poco::Thread peerThread;
	peerThread.startFunc([&peer, receiver]
		{
			Poco::Thread::sleep(200);
			pthread_kill(receiver, SIGUSR1);
			Poco::Thread::sleep(200);
			try
			{
				peer.sendBytes("x", 1);
			}
			catch (Poco::Exception&)
			{
				peer.close();
			}
		});

	char buffer[2];
	int n = -1;
	bool timedOut = false;
	const Poco::Clock start;
	try
	{
		n = ss.receiveBytes(buffer, sizeof(buffer), MSG_WAITALL);
	}
	catch (TimeoutException&)
	{
		timedOut = true;
	}
	catch (Poco::Exception&)
	{
	}
	const Timespan elapsed = start.elapsed();
	peerThread.join();

	// the repeated receive waits only for the rest of the receive timeout
	assertTrue (n == 1 || timedOut);
	assertTrue (elapsed < Timespan(0, 750000));
	assertTrue (ss.getReceiveTimeout() == configured);
}


void SocketTest::testSendInterruptedWithTimeout()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	ss.setSendTimeout(Timespan(0, 500000));

	Timespan elapsed;
	const bool timedOut = timesOutWhileInterrupted([&ss]
		{
			// the peer does not read, so a send blocks once the buffers are full
			const Buffer<char> data(65536);
			const Poco::Clock start;
			while (start.elapsed() < 10000000)
			{
				ss.sendBytes(data.begin(), static_cast<int>(data.size()));
			}
		}, elapsed);

	assertTrue (timedOut);
	assertTrue (elapsed < Timespan(2, 0));
}


void SocketTest::testSendFileInterrupted()
{
	const std::string content = patternedContent(4*1024*1024);
	Poco::TemporaryFile file;
	writeFile(file.path(), content);

	InterruptingSignal signal;
	for (const Timespan& sendTimeout: {Timespan(), Timespan(30, 0)})
	{
		StreamSocket ss;
		StreamSocket peer;
		assertTrue (openSmallConnection(ss, peer));
		ss.setSendTimeout(sendTimeout);

		Poco::FileInputStream istr(file.path());
		std::streamsize sent = -1;
		bool interrupted = false;
		std::string received;
		{
			Interrupter interrupter(pthread_self());
			Poco::Thread interrupterThread;
			interrupterThread.start(interrupter);
			const JoinGuard joinInterrupter(interrupterThread);

			// the peer reads only after five signals, and the signals go on until the send returns
			Poco::Thread reader;
			reader.startFunc([&interrupter, &interrupted, &peer, &received]
			{
				interrupted = CppUnit::waitForCondition([&interrupter] { return interrupter.count() >= 5; }, 10000, 10);
				received = receiveAll(peer);
				// ends a transfer that is not complete
				peer.close();
			});
			const JoinGuard joinReader(reader);

			try
			{
				sent = ss.sendFile(istr);
			}
			catch (Poco::Exception&)
			{
			}
			interrupter.stop();
			ss.shutdownSend();
		}
		assertTrue (sent == static_cast<std::streamsize>(content.size()));
		assertTrue (interrupted);
		assertTrue (received == content);
	}
}


void SocketTest::testSendFileInterruptedTimeout()
{
	StreamSocket ss;
	StreamSocket peer;
	assertTrue (openSmallConnection(ss, peer));
	ss.setSendTimeout(Timespan(0, 500000));

	Poco::TemporaryFile file;
	writeFile(file.path(), std::string(4*1024*1024, 'x'));
	Poco::FileInputStream istr(file.path());

	Timespan elapsed;
	const bool timedOut = timesOutWhileInterrupted([&ss, &istr] { ss.sendFile(istr); }, elapsed);

	assertTrue (timedOut);
	assertTrue (elapsed < Timespan(2, 0));
}


void SocketTest::testSendFileInterruptedSlowReader()
{
	StreamSocket ss;
	StreamSocket peer;
	assertTrue (openSmallConnection(ss, peer));
	ss.setSendTimeout(Timespan(4, 0));

	const std::string content = patternedContent(1024*1024);
	Poco::TemporaryFile file;
	writeFile(file.path(), content);
	Poco::FileInputStream istr(file.path());

	InterruptingSignal signal;
	std::streamsize sent = -1;
	std::string received;
	{
		const pthread_t sender = pthread_self();
		Poco::Thread reader;
		reader.startFunc([&peer, &received, sender]
		{
			// After the first signal the sender waits without progress. The second one leaves
			// less of the send timeout than the reader pauses, but the pause is shorter than the timeout.
			Poco::Thread::sleep(100);
			pthread_kill(sender, SIGUSR1);
			Poco::Thread::sleep(2600);
			pthread_kill(sender, SIGUSR1);
			std::string part(65536, '\0');
			const int n = peer.receiveBytes(part.data(), static_cast<int>(part.size()));
			received.assign(part, 0, static_cast<std::size_t>(std::max(n, 0)));
			Poco::Thread::sleep(2400);
			received += receiveAll(peer);
		});
		const JoinGuard joinReader(reader);
		try
		{
			sent = ss.sendFile(istr);
		}
		catch (Poco::Exception&)
		{
		}
		ss.shutdownSend();
	}
	assertTrue (sent == static_cast<std::streamsize>(content.size()));
	assertTrue (received == content);
}


void SocketTest::testReceiveFromInterruptedWithTimeout()
{
	DatagramSocket ds(SocketAddress("127.0.0.1", 0), false);
	ds.setReceiveTimeout(Timespan(0, 500000));

	Timespan elapsed;
	const bool timedOut = timesOutWhileInterrupted([&ds]
		{
			char buffer[256];
			SocketAddress sender;
			ds.receiveFrom(buffer, sizeof(buffer), sender);
		}, elapsed);

	assertTrue (timedOut);
	assertTrue (elapsed < Timespan(2, 0));
}


void SocketTest::testAcceptInterruptedWithTimeout()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	server.setReceiveTimeout(Timespan(0, 500000));

#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_ANDROID
	// Linux applies the receive timeout of the listening socket to accept()
	Timespan elapsed;
	const bool timedOut = timesOutWhileInterrupted([&server]
		{
			StreamSocket accepted = server.acceptConnection();
		}, elapsed);

	assertTrue (timedOut);
	assertTrue (elapsed < Timespan(2, 0));

	// without signals, the expired timeout is reported in the same way
	const Poco::Clock start;
	try
	{
		StreamSocket accepted = server.acceptConnection();
		fail("accept must time out");
	}
	catch (TimeoutException&)
	{
	}
	assertTrue (start.elapsed() < 2000000);
#else
	// accept() has no timeout here, so an interrupted accept keeps waiting:
	// the client connects only after the receive timeout has passed
	const SocketAddress address = server.address();
	StreamSocket client;
	Poco::Thread clientThread;
	clientThread.startFunc([&client, &address]
		{
			Poco::Thread::sleep(1000);
			try
			{
				client.connect(address);
			}
			catch (Poco::Exception&)
			{
			}
		});

	bool accepted = false;
	Timespan elapsed;
	const bool timedOut = timesOutWhileInterrupted([&server, &accepted]
		{
			StreamSocket ss = server.acceptConnection();
			accepted = true;
		}, elapsed);
	clientThread.join();

	assertFalse (timedOut);
	assertTrue (accepted);
#endif
}


void SocketTest::testReceiveInterruptedNoTimeout()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();

	InterruptingSignal signal;

	// the peer sends only after the receive was interrupted a number of times
	const pthread_t receiver = pthread_self();
	Poco::Thread peerThread;
	peerThread.startFunc([&peer, receiver]
		{
			for (int i = 0; i < 5; i++)
			{
				Poco::Thread::sleep(100);
				pthread_kill(receiver, SIGUSR1);
			}
			try
			{
				peer.sendBytes("pong", 4);
			}
			catch (Poco::Exception&)
			{
				peer.close();
			}
		});

	char buffer[256];
	int n = -1;
	try
	{
		n = ss.receiveBytes(buffer, sizeof(buffer));
	}
	catch (Poco::Exception&)
	{
	}
	peerThread.join();

	assertEqual (4, n);
	assertEqual (std::string("pong"), std::string(buffer, n));
}


void SocketTest::testPollInterruptedNoTimeout()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();

	InterruptingSignal signal;

	// the peer sends only after the poll was interrupted a number of times
	const pthread_t poller = pthread_self();
	Poco::Thread peerThread;
	peerThread.startFunc([&peer, poller]
		{
			for (int i = 0; i < 5; i++)
			{
				Poco::Thread::sleep(100);
				pthread_kill(poller, SIGUSR1);
			}
			try
			{
				peer.sendBytes("pong", 4);
			}
			catch (Poco::Exception&)
			{
				peer.close();
			}
		});

	bool readable = false;
	try
	{
		readable = ss.poll(Timespan(-1, 0), Socket::SELECT_READ);
	}
	catch (Poco::Exception&)
	{
	}
	peerThread.join();

	// the signals do not end a poll without a timeout
	assertTrue (readable);
}


void SocketTest::testSelectInterruptedNoTimeout()
{
	static constexpr long INTERRUPT_AFTER_MS = 100;
	static constexpr long SEND_AFTER_MS = 300;
	static constexpr long MIN_ELAPSED_MS = 250;

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();

	InterruptingSignal signal;

	// the peer sends only after the select was interrupted
	const pthread_t poller = pthread_self();
	const Poco::Clock start;
	Poco::Thread peerThread;
	peerThread.startFunc([&peer, poller]
		{
			Poco::Thread::sleep(INTERRUPT_AFTER_MS);
			pthread_kill(poller, SIGUSR1);
			Poco::Thread::sleep(SEND_AFTER_MS - INTERRUPT_AFTER_MS);
			try
			{
				peer.sendBytes("x", 1);
			}
			catch (Poco::Exception&)
			{
				peer.close();
			}
		});

	Socket::SocketList readList{ss};
	Socket::SocketList writeList;
	Socket::SocketList exceptList;
	int ready = 0;
	std::string selectError;
	try
	{
		ready = Socket::select(readList, writeList, exceptList, Timespan(-1, 0));
	}
	catch (const Poco::Exception& exc)
	{
		selectError = exc.displayText();
	}
	const Timespan elapsed = start.elapsed();
	peerThread.join();

	if (!selectError.empty()) failmsg(selectError);
	// the signal does not end a select without a timeout
	assertEqual (1, ready);
	assertTrue (readList.size() == 1);
	assertTrue (readList[0] == ss);
	assertTrue (elapsed.totalMilliseconds() >= MIN_ELAPSED_MS);
}


void SocketTest::testPollClosedDescriptor()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());
	// The socket object closes the descriptor number again; no other thread of the test opens a descriptor in between.
	::close(ss.impl()->sockfd());

	try
	{
		ss.poll(Timespan(), Socket::SELECT_WRITE);
		fail("a descriptor that is not open must throw");
	}
	catch (Poco::IOException&)
	{
	}
}


void SocketTest::testPollAtFdLimit()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss(server.address());

	bool exhausted = false;
	bool writable = false;
	std::string error;
	{
		const NoFreeDescriptor noFreeDescriptor(ss.impl()->sockfd());
		exhausted = ::dup(ss.impl()->sockfd()) == -1;
		try
		{
			writable = ss.poll(Timespan(), Socket::SELECT_WRITE);
		}
		catch (Poco::Exception& exc)
		{
			error = exc.displayText();
		}
	}

	assertTrue (exhausted);
	assertEqual (std::string(), error);
	assertTrue (writable);
}


#if defined(MSG_DONTWAIT)
void SocketTest::testReceiveDontWaitBlocking()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();
	ss.setReceiveTimeout(Timespan(5, 0));

	// nothing to receive: the calls return -1 and neither wait nor throw
	char c = 0;
	Buffer<char> buffer(16);
	const Poco::Clock start;
	assertEqual (-1, ss.receiveBytes(&c, 1, MSG_DONTWAIT));
	assertEqual (-1, ss.receiveBytes(buffer, MSG_DONTWAIT, Timespan(5, 0)));
	Buffer<char> empty(0);
	assertEqual (-1, ss.receiveBytes(empty, MSG_DONTWAIT, Timespan(5, 0)));

	DatagramSocket ds(SocketAddress("127.0.0.1", 0), false);
	ds.setReceiveTimeout(Timespan(5, 0));
	SocketAddress sender;
	assertEqual (-1, ds.receiveFrom(&c, 1, sender, MSG_DONTWAIT));
	assertTrue (start.elapsed() < 2000000);

	assertEqual (1, peer.sendBytes("x", 1));
	assertTrue (ss.poll(Timespan(5, 0), Socket::SELECT_READ));
	assertEqual (1, ss.receiveBytes(&c, 1, MSG_DONTWAIT | MSG_PEEK));
	assertEqual ('x', c);
	assertEqual (1, ss.receiveBytes(&c, 1, MSG_DONTWAIT));
}


void SocketTest::testSendDontWaitBlocking()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();
	// ends the test where a send waits although it must not
	ss.setSendTimeout(Timespan(5, 0));

	// The peer does not read, so a send fails once the buffers are full.
	// A block this small is never sent in part with a wait for the rest.
	Buffer<char> data(1024);
	for (std::size_t i = 0; i < data.size(); i++) data[i] = static_cast<char>(i % 251);
	std::vector<char> expected;
	int rc = 0;
	const Poco::Clock start;
	while (rc >= 0 && start.elapsed() < 10000000)
	{
		rc = ss.sendBytes(data.begin(), static_cast<int>(data.size()), MSG_DONTWAIT);
		if (rc > 0) expected.insert(expected.end(), data.begin(), data.begin() + rc);
	}
	assertEqual (-1, rc);
	assertTrue (start.elapsed() < 2000000);
	assertFalse (expected.empty());
	ss.shutdownSend();

	// what the calls reported as sent is what the peer receives
	peer.setReceiveTimeout(Timespan(5, 0));
	std::vector<char> received;
	int n = 0;
	do
	{
		n = peer.receiveBytes(data.begin(), static_cast<int>(data.size()));
		if (n > 0) received.insert(received.end(), data.begin(), data.begin() + n);
	}
	while (n > 0);
	assertTrue (expected == received);
}
#endif // MSG_DONTWAIT
#endif


#if defined(POCO_OS_FAMILY_WINDOWS)
void SocketTest::testPollInterruptedByClose()
{
	const Timespan CLOSE_DELAY(0, 200000);
	const Timespan POLL_TIMEOUT(10, 0);

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();

	// another thread closes the socket poll() waits on, as
	// HTTPServerConnection::onServerStopped() does to abort a connection;
	// the test pins what that function relies on, not a supported use of a socket
	Poco::Event pollStarts;
	Poco::Thread closerThread;
	closerThread.startFunc([&ss, &pollStarts, CLOSE_DELAY]
		{
			pollStarts.wait();
			// nothing reports that poll() waits: the pause lets it begin
			Poco::Thread::sleep(static_cast<long>(CLOSE_DELAY.totalMilliseconds()));
			ss.close();
		});

	bool closeReported = false;
	pollStarts.set();
	try
	{
		ss.poll(POLL_TIMEOUT, Socket::SELECT_READ);
	}
	catch (Poco::IOException& exc)
	{
		closeReported = exc.code() == POCO_ENOTSOCK;
	}
	catch (Poco::Exception&)
	{
	}
	closerThread.join();

	// without the close, poll() returns false after its timeout
	assertTrue (closeReported);
}


void SocketTest::testPollUrgentDataNotReadable()
{
	const Timespan ARRIVAL_TIMEOUT(10, 0);
	const Timespan NO_DATA_WAIT(0, 100000);

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket ss;
	ss.connect(server.address());
	StreamSocket peer = server.acceptConnection();
	peer.sendUrgent('!');

	// select() reports in its exception set that the urgent data has arrived
	fd_set fdExcept;
	FD_ZERO(&fdExcept);
	FD_SET(ss.impl()->sockfd(), &fdExcept);
	timeval arrivalTimeout;
	arrivalTimeout.tv_sec = static_cast<long>(ARRIVAL_TIMEOUT.totalSeconds());
	arrivalTimeout.tv_usec = static_cast<long>(ARRIVAL_TIMEOUT.useconds());
	assertEqual (1, ::select(0, nullptr, nullptr, &fdExcept, &arrivalTimeout));

	// a receive would wait: there is no normal data
	assertTrue (!ss.poll(NO_DATA_WAIT, Socket::SELECT_READ));
}
#endif // POCO_OS_FAMILY_WINDOWS


void SocketTest::onReadable(bool& b)
{
	if (b) ++_notToReadable;
	else ++_readableToNot;
};


void SocketTest::onWritable(bool& b)
{
	if (b) ++_notToWritable;
	else ++_writableToNot;
}


void SocketTest::assertSocketError(int code, const std::string& arg, const std::string& name, const std::string& message)
{
	try
	{
		SocketErrorReporter::error(code, arg);
		fail("must throw");
	}
	catch (const Poco::Exception& exc)
	{
		assertEqual (name, std::string(exc.name()));
		assertMessageEqual (message, exc.message());
	}
}


void SocketTest::setUp()
{
	_readableToNot = 0;
	_notToReadable = 0;
	_writableToNot = 0;
	_notToWritable = 0;
}


void SocketTest::tearDown()
{
}


CppUnit::Test* SocketTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("SocketTest");

	CppUnit_addTest(pSuite, SocketTest, testEcho);
	CppUnit_addTest(pSuite, SocketTest, testPeek);
	CppUnit_addTest(pSuite, SocketTest, testMoveSocket);
	CppUnit_addTest(pSuite, SocketTest, testMoveStreamSocket);
	CppUnit_addTest(pSuite, SocketTest, testMoveServerSocket);
	CppUnit_addTest(pSuite, SocketTest, testMovedFromSocketThrows);
	CppUnit_addTest(pSuite, SocketTest, testCloseMovedFromSocket);
	CppUnit_addTest(pSuite, SocketTest, testMoveHolderInVector);
	CppUnit_addTest(pSuite, SocketTest, testMoveConversion);
	CppUnit_addTest(pSuite, SocketTest, testMoveSubclass);
	CppUnit_addTest(pSuite, SocketTest, testConversionsAreExplicit);
	CppUnit_addTest(pSuite, SocketTest, testSocketWithoutImpl);
	CppUnit_addTest(pSuite, SocketTest, testSwap);
	CppUnit_addTest(pSuite, SocketTest, testMovedFromAddress);
	CppUnit_addTest(pSuite, SocketTest, testPoll);
	CppUnit_addTest(pSuite, SocketTest, testPollModes);
	CppUnit_addTest(pSuite, SocketTest, testPollStress);
	CppUnit_addTest(pSuite, SocketTest, testAvailable);
	CppUnit_addTest(pSuite, SocketTest, testFIFOBuffer);
	CppUnit_addTest(pSuite, SocketTest, testConnect);
	CppUnit_addTest(pSuite, SocketTest, testConnectRefused);
	CppUnit_addTest(pSuite, SocketTest, testConnectRefusedNB);
	CppUnit_addTest(pSuite, SocketTest, testConnectRefusedWithTimeout);
	CppUnit_addTest(pSuite, SocketTest, testConnectTimeoutErrorNamesAddress);
	CppUnit_addTest(pSuite, SocketTest, testBindErrorNamesAddress);
	CppUnit_addTest(pSuite, SocketTest, testErrorNamesArgument);
	CppUnit_addTest(pSuite, SocketTest, testErrorWithoutArgumentKeepsText);
	CppUnit_addTest(pSuite, SocketTest, testNonBlocking);
	CppUnit_addTest(pSuite, SocketTest, testAddress);
	CppUnit_addTest(pSuite, SocketTest, testAssign);
	CppUnit_addTest(pSuite, SocketTest, testTimeout);
	CppUnit_addTest(pSuite, SocketTest, testBufferSize);
	CppUnit_addTest(pSuite, SocketTest, testOptions);
	CppUnit_addTest(pSuite, SocketTest, testOptionsAfterShutdown);
	CppUnit_addTest(pSuite, SocketTest, testPeerAddressAfterPeerReset);
	CppUnit_addTest(pSuite, SocketTest, testKeepAliveParams);

#if defined(POCO_TEST_DEPRECATED)
	CppUnit_addTest(pSuite, SocketTest, testSelect);
	CppUnit_addTest(pSuite, SocketTest, testSelect2);
	CppUnit_addTest(pSuite, SocketTest, testSelect3);
#endif

	CppUnit_addTest(pSuite, SocketTest, testEchoUnixLocal);
	CppUnit_addTest(pSuite, SocketTest, testUnixLocalAbstract);
	CppUnit_addTest(pSuite, SocketTest, testUseFd);
	CppUnit_addTest(pSuite, SocketTest, testReleaseSocket);
	CppUnit_addTest(pSuite, SocketTest, testSendFile);
	CppUnit_addTest(pSuite, SocketTest, testSendFileLarge);
	CppUnit_addTest(pSuite, SocketTest, testSendFileRange);
	CppUnit_addTest(pSuite, SocketTest, testSendFileTruncated);
	CppUnit_addTest(pSuite, SocketTest, testSendFileNonBlocking);
	CppUnit_addTest(pSuite, SocketTest, testSendFileTimeout);
	CppUnit_addTest(pSuite, SocketTest, testSendFileFromStartAfterRead);
	CppUnit_addTest(pSuite, SocketTest, testSendFileToSeveralPeers);
	CppUnit_addTest(pSuite, SocketTest, testSendFileFailedConnection);
	CppUnit_addTest(pSuite, SocketTest, testCloseOnExec);
	CppUnit_addTest(pSuite, SocketTest, testReceiveNonBlockingIgnoresTimeout);
	CppUnit_addTest(pSuite, SocketTest, testPollNegativeTimeoutBelowOneMillisecond);
	CppUnit_addTest(pSuite, SocketTest, testSelectNegativeTimeoutBelowOneMillisecond);
	CppUnit_addTest(pSuite, SocketTest, testSelectTimeoutBeyondIntMilliseconds);
	CppUnit_addTest(pSuite, SocketTest, testSelectClosedSocket);
	CppUnit_addTest(pSuite, SocketTest, testShutdownDuringClose);
	CppUnit_addTest(pSuite, SocketTest, testShutdownCloseStress);
	CppUnit_addTest(pSuite, SocketTest, testAbortConnectionDuringReceive);
	CppUnit_addTest(pSuite, SocketTest, testAbortConnectionDuringSend);
	CppUnit_addTest(pSuite, SocketTest, testAbortConnectionDuringSendFile);
#if defined(POCO_OS_FAMILY_WINDOWS) || (POCO_OS == POCO_OS_LINUX)
	CppUnit_addTest(pSuite, SocketTest, testAbortConnectionDuringAccept);
#endif
	CppUnit_addTest(pSuite, SocketTest, testAbortConnectionDuringPoll);
	CppUnit_addTest(pSuite, SocketTest, testAbortConnectionDuringConnect);
#if defined(POCO_OS_FAMILY_WINDOWS) || (POCO_OS == POCO_OS_LINUX)
	CppUnit_addTest(pSuite, SocketTest, testAbortConnectionDuringConnectNoTimeout);
#endif
	CppUnit_addTest(pSuite, SocketTest, testAbortConnectionBeforeConnect);
	CppUnit_addTest(pSuite, SocketTest, testAbortConnectionConnectStress);
	CppUnit_addTest(pSuite, SocketTest, testAbortConnectionClosed);
#if defined(POCO_OS_FAMILY_UNIX)
	CppUnit_addTest(pSuite, SocketTest, testSendRaisesNoSignal);
	CppUnit_addTest(pSuite, SocketTest, testShutdownEndsSendAfterPeerShutdownSend);
	CppUnit_addTest(pSuite, SocketTest, testReceiveInterruptedWithTimeout);
	CppUnit_addTest(pSuite, SocketTest, testReceiveWaitAllInterruptedKeepsTimeout);
	CppUnit_addTest(pSuite, SocketTest, testSendInterruptedWithTimeout);
	CppUnit_addTest(pSuite, SocketTest, testSendFileInterrupted);
	CppUnit_addTest(pSuite, SocketTest, testSendFileInterruptedTimeout);
	CppUnit_addTest(pSuite, SocketTest, testSendFileInterruptedSlowReader);
	CppUnit_addTest(pSuite, SocketTest, testReceiveFromInterruptedWithTimeout);
	CppUnit_addTest(pSuite, SocketTest, testAcceptInterruptedWithTimeout);
	CppUnit_addTest(pSuite, SocketTest, testReceiveInterruptedNoTimeout);
	CppUnit_addTest(pSuite, SocketTest, testPollInterruptedNoTimeout);
	CppUnit_addTest(pSuite, SocketTest, testSelectInterruptedNoTimeout);
	CppUnit_addTest(pSuite, SocketTest, testPollClosedDescriptor);
	CppUnit_addTest(pSuite, SocketTest, testPollAtFdLimit);
#if defined(MSG_DONTWAIT)
	CppUnit_addTest(pSuite, SocketTest, testReceiveDontWaitBlocking);
	CppUnit_addTest(pSuite, SocketTest, testSendDontWaitBlocking);
#endif
#endif
#if defined(POCO_OS_FAMILY_WINDOWS)
	CppUnit_addTest(pSuite, SocketTest, testPollInterruptedByClose);
	CppUnit_addTest(pSuite, SocketTest, testPollUrgentDataNotReadable);
#endif

	return pSuite;
}
