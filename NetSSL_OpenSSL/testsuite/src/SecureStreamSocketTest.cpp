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
#include "Poco/Net/SecureServerSocket.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/RejectCertificateHandler.h"
#include "Poco/Net/AcceptCertificateHandler.h"
#include "Poco/Net/Session.h"
#include "Poco/Net/SSLManager.h"
#include "Poco/Net/SSLException.h"
#include "Poco/Net/NetworkInterface.h"
#include "Poco/Util/Application.h"
#include "Poco/Util/AbstractConfiguration.h"
#include "Poco/Buffer.h"
#include "Poco/Exception.h"
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include "Poco/Event.h"
#include "Poco/Timestamp.h"
#include "Poco/Timespan.h"
#include "Poco/File.h"
#include "Poco/TemporaryFile.h"
#include "Poco/FileStream.h"
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <cerrno>
#include <functional>
#include <iostream>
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
using Poco::Net::SecureServerSocket;
using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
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
		EchoConnection(const StreamSocket& s): TCPServerConnection(s)
		{
		}

		void run()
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

	class CopyToStringConnection: public TCPServerConnection
	{
	public:
		CopyToStringConnection(const StreamSocket& s): 
			TCPServerConnection(s)
		{
		}

		void run()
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
				if (!_socket.poll(Poco::Timespan(10, 0), Socket::SELECT_READ))
					return;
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
		HelperThread& operator = (const HelperThread&) = delete;

		void join()
			/// Releases the helper with the release function and joins the
			/// thread. Does nothing after the first call.
		{
			if (_joined) return;
			_joined = true;
			if (_release) _release();
			_thread.join();
		}

	private:
		Thread _thread;
		std::function<void()> _release;
		bool _joined = false;
	};

	Context::Ptr anonymousContext(Context::Usage usage, Context::VerificationMode mode)
		/// Creates a Context without a certificate that allows only a
		/// cipher suite without authentication.
	{
		Context::Params params;
		params.verificationMode = mode;
		params.cipherList = "AECDH-AES256-SHA";
		Context::Ptr pContext = new Context(usage, params);
		// the cipher suites of TLS 1.3 all need a certificate
		pContext->disableProtocols(Context::PROTO_TLSV1_3);
		return pContext;
	}

	Context::Ptr strictContext(Context::Usage usage)
		/// Creates a Context with strict verification that trusts the
		/// certificate of the test suite, which is self-signed.
	{
		Context::Params params;
		params.privateKeyFile = Application::instance().config().getString("openSSL.server.privateKeyFile");
		params.certificateFile = params.privateKeyFile;
		params.caLocation = params.privateKeyFile;
		params.verificationMode = Context::VERIFY_STRICT;
		return new Context(usage, params);
	}

	int runWithClient(SecureStreamSocket& client, SecureStreamSocket& server, const std::function<int()>& serverCall)
		/// Repeats a call on the non-blocking server socket until its result
		/// is not negative, for up to ten seconds. The non-blocking client
		/// completes its handshake on the same thread; an exception of the
		/// client is an error of the test.
	{
		const Poco::Timespan timeout(10, 0);
		const Poco::Timestamp start;
		int clientRc = SecureStreamSocket::ERR_SSL_WANT_WRITE;
		int serverRc = SecureStreamSocket::ERR_SSL_WANT_READ;
		while (serverRc < 0 && !start.isElapsed(timeout.totalMicroseconds()))
		{
			if (clientRc < 0) clientRc = client.completeHandshake();
			server.poll(Poco::Timespan(0, 100000), Socket::SELECT_READ);
			serverRc = serverCall();
		}
		return serverRc;
	}

	StreamSocket answerWithoutTLS(ServerSocket& server)
		/// Takes the pending connection and answers the TLS handshake
		/// with data that is not TLS, which ends the handshake of the
		/// client with an error. The connection stays open as long as
		/// the returned socket exists.
	{
		if (!server.poll(Poco::Timespan(10, 0), Socket::SELECT_READ))
			throw Poco::TimeoutException("no connection to take");
		StreamSocket socket = server.acceptConnection();
		const std::string data("this is not a TLS record");
		socket.sendBytes(data.data(), static_cast<int>(data.size()));
		return socket;
	}

	void setLastSocketError(int code)
		/// Sets the last socket error of the calling thread, as an earlier
		/// unrelated failed call does.
	{
#if defined(_WIN32)
		::WSASetLastError(code);
#else
		errno = code;
#endif
	}

#if defined(POCO_OS_FAMILY_UNIX)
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
			for (int i = 0; i < 100 && !_stop.tryWait(50); ++i)
			{
				::pthread_kill(_target, SIGUSR1);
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
			struct sigaction action = {};
			action.sa_handler = ignoreSignal;
			sigemptyset(&action.sa_mask); // a macro on macOS
			::sigaction(SIGUSR1, &action, &_previous);
		}

		~InterruptingSignal()
		{
			::sigaction(SIGUSR1, &_previous, nullptr);
		}

		InterruptingSignal(const InterruptingSignal&) = delete;
		InterruptingSignal& operator = (const InterruptingSignal&) = delete;

	private:
		struct sigaction _previous = {};
	};
#endif
}


SecureStreamSocketTest::SecureStreamSocketTest(const std::string& name): CppUnit::TestCase(name)
{
}


SecureStreamSocketTest::~SecureStreamSocketTest()
{
}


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
	Poco::Net::SocketBufVec vec{Poco::Net::Socket::makeBuffer(data, sizeof(data) - 1)};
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

	// Close immediately after sending — with bidirectional shutdown,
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

	SecureServerSocket svs(0, 64, anonymousContext(Context::TLS_SERVER_USE, Context::VERIFY_NONE));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	// the server does complete a handshake over that cipher suite: it is the client that refuses below
	SecureStreamSocket anonymous(anonymousContext(Context::TLS_CLIENT_USE, Context::VERIFY_NONE));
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

	SecureServerSocket svs(0, 64, anonymousContext(Context::TLS_SERVER_USE, Context::VERIFY_NONE));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();
	const SocketAddress address("127.0.0.1", svs.address().port());
	const Poco::Timespan timeout(10, 0);

	// the client allows the cipher suite, so that the handshake itself succeeds
	{
		SecureStreamSocket ss(anonymousContext(Context::TLS_CLIENT_USE, Context::VERIFY_NONE));
		ss.connect(address, timeout);
		assertFalse (ss.havePeerCertificate());
	}

	try
	{
		SecureStreamSocket ss(anonymousContext(Context::TLS_CLIENT_USE, Context::VERIFY_STRICT));
		ss.connect(address, timeout);
		fail("strict verification, server without a certificate - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}

	try
	{
		// not a loopback name: relaxed verification makes no exception for it
		SecureStreamSocket ss(anonymousContext(Context::TLS_CLIENT_USE, Context::VERIFY_RELAXED));
		ss.setPeerHostName("192.0.2.1");
		ss.connect(address, timeout);
		fail("relaxed verification, server without a certificate - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}

	try
	{
		Context::Ptr pContext = anonymousContext(Context::TLS_CLIENT_USE, Context::VERIFY_RELAXED);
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


void SecureStreamSocketTest::testLocalhostNameOnOtherAddress()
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

	// the certificate of the test server is not one for this name: connect() does not check it
	SecureStreamSocket ss;
	ss.setPeerHostName("localhost");
	ss.connect(SocketAddress(host, svs.address().port()), Poco::Timespan(10, 0));
	assertTrue (ss.havePeerCertificate());
	ss.close();
#else
	std::cout << "no network interface detection on this platform; test skipped" << std::endl;
#endif
}


void SecureStreamSocketTest::testPeerHostNameWithoutExtendedVerification()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	Context::Ptr pContext = strictContext(Context::TLS_CLIENT_USE);
	pContext->enableExtendedCertificateVerification(false);

	// the certificate of the test server is not one for this name: connect() does not check it
	SecureStreamSocket ss(pContext);
	ss.setPeerHostName("192.0.2.1");
	ss.connect(svs.address(), Poco::Timespan(10, 0));
	assertTrue (ss.havePeerCertificate());
	ss.close();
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
#if POCO_OPENSSL_VERSION_PREREQ(4, 0, 0)
	std::cout << "the test certificate has only a common name, which OpenSSL 4 ignores; test skipped" << std::endl;
#else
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
#endif
}


void SecureStreamSocketTest::testCompleteHandshakeWithoutPeerHostName()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	// the certificate of the test server is not one for its IP address
	SecureStreamSocket ss(strictContext(Context::TLS_CLIENT_USE));
	ss.setLazyHandshake(true);
	ss.connect(svs.address(), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	assertEqual (1, ss.completeHandshake());

	// the program checks whose certificate it is
#if POCO_OPENSSL_VERSION_PREREQ(4, 0, 0)
	std::cout << "the test certificate has only a common name, which OpenSSL 4 ignores; check of the matching name skipped" << std::endl;
#else
	ss.verifyPeerCertificate("www.appinf.com");
#endif
	try
	{
		ss.verifyPeerCertificate("192.0.2.1");
		fail("certificate for another host - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}
	ss.close();
}


void SecureStreamSocketTest::testRejectedPeerStaysRejected()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	// without a peer host name, the certificate is checked against the IP address
	SecureStreamSocket ss(strictContext(Context::TLS_CLIENT_USE));
	ss.setLazyHandshake(true);
	ss.connect(svs.address(), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));

	char buffer[256];
	const std::vector<std::pair<std::string, std::function<void()>>> calls =
	{
		{"sendBytes()", [&ss]() { ss.sendBytes("hello", 5); }},
		{"completeHandshake() after it", [&ss]() { ss.completeHandshake(); }},
		{"second sendBytes()", [&ss]() { ss.sendBytes("hello", 5); }},
		{"receiveBytes()", [&ss, &buffer]() { ss.receiveBytes(buffer, sizeof(buffer)); }}
	};
	for (const auto& [name, call]: calls)
	{
		try
		{
			call();
			fail("certificate for another host, " + name + " - must throw");
		}
		catch (Poco::Net::CertificateValidationException&)
		{
		}
	}
}


void SecureStreamSocketTest::testCompleteHandshakeRejectsAnonymousServer()
{
	ErrorQueueCleaner cleaner;

	SecureServerSocket svs(SocketAddress("127.0.0.1", 0), 64, anonymousContext(Context::TLS_SERVER_USE, Context::VERIFY_NONE));
	TCPServer srv(new TCPServerConnectionFactoryImpl<EchoConnection>(), svs);
	srv.start();

	SecureStreamSocket ss(anonymousContext(Context::TLS_CLIENT_USE, Context::VERIFY_RELAXED));
	ss.setLazyHandshake(true);
	ss.connect(svs.address(), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(10, 0));
	try
	{
		ss.completeHandshake();
		fail("no peer host name, server without a certificate - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}

	SecureStreamSocket accepting(anonymousContext(Context::TLS_CLIENT_USE, Context::VERIFY_NONE));
	accepting.setLazyHandshake(true);
	accepting.connect(svs.address(), Poco::Timespan(10, 0));
	accepting.setReceiveTimeout(Poco::Timespan(10, 0));
	assertEqual (1, accepting.completeHandshake());
}


void SecureStreamSocketTest::testServerCompleteHandshakeAcceptsClientCertificate()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0), 64, strictContext(Context::TLS_SERVER_USE));

	// the certificate of the test client is not one for its IP address
	SecureStreamSocket client;
	client.connectNB(svs.address());
	assertTrue (svs.poll(Poco::Timespan(10, 0), Socket::SELECT_READ));
	SecureStreamSocket server(svs.acceptConnection());
	server.setBlocking(false);

	assertEqual (1, runWithClient(client, server, [&server]() { return server.completeHandshake(); }));
	assertTrue (server.havePeerCertificate());
}


void SecureStreamSocketTest::testServerReceiveVerifiesClientCertificate()
{
	SecureServerSocket svs(SocketAddress("127.0.0.1", 0), 64, strictContext(Context::TLS_SERVER_USE));

	// the certificate of the test client is not one for its IP address
	SecureStreamSocket client;
	client.connectNB(svs.address());
	assertTrue (svs.poll(Poco::Timespan(10, 0), Socket::SELECT_READ));
	SecureStreamSocket server(svs.acceptConnection());
	server.setBlocking(false);

	char buffer[256];
	const auto receive = [&server, &buffer]() { return server.receiveBytes(buffer, sizeof(buffer)); };
	try
	{
		runWithClient(client, server, receive);
		fail("client certificate for another host - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}

	// the failed check does not leave a connection that can be used
	client.sendBytes("hello", 5);
	try
	{
		runWithClient(client, server, receive);
		fail("client certificate for another host, second call - must throw");
	}
	catch (Poco::Net::CertificateValidationException&)
	{
	}
}


void SecureStreamSocketTest::testNoVerificationWithoutPeerAddress()
{
	Context::Params params;
	params.verificationMode = Context::VERIFY_NONE;
	Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, params);

	// a socket that is not connected has no peer address, like one whose peer has reset the connection
	SecureStreamSocket ss(pContext);
	ss.verifyPeerCertificate();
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
	const Poco::Timestamp start;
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
	setLastSocketError(POCO_EINTR);
	std::string outcome("sent");
	const Poco::Timestamp start;
	try
	{
		ss.sendBytes("x", 1);
	}
	catch (Poco::TimeoutException&)
	{
		outcome = "timeout";
	}
	catch (Poco::Exception&)
	{
		outcome = "refused";
	}
	const Poco::Timespan elapsed = start.elapsed();

	assertEqual (std::string("refused"), outcome);
	assertTrue (elapsed < Poco::Timespan(1, 0));
}


void SecureStreamSocketTest::testHandshakeAfterErrorStaleError()
{
	ErrorQueueCleaner cleaner;

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	SecureStreamSocket ss;
	ss.setLazyHandshake(true);
	ss.connect(server.address(), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan(1, 0));
	const StreamSocket peer = answerWithoutTLS(server);
	try
	{
		ss.completeHandshake();
		fail("the peer does not use TLS - must throw");
	}
	catch (Poco::Net::SSLException&)
	{
	}

	// the handshake has failed: OpenSSL returns without a call that would set the error code
	setLastSocketError(POCO_EINTR);
	const Poco::Timestamp start;
	try
	{
		ss.completeHandshake();
		fail("handshake after an error - must throw");
	}
	catch (Poco::Net::SSLException&)
	{
	}
	assertTrue (start.elapsed() < Poco::Timespan(0, 500000).totalMicroseconds());
}


void SecureStreamSocketTest::testSendAfterHandshakeErrorNB()
{
	ErrorQueueCleaner cleaner;

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	SecureStreamSocket ss;
	ss.connectNB(server.address());
	const StreamSocket peer = answerWithoutTLS(server);

	const Poco::Timespan timeout(10, 0);
	assertTrue (ss.poll(timeout, Socket::SELECT_WRITE));
	try
	{
		int rc = ss.sendBytes("hello", 5);
		const Poco::Timestamp start;
		while (rc < 0 && !start.isElapsed(timeout.totalMicroseconds()))
		{
			ss.poll(Poco::Timespan(0, 100000), Socket::SELECT_READ);
			rc = ss.sendBytes("hello", 5);
		}
		fail("the peer does not use TLS - must throw");
	}
	catch (Poco::Net::SSLException&)
	{
	}

	// a negative result would tell the caller to try again, without end
	const int staleErrors[] = {0, POCO_EINTR};
	for (const int staleError: staleErrors)
	{
		setLastSocketError(staleError);
		try
		{
			ss.sendBytes("hello", 5);
			fail("send after a failed handshake - must throw");
		}
		catch (Poco::Net::SSLException&)
		{
		}
	}
}


#if defined(POCO_OS_FAMILY_UNIX)
void SecureStreamSocketTest::testHandshakeInterruptedNoTimeout()
{
	InterruptingSignal signal;
	HeldBackServer server;
	HelperThread serverThread(server, [&server]() { server.proceed(); });

	SecureStreamSocket ss;
	ss.setLazyHandshake(true);
	ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(10, 0));
	ss.setReceiveTimeout(Poco::Timespan());

	// the server answers only after five signals, and the signals go on until the send returns
	Interrupter interrupter(::pthread_self(), [&server]() { server.proceed(); });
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


void SecureStreamSocketTest::testConnectInterruptedNoTimeout()
{
	InterruptingSignal signal;
	HeldBackServer server;
	HelperThread serverThread(server, [&server]() { server.proceed(); });

	// the server answers only after five signals, and the signals go on until connect() returns
	Interrupter interrupter(::pthread_self(), [&server]() { server.proceed(); });
	HelperThread interrupterThread(interrupter, [&interrupter]() { interrupter.stop(); });

	SecureStreamSocket ss;
	std::string outcome("connected");
	bool handshakeCompleted = false;
	try
	{
		ss.connect(SocketAddress("127.0.0.1", server.port()));
		handshakeCompleted = ss.havePeerCertificate();
	}
	catch (Poco::Exception& exc)
	{
		outcome = exc.displayText();
	}

	interrupterThread.join();
	ss.close();
	serverThread.join();

	assertEqual (std::string("connected"), outcome);
	assertTrue (handshakeCompleted);
}


void SecureStreamSocketTest::testConnectInterruptedWithTimeout()
{
	InterruptingSignal signal;
	HeldBackServer server;
	HelperThread serverThread(server, [&server]() { server.proceed(); });

	Interrupter interrupter(::pthread_self(), []() {});
	HelperThread interrupterThread(interrupter, [&interrupter]() { interrupter.stop(); });

	SecureStreamSocket ss;
	std::string outcome("connected");
	const Poco::Timestamp start;
	try
	{
		ss.connect(SocketAddress("127.0.0.1", server.port()), Poco::Timespan(0, 300000));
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

	// the signals go on for five seconds and do not extend the time allowed for connecting
	assertEqual (std::string("timeout"), outcome);
	assertTrue (elapsed < Poco::Timespan(2, 0));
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
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testPeek);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testBufVecAndBufferOverloadsRefused);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testNB);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendFile);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendFileLarge);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendFileRange);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testShutdownBidirectional);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testStaleErrorQueue);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testHandshakeTimeout);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testDefaultCipherListRefusesAnonymousServer);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testClientRejectsAnonymousServer);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testRelaxedServerAcceptsClientWithoutCertificate);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testLoopbackPeerHostName);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testResolvedLoopbackNameIsVerified);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testLocalhostNameOnOtherAddress);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testPeerHostNameWithoutExtendedVerification);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCompleteHandshakeVerifiesPeer);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCompleteHandshakeVerifiesPeerNB);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCompleteHandshakeAcceptsPeer);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCompleteHandshakeWithoutPeerHostName);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testRejectedPeerStaysRejected);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testCompleteHandshakeRejectsAnonymousServer);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testServerCompleteHandshakeAcceptsClientCertificate);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testServerReceiveVerifiesClientCertificate);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testNoVerificationWithoutPeerAddress);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testReceiveAfterCloseNotifyStaleError);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendAfterShutdownStaleError);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testHandshakeAfterErrorStaleError);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testSendAfterHandshakeErrorNB);
#if defined(POCO_OS_FAMILY_UNIX)
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testHandshakeInterruptedNoTimeout);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testConnectInterruptedNoTimeout);
	CppUnit_addTest(pSuite, SecureStreamSocketTest, testConnectInterruptedWithTimeout);
#endif

	return pSuite;
}
