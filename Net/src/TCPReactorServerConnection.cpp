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
#include "Poco/Logger.h"
#include "Poco/Timespan.h"
#include <exception>
#include <utility>

namespace Poco::Net {


constexpr int BUFFER_SIZE = 4096;

// Output after which canSend() polls the socket. A positive poll leaves at
// least SO_SNDLOWAT (2048 bytes) free on macOS and BSD, so that less than this
// still leaves room for a further small response.
constexpr std::size_t SEND_BUDGET = 1024;

// A non-blocking connection is read up to this many times for one readable
// event, so that one that keeps sending does not keep the others waiting.
constexpr int MAX_READS_PER_EVENT = 16;

// Reads made on an error to take what had arrived before it. The number only
// keeps a peer that is still there and sending from holding up the close.
constexpr int MAX_READS_ON_ERROR = 4096;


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
	// can rely on it.
	void logClosed(std::exception_ptr pException)
	{
		try
		{
			Poco::Logger& log = Poco::Logger::get("Poco.Net.TCPReactorServer");
			try
			{
				std::rethrow_exception(std::move(pException));
			}
			catch (const Poco::Exception& exc)
			{
				if (peerHasLeft(exc))
				{
					if (log.debug()) log.debug("connection closed: %s", exc.displayText());
				}
				else
					log.error("connection closed on error: %s", exc.displayText());
			}
			catch (const std::exception& exc)
			{
				log.error("connection closed on error: %s", std::string(exc.what()));
			}
			catch (...)
			{
				log.error("connection closed on unknown error");
			}
		}
		catch (...) {}
	}
}


TCPReactorServerConnection::TCPReactorServerConnection(StreamSocket socket, SocketReactor& reactor)
	: _reactor(reactor), _socket(socket)
{
	_buf.reserve(BUFFER_SIZE);
}

TCPReactorServerConnection::~TCPReactorServerConnection()
{
}

void TCPReactorServerConnection::initialize()
{
	// ShutdownNotification is dispatched when the reactor stops; without it
	// the connection (and its socket) outlives the reactor's run loop.
	_reactor.addEventHandler(
		_socket,
		HTTPObserver<TCPReactorServerConnection, ShutdownNotification>(
			shared_from_this(), &TCPReactorServerConnection::onShutdown));
	// Without a registered ErrorNotification observer the reactor's error
	// dispatch is dropped by the NotificationCenter, so socket errors would
	// surface only when a later read fails.
	_reactor.addEventHandler(
		_socket,
		HTTPObserver<TCPReactorServerConnection, ErrorNotification>(
			shared_from_this(), &TCPReactorServerConnection::onError));
	// Readable must come last: this may run on the acceptor's thread while
	// the reactor polls, and once the socket is readable an immediately
	// disconnecting client could run handleClose() on the reactor thread
	// before registration completes, leaving a half-registered connection.
	_reactor.addEventHandler(
		_socket,
		HTTPObserver<TCPReactorServerConnection, ReadableNotification>(
			shared_from_this(), &TCPReactorServerConnection::onRead));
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
	// failure here and always close the connection on error.
	try
	{
		if (_socket.getBlocking())
		{
			// One read per event: a second one could wait for data that is
			// not there, and the reactor with it. What a TLS socket holds
			// is not signalled again, so it is read now; that read does
			// not wait.
			while (readSome() == READ_DATA && socketHoldsData())
			{
			}
		}
		else
		{
			int reads = 0;
			while (readSome() == READ_DATA)
			{
				// What is left on the network after the last read allowed is
				// signalled again. What a TLS socket holds is not, so that
				// has to be read now.
				if (++reads >= MAX_READS_PER_EVENT && !socketHoldsData()) break;
			}
		}
	}
	catch (...)
	{
		handleException(std::current_exception());
	}
}

void TCPReactorServerConnection::onWritable(const AutoPtr<WritableNotification>& pNf)
{
	if (_closed) return;

	try
	{
		// The readable observer still holds the connection; pThis keeps it for
		// the callbacks, which may close it.
		const TcpReactorConnectionPtr pThis = shared_from_this();
		_reactor.removeEventHandler(
			_socket,
			HTTPObserver<TCPReactorServerConnection, WritableNotification>(
				pThis, &TCPReactorServerConnection::onWritable));
		_suspended = false;
		if (!_buf.empty()) _rcvCallback(pThis);
		// One part at a time: appending all of them would make the callback
		// move the whole rest of the buffer with each request it takes out.
		while (!_received.empty() && !_closed && !_suspended)
		{
			_buf += _received.front();
			_receivedSize -= _received.front().size();
			_received.pop_front();
			_rcvCallback(pThis);
		}
	}
	catch (...)
	{
		handleException(std::current_exception());
	}
}

void TCPReactorServerConnection::handleException(std::exception_ptr pException)
{
	// Close FIRST: the leak/hot-spin fix must run even if logging throws.
	// handleClose() may already have destroyed this, so what follows
	// touches only the exception, never a member.
	handleClose();
	logClosed(std::move(pException));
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
		// What the peer sent before it closed or was lost is still there to
		// be read. Where the poll reports a hang-up as an error, it comes
		// together with the last of the data. A blocking socket is read
		// only for what has arrived, so that no read waits.
		if (!_closed)
		{
			const bool blocking = _socket.getBlocking();
			for (int reads = 0; reads < MAX_READS_ON_ERROR; ++reads)
			{
				if (blocking && _socket.available() <= 0) break;
				if (readSome() != READ_DATA) break;
			}
		}
	}
	catch (...)
	{
		logClosed(std::current_exception());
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

TCPReactorServerConnection::ReadResult TCPReactorServerConnection::readSome()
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
		handleClose();
		return READ_CLOSED;
	}
	const std::string_view data(tmp, static_cast<std::size_t>(n));
	const BufferState state = _bufferState.load(std::memory_order_acquire);
	if (state == BufferState::HELD) return keepApart(data, lock);
	if (lock.owns_lock()) lock.unlock();
	const bool discarding = (state == BufferState::DISCARD);
	if (discarding) _discarded += data.size();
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
	_rcvCallback(pThis);
	return _closed ? READ_CLOSED : READ_DATA;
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
		// Waits for a read of the reactor thread.
		std::lock_guard<std::mutex> lock(_bufferMutex);
	}

	if (_closeCallback)
	{
		// The connection has to leave the reactor whatever the callback does.
		try
		{
			// For the close callback, buffer() holds what was received and not taken out of it.
			// A holder owns _buf; in DISCARD state _received is empty.
			if (_bufferState.load(std::memory_order_acquire) == BufferState::REACTOR)
			{
				for (const std::string& part: _received) _buf += part;
			}
			_closeCallback(shared_from_this());
		}
		catch (...)
		{
			Poco::ErrorHandler::handle(std::current_exception());
		}
	}
	// keepSocket delays the socket close until the removals are done
	StreamSocket keepSocket = _socket;
	// The reactor's observers and a holder of the buffer own this object;
	// removing the observers can end its lifetime (the dispatching
	// NotificationCenter keeps it alive until the current handler returns).
	// Readable is removed last: until then POLL_READ stays in the mode, and the
	// socket leaves the poll set with the last removal. Touch no member after
	// the removals.
	if (_suspended)
	{
		_reactor.removeEventHandler(
			_socket,
			HTTPObserver<TCPReactorServerConnection, WritableNotification>(
				shared_from_this(), &TCPReactorServerConnection::onWritable));
	}
	_reactor.removeEventHandler(
		_socket,
		HTTPObserver<TCPReactorServerConnection, ErrorNotification>(
			shared_from_this(), &TCPReactorServerConnection::onError));
	_reactor.removeEventHandler(
		_socket,
		HTTPObserver<TCPReactorServerConnection, ShutdownNotification>(
			shared_from_this(), &TCPReactorServerConnection::onShutdown));
	_reactor.removeEventHandler(
		_socket,
		HTTPObserver<TCPReactorServerConnection, ReadableNotification>(
			shared_from_this(), &TCPReactorServerConnection::onRead));
}


void TCPReactorServerConnection::closeAfterResponse()
{
	poco_assert (!_socket.secure());
	poco_assert (_bufferState.load(std::memory_order_relaxed) != BufferState::DISCARD);

	try
	{
		_socket.shutdownSend();
	}
	catch (const NetException& exc)
	{
		// The sending side is already shut down, as the stream of a response
		// without a length does: a repeated shutdown reports ENOTCONN on macOS,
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
	// Last: in DISCARD state the reactor thread may close the socket.
	std::lock_guard<std::mutex> lock(_bufferMutex);
	_received.clear();
	_receivedSize = 0;
	_bufferState.store(BufferState::DISCARD, std::memory_order_release);
}


void TCPReactorServerConnection::suspendUntilWritable()
{
	poco_assert (!_socket.secure());

	if (_closed || _bufferState.load(std::memory_order_acquire) != BufferState::REACTOR || _suspended) return;
	_suspended = true;
	_reactor.addEventHandler(
		_socket,
		HTTPObserver<TCPReactorServerConnection, WritableNotification>(
			shared_from_this(), &TCPReactorServerConnection::onWritable));
}


void TCPReactorServerConnection::addSent(std::size_t bytes)
{
	_sentSinceWritable += bytes;
}

bool TCPReactorServerConnection::canSend()
{
	if (_sentSinceWritable < SEND_BUDGET) return true;
	if (!_socket.poll(Poco::Timespan(0), Socket::SELECT_WRITE)) return false;
	_sentSinceWritable = 0;
	return true;
}


SocketAddress TCPReactorServerConnection::peerAddress() const
{
	if (!_peerAddress.has_value()) _peerAddress = _socket.peerAddress();
	return *_peerAddress;
}

SocketAddress TCPReactorServerConnection::address() const
{
	if (!_address.has_value()) _address = _socket.address();
	return *_address;
}


void TCPReactorServerConnection::holdBuffer()
{
	poco_assert (!_socket.secure());
	poco_assert (!_suspended);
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


void TCPReactorServerConnection::setMaxPendingRequestSize(std::size_t size)
{
	_maxPendingRequestSize = size;
}

} // namespace Poco::Net

