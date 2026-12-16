#ifndef Net_TCPReactorServerConnection_INCLUDED
#define Net_TCPReactorServerConnection_INCLUDED

#include "Poco/Net/Net.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketReactor.h"
#include "Poco/Net/StreamSocket.h"
#include <atomic>
#include <deque>
#include <exception>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <functional>

namespace Poco::Net {


class TCPReactorServerConnection;
using TcpReactorConnectionPtr = std::shared_ptr<TCPReactorServerConnection>;
using RecvMessageCallback = std::function<void(const TcpReactorConnectionPtr&)>;
using CloseCallback = std::function<void(const TcpReactorConnectionPtr&)>;
using AcceptCallback = std::function<bool(const TcpReactorConnectionPtr&)>;
using TimeoutCallback = std::function<void()>;

class Net_API TCPReactorServerConnection : public std::enable_shared_from_this<TCPReactorServerConnection>
	/// A connection of a TCPReactorServer. It belongs to one SocketReactor, whose
	/// thread reads the socket, dispatches the events and runs the receive callback.
	///
	/// Another thread uses the connection only as the holder of buffer(), see
	/// holdBuffer(). The holder is then the only sender, on a blocking socket, and
	/// the reactor thread keeps apart what it reads meanwhile. Either thread can
	/// close the connection and then runs the close callback; the first close
	/// counts. The socket itself is closed at the latest with the last reference
	/// to it.
	///
	/// A holder must have finished before the server is destroyed, because the
	/// connection uses the reactor.
	///
	/// closeAfterResponse(), suspendUntilWritable() and holdBuffer() are not for a
	/// TLS socket.
{
public:
	TCPReactorServerConnection(StreamSocket socket, SocketReactor& reactor);

	~TCPReactorServerConnection();

	void initialize();

	void onRead(const AutoPtr<ReadableNotification>& pNf);
		/// Reads from the socket and passes what was read to the receive
		/// callback. While suspended, or while buffer() is held, what is read is
		/// kept apart instead.
		///
		/// A blocking socket is read once, and again for what a TLS socket
		/// holds. A non-blocking socket is read as long as there is
		/// something to read, up to 16 reads of 4 KB for one event; what a
		/// TLS socket holds is read whatever the count.
		///
		/// After closeAfterResponse(), what is read is dropped.

	void onWritable(const AutoPtr<WritableNotification>& pNf);
		/// Ends a suspension; see suspendUntilWritable().

	void onError(const AutoPtr<ErrorNotification>& pNf);
	void onShutdown(const AutoPtr<ShutdownNotification>& pNf);

	void handleClose();
		/// Closes the connection: calls the close callback and removes the
		/// connection from the reactor. Further calls do nothing.

	void handleException(std::exception_ptr pException);
		/// Closes the connection, then logs the exception.

	void closeAfterResponse();
		/// Called by the owner of buffer() after a response that ends the
		/// connection. Shuts down the sending side of the socket. What is
		/// received afterwards is read and discarded, the receive callback is
		/// not called again, and the connection is closed when the client
		/// closes it, an error occurs or more than the maximum pending request
		/// size has been discarded. A holder of buffer() gives it up with this
		/// call.
		///
		/// A sending side that is already shut down, and a connection that the
		/// client has reset or aborted, are not an error: ENOTCONN, ECONNRESET,
		/// ECONNABORTED and EINVAL from the shutdown are ignored, other exceptions of
		/// the shutdown go to the caller. The shutdown of a TLS socket would send
		/// close_notify and could wait for the peer's, which would hold the reactor
		/// thread.

	void suspendUntilWritable();
		/// Called in the receive callback when the socket cannot take a
		/// further response now. Until the socket is writable, what is received
		/// is kept apart and the receive callback is not called. Then the receive
		/// callback is called for buffer() if it holds something, and once for
		/// each part of up to 4 KB received meanwhile, which is appended to
		/// buffer() first.
		/// Does nothing if the connection is closed, ends after the response
		/// (closeAfterResponse()), is suspended already or buffer() is held.
		///
		/// What is received while suspended counts against the maximum pending
		/// request size. A connection that the client closes or resets while
		/// suspended is closed without a further call of the receive callback.

	void addSent(std::size_t bytes);
		/// Counts bytes sent on the socket, for canSend().

	[[nodiscard]] bool canSend();
		/// Returns false if the socket cannot take more output now. The socket
		/// is polled only when at least 1 KB has been counted with addSent()
		/// since it was last found writable; until then canSend() returns true.

	[[nodiscard]] SocketAddress peerAddress() const;
		/// Returns the address of the peer. Read from the socket on the first
		/// call; later calls return the same address. Called on the thread that
		/// runs the receive callback or holds buffer().

	[[nodiscard]] SocketAddress address() const;
		/// Returns the address of the socket. Read from the socket on the first
		/// call; later calls return the same address. Called on the thread that
		/// runs the receive callback or holds buffer().

	void holdBuffer();
		/// Reserves buffer() for the caller, or for a thread it passes the
		/// connection to, until appendReceivedOrRelease() returns false. What is
		/// received meanwhile is kept apart. Called in the receive callback, not
		/// where PollSet uses select() and not together with suspendUntilWritable().
		/// The holder can call handleClose() and handleException().

	[[nodiscard]] bool appendReceivedOrRelease();
		/// Appends the next part received since holdBuffer() to buffer() and
		/// returns true. If nothing is left, gives buffer() back and returns
		/// false. If buffer() would exceed the maximum pending request size,
		/// closes the connection and returns false.

	[[nodiscard]] const StreamSocket& socket();
	[[nodiscard]] std::string& buffer();

	void setRecvMessageCallback(const RecvMessageCallback& cb);

	void setCloseCallback(const CloseCallback& cb);
		/// Sets the callback that is called once when the connection closes,
		/// whether the peer closed it, an error did, handleClose() was
		/// called or the reactor is stopping. buffer() still holds what was
		/// received and not taken out of it. While buffer() is held, the callback
		/// must not use buffer(), peerAddress() or address().
		///
		/// What was discarded after closeAfterResponse() is not in buffer().

	void setMaxPendingRequestSize(std::size_t size);
		/// Sets the maximum number of bytes buffered while the request is
		/// still incomplete, kept apart while suspended or held, and discarded
		/// after closeAfterResponse().
		/// 0 disables the limit.

private:
	enum class BufferState
	{
		REACTOR, /// used by the reactor thread
		HELD,    /// used by a holder
		DISCARD  /// not used: what is received is dropped
	};

	enum ReadResult
	{
		READ_DATA,    /// data was read; while suspended or held it is kept apart
		READ_NOTHING, /// nothing to read at the moment
		READ_CLOSED   /// the connection is closed
	};

	ReadResult readSome();
		/// Reads from the socket once.

	[[nodiscard]] ReadResult closeAtRequestLimit(bool discarding, bool holding);
		/// Reports that the maximum pending request size is exceeded, and closes
		/// the connection and its socket.

	[[nodiscard]] ReadResult keepApart(std::string_view data, std::unique_lock<std::mutex>& lock);
		/// Keeps data that was read while buffer() is held, or closes the connection at the limit.

	void appendReceived(std::string_view data);
		/// Appends data to what is kept apart from buffer(), in parts of up to BUFFER_SIZE bytes.

	[[nodiscard]] bool socketHoldsData() const;
		/// Returns true if the socket holds data that it has already taken
		/// from the network, which is therefore not signalled as readable.

	Poco::Net::SocketReactor& _reactor;
	Poco::Net::StreamSocket   _socket;
	RecvMessageCallback       _rcvCallback;
	CloseCallback             _closeCallback;
	std::string               _buf;
	std::size_t               _maxPendingRequestSize {0};
	std::atomic<bool>         _closed {false};
	std::atomic<BufferState>  _bufferState {BufferState::REACTOR};
	std::mutex                _bufferMutex;
		/// Protects the changes of _bufferState and, while buffer() is held,
		/// _received and _receivedSize.
	std::size_t               _discarded {0};
	bool                      _suspended {false};
		/// Not written while buffer() is held.
	std::deque<std::string>   _received;
	std::size_t               _receivedSize {0};
	std::size_t               _sentSinceWritable {0};
	mutable std::optional<SocketAddress> _peerAddress;
	mutable std::optional<SocketAddress> _address;
};

} // namespace Poco::Net

#endif // Net_TCPReactorServerConnection_INCLUDED

