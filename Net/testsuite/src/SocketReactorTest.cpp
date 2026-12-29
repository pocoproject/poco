//
// SocketReactorTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "SocketReactorTest.h"
#include "Throws.h"
#include "TimeoutCounter.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/PollSet.h"
#include "Poco/Net/SocketReactor.h"
#include "Poco/Net/SocketNotification.h"
#include "Poco/Net/SocketConnector.h"
#include "Poco/Net/SocketAcceptor.h"
#include "Poco/Net/ParallelSocketAcceptor.h"
#include "Poco/Net/ParallelSocketReactor.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/StreamSocketImpl.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/HTTPObserver.h"
#include "Poco/AsyncNotificationCenter.h"
#include "Poco/AsyncObserver.h"
#include "Poco/NObserver.h"
#include "Poco/Event.h"
#include "Poco/Stopwatch.h"
#include "Poco/Exception.h"
#include "Poco/Event.h"
#include "Poco/Thread.h"
#include "Poco/Timespan.h"
#include <atomic>
#include <sstream>
#include <chrono>
#include <memory>
#include <utility>
#include <atomic>


using Poco::Net::PollSet;
using Poco::Net::SocketReactor;
using Poco::Net::ScopedSocketReactor;
using Poco::Net::SocketConnector;
using Poco::Net::SocketAcceptor;
using Poco::Net::ParallelSocketAcceptor;
using Poco::Net::ParallelSocketReactor;
using Poco::Net::Socket;
using Poco::Net::StreamSocket;
using Poco::Net::StreamSocketImpl;
using Poco::Net::ServerSocket;
using Poco::Net::SocketAddress;
using Poco::Net::SocketNotification;
using Poco::Net::ReadableNotification;
using Poco::Net::WritableNotification;
using Poco::Net::TimeoutNotification;
using Poco::Net::ErrorNotification;
using Poco::Net::ShutdownNotification;
using Poco::Net::InvalidSocketException;
using Poco::NObserver;
using Poco::Stopwatch;
using Poco::IllegalStateException;
using Poco::TimeoutException;
using Poco::Thread;


namespace
{
	int DATA_SIZE = 1024;
	int REACTORS_COUNT = 8;
	int MAX_DATA_SIZE = DATA_SIZE * REACTORS_COUNT;

	template <typename T>
	concept IsReactorClass = requires { typename ParallelSocketReactor<T>; };

	static_assert(IsReactorClass<SocketReactor>);
	static_assert(!IsReactorClass<StreamSocket>);

	class DerivedParallelReactor: public ParallelSocketReactor<SocketReactor>
		/// Its constructor and destructor run while the reactor thread is running.
	{
	public:
		~DerivedParallelReactor() override;
	};

	DerivedParallelReactor::~DerivedParallelReactor() = default;

	template <typename T>
	concept IsAcceptorReactor = requires { typename ParallelSocketAcceptor<StreamSocket, T>; };

	static_assert(IsAcceptorReactor<SocketReactor>);
	static_assert(!IsAcceptorReactor<StreamSocket>);

	class EchoServiceHandler
	{
	public:
		EchoServiceHandler(const StreamSocket& socket, SocketReactor& reactor):
			_socket(socket),
			_reactor(reactor)
		{
			_reactor.addEventHandler(_socket, NObserver<EchoServiceHandler, ReadableNotification>(*this, &EchoServiceHandler::onReadable));
		}

		~EchoServiceHandler() = default;

		void onReadable(const AutoPtr<ReadableNotification>& pNf)
		{
			char buffer[8];
			int n = _socket.receiveBytes(buffer, sizeof(buffer));
			if (n > 0)
			{
				_socket.sendBytes(buffer, n);
			}
			else
			{
				_reactor.removeEventHandler(_socket, NObserver<EchoServiceHandler, ReadableNotification>(*this, &EchoServiceHandler::onReadable));
				delete this;
			}
		}

	private:
		StreamSocket   _socket;
		SocketReactor& _reactor;
	};

	class ClientServiceHandler
	{
	public:
		ClientServiceHandler(const StreamSocket& socket, SocketReactor& reactor):
			_socket(socket),
			_reactor(reactor),
			_or(*this, &ClientServiceHandler::onReadable),
			_ow(*this, &ClientServiceHandler::onWritable),
			_ot(*this, &ClientServiceHandler::onTimeout),
			_os(*this, &ClientServiceHandler::onShutdown)
		{
			_timeout = false;
			_readableError = false;
			_writableError = false;
			_timeoutError = false;
			checkReadableObserverCount(0);
			_reactor.addEventHandler(_socket, _or);
			checkReadableObserverCount(1);
			checkWritableObserverCount(0);
			_reactor.addEventHandler(_socket, _ow);
			checkWritableObserverCount(1);
			checkTimeoutObserverCount(0);
			_reactor.addEventHandler(_socket, _ot);
			checkTimeoutObserverCount(1);
			_reactor.addEventHandler(_socket, _os);
		}

		~ClientServiceHandler()
		{
			_reactor.remove(_socket);

			// removing socket also removes all its observers;
			// these are here only to test that no bad things happen on multiple removeEventHandler calls
			// not recommended for production code, see https://github.com/pocoproject/poco/issues/5150
			_reactor.removeEventHandler(_socket, _or);
			_reactor.removeEventHandler(_socket, _ow);
			_reactor.removeEventHandler(_socket, _ot);
			_reactor.removeEventHandler(_socket, _os);
		}

		void onReadable(const AutoPtr<ReadableNotification>& pNf)
		{
			char buffer[32];
			int n = _socket.receiveBytes(buffer, sizeof(buffer));
			if (n > 0)
			{
				_str.write(buffer, n);
				_data += _str.str();
				_str.str("");
			}
			else
			{
				checkReadableObserverCount(1);
				_reactor.removeEventHandler(_socket, NObserver<ClientServiceHandler, ReadableNotification>(*this, &ClientServiceHandler::onReadable));
				checkReadableObserverCount(0);
				if (_once)
				{
					_reactor.stop();
					delete this;
					return;
				}
			}
			if (_data.size() == MAX_DATA_SIZE)
			{
				_reactor.stop();
				delete this;
			}
		}

		void onWritable(const AutoPtr<WritableNotification>& pNf)
		{
			checkWritableObserverCount(1);
			_reactor.removeEventHandler(_socket, NObserver<ClientServiceHandler, WritableNotification>(*this, &ClientServiceHandler::onWritable));
			checkWritableObserverCount(0);
			std::string data(DATA_SIZE, 'x');
			_socket.sendBytes(data.data(), static_cast<int>(data.length()));
			_socket.shutdownSend();
		}

		void onTimeout(const AutoPtr<TimeoutNotification>& pNf)
		{
			_timeout = true;
			if (_closeOnTimeout)
			{
				_reactor.stop();
				delete this;
			}
		}

		void onShutdown(const AutoPtr<ShutdownNotification>& pNf)
		{
			delete this;
		}

		static std::string data()
		{
			return _data;
		}

		static void resetData()
		{
			_data.clear();
		}

		static bool timeout()
		{
			return _timeout;
		}

		static bool getCloseOnTimeout()
		{
			return _closeOnTimeout;
		}

		static void setCloseOnTimeout(bool flag)
		{
			_closeOnTimeout = flag;
		}

		static bool readableError()
		{
			return _readableError;
		}

		static bool writableError()
		{
			return _writableError;
		}

		static bool timeoutError()
		{
			return _timeoutError;
		}

		static void setOnce(bool once = true)
		{
			_once = once;
		}

	private:
		void checkReadableObserverCount(std::size_t oro)
		{
			if (((oro == 0) && _reactor.hasEventHandler(_socket, _or)) ||
				((oro > 0) && !_reactor.hasEventHandler(_socket, _or)))
			{
				_readableError = true;
			}
		}

		void checkWritableObserverCount(std::size_t ow)
		{
			if (((ow == 0) && _reactor.hasEventHandler(_socket, _ow)) ||
				((ow > 0) && !_reactor.hasEventHandler(_socket, _ow)))
			{
				_writableError = true;
			}
		}

		void checkTimeoutObserverCount(std::size_t ot)
		{
			if (((ot == 0) && _reactor.hasEventHandler(_socket, _ot)) ||
				((ot > 0) && !_reactor.hasEventHandler(_socket, _ot)))
			{
				_timeoutError = true;
			}
		}

		StreamSocket                                         _socket;
		SocketReactor&                                       _reactor;
		NObserver<ClientServiceHandler, ReadableNotification> _or;
		NObserver<ClientServiceHandler, WritableNotification> _ow;
		NObserver<ClientServiceHandler, TimeoutNotification>  _ot;
		NObserver<ClientServiceHandler, ShutdownNotification> _os;
		std::stringstream                                    _str;
		static std::string                                   _data;
		static bool                                          _readableError;
		static bool                                          _writableError;
		static bool                                          _timeoutError;
		static bool                                          _timeout;
		static bool                                          _closeOnTimeout;
		static bool                                          _once;
	};

	std::string ClientServiceHandler::_data;
	bool ClientServiceHandler::_readableError = false;
	bool ClientServiceHandler::_writableError = false;
	bool ClientServiceHandler::_timeoutError = false;
	bool ClientServiceHandler::_timeout = false;
	bool ClientServiceHandler::_closeOnTimeout = false;
	bool ClientServiceHandler::_once = false;


	class FailConnector: public SocketConnector<ClientServiceHandler>
	{
	public:
		FailConnector(SocketAddress& address, SocketReactor& reactor):
			SocketConnector<ClientServiceHandler>(address, reactor)
		{
			reactor.addEventHandler(socket(), NObserver<FailConnector, TimeoutNotification>(*this, &FailConnector::onTimeout));
			reactor.addEventHandler(socket(), NObserver<FailConnector, ShutdownNotification>(*this, &FailConnector::onShutdown));
		}

		~FailConnector() override
		{
			reactor()->remove(socket());

			// removing socket also removes all its observers;
			// these are here only to test that no bad things happen on multiple removeEventHandler calls
			// not recommended for production code, see https://github.com/pocoproject/poco/issues/5150
			reactor()->removeEventHandler(socket(), NObserver<FailConnector, TimeoutNotification>(*this, &FailConnector::onTimeout));
			reactor()->removeEventHandler(socket(), NObserver<FailConnector, ShutdownNotification>(*this, &FailConnector::onShutdown));
		}

		void onShutdown(const AutoPtr<ShutdownNotification>& pNf)
		{
			_shutdown = true;
		}

		void onTimeout(const AutoPtr<TimeoutNotification>& pNf)
		{
			_failed = true;
			reactor()->stop();
		}

		void onError(int errorCode) override
			/// A connect can fail immediately (ENETUNREACH, ECONNREFUSED)
			/// instead of timing out. SocketConnector unregisters itself on
			/// ErrorNotification, leaving the reactor with no handlers, and
			/// SocketReactor::run() dispatches TimeoutNotification only while
			/// handlers are registered -- so without this the reactor would
			/// never be stopped and run() would block forever.
		{
			_failed = true;
			reactor()->stop();
		}

		bool failed() const
		{
			return _failed;
		}

		bool shutdown() const
		{
			return _shutdown;
		}

	private:
		bool _failed = false;
		bool _shutdown = false;
	};

	class DataServiceHandler
	{
	public:
		using Data = std::vector<std::string>;

		DataServiceHandler(StreamSocket& socket, SocketReactor& reactor):
				_socket(socket),
				_reactor(reactor)
		{
			_data.resize(1);
			_reactor.addEventHandler(_socket, NObserver<DataServiceHandler, ReadableNotification>(*this, &DataServiceHandler::onReadable));
			_reactor.addEventHandler(_socket, NObserver<DataServiceHandler, ShutdownNotification>(*this, &DataServiceHandler::onShutdown));
			_socket.setBlocking(false);
		}

		~DataServiceHandler()
		{
			_reactor.remove(_socket);

			// removing socket also removes all its observers;
			// these are here only to test that no bad things happen on multiple removeEventHandler calls
			// not recommended for production code, see https://github.com/pocoproject/poco/issues/5150
			_reactor.removeEventHandler(_socket, NObserver<DataServiceHandler, ReadableNotification>(*this, &DataServiceHandler::onReadable));
			_reactor.removeEventHandler(_socket, NObserver<DataServiceHandler, ShutdownNotification>(*this, &DataServiceHandler::onShutdown));
		}

		void onReadable(const AutoPtr<ReadableNotification>& pNf)
		{
			char buffer[64];
			int n = 0;
			do
			{
				n = _socket.receiveBytes(&buffer[0], sizeof(buffer));
				if (n > 0)
				{
					_data[_pos].append(buffer, n);
					std::size_t pos;
					pos = _data[_pos].find('\n');
					if (pos != std::string::npos)
					{
						if (pos == _data[_pos].size() - 1)
						{
							_data[_pos].erase(pos, 1);
							_data.push_back(std::string());
						}
						else
						{
							_data.push_back(_data[_pos].substr(pos + 1));
							_data[_pos].erase(pos);
						}
						++_pos;
					}
				}
				else break;
			} while (true);
		}

		void onShutdown(const AutoPtr<ShutdownNotification>& pNf)
		{
			delete this;
		}

		static Data _data;

	private:
		StreamSocket   _socket;
		SocketReactor& _reactor;
		int            _pos = 0;
	};

	DataServiceHandler::Data DataServiceHandler::_data;

	class SleepClientServiceHandler
	{
	public:
		SleepClientServiceHandler(Poco::Net::StreamSocket& socket, Poco::Net::SocketReactor& reactor)
		{
			Poco::Thread::sleep(500);
		}
	};

	class DummyServiceHandler
	{
	public:
		DummyServiceHandler(StreamSocket& socket, SocketReactor& reactor) : _socket(socket),
			_reactor(reactor)
		{
			_reactor.addEventHandler(_socket, NObserver<DummyServiceHandler, ReadableNotification>(*this, &DummyServiceHandler::onReadable));
			_reactor.addEventHandler(_socket, NObserver<DummyServiceHandler, ShutdownNotification>(*this, &DummyServiceHandler::onShutdown));
			_socket.setBlocking(false);
		}

		~DummyServiceHandler()
		{
			_reactor.removeEventHandler(_socket, NObserver<DummyServiceHandler, ReadableNotification>(*this, &DummyServiceHandler::onReadable));
			_reactor.removeEventHandler(_socket, NObserver<DummyServiceHandler, ShutdownNotification>(*this, &DummyServiceHandler::onShutdown));
		}

		void onReadable(const AutoPtr<ReadableNotification>& pNf)
		{
			std::vector<char> buffer;
			int n = 0;
			while ((n = _socket.available()))
			{
				if (n > buffer.size()) buffer.resize(n);
				n = _socket.receiveBytes(&buffer[0], buffer.size());
				if (0 == n) break;
			}
		}

		void onShutdown(const AutoPtr<ShutdownNotification>& pNf)
		{
			delete this;
		}

	private:
		StreamSocket   _socket;
		SocketReactor& _reactor;
	};


	class ClosingServiceHandler
		/// Serves a connection until its first data has arrived and then
		/// lets go of it: its handler is removed and its socket given up.
	{
	public:
		ClosingServiceHandler(const StreamSocket& socket, SocketReactor& reactor):
			_socket(socket),
			_reactor(reactor)
		{
			_reactor.addEventHandler(_socket, NObserver<ClosingServiceHandler, ReadableNotification>(*this, &ClosingServiceHandler::onReadable));
		}

		void onReadable(const AutoPtr<ReadableNotification>& pNf)
		{
			char buffer[64];
			_socket.receiveBytes(buffer, sizeof(buffer));
			_reactor.removeEventHandler(_socket, NObserver<ClosingServiceHandler, ReadableNotification>(*this, &ClosingServiceHandler::onReadable));
			_socket = StreamSocket();
		}

	private:
		StreamSocket   _socket;
		SocketReactor& _reactor;
	};


	// Handler that aggressively queries and modifies reactor from within notifications
	// Tests the NotificationCenter deadlock fix by calling removeEventHandler while
	// holding Observer mutex, concurrent with other threads adding/removing handlers
	class ConcurrentRemovalHandler
	{
	public:
		ConcurrentRemovalHandler(StreamSocket& sock, SocketReactor& r, std::atomic<int>& callCount):
			_socket(sock), _reactor(r), _callCount(callCount),
			_or(*this, &ConcurrentRemovalHandler::onReadable),
			_ow(*this, &ConcurrentRemovalHandler::onWritable)
		{
			_reactor.addEventHandler(_socket, _or);
			_reactor.addEventHandler(_socket, _ow);
		}

		~ConcurrentRemovalHandler()
		{
			// Use remove() for safe atomic cleanup - avoids race
			// with reactor dispatch that removeEventHandler() has
			try {
				_reactor.remove(_socket);
			} catch (...) {}
		}

		void onReadable(const AutoPtr<ReadableNotification>& pNf)
		{
			int count = ++_callCount;

			// Query reactor state while holding Observer mutex
			// This would deadlock if NC held lock while calling observer methods
			static_cast<void>(_reactor.hasEventHandler(_socket, _or));
			static_cast<void>(_reactor.hasEventHandler(_socket, _ow));
			static_cast<void>(_reactor.has(_socket));

			// Every 3rd call, remove a handler from within the notification
			// This is the exact scenario from the bug report
			if (count % 3 == 0 && _removeCount++ == 0)
			{
				_reactor.removeEventHandler(_socket, _ow);
			}

			// Read data to keep socket active
			char buffer[64];
			try {
				_socket.receiveBytes(buffer, sizeof(buffer));
			} catch (...) {}
		}

		void onWritable(const AutoPtr<WritableNotification>& pNf)
		{
			// Query reactor while in handler
			static_cast<void>(_reactor.hasEventHandler(_socket, _or));
		}

	private:
		StreamSocket _socket;
		SocketReactor& _reactor;
		std::atomic<int>& _callCount;
		NObserver<ConcurrentRemovalHandler, ReadableNotification> _or;
		NObserver<ConcurrentRemovalHandler, WritableNotification> _ow;
		int _removeCount = 0;
	};

	template <class Base>
	class SocketMovingSubclass: public Base
		/// An acceptor or connector that moves the socket out of socket().
	{
	public:
		using Base::Base;

		SocketMovingSubclass() = delete;
		~SocketMovingSubclass() override = default;

		[[nodiscard]] Socket takeSocket()
		{
			return std::move(Base::socket());
		}
	};

	class MovedSocketErrorConnector: public SocketConnector<ClientServiceHandler>
		/// Moves the socket out of socket() while registered and records the error code passed to onError().
	{
	public:
		MovedSocketErrorConnector(const SocketAddress& address, SocketReactor& reactor);
		MovedSocketErrorConnector() = delete;
		~MovedSocketErrorConnector() override = default;

		[[nodiscard]] bool waitForError(const Poco::Timespan& timeout);
		[[nodiscard]] int errorCode() const;

	protected:
		void onError(int errorCode) override;

	private:
		Socket _moved;
		std::atomic<int> _errorCode{0};
		Poco::Event _errorReported;
	};


	MovedSocketErrorConnector::MovedSocketErrorConnector(const SocketAddress& address, SocketReactor& reactor):
		SocketConnector<ClientServiceHandler>(address, reactor),
		_moved(std::move(socket()))
	{
	}


	bool MovedSocketErrorConnector::waitForError(const Poco::Timespan& timeout)
	{
		return _errorReported.tryWait(static_cast<long>(timeout.totalMilliseconds()));
	}


	int MovedSocketErrorConnector::errorCode() const
	{
		return _errorCode;
	}


	void MovedSocketErrorConnector::onError(int errorCode)
	{
		_errorCode = errorCode;
		_errorReported.set();
	}

	class SocketReleasingConnector: public SocketConnector<ClientServiceHandler>
		/// Moves the connected socket out of socket() and destroys it instead of creating a service handler.
	{
	public:
		SocketReleasingConnector(const SocketAddress& address, SocketReactor& reactor);
		SocketReleasingConnector() = delete;
		~SocketReleasingConnector() override = default;

		[[nodiscard]] bool waitForConnect(const Poco::Timespan& timeout);

	protected:
		ClientServiceHandler* createServiceHandler() override;

	private:
		Poco::Event _connected;
	};


	SocketReleasingConnector::SocketReleasingConnector(const SocketAddress& address, SocketReactor& reactor):
		SocketConnector<ClientServiceHandler>(address, reactor)
	{
	}


	bool SocketReleasingConnector::waitForConnect(const Poco::Timespan& timeout)
	{
		return _connected.tryWait(static_cast<long>(timeout.totalMilliseconds()));
	}


	ClientServiceHandler* SocketReleasingConnector::createServiceHandler()
	{
		{
			const StreamSocket released(std::move(socket()));
		}
		_connected.set();
		return nullptr;
	}

	class EchoOnceServiceHandler
		/// Echoes the first data it receives, then unregisters and deletes itself.
	{
	public:
		EchoOnceServiceHandler(const StreamSocket& socket, SocketReactor& reactor);
		EchoOnceServiceHandler() = delete;
		EchoOnceServiceHandler(const EchoOnceServiceHandler&) = delete;
		EchoOnceServiceHandler(EchoOnceServiceHandler&&) = delete;
		~EchoOnceServiceHandler() = default;

		EchoOnceServiceHandler& operator = (const EchoOnceServiceHandler&) = delete;
		EchoOnceServiceHandler& operator = (EchoOnceServiceHandler&&) = delete;

		void onReadable(const AutoPtr<ReadableNotification>& pNf);

	private:
		StreamSocket   _socket;
		SocketReactor& _reactor;
	};


	EchoOnceServiceHandler::EchoOnceServiceHandler(const StreamSocket& socket, SocketReactor& reactor):
		_socket(socket),
		_reactor(reactor)
	{
		_reactor.addEventHandler(_socket, NObserver<EchoOnceServiceHandler, ReadableNotification>(*this, &EchoOnceServiceHandler::onReadable));
	}


	void EchoOnceServiceHandler::onReadable(const AutoPtr<ReadableNotification>& pNf)
	{
		char buffer[8];
		const int n = _socket.receiveBytes(buffer, sizeof(buffer));
		if (n > 0)
		{
			_socket.sendBytes(buffer, n);
		}
		_reactor.removeEventHandler(_socket, NObserver<EchoOnceServiceHandler, ReadableNotification>(*this, &EchoOnceServiceHandler::onReadable));
		delete this;
	}


	std::string exchangeEcho(StreamSocket& client, const std::string& message, const Poco::Timespan& timeout)
		/// Sends the message over the connected client socket and returns the reply, or an empty string if none arrives within the timeout.
	{
		client.setReceiveTimeout(timeout);
		client.sendBytes(message.data(), static_cast<int>(message.size()));
		std::string reply(message.size(), '\0');
		try
		{
			const int n = client.receiveBytes(reply.data(), static_cast<int>(reply.size()));
			reply.resize(static_cast<std::size_t>(n));
		}
		catch (const TimeoutException&)
		{
			reply.clear();
		}
		return reply;
	}


	std::string receiveEcho(const SocketAddress& address, const std::string& message, const Poco::Timespan& timeout)
		/// Sends the message to the address and returns the reply, or an empty string if none arrives within the timeout.
	{
		StreamSocket client(address);
		return exchangeEcho(client, message, timeout);
	}

	class ReadableHandler
	{
	public:
		ReadableHandler() = default;
		~ReadableHandler() = default;

		void onReadable(const AutoPtr<ReadableNotification>&)
		{
			_readable.set();
		}

		[[nodiscard]] bool waitReadable(const Poco::Timespan& timeout)
		{
			return _readable.tryWait(static_cast<long>(timeout.totalMilliseconds()));
		}

	private:
		Poco::Event _readable;
	};

	class ClosingHandler
		/// Closes the socket and stops the reactor when the socket is readable.
	{
	public:
		ClosingHandler(const StreamSocket& socket, SocketReactor& reactor):
			_socket(socket),
			_reactor(reactor)
		{
		}

		void onReadable(const AutoPtr<ReadableNotification>&)
		{
			_socket.close();
			_reactor.stop();
		}

		void onWritable(const AutoPtr<WritableNotification>&)
		{
			++_writableEvents;
		}

		void onShutdown(const AutoPtr<ShutdownNotification>&)
		{
			++_shutdownEvents;
		}

		[[nodiscard]] int writableEvents() const
		{
			return _writableEvents;
		}

		[[nodiscard]] int shutdownEvents() const
		{
			return _shutdownEvents;
		}

	private:
		StreamSocket _socket;
		SocketReactor& _reactor;
		int _writableEvents {0};
		int _shutdownEvents {0};
	};

	template <typename Acceptor>
	[[nodiscard]] bool timeoutAfterAccept()
		/// Returns true if the reactor of an Acceptor dispatches a timeout
		/// notification soon after the acceptor has accepted a connection.
	{
		TimeoutCounter counter;
		ServerSocket ss(SocketAddress("127.0.0.1", 0));
		// With a poll timeout of a minute, a timeout notification soon after
		// the accept comes from a poll that ended early.
		SocketReactor reactor(Poco::Timespan(60, 0));
		Acceptor acceptor(ss, reactor);
		reactor.addEventHandler(ss, NObserver<TimeoutCounter, TimeoutNotification>(counter, &TimeoutCounter::onTimeout));
		Thread thread;
		thread.start(reactor);

		StreamSocket sock(ss.address());
		const bool timedOut = counter.waitTimeout(Poco::Timespan(0, 500000));

		reactor.stop();
		thread.join();
		return timedOut;
	}

	class PolledReactor: public SocketReactor
		/// Shows which handlers the reactor has and which events of a socket it polls for, without running it.
	{
	public:
		using SocketReactor::getHandlers;
		using SocketReactor::onShutdown;

		[[nodiscard]] int polledEvents(const Socket& socket);
			/// Returns the events of the socket that a poll without waiting reports.
	};

	int PolledReactor::polledEvents(const Socket& socket)
	{
		auto& pollSet = const_cast<PollSet&>(getPollSet());
		const PollSet::SocketModeMap events = pollSet.poll(Poco::Timespan(0));
		const auto it = events.find(socket);
		return it != events.end() ? it->second : 0;
	}

	class YieldingObserver: public NObserver<SocketReactorTest, WritableNotification>
		/// Lets another thread run between its comparison and the use of the result.
	{
	public:
		using NObserver<SocketReactorTest, WritableNotification>::NObserver;

		[[nodiscard]] bool equals(const Poco::AbstractObserver& observer) const override;
	};

	bool YieldingObserver::equals(const Poco::AbstractObserver& observer) const
	{
		const bool equal = NObserver<SocketReactorTest, WritableNotification>::equals(observer);
		Thread::yield();
		return equal;
	}

	class FailingObserver: public NObserver<SocketReactorTest, ReadableNotification>
		/// Cannot start, as an AsyncObserver when no thread can be created.
	{
	public:
		using NObserver<SocketReactorTest, ReadableNotification>::NObserver;

		[[nodiscard]] Poco::AbstractObserver* clone() const override;
		void start() override;
	};

	Poco::AbstractObserver* FailingObserver::clone() const
	{
		return new FailingObserver(*this);
	}

	void FailingObserver::start()
	{
		throw IllegalStateException("cannot start");
	}

	class SlowHandler
		/// Uses the reactor some time after the event.
	{
	public:
		SlowHandler(const StreamSocket& socket, SocketReactor& reactor);

		void onShutdown(const AutoPtr<ShutdownNotification>&);
		[[nodiscard]] bool foundSocket() const;

	private:
		StreamSocket _socket;
		SocketReactor& _reactor;
		std::atomic<bool> _foundSocket {false};
	};

	SlowHandler::SlowHandler(const StreamSocket& socket, SocketReactor& reactor):
		_socket(socket),
		_reactor(reactor)
	{
	}

	void SlowHandler::onShutdown(const AutoPtr<ShutdownNotification>&)
	{
		static constexpr long DELAY = 200;

		Thread::sleep(DELAY);
		_foundSocket = _reactor.has(_socket);
	}

	bool SlowHandler::foundSocket() const
	{
		return _foundSocket;
	}

	template <typename Prepare, typename First, typename Second, typename Check>
	[[nodiscard]] int failedRounds(Prepare prepare, First first, Second second, Check check)
		/// In many rounds, but for a limited time, calls prepare(), then first() and second() in two threads at the same time.
		/// Returns the number of calls that threw and of rounds after which check() returned false.
	{
		static constexpr int ROUNDS = 5000;
		static constexpr std::chrono::seconds MAX_DURATION(2);

		std::atomic<int> rounds {ROUNDS};
		std::atomic<int> arrived {0};
		std::atomic<int> failed {0};
		// Not std::barrier: the threads leave it too far apart for their calls to meet.
		const auto waitForArrivals = [&arrived](int count)
		{
			++arrived;
			while (arrived < count) Thread::yield();
		};
		const auto call = [&failed](const auto& function)
		{
			try
			{
				function();
			}
			catch (...)
			{
				++failed;
			}
		};
		const auto callTogether = [&waitForArrivals, &call](int round, const auto& function)
		{
			waitForArrivals(4*round + 2);
			call(function);
			waitForArrivals(4*round + 4);
		};
		const auto countFailedCheck = [&check, &failed] { if (!check()) ++failed; };
		Thread thread;
		thread.startFunc([&callTogether, &second, &rounds]
		{
			for (int i = 0; i < rounds; ++i) callTogether(i, second);
		});
		const auto deadline = std::chrono::steady_clock::now() + MAX_DURATION;
		for (int i = 0; i < rounds; ++i)
		{
			// Set while the other thread waits for this round, so that both threads end with it.
			if (std::chrono::steady_clock::now() >= deadline) rounds = i + 1;
			call(prepare);
			callTogether(i, first);
			call(countFailedCheck);
		}
		thread.join();
		return failed;
	}
}


SocketReactorTest::SocketReactorTest(const std::string& name): CppUnit::TestCase(name)
{
}


SocketReactorTest::~SocketReactorTest() = default;


void SocketReactorTest::testSocketReactor()
{
	SocketAddress ssa;
	ServerSocket ss(ssa);
	SocketReactor reactor;
	SocketAcceptor<EchoServiceHandler> acceptor(ss, reactor);
	SocketAddress sa("127.0.0.1", ss.address().port());
	SocketConnector<ClientServiceHandler> connector(sa, reactor);
	ClientServiceHandler::setOnce(true);
	ClientServiceHandler::resetData();
	reactor.run();
	std::string data(ClientServiceHandler::data());
	assertTrue (data.size() == DATA_SIZE);
	assertTrue (!ClientServiceHandler::readableError());
	assertTrue (!ClientServiceHandler::writableError());
	assertTrue (!ClientServiceHandler::timeoutError());
}


void SocketReactorTest::testSetSocketReactor()
{
	SocketAddress ssa;
	ServerSocket ss(ssa);
	SocketReactor reactor;
	SocketAcceptor<EchoServiceHandler> acceptor(ss);
	acceptor.setReactor(reactor);
	SocketAddress sa("127.0.0.1", ss.address().port());
	SocketConnector<ClientServiceHandler> connector(sa, reactor);
	ClientServiceHandler::setOnce(true);
	ClientServiceHandler::resetData();
	reactor.run();
	std::string data(ClientServiceHandler::data());
	assertTrue (data.size() == DATA_SIZE);
	assertTrue (!ClientServiceHandler::readableError());
	assertTrue (!ClientServiceHandler::writableError());
	assertTrue (!ClientServiceHandler::timeoutError());
}


void SocketReactorTest::testParallelSocketReactor()
{
	SocketAddress ssa("127.0.0.1:22087");
	ServerSocket ss(ssa);
	SocketReactor reactor;
	ParallelSocketAcceptor<EchoServiceHandler, SocketReactor> acceptor(ss, reactor, REACTORS_COUNT);

	SocketAddress sa("127.0.0.1", ss.address().port());
	std::vector<SocketConnector<ClientServiceHandler>*> connectors;
	for (int i = 0; i < REACTORS_COUNT; ++i)
		connectors.push_back(new SocketConnector<ClientServiceHandler>(sa, reactor));

	ClientServiceHandler::setOnce(false);
	ClientServiceHandler::resetData();
	reactor.run();

	std::string data(ClientServiceHandler::data());
	assertTrue (data.size() == MAX_DATA_SIZE);
	assertTrue (!ClientServiceHandler::readableError());
	assertTrue (!ClientServiceHandler::writableError());
	assertTrue (!ClientServiceHandler::timeoutError());
	for (auto& c : connectors) delete c;
}


void SocketReactorTest::testRunningParallelReactorSubclass()
{
	// Only ThreadSanitizer shows the defect: a data race on the vptr between the constructor or the
	// destructor of the derived class and a virtual call of run() in the reactor thread.
	const DerivedParallelReactor reactor;
}


void SocketReactorTest::testSocketConnectorFail()
{
	SocketReactor reactor;
	reactor.setTimeout(Poco::Timespan(3, 0));
	// RFC 5737 TEST-NET-1: reserved for documentation, never routed.
	SocketAddress sa("192.0.2.1", 12345);
	FailConnector connector(sa, reactor);
	assertTrue (!connector.failed());
	assertTrue (!connector.shutdown());
	reactor.run();
	assertTrue (connector.failed());
	assertTrue (connector.shutdown());
}


void SocketReactorTest::testSocketConnectorTimeout()
{
	ClientServiceHandler::setCloseOnTimeout(true);

	SocketAddress ssa;
	ServerSocket ss(ssa);
	SocketReactor reactor;
	SocketAddress sa("127.0.0.1", ss.address().port());
	SocketConnector<ClientServiceHandler> connector(sa, reactor);
	reactor.run();
	assertTrue (ClientServiceHandler::timeout());
}


void SocketReactorTest::testDataCollection()
{
	SocketAddress ssa;
	ServerSocket ss(ssa);
	SocketReactor reactor;
	SocketAcceptor<DataServiceHandler> acceptor(ss, reactor);
	Thread thread;
	thread.start(reactor);

	SocketAddress sa("127.0.0.1", ss.address().port());
	StreamSocket sock(sa);

	std::string data0("{"
					  "  \"src\":\"127.0.0.1\","
					  "  \"id\":\"test0\","
					  "  \"ts\":\"1524864651000001\","
					  "  \"data\":123"
					  "}\n");
	sock.sendBytes(data0.data(), static_cast<int>(data0.size()));
	std::string data1("{"
					  "  \"src\":\"127.0.0.1\","
					  "  \"id\":\"test1\","
					  "  \"ts\":\"1524864651123456\","
					  "  \"data\":"
					  "  ["
					  "   {"
					  "     \"tag1\":"
					  "     ["
					  "      {\"val1\":123},"
					  "      {\"val2\":\"abc\"}"
					  "     ]"
					  "   }"
					  "  ]"
					  "}\n");
	sock.sendBytes(data1.data(), static_cast<int>(data1.size()));
	std::string data2 = "{"
						"  \"src\":\"127.0.0.1\","
						"  \"id\":\"test2\","
						"  \"ts\":\"1524864652654321\","
						"  \"data\":"
						"  ["
						"    {"
						"     \"tag1\":"
						"     ["
						"      {"
						"       \"val1\":123,"
						"       \"val2\":\"abc\","
						"       \"val3\":42.123"
						"      },"
						"      {"
						"       \"val1\":987,"
						"       \"val2\":\"xyz\","
						"       \"val3\":24.321"
						"      }"
						"     ],"
						"     \"tag2\":"
						"     ["
						"      {"
						"       \"val1\":42.123,"
						"       \"val2\":123,"
						"       \"val3\":\"abc\""
						"      },"
						"      {"
						"       \"val1\":24.321,"
						"       \"val2\":987,"
						"       \"val3\":\"xyz\""
						"      }"
						"    ]"
						"   }"
						" ]"
						"}\n";
	sock.sendBytes(data2.data(), static_cast<int>(data2.size()));
	Thread::sleep(500);
	reactor.stop();
	thread.join();

	assertTrue (DataServiceHandler::_data.size() == 4);
	data0.erase(data0.size() - 1);
	assertTrue (DataServiceHandler::_data[0] == data0);
	data1.erase(data1.size() - 1);
	assertTrue (DataServiceHandler::_data[1] == data1);
	data2.erase(data2.size() - 1);
	assertTrue (DataServiceHandler::_data[2] == data2);
	assertTrue (DataServiceHandler::_data[3].empty());
}


void SocketReactorTest::testSocketConnectorDeadlock()
{
	{
		SocketAddress ssa;
		ServerSocket ss(ssa);
		SocketAddress sa("127.0.0.1", ss.address().port());
		SocketReactor reactor;
		Thread thread;
		int i = 0;
		while (++i < 10)
		{
			auto sc = new SocketConnector<SleepClientServiceHandler>(sa, reactor);
			thread.startFunc([&reactor]() { reactor.run(); });
			reactor.stop();
			thread.join();
			delete sc;
		}
	}

	int i = 0;
	while (++i < 10)
	{
		SocketAddress ssa;
		ServerSocket ss(ssa);
		SocketReactor reactor;
		SocketAcceptor<DummyServiceHandler> acceptor(ss, reactor);
		Thread thread;
		thread.start(reactor);

		SocketAddress sa("127.0.0.1", ss.address().port());
		StreamSocket sock(sa);

		std::string data("HELLO");
		sock.sendBytes(data.data(), static_cast<int>(data.size()));
		reactor.stop();
		thread.join();
	}
}


void SocketReactorTest::testSocketReactorWakeup()
{
	SocketReactor::Params params;
	params.pollTimeout = 1000000000;
	params.sleepLimit = 1000000000;
	SocketReactor reactor(params);
	Thread thread;
	Stopwatch sw;
	sw.start();
	thread.start(reactor);
	reactor.stop();
	thread.join();
	sw.stop();
	assertTrue (sw.elapsed() < 100000);
}


void SocketReactorTest::testSocketReactorRemove()
{
	SocketAddress ssa;
	ServerSocket ss(ssa);
	SocketReactor reactor;
	Thread thread;
	thread.start(reactor);

	SocketAddress sa("127.0.0.1", ss.address().port());
	StreamSocket sock(sa);
	StreamSocket accepted = ss.acceptConnection();

	// Add handlers
	NObserver<SocketReactorTest, ReadableNotification> obsRead(*this, &SocketReactorTest::onReadable);
	NObserver<SocketReactorTest, WritableNotification> obsWrite(*this, &SocketReactorTest::onWritable);
	reactor.addEventHandler(accepted, obsRead);
	reactor.addEventHandler(accepted, obsWrite);

	// Verify socket is registered
	assertTrue(reactor.has(accepted));
	assertTrue(reactor.hasEventHandler(accepted, obsRead));
	assertTrue(reactor.hasEventHandler(accepted, obsWrite));

	// Remove socket completely
	reactor.remove(accepted);

	// Verify socket is no longer registered
	assertTrue(!reactor.has(accepted));
	assertTrue(!reactor.hasEventHandler(accepted, obsRead));
	assertTrue(!reactor.hasEventHandler(accepted, obsWrite));

	reactor.stop();
	thread.join();
}


void SocketReactorTest::testRemoveHandlerAfterClose()
{
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket sock(ss.address());
	SocketReactor reactor;
	const NObserver<SocketReactorTest, ReadableNotification> obsRead(*this, &SocketReactorTest::onReadable);
	const NObserver<SocketReactorTest, WritableNotification> obsWrite(*this, &SocketReactorTest::onWritable);
	reactor.addEventHandler(sock, obsRead);
	reactor.addEventHandler(sock, obsWrite);

	sock.close();
	assertTrue (reactor.hasEventHandler(sock, obsRead));
	assertTrue (reactor.hasEventHandler(sock, obsWrite));
	assertTrue (reactor.has(sock));

	reactor.removeEventHandler(sock, obsRead);
	assertTrue (reactor.has(sock));
	reactor.removeEventHandler(sock, obsWrite);
	assertFalse (reactor.hasEventHandler(sock, obsRead));
	assertFalse (reactor.hasEventHandler(sock, obsWrite));
	assertFalse (reactor.has(sock));
}


void SocketReactorTest::testRemoveHandlerAfterReopen()
{
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket sock(ss.address());
	SocketReactor reactor;
	const NObserver<SocketReactorTest, ReadableNotification> obsRead(*this, &SocketReactorTest::onReadable);
	const NObserver<SocketReactorTest, WritableNotification> obsWrite(*this, &SocketReactorTest::onWritable);
	reactor.addEventHandler(sock, obsRead);
	reactor.addEventHandler(sock, obsWrite);

	sock.close();
	sock.connect(ss.address());
	reactor.removeEventHandler(sock, obsRead);
	reactor.removeEventHandler(sock, obsWrite);
	assertFalse (reactor.has(sock));

	reactor.addEventHandler(sock, obsRead);
	sock.close();
	sock.connect(ss.address());
	reactor.remove(sock);
	assertFalse (reactor.has(sock));
}


void SocketReactorTest::testHandlersBelongToSocket()
{
	ReadableHandler closedHandler;
	ReadableHandler handler;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket closed(ss.address());
	StreamSocket closedPeer = ss.acceptConnection();
	SocketReactor reactor;
	reactor.addEventHandler(closed, NObserver<ReadableHandler, ReadableNotification>(closedHandler, &ReadableHandler::onReadable));
	closed.close();

	// On POSIX systems this socket gets the number of the closed descriptor.
	StreamSocket sock(ss.address());
	StreamSocket peer = ss.acceptConnection();
	reactor.addEventHandler(sock, NObserver<ReadableHandler, ReadableNotification>(handler, &ReadableHandler::onReadable));
	peer.sendBytes("x", 1);
	Thread thread;
	thread.start(reactor);
	const bool readable = handler.waitReadable(Poco::Timespan(10, 0));

	reactor.stop();
	thread.join();
	assertTrue (readable);
	assertFalse (closedHandler.waitReadable(0));
}


void SocketReactorTest::testRemoveHandlerOfSocketWithSharedDescriptor()
{
	ReadableHandler firstHandler;
	ReadableHandler secondHandler;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket first(ss.address());
	StreamSocket peer = ss.acceptConnection();
	const StreamSocket second(new StreamSocketImpl(first.impl()->sockfd()));
	SocketReactor reactor;
	const NObserver<ReadableHandler, ReadableNotification> obsFirst(firstHandler, &ReadableHandler::onReadable);
	reactor.addEventHandler(first, obsFirst);
	reactor.addEventHandler(second, NObserver<ReadableHandler, ReadableNotification>(secondHandler, &ReadableHandler::onReadable));
	reactor.removeEventHandler(first, obsFirst);
	// From here on, only the second socket closes the descriptor.
	assertTrue (first.impl()->releaseSocket() == second.impl()->sockfd());

	peer.sendBytes("x", 1);
	Thread thread;
	thread.start(reactor);
	const bool readable = secondHandler.waitReadable(Poco::Timespan(10, 0));

	reactor.stop();
	thread.join();
	assertTrue (readable);
	assertFalse (firstHandler.waitReadable(0));
}


void SocketReactorTest::testHandlerClosesSocket()
{
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket sock(ss.address());
	StreamSocket peer = ss.acceptConnection();
	peer.sendBytes("x", 1);
	assertTrue (sock.poll(Poco::Timespan(10, 0), Socket::SELECT_READ));

	// One round reports both events.
	SocketReactor reactor;
	ClosingHandler handler(sock, reactor);
	reactor.addEventHandler(sock, NObserver<ClosingHandler, ReadableNotification>(handler, &ClosingHandler::onReadable));
	reactor.addEventHandler(sock, NObserver<ClosingHandler, WritableNotification>(handler, &ClosingHandler::onWritable));
	reactor.addEventHandler(sock, NObserver<ClosingHandler, ShutdownNotification>(handler, &ClosingHandler::onShutdown));
	reactor.run();
	assertEqual (0, handler.writableEvents());
	assertEqual (1, handler.shutdownEvents());
}


void SocketReactorTest::testRemoveHandlersInTwoThreads()
{
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket sock(ss.address());
	SocketReactor reactor;
	const NObserver<SocketReactorTest, ReadableNotification> obsRead(*this, &SocketReactorTest::onReadable);
	const NObserver<SocketReactorTest, WritableNotification> obsWrite(*this, &SocketReactorTest::onWritable);
	assertEqual (0, failedRounds(
		[&]
		{
			reactor.remove(sock);
			reactor.addEventHandler(sock, obsRead);
			reactor.addEventHandler(sock, obsWrite);
		},
		[&] { reactor.removeEventHandler(sock, obsRead); },
		[&] { reactor.removeEventHandler(sock, obsWrite); },
		[&] { return !reactor.has(sock); }));
}


void SocketReactorTest::testRemoveSameHandlerInTwoThreads()
{
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket sock(ss.address());
	PolledReactor reactor;
	const YieldingObserver obsWrite(*this, &SocketReactorTest::onWritable);
	ClosingHandler handler(sock, reactor);
	const NObserver<ClosingHandler, WritableNotification> obsOtherWrite(handler, &ClosingHandler::onWritable);
	assertEqual (0, failedRounds(
		[&]
		{
			reactor.remove(sock);
			reactor.addEventHandler(sock, obsWrite);
			reactor.addEventHandler(sock, obsOtherWrite);
		},
		[&] { reactor.removeEventHandler(sock, obsWrite); },
		[&] { reactor.removeEventHandler(sock, obsWrite); },
		[&] { return reactor.polledEvents(sock) == PollSet::POLL_WRITE; }));
}


void SocketReactorTest::testAddHandlerWhileOthersAreRemoved()
{
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket sock(ss.address());
	SocketReactor reactor;
	const NObserver<SocketReactorTest, ReadableNotification> obsRead(*this, &SocketReactorTest::onReadable);
	const NObserver<SocketReactorTest, WritableNotification> obsWrite(*this, &SocketReactorTest::onWritable);
	const auto prepare = [&]
	{
		reactor.remove(sock);
		reactor.addEventHandler(sock, obsRead);
	};
	const auto addHandler = [&] { reactor.addEventHandler(sock, obsWrite); };
	assertEqual (0, failedRounds(prepare,
		[&] { reactor.removeEventHandler(sock, obsRead); },
		addHandler,
		[&] { return reactor.has(sock) && reactor.hasEventHandler(sock, obsWrite); }));
	assertEqual (0, failedRounds(prepare,
		[&] { reactor.remove(sock); },
		addHandler,
		[&] { return reactor.has(sock) == reactor.hasEventHandler(sock, obsWrite); }));
}


void SocketReactorTest::testRemoveHandlerOfUnpolledSocket()
{
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket sock(ss.address());
	SocketReactor reactor;
	ClosingHandler handler(sock, reactor);
	TimeoutCounter counter;
	const NObserver<TimeoutCounter, TimeoutNotification> obsTimeout(counter, &TimeoutCounter::onTimeout);
	const NObserver<ClosingHandler, ShutdownNotification> obsShutdown(handler, &ClosingHandler::onShutdown);
	reactor.addEventHandler(sock, obsTimeout);
	reactor.addEventHandler(sock, obsShutdown);
	reactor.removeEventHandler(sock, obsTimeout);
	assertTrue (!reactor.hasEventHandler(sock, obsTimeout));
	assertTrue (reactor.hasEventHandler(sock, obsShutdown));
}


void SocketReactorTest::testPausedSocketDoesNotEndPoll()
{
	TimeoutCounter counter;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket peer(ss.address());
	StreamSocket sock = ss.acceptConnection();
	SocketReactor reactor(Poco::Timespan(50000));
	const NObserver<TimeoutCounter, ReadableNotification> obsRead(counter, &TimeoutCounter::onReadable);
	const NObserver<TimeoutCounter, TimeoutNotification> obsTimeout(counter, &TimeoutCounter::onTimeout);
	// The listening socket keeps the reactor polling, as an acceptor does.
	reactor.addEventHandler(ss, obsRead);
	reactor.addEventHandler(sock, obsRead);
	reactor.addEventHandler(sock, obsTimeout);
	reactor.removeEventHandler(sock, obsRead);
	peer.setLinger(true, 0);
	peer.close();
	assertTrue (sock.poll(Poco::Timespan(1, 0), Socket::SELECT_READ));

	Thread thread;
	thread.start(reactor);
	const bool timedOut = counter.waitTimeout(Poco::Timespan(5, 0));
	reactor.stop();
	thread.join();
	assertTrue (timedOut);
}


void SocketReactorTest::testFailedRegistration()
{
	PolledReactor reactor;
	const NObserver<SocketReactorTest, ReadableNotification> obsRead(*this, &SocketReactorTest::onReadable);
	const ServerSocket withoutDescriptor;
	const auto addToSocketWithoutDescriptor = [&] { reactor.addEventHandler(withoutDescriptor, obsRead); };
	assertTrue (throws<InvalidSocketException>(addToSocketWithoutDescriptor));
	assertTrue (reactor.getHandlers().empty());

	const ServerSocket ss(SocketAddress("127.0.0.1", 0));
	const FailingObserver obsFailing(*this, &SocketReactorTest::onReadable);
	assertTrue (throws<IllegalStateException>([&] { reactor.addEventHandler(ss, obsFailing); }));
	assertTrue (reactor.getHandlers().empty());

	// The observers that the socket had before stay.
	TimeoutCounter counter;
	const NObserver<TimeoutCounter, TimeoutNotification> obsTimeout(counter, &TimeoutCounter::onTimeout);
	reactor.addEventHandler(withoutDescriptor, obsTimeout);
	assertTrue (throws<InvalidSocketException>(addToSocketWithoutDescriptor));
	assertTrue (!reactor.hasEventHandler(withoutDescriptor, obsRead));
	assertTrue (reactor.hasEventHandler(withoutDescriptor, obsTimeout));
}


void SocketReactorTest::testDestructorWaitsForHandlers()
{
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket sock(ss.address());
	auto pReactor = std::make_unique<PolledReactor>();
	SlowHandler handler(sock, *pReactor);
	pReactor->addEventHandler(sock, NObserver<SocketReactorTest, ReadableNotification>(*this, &SocketReactorTest::onReadable));
	pReactor->addEventHandler(sock, Poco::AsyncObserver<SlowHandler, ShutdownNotification>(handler, &SlowHandler::onShutdown));
	pReactor->onShutdown();
	pReactor.reset();
	assertTrue (handler.foundSocket());
}


void SocketReactorTest::testSocketWithoutImpl()
{
	SocketReactor reactor;
	NObserver<SocketReactorTest, ReadableNotification> obsRead(*this, &SocketReactorTest::onReadable);

	StreamSocket ss(SocketAddress::IPv4);
	const StreamSocket moved(std::move(ss));
	try
	{
		reactor.addEventHandler(ss, obsRead); // NOLINT(bugprone-use-after-move)
		fail("socket without SocketImpl - must throw");
	}
	catch (InvalidSocketException&)
	{
	}
	assertTrue (!reactor.hasEventHandler(ss, obsRead));
	assertTrue (!reactor.has(ss));
	reactor.removeEventHandler(ss, obsRead);
	reactor.remove(ss);

	ServerSocket server(SocketAddress("127.0.0.1", 0));
	StreamSocket a(server.address());
	reactor.addEventHandler(a, obsRead);
	StreamSocket b(std::move(a));
	assertTrue (reactor.hasEventHandler(b, obsRead));
	assertTrue (!reactor.hasEventHandler(a, obsRead));
	reactor.removeEventHandler(a, obsRead); // NOLINT(bugprone-use-after-move)
	assertTrue (reactor.hasEventHandler(b, obsRead));
	reactor.removeEventHandler(b, obsRead);
	assertTrue (!reactor.hasEventHandler(b, obsRead));
}


void SocketReactorTest::testSocketReactorClose()
{
	// A reactor with a socket to watch and nothing to do: it polls again
	// only after a long time.
	SocketReactor reactor(Poco::Timespan(60, 0));
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	reactor.addEventHandler(ss, NObserver<SocketReactorTest, ReadableNotification>(*this, &SocketReactorTest::onReadable));

	StreamSocket sock(ss.address());
	std::unique_ptr<ClosingServiceHandler> pHandler;
	{
		StreamSocket accepted = ss.acceptConnection();
		pHandler = std::make_unique<ClosingServiceHandler>(accepted, reactor);
	}
	Thread thread;
	thread.start(reactor);

	// The handler lets go of the connection with the first data. The other
	// side sees the end of the connection when that is done, and does not
	// have to wait for the reactor to poll again.
	sock.sendBytes("x", 1);
	bool ended = sock.poll(Poco::Timespan(10, 0), Poco::Net::Socket::SELECT_READ);
	char buffer[8];
	int n = ended ? sock.receiveBytes(buffer, sizeof(buffer)) : -1;

	reactor.stop();
	thread.join();
	assertTrue (ended);
	assertTrue (n == 0);
}


void SocketReactorTest::testConcurrentHandlerRemoval()
{
	// This test specifically exercises the NotificationCenter deadlock fix
	// by having handlers call removeEventHandler while holding Observer mutex,
	// while other threads are adding/removing handlers concurrently

	SocketAddress ssa;
	ServerSocket ss(ssa);
	ScopedSocketReactor reactor;

	SocketAddress sa("127.0.0.1", ss.address().port());
	std::vector<StreamSocket> sockets;
	std::vector<StreamSocket> accepted;

	// Create multiple socket connections
	const int numSockets = 4;
	for (int i = 0; i < numSockets; ++i)
	{
		sockets.push_back(StreamSocket(sa));
		accepted.push_back(ss.acceptConnection());
	}

	std::atomic<int> callCount(0);
	std::vector<ConcurrentRemovalHandler*> handlers;

	// Create handlers for all sockets
	for (auto& sock : accepted)
	{
		handlers.push_back(new ConcurrentRemovalHandler(sock, *reactor, callCount));
	}

	// Thread that continuously adds/removes handlers
	std::atomic<bool> stop(false);
	std::atomic<int> completedIterations(0);
	const int targetIterations = 20;

	Thread modifyThread;
	modifyThread.startFunc([&]() {
		for (int i = 0; i < targetIterations && !stop; ++i)
		{
			// Try to add/remove handlers concurrently with notifications
			for (auto& sock : accepted)
			{
				if (stop) break;
				NObserver<SocketReactorTest, ReadableNotification> obs(*this, &SocketReactorTest::onReadable);
				try {
					reactor->addEventHandler(sock, obs);
					Thread::sleep(1);
					reactor->removeEventHandler(sock, obs);
				} catch (...) {
					// Socket might be removed by handler, that's okay
				}
			}
			++completedIterations;
		}
	});

	// Send data to trigger notifications while polling for completion
	auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
	int dataSent = 0;

	while (completedIterations < targetIterations)
	{
		if (std::chrono::steady_clock::now() >= deadline)
			break;

		// Send some data to trigger notifications
		if (dataSent < 5)
		{
			for (auto& sock : sockets)
			{
				std::string data = "test";
				try {
					sock.sendBytes(data.data(), static_cast<int>(data.size()));
				} catch (...) {}
			}
			++dataSent;
		}
		Thread::sleep(50);
	}

	bool timedOut = (completedIterations < targetIterations);

	// Always cleanup - must happen before fail() which throws
	stop = true;
	modifyThread.join();

	reactor->stop();

	for (auto* handler : handlers)
		delete handler;

	// ScopedSocketReactor automatically stops and joins on destruction

	if (timedOut)
		failmsg("Deadlock detected: concurrent handler removal test timed out");

	// Verify handlers were called
	assertTrue(callCount > 0);
}


void SocketReactorTest::testUnregisterAfterSocketMovedOut()
{
	SocketReactor reactor;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	{
		auto pAcceptor = std::make_unique<SocketMovingSubclass<SocketAcceptor<EchoServiceHandler>>>(ss, reactor);
		const Socket moved = pAcceptor->takeSocket();
		assertTrue (reactor.has(moved));
		pAcceptor.reset();
		assertTrue (!reactor.has(moved));
	}
	{
		auto pAcceptor = std::make_unique<SocketMovingSubclass<ParallelSocketAcceptor<EchoServiceHandler, SocketReactor>>>(ss, reactor, 1);
		const Socket moved = pAcceptor->takeSocket();
		assertTrue (reactor.has(moved));
		pAcceptor.reset();
		assertTrue (!reactor.has(moved));
	}
	{
		auto pConnector = std::make_unique<SocketMovingSubclass<SocketConnector<ClientServiceHandler>>>(ss.address(), reactor);
		const Socket moved = pConnector->takeSocket();
		assertTrue (reactor.has(moved));
		pConnector.reset();
		assertTrue (!reactor.has(moved));
	}
}


void SocketReactorTest::testRegisterAgainAfterSocketMovedOut()
{
	SocketReactor reactor;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	{
		auto pAcceptor = std::make_unique<SocketMovingSubclass<SocketAcceptor<EchoServiceHandler>>>(ss, reactor);
		const Socket moved = pAcceptor->takeSocket();
		pAcceptor->registerAcceptor(reactor);
		assertTrue (reactor.has(moved));
		pAcceptor.reset();
		assertTrue (!reactor.has(moved));
	}
	{
		auto pAcceptor = std::make_unique<SocketMovingSubclass<ParallelSocketAcceptor<EchoServiceHandler, SocketReactor>>>(ss, reactor, 1);
		const Socket moved = pAcceptor->takeSocket();
		pAcceptor->registerAcceptor(reactor);
		assertTrue (reactor.has(moved));
		pAcceptor.reset();
		assertTrue (!reactor.has(moved));
	}
	{
		auto pConnector = std::make_unique<SocketMovingSubclass<SocketConnector<ClientServiceHandler>>>(ss.address(), reactor);
		const Socket moved = pConnector->takeSocket();
		pConnector->registerConnector(reactor);
		assertTrue (reactor.has(moved));
		pConnector.reset();
		assertTrue (!reactor.has(moved));
	}
}


void SocketReactorTest::testAcceptNotificationAfterUnregister()
{
	const Poco::Timespan RECEIVE_TIMEOUT(5, 0);
	const std::string message("hello");
	{
		ServerSocket ss(SocketAddress("127.0.0.1", 0));
		SocketReactor reactor;
		SocketAcceptor<EchoOnceServiceHandler> acceptor(ss, reactor);
		StreamSocket client(ss.address());
		acceptor.unregisterAcceptor();
		acceptor.onAccept(new ReadableNotification(&reactor));
		Thread thread;
		thread.start(reactor);
		const std::string reply = exchangeEcho(client, message, RECEIVE_TIMEOUT);
		reactor.stop();
		thread.join();
		assertEqual (message, reply);
	}
	{
		// The handler runs on the acceptor's own reactor thread.
		ServerSocket ss(SocketAddress("127.0.0.1", 0));
		SocketReactor reactor;
		ParallelSocketAcceptor<EchoOnceServiceHandler, SocketReactor> acceptor(ss, reactor, 1);
		StreamSocket client(ss.address());
		acceptor.unregisterAcceptor();
		acceptor.onAccept(new ReadableNotification(&reactor));
		const std::string reply = exchangeEcho(client, message, RECEIVE_TIMEOUT);
		assertEqual (message, reply);
	}
}


void SocketReactorTest::testConnectorErrorAfterSocketMovedOut()
{
	const Poco::Timespan CONNECT_ERROR_TIMEOUT(10, 0);

	// A closed port refuses the connection.
	SocketAddress closedAddress;
	{
		const ServerSocket closed(SocketAddress("127.0.0.1", 0));
		closedAddress = closed.address();
	}
	SocketReactor reactor;
	MovedSocketErrorConnector connector(closedAddress, reactor);
	Thread thread;
	thread.start(reactor);
	const bool reported = connector.waitForError(CONNECT_ERROR_TIMEOUT);
	reactor.stop();
	thread.join();
	assertTrue (reported);
	assertEqual (POCO_ECONNREFUSED, connector.errorCode());
}


void SocketReactorTest::testAcceptAfterSocketMovedOut()
{
	const Poco::Timespan RECEIVE_TIMEOUT(5, 0);
	const std::string message("hello");
	{
		ServerSocket ss(SocketAddress("127.0.0.1", 0));
		SocketReactor reactor;
		SocketMovingSubclass<SocketAcceptor<EchoOnceServiceHandler>> acceptor(ss, reactor);
		const Socket moved = acceptor.takeSocket();
		Thread thread;
		thread.start(reactor);
		const std::string reply = receiveEcho(ss.address(), message, RECEIVE_TIMEOUT);
		reactor.stop();
		thread.join();
		assertEqual (message, reply);
	}
	{
		ServerSocket ss(SocketAddress("127.0.0.1", 0));
		SocketReactor reactor;
		SocketMovingSubclass<ParallelSocketAcceptor<EchoOnceServiceHandler, SocketReactor>> acceptor(ss, reactor, 1);
		const Socket moved = acceptor.takeSocket();
		Thread thread;
		thread.start(reactor);
		const std::string reply = receiveEcho(ss.address(), message, RECEIVE_TIMEOUT);
		reactor.stop();
		thread.join();
		assertEqual (message, reply);
	}
}


void SocketReactorTest::testConnectorReleasesSocketAfterConnect()
{
	const Poco::Timespan CONNECT_TIMEOUT(10, 0);
	const Poco::Timespan RECEIVE_TIMEOUT(5, 0);

	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	SocketReactor reactor;
	SocketReleasingConnector connector(ss.address(), reactor);
	Thread thread;
	thread.start(reactor);
	StreamSocket accepted = ss.acceptConnection();
	accepted.setReceiveTimeout(RECEIVE_TIMEOUT);
	const bool connected = connector.waitForConnect(CONNECT_TIMEOUT);
	int received = -1;
	if (connected)
	{
		char byte = 0;
		try
		{
			received = accepted.receiveBytes(&byte, 1);
		}
		catch (const TimeoutException&)
		{
		}
	}
	reactor.stop();
	thread.join();
	assertTrue (connected);
	assertEqual (0, received);
}


void SocketReactorTest::testSocketAddedToIdleReactorIsPolled()
{
	ReadableHandler handler;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	SocketReactor::Params params;
	params.sleep = 60000;
	params.sleepLimit = 60000;
	SocketReactor reactor(params);
	Thread thread;
	thread.start(reactor);

	// The reactor has no socket and sleeps for a minute. The test also passes
	// when the reactor has not started its sleep yet.
	StreamSocket sock(ss.address());
	StreamSocket accepted = ss.acceptConnection();
	sock.sendBytes("x", 1);
	reactor.addEventHandler(accepted, NObserver<ReadableHandler, ReadableNotification>(handler, &ReadableHandler::onReadable));
	const bool readable = handler.waitReadable(Poco::Timespan(10, 0));

	reactor.stop();
	thread.join();
	assertTrue (readable);
}


void SocketReactorTest::testSocketAddedToPollingReactorIsPolled()
{
	TimeoutCounter counter;
	ReadableHandler handler;
	ServerSocket ss(SocketAddress("127.0.0.1", 0));
	StreamSocket idle(ss.address());
	StreamSocket idleAccepted = ss.acceptConnection();
	SocketReactor reactor(Poco::Timespan(60, 0));
	reactor.addEventHandler(idleAccepted, NObserver<TimeoutCounter, ReadableNotification>(counter, &TimeoutCounter::onReadable));
	reactor.addEventHandler(idleAccepted, NObserver<TimeoutCounter, TimeoutNotification>(counter, &TimeoutCounter::onTimeout));
	Thread thread;
	thread.start(reactor);

	// The reactor polls the idle socket for a minute. The test also passes
	// when the reactor has not started its poll yet.
	StreamSocket sock(ss.address());
	StreamSocket accepted = ss.acceptConnection();
	sock.sendBytes("x", 1);
	reactor.addEventHandler(accepted, NObserver<ReadableHandler, ReadableNotification>(handler, &ReadableHandler::onReadable));
	const bool readable = handler.waitReadable(Poco::Timespan(10, 0));
	const int timeouts = counter.timeouts();

	reactor.stop();
	thread.join();
	assertTrue (readable);
	assertEqual (0, timeouts);
}


void SocketReactorTest::testAcceptDispatchesNoTimeout()
{
	using ParallelAcceptor = ParallelSocketAcceptor<DummyServiceHandler, SocketReactor>;

	assertFalse (timeoutAfterAccept<SocketAcceptor<DummyServiceHandler>>());
	assertFalse (timeoutAfterAccept<ParallelAcceptor>());
}


void SocketReactorTest::testHTTPObserverAssignmentKeepsName()
{
	using TestHTTPObserver = Poco::Net::HTTPObserver<ReadableHandler, ReadableNotification>;

	auto pHandler = std::make_shared<ReadableHandler>();
	TestHTTPObserver named(pHandler, &ReadableHandler::onReadable);
	named.setName("named observer");
	TestHTTPObserver copyAssigned(pHandler, &ReadableHandler::onReadable);
	copyAssigned = named;
	assertEqual ("named observer", copyAssigned.getName());
	assertTrue (copyAssigned.equals(named));
}


void SocketReactorTest::testHTTPObserverConcurrentCalls()
{
	using Poco::AsyncNotificationCenter;

	struct Handler
		/// Counts its calls, and the calls during which another call runs.
	{
		void onNotification(const Poco::AutoPtr<Poco::Notification>&)
		{
			++calls;
			if (CppUnit::waitForCondition([this] { return calls == 2; }, 5000)) ++concurrentCalls;
		}

		std::atomic<int> calls {0};
		std::atomic<int> concurrentCalls {0};
	};

	auto pHandler = std::make_shared<Handler>();
	AsyncNotificationCenter nc(AsyncNotificationCenter::AsyncMode::NOTIFY, 2, AsyncNotificationCenter::DispatchMode::PARALLEL);
	nc.addObserver(Poco::Net::HTTPObserver<Handler, Poco::Notification>(pHandler, &Handler::onNotification));
	nc.postNotification(new Poco::Notification);
	nc.postNotification(new Poco::Notification);
	assertTrue (CppUnit::waitForCondition([&] { return pHandler->concurrentCalls == 2; }, 10000));
}


void SocketReactorTest::onReadable(const Poco::AutoPtr<Poco::Net::ReadableNotification>& pNf)
{
}


void SocketReactorTest::onWritable(const Poco::AutoPtr<Poco::Net::WritableNotification>& pNf)
{
}


void SocketReactorTest::setUp()
{
	ClientServiceHandler::setCloseOnTimeout(false);
}


void SocketReactorTest::tearDown()
{
}


CppUnit::Test* SocketReactorTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("SocketReactorTest");

	CppUnit_addTest(pSuite, SocketReactorTest, testSocketReactor);
	CppUnit_addTest(pSuite, SocketReactorTest, testSetSocketReactor);
	CppUnit_addTest(pSuite, SocketReactorTest, testParallelSocketReactor);
	CppUnit_addTest(pSuite, SocketReactorTest, testRunningParallelReactorSubclass);
	CppUnit_addTest(pSuite, SocketReactorTest, testSocketConnectorFail);
	CppUnit_addTest(pSuite, SocketReactorTest, testSocketConnectorTimeout);
	CppUnit_addTest(pSuite, SocketReactorTest, testDataCollection);
	CppUnit_addTest(pSuite, SocketReactorTest, testSocketConnectorDeadlock);
	CppUnit_addTest(pSuite, SocketReactorTest, testSocketReactorWakeup);
	CppUnit_addTest(pSuite, SocketReactorTest, testSocketReactorRemove);
	CppUnit_addTest(pSuite, SocketReactorTest, testRemoveHandlerAfterClose);
	CppUnit_addTest(pSuite, SocketReactorTest, testRemoveHandlerAfterReopen);
	CppUnit_addTest(pSuite, SocketReactorTest, testHandlersBelongToSocket);
	CppUnit_addTest(pSuite, SocketReactorTest, testRemoveHandlerOfSocketWithSharedDescriptor);
	CppUnit_addTest(pSuite, SocketReactorTest, testHandlerClosesSocket);
	CppUnit_addTest(pSuite, SocketReactorTest, testRemoveHandlersInTwoThreads);
	CppUnit_addTest(pSuite, SocketReactorTest, testRemoveSameHandlerInTwoThreads);
	CppUnit_addTest(pSuite, SocketReactorTest, testAddHandlerWhileOthersAreRemoved);
	CppUnit_addTest(pSuite, SocketReactorTest, testRemoveHandlerOfUnpolledSocket);
	CppUnit_addTest(pSuite, SocketReactorTest, testPausedSocketDoesNotEndPoll);
	CppUnit_addTest(pSuite, SocketReactorTest, testFailedRegistration);
	CppUnit_addTest(pSuite, SocketReactorTest, testDestructorWaitsForHandlers);
	CppUnit_addTest(pSuite, SocketReactorTest, testSocketWithoutImpl);
	CppUnit_addTest(pSuite, SocketReactorTest, testSocketReactorClose);
	CppUnit_addTest(pSuite, SocketReactorTest, testConcurrentHandlerRemoval);
	CppUnit_addTest(pSuite, SocketReactorTest, testUnregisterAfterSocketMovedOut);
	CppUnit_addTest(pSuite, SocketReactorTest, testRegisterAgainAfterSocketMovedOut);
	CppUnit_addTest(pSuite, SocketReactorTest, testAcceptNotificationAfterUnregister);
	CppUnit_addTest(pSuite, SocketReactorTest, testConnectorErrorAfterSocketMovedOut);
	CppUnit_addTest(pSuite, SocketReactorTest, testAcceptAfterSocketMovedOut);
	CppUnit_addTest(pSuite, SocketReactorTest, testConnectorReleasesSocketAfterConnect);
	CppUnit_addTest(pSuite, SocketReactorTest, testSocketAddedToIdleReactorIsPolled);
#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_POLL)
	// The select() implementation of PollSet polls an added socket from its next poll.
	CppUnit_addTest(pSuite, SocketReactorTest, testSocketAddedToPollingReactorIsPolled);
#endif
	CppUnit_addTest(pSuite, SocketReactorTest, testAcceptDispatchesNoTimeout);
	CppUnit_addTest(pSuite, SocketReactorTest, testHTTPObserverAssignmentKeepsName);
	CppUnit_addTest(pSuite, SocketReactorTest, testHTTPObserverConcurrentCalls);

	return pSuite;
}
