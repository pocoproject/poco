#ifndef Net_TCPReactorServerConnection_INCLUDED
#define Net_TCPReactorServerConnection_INCLUDED

#include "Poco/Net/Net.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/SocketReactor.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Clock.h"
#include "Poco/Timespan.h"
#include <atomic>
#include <deque>
#include <exception>
#include <ios>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
#include <functional>

namespace Poco {

class FileInputStream;

} // namespace Poco

namespace Poco::Net {


class TCPReactorServerConnection;
using TcpReactorConnectionPtr = std::shared_ptr<TCPReactorServerConnection>;
using RecvMessageCallback = std::function<void(const TcpReactorConnectionPtr&)>;
using CloseCallback = std::function<void(const TcpReactorConnectionPtr&)>;
using OutputSentCallback = std::function<void(const TcpReactorConnectionPtr&)>;
using AcceptCallback = std::function<bool(const TcpReactorConnectionPtr&)>;
using TimeoutCallback = std::function<void()>;

class Net_API TCPReactorServerConnection : public std::enable_shared_from_this<TCPReactorServerConnection>
	/// A connection of a TCPReactorServer. It belongs to one SocketReactor, whose
	/// thread reads the socket, dispatches the events and runs the receive callback.
	/// On a non-blocking socket this thread is also the only one that sends: what the
	/// socket does not take is kept and sent when the socket is writable.
	///
	/// Another thread uses the connection only as the holder of buffer(), see
	/// holdBuffer(). The holder is then the only sender, on a blocking socket, and
	/// the reactor thread keeps apart what it reads meanwhile. Either thread can
	/// close the connection and then runs the close callback; the first close
	/// counts. The socket itself is closed at the latest with the last reference
	/// to it.
	///
	/// A holder must have finished before the server is destroyed, because the
	/// connection uses the reactor. The limits other than the input timeout are set
	/// before initialize().
	///
	/// closeAfterResponse(), suspendUntilWritable() and holdBuffer() are not for a
	/// TLS socket; send(), waitForOutputSpace() and sendFile() are not for a
	/// non-blocking one: they fail an assertion. On a non-blocking socket, send(),
	/// waitForOutputSpace() and sendFile() are called on the reactor thread only,
	/// and not while buffer() is held.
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
		/// something to read, up to the reads of 4 KB set with
		/// setMaxReadsPerEvent() for one event; what a TLS socket holds is
		/// read whatever the count.
		///
		/// After closeAfterResponse(), what is read is dropped.

	void onWritable(const AutoPtr<WritableNotification>& pNf);
		/// Sends kept output; once it is sent, shuts down the sending side after
		/// closeAfterResponse(), or calls the output sent callback, ends a suspension
		/// (see suspendUntilWritable()) and passes on a part of what was received
		/// meanwhile. Closes the connection after the end of input when nothing is left.

	void onError(const AutoPtr<ErrorNotification>& pNf);
	void onShutdown(const AutoPtr<ShutdownNotification>& pNf);

	void onTimeout(const AutoPtr<TimeoutNotification>& pNf);
		/// Closes the connection if it has passed its time limit.

	void handleClose();
		/// Closes the connection: calls the close callback and removes the
		/// connection from the reactor. Kept output is discarded. Further
		/// calls do nothing.
		///
		/// All observers of the socket are removed from the reactor, also those
		/// that the application has registered, in the close callback too. A caller
		/// that goes on with the socket registers them after detach().
		///
		/// With output kept after closeAfterResponse() or a failed send, the
		/// connection is reset, and the client does not see the end of the data.
		/// The reset also drops what the system still holds of earlier responses,
		/// and a Windows client drops what it has received and not read.

	void closeAfterResponse();
		/// Called by the owner of buffer() after a response that ends the
		/// connection. Shuts down the sending side of the socket, after the
		/// kept output if there is any. What is received afterwards is read
		/// and discarded, the receive callback is not called again, and the
		/// connection is closed when the client closes it, an error occurs,
		/// more than the maximum pending request size has been discarded, the
		/// client has sent nothing for 5 s, or 30 s have passed. The times start
		/// with the call, or when the kept output is sent. A holder of buffer()
		/// gives it up with this call. Ends a suspension. Further calls do nothing.
		///
		/// A client that still reads the response when the connection closes and
		/// then sends something is reset, and can lose the rest of the response.
		///
		/// A sending side that is already shut down, and a connection that the
		/// client has reset or aborted, are not an error: ENOTCONN, ECONNRESET,
		/// ECONNABORTED and EINVAL from the shutdown are ignored, other exceptions of
		/// the shutdown go to the caller. The shutdown of a TLS socket would send
		/// close_notify and could wait for the peer's, which would hold the reactor
		/// thread.

	void closeAfterException(std::exception_ptr pException) noexcept;
		/// Ends the connection as closeAfterResponse() does and logs the exception.
		/// Closes it at once after a failed send and for a TLS socket. If the
		/// connection is closed already, only logs. Called by the owner of buffer().
		///
		/// After a failed send or address query, or after the connection was closed or
		/// detached, a timeout or reset is logged at debug level, whatever its source.

	void suspendUntilWritable();
		/// Called in the receive callback when the socket cannot take a
		/// further response now. Until the socket is writable and kept output is
		/// sent, what is received is kept apart and the receive callback is not
		/// called. Then the receive callback is called for buffer() if it holds
		/// something, and once for each part of up to 4 KB received meanwhile,
		/// which is appended to buffer() first.
		/// Does nothing if the connection is closed, ends after the response
		/// (closeAfterResponse()), is suspended already or buffer() is held.
		///
		/// What is received while suspended counts against the maximum pending
		/// request size. A connection that the client resets before all of this is
		/// passed on, or closes while suspended and no output is kept, is closed
		/// without a further call of the receive callback.
		///
		/// After the client has closed its sending side, closes the connection
		/// if no output is kept; the close callback runs before it returns.
		///
		/// While a call of the output sent callback is due, the suspension ends only
		/// after a call of that callback that sends nothing. A call that is due keeps
		/// the connection open as kept output does.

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
		/// where PollSet uses select(), not together with suspendUntilWritable()
		/// and not while output is kept. The holder can call handleClose() and
		/// closeAfterException(). A call of the output sent callback that is due is
		/// dropped; the next send() causes a new one.

	[[nodiscard]] bool appendReceivedOrRelease();
		/// Appends the next part received since holdBuffer() to buffer() and
		/// returns true. If nothing is left, gives buffer() back and returns
		/// false. If buffer() would exceed the maximum pending request size,
		/// closes the connection and returns false.

	[[nodiscard]] const StreamSocket& socket();
		/// Returns the socket. While output is kept, data written to it directly
		/// overtakes that output, and it must not be made blocking, see detach().

	[[nodiscard]] std::string& buffer();

	void setRecvMessageCallback(const RecvMessageCallback& cb);
		/// Sets the callback that is called with what was received in buffer().
		/// An exception of the callback closes the connection; with output kept and
		/// no failed send, the connection ends after that output, as after
		/// closeAfterResponse(). A failure of a call on socket() is logged as an
		/// error: send through the connection. After an error of the connection, a
		/// TLS socket is non-blocking in the last calls.

	void setCloseCallback(const CloseCallback& cb);
		/// Sets the callback that is called once when the connection closes,
		/// whether the peer closed it, an error did, handleClose() was
		/// called or the reactor is stopping. buffer() still holds what was
		/// received and not taken out of it. While buffer() is held, the callback
		/// must not use buffer(), peerAddress() or address().
		///
		/// What was discarded after closeAfterResponse() is not in buffer().
		/// After an error or at a time limit, a TLS socket is non-blocking and
		/// send() throws.
		///
		/// With output kept at the end of input, or requests still to be passed on
		/// after a suspension, the callback is called after that output is sent and
		/// those requests are handled. After an exception of the receive callback
		/// with output kept, the requests kept apart are dropped, and the callback
		/// is called when the connection ends after that output.

	void setOutputSentCallback(const OutputSentCallback& cb);
		/// Sets the callback that is called on the reactor thread when the socket is
		/// writable and all output of the sends since the last call is sent, also if the
		/// socket took it at once. A stream sends one part per call and ends with a call
		/// that sends nothing. Unlike after suspendUntilWritable(), the receive callback is
		/// called meanwhile; with a suspension, further requests are kept apart until the
		/// stream ends. If the connection closes before, the client can see a normal end of data.
		///
		/// Only for a non-blocking socket. Set it in the accept callback. Not called after
		/// closeAfterResponse() or a failed send. An exception is handled as one of the
		/// receive callback.

	void setMaxPendingRequestSize(std::size_t size);
		/// Sets the maximum number of bytes buffered while the request is
		/// still incomplete, kept apart while suspended or held, and discarded
		/// after closeAfterResponse().
		/// 0 disables the limit.

	void send(std::string_view data);
		/// Sends data, which may hold arbitrary bytes.
		///
		/// On a blocking socket, waits until the socket has taken all of it, as
		/// StreamSocket::sendBytes() does, also after handleClose() or detach().
		///
		/// On a non-blocking socket, never waits: what the socket does not take now
		/// is kept and sent when it is writable, after the output kept earlier. While
		/// output is kept, data that would exceed the maximum pending output size is
		/// refused with an OutputLimitException: nothing of it is sent, and the connection
		/// can be used as before, see waitForOutputSpace(); an exception that leaves
		/// the receive callback ends the connection, see setRecvMessageCallback().
		/// While nothing is kept, data of any size is taken.
		///
		/// Throws at once after a failed send, and on a non-blocking socket also
		/// after handleClose() or closeAfterResponse().

	void waitForOutputSpace(std::size_t size);
		/// Sends kept output until size more bytes fit the maximum pending output
		/// size or nothing is kept. Waits at most the send timeout of the socket
		/// each time the peer takes nothing (TimeoutException, which counts as a
		/// failed send); without a send timeout the wait has no limit. A kept file
		/// region is sent before anything behind it, whatever its size. Does nothing
		/// on a blocking socket. Called where send() is called. Throws at once after a
		/// failed send, handleClose() or closeAfterResponse().

	[[nodiscard]] std::streamsize sendFile(std::unique_ptr<Poco::FileInputStream> pFile, const std::string& path, std::streamsize count);
		/// Sends count bytes of the file from its start. On a non-blocking socket,
		/// keeps the rest as a region of the file and sends it when the socket is writable;
		/// a kept region does not count against the maximum pending output size but keeps
		/// the file open. Returns count, or the number of bytes sent or kept if the file ends earlier.
		/// count must be greater than 0.
		/// A file that ends while a kept region is sent closes the connection; path names it
		/// in the error. Throws as send() does, but a file is never refused because of
		/// the maximum pending output size.

	void detach();
		/// Ends the use of the socket by the reactor for a caller that goes on with it:
		/// sends the kept output, waiting at most the send timeout each time the peer
		/// takes nothing, makes the socket blocking and closes the connection as
		/// handleClose() does. What was received before stays with the connection. If a
		/// send fails or has failed before, the connection is closed and the exception
		/// goes to the caller. Called on the thread that runs the receive callback or
		/// holds buffer().

	[[nodiscard]] bool hasPendingOutput() const;
		/// Returns true if output is kept that the socket has not taken yet.

	void setMaxPendingOutputSize(std::size_t size);
		/// Sets the maximum number of bytes that send() keeps on a non-blocking
		/// socket, see there. 0 disables the limit.

	void setMaxReadsPerEvent(int reads);
		/// Sets the number of reads of a non-blocking socket per readable event,
		/// 16 by default. Data left on the network is reported again. Also limits
		/// what is passed on in one event when a suspension ends: this number of
		/// parts of 4 KB. reads must be greater than 0.

	void setInputTimeout(const Poco::Timespan& timeout);
		/// Closes the connection when this time has passed since the call and nothing
		/// is there to be read. Received data does not extend it. While output is
		/// kept the time does not run; while suspended or held it is not checked. It
		/// starts again when kept output is sent or a suspension ends. It goes on
		/// during the receive callback and while buffer() is held: call this function
		/// again after long work.
		///
		/// 0 closes at the next check, which follows the receive callback, unless
		/// something is there to be read; negative (the default) sets no limit.
		///
		/// Called by the owner of buffer() or before initialize(), not after
		/// closeAfterResponse(). For a connection that no TCPReactorServer has accepted,
		/// the time is checked only after a callback and when the reactor is idle.

private:
	class ConnectionWatch
		/// The connections of one SocketReactor, whose time limits it checks.
	{
	public:
		void add(const std::shared_ptr<TCPReactorServerConnection>& pConnection);
			/// Adds a connection. Can be called on any thread.

		void check();
			/// Closes the connections that have passed their time limit. Does
			/// nothing if the last check was less than CHECK_INTERVAL ago. Called
			/// on the thread of the reactor. An exception goes to the ErrorHandler.

	private:
		static constexpr Poco::Timespan::TimeDiff CHECK_INTERVAL = 100 * Poco::Timespan::MILLISECONDS;
		std::mutex _mutex;
			/// Protects _added. Not locked while a connection is called.
		std::vector<std::weak_ptr<TCPReactorServerConnection>> _added;
			/// The connections that the next check takes over.
		std::vector<std::weak_ptr<TCPReactorServerConnection>> _connections;
		Poco::Clock _lastCheck;
	};

	enum class BufferState
	{
		REACTOR, /// used by the reactor thread
		HELD,    /// used by a holder
		DISCARD  /// not used: what is received is dropped
	};

	enum class CallbackError
	{
		SEND_KEPT_OUTPUT, /// the connection closes after its kept output
		CLOSE             /// the connection closes at once
	};

	enum class ReadResult
	{
		READ_DATA,    /// data was read; while suspended or held it is kept apart
		READ_NOTHING, /// nothing to read at the moment
		READ_CLOSED   /// the connection is closed, or only what it keeps is left
	};

	using enum ReadResult;

	struct DataBlock
		/// A part of kept output. data holds arbitrary bytes, not only text;
		/// std::string as in the receive buffers, appended without zero-filling.
	{
		std::string data;
		std::size_t sent = 0;
	};

	struct FileRegion
		/// A part of kept output that is sent from a file.
	{
		std::unique_ptr<Poco::FileInputStream> pFile;
		std::string path;
		std::streamoff offset = 0;
		std::streamsize remaining = 0;
	};

	using OutputPart = std::variant<DataBlock, FileRegion>;

	void setConnectionWatch(std::shared_ptr<ConnectionWatch> pWatch);
		/// Sets the watch of the reactor, which checks the time limits. Called before
		/// initialize().

	template <typename N>
	void addObserver(void (TCPReactorServerConnection::*handler)(const AutoPtr<N>&));
		/// Registers the handler for the notifications N of the socket.

	template <typename N>
	void removeObserver(void (TCPReactorServerConnection::*handler)(const AutoPtr<N>&));
		/// Removes the handler. This can release the last reference to the connection.

	[[nodiscard]] ReadResult readSome(CallbackError callbackError);
		/// Reads from the socket once. callbackError states what happens to an
		/// exception of the receive callback.

	[[nodiscard]] ReadResult endOfInput();
		/// Closes the connection, or leaves that to a writable event.

	[[nodiscard]] ReadResult closeAtRequestLimit(bool discarding, bool holding);
		/// Reports that the maximum pending request size is exceeded, and closes
		/// the connection and its socket.

	[[nodiscard]] ReadResult callCallback(const RecvMessageCallback& callback, const TcpReactorConnectionPtr& pThis, CallbackError callbackError);
		/// Calls the receive or the output sent callback. Logs an exception of the
		/// callback and closes the connection, after its kept output if callbackError
		/// allows it and no send has failed.

	void closeFailed(std::exception_ptr pException, bool socketFailed) noexcept;
		/// Closes the connection, then logs the exception. With socketFailed, a timeout
		/// or reset is logged at debug level.

	[[nodiscard]] bool socketFailed() const;
		/// Returns true if a timeout or reset that a callback reports can come from
		/// the connection. Called on the thread that runs the callback or holds buffer().

	[[nodiscard]] ReadResult keepApart(std::string_view data, std::unique_lock<std::mutex>& lock);
		/// Keeps data that was read while buffer() is held, or closes the connection at the limit.

	void appendReceived(std::string_view data);
		/// Appends data to what is kept apart from buffer(), in parts of up to BUFFER_SIZE bytes.

	[[nodiscard]] bool socketHoldsData() const;
		/// Returns true if the socket holds data that it has already taken
		/// from the network, which is therefore not signalled as readable.

	[[nodiscard]] bool closedByConnectionWatch();
		/// Checks the connection watch if one is set. Returns true if that closed this
		/// connection.

	void checkSendAllowed(bool blocking) const;
		/// Throws an IOException if a send must not use the socket. Also asserts
		/// the conditions of a non-blocking send, and that a socket made blocking
		/// has no kept output.

	[[nodiscard]] bool fitsOutputLimit(std::size_t size) const;
		/// Returns true if size more bytes can be kept within the maximum pending
		/// output size.

	[[nodiscard]] std::size_t sendNow(std::string_view data);
		/// Sends data until the socket takes less than offered and returns
		/// the number of bytes sent.

	void keepData(std::string_view data);
		/// Appends data to the kept output.

	void expectOutputSent();
		/// Starts to wait for the writable event that calls the output sent callback,
		/// if one is set.

	[[nodiscard]] bool waitsForWritable() const;
		/// Returns true if output is kept, or a writable event passes on what is left
		/// or calls the output sent callback.

	void expectWritable();
		/// Starts the progress clock and adds the writable observer when the
		/// connection starts to wait for a writable event.

	void restartInputTime();
		/// Restarts the clock of the input timeout.

	void recordOutputProgress();
		/// Restarts the progress clock of the kept output.

	[[nodiscard]] const char* passedLimit();
		/// Returns what the connection waited for in vain, or nullptr. While it waits
		/// for a writable event, the send timeout without progress is the limit, and a
		/// writable socket and a peer that reads restart the progress clock; otherwise
		/// the input timeout is, and after closeAfterResponse() the time since the
		/// last output too.

	void closeAtLimit() noexcept;
		/// Closes the connection if it has passed its time limit. This can release the
		/// last reference to the connection.

	void waitAndSendKeptOutput();
		/// Waits until the socket takes kept output, at most the send timeout each
		/// time the peer reads nothing (TimeoutException), and calls
		/// sendKeptOutput(). A failure counts as a failed send.

	void sendKeptOutput();
		/// Sends kept output until the socket takes less than offered, or one part
		/// of a large file is sent (MAX_FILE_SEND). Restarts the input timeout when
		/// nothing is kept.

	void addWritableObserver();
		/// Adds the writable observer unless it is registered.

	void removeWritableObserver();
		/// Removes the writable observer if it is registered.

	void shutdownSending();
		/// Shuts down the sending side of the socket.

	Poco::Net::SocketReactor& _reactor;
	Poco::Net::StreamSocket   _socket;
	RecvMessageCallback       _rcvCallback;
	CloseCallback             _closeCallback;
	OutputSentCallback        _outputSentCallback;
	std::string               _buf;
	std::size_t               _maxPendingRequestSize {0};
	std::atomic<bool>         _closed {false};
	std::atomic<BufferState>  _bufferState {BufferState::REACTOR};
	std::mutex                _bufferMutex;
		/// Protects the changes of _bufferState and, while buffer() is held,
		/// _received and _receivedSize.
		/// Held while initialize() registers the observers.
	std::size_t               _discarded {0};
	bool                      _suspended {false};
		/// Not written while buffer() is held.
	bool                      _outputSentPending {false};
		/// The output sent callback has to be called. Not written while buffer()
		/// is held.
	std::deque<std::string>   _received;
	std::size_t               _receivedSize {0};
	mutable std::optional<SocketAddress> _peerAddress;
	mutable std::optional<SocketAddress> _address;
	std::list<OutputPart>     _output;
		/// Allocates nothing while empty (MSVC: one sentinel node).
	std::size_t               _pendingOutputSize {0};
	std::size_t               _maxPendingOutputSize {0};
	int                       _maxReadsPerEvent;
	bool                      _writableObserved {false};
	bool                      _shutdownAfterOutput {false};
	bool                      _inputEnded {false};
	std::atomic<bool>         _outputFailed {false};
	mutable std::atomic<bool> _addressFailed {false};
		/// Both atomic: a receive callback can throw after it has passed the
		/// connection to a holder.
	Poco::Clock               _lastOutputProgress;
	int                       _queuedOutput {0};
		/// What the send buffer held at the last output progress, on Linux only.
	Poco::Timespan            _outputTimeout;
	Poco::Timespan            _inputTimeout {-1};
		/// Written, as _inputStart and _inputOverdue, by the owner of buffer().
	Poco::Clock               _inputStart;
	bool                      _inputOverdue {false};
		/// The input timeout had passed when a read found only a part of a TLS record.
	std::shared_ptr<ConnectionWatch> _pConnectionWatch;

	friend class TCPReactorAcceptor;
};

} // namespace Poco::Net

#endif // Net_TCPReactorServerConnection_INCLUDED

