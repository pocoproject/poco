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
#include "Poco/RemotingNG/TCP/ClientAuthenticator.h"
#include "Poco/RemotingNG/TCP/Connection.h"
#include "Poco/RemotingNG/TCP/ConnectionManager.h"
#include "Poco/RemotingNG/TCP/Frame.h"
#include "Poco/RemotingNG/TCP/FrameHandler.h"
#include "Poco/RemotingNG/TCP/Listener.h"
#include "Poco/RemotingNG/TCP/PlainClientAuthenticator.h"
#include "Poco/RemotingNG/TCP/SCRAMClientAuthenticator.h"
#include "Poco/RemotingNG/TCP/Timer.h"
#include "Poco/RemotingNG/TCP/Transport.h"
#include "Poco/RemotingNG/Authenticator.h"
#include "Poco/RemotingNG/Credentials.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/TCPServerParams.h"
#include "Poco/AutoPtr.h"
#include "Poco/BinaryWriter.h"
#include "Poco/MemoryStream.h"
#include "Poco/ThreadPool.h"
#include "Poco/Stopwatch.h"
#include "Poco/Timespan.h"
#include "Poco/Event.h"
#include "Poco/Format.h"
#include "Poco/URI.h"
#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>
#include <utility>
#include <vector>


using Poco::RemotingNG::AuthenticateResult;
using Poco::RemotingNG::AuthenticationFailedException;
using Poco::RemotingNG::Authenticator;
using Poco::RemotingNG::Credentials;
using Poco::RemotingNG::TCP::ClientAuthenticator;
using Poco::RemotingNG::TCP::Connection;
using Poco::RemotingNG::TCP::ConnectionManager;
using Poco::RemotingNG::TCP::Frame;
using Poco::RemotingNG::TCP::FrameHandler;
using Poco::RemotingNG::TCP::Listener;
using Poco::RemotingNG::TCP::PlainClientAuthenticator;
using Poco::RemotingNG::TCP::SCRAMClientAuthenticator;
using Poco::RemotingNG::TCP::Timer;
using Poco::RemotingNG::TCP::Transport;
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
		explicit Endpoint(Authenticator::Ptr pAuthenticator = nullptr):
			_pool("endpoint", 1, 8),
			_manager(_pool),
			_socket(SocketAddress("127.0.0.1", 0)),
			_pListener(new Listener(_socket.address().toString(), _socket, new Poco::Net::TCPServerParams, _manager))
		{
			_pListener->setAuthenticator(pAuthenticator);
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


	class AuthenticationHandler: public FrameHandler
		/// Passes the authentication frames of a connection to a function
		/// and leaves all other frames to the other handlers.
	{
	public:
		using Function = std::function<void(Connection&, const Frame&)>;

		explicit AuthenticationHandler(Function function):
			_function(std::move(function))
		{
		}

		bool handleFrame(Connection::Ptr pConnection, Frame::Ptr pFrame) override
		{
			if (pFrame->type() != Frame::FRAME_TYPE_AUTH && pFrame->type() != Frame::FRAME_TYPE_AUTC && pFrame->type() != Frame::FRAME_TYPE_AUTR) return false;

			_function(*pConnection, *pFrame);
			pConnection->returnFrame(pFrame);
			return true;
		}

	private:
		Function _function;
	};


	class CountingAuthenticator: public Authenticator
		/// Accepts all credentials and counts its calls.
	{
	public:
		AuthenticateResult authenticate(const Credentials&, Poco::UInt32) override
		{
			++_calls;
			return AuthenticateResult(AuthenticateResult::AUTH_DONE);
		}

		[[nodiscard]] int calls() const
		{
			return _calls;
		}

	private:
		std::atomic<int> _calls{0};
	};


	class AuthenticatingClient
		/// A Transport that authenticates its connection to a server, which
		/// passes the authentication frames to the given function.
	{
	public:
		AuthenticatingClient(ClientAuthenticator::Ptr pAuthenticator, const AuthenticationHandler::Function& server):
			_peer([server](StreamSocket& socket)
			{
				Poco::ThreadPool pool("peer", 1, 2);
				Connection::Ptr pConnection = new Connection(socket, Connection::MODE_SERVER);
				pConnection->pushFrameHandler(new AuthenticationHandler(server));
				pConnection->start(pool);
				pool.joinAll();
			}),
			_pTransport(new Transport(_client.manager()))
		{
			Credentials credentials;
			credentials.setAttribute(Credentials::ATTR_USERNAME, "user");
			credentials.setAttribute(Credentials::ATTR_PASSWORD, "password");
			_pTransport->setCredentials(credentials);
			_pTransport->setTimeout(Timespan(10, 0));
			_pTransport->setAuthenticator(pAuthenticator);
		}

		[[nodiscard]] bool authenticate()
			/// Returns true if the authentication has succeeded, and false
			/// if it has ended with an AuthenticationFailedException.
		{
			try
			{
				_pTransport->authenticateConnection(_client.manager().getConnection(_peer.uri()));
				return true;
			}
			catch (AuthenticationFailedException&)
			{
				return false;
			}
		}

	private:
		// The Client is destroyed before the Peer: closing the connection ends the server.
		Peer _peer;
		Client _client;
		Poco::AutoPtr<Transport> _pTransport;
	};


	constexpr Poco::UInt32 CONVERSATION_ID = 7;


	using Attributes = std::vector<std::pair<std::string, std::string>>;


	void writeAttributes(Poco::BinaryWriter& writer, const Attributes& attributes)
	{
		writer << static_cast<Poco::UInt8>(attributes.size());
		for (const auto& [key, value]: attributes)
		{
			writer << key << value;
		}
	}


	[[nodiscard]] Frame::Ptr authenticationFrame(Poco::UInt32 type, Poco::UInt32 channel, const std::function<void(Poco::BinaryWriter&)>& writePayload)
	{
		Frame::Ptr pFrame = new Frame(type, channel, Frame::FRAME_FLAG_EOM, Frame::FRAME_MAX_SIZE);
		Poco::MemoryOutputStream ostr(pFrame->payloadBegin(), pFrame->maxPayloadSize());
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::NETWORK_BYTE_ORDER);
		writePayload(writer);
		pFrame->setPayloadSize(static_cast<Poco::UInt16>(ostr.charsWritten()));
		return pFrame;
	}


	[[nodiscard]] Frame::Ptr authenticationResponse(Poco::UInt32 channel, AuthenticateResult::State state, const Attributes& attributes = {})
	{
		constexpr Poco::UInt64 TOKEN = 42;

		return authenticationFrame(Frame::FRAME_TYPE_AUTR, channel, [&](Poco::BinaryWriter& writer)
		{
			writer << static_cast<Poco::UInt8>(state) << CONVERSATION_ID;
			writeAttributes(writer, attributes);
			if (state == AuthenticateResult::AUTH_DONE) writer << TOKEN;
		});
	}


	[[nodiscard]] Frame::Ptr challenge(Poco::UInt32 channel)
		/// Returns the first response of a server to a SCRAMClientAuthenticator.
	{
		return authenticationResponse(channel, AuthenticateResult::AUTH_CONTINUE, {
			{Credentials::ATTR_NONCE, "nonce"},
			{Credentials::ATTR_SALT, "salt"},
			{Credentials::ATTR_ITERATIONS, "4096"}});
	}


	class DerivedTimer: public Timer
		/// Its constructor and destructor run while the timer thread is running.
	{
	public:
		DerivedTimer() = default;
		~DerivedTimer() override;
	};


	DerivedTimer::~DerivedTimer() = default;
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


void ConnectionTest::testAuthenticationEndsEarly()
{
	const auto done = [](Connection& connection, const Frame& frame)
	{
		connection.sendFrame(authenticationResponse(frame.channel(), AuthenticateResult::AUTH_DONE));
	};
	AuthenticatingClient scramClient(new SCRAMClientAuthenticator, done);
	assertFalse (scramClient.authenticate());
	// PLAIN has a single step, and the client has nothing to verify.
	AuthenticatingClient plainClient(new PlainClientAuthenticator, done);
	assertTrue (plainClient.authenticate());

	AuthenticatingClient challengedClient(new SCRAMClientAuthenticator, [&done](Connection& connection, const Frame& frame)
	{
		if (frame.type() == Frame::FRAME_TYPE_AUTH)
		{
			connection.sendFrame(challenge(frame.channel()));
		}
		else
		{
			done(connection, frame);
		}
	});
	assertFalse (challengedClient.authenticate());
}


void ConnectionTest::testAuthenticationWrongSignature()
{
	// Whether the second response comes in before the client has looked at
	// the first one is a matter of timing.
	constexpr int ROUNDS = 5;

	const auto wrongSignature = [](Connection& connection, const Frame& frame)
	{
		if (frame.type() == Frame::FRAME_TYPE_AUTH)
		{
			connection.sendFrame(challenge(frame.channel()));
		}
		else
		{
			connection.sendFrame(authenticationResponse(frame.channel(), AuthenticateResult::AUTH_CONTINUE, {{Credentials::ATTR_SIGNATURE, "wrong"}}));
			connection.sendFrame(authenticationResponse(frame.channel(), AuthenticateResult::AUTH_DONE));
		}
	};
	for (int i = 0; i < ROUNDS; ++i)
	{
		// A connection of its own, so that no response is left over from the previous round.
		AuthenticatingClient client(new SCRAMClientAuthenticator, wrongSignature);
		loop_1_assert (i, !client.authenticate());
	}
}


void ConnectionTest::testTruncatedAuthenticationResponse()
{
	std::atomic<Poco::UInt16> size{0};
	const auto sendTruncated = [&size](Connection& connection, Frame::Ptr pFrame)
	{
		pFrame->setPayloadSize(size);
		connection.sendFrame(pFrame);
	};

	AuthenticatingClient plainClient(new PlainClientAuthenticator, [&sendTruncated](Connection& connection, const Frame& frame)
	{
		sendTruncated(connection, authenticationResponse(frame.channel(), AuthenticateResult::AUTH_DONE));
	});
	const Poco::UInt16 doneSize = authenticationResponse(0, AuthenticateResult::AUTH_DONE)->getPayloadSize();
	for (size = 0; size < doneSize; ++size)
	{
		loop_1_assert (size, !plainClient.authenticate());
	}
	assertTrue (plainClient.authenticate());

	AuthenticatingClient scramClient(new SCRAMClientAuthenticator, [&sendTruncated](Connection& connection, const Frame& frame)
	{
		sendTruncated(connection, challenge(frame.channel()));
	});
	const Poco::UInt16 challengeSize = challenge(0)->getPayloadSize();
	for (size = 0; size < challengeSize; ++size)
	{
		loop_1_assert (size, !scramClient.authenticate());
	}
}


void ConnectionTest::testTruncatedAuthenticationRequest()
{
	constexpr long ANSWER_TIMEOUT = 10000; // milliseconds

	Poco::AutoPtr<CountingAuthenticator> pAuthenticator = new CountingAuthenticator;
	Endpoint endpoint(pAuthenticator);
	std::atomic<AuthenticateResult::State> state{};
	Poco::Event answered;
	Client client;
	Connection::Ptr pConnection = client.manager().getConnection(endpoint.uri());
	pConnection->pushFrameHandler(new AuthenticationHandler([&state, &answered](Connection&, const Frame& frame)
	{
		state = static_cast<AuthenticateResult::State>(*frame.payloadBegin());
		answered.set();
	}));

	const Attributes attributes{{Credentials::ATTR_USERNAME, "user"}, {Credentials::ATTR_PASSWORD, "password"}};
	const Poco::UInt32 channel = pConnection->allocChannel();
	const std::vector<Frame::Ptr> frames{
		authenticationFrame(Frame::FRAME_TYPE_AUTH, channel, [&attributes](Poco::BinaryWriter& writer)
		{
			writer << PlainClientAuthenticator::PLAIN;
			writeAttributes(writer, attributes);
		}),
		authenticationFrame(Frame::FRAME_TYPE_AUTC, channel, [&attributes](Poco::BinaryWriter& writer)
		{
			writer << CONVERSATION_ID;
			writeAttributes(writer, attributes);
		})};

	int calls = 0;
	for (Frame::Ptr pFrame: frames)
	{
		const Poco::UInt16 completeSize = pFrame->getPayloadSize();
		for (Poco::UInt16 size = 0; size <= completeSize; ++size)
		{
			const bool complete = size == completeSize;
			if (complete) ++calls;
			pFrame->setPayloadSize(size);
			pConnection->sendFrame(pFrame);
			loop_1_assert (size, answered.tryWait(ANSWER_TIMEOUT));
			loop_1_assert (size, state == (complete ? AuthenticateResult::AUTH_DONE : AuthenticateResult::AUTH_FAILED));
			loop_1_assert (size, pAuthenticator->calls() == calls);
		}
	}
}


void ConnectionTest::testRunningTimerSubclass()
{
	// Only ThreadSanitizer shows the defect: a data race on the vptr between the constructor or the
	// destructor of the derived class and a virtual call of run() in the timer thread.
	const DerivedTimer timer;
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
	CppUnit_addTest(pSuite, ConnectionTest, testAuthenticationEndsEarly);
	CppUnit_addTest(pSuite, ConnectionTest, testAuthenticationWrongSignature);
	CppUnit_addTest(pSuite, ConnectionTest, testTruncatedAuthenticationResponse);
	CppUnit_addTest(pSuite, ConnectionTest, testTruncatedAuthenticationRequest);
	CppUnit_addTest(pSuite, ConnectionTest, testRunningTimerSubclass);

	return pSuite;
}
