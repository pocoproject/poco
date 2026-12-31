//
// SecureStreamSocketTest.cpp
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SecureStreamSocketTest.h"
#include "ErrorQueueCleaner.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/TCPServer.h"
#include "Poco/Net/TCPServerConnection.h"
#include "Poco/Net/TCPServerConnectionFactory.h"
#include "Poco/Net/TCPServerParams.h"
#include "Poco/Net/SecureStreamSocket.h"
#include "Poco/Net/SecureStreamSocketImpl.h"
#include "Poco/Net/SecureServerSocket.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketNotification.h"
#include "Poco/Net/SocketReactor.h"
#include "Poco/Net/SocketStream.h"
#include "Poco/Net/StreamSocketImpl.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/RejectCertificateHandler.h"
#include "Poco/Net/AcceptCertificateHandler.h"
#include "Poco/Net/Session.h"
#include "Poco/Net/SSLManager.h"
#include "Poco/Net/SSLException.h"
#include "Poco/Net/NetworkInterface.h"
#include "Poco/Net/NetException.h"
#include "Poco/Util/Application.h"
#include "Poco/Util/AbstractConfiguration.h"
#include "Poco/Buffer.h"
#include "Poco/Exception.h"
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include "Poco/Event.h"
#include "Poco/Clock.h"
#include "Poco/Timestamp.h"
#include "Poco/Timespan.h"
#include "Poco/File.h"
#include "Poco/TemporaryFile.h"
#include "Poco/FileStream.h"
#include "Poco/Mutex.h"
#include "Poco/AutoPtr.h"
#include "Poco/NObserver.h"
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <atomic>
#include <cerrno>
#include <functional>
#include <iostream>
#include <type_traits>
#include <utility>
#include <vector>
#if defined(POCO_OS_FAMILY_UNIX)
#include <csignal>
#include <pthread.h>
#endif


using Poco::Net::TCPServer;
using Poco::Net::TCPServerConnection;
using Poco::Net::TCPServerConnectionFactory;
using Poco::Net::TCPServerConnectionFactoryImpl;
using Poco::Net::TCPServerParams;
using Poco::Net::Socket;
using Poco::Net::StreamSocket;
using Poco::Net::SecureStreamSocket;
using Poco::Net::ServerSocket;
using Poco::Net::SecureServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::SocketReactor;
using Poco::Net::ReadableNotification;
using Poco::Net::Context;
using Poco::Net::Session;
using Poco::Net::SSLManager;
using Poco::Thread;
using Poco::Util::Application;


namespace
{
#ifdef POCO_NET_HAS_INTERFACE
	bool acceptsConnections(const Poco::Net::IPAddress& address)
		/// Returns true if a socket bound to the address can be connected to;
		/// the address of a bridge or a similar interface cannot.
	{
		try
		{
			Poco::Net::ServerSocket server(SocketAddress(address, 0));
			StreamSocket client;
			client.connect(server.address(), Poco::Timespan(1, 0));
			return true;
		}
		catch (Poco::Exception&)
		{
			return false;
		}
	}
#endif

	class EchoConnection: public TCPServerConnection
	{
	public:
		explicit EchoConnection(const StreamSocket& s): TCPServerConnection(s)
		{
		}

		void run() override
		{
			StreamSocket& ss = socket();
			try
			{
				char buffer[256];
				int n = ss.receiveBytes(buffer, sizeof(buffer));
				while (n > 0)
				{
					ss.sendBytes(buffer, n);
					n = ss.receiveBytes(buffer, sizeof(buffer));
				}
			}
			catch (Poco::Exception& exc)
			{
				std::cerr << "EchoConnection: " << exc.displayText() << std::endl;
			}
		}
	};

	class ServerNameRecorder: public Poco::Runnable
		/// Completes one TLS handshake and records the server name from the client.
	{
	public:
		ServerNameRecorder() = delete;
		explicit ServerNameRecorder(Context::Ptr pContext);

		[[nodiscard]] SocketAddress address() const;
		[[nodiscard]] std::string serverName();
		void run() override;

	private:
		[[nodiscard]] static int recordServerName(SSL* pSSL, int*, void* pArg);

		SecureServerSocket _socket;
		Poco::FastMutex _mutex;
		std::string _serverName;
	};

	ServerNameRecorder::ServerNameRecorder(Context::Ptr pContext):
		_socket(SocketAddress("127.0.0.1", 0), 64, pContext)
	{
		SSL_CTX_set_tlsext_servername_callback(pContext->sslContext(), recordServerName);
		SSL_CTX_set_tlsext_servername_arg(pContext->sslContext(), this);
	}

	SocketAddress ServerNameRecorder::address() const
	{
		return _socket.address();
	}

	std::string ServerNameRecorder::serverName()
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		return _serverName;
	}

	void ServerNameRecorder::run()
	{
		try
		{
			const Poco::Timespan timeout(10, 0);
			if (!_socket.poll(timeout, Socket::SELECT_READ)) return;
			SecureStreamSocket socket(_socket.acceptConnection());
			socket.setReceiveTimeout(timeout);
			socket.setSendTimeout(timeout);
			socket.completeHandshake();
		}
		catch (const Poco::Exception&)
		{
		}
	}

	int ServerNameRecorder::recordServerName(SSL* pSSL, int*, void* pArg)
	{
		auto* pRecorder = static_cast<ServerNameRecorder*>(pArg);
		const char* pName = SSL_get_servername(pSSL, TLSEXT_NAMETYPE_host_name);
		Poco::FastMutex::ScopedLock lock(pRecorder->_mutex);
		pRecorder->_serverName = pName != nullptr ? pName : "";
		return SSL_TLSEXT_ERR_OK;
	}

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

	class HeldBackServer: public Poco::Runnable
		/// Takes one connection and answers the TLS handshake only when
		/// it is told to. Keeps what the client then sends.
	{
	public:
		HeldBackServer():
			_socket(SocketAddress("127.0.0.1", 0))
		{
		}

		Poco::UInt16 port() const
		{
			return _socket.address().port();
		}

		void proceed()
		{
			_proceed.set();
		}

		std::string received()
		{
			Poco::FastMutex::ScopedLock lock(_mutex);
			return _received;
		}

		void run() override
		{
			try
			{
				// the handshake of an accepted socket is made with its first data
				StreamSocket socket = _socket.acceptConnection();
				_proceed.wait(30000);
				socket.setReceiveTimeout(Poco::Timespan(10, 0));
				char buffer[256];
				int n = socket.receiveBytes(buffer, sizeof(buffer));
				if (n > 0)
				{
					Poco::FastMutex::ScopedLock lock(_mutex);
					_received.assign(buffer, n);
				}
			}
			catch (Poco::Exception&)
			{
			}
		}

	private:
		SecureServerSocket _socket;
		Poco::Event _proceed;
		Poco::FastMutex _mutex;
		std::string _received;
	};

	class DripFeeder: public Poco::Runnable
		/// Sends the header of a TLS handshake record of the largest size,
		/// then its content one byte at a time, each byte within the
		/// receive timeout of the peer. Stops after a limited time, so that
		/// a peer that waits for the whole record does not wait forever.
	{
	public:
		explicit DripFeeder(const StreamSocket& socket):
			_socket(socket),
			_accept(false)
		{
		}

		explicit DripFeeder(const ServerSocket& server):
			_server(server),
			_accept(true)
		{
		}

		void stop()
		{
			_stop.set();
		}

		void run() override
		{
			try
			{
				if (_accept)
				{
					if (!_server.poll(Poco::Timespan(10, 0), Socket::SELECT_READ))
						return;
					_socket = _server.acceptConnection();
				}
				const unsigned char header[] = {0x16, 0x03, 0x01, 0x40, 0x00};
				_socket.sendBytes(header, sizeof(header));
				const char content = 0;
				const Poco::Timespan limit(6, 0);
				Poco::Timestamp start;
				while (!start.isElapsed(limit.totalMicroseconds()) && !_stop.tryWait(250))
				{
					_socket.sendBytes(&content, 1);
				}
				_socket.close();
			}
			catch (Poco::Exception&)
			{
			}
		}

	private:
		ServerSocket _server;
		StreamSocket _socket;
		bool _accept;
		Poco::Event _stop;
	};

	class ParkedServer: public Poco::Runnable
		/// Takes one connection, completes the TLS handshake and then
		/// reads nothing until it is released.
	{
	public:
		ParkedServer():
			_socket(SocketAddress("127.0.0.1", 0))
		{
		}

		Poco::UInt16 port() const
		{
			return _socket.address().port();
		}

		void release()
		{
			_release.set();
		}

		void run() override
		{
			try
			{
				if (!_socket.poll(Poco::Timespan(10, 0), Socket::SELECT_READ))
					return;
				SecureStreamSocket socket(_socket.acceptConnection());
				socket.setReceiveBufferSize(4096);
				socket.setReceiveTimeout(Poco::Timespan(10, 0));
				socket.completeHandshake();
				_release.wait(30000);
			}
			catch (Poco::Exception&)
			{
			}
		}

	private:
		SecureServerSocket _socket;
		Poco::Event _release;
	};

	class HelperThread
		/// Runs a test helper, such as a server, on its own thread. The
		/// helper uses objects of the test function, so the thread is
		/// joined before they are destroyed, also when the test ends with
		/// an exception.
	{
	public:
		explicit HelperThread(Poco::Runnable& helper, std::function<void()> release = {}):
			_release(std::move(release))
		{
			_thread.start(helper);
		}

		~HelperThread()
		{
			join();
		}

		HelperThread(const HelperThread&) = delete;
		HelperThread& operator=(const HelperThread&) = delete;

		void join()
			/// Releases the helper with the release function and joins the
			/// thread. Does nothing after the first call.
		{
			if (_joined) return;
			_joined = true;
			if (_release != nullptr) _release();
			_thread.join();
		}

	private:
		Thread _thread;
		std::function<void()> _release;
		bool _joined = false;
	};

	class StartTLSHandler
		/// Answers the first data of a plain connection and changes the connection
		/// to TLS, then echoes what it receives.
	{
	public:
		StartTLSHandler(const StreamSocket& socket, SocketReactor& reactor);
		StartTLSHandler() = delete;

		void onPlainReadable(const Poco::AutoPtr<ReadableNotification>&);
		void onSecureReadable(const Poco::AutoPtr<ReadableNotification>&);

	private:
		StreamSocket _socket;
		SocketReactor& _reactor;
	};

	StartTLSHandler::StartTLSHandler(const StreamSocket& socket, SocketReactor& reactor):
		_socket(socket),
		_reactor(reactor)
	{
		_reactor.addEventHandler(_socket, Poco::NObserver<StartTLSHandler, ReadableNotification>(*this, &StartTLSHandler::onPlainReadable));
	}

	void StartTLSHandler::onPlainReadable(const Poco::AutoPtr<ReadableNotification>&)
	{
		StreamSocket plain = _socket;
		char buffer[256];
		plain.receiveBytes(buffer, sizeof(buffer));
		_socket = SecureStreamSocket::attach(plain, SSLManager::instance().defaultServerContext());
		_reactor.addEventHandler(_socket, Poco::NObserver<StartTLSHandler, ReadableNotification>(*this, &StartTLSHandler::onSecureReadable));
		_reactor.removeEventHandler(plain, Poco::NObserver<StartTLSHandler, ReadableNotification>(*this, &StartTLSHandler::onPlainReadable));
		plain.sendBytes("OK", 2);
	}

	void StartTLSHandler::onSecureReadable(const Poco::AutoPtr<ReadableNotification>&)
	{
		char buffer[256];
		const int n = _socket.receiveBytes(buffer, sizeof(buffer));
		if (n > 0) _socket.sendBytes(buffer, n);
	}

	class DelayedReader: public Poco::Runnable
		/// Takes one connection and completes the TLS handshake. When told
		/// to, waits the given delay, then reads until the peer ends the
		/// connection.
	{
	public:
		explicit DelayedReader(const Poco::Timespan& delay):
			_socket(SocketAddress("127.0.0.1", 0)),
			_delay(delay)
		{
			_socket.setReceiveBufferSize(4096);
		}

		Poco::UInt16 port() const
		{
			return _socket.address().port();
		}

		void readAfterDelay()
		{
			_read.set();
		}

		bool closedByAlert() const
			/// Returns true if the peer ended the connection with a close_notify alert.
		{
			return _closedByAlert;
		}

		void run() override
		{
			try
			{
				if (!_socket.poll(Poco::Timespan(10, 0), Socket::SELECT_READ))
					return;
				SecureStreamSocket socket(_socket.acceptConnection());
				socket.setReceiveTimeout(Poco::Timespan(10, 0));
				socket.completeHandshake();
				if (!_read.tryWait(10000))
					return;
				Thread::sleep(static_cast<long>(_delay.totalMilliseconds()));
				char buffer[4096];
				int n = 0;
				do
				{
					n = socket.receiveBytes(buffer, sizeof(buffer));
				}
				while (n > 0);
				_closedByAlert = (n == 0);
			}
			catch (Poco::Exception&)
			{
			}
		}

	private:
		SecureServerSocket _socket;
		Poco::Timespan _delay;
		Poco::Event _read;
		bool _closedByAlert = false;
	};

	class GatedSocketImpl: public Poco::Net::StreamSocketImpl
		/// A stream socket that reports the next request for its receive
		/// timeout and keeps it waiting until it is told to proceed.
		/// SecureSocketImpl::receiveBytes() makes that request while it
		/// holds the lock of the TLS connection.
	{
	public:
		void arm()
		{
			_armed = true;
		}

		bool waitEntered()
			/// Returns false if no request arrived in time.
		{
			return _entered.tryWait(10000);
		}

		void proceed()
		{
			_proceed.set();
		}

		Poco::Timespan getReceiveTimeout() override
		{
			if (_armed.exchange(false))
			{
				_entered.set();
				_proceed.tryWait(10000);
			}
			return StreamSocketImpl::getReceiveTimeout();
		}

	private:
		std::atomic<bool> _armed{false};
		Poco::Event _entered;
		Poco::Event _proceed;
	};

	class LateAbortSocketImpl: public Poco::Net::StreamSocketImpl
		/// A stream socket whose abortConnection() comes late if the call it is
		/// meant for has ended before: only after the thread of that call has
		/// connected again.
	{
	public:
		void callEnded();
		void connectedAgain();
		void abortConnection() override;

	private:
		Poco::Event _callEnded{Poco::Event::EVENT_MANUALRESET};
		Poco::Event _connectedAgain{Poco::Event::EVENT_MANUALRESET};
	};

	void LateAbortSocketImpl::callEnded()
	{
		_callEnded.set();
	}

	void LateAbortSocketImpl::connectedAgain()
	{
		_connectedAgain.set();
	}

	void LateAbortSocketImpl::abortConnection()
	{
		if (_callEnded.tryWait(100)) _connectedAgain.tryWait(10000);
		StreamSocketImpl::abortConnection();
	}

	void receiveOnce(SecureStreamSocket& socket)
		/// The body of a thread that receives on a socket which another
		/// thread shuts down or closes.
	{
		try
		{
			char buffer[256];
			socket.receiveBytes(buffer, sizeof(buffer));
		}
		catch (Poco::Exception&)
		{
		}
	}

	[[nodiscard]] bool endsBlockedReceive(const std::function<void(SecureStreamSocket&)>& action)
		/// Returns true if the action ends a receive of another thread,
		/// which waits for a peer that sends nothing and keeps the connection.
	{
		ParkedServer server;
		HelperThread serverThread(server, [&server]() { server.release(); });

		GatedSocketImpl* pImpl = new GatedSocketImpl;
		StreamSocket socket(pImpl);
		socket.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
		socket.setReceiveTimeout(Poco::Timespan(10, 0));
		SecureStreamSocket ss(SecureStreamSocket::attach(socket, "127.0.0.1"));

		pImpl->arm();
		Thread receiver;
		receiver.startFunc([&ss]() { receiveOnce(ss); });
		const bool entered = pImpl->waitEntered();
		pImpl->proceed();

		action(ss);
		const bool receiveEnded = receiver.tryJoin(3000);
		receiver.join();
		return entered && receiveEnded;
	}

	class AbortingServer: public Poco::Runnable
		/// Takes one connection, completes the TLS handshake and, when it
		/// is released, resets the TCP connection without a close_notify alert.
	{
	public:
		AbortingServer():
			_socket(SocketAddress("127.0.0.1", 0))
		{
		}

		Poco::UInt16 port() const
		{
			return _socket.address().port();
		}

		void release()
			/// Called once the client is connected: the client checks the
			/// certificate against the address of the peer, which Linux does
			/// not report for a reset connection.
		{
			_release.set();
		}

		void run() override
		{
			try
			{
				StreamSocket connection = _socket.acceptConnection();
				SecureStreamSocket socket = SecureStreamSocket::attach(connection, SSLManager::instance().defaultServerContext());
				socket.setReceiveTimeout(Poco::Timespan(10, 0));
				socket.completeHandshake();
				_release.tryWait(10000);
				// closing the TCP socket leaves the TLS connection no way to send the alert
				connection.setLinger(true, 0);
				connection.close();
			}
			catch (Poco::Exception&)
			{
			}
		}

	private:
		ServerSocket _socket;
		Poco::Event _release;
	};

	class StreamingServer: public Poco::Runnable
		/// A TLS server for one connection that sends chunks, or nothing, until it is stopped.
	{
	public:
		explicit StreamingServer(bool sendChunks):
			_socket(SocketAddress("127.0.0.1", 0)),
			_sendChunks(sendChunks)
		{
		}

		[[nodiscard]] Poco::UInt16 port() const
		{
			return _socket.address().port();
		}

		void stop()
		{
			_stop.set();
		}

		[[nodiscard]] bool closedByAlert() const
			/// Returns true if the client ended the connection with a close_notify alert.
		{
			return _closedByAlert;
		}

		void run() override
		{
			try
			{
				if (!_socket.poll(Poco::Timespan(10, 0), Socket::SELECT_READ))
					return;
				SecureStreamSocket socket(_socket.acceptConnection());
				socket.setReceiveTimeout(Poco::Timespan(10, 0));
				socket.completeHandshake();
				while (!_stop.tryWait(50))
				{
					if (_sendChunks) socket.sendBytes("chunk", 5);
				}
				char buffer[256];
				int n = 0;
				do
				{
					n = socket.receiveBytes(buffer, sizeof(buffer));
				}
				while (n > 0);
				// a TCP close also reads as 0; only a close_notify of the client makes shutdown() return 1
				_closedByAlert = (n == 0 && socket.shutdown() == 1);
			}
			catch (Poco::Exception&)
			{
			}
		}

	private:
		SecureServerSocket _socket;
		bool _sendChunks;
		Poco::Event _stop;
		bool _closedByAlert = false;
	};

	bool sendUntilTimeout(SecureStreamSocket& socket)
		/// Sends until the peer, which does not read, makes a send time out.
		/// Returns false if no send timed out.
	{
		const std::string data(65536, 'x');
		try
		{
			for (int i = 0; i < 1024; i++)
			{
				socket.sendBytes(data.data(), static_cast<int>(data.size()));
			}
		}
		catch (Poco::TimeoutException&)
		{
			return true;
		}
		return false;
	}

	void setLastSocketError(int code)
		/// Sets the last socket error of the calling thread, as an earlier
		/// unrelated failed call does.
	{
#if defined(_WIN32)
		WSASetLastError(code);
#else
		errno = code;
#endif
	}

#if defined(POCO_OS_FAMILY_UNIX)
	class ReplyingServer: public Poco::Runnable
		/// Takes one connection, completes the TLS handshake and sends
		/// a reply when it is told to.
	{
	public:
		explicit ReplyingServer(Poco::Event& reply):
			_socket(SocketAddress("127.0.0.1", 0)),
			_reply(reply)
		{
		}

		Poco::UInt16 port() const
		{
			return _socket.address().port();
		}

		void run() override
		{
			try
			{
				SecureStreamSocket socket(_socket.acceptConnection());
				socket.setReceiveTimeout(Poco::Timespan(10, 0));
				socket.completeHandshake();
				_reply.wait(30000);
				socket.sendBytes("pong", 4);
			}
			catch (Poco::Exception&)
			{
			}
		}

	private:
		SecureServerSocket _socket;
		Poco::Event& _reply;
	};

	class Interrupter: public Poco::Runnable
		/// Sends SIGUSR1 to a thread every 50 milliseconds for up to five
		/// seconds or until stopped, interrupting a blocking system call
		/// of that thread. Calls the done function after the fifth signal.
	{
	public:
		Interrupter(pthread_t target, std::function<void()> done):
			_target(target),
			_done(std::move(done))
		{
		}

		void stop()
		{
			_stop.set();
		}

		void run() override
		{
			for (int i = 0; i < 100 && !_stop.tryWait(50); i++)
			{
				pthread_kill(_target, SIGUSR1);
				if (i == 4) _done();
			}
		}

	private:
		pthread_t _target;
		std::function<void()> _done;
		Poco::Event _stop;
	};

	extern "C" void ignoreSignal(int)
	{
	}

	class InterruptingSignal
		/// Installs a handler for SIGUSR1 that does not restart an
		/// interrupted system call, for the lifetime of the object.
	{
	public:
		InterruptingSignal()
		{
			struct sigaction action;
			action.sa_handler = ignoreSignal;
			sigemptyset(&action.sa_mask);
			action.sa_flags = 0;
			sigaction(SIGUSR1, &action, &_previous);
		}

		~InterruptingSignal()
		{
			sigaction(SIGUSR1, &_previous, nullptr);
		}

	private:
		struct sigaction _previous;
	};

	class BlockedPipeSignal
		/// Blocks SIGPIPE in the calling thread for the lifetime of the
		/// object, so that one a write raises stays pending.
	{
	public:
		POCO_NODISCARD_CTOR BlockedPipeSignal();
		~BlockedPipeSignal();

		BlockedPipeSignal(const BlockedPipeSignal&) = delete;
		BlockedPipeSignal(BlockedPipeSignal&&) = delete;
		BlockedPipeSignal& operator = (const BlockedPipeSignal&) = delete;
		BlockedPipeSignal& operator = (BlockedPipeSignal&&) = delete;

		[[nodiscard]] bool raised();
			/// Returns true if SIGPIPE is pending, and takes it.

	private:
		sigset_t _signals{};
		sigset_t _previous{};
	};


	BlockedPipeSignal::BlockedPipeSignal()
	{
		// No :: prefix: macOS defines these functions as macros.
		sigemptyset(&_signals);
		sigaddset(&_signals, SIGPIPE);
		::pthread_sigmask(SIG_BLOCK, &_signals, &_previous);
	}


	BlockedPipeSignal::~BlockedPipeSignal()
	{
		static_cast<void>(raised());
		::pthread_sigmask(SIG_SETMASK, &_previous, nullptr);
	}


	bool BlockedPipeSignal::raised()
	{
		sigset_t pending{};
		::sigpending(&pending);
		if (sigismember(&pending, SIGPIPE) == 0) return false;
		int signal = 0;
		::sigwait(&_signals, &signal);
		return true;
	}
#endif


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


SecureStreamSocketTest::SecureStreamSocketTest(const std::string& name): CppUnit::TestCase(name)
{
}


SecureStreamSocketTest::~SecureStreamSocketTest() = default;


void SecureStreamSocketTest::testSendReceive()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SocketAddress sa("127.0.0.1", svs.address().port());
	SecureStreamSocket ss1(sa);
	std::string data("hello, world");
	ss1.sendBytes(data.data(), static_cast<int>(data.size()));
	char buffer[8192];
	int rc = ss1.receiveBytes(buffer, sizeof(buffer));
	assertTrue (rc > 0);
	assertTrue (std::string(buffer, rc) == data);

	const std::vector<std::size_t> sizes = {67, 467, 7883, 19937};
	for (const auto n: sizes)
	{
		data.assign(n, 'X');
		ss1.sendBytes(data.data(), static_cast<int>(data.size()));
		std::string received;
		while (received.size() < n)
		{
			rc = ss1.receiveBytes(buffer, sizeof(buffer));
			if (rc > 0)
			{
				received.append(buffer, rc);
			}
			else if (rc == 0)
			{
				break;
			}
		}
		assertTrue (received == data);
	}

	ss1.close();
}


void SecureStreamSocketTest::testMove()
{
	static_assert(std::is_nothrow_copy_constructible_v<SecureStreamSocket> && std::is_nothrow_copy_assignable_v<SecureStreamSocket>);
	static_assert(std::is_nothrow_move_constructible_v<SecureStreamSocket> && std::is_nothrow_move_assignable_v<SecureStreamSocket>);
	static_assert(std::is_nothrow_copy_constructible_v<SecureServerSocket> && std::is_nothrow_copy_assignable_v<SecureServerSocket>);
	static_assert(std::is_nothrow_move_constructible_v<SecureServerSocket> && std::is_nothrow_move_assignable_v<SecureServerSocket>);

	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket source(SocketAddress("127.0.0.1", svs.address().port()));
	source.setReceiveTimeout(Poco::Timespan(5, 0));
	const auto* pImpl = source.impl();
	SecureStreamSocket ss(std::move(source));
	assertTrue (ss.impl() == pImpl);
	assertTrue (source.isNull());
	try
	{
		source.sendBytes("x", 1); // NOLINT(bugprone-use-after-move)
		fail("must throw");
	}
	catch (Poco::Net::InvalidSocketException&)
	{
	}
	const std::string data("hello, world");
	char buffer[256];
	ss.sendBytes(data.data(), static_cast<int>(data.size()));
	int rc = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (rc > 0);
	assertTrue (std::string(buffer, rc) == data);

	SecureStreamSocket target;
	target = std::move(ss);
	assertTrue (target.impl() == pImpl);
	assertTrue (ss.isNull()); // NOLINT(bugprone-use-after-move)
	target.sendBytes(data.data(), static_cast<int>(data.size()));
	rc = target.receiveBytes(buffer, sizeof(buffer));
	assertTrue (rc > 0);
	assertTrue (std::string(buffer, rc) == data);

	SecureServerSocket serverSource(0);
	const auto* pServerImpl = serverSource.impl();
	SecureServerSocket server(std::move(serverSource));
	assertTrue (server.impl() == pServerImpl);
	assertTrue (serverSource.isNull());
	try
	{
		serverSource.acceptConnection(); // NOLINT(bugprone-use-after-move)
		fail("must throw");
	}
	catch (Poco::Net::InvalidSocketException&)
	{
	}

	SecureServerSocket serverTarget(0);
	serverTarget = std::move(server);
	assertTrue (serverTarget.impl() == pServerImpl);
	assertTrue (server.isNull()); // NOLINT(bugprone-use-after-move)
}


void SecureStreamSocketTest::testMoveConversion()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	const SecureStreamSocket ss(SocketAddress("127.0.0.1", svs.address().port()));
	Socket socket(ss);
	const auto* pImpl = socket.impl();
	SecureStreamSocket converted(std::move(socket));
	assertTrue (converted.impl() == pImpl);
	assertTrue (socket.isNull()); // NOLINT(bugprone-use-after-move)
	StreamSocket plain;
	Socket& plainRef = plain;
	try
	{
		const SecureStreamSocket incompatible(std::move(plainRef));
		fail("must throw");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
	assertFalse (plain.isNull());
	const SecureStreamSocket withoutImpl(std::move(socket));
	assertTrue (withoutImpl.isNull());

	try
	{
		converted = std::move(plainRef);
		fail("must throw");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
	assertFalse (plain.isNull());
	assertTrue (converted.impl() == pImpl);
	converted = std::move(socket);
	assertTrue (converted.isNull());
	Socket other(ss);
	converted = std::move(other);
	assertTrue (converted.impl() == pImpl);
	assertTrue (other.isNull()); // NOLINT(bugprone-use-after-move)

	const SecureServerSocket listener(0);
	Socket serverSocket(listener);
	const auto* pServerImpl = serverSocket.impl();
	SecureServerSocket convertedServer(std::move(serverSocket));
	assertTrue (convertedServer.impl() == pServerImpl);
	assertTrue (serverSocket.isNull()); // NOLINT(bugprone-use-after-move)
	ServerSocket plainServer;
	Socket& plainServerRef = plainServer;
	try
	{
		const SecureServerSocket incompatible(std::move(plainServerRef));
		fail("must throw");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
	assertFalse (plainServer.isNull());
	const SecureServerSocket serverWithoutImpl(std::move(serverSocket));
	assertTrue (serverWithoutImpl.isNull());

	try
	{
		convertedServer = std::move(plainServerRef);
		fail("must throw");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
	assertFalse (plainServer.isNull());
	assertTrue (convertedServer.impl() == pServerImpl);
	convertedServer = std::move(serverSocket);
	assertTrue (convertedServer.isNull());
	Socket otherServer(listener);
	convertedServer = std::move(otherServer);
	assertTrue (convertedServer.impl() == pServerImpl);
	assertTrue (otherServer.isNull()); // NOLINT(bugprone-use-after-move)

	StreamSocket stream(SocketAddress::IPv4);
	const StreamSocket taken(std::move(stream));
	try
	{
		static_cast<void>(SecureStreamSocket::attach(stream)); // NOLINT(bugprone-use-after-move)
		fail("must throw");
	}
	catch (Poco::Net::InvalidSocketException&)
	{
	}
}


void SecureStreamSocketTest::testSocketStreamDirectReadsOnly()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss(SocketAddress("127.0.0.1", svs.address().port()));
	Poco::Net::SocketStream str(ss);
	assertTrue (SocketStreamBufProbe(ss).getDirectTransfer() == std::ios::in);

	// Several times the 1024 byte buffer of the stream.
	constexpr std::size_t BLOCK_SIZE = 7883;
	const std::string data(BLOCK_SIZE, 'X');
	str.write(data.data(), static_cast<std::streamsize>(data.size()));
	str.flush();
	assertTrue (str.good());
	std::string received(data.size(), '\0');
	str.read(received.data(), static_cast<std::streamsize>(received.size()));
	assertEqual (data.size(), str.gcount());
	assertEqual (data, received);

	ss.close();
}


void SecureStreamSocketTest::testReleaseStreamSocketImpl()
{
	class TrackedSocketImpl: public Poco::Net::StreamSocketImpl
	{
	public:
		explicit TrackedSocketImpl(bool& destroyed):
			_destroyed(destroyed)
		{
		}

	protected:
		~TrackedSocketImpl() override
		{
			_destroyed = true;
		}

	private:
		bool& _destroyed;
	};

	bool destroyed = false;
	{
		const Poco::AutoPtr<TrackedSocketImpl> pImpl(new TrackedSocketImpl(destroyed));
		const Poco::AutoPtr<Poco::Net::SecureStreamSocketImpl> pSecure(new Poco::Net::SecureStreamSocketImpl(pImpl, SSLManager::instance().defaultClientContext()));
		assertEqual (2, pImpl->referenceCount());
	}
	assertTrue (destroyed);
}


void SecureStreamSocketTest::testAttachWithoutContext()
{
	// a failed attach() leaves the socket with its owner
	const StreamSocket socket(SocketAddress::IPv4);
	const Poco::AutoPtr<Poco::Net::SocketImpl> pImpl(socket.impl(), true);
	assertEqual (2, pImpl->referenceCount());
	try
	{
		static_cast<void>(SecureStreamSocket::attach(socket, Poco::Net::Context::Ptr()));
		fail("must throw");
	}
	catch (Poco::NullPointerException&)
	{
	}
	assertEqual (2, pImpl->referenceCount());
}


void SecureStreamSocketTest::testPeek()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SocketAddress sa("127.0.0.1", svs.address().port());
	SecureStreamSocket ss(sa);
	
	int n = ss.sendBytes("hello, world!", 13);
	assertTrue (n == 13);
	char buffer[256];
	n = ss.receiveBytes(buffer, 5, MSG_PEEK);
	assertTrue (n == 5);
	assertTrue (std::string(buffer, n) == "hello");
	n = ss.receiveBytes(buffer, sizeof(buffer), MSG_PEEK);
	assertTrue (n == 13);
	assertTrue (std::string(buffer, n) == "hello, world!");
	n = ss.receiveBytes(buffer, 7);
	assertTrue (n == 7);
	assertTrue (std::string(buffer, n) == "hello, ");
	n = ss.receiveBytes(buffer, 6);
	assertTrue (n == 6);
	assertTrue (std::string(buffer, n) == "world!");
	ss.close();
}


void SecureStreamSocketTest::testBufVecAndBufferOverloadsRefused()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SocketAddress sa("127.0.0.1", svs.address().port());
	SecureStreamSocket ss(sa);
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	char data[] = "cleartext";
	Poco::Net::SocketBufVec vec{Socket::makeBuffer(data, sizeof(data) - 1)};
	try
	{
		ss.sendBytes(vec);
		fail("sendBytes() of a SocketBufVec bypasses TLS - must throw");
	}
	catch (Poco::InvalidAccessException&)
	{
	}
	try
	{
		ss.receiveBytes(vec);
		fail("receiveBytes() into a SocketBufVec bypasses TLS - must throw");
	}
	catch (Poco::InvalidAccessException&)
	{
	}
	Poco::Buffer<char> pocoBuffer(0);
	try
	{
		ss.receiveBytes(pocoBuffer);
		fail("receiveBytes() into a Poco::Buffer bypasses TLS - must throw");
	}
	catch (Poco::InvalidAccessException&)
	{
	}

	// the echo arrives intact only if the refused calls did not touch the connection
	int n = ss.sendBytes("hello, world!", 13);
	assertTrue (n == 13);
	char buffer[256];
	n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 13);
	assertTrue (std::string(buffer, n) == "hello, world!");
	ss.close();
}


void SecureStreamSocketTest::testReleaseSocketRefused()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureServerSocket listener(0);
	try
	{
		[[maybe_unused]] const poco_socket_t fd = listener.impl()->releaseSocket();
		fail("releaseSocket() on a SecureServerSocket must throw");
	}
	catch (Poco::InvalidAccessException&)
	{
	}

	SocketAddress sa("127.0.0.1", svs.address().port());
	SecureStreamSocket ss(sa);
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	try
	{
		[[maybe_unused]] const poco_socket_t fd = ss.impl()->releaseSocket();
		fail("releaseSocket() on a SecureStreamSocket must throw");
	}
	catch (Poco::InvalidAccessException&)
	{
	}

	// the echo arrives intact only if the refused call did not touch the connection
	int n = ss.sendBytes("hello, world!", 13);
	assertTrue (n == 13);
	char buffer[256];
	n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n == 13);
	assertTrue (std::string(buffer, n) == "hello, world!");
	ss.close();
}


void SecureStreamSocketTest::testNB()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SocketAddress sa("127.0.0.1", svs.address().port());
	SecureStreamSocket ss1(sa);
	ss1.setBlocking(false);
	ss1.setSendBufferSize(32000);

	char buffer[8192];
	const std::vector<std::size_t> sizes = {67, 467, 7883, 19937};
	for (const auto s: sizes)
	{
		std::string data(s, 'X');
		ss1.sendBytes(data.data(), static_cast<int>(data.size()));

		int rc;
		do
		{
			rc = ss1.receiveBytes(buffer, sizeof(buffer), MSG_PEEK);
		}
		while (rc < 0);
		assertTrue (rc > 0 && rc <= s);
		assertTrue (data.compare(0, rc, buffer, rc) == 0);

		std::string received;
		while (received.size() < s)
		{
			rc = ss1.receiveBytes(buffer, sizeof(buffer));
			if (rc > 0)
			{
				received.append(buffer, rc);
			}
			else if (rc == 0)
			{
				break;
			}
		}
		assertTrue (received == data);
	}

	ss1.close();
}


void SecureStreamSocketTest::testLazyHandshake()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.setLazyHandshake(true);
	ss.connect(SocketAddress("127.0.0.1", svs.address().port()));

	// the handshake is made with the first data
	std::string data("hello, world");
	ss.sendBytes(data.data(), static_cast<int>(data.size()));
	char buffer[256];
	int n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n > 0);
	assertTrue (std::string(buffer, n) == data);

	ss.close();
}


void SecureStreamSocketTest::testAttachInSocketReactor()
{
	const Poco::Timespan RECEIVE_TIMEOUT(10, 0);

	ServerSocket listener(SocketAddress("127.0.0.1", 0));
	StreamSocket plain(listener.address());
	plain.setReceiveTimeout(RECEIVE_TIMEOUT);
	StreamSocket accepted = listener.acceptConnection();
	accepted.setReceiveTimeout(RECEIVE_TIMEOUT);
	SocketReactor reactor;
	StartTLSHandler handler(accepted, reactor);
	HelperThread thread(reactor, [&reactor]() { reactor.stop(); });

	plain.sendBytes("STARTTLS", 8);
	char buffer[256];
	int n = plain.receiveBytes(buffer, sizeof(buffer));
	assertEqual ("OK", std::string(buffer, n));

	SecureStreamSocket ss = SecureStreamSocket::attach(plain, "127.0.0.1");
	for (const std::string data: {"hello", "world"})
	{
		ss.sendBytes(data.data(), static_cast<int>(data.size()));
		n = ss.receiveBytes(buffer, sizeof(buffer));
		assertEqual (data, std::string(buffer, n));
	}
	thread.join();
}


void SecureStreamSocketTest::testBindClient()
{
	bindAndConnect(SocketAddress("127.0.0.1", 0), false);
}


void SecureStreamSocketTest::testBindClientIPv6()
{
	bindAndConnect(SocketAddress("::1", 0), true);
}


void SecureStreamSocketTest::bindAndConnect(const SocketAddress& loopback, bool reuseAddress)
{
	SecureServerSocket svs(loopback);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.bind(loopback, reuseAddress);
	const SocketAddress boundAddress = ss.address();
	const poco_socket_t boundSocket = ss.impl()->sockfd();
	assertTrue (boundAddress.port() != 0);

	ss.connect(svs.address());
	assertTrue (ss.impl()->sockfd() == boundSocket);
	assertTrue (ss.address() == boundAddress);

	std::string data("hello, world");
	ss.sendBytes(data.data(), static_cast<int>(data.size()));
	char buffer[256];
	int n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n > 0);
	assertTrue (std::string(buffer, n) == data);

	ss.close();
}


void SecureStreamSocketTest::testSendFile()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<CopyToStringConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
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
	Poco::Timestamp waitStart;
	while (srv.currentConnections() > 0 && !waitStart.isElapsed(10000000)) // 10s
	{
		Poco::Thread::sleep(100);
	}
	assertTrue(srv.currentConnections() == 0);
	srv.stop();

	assertTrue (CopyToStringConnection::data() == sentData);
}


void SecureStreamSocketTest::testSendFileLarge()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<CopyToStringConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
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
	Poco::Timestamp waitStart;
	while (srv.currentConnections() > 0 && !waitStart.isElapsed(10000000)) // 10s
	{
		Poco::Thread::sleep(100);
	}
	assertTrue(srv.currentConnections() == 0);
	srv.stop();

	assertTrue (CopyToStringConnection::data() == sentData);
}


void SecureStreamSocketTest::testSendFileRange()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<CopyToStringConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", srv.port()));

	std::string fileData;

	Poco::TemporaryFile file;
	Poco::FileOutputStream ostr(file.path());
	std::string data("0123456789abcdef");
	for (int i = 0; i < 1024; i++)
	{
		ostr.write(data.data(), data.size());
		fileData += data;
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
	Poco::Timestamp waitStart;
	while (srv.currentConnections() > 0 && !waitStart.isElapsed(10000000)) // 10s
	{
		Poco::Thread::sleep(100);
	}
	assertTrue(srv.currentConnections() == 0);
	srv.stop();

	assertTrue (CopyToStringConnection::data() == fileData.substr(offset, count));
}


void SecureStreamSocketTest::testSendFileFromStartAfterRead()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<CopyToStringConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", srv.port()));

	std::string content(30000, '\0');
	for (std::size_t i = 0; i < content.size(); ++i)
	{
		content[i] = static_cast<char>(i % 251);
	}
	Poco::TemporaryFile file;
	Poco::FileOutputStream ostr(file.path());
	ostr.write(content.data(), static_cast<std::streamsize>(content.size()));
	ostr.close();

	Poco::FileInputStream istr(file.path());
	std::string data(content.size() + 1, '\0');
	istr.read(data.data(), static_cast<std::streamsize>(data.size()));
	assertTrue (istr.eof());

	// more than two of the blocks in which a file is sent
	constexpr std::streamsize COUNT = 20000;
	const std::streamsize sent = ss.sendFile(istr, 0, COUNT);
	ss.close();

	const std::string expected = content.substr(0, COUNT);
	const bool received = CppUnit::waitForCondition([&expected] { return CopyToStringConnection::data() == expected; }, 10000);
	srv.stop();

	assertTrue (sent == COUNT);
	assertTrue (received);
}


void SecureStreamSocketTest::testSendFileNonBlockingRefused()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<CopyToStringConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", srv.port()));

	Poco::TemporaryFile file;
	Poco::FileOutputStream ostr(file.path());
	ostr << "file";
	ostr.close();

	Poco::FileInputStream istr(file.path());
	ss.setBlocking(false);
	bool refused = false;
	try
	{
		ss.sendFile(istr);
	}
	catch (const Poco::Net::NetException&)
	{
		refused = true;
	}
	ss.setBlocking(true);

	// The peer receives this alone.
	const std::string data("after");
	ss.sendBytes(data.data(), static_cast<int>(data.size()));
	ss.close();

	const bool received = CppUnit::waitForCondition([&data] { return CopyToStringConnection::data() == data; }, 10000);
	srv.stop();

	assertTrue (refused);
	assertTrue (received);
}


void SecureStreamSocketTest::testShutdownBidirectional()
{
	// Test that bidirectional shutdown ensures all data is received
	// by the peer before closing (regression test for GH #4883).
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<CopyToStringConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", srv.port()));

	const int chunkSize = 1024;
	const int chunkCount = 100;
	std::string sentData(chunkSize * chunkCount, 'A');
	for (int i = 0; i < chunkCount; i++)
	{
		const char* p = sentData.data() + i * chunkSize;
		int remaining = chunkSize;
		while (remaining > 0)
		{
			int n = ss.sendBytes(p, remaining);
			if (n <= 0) break;
			p += n;
			remaining -= n;
		}
	}

	// Close immediately after sending -- with bidirectional shutdown,
	// the receiver should still get all data.
	ss.close();

	Poco::Thread::sleep(200);
	Poco::Timestamp waitStart;
	while (srv.currentConnections() > 0 && !waitStart.isElapsed(10000000)) // 10s
	{
		Poco::Thread::sleep(100);
	}
	assertTrue(srv.currentConnections() == 0);
	srv.stop();

	assertTrue (CopyToStringConnection::data() == sentData);
}


void SecureStreamSocketTest::testPeerHostNameTooLong()
{
	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	// no certificate verification: only the SNI setup can reject this connection
	Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, "", Context::VERIFY_NONE);
	SecureStreamSocket ss(pContext);
	ss.setPeerHostName(std::string(256, 'a'));
	try
	{
		ss.connect(SocketAddress("127.0.0.1", svs.address().port()));
		fail("host name too long for SNI - must throw");
	}
	catch (Poco::Net::SSLException&)
	{
	}
}


void SecureStreamSocketTest::checkServerName(const std::string& hostName, const std::string& expected, bool nonBlocking)
{
	Context::Params serverParams;
	serverParams.privateKeyFile = Application::instance().config().getString("openSSL.server.privateKeyFile");
	serverParams.certificateFile = serverParams.privateKeyFile;
	serverParams.verificationMode = Context::VERIFY_NONE;
	Context::Ptr pServerContext = new Context(Context::TLS_SERVER_USE, serverParams);
	ServerNameRecorder recorder(pServerContext);
	const SocketAddress address = recorder.address();
	HelperThread thread(recorder);

	Context::Ptr pClientContext = new Context(Context::TLS_CLIENT_USE, "", Context::VERIFY_NONE);
	SecureStreamSocket ss(pClientContext);
	ss.setPeerHostName(hostName);
	const Poco::Timespan timeout(10, 0);
	if (nonBlocking)
	{
		ss.connectNB(address);
		assertTrue (ss.poll(timeout, Socket::SELECT_WRITE));
		Poco::Clock start;
		int rc = SecureStreamSocket::ERR_SSL_WANT_WRITE;
		while (rc < 0 && !start.isElapsed(timeout.totalMicroseconds()))
		{
			const int mode = rc == SecureStreamSocket::ERR_SSL_WANT_WRITE ? Socket::SELECT_WRITE : Socket::SELECT_READ;
			ss.poll(Poco::Timespan(0, 100000), mode);
			rc = ss.completeHandshake();
		}
		assertEqual (1, rc);
	}
	else
	{
		ss.connect(address, timeout);
	}
	assertEqual (hostName, ss.getPeerHostName());
	ss.close();
	thread.join();
	assertEqual (expected, recorder.serverName());
}


void SecureStreamSocketTest::testServerNameEncodesIDN()
{
	checkServerName("b\xC3\xBC" "cher.example", "xn--bcher-kva.example", false);
	checkServerName("sub.B\xC3\x9C" "CHER.example", "sub.xn--bcher-kva.example", false);
	checkServerName("xn--bcher-kva.example", "xn--bcher-kva.example", false);
	checkServerName("www.example.com", "www.example.com", false);
}


void SecureStreamSocketTest::testServerNameEncodesIDNNB()
{
	checkServerName("b\xC3\xBC" "cher.example", "xn--bcher-kva.example", true);
}


void SecureStreamSocketTest::testServerNameRejectsInvalidIDN()
{
	ErrorQueueCleaner cleaner;
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, "", Context::VERIFY_NONE);
	SecureStreamSocket ss(pContext);
	ss.setPeerHostName("\xFF.example");
	ERR_clear_error();
	try
	{
		ss.connect(svs.address(), Poco::Timespan(10, 0));
		fail("invalid UTF-8 host name for SNI - must throw");
	}
	catch (const Poco::Net::SSLException& exc)
	{
		assertTrue (exc.message().find("Cannot set the peer host name for SNI") == 0);
	}
	assertTrue (ERR_peek_error() == 0);
}


void SecureStreamSocketTest::testStaleErrorQueue()
{
	ErrorQueueCleaner cleaner;

	SecureServerSocket svs(0);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SocketAddress sa("127.0.0.1", svs.address().port());
	SecureStreamSocket ss1(sa);
	ss1.setBlocking(false);

	// an unrelated failure leaves an entry in this thread's OpenSSL error queue
	BIO* pBIO = BIO_new(BIO_s_mem());
	assertNotNullPtr (pBIO);
	assertNullPtr (PEM_read_bio_X509(pBIO, nullptr, nullptr, nullptr));
	BIO_free(pBIO);
	assertTrue (ERR_peek_error() != 0);

	char buffer[256];
	int rc = ss1.receiveBytes(buffer, sizeof(buffer));
	assertEqual (static_cast<int>(SecureStreamSocket::ERR_SSL_WANT_READ), rc);
	assertTrue (ERR_peek_error() == 0);

	ss1.setBlocking(true);
	ss1.setReceiveTimeout(Poco::Timespan(10, 0));
	std::string data("hello, world");
	ss1.sendBytes(data.data(), static_cast<int>(data.size()));
	rc = ss1.receiveBytes(buffer, sizeof(buffer));
	assertTrue (std::string(buffer, rc) == data);

	ss1.close();
}


void SecureStreamSocketTest::testHandshakeTimeout()
{
	// The certificate of the test servers is not one for this name, and no
	// name service is needed to tell the name from the local host.
	const std::string otherName("192.0.2.1");

	{
		SecureServerSocket svs(0);
		TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
		srv.start();

		SecureStreamSocket ss;
		ss.setPeerHostName(otherName);
		try
		{
			ss.connect(SocketAddress("127.0.0.1", svs.address().port()));
			fail("certificate for another host - must throw");
		}
		catch (Poco::Net::CertificateValidationException&)
		{
		}
	}

	// A server that does not answer the handshake within the time allowed
	// for connecting: there is no connection then, whatever the server
	// does afterwards.
	HeldBackServer server;
	Thread thread;
	thread.start(server);

	SecureStreamSocket ss;
	ss.setPeerHostName(otherName);
	std::string outcome("connected");
	try
	{
		ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(0, 250000));
	}
	catch (Poco::TimeoutException&)
	{
		outcome = "timeout";
	}
	catch (Poco::Exception& exc)
	{
		outcome = exc.displayText();
	}
	// the time allowed for connecting does not stay on the socket
	Poco::Timespan timeoutLeft(1, 0);
	try
	{
		timeoutLeft = ss.getReceiveTimeout();
	}
	catch (Poco::Exception&)
	{
	}
	// the server is let go before anything is asserted: its thread uses what is on this stack
	server.proceed();
	ss.close();
	thread.join();
	assertEqual (std::string("timeout"), outcome);
	assertTrue (timeoutLeft == Poco::Timespan());
	assertTrue (server.received().empty());
}


void SecureStreamSocketTest::testDefaultCipherListRefusesAnonymousServer()
{
	ErrorQueueCleaner cleaner;

	// a server without a certificate: it can only agree on a cipher suite without authentication,
	// which OpenSSL allows at security level 0 only
	Context::Params serverParams;
	serverParams.verificationMode = Context::VERIFY_NONE;
	serverParams.securityLevel = Context::SECURITY_LEVEL_NONE;
	serverParams.cipherList = "AECDH-AES256-SHA";
	Context::Ptr pServerContext = new Context(Context::TLS_SERVER_USE, serverParams);
	SecureServerSocket svs(0, 64, pServerContext);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	// the server does complete a handshake over that cipher suite: it is the client that refuses below
	Context::Params anonymousParams;
	anonymousParams.verificationMode = Context::VERIFY_NONE;
	anonymousParams.securityLevel = Context::SECURITY_LEVEL_NONE;
	anonymousParams.cipherList = serverParams.cipherList;
	Context::Ptr pAnonymousContext = new Context(Context::TLS_CLIENT_USE, anonymousParams);
	SecureStreamSocket anonymous(pAnonymousContext);
	anonymous.connect(SocketAddress("127.0.0.1", svs.address().port()), Poco::Timespan(10, 0));
	anonymous.setReceiveTimeout(Poco::Timespan(10, 0));
	const std::string data("hello, world");
	anonymous.sendBytes(data.data(), static_cast<int>(data.size()));
	char buffer[256];
	const int n = anonymous.receiveBytes(buffer, sizeof(buffer));
	assertTrue (std::string(buffer, n) == data);
	anonymous.close();

	// a client that accepts any server at any security level: only the cipher list can refuse
	Context::Params clientParams;
	clientParams.verificationMode = Context::VERIFY_NONE;
	clientParams.securityLevel = Context::SECURITY_LEVEL_NONE;
	Context::Ptr pClientContext = new Context(Context::TLS_CLIENT_USE, clientParams);
	SecureStreamSocket ss(pClientContext);
	try
	{
		ss.connect(SocketAddress("127.0.0.1", svs.address().port()), Poco::Timespan(10, 0));
		fail("server without a certificate - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
		fail("the cipher list, not the certificate verification, must refuse the server");
	}
	catch (Poco::Net::SSLException&)
	{
	}
}


void SecureStreamSocketTest::testClientRejectsAnonymousServer()
{
	ErrorQueueCleaner cleaner;

	const std::string anonymousSuite("AECDH-AES256-SHA");

	// a server without a certificate: it can only agree on a cipher suite without authentication,
	// which OpenSSL allows at security level 0 only
	Context::Params serverParams;
	serverParams.verificationMode = Context::VERIFY_NONE;
	serverParams.securityLevel = Context::SECURITY_LEVEL_NONE;
	serverParams.cipherList = anonymousSuite;
	Context::Ptr pServerContext = new Context(Context::TLS_SERVER_USE, serverParams);
	SecureServerSocket svs(0, 64, pServerContext);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();
	const SocketAddress address("127.0.0.1", svs.address().port());
	const Poco::Timespan timeout(10, 0);

	// the client allows the suite, so that the handshake itself succeeds
	auto clientContext = [&anonymousSuite](Context::VerificationMode mode)
	{
		Context::Params params;
		params.verificationMode = mode;
		params.securityLevel = Context::SECURITY_LEVEL_NONE;
		params.cipherList = anonymousSuite;
		Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, params);
		pContext->disableProtocols(Context::PROTO_TLSV1_3);
		return pContext;
	};

	{
		SecureStreamSocket ss(clientContext(Context::VERIFY_NONE));
		ss.connect(address, timeout);
		assertFalse (ss.havePeerCertificate());
	}

	try
	{
		SecureStreamSocket ss(clientContext(Context::VERIFY_STRICT));
		ss.connect(address, timeout);
		fail("strict verification, server without a certificate - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}

	try
	{
		// not a loopback name: relaxed verification makes no exception for it
		SecureStreamSocket ss(clientContext(Context::VERIFY_RELAXED));
		ss.setPeerHostName("192.0.2.1");
		ss.connect(address, timeout);
		fail("relaxed verification, server without a certificate - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}

	try
	{
		Context::Ptr pContext = clientContext(Context::VERIFY_RELAXED);
		pContext->enableExtendedCertificateVerification(false);
		SecureStreamSocket ss(pContext);
		ss.connect(address, timeout);
		fail("no extended verification, server without a certificate - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}
}


void SecureStreamSocketTest::testRelaxedServerAcceptsClientWithoutCertificate()
{
	ErrorQueueCleaner cleaner;

	// the server asks for a client certificate and does not require one
	Context::Params serverParams;
	serverParams.privateKeyFile = Application::instance().config().getString("openSSL.server.privateKeyFile");
	serverParams.certificateFile = serverParams.privateKeyFile;
	serverParams.caLocation = Application::instance().config().getString("openSSL.server.caConfig");
	serverParams.verificationMode = Context::VERIFY_RELAXED;
	Context::Ptr pServerContext = new Context(Context::TLS_SERVER_USE, serverParams);
	SecureServerSocket svs(0, 64, pServerContext);
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	Context::Params clientParams;
	clientParams.verificationMode = Context::VERIFY_NONE;
	Context::Ptr pClientContext = new Context(Context::TLS_CLIENT_USE, clientParams);
	SecureStreamSocket ss(pClientContext);
	const Poco::Timespan timeout(10, 0);
	ss.connect(SocketAddress("127.0.0.1", svs.address().port()), timeout);
	ss.setReceiveTimeout(timeout);
	const std::string data("hello, world");
	ss.sendBytes(data.data(), static_cast<int>(data.size()));
	char buffer[256];
	const int n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n > 0);
	assertTrue (std::string(buffer, n) == data);
}


void SecureStreamSocketTest::testLoopbackPeerHostName()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();
	const SocketAddress address("127.0.0.1", svs.address().port());

	// the certificate of the test server is not one for any of these names
	const std::vector<std::string> names = {"localhost", "LocalHost", "127.0.0.1", "::1"};
	for (const auto& name: names)
	{
		SecureStreamSocket ss;
		ss.setPeerHostName(name);
		ss.connect(address, Poco::Timespan(10, 0));
		ss.setReceiveTimeout(Poco::Timespan(10, 0));
		std::string data("hello, world");
		ss.sendBytes(data.data(), static_cast<int>(data.size()));
		char buffer[256];
		int n = ss.receiveBytes(buffer, sizeof(buffer));
		assertTrue (n > 0);
		assertTrue (std::string(buffer, n) == data);
		ss.close();
	}
}


void SecureStreamSocketTest::testTunneledLoopbackPeerIsVerified()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();
	const SocketAddress address("127.0.0.1", svs.address().port());

	// not tunneled: the peer is on this host, so the host name check is left out
	StreamSocket direct;
	direct.connect(address, Poco::Timespan(10, 0));
	SecureStreamSocket ss = SecureStreamSocket::attach(direct, "localhost", SSLManager::instance().defaultClientContext(), nullptr, false);
	ss.close();

	// tunneled: the peer address is that of a proxy, so the host name is checked
	StreamSocket tunnel;
	tunnel.connect(address, Poco::Timespan(10, 0));
	try
	{
		SecureStreamSocket tunneled = SecureStreamSocket::attach(tunnel, "localhost", SSLManager::instance().defaultClientContext(), nullptr, true);
		fail("certificate for another host, tunneled connection - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}
}


void SecureStreamSocketTest::testResolvedLoopbackNameIsVerified()
{
	// names that a host may resolve to a loopback address without being "localhost"
	const std::vector<std::string> candidates = {"ip6-localhost", "localhost.localdomain", "poco-test.localhost"};
	std::string name;
	for (const auto& candidate: candidates)
	{
		try
		{
			if (SocketAddress(candidate, 0).host().isLoopback())
			{
				name = candidate;
				break;
			}
		}
		catch (Poco::Exception&)
		{
		}
	}
	if (name.empty())
	{
		std::cout << "no name other than localhost resolves to a loopback address; test skipped" << std::endl;
		return;
	}

	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.setPeerHostName(name);
	try
	{
		ss.connect(SocketAddress("127.0.0.1", svs.address().port()), Poco::Timespan(10, 0));
		fail("certificate for another host, name resolves to loopback - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}
}


void SecureStreamSocketTest::testLocalhostNameOnOtherAddressIsVerified()
{
#ifdef POCO_NET_HAS_INTERFACE
	// an address of this host that is not a loopback address and accepts connections
	Poco::Net::IPAddress host;
	for (const auto& interfc: Poco::Net::NetworkInterface::list())
	{
		for (const auto& entry: interfc.addressList())
		{
			const Poco::Net::IPAddress& candidate = entry.get<Poco::Net::NetworkInterface::IP_ADDRESS>();
			if (host.isWildcard() && candidate.family() == Poco::Net::IPAddress::IPv4 && !candidate.isLoopback() && !candidate.isWildcard() && acceptsConnections(candidate))
			{
				host = candidate;
			}
		}
	}
	if (host.isWildcard())
	{
		std::cout << "this host has no IPv4 address other than loopback that accepts connections; test skipped" << std::endl;
		return;
	}

	SecureServerSocket svs(SocketAddress(host, 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.setPeerHostName("localhost");
	try
	{
		ss.connect(SocketAddress(host, svs.address().port()), Poco::Timespan(10, 0));
		fail("certificate for another host, peer not on loopback - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}
#else
	std::cout << "no network interface detection on this platform; test skipped" << std::endl;
#endif
}


void SecureStreamSocketTest::testCompleteHandshakeVerifiesPeer()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.setLazyHandshake(true);
	// the certificate of the test server is not one for this name
	ss.setPeerHostName("192.0.2.1");
	ss.connect(SocketAddress("127.0.0.1", svs.address().port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	try
	{
		ss.completeHandshake();
		fail("certificate for another host - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}

	// the failed check does not leave a connection that can be used
	try
	{
		ss.sendBytes("hello", 5);
		fail("certificate for another host, send after the failed handshake - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}
}


void SecureStreamSocketTest::testCompleteHandshakeVerifiesPeerNB()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	// the certificate of the test server is not one for this name
	ss.setPeerHostName("192.0.2.1");
	ss.connectNB(SocketAddress("127.0.0.1", svs.address().port()));

	const Poco::Timespan timeout(10, 0);
	assertTrue (ss.poll(timeout, Socket::SELECT_WRITE));
	Poco::Timestamp start;
	int rc = SecureStreamSocket::ERR_SSL_WANT_WRITE;
	try
	{
		while (rc < 0 && !start.isElapsed(timeout.totalMicroseconds()))
		{
			const int mode = rc == SecureStreamSocket::ERR_SSL_WANT_WRITE ? Socket::SELECT_WRITE : Socket::SELECT_READ;
			ss.poll(Poco::Timespan(0, 100000), mode);
			rc = ss.completeHandshake();
		}
		fail("certificate for another host - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}
}


void SecureStreamSocketTest::testCompleteHandshakeAcceptsPeer()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.setLazyHandshake(true);
	// the name in the certificate of the test server
	ss.setPeerHostName("www.appinf.com");
	ss.connect(SocketAddress("127.0.0.1", svs.address().port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	assertEqual (1, ss.completeHandshake());

	std::string data("hello, world");
	ss.sendBytes(data.data(), static_cast<int>(data.size()));
	char buffer[256];
	int n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n > 0);
	assertTrue (std::string(buffer, n) == data);

	ss.close();
}


void SecureStreamSocketTest::testServerCompleteHandshakeVerifiesClientCertificate()
{
	ErrorQueueCleaner cleaner;

	// the server requires a client certificate and completes the handshake itself
	Context::Params serverParams;
	serverParams.privateKeyFile = Application::instance().config().getString("openSSL.server.privateKeyFile");
	serverParams.certificateFile = serverParams.privateKeyFile;
	// the certificate of the test client is self-signed
	serverParams.caLocation = Application::instance().config().getString("openSSL.client.privateKeyFile");
	serverParams.verificationMode = Context::VERIFY_STRICT;
	Context::Ptr pServerContext = new Context(Context::TLS_SERVER_USE, serverParams);
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0), 64, pServerContext);

	// the certificate of the test client is not one for its IP address
	SecureStreamSocket client;
	client.connectNB(svs.address());

	const Poco::Timespan timeout(10, 0);
	assertTrue (svs.poll(timeout, Socket::SELECT_READ));
	SecureStreamSocket server(svs.acceptConnection());
	server.setBlocking(false);
	assertTrue (client.poll(timeout, Socket::SELECT_WRITE));

	Poco::Timestamp start;
	int clientRc = SecureStreamSocket::ERR_SSL_WANT_WRITE;
	int serverRc = SecureStreamSocket::ERR_SSL_WANT_READ;
	bool refused = false;
	while (!refused && serverRc < 0 && !start.isElapsed(timeout.totalMicroseconds()))
	{
		// the client accepts the server: an exception of the client is an error of the test
		if (clientRc < 0) clientRc = client.completeHandshake();
		server.poll(Poco::Timespan(0, 100000), Socket::SELECT_READ);
		try
		{
			serverRc = server.completeHandshake();
		}
		catch (Poco::Net::CertificateValidationException&)
		{
			refused = true;
		}
	}
	if (!refused) fail("client certificate for another host - must throw");
}


void SecureStreamSocketTest::testServerHandshakeDripFeed()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	StreamSocket client;
	client.connect(SocketAddress("127.0.0.1", svs.address().port()), Poco::Timespan(10, 0));
	assertTrue (svs.poll(Poco::Timespan(10, 0), Socket::SELECT_READ));
	// the handshake of an accepted socket is made with its first data
	StreamSocket socket = svs.acceptConnection();
	socket.setReceiveTimeout(Poco::Timespan(1, 0));

	DripFeeder feeder(client);
	Thread thread;
	thread.start(feeder);

	std::string outcome("received");
	Poco::Timestamp start;
	try
	{
		char buffer[256];
		socket.receiveBytes(buffer, sizeof(buffer));
	}
	catch (Poco::TimeoutException&)
	{
		outcome = "timeout";
	}
	catch (Poco::Exception& exc)
	{
		outcome = exc.displayText();
	}
	const Poco::Timespan elapsed = start.elapsed();
	const bool blocking = socket.getBlocking();
	feeder.stop();
	thread.join();
	assertEqual (std::string("timeout"), outcome);
	// the receive timeout limits the handshake, not the wait for the next byte
	assertTrue (elapsed < Poco::Timespan(4, 0));
	assertTrue (blocking);
}


void SecureStreamSocketTest::testClientHandshakeDripFeed()
{
	ServerSocket server(SocketAddress("127.0.0.1", 0));
	DripFeeder feeder(server);
	Thread thread;
	thread.start(feeder);

	SecureStreamSocket ss;
	std::string outcome("connected");
	Poco::Timestamp start;
	try
	{
		ss.connect(SocketAddress("127.0.0.1", server.address().port()), Poco::Timespan(1, 0));
	}
	catch (Poco::TimeoutException&)
	{
		outcome = "timeout";
	}
	catch (Poco::Exception& exc)
	{
		outcome = exc.displayText();
	}
	const Poco::Timespan elapsed = start.elapsed();
	const bool blocking = ss.getBlocking();
	feeder.stop();
	thread.join();
	assertEqual (std::string("timeout"), outcome);
	// the time allowed for connecting limits the handshake, not the wait for the next byte
	assertTrue (elapsed < Poco::Timespan(4, 0));
	assertTrue (blocking);
}


void SecureStreamSocketTest::testHandshakeLeavesSocketBlocking()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.setLazyHandshake(true);
	ss.connect(SocketAddress("127.0.0.1", svs.address().port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	assertEqual (1, ss.completeHandshake());
	assertTrue (ss.getBlocking());

	std::string data("hello, world");
	ss.sendBytes(data.data(), static_cast<int>(data.size()));
	char buffer[256];
	int n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n > 0);
	assertTrue (std::string(buffer, n) == data);

	ss.close();
}


void SecureStreamSocketTest::testCloseAfterSendTimeout()
{
	ParkedServer server;
	HelperThread thread(server, [&server]() { server.release(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setSendBufferSize(4096);
	ss.setSendTimeout(Poco::Timespan(0, 250000));
	ss.setReceiveTimeout(Poco::Timespan(6, 0));
	const bool timedOut = sendUntilTimeout(ss);

	// the peer cannot answer a close_notify that stays behind unsent data
	Poco::Timestamp start;
	ss.close();
	const Poco::Timespan elapsed = start.elapsed();

	thread.join();

	assertTrue (timedOut);
	assertTrue (elapsed < Poco::Timespan(2, 0));
}


void SecureStreamSocketTest::testCloseAfterSendAndReceiveTimeout()
{
	ParkedServer server;
	HelperThread thread(server, [&server]() { server.release(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setSendBufferSize(4096);
	ss.setSendTimeout(Poco::Timespan(0, 250000));
	ss.setReceiveTimeout(Poco::Timespan(0, 300000));
	const bool sendTimedOut = sendUntilTimeout(ss);

	bool receiveTimedOut = false;
	try
	{
		char buffer[256];
		ss.receiveBytes(buffer, sizeof(buffer));
	}
	catch (Poco::TimeoutException&)
	{
		receiveTimedOut = true;
	}

	ss.setReceiveTimeout(Poco::Timespan(6, 0));
	Poco::Timestamp start;
	ss.close();
	const Poco::Timespan elapsed = start.elapsed();

	thread.join();

	assertTrue (sendTimedOut);
	assertTrue (receiveTimedOut);
	assertTrue (elapsed < Poco::Timespan(2, 0));
}


void SecureStreamSocketTest::testCloseAfterReceiveTimeout()
{
	ParkedServer server;
	HelperThread thread(server, [&server]() { server.release(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(0, 300000));

	bool receiveTimedOut = false;
	try
	{
		char buffer[256];
		ss.receiveBytes(buffer, sizeof(buffer));
	}
	catch (Poco::TimeoutException&)
	{
		receiveTimedOut = true;
	}

	// the peer keeps the connection open and never sends its close_notify
	ss.setReceiveTimeout(Poco::Timespan(6, 0));
	Poco::Timestamp start;
	ss.close();
	const Poco::Timespan elapsed = start.elapsed();

	thread.join();

	assertTrue (receiveTimedOut);
	// the wait for the close_notify has its own limit, shorter than the receive timeout
	assertTrue (elapsed < Poco::Timespan(3, 0));
}


void SecureStreamSocketTest::testCloseEndsBlockedReceive()
{
	ParkedServer server;
	HelperThread thread(server, [&server]() { server.release(); });

	GatedSocketImpl* pImpl = new GatedSocketImpl;
	StreamSocket socket(pImpl);
	socket.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	socket.setReceiveTimeout(Poco::Timespan(30, 0));
	SecureStreamSocket ss(SecureStreamSocket::attach(socket, "127.0.0.1"));

	// the peer sends nothing, so the receive waits for its timeout
	pImpl->arm();
	Thread receiver;
	receiver.startFunc([&ss]() { receiveOnce(ss); });
	const bool entered = pImpl->waitEntered();
	pImpl->proceed();

	Poco::Timestamp start;
	ss.close();
	const Poco::Timespan elapsed = start.elapsed();
	const bool receiveEnded = receiver.tryJoin(40000);

	thread.join();

	assertTrue (entered);
	assertTrue (elapsed < Poco::Timespan(3, 0));
	assertTrue (receiveEnded);
}


void SecureStreamSocketTest::testShutdownEndsBlockedReceive()
{
	int rc = -1;
	const bool ended = endsBlockedReceive([&rc](SecureStreamSocket& ss) { rc = ss.shutdown(); });

	assertTrue (ended);
	assertEqual (0, rc);
}


void SecureStreamSocketTest::testAbortEndsBlockedReceive()
{
	assertTrue (endsBlockedReceive([](SecureStreamSocket& ss) { ss.abort(); }));
}


void SecureStreamSocketTest::testAbortEndsConnect()
{
	// A listening socket whose backlog is full does not answer a connect.
	constexpr std::size_t MAX_BACKLOG = 64;
	ServerSocket listener(SocketAddress("127.0.0.1", 0), 1);
	std::vector<StreamSocket> backlog;
	bool full = false;
	while (!full && backlog.size() < MAX_BACKLOG)
	{
		StreamSocket socket;
		try
		{
			socket.connect(listener.address(), Poco::Timespan(0, 200000));
			backlog.push_back(socket);
		}
		catch (Poco::TimeoutException&)
		{
			full = true;
		}
		catch (Poco::Net::ConnectionResetException&)
		{
			// a system may reset those that are too many (seen on macOS 27)
			break;
		}
	}
	if (!full)
	{
		std::cout << "Every connect gets an answer, test skipped." << std::endl;
		return;
	}

	SecureStreamSocket ss;
	std::string outcome("connected");
	Thread connector;
	connector.startFunc([&ss, &listener, &outcome]()
	{
		try
		{
			ss.connect(listener.address(), Poco::Timespan(5, 0));
		}
		catch (Poco::TimeoutException&)
		{
			outcome = "timeout";
		}
		catch (Poco::Net::ConnectionRefusedException&)
		{
			// how such a connect ends on Windows after two seconds
			outcome = "refused";
		}
		catch (Poco::Exception&)
		{
			outcome = "aborted";
		}
	});

	// an abort before the connect has begun ends nothing
	do
	{
		try
		{
			ss.abort();
		}
		catch (Poco::Exception&)
		{
		}
	}
	while (!connector.tryJoin(10));
	assertEqual (std::string("aborted"), outcome);
}


void SecureStreamSocketTest::testConnectDuringAbort()
{
	// The call that the abort ends can return before abort() does, and its
	// thread can connect again: the abort leaves the next connection alone.
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();
	const SocketAddress address("127.0.0.1", svs.address().port());
	const Poco::Timespan timeout(10, 0);

	LateAbortSocketImpl* pImpl = new LateAbortSocketImpl;
	StreamSocket socket(pImpl);
	socket.connect(address, timeout);
	socket.setReceiveTimeout(timeout);
	SecureStreamSocket ss(SecureStreamSocket::attach(socket, "127.0.0.1"));

	Thread receiver;
	receiver.startFunc([&ss, &address, &timeout, pImpl]()
	{
		receiveOnce(ss);
		pImpl->callEnded();
		try
		{
			ss.close();
			ss.connect(address, timeout);
		}
		catch (Poco::Exception&)
		{
		}
		pImpl->connectedAgain();
	});
	ss.abort();
	receiver.join();

	std::string received;
	try
	{
		const std::string data("hello");
		char buffer[256];
		ss.sendBytes(data.data(), static_cast<int>(data.size()));
		received.assign(buffer, ss.receiveBytes(buffer, sizeof(buffer)));
	}
	catch (Poco::Exception& exc)
	{
		received = exc.displayText();
	}
	ss.close();
	srv.stop();
	assertEqual (std::string("hello"), received);
}


#if !defined(_WIN32)
// On Windows, closing the descriptor ends the receive, so close() does not wait for it.
void SecureStreamSocketTest::testCloseWaitsForReceive()
{
	ParkedServer server;
	HelperThread thread(server, [&server]() { server.release(); });

	GatedSocketImpl* pImpl = new GatedSocketImpl;
	StreamSocket socket(pImpl);
	socket.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	socket.setReceiveTimeout(Poco::Timespan(30, 0));
	SecureStreamSocket ss(SecureStreamSocket::attach(socket, "127.0.0.1"));

	// the receive stays inside the TLS connection until it may proceed
	pImpl->arm();
	Thread receiver;
	receiver.startFunc([&ss]() { receiveOnce(ss); });
	const bool entered = pImpl->waitEntered();

	Thread closer;
	closer.startFunc([&ss]() { ss.close(); });
	// the descriptor must stay open while the receive uses it
	const bool closedDuringReceive = closer.tryJoin(500);
	pImpl->proceed();
	const bool receiveEnded = receiver.tryJoin(40000);
	const bool closed = closedDuringReceive || closer.tryJoin(10000);

	thread.join();

	assertTrue (entered);
	assertTrue (!closedDuringReceive);
	assertTrue (receiveEnded);
	assertTrue (closed);
}
#endif


void SecureStreamSocketTest::testShutdownWaitsForShortReceive()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	GatedSocketImpl* pImpl = new GatedSocketImpl;
	StreamSocket socket(pImpl);
	socket.connect(SocketAddress("127.0.0.1", svs.address().port()), Poco::Timespan(10, 0));
	socket.setReceiveTimeout(Poco::Timespan(10, 0));
	SecureStreamSocket ss(SecureStreamSocket::attach(socket, "127.0.0.1"));

	// with the answer of the peer at hand the receive returns at once
	std::string data("hello, world");
	ss.sendBytes(data.data(), static_cast<int>(data.size()));
	const bool answered = ss.poll(Poco::Timespan(10, 0), Socket::SELECT_READ);

	pImpl->arm();
	Thread receiver;
	receiver.startFunc([&ss]() { receiveOnce(ss); });
	const bool entered = pImpl->waitEntered();

	// shutdown() finds the receive inside the TLS connection; the receive is
	// released shortly after, well within the time that shutdown() waits for the lock
	int rc = -1;
	Poco::Event started;
	Thread shutdownThread;
	shutdownThread.startFunc([&ss, &rc, &started]()
	{
		try
		{
			started.set();
			rc = ss.shutdown();
		}
		catch (Poco::Exception&)
		{
		}
	});
	const bool shutdownStarted = started.tryWait(10000);
	const bool shutdownEndedEarly = shutdownThread.tryJoin(5);
	pImpl->proceed();
	const bool receiveEnded = receiver.tryJoin(40000);
	const bool shutdownEnded = shutdownEndedEarly || shutdownThread.tryJoin(40000);
	ss.close();

	assertTrue (answered);
	assertTrue (entered);
	assertTrue (shutdownStarted);
	assertTrue (receiveEnded);
	assertTrue (shutdownEnded);
	// 1 means that the close_notify was sent and the one of the peer was received
	assertEqual (1, rc);
}


void SecureStreamSocketTest::testShutdownWithoutPeerAnswer()
{
	ParkedServer server;
	HelperThread thread(server, [&server]() { server.release(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(6, 0));

	Poco::Timestamp start;
	const int rc = ss.shutdown();
	const Poco::Timespan elapsed = start.elapsed();
	const bool blocking = ss.getBlocking();

	thread.join();

	// 0 means that the close_notify was sent and the one of the peer was not received
	assertEqual (0, rc);
	assertTrue (elapsed < Poco::Timespan(3, 0));
	assertTrue (blocking);
}


#if !defined(_WIN32)
// On Windows, a send that times out fails with WSAETIMEDOUT, which OpenSSL takes as a fatal error, so no close_notify alert follows.
void SecureStreamSocketTest::testShutdownWaitsForSendBuffer()
{
	// the peer starts to read later than shutdown() waits for a close_notify
	DelayedReader server(Poco::Timespan(1, 500000));
	HelperThread thread(server, [&server]() { server.readAfterDelay(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setSendBufferSize(4096);
	ss.setSendTimeout(Poco::Timespan(0, 250000));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));

	// fill the receive buffer of the peer, which does not read yet
	bool sendTimedOut = false;
	const std::string data(4096, 'x');
	for (int i = 0; i < 16384 && !sendTimedOut; i++)
	{
		try
		{
			ss.sendBytes(data.data(), static_cast<int>(data.size()));
		}
		catch (Poco::TimeoutException&)
		{
			sendTimedOut = true;
		}
	}

	// complete the send that timed out: with room in the send buffer
	// no unsent TLS record is left, and the data stays in that buffer
	ss.setSendBufferSize(262144);
	ss.setSendTimeout(Poco::Timespan(10, 0));
	for (int i = 0; i < 4; i++)
	{
		ss.sendBytes(data.data(), static_cast<int>(data.size()));
	}
	// leaves no room for the close_notify until the peer reads
	ss.setSendBufferSize(4096);

	server.readAfterDelay();
	const int rc = ss.shutdown();
	ss.close();

	thread.join();

	assertTrue (sendTimedOut);
	// the close_notify has the send timeout as its limit
	assertTrue (rc >= 0);
	assertTrue (server.closedByAlert());
}
#endif


void SecureStreamSocketTest::testShutdownWaitsForPeer()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", svs.address().port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));

	std::string data("hello, world");
	ss.sendBytes(data.data(), static_cast<int>(data.size()));
	char buffer[256];
	int n = ss.receiveBytes(buffer, sizeof(buffer));
	assertTrue (n > 0);

	// 1 means that the close_notify of the peer was received
	assertEqual (1, ss.shutdown());
	ss.close();
}


void SecureStreamSocketTest::testShutdownAfterReceiveError()
{
	AbortingServer server;
	HelperThread thread(server, [&server]() { server.release(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	server.release();

	bool receiveFailed = false;
	try
	{
		char buffer[256];
		ss.receiveBytes(buffer, sizeof(buffer));
	}
	catch (Poco::TimeoutException&)
	{
	}
	catch (Poco::IOException&)
	{
		receiveFailed = true;
	}
	thread.join();
	assertTrue (receiveFailed);

	// no close_notify is sent on a connection that has failed
	assertEqual (0, ss.shutdown());
}


void SecureStreamSocketTest::testShutdownAfterSendError()
{
	AbortingServer server;
	HelperThread thread(server, [&server]() { server.release(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setSendTimeout(Poco::Timespan(10, 0));
	server.release();
	thread.join();

	// the peer has reset the connection
	bool sendFailed = false;
	const std::string data(65536, 'x');
	try
	{
		for (int i = 0; i < 1024; i++)
		{
			ss.sendBytes(data.data(), static_cast<int>(data.size()));
		}
	}
	catch (Poco::TimeoutException&)
	{
	}
	catch (Poco::IOException&)
	{
		sendFailed = true;
	}
	assertTrue (sendFailed);

	assertEqual (0, ss.shutdown());
}


void SecureStreamSocketTest::testShutdownOnResetConnection()
{
	AbortingServer server;
	HelperThread thread(server, [&server]() { server.release(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	server.release();
	thread.join();

	// shutdown() is the first call to meet the reset
	assertEqual (0, ss.shutdown());
	assertEqual (0, ss.shutdown());
}


void SecureStreamSocketTest::testShutdownAfterReceiveTimeout()
{
	DelayedReader server(Poco::Timespan(0, 0));
	HelperThread thread(server, [&server]() { server.readAfterDelay(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(0, 300000));

	bool receiveTimedOut = false;
	try
	{
		char buffer[256];
		ss.receiveBytes(buffer, sizeof(buffer));
	}
	catch (Poco::TimeoutException&)
	{
		receiveTimedOut = true;
	}

	server.readAfterDelay();
	const int rc = ss.shutdown();
	ss.close();
	thread.join();

	assertTrue (receiveTimedOut);
	// a receive that timed out is no failure of the connection
	assertTrue (rc >= 0);
	assertTrue (server.closedByAlert());
}


void SecureStreamSocketTest::testReceiveAfterFatalErrorStaleError()
{
	ServerSocket listener(SocketAddress("127.0.0.1", 0));
	Thread server;
	server.startFunc([&listener]()
	{
		try
		{
			StreamSocket plain = listener.acceptConnection();
			SecureStreamSocket secure = SecureStreamSocket::attach(plain, SSLManager::instance().defaultServerContext());
			secure.completeHandshake();
			// a TLS record that cannot be decrypted
			const std::string record = std::string("\x17\x03\x03\x00\x20", 5) + std::string(32, 'x');
			plain.sendBytes(record.data(), static_cast<int>(record.size()));
			// wait for the client to close the connection
			char buffer[256];
			while (plain.receiveBytes(buffer, sizeof(buffer)) > 0)
			{
			}
		}
		catch (Poco::Exception&)
		{
		}
	});

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", listener.address().port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(5, 0));

	// A caller that repeats a blocking receive for a negative result, as
	// WebSocket does, must see the error every time.
	int failed = 0;
	for (int i = 0; i < 3; ++i)
	{
		setLastSocketError(POCO_EWOULDBLOCK);
		try
		{
			char buffer[256];
			ss.receiveBytes(buffer, sizeof(buffer));
		}
		catch (Poco::Net::SSLException&)
		{
			++failed;
		}
		catch (Poco::Exception&)
		{
		}
	}
	ss.close();
	server.join();

	assertEqual (3, failed);
}


void SecureStreamSocketTest::testReceiveAfterCloseNotifyStaleError()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", svs.address().port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(2, 0));

	// 1 means that the close_notify of the peer was received
	assertEqual (1, ss.shutdown());

	// the receive ends in OpenSSL without a call that would set the error code
	setLastSocketError(POCO_EINTR);
	char buffer[256];
	int n = -1;
	Poco::Timestamp start;
	try
	{
		n = ss.receiveBytes(buffer, sizeof(buffer));
	}
	catch (Poco::TimeoutException&)
	{
	}
	const Poco::Timespan elapsed = start.elapsed();

	assertEqual (0, n);
	assertTrue (elapsed < Poco::Timespan(1, 0));
}


void SecureStreamSocketTest::testSendAfterShutdownStaleError()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", svs.address().port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	ss.setSendTimeout(Poco::Timespan(2, 0));

	assertEqual (1, ss.shutdown());

	// OpenSSL refuses the send without a call that would set the error code
	for (const int staleError: {POCO_EINTR, POCO_EWOULDBLOCK, POCO_ENOTCONN})
	{
		setLastSocketError(staleError);
		bool refused = false;
		Poco::Timestamp start;
		try
		{
			ss.sendBytes("x", 1);
		}
		catch (Poco::Net::SSLException&)
		{
			refused = true;
		}
		catch (Poco::Exception&)
		{
		}
		const Poco::Timespan elapsed = start.elapsed();

		assertTrue (refused);
		assertTrue (elapsed < Poco::Timespan(1, 0));
	}
}


void SecureStreamSocketTest::testAbortConnectionIdle()
{
	StreamingServer server(true);
	HelperThread serverThread(server, [&server]() { server.stop(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));

	// the reader is outside a socket call, as in a callback, when the connection is aborted
	Poco::Event received;
	Poco::Event aborted;
	Thread reader;
	reader.startFunc([&ss, &received, &aborted]()
	{
		try
		{
			char buffer[256];
			ss.receiveBytes(buffer, sizeof(buffer));
			received.set();
			aborted.tryWait(10000);
			while (ss.receiveBytes(buffer, sizeof(buffer)) > 0)
			{
			}
		}
		catch (Poco::Exception&)
		{
		}
	});
	const bool chunkReceived = received.tryWait(10000);

	const Poco::Clock start;
	ss.impl()->abortConnection();
	const Poco::Timespan elapsed(start.elapsed());
	aborted.set();
	const bool readerEnded = reader.tryJoin(1000);
	// a reader that did not end receives the chunks until the server stops
	serverThread.join();
	reader.join();

	assertTrue (chunkReceived);
	assertTrue (elapsed < Poco::Timespan(0, 100000));
	assertTrue (readerEnded);
	assertFalse (server.closedByAlert());
}


void SecureStreamSocketTest::testAbortConnectionDuringReceive()
{
	StreamingServer server(false);
	HelperThread serverThread(server, [&server]() { server.stop(); });

	GatedSocketImpl* pImpl = new GatedSocketImpl;
	StreamSocket socket(pImpl);
	socket.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	socket.setReceiveTimeout(Poco::Timespan(10, 0));
	SecureStreamSocket ss(SecureStreamSocket::attach(socket, "127.0.0.1"));

	// the server sends nothing, so the receive waits for its timeout
	pImpl->arm();
	Thread receiver;
	receiver.startFunc([&ss]() { receiveOnce(ss); });
	const bool entered = pImpl->waitEntered();
	pImpl->proceed();

	const Poco::Clock start;
	ss.impl()->abortConnection();
	const Poco::Timespan elapsed(start.elapsed());
	const bool receiveEnded = receiver.tryJoin(1000);
	receiver.join();
	serverThread.join();

	assertTrue (entered);
	assertTrue (elapsed < Poco::Timespan(0, 100000));
	assertTrue (receiveEnded);
	assertFalse (server.closedByAlert());
}


void SecureStreamSocketTest::testAbortConnectionDuringSend()
{
	ParkedServer server;
	HelperThread serverThread(server, [&server]() { server.release(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setSendTimeout(Poco::Timespan(10, 0));

	std::atomic<int> sent(0);
	bool timedOut = false;
	Thread sender;
	sender.startFunc([&ss, &sent, &timedOut]()
	{
		const std::string data(65536, 'x');
		try
		{
			while (ss.sendBytes(data.data(), static_cast<int>(data.size())) > 0) ++sent;
		}
		catch (Poco::TimeoutException&)
		{
			timedOut = true;
		}
		catch (Poco::Exception&)
		{
		}
	});
	// the server reads nothing: a send waits once the buffers are full, and no more is sent
	int before = 0;
	do
	{
		before = sent;
		Thread::sleep(50);
	}
	while (before != sent);

	const Poco::Clock start;
	ss.impl()->abortConnection();
	const Poco::Timespan elapsed(start.elapsed());
	const bool sendEnded = sender.tryJoin(1000);
	sender.join();
	serverThread.join();

	assertTrue (elapsed < Poco::Timespan(0, 100000));
	assertTrue (sendEnded);
	assertFalse (timedOut);
}


#if defined(POCO_OS_FAMILY_UNIX)
void SecureStreamSocketTest::testCloseAfterAbortConnection()
{
	StreamingServer server(false);
	HelperThread serverThread(server, [&server]() { server.stop(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.impl()->abortConnection();

	// a write to the connection, which is shut down, would raise the signal
	BlockedPipeSignal signal;
	ss.close();
	const bool raised = signal.raised();
	serverThread.join();

	assertFalse (raised);
}


void SecureStreamSocketTest::testReceiveInterruptedNoTimeout()
{
	InterruptingSignal signal;
	Poco::Event interrupted;
	ReplyingServer server(interrupted);
	HelperThread serverThread(server, [&interrupted]() { interrupted.set(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan());

	// the server replies only after five signals, and the signals go on until the receive returns
	Interrupter interrupter(pthread_self(), [&interrupted]() { interrupted.set(); });
	HelperThread interrupterThread(interrupter, [&interrupter]() { interrupter.stop(); });

	char buffer[256];
	int n = -1;
	std::string outcome("received");
	try
	{
		n = ss.receiveBytes(buffer, sizeof(buffer));
	}
	catch (Poco::Exception& exc)
	{
		outcome = exc.displayText();
	}

	interrupterThread.join();
	serverThread.join();

	assertEqual (std::string("received"), outcome);
	assertEqual (4, n);
	assertEqual (std::string("pong"), std::string(buffer, n));
}


void SecureStreamSocketTest::testReceiveInterruptedWithTimeout()
{
	InterruptingSignal signal;
	ParkedServer server;
	HelperThread serverThread(server, [&server]() { server.release(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(0, 300000));

	Interrupter interrupter(pthread_self(), []() {});
	HelperThread interrupterThread(interrupter, [&interrupter]() { interrupter.stop(); });

	std::string outcome("received");
	Poco::Timestamp start;
	try
	{
		char buffer[256];
		ss.receiveBytes(buffer, sizeof(buffer));
	}
	catch (Poco::TimeoutException&)
	{
		outcome = "timeout";
	}
	catch (Poco::Exception& exc)
	{
		outcome = exc.displayText();
	}
	const Poco::Timespan elapsed = start.elapsed();

	interrupterThread.join();
	serverThread.join();

	// the signals go on for five seconds and do not extend the receive timeout
	assertEqual (std::string("timeout"), outcome);
	assertTrue (elapsed < Poco::Timespan(2, 0));
}


void SecureStreamSocketTest::testSendInterruptedNoTimeout()
{
	InterruptingSignal signal;
	DelayedReader server(Poco::Timespan(0, 0));
	HelperThread serverThread(server, [&server]() { server.readAfterDelay(); });

	SecureStreamSocket ss;
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setSendTimeout(Poco::Timespan());

	// the server reads only after five signals, and the signals go on until the send returns
	Interrupter interrupter(pthread_self(), [&server]() { server.readAfterDelay(); });
	HelperThread interrupterThread(interrupter, [&interrupter]() { interrupter.stop(); });

	// more than the socket buffers of both sides hold
	const std::string data(16*1024*1024, 'x');
	int n = -1;
	bool timedOut = false;
	try
	{
		n = ss.sendBytes(data.data(), static_cast<int>(data.size()));
	}
	catch (Poco::TimeoutException&)
	{
		timedOut = true;
	}
	catch (Poco::Exception&)
	{
		// the threads use objects of this function
	}

	interrupterThread.join();
	ss.close();
	serverThread.join();

	assertFalse (timedOut);
	assertEqual (static_cast<int>(data.size()), n);
}


void SecureStreamSocketTest::testHandshakeInterruptedNoTimeout()
{
	InterruptingSignal signal;
	HeldBackServer server;
	HelperThread serverThread(server, [&server]() { server.proceed(); });

	SecureStreamSocket ss;
	ss.setLazyHandshake(true);
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan());

	// the server answers the handshake only after five signals, and the signals go on until the handshake and the send return
	Interrupter interrupter(pthread_self(), [&server]() { server.proceed(); });
	HelperThread interrupterThread(interrupter, [&interrupter]() { interrupter.stop(); });

	int rc = -1;
	bool timedOut = false;
	try
	{
		rc = ss.completeHandshake();
		ss.sendBytes("ping", 4);
	}
	catch (Poco::TimeoutException&)
	{
		timedOut = true;
	}
	catch (Poco::Exception&)
	{
		// the threads use objects of this function
	}

	interrupterThread.join();
	ss.close();
	serverThread.join();

	assertFalse (timedOut);
	assertEqual (1, rc);
	assertEqual (std::string("ping"), server.received());
}
#endif


void SecureStreamSocketTest::setUp()
{
}


void SecureStreamSocketTest::tearDown()
{
}


CppUnit::Test* SecureStreamSocketTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("SecureStreamSocketTest");

	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendReceive);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testMove);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testMoveConversion);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSocketStreamDirectReadsOnly);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testReleaseStreamSocketImpl);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testAttachWithoutContext);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testPeek);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testBufVecAndBufferOverloadsRefused);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testReleaseSocketRefused);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testNB);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testLazyHandshake);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testAttachInSocketReactor);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testBindClient);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testBindClientIPv6);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendFile);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendFileLarge);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendFileRange);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendFileFromStartAfterRead);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendFileNonBlockingRefused);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testShutdownBidirectional);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testPeerHostNameTooLong);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testServerNameEncodesIDN);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testServerNameEncodesIDNNB);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testServerNameRejectsInvalidIDN);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testStaleErrorQueue);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testHandshakeTimeout);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testDefaultCipherListRefusesAnonymousServer);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testClientRejectsAnonymousServer);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testRelaxedServerAcceptsClientWithoutCertificate);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testLoopbackPeerHostName);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testTunneledLoopbackPeerIsVerified);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testResolvedLoopbackNameIsVerified);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testLocalhostNameOnOtherAddressIsVerified);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCompleteHandshakeVerifiesPeer);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCompleteHandshakeVerifiesPeerNB);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCompleteHandshakeAcceptsPeer);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testServerCompleteHandshakeVerifiesClientCertificate);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testServerHandshakeDripFeed);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testClientHandshakeDripFeed);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testHandshakeLeavesSocketBlocking);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCloseAfterSendTimeout);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCloseAfterSendAndReceiveTimeout);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCloseAfterReceiveTimeout);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCloseEndsBlockedReceive);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testShutdownEndsBlockedReceive);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testAbortEndsBlockedReceive);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testAbortEndsConnect);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testConnectDuringAbort);
#if !defined(_WIN32)
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCloseWaitsForReceive);
#endif
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testShutdownWaitsForShortReceive);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testShutdownWithoutPeerAnswer);
#if !defined(_WIN32)
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testShutdownWaitsForSendBuffer);
#endif
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testShutdownWaitsForPeer);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testShutdownAfterReceiveError);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testShutdownAfterSendError);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testShutdownOnResetConnection);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testShutdownAfterReceiveTimeout);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testReceiveAfterFatalErrorStaleError);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testReceiveAfterCloseNotifyStaleError);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendAfterShutdownStaleError);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testAbortConnectionIdle);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testAbortConnectionDuringReceive);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testAbortConnectionDuringSend);
#if defined(POCO_OS_FAMILY_UNIX)
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCloseAfterAbortConnection);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testReceiveInterruptedNoTimeout);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testReceiveInterruptedWithTimeout);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendInterruptedNoTimeout);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testHandshakeInterruptedNoTimeout);
#endif

	return pSuite;
}
