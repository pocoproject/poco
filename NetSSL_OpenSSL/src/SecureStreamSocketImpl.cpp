//
// SecureStreamSocketImpl.cpp
//
// Library: NetSSL_OpenSSL
// Package: SSLSockets
// Module:  SecureStreamSocketImpl
//
// Copyright (c) 2006-2010, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/SecureStreamSocketImpl.h"
#include "Poco/Net/SSLException.h"
#include "Poco/Thread.h"


namespace Poco::Net {


SecureStreamSocketImpl::SecureStreamSocketImpl(Context::Ptr pContext):
	_impl(new StreamSocketImpl, pContext),
	_lazyHandshake(false)
{
}


SecureStreamSocketImpl::SecureStreamSocketImpl(StreamSocketImpl* pStreamSocket, Context::Ptr pContext):
	_impl(pStreamSocket, pContext),
	_lazyHandshake(false)
{
	pStreamSocket->duplicate();
	reset(_impl.sockfd());
}


SecureStreamSocketImpl::~SecureStreamSocketImpl()
{
	try
	{
		reset();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


SocketImpl* SecureStreamSocketImpl::acceptConnection(SocketAddress& clientAddr)
{
	throw Poco::InvalidAccessException("Cannot acceptConnection() on a SecureStreamSocketImpl");
}


void SecureStreamSocketImpl::acceptSSL()
{
	_impl.acceptSSL();
}


void SecureStreamSocketImpl::connect(const SocketAddress& address)
{
	_impl.connect(address, !_lazyHandshake);
	reset(_impl.sockfd());
}


void SecureStreamSocketImpl::connect(const SocketAddress& address, const Poco::Timespan& timeout)
{
	_impl.connect(address, timeout, !_lazyHandshake);
	reset(_impl.sockfd());
}


void SecureStreamSocketImpl::connectNB(const SocketAddress& address)
{
	_impl.connectNB(address);
	reset(_impl.sockfd());
}


void SecureStreamSocketImpl::connectSSL()
{
	_impl.connectSSL(!_lazyHandshake);
}


void SecureStreamSocketImpl::bind(const SocketAddress& address, bool reuseAddress)
{
	_impl.bind(address, reuseAddress);
	reset(_impl.sockfd());
}


void SecureStreamSocketImpl::bind(const SocketAddress& address, bool reuseAddress, bool reusePort)
{
	_impl.bind(address, reuseAddress, reusePort);
	reset(_impl.sockfd());
}


void SecureStreamSocketImpl::bind6(const SocketAddress& address, bool reuseAddress, bool ipV6Only)
{
	_impl.bind6(address, reuseAddress, ipV6Only);
	reset(_impl.sockfd());
}


void SecureStreamSocketImpl::bind6(const SocketAddress& address, bool reuseAddress, bool reusePort, bool ipV6Only)
{
	_impl.bind6(address, reuseAddress, reusePort, ipV6Only);
	reset(_impl.sockfd());
}


void SecureStreamSocketImpl::listen(int backlog)
{
	throw Poco::InvalidAccessException("Cannot listen() on a SecureStreamSocketImpl");
}


void SecureStreamSocketImpl::close()
{
	reset();
	_impl.close();
}


poco_socket_t SecureStreamSocketImpl::releaseSocket()
{
	throw Poco::InvalidAccessException("Cannot releaseSocket() of a SecureStreamSocketImpl");
}


void SecureStreamSocketImpl::abort()
{
	reset();
	_impl.abort();
}


void SecureStreamSocketImpl::abortConnection()
{
	_impl.abortConnection();
}


int SecureStreamSocketImpl::sendBytes(const void* buffer, int length, int flags)
{
	return _impl.sendBytes(buffer, length, flags);
}


int SecureStreamSocketImpl::sendBytes(const SocketBufVec& buffers, int flags)
{
	throw Poco::InvalidAccessException("Cannot sendBytes() a SocketBufVec on a SecureStreamSocketImpl");
}


int SecureStreamSocketImpl::receiveBytes(void* buffer, int length, int flags)
{
	return _impl.receiveBytes(buffer, length, flags);
}


int SecureStreamSocketImpl::receiveBytes(SocketBufVec& buffers, int flags)
{
	throw Poco::InvalidAccessException("Cannot receiveBytes() into a SocketBufVec on a SecureStreamSocketImpl");
}


int SecureStreamSocketImpl::receiveBytes(Poco::Buffer<char>& buffer, int flags, const Poco::Timespan& timeout)
{
	throw Poco::InvalidAccessException("Cannot receiveBytes() into a Poco::Buffer on a SecureStreamSocketImpl");
}


int SecureStreamSocketImpl::sendTo(const void* buffer, int length, const SocketAddress& address, int flags)
{
	throw Poco::InvalidAccessException("Cannot sendTo() on a SecureStreamSocketImpl");
}


int SecureStreamSocketImpl::sendTo(const SocketBufVec& buffers, const SocketAddress& address, int flags)
{
	throw Poco::InvalidAccessException("Cannot sendTo() a SocketBufVec on a SecureStreamSocketImpl");
}


int SecureStreamSocketImpl::receiveFrom(void* buffer, int length, SocketAddress& address, int flags)
{
	throw Poco::InvalidAccessException("Cannot receiveFrom() on a SecureStreamSocketImpl");
}


int SecureStreamSocketImpl::receiveFrom(SocketBufVec& buffers, SocketAddress& address, int flags)
{
	throw Poco::InvalidAccessException("Cannot receiveFrom() into a SocketBufVec on a SecureStreamSocketImpl");
}


void SecureStreamSocketImpl::sendUrgent(unsigned char data)
{
	throw Poco::InvalidAccessException("Cannot sendUrgent() on a SecureStreamSocketImpl");
}


int SecureStreamSocketImpl::available()
{
	return _impl.available();
}


void SecureStreamSocketImpl::shutdownReceive()
{
}


int SecureStreamSocketImpl::shutdownSend()
{
	return _impl.shutdown();
}


int SecureStreamSocketImpl::shutdown()
{
	return _impl.shutdown();
}


bool SecureStreamSocketImpl::secure() const
{
	return true;
}


bool SecureStreamSocketImpl::havePeerCertificate() const
{
	X509* pCert = _impl.peerCertificate();
	if (pCert)
	{
		X509_free(pCert);
		return true;
	}
	else return false;
}


X509Certificate SecureStreamSocketImpl::peerCertificate() const
{
	X509* pCert = _impl.peerCertificate();
	if (pCert)
		return X509Certificate(pCert);
	else
		throw SSLException("No certificate available");
}


void SecureStreamSocketImpl::setLazyHandshake(bool flag)
{
	_lazyHandshake = flag;
}


bool SecureStreamSocketImpl::getLazyHandshake() const
{
	return _lazyHandshake;
}


void SecureStreamSocketImpl::verifyPeerCertificate()
{
	_impl.verifyPeerCertificate();
}


void SecureStreamSocketImpl::verifyPeerCertificate(const std::string& hostName)
{
	_impl.verifyPeerCertificate(hostName);
}


int SecureStreamSocketImpl::completeHandshake()
{
	return _impl.completeHandshake();
}


void SecureStreamSocketImpl::setBlocking(bool flag)
{
	_impl.socket()->setBlocking(flag);
}


bool SecureStreamSocketImpl::getBlocking() const
{
	return _impl.socket()->getBlocking();
}


void SecureStreamSocketImpl::setRawOption(int level, int option, const void* value, poco_socklen_t length)
{
	_impl.socket()->setRawOption(level, option, value, length);
}


void SecureStreamSocketImpl::getRawOption(int level, int option, void* value, poco_socklen_t& length)
{
	_impl.socket()->getRawOption(level, option, value, length);
}


} // namespace Poco::Net
