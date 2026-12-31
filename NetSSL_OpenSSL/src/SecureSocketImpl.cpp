//
// SecureSocketImpl.cpp
//
// Library: NetSSL_OpenSSL
// Package: SSLSockets
// Module:  SecureSocketImpl
//
// Copyright (c) 2006-2010, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/SecureSocketImpl.h"
#include "Poco/Net/SSLException.h"
#include "Poco/Net/SSLManager.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/X509Certificate.h"
#include "Poco/Net/Utility.h"
#include "Poco/Net/SecureStreamSocket.h"
#include "Poco/Net/SecureStreamSocketImpl.h"
#include "Poco/Net/StreamSocketImpl.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/DNS.h"
#include "Poco/Net/NetException.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Format.h"
#include "Poco/String.h"
#include <openssl/x509v3.h>
#include <openssl/err.h>
#include <algorithm>
#include <cerrno>
#include <mutex>
#include <utility>


using Poco::IOException;
using Poco::TimeoutException;
using Poco::InvalidArgumentException;
using Poco::NumberFormatter;
using Poco::Timespan;


namespace
{
	// The longest time that shutdown() of a blocking socket waits for the
	// close_notify alert of the peer.
	const Poco::Timespan SHUTDOWN_WAIT(1, 0);

	// The longest time that shutdown() waits for another thread to leave
	// its call on the socket before it takes that thread as blocked.
	const Poco::Timespan LOCK_WAIT(0, 100000);

	// The number of sends and receives on an underlying secure socket that
	// SSL calls of this thread have in progress.
	thread_local int nestedSocketIO = 0;

	struct NestedSocketIO
	{
		NestedSocketIO() { ++nestedSocketIO; }
		~NestedSocketIO() { --nestedSocketIO; }
	};

	// Called before an SSL operation, so that SocketImpl::lastError()
	// afterwards cannot hold the error code of an unrelated earlier call.
	void clearSSLErrors()
	{
		// An SSL call of a TLS connection that runs inside another one puts
		// the reason of a fatal error on the queue before it sends the alert
		// through the underlying secure socket: the queue is not cleared there.
		if (nestedSocketIO == 0) ::ERR_clear_error();
#if defined(_WIN32)
		WSASetLastError(0);
#else
		errno = 0;
#endif
	}
}


namespace Poco::Net {


SecureSocketImpl::SecureSocketImpl(Poco::AutoPtr<SocketImpl> pSocketImpl, Context::Ptr pContext):
	_pSSL(nullptr),
	_pSocket(pSocketImpl),
	_pContext(pContext),
	_aborted(false)
{
	poco_check_ptr (_pSocket);
	poco_check_ptr (_pContext);
}


SecureSocketImpl::~SecureSocketImpl()
{
	try
	{
		close();
		reset();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


SocketImpl* SecureSocketImpl::acceptConnection(SocketAddress& clientAddr)
{
	poco_assert (_pSSL == nullptr);

	StreamSocket ss(_pSocket->acceptConnection(clientAddr));
	Poco::AutoPtr<SecureStreamSocketImpl> pSecureStreamSocketImpl = new SecureStreamSocketImpl(Poco::AutoPtr<StreamSocketImpl>(static_cast<StreamSocketImpl*>(ss.impl()), true), _pContext);
	pSecureStreamSocketImpl->acceptSSL();
	pSecureStreamSocketImpl->duplicate();
	return pSecureStreamSocketImpl;
}


void SecureSocketImpl::acceptSSL()
{
	poco_assert (_pSSL == nullptr);

	LockT l(_mutex);

	BIO* pBIO = createBIO();
	if (pBIO == nullptr) throw SSLException("Cannot create BIO object");

	_pSSL = ::SSL_new(_pContext->sslContext());
	if (_pSSL == nullptr)
	{
		::BIO_free(pBIO);
		throw SSLException("Cannot create SSL object");
	}

	/* A TLS 1.3 server sends session tickets at handshake completion. If the
	 * client sends its data and closes without reading, the ticket write fails
	 * with EPIPE and the handshake is reported as failed even though the peer
	 * completed it.
	 * With OpenSSL >= 3.0 tickets are therefore always suppressed here; when the
	 * session cache is enabled, one is requested later, immediately before the
	 * first application data write (see sendBytes()).
	 * Older OpenSSL has no way to request a ticket after the handshake, so for
	 * TLS 1.3 resumption there the handshake-time tickets have to be kept, at
	 * the price of reinstating the failure described above. */
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	const bool suppressTickets = true;
#else
	const bool suppressTickets = !_pContext->sessionCacheEnabled();
#endif
	if (suppressTickets && 1 != SSL_set_num_tickets(_pSSL, 0))
	{
		::BIO_free(pBIO);
		::SSL_free(_pSSL);
		_pSSL = nullptr;
		throw SSLException("Cannot disable session tickets");
	}

	::SSL_set_bio(_pSSL, pBIO, pBIO);
	::SSL_set_accept_state(_pSSL);
	if (1 != ::SSL_set_ex_data(_pSSL, SSLManager::instance().socketIndex(), this))
	{
		::SSL_free(_pSSL);
		_pSSL = nullptr;
		throw SSLException("Cannot store the socket in the SSL object", Utility::getLastError());
	}
	_needHandshake = true;
	_pendingWrite = false;
	_fatalError = false;
	_aborted = false;
	_bioEOF = false;
}


void SecureSocketImpl::connect(const SocketAddress& address, bool performHandshake)
{
	if (_pSSL != nullptr) reset();

	poco_assert (_pSSL == nullptr);

	_pSocket->connect(address);
	connectSSL(performHandshake);
}


void SecureSocketImpl::connect(const SocketAddress& address, const Poco::Timespan& timeout, bool performHandshake)
{
	if (_pSSL != nullptr) reset();

	poco_assert (_pSSL == nullptr);

	_pSocket->connect(address, timeout);
	Poco::Timespan receiveTimeout = _pSocket->getReceiveTimeout();
	Poco::Timespan sendTimeout = _pSocket->getSendTimeout();
	_pSocket->setReceiveTimeout(timeout);
	_pSocket->setSendTimeout(timeout);
	try
	{
		connectSSL(performHandshake);
	}
	catch (...)
	{
		// the socket gets its own timeouts back also when there is no connection
		try
		{
			_pSocket->setReceiveTimeout(receiveTimeout);
			_pSocket->setSendTimeout(sendTimeout);
		}
		catch (Poco::Exception&)
		{
		}
		throw;
	}
	_pSocket->setReceiveTimeout(receiveTimeout);
	_pSocket->setSendTimeout(sendTimeout);
}


void SecureSocketImpl::connectNB(const SocketAddress& address)
{
	if (_pSSL != nullptr) reset();

	poco_assert (_pSSL == nullptr);

	_pSocket->connectNB(address);
	connectSSL(false);
}


void SecureSocketImpl::connectSSL(bool performHandshake)
{
	poco_assert (_pSSL == nullptr);
	poco_assert (_pSocket->initialized());

	LockT l(_mutex);

	::BIO* pBIO = createBIO();
	if (pBIO == nullptr) throw SSLException("Cannot create SSL BIO object");

	_pSSL = ::SSL_new(_pContext->sslContext());
	if (_pSSL == nullptr)
	{
		::BIO_free(pBIO);
		throw SSLException("Cannot create SSL object");
	}
	::SSL_set_bio(_pSSL, pBIO, pBIO);
	_pendingWrite = false;
	_fatalError = false;
	_aborted = false;
	_bioEOF = false;

	try
	{
		if (1 != ::SSL_set_ex_data(_pSSL, SSLManager::instance().socketIndex(), this))
			throw SSLException("Cannot store the socket in the SSL object", Utility::getLastError());

		if (!_peerHostName.empty())
		{
			const char* pHostName = _peerHostName.c_str();
			std::string encodedHostName;
			if (DNS::isIDN(_peerHostName))
			{
				try
				{
					encodedHostName = DNS::encodeIDN(_peerHostName);
					pHostName = encodedHostName.c_str();
				}
				catch (const DNSException& exc)
				{
					throw SSLException("Cannot set the peer host name for SNI", exc.message());
				}
			}
			if (1 != SSL_set_tlsext_host_name(_pSSL, pHostName))
				throw SSLException("Cannot set the peer host name for SNI", Utility::getLastError());
		}

		if(_pContext->ocspStaplingResponseVerificationEnabled())
		{
			if (1 != SSL_set_tlsext_status_type(_pSSL, TLSEXT_STATUSTYPE_ocsp))
				throw SSLException("Cannot request an OCSP stapling response", Utility::getLastError());
		}

		if (_pSession != nullptr && _pSession->isResumable())
		{
			::SSL_set_session(_pSSL, _pSession->sslSession());
		}

		::SSL_set_connect_state(_pSSL);
		if (performHandshake && _pSocket->getBlocking())
		{
			const int ret = handshakeWithDeadline(_pSocket->getReceiveTimeout());
			// The peer is verified once the handshake is complete: anything
			// else that handleError() lets pass is no connection.
			if (handleError(ret) != 1)
				throw SSLException("TLS handshake not completed");
			verifyPeerCertificate();
		}
		else
		{
			_needHandshake = true;
		}
	}
	catch (...)
	{
		::SSL_free(_pSSL);
		_pSSL = nullptr;
		throw;
	}
}


BIO* SecureSocketImpl::createBIO()
{
	if (!_pSocket->secure())
	{
		BIO* pBIO = ::BIO_new(BIO_s_socket());
		if (pBIO != nullptr) BIO_set_fd(pBIO, static_cast<int>(_pSocket->sockfd()), BIO_NOCLOSE);
		return pBIO;
	}

	// Created once and never freed: SSL objects may use it for as long as
	// the process runs.
	static BIO_METHOD* const pMethod = []
	{
		const int index = ::BIO_get_new_index();
		if (index == -1) throw SSLException("Cannot create BIO type");
		BIO_METHOD* pNewMethod = ::BIO_meth_new(index | BIO_TYPE_SOURCE_SINK, "Poco::Net::SocketImpl");
		if (pNewMethod == nullptr) throw SSLException("Cannot create BIO method");
		::BIO_meth_set_write(pNewMethod, &SecureSocketImpl::bioWrite);
		::BIO_meth_set_read(pNewMethod, &SecureSocketImpl::bioRead);
		::BIO_meth_set_ctrl(pNewMethod, &SecureSocketImpl::bioCtrl);
		return pNewMethod;
	}();

	BIO* pBIO = ::BIO_new(pMethod);
	if (pBIO != nullptr)
	{
		::BIO_set_data(pBIO, this);
		::BIO_set_init(pBIO, 1);
	}
	return pBIO;
}


template <typename IO>
int SecureSocketImpl::socketIO(BIO* pBIO, int direction, IO&& io)
{
	BIO_clear_retry_flags(pBIO);
	try
	{
		NestedSocketIO nested;
		const int rc = io();
		if (rc == 0 && direction == BIO_FLAGS_READ) _bioEOF = true;
		if (rc >= 0) return rc;

		// The underlying socket is non-blocking: the SSL call ends with
		// the same request to the caller.
		if (rc == SecureStreamSocket::ERR_SSL_WANT_READ)
			direction = BIO_FLAGS_READ;
		else if (rc == SecureStreamSocket::ERR_SSL_WANT_WRITE)
			direction = BIO_FLAGS_WRITE;
		BIO_set_flags(pBIO, direction | BIO_FLAGS_SHOULD_RETRY);
	}
	catch (Poco::TimeoutException&)
	{
		// The caller of the SSL call counts the time and reports the timeout.
		BIO_set_flags(pBIO, direction | BIO_FLAGS_SHOULD_RETRY);
	}
	catch (...)
	{
		// An exception must not pass through OpenSSL: handleError() rethrows it.
		_bioException = std::current_exception();
	}
	return -1;
}


int SecureSocketImpl::bioWrite(BIO* pBIO, const char* buffer, int length)
{
	SecureSocketImpl* pThis = static_cast<SecureSocketImpl*>(::BIO_get_data(pBIO));
	return pThis->socketIO(pBIO, BIO_FLAGS_WRITE, [&] { return pThis->_pSocket->sendBytes(buffer, length); });
}


int SecureSocketImpl::bioRead(BIO* pBIO, char* buffer, int length)
{
	SecureSocketImpl* pThis = static_cast<SecureSocketImpl*>(::BIO_get_data(pBIO));
	return pThis->socketIO(pBIO, BIO_FLAGS_READ, [&] { return pThis->_pSocket->receiveBytes(buffer, length); });
}


long SecureSocketImpl::bioCtrl(BIO* pBIO, int cmd, long larg, void* parg)
{
	switch (cmd)
	{
	case BIO_CTRL_FLUSH:
		// sendBytes() of the underlying socket does not buffer
		return 1;
	case BIO_CTRL_EOF:
		// OpenSSL takes a read that returns 0 as an end of the stream only
		// if the BIO confirms it, and otherwise as a failed read.
		return static_cast<SecureSocketImpl*>(::BIO_get_data(pBIO))->_bioEOF ? 1 : 0;
	default:
		return 0;
	}
}


void SecureSocketImpl::bind(const SocketAddress& address, bool reuseAddress)
{
	poco_check_ptr (_pSocket);

	_pSocket->bind(address, reuseAddress);
}


void SecureSocketImpl::bind(const SocketAddress& address, bool reuseAddress, bool reusePort)
{
	poco_check_ptr (_pSocket);

	_pSocket->bind(address, reuseAddress, reusePort);
}


void SecureSocketImpl::bind6(const SocketAddress& address, bool reuseAddress, bool ipV6Only)
{
	poco_check_ptr (_pSocket);

	_pSocket->bind6(address, reuseAddress, ipV6Only);
}


void SecureSocketImpl::bind6(const SocketAddress& address, bool reuseAddress, bool reusePort, bool ipV6Only)
{
	poco_check_ptr (_pSocket);

	_pSocket->bind6(address, reuseAddress, reusePort, ipV6Only);
}


void SecureSocketImpl::listen(int backlog)
{
	poco_check_ptr (_pSocket);

	_pSocket->listen(backlog);
}


int SecureSocketImpl::shutdown()
{
	if (_pSSL != nullptr)
	{
		// The mutex is also held for a moment by a call that does not wait
		// for the peer, so only a thread that keeps it counts as blocked.
		if (!_mutex.tryLock(static_cast<long>(LOCK_WAIT.totalMilliseconds())))
		{
			// Another thread is inside an SSL call on this connection, so no
			// close_notify alert can be sent. An abort of the TCP connection,
			// unlike the TLS shutdown of an underlying secure socket, ends that
			// call, which could otherwise hold the mutex as long as the peer likes.
			_pSocket->abortConnection();
			return 0;
		}
		UnLockT l(_mutex, std::adopt_lock);
		// a failed handshake frees the SSL object under the lock
		if (_pSSL == nullptr) return 0;
		if (_fatalError || _aborted)
		{
			// OpenSSL does not allow SSL_shutdown() after a fatal error, and
			// after abortConnection() the alert would be a write to a closed
			// connection, which raises SIGPIPE.
			l.unlock();
			try
			{
				_pSocket->shutdownSend();
			}
			catch (NetException&)
			{
				// the connection is gone, there is nothing left to shut down
			}
			return 0;
		}
		if (_needHandshake || ::SSL_in_init(_pSSL) != 0)
		{
			// No close_notify alert can be sent before the handshake is complete.
			// With an underlying secure socket, the TCP connection is shut down,
			// not only its TLS connection.
			_pSocket->SocketImpl::shutdown();
			return 0;
		}

		int shutdownState = ::SSL_get_shutdown(_pSSL);
		bool shutdownSent = (shutdownState & SSL_SENT_SHUTDOWN) == SSL_SENT_SHUTDOWN;
		if (!shutdownSent)
		{
			int rc = 0;
			if (_pSocket->getBlocking())
			{
				// For blocking sockets, perform bidirectional shutdown
				// to ensure all data is received by the peer before closing.
				// The wait for the close_notify alert of the peer has its own
				// limit: a peer that never answers would otherwise hold close()
				// and the destructor for the whole receive timeout.
				const Poco::Timespan wait = std::min(_pSocket->getReceiveTimeout(), SHUTDOWN_WAIT);
				// The own close_notify alert is sent on the blocking socket,
				// so that the send timeout is its limit.
				clearSSLErrors();
				rc = ::SSL_shutdown(_pSSL);
				/* The close_notify alert stays behind the unsent TLS record,
				 * so the peer cannot answer it. */
				if (rc == 0 && !_pendingWrite && wait > 0)
				{
					Poco::Timestamp tsStart;
					// A blocking SSL_shutdown() returns only when a single read finds
					// no data within the receive timeout, so the time is counted here.
					_pSocket->setBlocking(false);
					try
					{
						// SSL_shutdown() comes before each wait: the alert of the peer
						// may already be buffered, for example decrypted by an
						// underlying secure socket, where poll() does not see it.
						while (true)
						{
							clearSSLErrors();
							rc = ::SSL_shutdown(_pSSL);
							if (rc == 1) break;
							int mode = Poco::Net::Socket::SELECT_READ;
							if (rc < 0)
							{
								int err = ::SSL_get_error(_pSSL, rc);
								if (err == SSL_ERROR_WANT_WRITE)
									mode = Poco::Net::Socket::SELECT_WRITE;
								else if (err != SSL_ERROR_WANT_READ)
									break;
							}
							const Poco::Timespan remaining = wait - tsStart.elapsed();
							if (remaining <= 0 || !_pSocket->poll(remaining, mode)) break;
						}
						_pSocket->setBlocking(true);
					}
					catch (Poco::IOException&)
					{
						// An I/O error during the wait, on Windows also a close() of
						// another thread, is a fatal error.
						try
						{
							_pSocket->setBlocking(true);
						}
						catch (Poco::Exception&)
						{
						}
						_fatalError = true;
						l.unlock();
						try
						{
							_pSocket->shutdownSend();
						}
						catch (NetException&)
						{
							// the connection is gone, there is nothing left to shut down
						}
						return 0;
					}
					catch (...)
					{
						try
						{
							_pSocket->setBlocking(true);
						}
						catch (Poco::Exception&)
						{
						}
						throw;
					}
				}
				if (rc < 0)
				{
					// The close_notify alert was sent; only the one of the peer
					// did not arrive in time, which SSL_shutdown() reports as 0.
					if (::SSL_get_error(_pSSL, rc) == SSL_ERROR_WANT_READ)
						rc = 0;
					else
					{
						try
						{
							rc = handleError(rc);
						}
						catch (Poco::IOException&)
						{
						}
						catch (Poco::TimeoutException&)
						{
						}
					}
				}
			}
			else
			{
				// For non-blocking sockets, call SSL_shutdown() once.
				clearSSLErrors();
				rc = ::SSL_shutdown(_pSSL);
				if (rc < 0)
				{
					if (SocketImpl::lastError() == POCO_EWOULDBLOCK)
						rc = SecureStreamSocket::ERR_SSL_WOULD_BLOCK;
					else
					{
						try
						{
							rc = handleError(rc);
						}
						catch (Poco::IOException&)
						{
						}
						catch (Poco::TimeoutException&)
						{
							// ETIMEDOUT is reported as a TimeoutException, which is not an IOException
						}
					}
				}
			}
			if (_fatalError)
			{
				// The connection failed in this call: take the fatal error path.
				l.unlock();
				return shutdown();
			}

			l.unlock();

			if (rc >= 0)
			{
				_pSocket->shutdownSend();
			}
			return rc;
		}
		else
		{
			return (shutdownState & SSL_RECEIVED_SHUTDOWN) == SSL_RECEIVED_SHUTDOWN;
		}
	}
	return 1;
}


void SecureSocketImpl::close()
{
	try
	{
		shutdown();
	}
	catch (...)
	{
	}
#if !defined(_WIN32)
	// Close the descriptor only after a thread blocked on this socket has left
	// the call that shutdown() ended: a descriptor opened in between could get
	// the same number, and the call would continue on it. On Windows shutdown()
	// does not end a poll() that begins after it; closing the descriptor does.
	LockT l(_mutex);
#endif
	_pSocket->close();
}


int SecureSocketImpl::sendBytes(const void* buffer, int length, int flags)
{
	poco_assert (_pSocket->initialized());
	poco_check_ptr (_pSSL);

	int rc;

	LockT l(_mutex);

	if (_needHandshake)
	{
		rc = completeHandshakeLocked();
		if (rc == 0)
			throw SSLConnectionUnexpectedlyClosedException();
		else if (rc != 1)
			return rc;
	}
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	if (_ticketPending)
	{
		/* The ticket is queued, not written, and goes out with the data below.
		 * The return value is ignored: it also reports "not applicable", which
		 * is the case for every connection below TLS 1.3. */
		::SSL_new_session_ticket(_pSSL);
		_ticketPending = false;
	}
#endif
	const auto sendTimeout = _pSocket->getSendTimeout();
	Poco::Timestamp tsStart;
	while (true)
	{
		clearSSLErrors();
		rc = ::SSL_write(_pSSL, buffer, length);
		bool interrupted = false;
		if (!mustRetry(rc, interrupted))
			break;

		// a signal does not end a send that has no timeout
		if (!(interrupted && sendTimeout == 0) && tsStart.isElapsed(sendTimeout.totalMicroseconds()))
		{
			_pendingWrite = true;
			throw Poco::TimeoutException();
		}
	};
	if (rc <= 0)
	{
		rc = handleError(rc);
		if (rc == 0) throw SSLConnectionUnexpectedlyClosedException();
	}
	_pendingWrite = (rc == SecureStreamSocket::ERR_SSL_WANT_WRITE);
	return rc;
}


int SecureSocketImpl::receiveBytes(void* buffer, int length, int flags)
{
	poco_assert (_pSocket->initialized());
	poco_check_ptr (_pSSL);

	int rc;

	LockT l(_mutex);

	if (_needHandshake)
	{
		rc = completeHandshakeLocked();
		if (rc != 1)
			return rc;
	}

	// The timeout check below prevents an infinite retry loop when
	// the socket becomes invalid (e.g. closed by the OS during app
	// backgrounding on mobile platforms). See GH #3557.
	// With default (unset) receive timeout, isElapsed(0) returns
	// true immediately, breaking the loop on the first failed retry,
	// unless a signal interrupted the read.
	const auto recvTimeout = _pSocket->getReceiveTimeout();
	Poco::Timestamp tsStart;
	while (true)
	{
		clearSSLErrors();
		if (flags & MSG_PEEK)
		{
			rc = SSL_peek(_pSSL, buffer, length);
		}
		else
		{
			rc = SSL_read(_pSSL, buffer, length);
		}
		bool interrupted = false;
		if (!mustRetry(rc, interrupted))
			break;

		if (!(interrupted && recvTimeout == 0) && tsStart.isElapsed(recvTimeout.totalMicroseconds()))
			throw Poco::TimeoutException();
	};
	if (rc <= 0)
	{
		return handleError(rc);
	}
	return rc;
}


int SecureSocketImpl::available() const
{
	poco_check_ptr (_pSSL);

	LockT l(_mutex);

	return ::SSL_pending(_pSSL);
}


int SecureSocketImpl::completeHandshake()
{
	LockT l(_mutex);

	return completeHandshakeLocked();
}


int SecureSocketImpl::completeHandshakeLocked()
{
	poco_assert (_pSocket->initialized());
	poco_check_ptr (_pSSL);

	const int rc = handshakeWithDeadline(_pSocket->getReceiveTimeout());
	if (rc <= 0)
	{
		return handleError(rc);
	}
	// The handshake stays pending when the peer is not accepted, so that
	// no later call sends or receives data on the connection.
	verifyPeerCertificate();
	_needHandshake = false;
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	/* Request the ticket suppressed in acceptSSL() only once, and only in
	 * sendBytes(): SSL_new_session_ticket() puts the connection back into the
	 * handshake state until the ticket is written, and SSL_shutdown() fails
	 * while in that state. Deferring it to the write keeps the state alive
	 * only across the call that immediately flushes it. */
	_ticketPending = ::SSL_is_server(_pSSL) && _pContext->sessionCacheEnabled();
#endif
	return rc;
}


int SecureSocketImpl::handshakeWithDeadline(const Poco::Timespan& timeout)
{
	int rc;
	Poco::Timestamp tsStart;
	if (timeout <= 0 || !_pSocket->getBlocking())
	{
		while (true)
		{
			// SSL_get_error() inspects the thread's error queue (OpenSSL < 4.0): an entry
			// left there by unrelated code would turn a retry condition into a fatal error.
			clearSSLErrors();
			rc = ::SSL_do_handshake(_pSSL);
			bool interrupted = false;
			if (!mustRetry(rc, interrupted))
				break;

			// Without a timeout the first failed retry ends the handshake,
			// so that a socket that has become invalid cannot keep the
			// loop going (GH #3557). A retry after a signal is not such
			// a failure.
			if (!(interrupted && timeout == 0) && tsStart.isElapsed(timeout.totalMicroseconds()))
				throw Poco::TimeoutException();
		};
		return rc;
	}

	// A blocking SSL_do_handshake() returns only when a single read finds
	// no data within the receive timeout: a peer that sends one byte at a
	// time would keep it going. The time is therefore counted here.
	_pSocket->setBlocking(false);
	try
	{
		while (true)
		{
			clearSSLErrors();
			rc = ::SSL_do_handshake(_pSSL);
			if (rc > 0)
				break;

			bool interrupted = false;
			int mode = 0;
			const int sslError = ::SSL_get_error(_pSSL, rc);
			if (sslError == SSL_ERROR_WANT_READ)
				mode = Poco::Net::Socket::SELECT_READ;
			else if (sslError == SSL_ERROR_WANT_WRITE)
				mode = Poco::Net::Socket::SELECT_WRITE;
			else if (!mustRetry(rc, interrupted))
				break;

			const Poco::Timespan remaining = timeout - tsStart.elapsed();
			if (remaining <= 0)
				throw Poco::TimeoutException();
			if (mode != 0)
			{
#if defined(_WIN32)
				// close() of another thread does not wait for this call, and it
				// does not end a poll() while a duplicate of the socket handle is
				// open: the short wait lets the next poll() find the closed socket
				// and throw.
				static_cast<void>(_pSocket->poll(std::min(remaining, LOCK_WAIT), mode));
#else
				static_cast<void>(_pSocket->poll(remaining, mode));
#endif
			}
		};
	}
	catch (...)
	{
		try
		{
			_pSocket->setBlocking(true);
		}
		catch (Poco::Exception&)
		{
		}
		throw;
	}
	_pSocket->setBlocking(true);
	return rc;
}


void SecureSocketImpl::verifyPeerCertificate()
{
	// Without verification the peer address is not needed, and it is no
	// longer available once the peer has reset the connection.
	if (_pContext->verificationMode() == Context::VERIFY_NONE)
		return;

	if (_peerHostName.empty())
		verifyPeerCertificate(_pSocket->peerAddress().host().toString());
	else
		verifyPeerCertificate(_peerHostName);
}


void SecureSocketImpl::verifyPeerCertificate(const std::string& hostName)
{
	long certErr = verifyPeerCertificateImpl(hostName);
	if (certErr != X509_V_OK)
	{
		std::string msg = Utility::convertCertificateError(certErr);
		throw CertificateValidationException("Unacceptable certificate from " + hostName, msg);
	}
}


long SecureSocketImpl::verifyPeerCertificateImpl(const std::string& hostName)
{
	Context::VerificationMode mode = _pContext->verificationMode();
	if (mode == Context::VERIFY_NONE)
	{
		return X509_V_OK;
	}

#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	::X509* pCert = ::SSL_get1_peer_certificate(_pSSL);
#else
	::X509* pCert = ::SSL_get_peer_certificate(_pSSL);
#endif
	if (pCert == nullptr)
	{
		// OpenSSL does not run its verification when the peer sends no
		// certificate. A client certificate is optional unless OpenSSL
		// itself requires it (VERIFY_STRICT); a server without a
		// certificate is not authenticated at all.
		bool isServer = _pSSL != nullptr && ::SSL_is_server(_pSSL) == 1;
		return isServer ? X509_V_OK : X509_V_ERR_APPLICATION_VERIFICATION;
	}
	X509Certificate cert(pCert);

	if (!_pContext->extendedCertificateVerificationEnabled())
	{
		return X509_V_OK;
	}
	if (mode != Context::VERIFY_STRICT && isLocalHost(hostName) && !_tunneled)
	{
		// The name alone does not say where the connection ends: the host name
		// check is left out only for a loopback peer address, and never for a
		// tunneled connection, whose peer address is the one of the proxy.
		const SocketAddress peer = _pSocket->peerAddress();
		if ((peer.family() == SocketAddress::IPv4 || peer.family() == SocketAddress::IPv6) && peer.host().isLoopback())
		{
			return X509_V_OK;
		}
	}
	return cert.verify(hostName) ? X509_V_OK : X509_V_ERR_APPLICATION_VERIFICATION;
}


bool SecureSocketImpl::isLocalHost(const std::string& hostName)
{
	// No name resolution: an answer of the name service must not decide
	// whether the host name of a certificate is checked.
	if (Poco::icompare(hostName, "localhost") == 0)
	{
		return true;
	}
	IPAddress address;
	return IPAddress::tryParse(hostName, address) && address.isLoopback();
}


X509* SecureSocketImpl::peerCertificate() const
{
	LockT l(_mutex);

	if (_pSSL == nullptr)
		return nullptr;

#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	return ::SSL_get1_peer_certificate(_pSSL);
#else
	return ::SSL_get_peer_certificate(_pSSL);
#endif
}


bool SecureSocketImpl::mustRetry(int rc, bool& interrupted)
{
	interrupted = false;
	if (rc <= 0)
	{
		// an exception of the underlying secure socket is final
		if (_bioException != nullptr) return false;

		static const Poco::Timespan pollTimeout(0, 100000);

		int sslError = ::SSL_get_error(_pSSL, rc);
		int socketError = _pSocket->lastError();
		switch (sslError)
		{
		case SSL_ERROR_WANT_READ:
			if (_pSocket->getBlocking())
			{
				interrupted = socketError == POCO_EINTR;
				static_cast<void>(_pSocket->poll(pollTimeout, Poco::Net::Socket::SELECT_READ));
				return true;
			}
			break;
		case SSL_ERROR_WANT_WRITE:
			if (_pSocket->getBlocking())
			{
				interrupted = socketError == POCO_EINTR;
				static_cast<void>(_pSocket->poll(pollTimeout, Poco::Net::Socket::SELECT_WRITE));
				return true;
			}
			break;
		case SSL_ERROR_SYSCALL:
			// On POSIX systems, OpenSSL reports EINTR as a retry condition.
			// On Windows, WSAEINTR means that an abort or a closesocket() of
			// another thread has cancelled the call: there is nothing to retry.
			return socketError == POCO_EAGAIN;
		default:
			// every other result is final
			break;
		}
	}
	return false;
}


int SecureSocketImpl::handleError(int rc)
{
	if (rc > 0) return rc;

	if (_bioException != nullptr)
	{
		_fatalError = true;
		std::rethrow_exception(std::exchange(_bioException, nullptr));
	}

	int sslError = ::SSL_get_error(_pSSL, rc);
	int socketError = SocketImpl::lastError();

	switch (sslError)
	{
	case SSL_ERROR_ZERO_RETURN:
		return 0;
	case SSL_ERROR_WANT_READ:
		return SecureStreamSocket::ERR_SSL_WANT_READ;
	case SSL_ERROR_WANT_WRITE:
		return SecureStreamSocket::ERR_SSL_WANT_WRITE;
	case SSL_ERROR_WANT_CONNECT:
	case SSL_ERROR_WANT_ACCEPT:
	case SSL_ERROR_WANT_X509_LOOKUP:
		// these should not occur
		_fatalError = true;
		poco_bugcheck();
		return rc;
	// SSL_GET_ERROR(3ossl):
	// On an unexpected EOF, versions before OpenSSL 3.0 returned
	// SSL_ERROR_SYSCALL, nothing was added to the error stack, and
	// errno was 0.  Since OpenSSL 3.0 the returned error is
	// SSL_ERROR_SSL with a meaningful error on the error stack.
	// However, we still need to check for socket errors in both
	// cases with OpenSSL 3.0 or later.
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	case SSL_ERROR_SSL:
		// fallthrough to handle socket errors first
#endif
	case SSL_ERROR_SYSCALL:
#if defined(_WIN32)
		// A send or receive that timed out leaves the connection usable. On
		// Windows the timeout of a blocking socket is reported this way.
		if (sslError != SSL_ERROR_SYSCALL || socketError != POCO_ETIMEDOUT)
			_fatalError = true;
#else
		// ETIMEDOUT from a send or receive means that the TCP connection is dead.
		_fatalError = true;
#endif
		if (socketError)
		{
			if (socketError == POCO_EWOULDBLOCK)
				return SecureStreamSocket::ERR_SSL_WOULD_BLOCK;
			else
				SocketImpl::error(socketError);
		}
		[[fallthrough]];
	default:
		{
			_fatalError = true;
			long lastError = ::ERR_peek_last_error();
			::ERR_clear_error();
			std::string msg;
			if (lastError)
			{
				char buffer[256];
				::ERR_error_string_n(lastError, buffer, sizeof(buffer));
				msg = buffer;
			}
			// SSL_GET_ERROR(3ossl):
			// On an unexpected EOF, versions before OpenSSL 3.0 returned
			// SSL_ERROR_SYSCALL, nothing was added to the error stack, and
			// errno was 0.  Since OpenSSL 3.0 the returned error is
			// SSL_ERROR_SSL with a meaningful error on the error stack.
			// SSL_ERROR_SYSCALL without an error on the stack and without a
			// socket error is an unexpected EOF with every version.
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
			if (sslError == SSL_ERROR_SSL || lastError == 0)
#else
			if (lastError == 0)
#endif
			{
				if (rc == 0)
				{
					// Most web browsers do this, don't report an error
					if (_pContext->isForServerUse())
						return 0;
					else
						throw SSLConnectionUnexpectedlyClosedException(msg);
				}
				else if (rc == -1)
				{
					throw SSLConnectionUnexpectedlyClosedException(msg);
				}
				else
				{
					SecureStreamSocketImpl::error(Poco::format("The BIO reported an error: %d", rc));
				}
			}
			else if (lastError)
			{
				throw SSLException(msg);
			}
		}
		break;
	}
	return rc;
}


void SecureSocketImpl::setPeerHostName(const std::string& peerHostName)
{
	_peerHostName = peerHostName;
}


void SecureSocketImpl::reset()
{
	if (_pSSL != nullptr)
	{
		LockT l(_mutex);

		::SSL_set_ex_data(_pSSL, SSLManager::instance().socketIndex(), nullptr);
		::SSL_free(_pSSL);
		_pSSL = nullptr;
		_ticketPending = false;
		_pendingWrite = false;
		_fatalError = false;
		_aborted = false;
		_bioEOF = false;
		_bioException = nullptr;
	}
}


void SecureSocketImpl::abort()
{
#if defined(_WIN32)
	// a shutdown ends no call of another thread that waits, and fails during a connect
	_pSocket->abortConnection();
#else
	// the TCP connection, also under an underlying secure socket
	_pSocket->SocketImpl::shutdown();
#endif
}


void SecureSocketImpl::abortConnection()
{
	_aborted = true;
	_pSocket->abortConnection();
}


Session::Ptr SecureSocketImpl::currentSession()
{
	if (_pSession == nullptr && _pSSL != nullptr)
	{
		SSL_SESSION* pSession = SSL_get1_session(_pSSL);
		if (pSession != nullptr)
		{
			_pSession = new Session(pSession);
		}
	}
	return _pSession;
}


void SecureSocketImpl::useSession(Session::Ptr pSession)
{
	_pSession = pSession;
}


bool SecureSocketImpl::sessionWasReused()
{
	if (_pSSL != nullptr)
	{
		LockT l(_mutex);
		return ::SSL_session_reused(_pSSL) != 0;
	}

	return false;
}


int SecureSocketImpl::onSessionCreated(SSL* pSSL, SSL_SESSION* pSession)
{
	void* pEx = ::SSL_get_ex_data(pSSL, SSLManager::instance().socketIndex());
	if (pEx != nullptr)
	{
		SecureSocketImpl* pThis = reinterpret_cast<SecureSocketImpl*>(pEx);
		pThis->_pSession = new Session(pSession);
		return 1;
	}
	else return 0;
}


} // namespace Poco::Net
