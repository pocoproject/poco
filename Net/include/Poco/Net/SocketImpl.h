//
// SocketImpl.h
//
// Library: Net
// Package: Sockets
// Module:  SocketImpl
//
// Definition of the SocketImpl class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_SocketImpl_INCLUDED
#define Net_SocketImpl_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/SocketDefs.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/RefCountedObject.h"
#include "Poco/Clock.h"
#include "Poco/Timespan.h"
#include "Poco/Buffer.h"
#include <atomic>


namespace Poco {


class FileInputStream;


namespace Net {


class Net_API SocketImpl: public Poco::RefCountedObject
	/// This class encapsulates the Berkeley sockets API.
	///
	/// Subclasses implement specific socket types like
	/// stream or datagram sockets.
	///
	/// A native socket that this class creates or accepts
	/// is not inherited by a child process: it is
	/// close-on-exec on POSIX platforms and not inheritable
	/// on Windows. A native socket that is given to this
	/// class is left as it is.
	///
	/// You should not create any instances of this class.
{
public:
	enum class Type
	{
		SOCKET_TYPE_STREAM = SOCK_STREAM,
		SOCKET_TYPE_DATAGRAM = SOCK_DGRAM,
		SOCKET_TYPE_RAW = SOCK_RAW
	};

	using enum Type;

	enum SelectMode
	{
		SELECT_READ  = 1,
		SELECT_WRITE = 2,
		SELECT_ERROR = 4
	};

	SocketImpl(const SocketImpl&) = delete;
	SocketImpl& operator = (const SocketImpl&) = delete;

	[[nodiscard]] virtual SocketImpl* acceptConnection(SocketAddress& clientAddr);
		/// Get the next completed connection from the
		/// socket's completed connection queue.
		///
		/// If the queue is empty, waits until a connection
		/// request completes.
		///
		/// Returns a new TCP socket for the connection
		/// with the client.
		///
		/// The client socket's address is returned in clientAddr.

	virtual void connect(const SocketAddress& address);
		/// Initializes the socket and establishes a connection to
		/// the TCP server at the given address.
		///
		/// Can also be used for UDP sockets. In this case, no
		/// connection is established. Instead, incoming and outgoing
		/// packets are restricted to the specified address.

	virtual void connect(const SocketAddress& address, const Poco::Timespan& timeout);
		/// Initializes the socket, sets the socket timeout and
		/// establishes a connection to the TCP server at the given address.

	virtual void connectNB(const SocketAddress& address);
		/// Initializes the socket and establishes a connection to
		/// the TCP server at the given address. Prior to opening the
		/// connection the socket is set to nonblocking mode.

	virtual void bind(const SocketAddress& address, bool reuseAddress = false);
		/// Bind a local address to the socket.
		///
		/// This is usually only done when establishing a server
		/// socket. TCP clients should not bind a socket to a
		/// specific address.
		///
		/// If reuseAddress is true, sets the SO_REUSEADDR
		/// socket option.

	virtual void bind(const SocketAddress& address, bool reuseAddress, bool reusePort);
		/// Bind a local address to the socket.
		///
		/// This is usually only done when establishing a server
		/// socket. TCP clients should not bind a socket to a
		/// specific address.
		///
		/// If reuseAddress is true, sets the SO_REUSEADDR
		/// socket option.
		///
		/// If reusePort is true, sets the SO_REUSEPORT
		/// socket option.

	virtual void bind6(const SocketAddress& address, bool reuseAddress = false, bool ipV6Only = false);
		/// Bind a local IPv6 address to the socket.
		///
		/// This is usually only done when establishing a server
		/// socket. TCP clients should not bind a socket to a
		/// specific address.
		///
		/// If reuseAddress is true, sets the SO_REUSEADDR
		/// socket option.
		///
		/// The given address must be an IPv6 address. The
		/// IPPROTO_IPV6/IPV6_V6ONLY option is set on the socket
		/// according to the ipV6Only parameter.

	virtual void bind6(const SocketAddress& address, bool reuseAddress, bool reusePort, bool ipV6Only);
		/// Bind a local IPv6 address to the socket.
		///
		/// This is usually only done when establishing a server
		/// socket. TCP clients should not bind a socket to a
		/// specific address.
		///
		/// If reuseAddress is true, sets the SO_REUSEADDR
		/// socket option.
		///
		/// If reusePort is true, sets the SO_REUSEPORT
		/// socket option.
		///
		/// The given address must be an IPv6 address. The
		/// IPPROTO_IPV6/IPV6_V6ONLY option is set on the socket
		/// according to the ipV6Only parameter.

	void useFileDescriptor(poco_socket_t fd);
		/// Use a external file descriptor for the socket. Required to be careful
		/// about what kind of file descriptor you're passing to make sure it's compatible
		/// with how you plan on using it. These specifics are platform-specific.
		/// Not valid to call this if the internal socket is already initialized.
		/// Poco takes ownership of the file descriptor, closing it when this socket is closed.

	virtual void listen(int backlog = 64);
		/// Puts the socket into listening state.
		///
		/// The socket becomes a passive socket that
		/// can accept incoming connection requests.
		///
		/// The backlog argument specifies the maximum
		/// number of connections that can be queued
		/// for this socket.

	virtual void close();
		/// Close the socket.
		///
		/// Another thread may call shutdown(), shutdownReceive(),
		/// shutdownSend() or abortConnection() at the same time to end
		/// a waiting call. Such a call reaches the socket before the
		/// close, or finds none and the shutdown functions throw an
		/// InvalidSocketException. It never reaches a native socket
		/// opened later, unless this object reconnected. This does not
		/// hold for SecureServerSocketImpl, which does not forward the
		/// shutdown functions. On Windows, a shutdown of the native
		/// socket ends no call that already waits; abortConnection() does.

	[[nodiscard]] virtual poco_socket_t releaseSocket();
		/// Returns the native socket and detaches it from this
		/// object without closing it. Afterwards this object is in
		/// the same state as after close(), and the caller owns the
		/// native socket. Returns POCO_INVALID_SOCKET if no native
		/// socket is set.
		///
		/// The socket must not be registered with a SocketReactor
		/// or a PollSet.
		///
		/// Socket implementations that keep the native socket in an
		/// inner socket or keep protocol state for it (TLS, WebSocket)
		/// throw a Poco::InvalidAccessException.

	virtual void shutdownReceive();
		/// Shuts down the receiving part of the socket connection.
		///
		/// May be called while another thread uses or closes the
		/// socket; see close().

	virtual int shutdownSend();
		/// Shuts down the sending part of the socket connection.
		///
		/// Returns 0 for a non-blocking socket. May return
		/// a negative value for a non-blocking socket in case
		/// of a TLS connection. In that case, the operation should
		/// be retried once the underlying socket becomes writable.
		///
		/// May be called while another thread uses or closes the
		/// socket; see close().

	virtual int shutdown();
		/// Shuts down both the receiving and the sending part
		/// of the socket connection.
		///
		/// Returns 0 for a non-blocking socket. May return
		/// a negative value for a non-blocking socket in case
		/// of a TLS connection. In that case, the operation should
		/// be retried once the underlying socket becomes writable.
		///
		/// May be called while another thread uses or closes the
		/// socket; see close().

	virtual void abortConnection();
		/// Shuts down both directions of the native socket and changes
		/// nothing else in this object; sends nothing above TCP and does
		/// not wait for the peer. A read or write of another thread, in
		/// progress or started later, returns or throws.
		///
		/// A connect() of another thread that is in progress throws. One
		/// without a timeout can do so only when it has connected or
		/// failed: on some systems, and wherever its system call begins
		/// after the abort. Until the socket is closed, connect() does not
		/// succeed; connectNB() does not look at the abort.
		///
		/// On Windows, where a shutdown ends no call that already waits,
		/// the calls that wait on the native socket are cancelled: they
		/// throw an IOException. Of the calls that begin after the abort,
		/// a poll() for SELECT_READ waits there until its timeout, and an
		/// acceptConnection() waits for a client. Socket::select() and
		/// PollSet do not notice the abort there.
		///
		/// May be called from another thread; does not throw.

	virtual int sendBytes(const void* buffer, int length, int flags = 0);
		/// Sends the contents of the given buffer through
		/// the socket.
		///
		/// Returns the number of bytes sent, which may be
		/// less than the number of bytes specified.
		///
		/// Certain socket implementations may also return a negative
		/// value denoting a certain condition.

	virtual int sendBytes(const SocketBufVec& buffers, int flags = 0);
		/// Sends the contents of the given buffers through
		/// the socket.
		///
		/// Returns the number of bytes received.
		///
		/// Always returns zero for platforms where not implemented.

	virtual int receiveBytes(void* buffer, int length, int flags = 0);
		/// Receives data from the socket and stores it
		/// in buffer. Up to length bytes are received.
		///
		/// Returns the number of bytes received.
		///
		/// Certain socket implementations may also return a negative
		/// value denoting a certain condition.

	virtual int receiveBytes(SocketBufVec& buffers, int flags = 0);
		/// Receives data from the socket and stores it in buffers.
		///
		/// Returns the number of bytes received.
		///
		/// Always returns zero for platforms where not implemented.

	virtual int receiveBytes(Poco::Buffer<char>& buffer, int flags = 0, const Poco::Timespan& timeout = 100000);
		/// Receives data from the socket and stores it in the buffer.
		/// If needed, the buffer will be resized to accomodate the
		/// data. Note that this function may impose additional
		/// performance penalties due to the check for the available
		/// amount of data.
		///
		/// Returns the number of bytes received.

	virtual int sendTo(const void* buffer, int length, const SocketAddress& address, int flags = 0);
		/// Sends the contents of the given buffer through
		/// the socket to the given address.
		///
		/// Returns the number of bytes sent, which may be
		/// less than the number of bytes specified.

	virtual int sendTo(const SocketBufVec& buffers, const SocketAddress& address, int flags = 0);
		/// Sends the contents of the buffers through
		/// the socket to the given address.
		///
		/// Returns the number of bytes sent, which may be
		/// less than the number of bytes specified.
		///
		/// Always returns zero for platforms where not implemented.

	int receiveFrom(void* buffer, int length, struct sockaddr** ppSA, poco_socklen_t** ppSALen, int flags = 0);
		/// Receives data from the socket and stores it
		/// in buffer. Up to length bytes are received.
		/// Stores the native address of the sender in
		/// ppSA, and the length of native address in ppSALen.
		///
		/// Returns the number of bytes received.

	virtual int receiveFrom(void* buffer, int length, SocketAddress& address, int flags = 0);
		/// Receives data from the socket and stores it
		/// in buffer. Up to length bytes are received.
		/// Stores the address of the sender in address.
		///
		/// Returns the number of bytes received.

	virtual int receiveFrom(SocketBufVec& buffers, SocketAddress& address, int flags = 0);
		/// Receives data from the socket and stores it
		/// in buffers.
		/// Stores the address of the sender in address.
		///
		/// Returns the number of bytes received.
		///
		/// Always returns zero for platforms where not implemented.

	int receiveFrom(SocketBufVec& buffers, struct sockaddr** ppSA, poco_socklen_t** ppSALen, int flags);
		/// Receives data from the socket and stores it
		/// in buffers.
		/// Stores the native address of the sender in
		/// ppSA, and the length of native address in ppSALen.
		///
		/// Returns the number of bytes received.

	virtual void sendUrgent(unsigned char data);
		/// Sends one byte of urgent data through
		/// the socket.
		///
		/// The data is sent with the MSG_OOB flag.
		///
		/// The preferred way for a socket to receive urgent data
		/// is by enabling the SO_OOBINLINE option.

	virtual std::streamsize sendFile(Poco::FileInputStream& FileInputStream, std::streamoff offset = 0, std::streamsize count = 0);
		/// Sends the contents of a file over the socket, using operating
		/// system-specific APIs, if available.
		///
		/// If count is != 0, sends the given number of bytes, otherwise
		/// sends all bytes, starting from the given offset.
		///
		/// On Linux, macOS and FreeBSD systems, the implementation
		/// uses sendfile() or sendfile64().
		/// On Windows, the file is read and sent in blocks.
		///
		/// If sendfile() is not available,
		/// or the socket is a secure one (secure() returne true),
		/// falls back to reading the file block by block and calling sendBytes().
		///
		/// Returns the number of bytes sent, which is less than count
		/// if the file ends before count bytes have been sent.
		///
		/// On a non-blocking socket, sends what the socket takes without
		/// waiting and returns the number of bytes sent, -1 if the socket
		/// took nothing, or 0 if the file ends at offset. A non-blocking
		/// secure socket throws a NetException.
		///
		/// On a blocking socket, throws a TimeoutException if the send timeout ends
		/// before the socket takes something, on Windows a block of 128 KB.
		/// Throws NetException (or a subclass) in case of any other errors.
		///
		/// The position of the stream is not specified afterwards.

	[[nodiscard]] virtual int available();
		/// Returns the number of bytes available that can be read
		/// without causing the socket to block.

	[[nodiscard]] virtual bool poll(const Poco::Timespan& timeout, int mode);
		/// Determines the status of the socket, using poll() where the
		/// platform provides it, WSAPoll() on Windows, or select()
		/// otherwise.
		///
		/// The mode argument is constructed by combining the values
		/// of the SelectMode enumeration.
		///
		/// A negative timeout waits without limit, also when a signal
		/// interrupts the wait.
		///
		/// Returns true if the next operation corresponding to
		/// mode will not block, false otherwise.
		///
		/// Throws an IOException if the socket descriptor is not open.
		///
		/// Note: on Windows before Windows 10 version 2004, WSAPoll()
		/// does not report a failed connect of a non-blocking socket;
		/// connect() with a timeout and PollSet report it.

	[[nodiscard]] Type type();
		/// Returns the socket type.

	[[nodiscard]] virtual int getError();
		/// Returns the socket error.

	virtual void setSendBufferSize(int size);
		/// Sets the size of the send buffer.

	[[nodiscard]] virtual int getSendBufferSize();
		/// Returns the size of the send buffer.
		///
		/// The returned value may be different than the
		/// value previously set with setSendBufferSize(),
		/// as the system is free to adjust the value.

	virtual void setReceiveBufferSize(int size);
		/// Sets the size of the receive buffer.

	[[nodiscard]] virtual int getReceiveBufferSize();
		/// Returns the size of the receive buffer.
		///
		/// The returned value may be different than the
		/// value previously set with setReceiveBufferSize(),
		/// as the system is free to adjust the value.

	virtual void setSendTimeout(const Poco::Timespan& timeout);
		/// Sets the send timeout for the socket.

	[[nodiscard]] virtual Poco::Timespan getSendTimeout();
		/// Returns the send timeout for the socket.
		///
		/// The returned timeout may be different than the
		/// timeout previously set with setSendTimeout(),
		/// as the system is free to adjust the value.

	virtual void setReceiveTimeout(const Poco::Timespan& timeout);
		/// Sets the receive timeout for the socket.
		///
		/// On systems that do not support SO_RCVTIMEO, a
		/// workaround using poll() is provided.

	[[nodiscard]] virtual Poco::Timespan getReceiveTimeout();
		/// Returns the receive timeout for the socket.
		///
		/// The returned timeout may be different than the
		/// timeout previously set with setReceiveTimeout(),
		/// as the system is free to adjust the value.

	[[nodiscard]] virtual SocketAddress address();
		/// Returns the IP address and port number of the socket.

	[[nodiscard]] virtual SocketAddress peerAddress();
		/// Returns the IP address and port number of the peer socket.

	void setOption(int level, int option, int value);
		/// Sets the socket option specified by level and option
		/// to the given integer value.

	void setOption(int level, int option, unsigned value);
		/// Sets the socket option specified by level and option
		/// to the given integer value.

	void setOption(int level, int option, unsigned char value);
		/// Sets the socket option specified by level and option
		/// to the given integer value.

	void setOption(int level, int option, const Poco::Timespan& value);
		/// Sets the socket option specified by level and option
		/// to the given time value.

	void setOption(int level, int option, const IPAddress& value);
		/// Sets the socket option specified by level and option
		/// to the given time value.

	virtual void setRawOption(int level, int option, const void* value, poco_socklen_t length);
		/// Sets the socket option specified by level and option
		/// to the given time value.

	void getOption(int level, int option, int& value);
		/// Returns the value of the socket option
		/// specified by level and option.

	void getOption(int level, int option, unsigned& value);
		/// Returns the value of the socket option
		/// specified by level and option.

	void getOption(int level, int option, unsigned char& value);
		/// Returns the value of the socket option
		/// specified by level and option.

	void getOption(int level, int option, Poco::Timespan& value);
		/// Returns the value of the socket option
		/// specified by level and option.

	void getOption(int level, int option, IPAddress& value);
		/// Returns the value of the socket option
		/// specified by level and option.

	virtual void getRawOption(int level, int option, void* value, poco_socklen_t& length);
		/// Returns the value of the socket option
		/// specified by level and option.

	void setLinger(bool on, int seconds);
		/// Sets the value of the SO_LINGER socket option.

	void getLinger(bool& on, int& seconds);
		/// Returns the value of the SO_LINGER socket option.

	void setNoDelay(bool flag);
		/// Sets the value of the TCP_NODELAY socket option.

	[[nodiscard]] bool getNoDelay();
		/// Returns the value of the TCP_NODELAY socket option.

	void setKeepAlive(bool flag, int idleSeconds = 0, int intervalSeconds = 0, int probeCount = 0);
		/// Sets the value of the SO_KEEPALIVE socket option, and optionally the
		/// per-socket probe timings (idle time before the first probe, interval
		/// between probes, and number of unanswered probes before the connection
		/// fails). Each timing is applied only when greater than zero; the rest
		/// keep the system defaults. A timing this platform has no option for
		/// is skipped; one the running system rejects throws an IOException.
		/// See Socket::setKeepAlive.

	[[nodiscard]] bool getKeepAlive();
		/// Returns the value of the SO_KEEPALIVE socket option.

	void setReuseAddress(bool flag);
		/// Sets the value of the SO_REUSEADDR socket option.

	[[nodiscard]] bool getReuseAddress();
		/// Returns the value of the SO_REUSEADDR socket option.

	void setReusePort(bool flag);
		/// Sets the value of the SO_REUSEPORT socket option.
		/// Does nothing if the socket implementation does not
		/// support SO_REUSEPORT.

	[[nodiscard]] bool getReusePort();
		/// Returns the value of the SO_REUSEPORT socket option.
		///
		/// Returns false if the socket implementation does not
		/// support SO_REUSEPORT.

	void setOOBInline(bool flag);
		/// Sets the value of the SO_OOBINLINE socket option.

	[[nodiscard]] bool getOOBInline();
		/// Returns the value of the SO_OOBINLINE socket option.

	void setBroadcast(bool flag);
		/// Sets the value of the SO_BROADCAST socket option.

	[[nodiscard]] bool getBroadcast();
		/// Returns the value of the SO_BROADCAST socket option.

	virtual void setBlocking(bool flag);
		/// Sets the socket in blocking mode if flag is true,
		/// disables blocking mode if flag is false.

	[[nodiscard]] virtual bool getBlocking() const;
		/// Returns the blocking mode of the socket.
		/// This method will only work if the blocking modes of
		/// the socket are changed via the setBlocking method!

	[[nodiscard]] virtual bool secure() const;
		/// Returns true iff the socket's connection is secure
		/// (using SSL or TLS).

	[[nodiscard]] int socketError();
		/// Returns the value of the SO_ERROR socket option.

	[[nodiscard]] poco_socket_t sockfd() const;
		/// Returns the socket descriptor for the
		/// underlying native socket.

	void ioctl(poco_ioctl_request_t request, int& arg);
		/// A wrapper for the ioctl system call.

	void ioctl(poco_ioctl_request_t request, void* arg);
		/// A wrapper for the ioctl system call.

#if defined(POCO_OS_FAMILY_UNIX)
	int fcntl(poco_fcntl_request_t request);
		/// A wrapper for the fcntl system call.

	int fcntl(poco_fcntl_request_t request, long arg);
		/// A wrapper for the fcntl system call.
#endif

	[[nodiscard]] bool initialized() const;
		/// Returns true iff the underlying socket is initialized.

protected:
	SocketImpl();
		/// Creates a SocketImpl.

	explicit SocketImpl(poco_socket_t sockfd);
		/// Creates a SocketImpl using the given native socket.

	~SocketImpl() override;
		/// Destroys the SocketImpl.
		/// Closes the socket if it is still open.

	virtual void init(int af);
		/// Creates the underlying native socket.
		///
		/// Subclasses must implement this method so
		/// that it calls initSocket() with the
		/// appropriate arguments.
		///
		/// The default implementation creates a
		/// stream socket.

	void initSocket(int af, int type, int proto = 0);
		/// Creates the underlying native socket.
		///
		/// The first argument, af, specifies the address family
		/// used by the socket, which should be either AF_INET or
		/// AF_INET6.
		///
		/// The second argument, type, specifies the type of the
		/// socket, which can be one of SOCK_STREAM, SOCK_DGRAM
		/// or SOCK_RAW.
		///
		/// The third argument, proto, is normally set to 0,
		/// except for raw sockets.

	void reset(poco_socket_t fd = POCO_INVALID_SOCKET);
		/// Allows subclasses to set the socket manually, iff no valid socket is set yet.

	void checkBrokenTimeout(SelectMode mode);

	std::streamsize sendFileNative(Poco::FileInputStream& FileInputStream, std::streamoff offset, std::streamsize count);
		/// Implements sendFile() using an OS-specific API like
		/// sendfile(), or on Windows by reading blocks from the
		/// file handle and calling sendBytes() for each block.

	std::streamsize sendFileBlockwise(Poco::FileInputStream& FileInputStream, std::streamoff offset, std::streamsize count);
		/// Implements sendFile() by reading the file blockwise and
		/// calling sendBytes() for each block.

	[[nodiscard]] static int lastError();
		/// Returns the last error code.

	static void error();
		/// Throws an appropriate exception for the last error.

	static void error(const std::string& arg);
		/// Throws an appropriate exception for the last error.

	static void error(int code);
		/// Throws an appropriate exception for the given error code.

	static void error(int code, const std::string& arg);
		/// Throws an appropriate exception for the given error code.

private:
	class ShortenedTimeout;

	void throwIfCancelled() const;
		/// Called when a system call has failed with POCO_EINTR.
		///
		/// On Windows, which has no signals, another thread has cancelled
		/// the call or closed the socket. Throws an InvalidSocketException
		/// if this object has no native socket, and an IOException otherwise.
		///
		/// Elsewhere a signal has interrupted the call, which can be
		/// repeated: does nothing.

	void waitAfterInterrupt(const Poco::Clock& start, ShortenedTimeout& timeout);
		/// Called when a signal has interrupted a blocking send,
		/// receive or accept that was started at the given time.
		/// Returns when the call can be repeated. Where the repeated
		/// call can block again (a send() on a stream socket, a receive
		/// with MSG_WAITALL), shortens the timeout of the socket to the
		/// time that is left; the ShortenedTimeout restores it.
		///
		/// For accept(), called on Linux only: other systems do not
		/// apply the receive timeout to accept().
		///
		/// Throws what throwIfCancelled() throws.
		///
		/// Throws a TimeoutException if the send timeout (SELECT_WRITE)
		/// or the receive timeout (SELECT_READ) of the socket has passed
		/// since the start. Without this check, every repetition restarts
		/// the timeout, and signals that arrive more often than the timeout
		/// keep the call from ever timing out.
		///
		/// A system call that the operating system restarts after a
		/// signal (SA_RESTART on macOS and BSD) does not return here,
		/// so its timeout cannot be limited this way.

	void setTimeoutOption(SelectMode mode, const Poco::Timespan& timeout);
		/// Sets SO_RCVTIMEO (SELECT_READ) or SO_SNDTIMEO (SELECT_WRITE) on
		/// the socket; does not change the stored timeouts.

	[[nodiscard]] poco_socket_t takeSocket();
		/// Leaves this object without a native socket, and returns
		/// the one it had once no shutdown of another thread uses it.

	void shutdownNative(int how, bool cancelWaiting = false);
		/// Shuts the native socket down, unless close() or
		/// releaseSocket() has taken it from this object.
		///
		/// If cancelWaiting is true, also makes a connect() in progress throw,
		/// and cancels the calls that wait on the native socket on Windows,
		/// where a shutdown does not end them.
		///
		/// Throws an InvalidSocketException if no native socket is set.

	std::atomic<poco_socket_t>  _sockfd;
	Poco::Timespan _recvTimeout;
	Poco::Timespan _sndTimeout;
	std::atomic<bool> _blocking;
	bool           _isBrokenTimeout;
	std::atomic<int> _shutdowns{0};
		/// The number of shutdowns that use the native socket now.
	std::atomic<bool> _aborted{false};
		/// abortConnection() was called for the native socket.

	friend class Socket;
	friend class SecureSocketImpl;
	friend class PollSetImpl;
};


//
// inlines
//
inline SocketImpl::Type SocketImpl::type()
{
	int type;
	getOption(SOL_SOCKET, SO_TYPE, type);
	poco_assert_dbg(type == SOCK_STREAM ||
					type == SOCK_DGRAM ||
					type == SOCK_RAW);
	return static_cast<Type>(type);
}


inline poco_socket_t SocketImpl::sockfd() const
{
	return _sockfd.load();
}


inline bool SocketImpl::initialized() const
{
	return _sockfd.load() != POCO_INVALID_SOCKET;
}


inline int SocketImpl::lastError()
{
#if defined(_WIN32)
	return WSAGetLastError();
#else
	return errno;
#endif
}


inline bool SocketImpl::getBlocking() const
{
	return _blocking;
}


} } // namespace Poco::Net


#endif // Net_SocketImpl_INCLUDED
