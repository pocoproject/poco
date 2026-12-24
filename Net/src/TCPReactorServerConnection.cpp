#include "Poco/Net/TCPReactorServerConnection.h"
#include "Poco/Net/HTTPObserver.h"
#include "Poco/ErrorHandler.h"
#include "Poco/Format.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketDefs.h"
#include "Poco/Net/SocketNotification.h"
#include "Poco/Bugcheck.h"
#include "Poco/Exception.h"
#include "Poco/FileStream.h"
#include "Poco/Logger.h"
#include "Poco/Timespan.h"
#include "Poco/Types.h"
#include <algorithm>
#include <chrono>
#include <exception>
#include <iterator>
#include <limits>
#include <memory>
#include <utility>

namespace Poco::Net {


constexpr int BUFFER_SIZE = 4096;

// By default, a non-blocking connection is read up to this many times for one
// readable event, so that one that keeps sending does not keep the others waiting.
constexpr int MAX_READS_PER_EVENT = 16;

// Kept output is held in blocks of at most this size; while output is kept,
// send() tries the socket once per block, which keeps the queue short for a
// client that reads.
constexpr std::size_t OUTPUT_BLOCK_SIZE = 64*1024;

// One call sends at most this much of a file, so that a client that takes a
// large file as fast as it is read does not keep the other connections waiting.
constexpr std::streamsize MAX_FILE_SEND = 4*1024*1024;

// Reads made on an error to take what had arrived before it. The number only
// keeps a peer that is still there and sending from holding up the close.
constexpr int MAX_READS_ON_ERROR = 4096;

// The time a client has after the last response: without sending anything, and in all.
constexpr std::chrono::seconds DISCARD_TIMEOUT {5};
constexpr std::chrono::seconds MAX_DISCARD_TIME {30};

constexpr const char* EARLIER_SEND_FAILED = "an earlier send on the connection failed";
constexpr const char* SEND_TIMED_OUT = "the socket took no output within the send timeout";
constexpr const char* INPUT_TIMED_OUT = "the awaited input did not arrive within the input timeout";
constexpr const char* CLOSE_TIMED_OUT = "the client did not close the connection after the last response";


namespace
{
	[[nodiscard]] bool peerHasLeft(const Poco::Exception& exc)
	{
		return dynamic_cast<const Poco::Net::ConnectionResetException*>(&exc) != nullptr
			|| dynamic_cast<const Poco::Net::ConnectionAbortedException*>(&exc) != nullptr
			|| (dynamic_cast<const Poco::Net::NetException*>(&exc) != nullptr && exc.code() == POCO_ENOTCONN)
#if defined(POCO_OS_FAMILY_UNIX)
			|| (dynamic_cast<const Poco::IOException*>(&exc) != nullptr && exc.code() == EPIPE)
#endif
			|| dynamic_cast<const Poco::TimeoutException*>(&exc) != nullptr;
	}


	// Why a connection is closed is logged without touching the connection,
	// which may be gone by then. A peer that resets, aborts or has left
	// (ENOTCONN, EPIPE), or a timeout from a stalled peer, is routine on a busy
	// server and logged at debug; anything else stays at error, so that alerting
	// can rely on it. Without a failed socket operation, the same exceptions come
	// from the application.
	void logClosed(std::exception_ptr pException, const char* pWhat, bool socketFailed)
	{
		try
		{
			const std::string what(pWhat);
			Poco::Logger& log = Poco::Logger::get("Poco.Net.TCPReactorServer");
			try
			{
				std::rethrow_exception(std::move(pException));
			}
			catch (const Poco::Exception& exc)
			{
				if (socketFailed && peerHasLeft(exc))
				{
					if (log.debug()) log.debug("%s: %s", what, exc.displayText());
				}
				else
					log.error("%s: %s", what, exc.displayText());
			}
			catch (const std::exception& exc)
			{
				log.error("%s: %s", what, std::string(exc.what()));
			}
			catch (...)
			{
				log.error("%s: unknown error", what);
			}
		}
		catch (...) {}
	}


	// Returns the number of bytes in the send buffer that the peer has not acknowledged,
	// or 0 if that is not known. Only Linux needs it: there a socket is writable only when
	// a third of its send buffer is free, which hides a peer that reads slowly.
	[[nodiscard]] int queuedOutput([[maybe_unused]] const StreamSocket& socket)
	{
		int size = 0;
#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_ANDROID
		if (::ioctl(socket.impl()->sockfd(), TIOCOUTQ, &size) != 0) return 0;
#endif
		return size;
	}
}


void TCPReactorServerConnection::ConnectionWatch::add(const std::shared_ptr<TCPReactorServerConnection>& pConnection)
{
	std::lock_guard<std::mutex> lock(_mutex);
	_added.push_back(pConnection);
}


void TCPReactorServerConnection::ConnectionWatch::check()
{
	const Poco::Clock now;
	if (now - _lastCheck < CHECK_INTERVAL) return;
	_lastCheck = now;
	try
	{
		{
			std::lock_guard<std::mutex> lock(_mutex);
			std::ranges::move(_added, std::back_inserter(_connections));
			_added.clear();
		}
		// A close callback that opens a connection adds it to _added only.
		std::erase_if(_connections, [](const std::weak_ptr<TCPReactorServerConnection>& pWatched)
		{
			const std::shared_ptr<TCPReactorServerConnection> pConnection = pWatched.lock();
			if (pConnection == nullptr) return true;
			pConnection->closeAtLimit();
			return pConnection->_closed.load();
		});
	}
	catch (...)
	{
		// The reactor would close every connection for it.
		Poco::ErrorHandler::handle(std::current_exception());
	}
}


TCPReactorServerConnection::TCPReactorServerConnection(StreamSocket socket, SocketReactor& reactor)
	: _reactor(reactor), _socket(socket), _maxReadsPerEvent(MAX_READS_PER_EVENT)
{
	_buf.reserve(BUFFER_SIZE);
}

TCPReactorServerConnection::~TCPReactorServerConnection() = default;


template <typename N>
void TCPReactorServerConnection::addObserver(void (TCPReactorServerConnection::*handler)(const AutoPtr<N>&))
{
	_reactor.addEventHandler(_socket, HTTPObserver<TCPReactorServerConnection, N>(shared_from_this(), handler));
}


template <typename N>
void TCPReactorServerConnection::removeObserver(void (TCPReactorServerConnection::*handler)(const AutoPtr<N>&))
{
	_reactor.removeEventHandler(_socket, HTTPObserver<TCPReactorServerConnection, N>(shared_from_this(), handler));
}


void TCPReactorServerConnection::initialize()
{
	// handleClose() waits for this lock and then removes all observers.
	std::lock_guard<std::mutex> lock(_bufferMutex);
	// The accept callback can have closed the connection.
	if (_closed) return;
	// ShutdownNotification is dispatched when the reactor stops; without it
	// the connection (and its socket) outlives the reactor's run loop.
	addObserver(&TCPReactorServerConnection::onShutdown);
	// A connection watch is checked by its owner when the reactor is idle.
	if (_pConnectionWatch == nullptr) addObserver(&TCPReactorServerConnection::onTimeout);
	// Without a registered ErrorNotification observer the reactor's error
	// dispatch is dropped by the NotificationCenter, so socket errors would
	// surface only when a later read fails.
	addObserver(&TCPReactorServerConnection::onError);
	addObserver(&TCPReactorServerConnection::onRead);
	if (_pConnectionWatch != nullptr) _pConnectionWatch->add(shared_from_this());
}

void TCPReactorServerConnection::onRead(const AutoPtr<ReadableNotification>& pNf)
{
	// On a peer reset receiveBytes THROWS (ConnectionResetException), and the
	// read callback runs the HTTP handler, which can throw too (a send
	// timeout, a handler error). An exception escaping onRead would be
	// swallowed by the reactor's per-socket catch and route to the
	// ErrorHandler WITHOUT ever running handleClose(): the connection object
	// and its fd leak, and because the dead fd keeps polling readable, the
	// reactor re-dispatches onRead forever and busy-spins. So contain every
	// failure here and always close the connection on error; callCallback()
	// does so for an exception of the receive callback.
	try
	{
		if (closedByConnectionWatch()) return;
		if (_socket.getBlocking())
		{
			// One read per event: a second one could wait for data that is
			// not there, and the reactor with it. What a TLS socket holds
			// is not signalled again, so it is read now; that read does
			// not wait.
			while (readSome(CallbackError::SEND_KEPT_OUTPUT) == READ_DATA && socketHoldsData())
			{
			}
		}
		else
		{
			int reads = 0;
			ReadResult result;
			while ((result = readSome(CallbackError::SEND_KEPT_OUTPUT)) == READ_DATA)
			{
				// What is left on the network after the last read allowed is
				// signalled again. What a TLS socket holds is not, so that
				// has to be read now.
				if (++reads >= _maxReadsPerEvent && !socketHoldsData()) break;
			}
			// Parts of a TLS record do not reach the callback, and make the socket
			// readable for each check. The first ones can have arrived in time.
			if (result == READ_NOTHING && passedLimit() != nullptr)
			{
				if (_inputOverdue) closeAtLimit();
				else _inputOverdue = true;
			}
		}
	}
	catch (...)
	{
		closeFailed(std::current_exception(), true);
	}
}

void TCPReactorServerConnection::onWritable(const AutoPtr<WritableNotification>& pNf)
{
	if (_closed) return;

	try
	{
		// The observers hold the connection; pThis keeps it for
		// the callbacks, which may close it.
		const TcpReactorConnectionPtr pThis = shared_from_this();
		if (closedByConnectionWatch()) return;
		sendKeptOutput();
		if (!_output.empty()) return;
		poco_assert_dbg (_pendingOutputSize == 0);
		if (_shutdownAfterOutput)
		{
			_shutdownAfterOutput = false;
			shutdownSending();
		}
		else if (_outputSentPending)
		{
			_outputSentPending = false;
			if (!_outputFailed && callCallback(_outputSentCallback, pThis, CallbackError::SEND_KEPT_OUTPUT) == READ_CLOSED) return;
			// The callback sent the next part.
			if (_outputSentPending) return;
		}
		if (_suspended)
		{
			_suspended = false;
			if (!_buf.empty() && callCallback(_rcvCallback, pThis, CallbackError::SEND_KEPT_OUTPUT) == READ_CLOSED) return;
		}
		// The rest waits for the next event, so that the other connections are served.
		const Poco::UInt64 limit = static_cast<Poco::UInt64>(_maxReadsPerEvent)*BUFFER_SIZE;
		Poco::UInt64 passedOn = 0;
		// One part at a time: appending all of them would make the callback
		// move the whole rest of the buffer with each request it takes out.
		while (!_received.empty() && !_suspended && passedOn < limit)
		{
			passedOn += _received.front().size();
			_buf += _received.front();
			_receivedSize -= _received.front().size();
			_received.pop_front();
			if (callCallback(_rcvCallback, pThis, CallbackError::SEND_KEPT_OUTPUT) == READ_CLOSED) return;
		}
		if (!_output.empty() || _outputSentPending || _suspended) return;
		if (!_received.empty())
		{
			// The send timeout applies until the next event passes on more.
			expectWritable();
			return;
		}
		removeWritableObserver();
		// The end of input left no readable observer that would close the connection.
		if (_inputEnded) handleClose();
	}
	catch (...)
	{
		closeFailed(std::current_exception(), true);
	}
}


void TCPReactorServerConnection::closeFailed(std::exception_ptr pException, bool socketFailed) noexcept
{
	// Close FIRST: the leak/hot-spin fix must run even if logging throws.
	// handleClose() may already have destroyed this, so what follows
	// touches only the exception, never a member.
	try
	{
		handleClose();
	}
	catch (...)
	{
		Poco::ErrorHandler::handle(std::current_exception());
	}
	logClosed(std::move(pException), "connection closed", socketFailed);
}


bool TCPReactorServerConnection::socketFailed() const
{
	return _outputFailed || _addressFailed || _closed;
}


void TCPReactorServerConnection::onError(const AutoPtr<ErrorNotification>& pNf)
{
	// A throw would abort the reactor's notification loop for the remaining
	// connections. The payload is deliberately not reported: the POLL_ERROR
	// dispatch carries none (code 0, empty description), and on the exception
	// paths SocketReactor::run() has already passed the exception itself to
	// the ErrorHandler.
	try
	{
		if (closedByConnectionWatch()) return;
		// What the peer sent before it closed or was lost is still there to
		// be read. Where the poll reports a hang-up as an error, it comes
		// together with the last of the data. A blocking socket is read
		// only for what has arrived, so that no read waits.
		if (!_closed)
		{
			// available() of a TLS socket counts only what is decrypted, and a
			// blocking read waits for the rest of a record.
			if (_socket.secure()) _socket.setBlocking(false);
			const bool blocking = _socket.getBlocking();
			for (int reads = 0; reads < MAX_READS_ON_ERROR; ++reads)
			{
				if (blocking && _socket.available() <= 0) break;
				if (readSome(CallbackError::CLOSE) != READ_DATA) break;
			}
		}
	}
	catch (...)
	{
		logClosed(std::current_exception(), "connection closed", true);
	}
	try
	{
		handleClose();
	}
	catch (...) {}
}

void TCPReactorServerConnection::onShutdown(const AutoPtr<ShutdownNotification>& pNf)
{
	// A throw here would abort the reactor's shutdown broadcast, leaving the
	// remaining connections open.
	try
	{
		handleClose();
	}
	catch (...) {}
}


void TCPReactorServerConnection::onTimeout(const AutoPtr<TimeoutNotification>& pNf)
{
	closeAtLimit();
}


TCPReactorServerConnection::ReadResult TCPReactorServerConnection::readSome(CallbackError callbackError)
{
	// Held during the read, so that a holder that closes the connection can read the socket afterwards.
	std::unique_lock<std::mutex> lock(_bufferMutex, std::defer_lock);
	if (_bufferState.load(std::memory_order_acquire) == BufferState::HELD) lock.lock();
	// A protocol upgrade can have taken the socket over.
	if (_closed) return READ_CLOSED;
	char tmp[BUFFER_SIZE];
	const int n = _socket.receiveBytes(tmp, sizeof(tmp));
	if (n < 0 && !_socket.getBlocking())
	{
		// Nothing to read at the moment. For a TLS socket that also stands
		// for a handshake or a record of which more has to arrive.
		return READ_NOTHING;
	}
	if (n <= 0)
	{
		// 0 = orderly EOF; blocking receiveBytes does not return < 0.
		if (lock.owns_lock()) lock.unlock();
		return endOfInput();
	}
	const std::string_view data(tmp, static_cast<std::size_t>(n));
	const BufferState state = _bufferState.load(std::memory_order_acquire);
	if (state == BufferState::HELD) return keepApart(data, lock);
	if (lock.owns_lock()) lock.unlock();
	const bool discarding = (state == BufferState::DISCARD);
	if (discarding)
	{
		_discarded += data.size();
		restartInputTime();
	}
	// While suspended, and until what was received then has been passed on,
	// what is read is kept apart from the buffer.
	const bool holding = !discarding && (_suspended || !_received.empty());
	const std::size_t pending = discarding ? _discarded : _buf.size() + _receivedSize + data.size();
	// The buffer is only reclaimed once a request is complete, so a peer
	// that never completes one could otherwise grow it without bound.
	// A peer that keeps sending after closeAfterResponse() would otherwise
	// keep the connection open.
	if (_maxPendingRequestSize > 0 && pending > _maxPendingRequestSize) return closeAtRequestLimit(discarding, holding);
	if (discarding) return READ_DATA;
	if (holding)
	{
		appendReceived(data);
		return READ_DATA;
	}
	_buf += data;
	// Held here, so that a callback that closes the connection does not end
	// its lifetime before _closed is read.
	TcpReactorConnectionPtr pThis = shared_from_this();
	return callCallback(_rcvCallback, pThis, callbackError);
}


TCPReactorServerConnection::ReadResult TCPReactorServerConnection::endOfInput()
{
	if (waitsForWritable())
	{
		// Closed by a writable event. The end of input stays readable,
		// so the readable observer would spin.
		if (!_inputEnded)
		{
			_inputEnded = true;
			removeObserver(&TCPReactorServerConnection::onRead);
		}
		return READ_CLOSED;
	}
	handleClose();
	return READ_CLOSED;
}


TCPReactorServerConnection::ReadResult TCPReactorServerConnection::closeAtRequestLimit(bool discarding, bool holding)
{
	if (discarding)
	{
		Poco::ErrorHandler::handle(NetException(Poco::format(
			"connection closed: more than %z bytes received after the last response", _maxPendingRequestSize)));
	}
	else if (holding)
	{
		Poco::ErrorHandler::handle(NetException(Poco::format(
			"connection closed: more than %z bytes of requests received while the responses are not read", _maxPendingRequestSize)));
	}
	else
	{
		Poco::ErrorHandler::handle(MessageException(
			Poco::format("incomplete request exceeds %z bytes", _maxPendingRequestSize)));
	}
	// Deregistering only removes the handlers; the socket is closed here
	// rather than left to the reactor, which holds a copy of it until
	// its round is over. The local copy outlives handleClose(), which
	// may destroy this, so nothing below touches a member.
	StreamSocket socket = _socket;
	handleClose();
	socket.close();
	return READ_CLOSED;
}


TCPReactorServerConnection::ReadResult TCPReactorServerConnection::callCallback(
	const RecvMessageCallback& callback, const TcpReactorConnectionPtr& pThis, CallbackError callbackError)
{
	try
	{
		callback(pThis);
	}
	catch (...)
	{
		if (callbackError == CallbackError::CLOSE || _output.empty())
		{
			closeFailed(std::current_exception(), socketFailed());
		}
		else closeAfterException(std::current_exception());
		return READ_CLOSED;
	}
	// The connection watch checks before a read: a peer that sends a little for
	// each check would keep the connection open.
	if (_bufferState.load(std::memory_order_acquire) == BufferState::REACTOR && _inputTimeout >= 0) closeAtLimit();
	return _closed ? READ_CLOSED : READ_DATA;
}


TCPReactorServerConnection::ReadResult TCPReactorServerConnection::keepApart(std::string_view data, std::unique_lock<std::mutex>& lock)
{
	// The size of the held buffer is not known here.
	if (_maxPendingRequestSize > 0 && _receivedSize + data.size() > _maxPendingRequestSize)
	{
		_received.clear();
		_receivedSize = 0;
		lock.unlock();
		Poco::ErrorHandler::handle(MessageException(
			Poco::format("data received while a request is handled exceeds %z bytes", _maxPendingRequestSize)));
		// No shutdown: the holder may be writing.
		handleClose();
		return READ_CLOSED;
	}
	appendReceived(data);
	return READ_DATA;
}


void TCPReactorServerConnection::appendReceived(std::string_view data)
{
	if (!_received.empty() && _received.back().size() + data.size() <= BUFFER_SIZE) _received.back() += data;
	else _received.emplace_back(data);
	_receivedSize += data.size();
}


bool TCPReactorServerConnection::socketHoldsData() const
{
	return _socket.secure() && _socket.available() > 0;
}

void TCPReactorServerConnection::handleClose()
{
	if (_closed.exchange(true)) return;
	{
		// Waits for initialize() and for a read of the reactor thread.
		std::lock_guard<std::mutex> lock(_bufferMutex);
	}
	// Only the reactor thread keeps output; other threads find the queue empty.
	if (!_output.empty())
	{
		_output.clear();
		_pendingOutputSize = 0;
		_shutdownAfterOutput = false;
		// A response that ends with the connection must not look complete to the client.
		if (_outputFailed || _bufferState.load(std::memory_order_acquire) == BufferState::DISCARD)
		{
			try
			{
				_socket.setLinger(true, 0);
			}
			catch (const Poco::Exception&)
			{
				// the connection closes gracefully then
			}
		}
	}

	// Removing the observers releases their references to this object.
	const TcpReactorConnectionPtr pThis = shared_from_this();
	// Delays the socket close until the removal is done.
	StreamSocket keepSocket = _socket;
	if (_closeCallback)
	{
		// Unread input would keep the reactor busy while the callback runs in another thread.
		_reactor.remove(keepSocket);
		// The connection has to leave the reactor whatever the callback does.
		try
		{
			// For the close callback, buffer() holds what was received and not taken out of it.
			// A holder owns _buf; in DISCARD state _received is empty.
			if (_bufferState.load(std::memory_order_acquire) == BufferState::REACTOR)
			{
				for (const std::string& part: _received) _buf += part;
			}
			_closeCallback(pThis);
		}
		catch (...)
		{
			Poco::ErrorHandler::handle(std::current_exception());
		}
	}
	// Also removes what the callback has registered.
	_reactor.remove(keepSocket);
}


void TCPReactorServerConnection::closeAfterResponse()
{
	poco_assert (!_socket.secure());

	// A response without a length and its handler may both end the connection.
	if (_bufferState.load(std::memory_order_acquire) == BufferState::DISCARD) return;
	setInputTimeout(DISCARD_TIMEOUT);
	// False while buffer() is held, so that a holder does not write them.
	if (_suspended) _suspended = false;
	if (_outputSentPending) _outputSentPending = false;
	if (_output.empty())
	{
		recordOutputProgress();
		shutdownSending();
	}
	else _shutdownAfterOutput = true;
	// Last: in DISCARD state the reactor thread may close the socket.
	std::lock_guard<std::mutex> lock(_bufferMutex);
	_received.clear();
	_receivedSize = 0;
	_bufferState.store(BufferState::DISCARD, std::memory_order_release);
}


void TCPReactorServerConnection::closeAfterException(std::exception_ptr pException) noexcept
{
	// Evaluated before closeAfterResponse() gives buffer() up.
	const bool failed = socketFailed();
	try
	{
		if (!_closed && !_outputFailed && !_socket.secure())
		{
			closeAfterResponse();
			logClosed(pException, "connection ends", failed);
			return;
		}
	}
	catch (...)
	{
		// The shutdown failed.
	}
	closeFailed(std::move(pException), failed);
}


void TCPReactorServerConnection::shutdownSending()
{
	try
	{
		_socket.shutdownSend();
	}
	catch (const NetException& exc)
	{
		// The sending side is already shut down, for example by a callback that
		// used the socket directly: a repeated shutdown reports ENOTCONN on macOS,
		// other systems return 0. Or the client has reset or aborted the
		// connection; the next read reports the reset and closes the connection.
		const int code = exc.code();
		if (code != POCO_ENOTCONN && code != POCO_ECONNRESET && code != POCO_ECONNABORTED) throw;
	}
	catch (const Poco::InvalidArgumentException& exc)
	{
		// NetBSD reports a shutdown after a reset as EINVAL.
		if (exc.code() != POCO_EINVAL) throw;
	}
}


void TCPReactorServerConnection::suspendUntilWritable()
{
	poco_assert (!_socket.secure());

	if (_closed || _bufferState.load(std::memory_order_acquire) != BufferState::REACTOR || _suspended) return;
	if (_inputEnded && _output.empty() && !_outputSentPending)
	{
		// No readable observer is left that would report the client.
		handleClose();
		return;
	}
	_suspended = true;
	addWritableObserver();
}


SocketAddress TCPReactorServerConnection::peerAddress() const
{
	try
	{
		if (!_peerAddress.has_value()) _peerAddress = _socket.peerAddress();
	}
	catch (...)
	{
		_addressFailed = true;
		throw;
	}
	return *_peerAddress;
}

SocketAddress TCPReactorServerConnection::address() const
{
	try
	{
		if (!_address.has_value()) _address = _socket.address();
	}
	catch (...)
	{
		_addressFailed = true;
		throw;
	}
	return *_address;
}


void TCPReactorServerConnection::holdBuffer()
{
	poco_assert (!_socket.secure());
	poco_assert (!_suspended);
	poco_assert (!hasPendingOutput());
	// A send() that emptied the queue itself leaves the observer registered.
	removeWritableObserver();
	_outputSentPending = false;
	std::lock_guard<std::mutex> lock(_bufferMutex);
	poco_assert (_bufferState.load(std::memory_order_relaxed) == BufferState::REACTOR);
	poco_assert (_received.empty());
	_bufferState.store(BufferState::HELD, std::memory_order_release);
}


bool TCPReactorServerConnection::appendReceivedOrRelease()
{
	std::string part;
	{
		std::unique_lock<std::mutex> lock(_bufferMutex);
		poco_assert (_bufferState.load(std::memory_order_relaxed) == BufferState::HELD);
		if (_received.empty())
		{
			_bufferState.store(BufferState::REACTOR, std::memory_order_release);
			return false;
		}
		// One part at a time, as in onWritable().
		part = std::move(_received.front());
		_received.pop_front();
		_receivedSize -= part.size();
		if (_maxPendingRequestSize > 0 && _buf.size() + part.size() > _maxPendingRequestSize)
		{
			_received.clear();
			_receivedSize = 0;
			lock.unlock();
			Poco::ErrorHandler::handle(MessageException(
				Poco::format("incomplete request exceeds %z bytes", _maxPendingRequestSize)));
			// No close: the reactor thread may be reading.
			try
			{
				_socket.shutdown();
			}
			catch (const Poco::Exception&)
			{
				// The peer has gone.
			}
			handleClose();
			return false;
		}
	}
	// Outside the lock, which the reactor thread takes.
	_buf += part;
	return true;
}


const StreamSocket& TCPReactorServerConnection::socket()
{
	return _socket;
}

std::string& TCPReactorServerConnection::buffer()
{
	return _buf;
}

void TCPReactorServerConnection::setRecvMessageCallback(const RecvMessageCallback& cb)
{
	_rcvCallback = cb;
}

void TCPReactorServerConnection::setCloseCallback(const CloseCallback& cb)
{
	_closeCallback = cb;
}


void TCPReactorServerConnection::setOutputSentCallback(const OutputSentCallback& cb)
{
	_outputSentCallback = cb;
}


void TCPReactorServerConnection::setMaxPendingRequestSize(std::size_t size)
{
	_maxPendingRequestSize = size;
}


void TCPReactorServerConnection::send(std::string_view data)
{
	const bool blocking = _socket.getBlocking();
	checkSendAllowed(blocking);
	if (!blocking && !_output.empty() && !data.empty())
	{
		const DataBlock* pLast = std::get_if<DataBlock>(&_output.back());
		if (pLast == nullptr || pLast->data.size() + data.size() > OUTPUT_BLOCK_SIZE || !fitsOutputLimit(data.size()))
		{
			sendKeptOutput();
		}
		if (!_output.empty() && !fitsOutputLimit(data.size()))
		{
			throw OutputLimitException();
		}
	}
	try
	{
		if (blocking)
		{
			const std::size_t sent = sendNow(data);
			// a blocking send takes everything or throws
			poco_assert (sent == data.size());
			return;
		}
		if (data.empty()) return;
		expectOutputSent();
		if (_output.empty()) data.remove_prefix(sendNow(data));
		if (!data.empty()) keepData(data);
		// The queue has grown since expectOutputSent().
		else if (_outputSentPending) recordOutputProgress();
	}
	catch (...)
	{
		_outputFailed = true;
		throw;
	}
}


void TCPReactorServerConnection::waitForOutputSpace(std::size_t size)
{
	if (_socket.getBlocking()) return;
	checkSendAllowed(false);
	while (!_output.empty() && !fitsOutputLimit(size)) waitAndSendKeptOutput();
}


std::streamsize TCPReactorServerConnection::sendFile(std::unique_ptr<Poco::FileInputStream> pFile, const std::string& path, std::streamsize count)
{
	poco_assert (pFile != nullptr);
	poco_assert (count > 0);

	const bool blocking = _socket.getBlocking();
	checkSendAllowed(blocking);
	try
	{
		if (blocking) return _socket.sendFile(*pFile, 0, count);
		expectOutputSent();
		const bool wasEmpty = _output.empty();
		std::streamsize offset = 0;
		if (wasEmpty)
		{
			const std::streamsize sent = _socket.sendFile(*pFile, 0, std::min(count, MAX_FILE_SEND));
			if (sent > 0 && _outputSentPending) recordOutputProgress();
			// 0: the file ended at its start
			if (sent == 0 || sent == count) return sent;
			if (sent > 0) offset = sent;
		}
		// The size is queried only here: a query before the first send delays the body after the header.
		const auto size = static_cast<std::streamsize>(std::min(static_cast<Poco::UInt64>(count), pFile->size()));
		if (offset >= size) return offset;
		_output.emplace_back(FileRegion{.pFile = std::move(pFile), .path = path, .offset = offset, .remaining = size - offset});
		if (wasEmpty) expectWritable();
		return size;
	}
	catch (...)
	{
		_outputFailed = true;
		throw;
	}
}


void TCPReactorServerConnection::detach()
{
	try
	{
		if (_outputFailed) throw Poco::IOException(EARLIER_SEND_FAILED);
		while (!_output.empty()) waitAndSendKeptOutput();
		_socket.setBlocking(true);
	}
	catch (...)
	{
		handleClose();
		throw;
	}
	handleClose();
}


bool TCPReactorServerConnection::hasPendingOutput() const
{
	return !_output.empty();
}


void TCPReactorServerConnection::setMaxPendingOutputSize(std::size_t size)
{
	_maxPendingOutputSize = size;
}


void TCPReactorServerConnection::setMaxReadsPerEvent(int reads)
{
	poco_assert (reads > 0);

	_maxReadsPerEvent = reads;
}


void TCPReactorServerConnection::setInputTimeout(const Poco::Timespan& timeout)
{
	_inputTimeout = timeout;
	restartInputTime();
}


void TCPReactorServerConnection::restartInputTime()
{
	_inputStart.update();
	_inputOverdue = false;
}


void TCPReactorServerConnection::setConnectionWatch(std::shared_ptr<ConnectionWatch> pWatch)
{
	_pConnectionWatch = std::move(pWatch);
}


bool TCPReactorServerConnection::closedByConnectionWatch()
{
	if (_pConnectionWatch == nullptr) return false;
	_pConnectionWatch->check();
	return _closed;
}


void TCPReactorServerConnection::checkSendAllowed(bool blocking) const
{
	if (_outputFailed) throw Poco::IOException(EARLIER_SEND_FAILED);
	if (blocking)
	{
		// A socket made blocking while output is kept would overtake it.
		poco_assert (_output.empty());
		return;
	}
	if (_closed) throw Poco::IOException("the connection is closed");
	if (_bufferState.load(std::memory_order_relaxed) == BufferState::DISCARD)
	{
		throw Poco::IOException("the connection ends after its response");
	}
	poco_assert (!_socket.secure());
	poco_assert (_bufferState.load(std::memory_order_relaxed) != BufferState::HELD);
}


bool TCPReactorServerConnection::fitsOutputLimit(std::size_t size) const
{
	if (_maxPendingOutputSize == 0) return true;
	return size <= _maxPendingOutputSize && _pendingOutputSize <= _maxPendingOutputSize - size;
}


std::size_t TCPReactorServerConnection::sendNow(std::string_view data)
{
	std::size_t sent = 0;
	while (sent < data.size())
	{
		const int offered = static_cast<int>(std::min<std::size_t>(data.size() - sent, std::numeric_limits<int>::max()));
		const int n = _socket.sendBytes(data.data() + sent, offered);
		if (n > 0) sent += static_cast<std::size_t>(n);
		if (n < offered) break;
	}
	return sent;
}


void TCPReactorServerConnection::keepData(std::string_view data)
{
	const bool wasEmpty = _output.empty();
	while (!data.empty())
	{
		DataBlock* pBlock = _output.empty() ? nullptr : std::get_if<DataBlock>(&_output.back());
		if (pBlock == nullptr || pBlock->data.size() == OUTPUT_BLOCK_SIZE)
		{
			pBlock = &std::get<DataBlock>(_output.emplace_back(DataBlock()));
		}
		const std::size_t n = std::min(data.size(), OUTPUT_BLOCK_SIZE - pBlock->data.size());
		// a block that grows is reallocated once, to its full size
		if (!pBlock->data.empty()) pBlock->data.reserve(OUTPUT_BLOCK_SIZE);
		pBlock->data.append(data.substr(0, n));
		data.remove_prefix(n);
		_pendingOutputSize += n;
	}
	if (wasEmpty) expectWritable();
}


void TCPReactorServerConnection::expectOutputSent()
{
	if (!_outputSentCallback || _outputSentPending) return;
	expectWritable();
	// Last: without the writable observer, a call that is due would keep the connection open.
	_outputSentPending = true;
}


bool TCPReactorServerConnection::waitsForWritable() const
{
	// While buffer() is held, there is no writable observer and _received belongs to the holder.
	return !_output.empty() || _outputSentPending || (_writableObserved && !_suspended && !_received.empty());
}


void TCPReactorServerConnection::expectWritable()
{
	_outputTimeout = _socket.getSendTimeout();
	recordOutputProgress();
	addWritableObserver();
}


void TCPReactorServerConnection::recordOutputProgress()
{
	_lastOutputProgress.update();
	_queuedOutput = queuedOutput(_socket);
}


const char* TCPReactorServerConnection::passedLimit()
{
	// Loaded first: it makes visible what the last owner of buffer() wrote. A holder can still be writing.
	const BufferState state = _bufferState.load(std::memory_order_acquire);
	if (state == BufferState::HELD) return nullptr;
	const Poco::Clock now;
	if (waitsForWritable())
	{
		// Without a send timeout the output never stalls.
		if (_outputTimeout <= 0) return nullptr;
		// A writable socket drains in its next event: time the reactor thread
		// spent elsewhere is no stall.
		const bool timeoutPassed = now - _lastOutputProgress >= _outputTimeout.totalMicroseconds();
		if (queuedOutput(_socket) < _queuedOutput || (timeoutPassed && _socket.poll(Poco::Timespan(0), Socket::SELECT_WRITE)))
		{
			recordOutputProgress();
			return nullptr;
		}
		return timeoutPassed ? SEND_TIMED_OUT : nullptr;
	}
	const bool discarding = (state == BufferState::DISCARD);
	if (discarding && now - _lastOutputProgress >= Poco::Timespan(MAX_DISCARD_TIME).totalMicroseconds()) return CLOSE_TIMED_OUT;
	if (_suspended || _inputTimeout < 0 || now - _inputStart < _inputTimeout.totalMicroseconds()) return nullptr;
	// Data that waits is still read: the reactor thread was busy.
	if (socketHoldsData() || _socket.poll(Poco::Timespan(0), Socket::SELECT_READ)) return nullptr;
	return discarding ? CLOSE_TIMED_OUT : INPUT_TIMED_OUT;
}


void TCPReactorServerConnection::closeAtLimit() noexcept
{
	try
	{
		if (_closed) return;
		const char* pLimit = passedLimit();
		if (pLimit == nullptr) return;
		// A blocking TLS socket would wait for the close message of the client.
		if (_socket.secure()) _socket.setBlocking(false);
		throw Poco::TimeoutException(pLimit);
	}
	catch (...)
	{
		closeFailed(std::current_exception(), true);
	}
}


void TCPReactorServerConnection::waitAndSendKeptOutput()
{
	try
	{
		const Poco::Timespan sendTimeout = _socket.getSendTimeout();
		// without a send timeout the wait has no limit
		while (!_socket.poll(sendTimeout > 0 ? sendTimeout : Poco::Timespan(-1), Socket::SELECT_WRITE))
		{
			if (queuedOutput(_socket) >= _queuedOutput) throw Poco::TimeoutException(SEND_TIMED_OUT);
			recordOutputProgress();
		}
	}
	catch (...)
	{
		_outputFailed = true;
		throw;
	}
	sendKeptOutput();
}


void TCPReactorServerConnection::sendKeptOutput()
{
	try
	{
		while (!_output.empty())
		{
			if (DataBlock* pBlock = std::get_if<DataBlock>(&_output.front()); pBlock != nullptr)
			{
				static_assert(OUTPUT_BLOCK_SIZE <= std::numeric_limits<int>::max(), "the rest of a block must fit an int");
				const int n = _socket.sendBytes(pBlock->data.data() + pBlock->sent, static_cast<int>(pBlock->data.size() - pBlock->sent));
				if (n > 0)
				{
					pBlock->sent += static_cast<std::size_t>(n);
					_pendingOutputSize -= static_cast<std::size_t>(n);
					recordOutputProgress();
				}
				if (pBlock->sent < pBlock->data.size()) return;
			}
			else
			{
				FileRegion& region = std::get<FileRegion>(_output.front());
				const std::streamsize n = _socket.sendFile(*region.pFile, region.offset, std::min(region.remaining, MAX_FILE_SEND));
				if (n == 0) throw Poco::IOException("file truncated while sending", region.path);
				if (n > 0)
				{
					region.offset += n;
					region.remaining -= n;
					recordOutputProgress();
				}
				if (region.remaining > 0) return;
			}
			_output.pop_front();
		}
	}
	catch (...)
	{
		_outputFailed = true;
		throw;
	}
	restartInputTime();
}


void TCPReactorServerConnection::addWritableObserver()
{
	if (_writableObserved) return;
	addObserver(&TCPReactorServerConnection::onWritable);
	_writableObserved = true;
}


void TCPReactorServerConnection::removeWritableObserver()
{
	if (!_writableObserved) return;
	removeObserver(&TCPReactorServerConnection::onWritable);
	_writableObserved = false;
}

} // namespace Poco::Net

