//
// SocketProactor.h
//
// Library: Net
// Package: Sockets
// Module:  SocketProactor
//
// Definition of the SocketProactor class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_SocketProactor_INCLUDED
#define Net_SocketProactor_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/PollSet.h"
#include "Poco/Runnable.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/AutoPtr.h"
#include "Poco/Mutex.h"
#include "Poco/Activity.h"
#include "Poco/Event.h"
#include "Poco/NotificationQueue.h"
#include "Poco/ErrorHandler.h"
#include <unordered_map>
#include <atomic>
#include <functional>
#include <deque>
#include <utility>
#include <memory>
#include <iostream>
#include <system_error>
#include <limits>


POCO_CHECK_MINMAX_MACROS


namespace Poco {


class Thread;


namespace Net {


class Socket;
class Worker;


class Net_API SocketProactor final: public Poco::Runnable
	/// This class implements the proactor pattern.
	/// It may also contain a simple work executor (enabled by default),
	/// which executes submitted workload.
	///
	/// A socket must stay open until its pending operations have completed.
{
public:
	using Buffer = std::vector<std::uint8_t>;
	using Work = std::function<void()>;
	using Callback = std::function<void (const std::error_code& failure, int bytesReceived)>;

	static constexpr int POLL_READ = PollSet::POLL_READ;
	static constexpr int POLL_WRITE = PollSet::POLL_WRITE;
	static constexpr int POLL_ERROR = PollSet::POLL_ERROR;

	static constexpr Timestamp::TimeDiff PERMANENT_COMPLETION_HANDLER = std::numeric_limits<Timestamp::TimeDiff>::max();

	explicit SocketProactor(bool worker = true);
		/// Creates the SocketProactor.

	explicit SocketProactor(const Poco::Timespan& timeout, bool worker = true);
		/// Creates the SocketProactor, using the given timeout.

	SocketProactor(const SocketProactor&) = delete;
	SocketProactor(SocketProactor&&) = delete;
	SocketProactor& operator=(const SocketProactor&) = delete;
	SocketProactor& operator=(SocketProactor&&) = delete;

	~SocketProactor() override;
		/// Destroys the SocketProactor. Waits for a completion handler
		/// that is running; those not yet called are released.

	void addWork(const Work& ch, Timestamp::TimeDiff ms = PERMANENT_COMPLETION_HANDLER);
		/// Adds work to be executed after the next poll() completion.
		/// Function will be called until the specified expiration,
		/// which defaults to immediately, ie. expiration after the
		/// first invocation.

	void addWork(Work&& ch, Timestamp::TimeDiff ms = PERMANENT_COMPLETION_HANDLER, int pos = -1);
		/// Adds work to be executed after the next poll() completion.
		/// Function will be called until the specified expiration,
		/// which defaults to immediately, ie. expiration after the
		/// first invocation.

	void removeWork();
		/// Removes all scheduled work.

	[[nodiscard]] int scheduledWork();
		/// Returns the number of scheduled functions.

	int removeScheduledWork(int count = -1);
		/// Removes the count scheduled functions
		/// from the front of the schedule queue.
		/// Default is removal of all scheduled functions.

	[[nodiscard]] int permanentWork();
		/// Returns the number of permanent functions.

	int removePermanentWork(int count = -1);
		/// Removes the count permanent functions
		/// from the front of the schedule queue.
		/// Default is removal of all functions.

	[[nodiscard]] int poll(int* pHandled = nullptr);
		/// Polls all registered sockets and calls their respective handlers.
		/// If pHandled is not null, after the call it contains the total number
		/// of read/write/error socket handlers called.
		/// Returns the number of completion handlers invoked.

	int runOne();
		/// Runs one handler, scheduled or permanent.
		/// If there are no available handlers, it blocks
		/// until the first handler is encountered and executed.
		/// Returns 1 on successful handler invocation, 0 on
		/// exception.

	void run() override;
		/// Runs the SocketProactor. The reactor will run
		/// until stop() is called (in a separate thread).
		///
		/// Only one thread at a time may call run(). When it has returned
		/// after a stop(), the proactor can be run again. Completion
		/// handlers that have not been called by then stay queued for
		/// the next run().

	void stop();
		/// Stops the SocketProactor.
		///
		/// The proactor will be stopped when the next event
		/// (including a timeout event) occurs. If no run() is
		/// under way, the next one returns without polling. It
		/// waits for a completion handler that is already being
		/// called, and leaves the others in the queue.

	void wakeUp();
		/// Wakes up idle reactor.

	void wait();
		/// Blocks and waits for the scheduled I/O completion
		/// handlers loop to end.

	void setTimeout(const Poco::Timespan& timeout);
		/// Sets the timeout: the longest time that run() sleeps between
		/// two polls while there is nothing to do. After an I/O or work,
		/// that time begins with a millisecond and grows up to the
		/// timeout, in whole milliseconds. With a timeout of less than
		/// a millisecond, run() does not sleep and polls all the time.
		/// A negative timeout counts as zero, also for a poll() without
		/// run(), which returns at once then.
		///
		/// The timeout holds from the next sleep on, which lasts for
		/// all of it unless an I/O or work comes first. wakeUp() ends
		/// a sleep that is under way if run() has been called in a
		/// Poco::Thread.
		///
		/// The default timeout is 250 milliseconds.

	[[nodiscard]] Poco::Timespan getTimeout() const;
		/// Returns the timeout as it was set.

	void addSocket(const Socket& sock, int mode);
		/// Adds the socket to the poll set.

	void updateSocket(const Socket& sock, int mode);
		/// Updates the socket mode in the poll set.

	void removeSocket(const Socket& sock);
		/// Removes the socket from the poll set.

	void addReceiveFrom(Socket sock, Buffer& buf, SocketAddress& addr, Callback&& onCompletion);
		/// Adds the datagram socket and the completion handler to the I/O receive queue.

	void addSendTo(Socket sock, const Buffer& message, const SocketAddress& addr, Callback&& onCompletion);
		/// Adds the datagram socket and the completion handler to the I/O send queue.

	void addSendTo(Socket sock, Buffer&& message, const SocketAddress&& addr, Callback&& onCompletion);
		/// Adds the datagram socket and the completion handler to the I/O send queue.

	void addSend(Socket sock, Buffer* pMessage, SocketAddress* pAddr, Callback&& onCompletion, bool own = false);
		/// Adds the socket and the completion handler to the I/O send queue.
		/// For stream socket, pAddr can be nullptr.
		/// If `own` is true, message and address are deleted after the I/O completion.
		/// Throws an InvalidSocketException if the socket has no SocketImpl; if `own`
		/// is true, message and address are deleted.

	void addReceive(Socket sock, Buffer& buf, Callback&& onCompletion);
		/// Adds the stream socket and the completion handler to the I/O receive queue.

	void addSend(Socket sock, const Buffer& message, Callback&& onCompletion);
		/// Adds the stream socket and the completion handler to the I/O send queue.

	void addSend(Socket sock, Buffer&& message, Callback&& onCompletion);
		/// Adds the stream socket and the completion handler to the I/O send queue.

	[[nodiscard]] bool hasSocketHandlers() const;
		/// Returns true if proactor had at least one I/O completion handler.

	[[nodiscard]] bool has(const Socket& sock) const;
		/// Returns true if socket is registered with this proactor.

	[[nodiscard]] bool isRunning() const;
		/// Returns true if this proactor is running

	[[nodiscard]] bool ioCompletionInProgress() const;
		/// Returns true if there are not executed handlers from last IO.

private:
	void onShutdown();
		/// Called when the SocketProactor is about to terminate.

	int doWork(bool handleOne = false, bool expiredOnly = false);
		/// Runs the scheduled work.
		/// If handleOne is true, only the next scheduled function
		/// is called.
		/// If expiredOnly is true, only expired temporary functions
		/// are called.

	using MutexType = Poco::Mutex;
	using ScopedLock = MutexType::ScopedLock;

	static constexpr long DEFAULT_MAX_TIMEOUT_MS = 250;

	struct Handler
		/// Handler struct holds the scheduled I/O.
		/// At the actual I/O, Buffer and SocketAddress
		/// are used appropriately, and deleted if owned.
		/// Callback is passed to the IOCompletion queue.
	{
		Buffer* _pBuf = nullptr;
		SocketAddress* _pAddr = nullptr;
		Callback _onCompletion = nullptr;
		bool _owner = false;
	};

	class IONotification: public Notification
		/// IONotification object is used to transfer
		/// the I/O completion handlers into the
		/// completion handlers queue.
	{
	public:
		IONotification() = delete;

		IONotification(Callback&& onCompletion, int bytes, const std::error_code& errorCode):
			_onCompletion(std::move(onCompletion)),
			_bytes(bytes),
			_errorCode(errorCode)
			/// Creates the IONotification.
		{
		}

		~IONotification() override = default;

		void call()
			/// Calls the completion handler.
		{
			_onCompletion(_errorCode, _bytes);
		};

	private:
		Callback _onCompletion;
		int _bytes;
		std::error_code _errorCode;
	};

	class IOCompletion
		/// IOCompletion utility class accompanies the
		/// SocketProactor and serves to execute I/O
		/// completion handlers in its own thread.
	{
	public:
		IOCompletion() = delete;

		explicit IOCompletion(int maxTimeout):
			_activity(this, &IOCompletion::run)
			/// Creates IOCompletion.
		{
			start();
		}

		~IOCompletion()
		{
			stop();
			wait();
		}

		void start()
			/// Starts the I/O completion execution.
		{
			_activity.start();
		}

		void stop()
			/// Stops the I/O completion execution.
		{
			_activity.stop();
			_ready.set();
		}

		void abandon();
			/// Stops the I/O completion execution for good and waits
			/// for its end. Calls no other completion handler.

		void wait()
			/// Blocks until I/O execution completely stops.
		{
			_activity.wait();
		}

		void enqueue(Notification::Ptr pNotification)
			/// Enqueues I/O completion.
		{
			_nq.enqueueNotification(std::move(pNotification));
			_ready.set();
		}

		[[nodiscard]] int queueSize() const
		{
			return _nq.size();
		}

	private:
		bool runOne(Notification& nf);
			/// Runs the I/O completion handler, unless the execution
			/// has been abandoned.

		void run();
			/// Continuously runs enqueued completion handlers.

		Activity<IOCompletion> _activity;
		NotificationQueue _nq;
		Event _ready; // set by every enqueue() and stop()
		std::atomic<bool> _abandoned{false};
	};

	using IOHandlerList = std::deque<std::unique_ptr<Handler>>;
	using IOHandlerIt = IOHandlerList::iterator;
	using SubscriberMap = std::unordered_map<poco_socket_t, std::deque<std::unique_ptr<Handler>>>;

	void sleep(bool isAtWork);
		/// Sleep policy implementation.
		/// If there is currently any work being done,
		/// timeout is kept at zero (ie. no timeout),
		/// otherwise, the timeout is incremented and
		///  - trySleep() is called if proactor runs
		///    in a Poco::Thread, which is necessary
		///    for trySleep call to be interruptable
		/// or
		///  - sleep() is called (not interruptable)
		///
		/// The value of _timeout can grow up to
		/// _maxTimeout value. While that is zero,
		/// neither of them is called.

	[[nodiscard]] int error(Socket& sock);
		/// Enqueues the completion handlers and removes
		/// them from the handlers list after the operation
		/// successfully completes.

	void deleteHandler(IOHandlerList& handlers, IOHandlerList::iterator& it);

	template <typename T>
	[[nodiscard]] int errorImpl(Socket& sock, int& err, T& handlerMap, Poco::Mutex& mutex)
		/// err is read from the socket if it is 0, and passed on to the next call.
	{
		Poco::Mutex::ScopedLock l(mutex);
		auto hIt = handlerMap.find(sock.impl()->sockfd());
		if (hIt == handlerMap.end()) return 0;
		if (err == 0) sock.getOption(SOL_SOCKET, SO_ERROR, err);
#if defined(POCO_OS_FAMILY_WINDOWS)
		// Winsock leaves SO_ERROR at 0 when an established connection is reset.
		if (err == 0) err = POCO_ECONNRESET;
#endif
		IOHandlerList& handlers = hIt->second;
		int handled = static_cast<int>(handlers.size());
		auto it = handlers.begin();
		auto end = handlers.end();
		while (it != end)
		{
			enqueueIONotification(std::move((*it)->_onCompletion), 0, err);
			deleteHandler(handlers, it);
			// end iterator is invalidated when the last member
			// is removed, so make sure we don't check for it
			if (handlers.empty()) break;
		}
		handled -= static_cast<int>(handlers.size());
		return handled;
	}

	int send(Socket& sock);
		/// Calls the appropriate output function; enqueues
		/// the accompanying completion handler and removes
		/// it from the handlers list after the operation
		/// successfully completes.

	int receive(Socket& sock);
		/// Calls the appropriate input function; enqueues
		/// the accompanying completion handler and removes
		/// it from the handlers list after the operation
		/// successfully completes.

	void sendTo(SocketImpl& sock, IOHandlerIt& it);
		/// Sends data to the datagram socket and enqueues the
		/// accompanying completion handler.

	void send(SocketImpl& sock, IOHandlerIt& it);
		/// Sends data to the stream socket and enqueues the
		/// accompanying completion handler.

	void receiveFrom(SocketImpl& sock, IOHandlerIt& it, int available);
		/// Reads data from the datagram socket and enqueues the
		/// accompanying completion handler.

	void receive(SocketImpl& sock, IOHandlerIt& it, int available);
		/// Reads data from the stream socket and enqueues the
		/// accompanying completion handler.

	void enqueueIONotification(Callback&& onCompletion, int n, int err);
		/// Enqueues the completion handler into the I/O
		/// completion handler.

	[[nodiscard]] Worker& worker();

	std::atomic<bool> _isRunning;
	std::atomic<unsigned> _stops{0};       // the number of stop() calls
	std::atomic<unsigned> _servedStops{0}; // those of them that have ended a run()
	std::atomic<long> _timeout;          // in milliseconds, see sleep()
	long              _maxTimeout;       // in milliseconds, made from _requestedTimeout
	Poco::Timespan    _requestedTimeout;
	mutable Poco::FastMutex _timeoutMutex; // for the three above
	PollSet           _pollSet;
	Poco::Thread*     _pThread = nullptr;

	SubscriberMap _readHandlers;
	SubscriberMap _writeHandlers;
	IOCompletion  _ioCompletion;
	mutable Poco::Mutex _writeMutex;
	mutable Poco::Mutex _readMutex;

	std::unique_ptr<Worker> _pWorker;
	friend class Worker;
};

//
// inlines
//

inline void SocketProactor::addSocket(const Socket& sock, int mode)
{
	_pollSet.add(sock, mode | PollSet::POLL_ERROR);
}


inline void SocketProactor::updateSocket(const Socket& sock, int mode)
{
	_pollSet.update(sock, mode);
}


inline void SocketProactor::removeSocket(const Socket& sock)
{
	_pollSet.remove(sock);
}


inline void SocketProactor::enqueueIONotification(Callback&& onCompletion, int n, int err)
{
	if (onCompletion != nullptr)
	{
		_ioCompletion.enqueue(new IONotification(
				std::move(onCompletion), n,
				std::error_code(err, std::generic_category())));
	}
}


inline void SocketProactor::IOCompletion::abandon()
{
	_abandoned = true;
	stop();
	// Released only after the last handler has returned. It may use what they hold.
	const std::deque<Notification::Ptr> uncalled = _nq.dequeueAll();
	wait();
}


inline bool SocketProactor::IOCompletion::runOne(Notification& nf)
{
	auto* pIONf = dynamic_cast<IONotification*>(&nf);
	if (pIONf != nullptr && !_abandoned)
	{
		try
		{
			pIONf->call();
			return true;
		}
		catch (Exception& exc)
		{
			ErrorHandler::handle(exc);
		}
		catch (std::exception& exc)
		{
			ErrorHandler::handle(exc);
		}
		catch (...)
		{
			ErrorHandler::handle();
		}
	}
	return false;
}


inline void SocketProactor::IOCompletion::run()
{
	Notification::Ptr pNf;
	while (!_activity.isStopped())
	{
		pNf = _nq.dequeueNotification();
		if (pNf != nullptr) runOne(*pNf);
		else _ready.wait();
	}
}


inline bool SocketProactor::isRunning() const
{
	return _isRunning;
}


} } // namespace Poco::Net


#endif // Net_SocketProactor_INCLUDED
