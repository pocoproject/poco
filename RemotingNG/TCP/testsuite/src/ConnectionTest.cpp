//
// ConnectionTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ConnectionTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/RemotingNG/TCP/Connection.h"
#include "Poco/RemotingNG/TCP/ConnectionManager.h"
#include "Poco/RemotingNG/TCP/Listener.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/TCPServerParams.h"
#include "Poco/ThreadPool.h"
#include "Poco/Stopwatch.h"
#include "Poco/Timespan.h"
#include "Poco/Event.h"
#include "Poco/Format.h"
#include "Poco/URI.h"
#include <atomic>
#include <chrono>
#include <functional>
#include <thread>


using Poco::RemotingNG::TCP::Connection;
using Poco::RemotingNG::TCP::ConnectionManager;
using Poco::RemotingNG::TCP::Listener;
using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::StreamSocket;
using Poco::Timespan;


namespace
{
	class Peer
		/// Something that listens on a port of the loopback address and,
		/// on a thread of its own, does with the first connection it
		/// accepts what it was told to. Not a RemotingNG endpoint.
	{
	public:
		using Behavior = std::function<void(StreamSocket&)>;

		explicit Peer(Behavior behavior):
			_socket(SocketAddress("127.0.0.1", 0)),
			_thread([this, behavior]()
			{
				try
				{
					while (!_stopped)
					{
						if (_socket.poll(Timespan(0, 100000), Poco::Net::Socket::SELECT_READ))
						{
							StreamSocket connection = _socket.acceptConnection();
							behavior(connection);
							break;
						}
					}
				}
				catch (Poco::Exception&)
				{
				}
			})
		{
		}

		~Peer()
		{
			_stopped = true;
			_thread.join();
		}

		[[nodiscard]] SocketAddress address() const
		{
			return _socket.address();
		}

		[[nodiscard]] Poco::URI uri() const
		{
			return Poco::URI(Poco::format("remoting.tcp://127.0.0.1:%hu", _socket.address().port()));
		}

	private:
		ServerSocket _socket;
		std::atomic<bool> _stopped{false};
		std::thread _thread;
	};


	class WatchedConnection: public Connection
		/// A client connection that tells when it has been destroyed.
	{
	public:
		WatchedConnection(const StreamSocket& socket, std::atomic<bool>& destroyed):
			Connection(socket, Connection::MODE_CLIENT),
			_destroyed(destroyed)
		{
		}

		~WatchedConnection() override
		{
			_destroyed = true;
		}

	private:
		std::atomic<bool>& _destroyed;
	};


	class Endpoint
		/// A Listener on a port of the loopback address, with a
		/// ConnectionManager and a thread pool of its own, stopped and
		/// its threads joined when it goes out of scope.
	{
	public:
		Endpoint():
			_pool("endpoint", 1, 8),
			_manager(_pool),
			_socket(SocketAddress("127.0.0.1", 0)),
			_pListener(new Listener(_socket.address().toString(), _socket, new Poco::Net::TCPServerParams, _manager))
		{
			_pListener->start();
		}

		~Endpoint()
		{
			_pListener->stop();
			_manager.shutdown();
			_pool.joinAll();
		}

		[[nodiscard]] Poco::URI uri() const
		{
			return Poco::URI(Poco::format("remoting.tcp://%s", _socket.address().toString()));
		}

		Poco::ThreadPool& pool()
		{
			return _pool;
		}

	private:
		Poco::ThreadPool _pool;
		ConnectionManager _manager;
		ServerSocket _socket;
		Listener::Ptr _pListener;
	};


	class Client
		/// A ConnectionManager with a thread pool of its own, shut down
		/// and its threads joined when it goes out of scope.
	{
	public:
		Client():
			_pool("client", 1, 8),
			_manager(_pool)
		{
		}

		~Client()
		{
			_manager.shutdown();
			_pool.joinAll();
		}

		ConnectionManager& manager()
		{
			return _manager;
		}

	private:
		Poco::ThreadPool _pool;
		ConnectionManager _manager;
	};
}


ConnectionTest::ConnectionTest(const std::string& name): CppUnit::TestCase(name)
{
}


ConnectionTest::~ConnectionTest() = default;


void ConnectionTest::testHandshakeFailure()
{
	// A peer that takes the handshake and closes the connection instead of
	// answering it: the caller learns so at once, and what it learns is
	// what happened, not that it waited in vain.
	Peer peer([](StreamSocket& connection)
	{
		char buffer[256];
		connection.receiveBytes(buffer, sizeof(buffer));
		connection.close();
	});
	Client client;
	client.manager().setHandshakeTimeout(Timespan(600, 0));

	try
	{
		Connection::Ptr pConnection = client.manager().getConnection(peer.uri());
		fail("a closed connection must not be handed out");
	}
	catch (Poco::TimeoutException&)
	{
		fail("the handshake has failed, not timed out");
	}
	catch (Poco::Exception&)
	{
	}
}


void ConnectionTest::testHandshakeTimeout()
{
	// A peer that keeps the connection and says nothing: the caller gets
	// the timeout when the handshake timeout it has set is over.
	Poco::Event done;
	Peer peer([&done](StreamSocket&)
	{
		done.tryWait(60000);
	});
	Client client;
	client.manager().setHandshakeTimeout(Timespan(0, 250000));

	Poco::Stopwatch stopwatch;
	stopwatch.start();
	try
	{
		Connection::Ptr pConnection = client.manager().getConnection(peer.uri());
		done.set();
		fail("a connection without a handshake must not be handed out");
	}
	catch (Poco::TimeoutException&)
	{
		done.set();
	}
	catch (...)
	{
		done.set();
		throw;
	}
	assertTrue (stopwatch.elapsedSeconds() < 8);
}


void ConnectionTest::testHandshakeTimeoutZero()
{
	// No time at all for the handshake: the caller has given the connection
	// up before the connection's thread is through with it, and the
	// connection is there for its thread all the same.
	Poco::Event done;
	Peer peer([&done](StreamSocket&)
	{
		done.tryWait(60000);
	});
	Client client;
	client.manager().setHandshakeTimeout(Timespan(0));

	try
	{
		Connection::Ptr pConnection = client.manager().getConnection(peer.uri());
		done.set();
		fail("a connection without a handshake must not be handed out");
	}
	catch (Poco::TimeoutException&)
	{
		done.set();
	}
	catch (...)
	{
		done.set();
		throw;
	}
}


void ConnectionTest::testStart()
{
	// A connection that has been started is its thread's as well: given up
	// by whoever started it, it is there until that thread has ended.
	Poco::Event proceed;
	Peer peer([&proceed](StreamSocket&)
	{
		proceed.tryWait(60000);
	});
	std::atomic<bool> destroyed{false};
	Poco::ThreadPool pool("connection", 1, 2);

	bool kept = false;
	try
	{
		{
			Connection::Ptr pConnection = new WatchedConnection(StreamSocket(peer.address()), destroyed);
			pConnection->setHandshakeTimeout(Timespan(600, 0));
			pConnection->start(pool);
		}
		// The thread waits for the peer, and the peer for the word to go on.
		kept = !destroyed;
		proceed.set();
		pool.joinAll();
	}
	catch (...)
	{
		proceed.set();
		pool.joinAll();
		throw;
	}
	assertTrue (kept);
	assertTrue (destroyed);
}


void ConnectionTest::testListenerThreadPool()
{
	// The connections a Listener accepts run on the thread pool of the
	// ConnectionManager the Listener was given.
	Endpoint endpoint;
	Client client;
	assertEqual (0, endpoint.pool().used());

	Connection::Ptr pConnection = client.manager().getConnection(endpoint.uri());
	assertTrue (pConnection->state() == Connection::STATE_ESTABLISHED);
	assertTrue (endpoint.pool().used() > 0);
}


void ConnectionTest::testListenerReleasesResetConnection()
{
	// Connections that their peers reset before the Listener takes them fail
	// on the server's thread: nothing made for them is kept, and so nothing
	// keeps a reference to the Listener either.
	constexpr int RESET_CLIENTS = 4;
	constexpr auto RELEASE_TIMEOUT = std::chrono::seconds(10);
	constexpr auto RETRY_INTERVAL = std::chrono::milliseconds(20);

	Poco::ThreadPool pool("endpoint", 1, 8);
	ConnectionManager manager(pool);
	ServerSocket socket(SocketAddress("127.0.0.1", 0));
	for (int i = 0; i < RESET_CLIENTS; ++i)
	{
		StreamSocket resetClient(socket.address());
		resetClient.setLinger(true, 0);
		resetClient.close();
	}
	// One thread serves the connections in the order they came: once a later
	// connection is established, the reset ones are through.
	Poco::Net::TCPServerParams::Ptr pParams = new Poco::Net::TCPServerParams;
	pParams->setMaxThreads(1);
	Listener::Ptr pListener = new Listener(socket.address().toString(), socket, pParams, manager);
	const int references = pListener->referenceCount();
	pListener->start();

	bool established = false;
	bool released = false;
	try
	{
		{
			Client client;
			Connection::Ptr pConnection = client.manager().getConnection(Poco::URI(Poco::format("remoting.tcp://%s", socket.address().toString())));
			established = pConnection->state() == Connection::STATE_ESTABLISHED;
		}
		const auto deadline = std::chrono::steady_clock::now() + RELEASE_TIMEOUT;
		while (!released && std::chrono::steady_clock::now() < deadline)
		{
			released = pListener->referenceCount() == references;
			if (!released) std::this_thread::sleep_for(RETRY_INTERVAL);
		}
	}
	catch (...)
	{
		pListener->stop();
		manager.shutdown();
		pool.joinAll();
		throw;
	}
	pListener->stop();
	manager.shutdown();
	pool.joinAll();

	assertTrue (established);
	assertTrue (released);
}


void ConnectionTest::setUp()
{
}


void ConnectionTest::tearDown()
{
}


CppUnit::Test* ConnectionTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ConnectionTest");

	CppUnit_addTest(pSuite, ConnectionTest, testHandshakeFailure);
	CppUnit_addTest(pSuite, ConnectionTest, testHandshakeTimeout);
	CppUnit_addTest(pSuite, ConnectionTest, testHandshakeTimeoutZero);
	CppUnit_addTest(pSuite, ConnectionTest, testStart);
	CppUnit_addTest(pSuite, ConnectionTest, testListenerThreadPool);
	CppUnit_addTest(pSuite, ConnectionTest, testListenerReleasesResetConnection);

	return pSuite;
}
