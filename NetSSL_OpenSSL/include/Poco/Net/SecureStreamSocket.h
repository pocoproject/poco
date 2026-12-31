//
// SecureStreamSocket.h
//
// Library: NetSSL_OpenSSL
// Package: SSLSockets
// Module:  SecureStreamSocket
//
// Definition of the SecureStreamSocket class.
//
// Copyright (c) 2006-2010, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef NetSSL_SecureStreamSocket_INCLUDED
#define NetSSL_SecureStreamSocket_INCLUDED


#include "Poco/Net/NetSSL.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/Session.h"
#include "Poco/Net/X509Certificate.h"


namespace Poco::Net {


class NetSSL_API SecureStreamSocket: public StreamSocket
	/// A subclass of StreamSocket for secure SSL sockets.
	///
	/// A few notes about nonblocking IO:
	/// sendBytes() and receiveBytes() can return a
	/// negative value when using a nonblocking socket, which means
	/// a SSL handshake is currently in progress and more data
	/// needs to be read or written for the handshake to continue.
	/// If sendBytes() or receiveBytes() return ERR_SSL_WANT_WRITE,
	/// sendBytes() must be called as soon as possible (usually, after
	/// select() indicates that data can be written). Likewise, if
	/// ERR_SSL_WANT_READ is returned, receiveBytes() must be called
	/// as soon as data is available for reading (indicated by select()).
	///
	/// The SSL handshake is delayed until the first sendBytes(),
	/// receiveBytes() or completeHandshake() call on the socket.
	/// The post connection check (checking the peer certificate for a
	/// valid hostname) is performed when the SSL handshake completes.
	/// If the check fails, a CertificateValidationException is thrown
	/// and no data can be sent or received over the connection.
	///
	/// The sendBytes() and receiveBytes() overloads taking a SocketBufVec
	/// or a Poco::Buffer throw a Poco::InvalidAccessException.
{
public:
	static constexpr int ERR_SSL_WOULD_BLOCK = -1;
	static constexpr int ERR_SSL_WANT_READ   = -2;
	static constexpr int ERR_SSL_WANT_WRITE  = -3;

	SecureStreamSocket();
		/// Creates an unconnected secure stream socket
		/// using the default client SSL context.
		///
		/// Before sending or receiving data, the socket
		/// must be connected with a call to connect().

	explicit SecureStreamSocket(Context::Ptr pContext);
		/// Creates an unconnected secure stream socket
		/// using the given SSL context.
		///
		/// Before sending or receiving data, the socket
		/// must be connected with a call to connect().

	SecureStreamSocket(Context::Ptr pContext, Session::Ptr pSession);
		/// Creates an unconnected secure stream socket
		/// using the given SSL context.
		///
		/// Before sending or receiving data, the socket
		/// must be connected with a call to connect().
		///
		/// The given Session is reused, if possible (client session
		/// caching is enabled for the given Context, and the server
		/// agrees to reuse the session).

	explicit SecureStreamSocket(const SocketAddress& address);
		/// Creates a secure stream socket using the default
		/// client SSL context and connects it to
		/// the socket specified by address.

	SecureStreamSocket(const SocketAddress& address, Context::Ptr pContext);
		/// Creates a secure stream socket using the given
		/// client SSL context and connects it to
		/// the socket specified by address.

	SecureStreamSocket(const SocketAddress& address, Context::Ptr pContext, Session::Ptr pSession);
		/// Creates a secure stream socket using the given
		/// client SSL context and connects it to
		/// the socket specified by address.
		///
		/// The given Session is reused, if possible (client session
		/// caching is enabled for the given Context, and the server
		/// agrees to reuse the session).

	SecureStreamSocket(const SocketAddress& address, const std::string& hostName);
		/// Creates a secure stream socket using the default
		/// client SSL context and connects it to
		/// the socket specified by address.
		///
		/// The given host name is used for certificate verification.

	explicit SecureStreamSocket(const std::string& hostName);
		/// Creates a secure stream socket using the default
		/// client SSL context. The created socket is not connected.
		///
		/// The given host name is used for certificate verification.

	SecureStreamSocket(const SocketAddress& address, const std::string& hostName, Context::Ptr pContext);
		/// Creates a secure stream socket using the given
		/// client SSL context and connects it to
		/// the socket specified by address.
		///
		/// The given host name is used for certificate verification.

	SecureStreamSocket(const std::string& hostName, Context::Ptr pContext);
		/// Creates a secure stream socket using the given
		/// client SSL context. The created socket is not connected.
		///
		/// The given host name is used for certificate verification.

	SecureStreamSocket(const SocketAddress& address, const std::string& hostName, Context::Ptr pContext, Session::Ptr pSession);
		/// Creates a secure stream socket using the given
		/// client SSL context and connects it to
		/// the socket specified by address.
		///
		/// The given host name is used for certificate verification.
		///
		/// The given Session is reused, if possible (client session
		/// caching is enabled for the given Context, and the server
		/// agrees to reuse the session).

	explicit SecureStreamSocket(const Socket& socket);
		/// Creates the SecureStreamSocket with the SocketImpl
		/// from another socket. The SocketImpl must be
		/// a SecureStreamSocketImpl, otherwise an InvalidArgumentException
		/// will be thrown.

	explicit SecureStreamSocket(Socket&& socket);
		/// Creates the SecureStreamSocket with the SocketImpl
		/// taken from another socket. The SocketImpl must be
		/// a SecureStreamSocketImpl, otherwise an InvalidArgumentException
		/// will be thrown and socket keeps its SocketImpl.

	SecureStreamSocket(const SecureStreamSocket& socket) noexcept;
		/// Creates the SecureStreamSocket with the SocketImpl
		/// from another socket.

	SecureStreamSocket(SecureStreamSocket&& socket) noexcept;
		/// Creates the SecureStreamSocket with the SocketImpl
		/// taken from another socket.

	~SecureStreamSocket() override;
		/// Destroys the StreamSocket.

	SecureStreamSocket& operator = (const Socket& socket);
		/// Assignment operator.
		///
		/// Releases the socket's SocketImpl and
		/// attaches the SocketImpl from the other socket and
		/// increments the reference count of the SocketImpl.

	SecureStreamSocket& operator = (Socket&& socket);
		/// Move assignment from another socket.
		///
		/// The SocketImpl must be a SecureStreamSocketImpl, otherwise
		/// an InvalidArgumentException will be thrown and neither
		/// socket changes.

	SecureStreamSocket& operator = (const SecureStreamSocket& socket) noexcept;
		/// Assignment operator.

	SecureStreamSocket& operator = (SecureStreamSocket&& socket) noexcept;
		/// Move assignment.

	[[nodiscard]] bool havePeerCertificate() const;
		/// Returns true iff the peer has presented a
		/// certificate.

	[[nodiscard]] X509Certificate peerCertificate() const;
		/// Returns the peer's X509 certificate.
		///
		/// Throws a SSLException if the peer did not
		/// present a certificate.

	void setPeerHostName(const std::string& hostName);
		/// Sets the peer's host name used for SNI and certificate validation.
		/// An internationalized host name in UTF-8 is encoded with DNS::encodeIDN()
		/// when used for SNI.

	[[nodiscard]] const std::string& getPeerHostName() const;
		/// Returns the peer's host name used for certificate validation.

	[[nodiscard]] static SecureStreamSocket attach(const StreamSocket& streamSocket);
		/// Creates a SecureStreamSocket over an existing socket
		/// connection. The given StreamSocket must be connected.
		/// A SSL handshake will be performed.
		///
		/// For a socket connected through a proxy tunnel, use the attach()
		/// overload with the tunneled argument; its pSession can be null.
		///
		/// If the given socket is itself a SecureStreamSocket, the
		/// TLS connection of the created socket runs inside the TLS
		/// connection of the given socket. This holds for all
		/// attach() functions.
		///
		/// NOTE: available() and poll() of a socket attached to a
		/// SecureStreamSocket do not see data that the given socket
		/// has received and the created socket has not processed, so
		/// they can report no data although receiveBytes() would
		/// return some.

	[[nodiscard]] static SecureStreamSocket attach(const StreamSocket& streamSocket, Context::Ptr pContext);
		/// Creates a SecureStreamSocket over an existing socket
		/// connection. The given StreamSocket must be connected.
		/// A SSL handshake will be performed.

	[[nodiscard]] static SecureStreamSocket attach(const StreamSocket& streamSocket, Context::Ptr pContext, Session::Ptr pSession);
		/// Creates a SecureStreamSocket over an existing socket
		/// connection. The given StreamSocket must be connected.
		/// A SSL handshake will be performed.
		///
		/// The given Session is reused, if possible (client session
		/// caching is enabled for the given Context, and the server
		/// agrees to reuse the session).

	[[nodiscard]] static SecureStreamSocket attach(const StreamSocket& streamSocket, const std::string& peerHostName);
		/// Creates a SecureStreamSocket over an existing socket
		/// connection. The given StreamSocket must be connected.
		/// A SSL handshake will be performed.

	[[nodiscard]] static SecureStreamSocket attach(const StreamSocket& streamSocket, const std::string& peerHostName, Context::Ptr pContext);
		/// Creates a SecureStreamSocket over an existing socket
		/// connection. The given StreamSocket must be connected.
		/// A SSL handshake will be performed.

	[[nodiscard]] static SecureStreamSocket attach(const StreamSocket& streamSocket, const std::string& peerHostName, Context::Ptr pContext, Session::Ptr pSession, bool tunneled = false);
		/// Creates a SecureStreamSocket over an existing socket
		/// connection. The given StreamSocket must be connected.
		/// A SSL handshake will be performed.
		///
		/// The given Session is reused, if possible (client session
		/// caching is enabled for the given Context, and the server
		/// agrees to reuse the session).
		///
		/// If tunneled is true, the connection to peerHostName goes
		/// through a proxy tunnel, and the host name check is never left
		/// out for a loopback peer (see Context::VERIFY_RELAXED).

	[[nodiscard]] Context::Ptr context() const;
		/// Returns the SSL context used by this socket.

	void setLazyHandshake(bool flag = true);
		/// Enable lazy SSL handshake. If enabled, the SSL handshake
		/// will be performed the first time date is sent or
		/// received over the connection.

	[[nodiscard]] bool getLazyHandshake() const;
		/// Returns true if setLazyHandshake(true) has been called.

	void verifyPeerCertificate();
		/// Performs post-connect (or post-accept) peer certificate validation,
		/// using the peer host name set with setPeerHostName(), or the peer's
		/// IP address string if no peer host name has been set.
		///
		/// This validation is performed automatically when the SSL handshake
		/// completes.

	void verifyPeerCertificate(const std::string& hostName);
		/// Performs post-connect (or post-accept) peer certificate validation
		/// using the given host name.
		///
		/// This method is an additional check against another host name; the
		/// validation against the host name set with setPeerHostName() before
		/// the SSL handshake is performed automatically. It can only be made
		/// after the SSL handshake has completed and the automatic validation
		/// has passed (see completeHandshake()).

	int completeHandshake();
		/// Completes the SSL handshake.
		///
		/// If the SSL connection was the result of an accept(),
		/// the server-side handshake is completed, otherwise
		/// a client-side handshake is performed.
		///
		/// Returns 1 if the handshake was successful, ERR_SSL_WANT_READ or
		/// ERR_SSL_WANT_WRITE if more data is required to complete the
		/// handshake. In this case, completeHandshake() should be called
		/// again, after the necessary condition has been met.
		///
		/// Once the handshake is complete, the peer certificate is validated
		/// as in verifyPeerCertificate(). Throws a CertificateValidationException
		/// if the certificate is not acceptable.
		///
		/// On the server side, no peer host name is set, so the certificate
		/// of a client must match the IP address of the client if the Context
		/// verifies client certificates (VERIFY_RELAXED or VERIFY_STRICT, with
		/// extended certificate verification enabled). With VERIFY_RELAXED,
		/// the address is not checked for a client on the local host.
		/// Throws a NetException if the peer has closed the connection and
		/// its address cannot be obtained.

	[[nodiscard]] Session::Ptr currentSession();
		/// Returns the SSL session of the current connection,
		/// for reuse in a future connection (if session caching
		/// is enabled).
		///
		/// If no connection is established, returns null.
		///
		/// For a TLS 1.3 connection, a session that can be reused
		/// only becomes available once the server has sent a session
		/// ticket, which happens with the first application data it
		/// writes. Calling this immediately after the handshake
		/// returns a session that cannot be resumed.

	void useSession(Session::Ptr pSession);
		/// Sets the SSL session to use for the next
		/// connection. Setting a previously saved Session
		/// object is necessary to enable session caching.
		///
		/// To remove the currently set session, a null pointer
		/// can be given.
		///
		/// Must be called before connect() to be effective.

	[[nodiscard]] bool sessionWasReused();
		/// Returns true iff a reused session was negotiated during
		/// the handshake.

	void abort();
		/// Aborts the SSL connection by closing the underlying
		/// TCP connection. No orderly SSL shutdown is performed.

protected:
	explicit SecureStreamSocket(SocketImpl* pImpl);

	friend class SecureServerSocket;
};


} // namespace Poco::Net


#endif // NetSSL_SecureStreamSocket_INCLUDED
