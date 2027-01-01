//
// Socket.cpp
//
// Library: Net
// Package: Sockets
// Module:  Socket
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/Socket.h"
#include "Poco/Net/StreamSocketImpl.h"
#include "Poco/Net/PollSet.h"
#include "Poco/Net/NetException.h"
#include "Poco/Timestamp.h"
#include "Poco/Error.h"
#include <algorithm>
#include <limits>
#include <string.h> // FD_SET needs memset on some platforms, so we can't use <cstring>
#include <utility>


#if defined(POCO_HAVE_FD_POLL)
	#include "Poco/SharedPtr.h"
	#ifndef _WIN32
		#include <poll.h>
	#endif
#elif !defined(POCO_HAVE_FD_EPOLL)
	#include "DescriptorSet.h"
#endif


namespace Poco::Net {


Socket::Socket():
	_pImpl(new StreamSocketImpl)
{
}


Socket::Socket(SocketImpl* pImpl):
	_pImpl(pImpl)
{
	poco_check_ptr (_pImpl);
}


Socket::Socket(const Socket& socket) noexcept:
	_pImpl(socket._pImpl)
{
	if (_pImpl != nullptr) _pImpl->duplicate();
}


Socket::Socket(Socket&& socket) noexcept:
	_pImpl(socket._pImpl)
{
	socket._pImpl = nullptr;
}


Socket Socket::fromFileDescriptor(poco_socket_t fd)
{
	Socket s;
	s.impl()->useFileDescriptor(fd);
	return s;
}


Socket& Socket::operator = (const Socket& socket) noexcept
{
	Socket tmp(socket);
	swap(*this, tmp);
	return *this;
}


Socket& Socket::operator = (Socket&& socket) noexcept
{
	Socket tmp(std::move(socket));
	swap(*this, tmp);
	return *this;
}


Socket::~Socket()
{
	if (_pImpl != nullptr) _pImpl->release();
}


void Socket::throwNoImpl()
{
	throw InvalidSocketException("the socket has no SocketImpl");
}


#if !defined(POCO_HAVE_FD_EPOLL)
namespace {


void checkDescriptors(const Socket::SocketList& sockets)
{
	// With epoll, select() uses PollSet::add(), which rejects a socket without a
	// descriptor, while poll() and select() ignore it; check here to reject it as well.
	if (std::any_of(sockets.begin(), sockets.end(), [](const Socket& s) { return s.impl()->sockfd() == POCO_INVALID_SOCKET; }))
		throw InvalidSocketException();
}


} // namespace
#endif


int Socket::select(SocketList& readList, SocketList& writeList, SocketList& exceptList, const Poco::Timespan& timeout)
{
#if defined(POCO_HAVE_FD_EPOLL)

	int epollSize = static_cast<int>(readList.size() + writeList.size() + exceptList.size());
	if (epollSize == 0) return 0;

	PollSet ps;
	for (const auto& s : readList) ps.add(s, PollSet::POLL_READ);
	for (const auto& s : writeList) ps.add(s, PollSet::POLL_WRITE);

	readList.clear();
	writeList.clear();
	exceptList.clear();

	PollSet::SocketModeMap sm = ps.poll(timeout);
	for (const auto& s : sm)
	{
		if (s.second & PollSet::POLL_READ) readList.push_back(s.first);
		if (s.second & PollSet::POLL_WRITE) writeList.push_back(s.first);
		if (s.second & PollSet::POLL_ERROR) exceptList.push_back(s.first);
	}

	return static_cast<int>(readList.size() + writeList.size() + exceptList.size());

#elif defined(POCO_HAVE_FD_POLL)
	using SharedPollArray = Poco::SharedPtr<pollfd, Poco::ReferenceCounter, Poco::ReleaseArrayPolicy<pollfd>>;
#ifdef _WIN32
	using nfds_t = ULONG;
#endif
	nfds_t nfd = static_cast<nfds_t>(readList.size() + writeList.size() + exceptList.size());

	if (0 == nfd) return 0;

	checkDescriptors(readList);
	checkDescriptors(writeList);

	SharedPollArray pPollArr = new pollfd[nfd]();

	int idx = 0;
	for (const auto& s: readList)
	{
		pPollArr[idx].fd = static_cast<int>(s.sockfd());
		pPollArr[idx++].events |= POLLIN;
	}

	SocketList::iterator begR = readList.begin();
	SocketList::iterator endR = readList.end();
	for (const auto& s: writeList)
	{
		SocketList::iterator pos = std::find(begR, endR, s);
		if (pos != endR)
		{
			pPollArr[pos-begR].events |= POLLOUT;
			--nfd;
		}
		else
		{
			pPollArr[idx].fd = static_cast<int>(s.sockfd());
			pPollArr[idx++].events |= POLLOUT;
		}
	}

	SocketList::iterator begW = writeList.begin();
	SocketList::iterator endW = writeList.end();
	for (const auto& s: exceptList)
	{
		SocketList::iterator pos = std::find(begR, endR, s);
		if (pos != endR) --nfd;
		else
		{
			SocketList::iterator pos = std::find(begW, endW, s);
			if (pos != endW) --nfd;
			else pPollArr[idx++].fd = static_cast<int>(s.sockfd());
		}
	}

	const bool infinite = timeout < 0;
	Poco::Timespan remainingTime(timeout);
	int rc;
	do
	{
		const int milliseconds = infinite ? -1 : static_cast<int>(std::min<Poco::Int64>(remainingTime.totalMilliseconds(), std::numeric_limits<int>::max()));
		Poco::Timestamp start;
#ifdef _WIN32
		rc = WSAPoll(pPollArr.get(), nfd, milliseconds);
#else
		rc = ::poll(pPollArr.get(), nfd, milliseconds);
#endif
		if (rc < 0 && SocketImpl::lastError() == POCO_EINTR && !infinite)
		{
			Poco::Timestamp end;
			Poco::Timespan waited = end - start;
			if (waited < remainingTime) remainingTime -= waited;
			else remainingTime = 0;
		}
	}
	while (rc < 0 && SocketImpl::lastError() == POCO_EINTR);
	if (rc < 0) SocketImpl::error();

	SocketList readyReadList;
	SocketList readyWriteList;
	SocketList readyExceptList;

	SocketList::iterator begE = exceptList.begin();
	SocketList::iterator endE = exceptList.end();
	for (nfds_t idx = 0; idx < nfd; ++idx)
	{
		SocketList::iterator slIt = std::find_if(begR, endR, Socket::FDCompare(static_cast<int>(pPollArr[idx].fd)));
		if (POLLIN & pPollArr[idx].revents && slIt != endR) readyReadList.push_back(*slIt);
		slIt = std::find_if(begW, endW, Socket::FDCompare(static_cast<int>(pPollArr[idx].fd)));
		if (POLLOUT & pPollArr[idx].revents && slIt != endW) readyWriteList.push_back(*slIt);
		slIt = std::find_if(begE, endE, Socket::FDCompare(static_cast<int>(pPollArr[idx].fd)));
		if (POLLERR & pPollArr[idx].revents && slIt != endE) readyExceptList.push_back(*slIt);
	}
	std::swap(readList, readyReadList);
	std::swap(writeList, readyWriteList);
	std::swap(exceptList, readyExceptList);
	return static_cast<int>(readList.size() + writeList.size() + exceptList.size());

#else

	checkDescriptors(readList);
	checkDescriptors(writeList);

	fd_set fdRead;
	fd_set fdWrite;
	fd_set fdExcept;
	int nfd = 0;
	FD_ZERO(&fdRead);
	for (const auto& s: readList)
	{
		poco_socket_t fd = s.sockfd();
		if (fd != POCO_INVALID_SOCKET)
		{
			if (static_cast<int>(fd) > nfd)
				nfd = static_cast<int>(fd);
			addToSet(fd, fdRead);
		}
	}
	FD_ZERO(&fdWrite);
	for (const auto& s: writeList)
	{
		poco_socket_t fd = s.sockfd();
		if (fd != POCO_INVALID_SOCKET)
		{
			if (static_cast<int>(fd) > nfd)
				nfd = static_cast<int>(fd);
			addToSet(fd, fdWrite);
		}
	}
	FD_ZERO(&fdExcept);
	for (const auto& s: exceptList)
	{
		poco_socket_t fd = s.sockfd();
		if (fd != POCO_INVALID_SOCKET)
		{
			if (static_cast<int>(fd) > nfd)
				nfd = static_cast<int>(fd);
			addToSet(fd, fdExcept);
		}
	}
	if (nfd == 0) return 0;
	const bool infinite = timeout < 0;
	Poco::Timespan remainingTime(timeout);
	int rc;
	do
	{
		struct timeval tv;
		tv.tv_sec  = static_cast<long>(remainingTime.totalSeconds());
		tv.tv_usec = static_cast<long>(remainingTime.useconds());
		Poco::Timestamp start;
		rc = ::select(nfd + 1, &fdRead, &fdWrite, &fdExcept, infinite ? nullptr : &tv);
		if (rc < 0 && SocketImpl::lastError() == POCO_EINTR && !infinite)
		{
			Poco::Timestamp end;
			Poco::Timespan waited = end - start;
			if (waited < remainingTime)
				remainingTime -= waited;
			else
				remainingTime = 0;
		}
	}
	while (rc < 0 && SocketImpl::lastError() == POCO_EINTR);
	if (rc < 0) SocketImpl::error();

	SocketList readyReadList;
	for (const auto& s: readList)
	{
		poco_socket_t fd = s.sockfd();
		if (fd != POCO_INVALID_SOCKET)
		{
			if (isInSet(fd, fdRead))
				readyReadList.push_back(s);
		}
	}
	std::swap(readList, readyReadList);
	SocketList readyWriteList;
	for (const auto& s: writeList)
	{
		poco_socket_t fd = s.sockfd();
		if (fd != POCO_INVALID_SOCKET)
		{
			if (isInSet(fd, fdWrite))
				readyWriteList.push_back(s);
		}
	}
	std::swap(writeList, readyWriteList);
	SocketList readyExceptList;
	for (const auto& s: exceptList)
	{
		poco_socket_t fd = s.sockfd();
		if (fd != POCO_INVALID_SOCKET)
		{
			if (isInSet(fd, fdExcept))
				readyExceptList.push_back(s);
		}
	}
	std::swap(exceptList, readyExceptList);
	return rc;

#endif // POCO_HAVE_FD_EPOLL
}


SocketBufVec Socket::makeBufVec(std::size_t size, std::size_t bufLen)
{
	SocketBufVec buf(size);
	for (auto& socketBuf: buf)
	{
		// TODO: use memory pool
		socketBuf = makeBuffer(malloc(bufLen), bufLen);
	}
	return buf;
}


void Socket::destroyBufVec(SocketBufVec& buf)
{
	for (auto& socketBuf: buf)
	{
#if defined(POCO_OS_FAMILY_WINDOWS)
		free(socketBuf.buf);
#elif defined(POCO_OS_FAMILY_UNIX)
		free(socketBuf.iov_base);
#endif
	}
	SocketBufVec().swap(buf);
}


SocketBuf Socket::makeBuffer(void* buffer, std::size_t length)
{
	SocketBuf ret;
#if defined(POCO_OS_FAMILY_WINDOWS)
	ret.buf = reinterpret_cast<char*>(buffer);
	ret.len = static_cast<ULONG>(length);
#elif defined(POCO_OS_FAMILY_UNIX)
	ret.iov_base = buffer;
	ret.iov_len = length;
#else
	throw NotImplementedException("Socket::makeBuffer(void*, size_t)");
#endif
	return ret;
}


SocketBufVec Socket::makeBufVec(const std::vector<char*>& vec)
{
	SocketBufVec buf(vec.size());
	SocketBufVec::iterator it = buf.begin();
	SocketBufVec::iterator end = buf.end();
	std::vector<char*>::const_iterator vIt = vec.begin();
	for (; it != end; ++it, ++vIt)
	{
		*it = makeBuffer(*vIt, strlen(*vIt));
	}
	return buf;
}


SocketBufVec Socket::makeBufVec(const std::vector<std::string>& vec)
{
	SocketBufVec buf(vec.size());
	SocketBufVec::iterator it = buf.begin();
	SocketBufVec::iterator end = buf.end();
	std::vector<std::string>::const_iterator vIt = vec.begin();
	for (; it != end; ++it, ++vIt)
	{
		char* c = const_cast<char*>(vIt->data());
		*it = makeBuffer(reinterpret_cast<void*>(c), vIt->size());
	}
	return buf;
}


int Socket::lastError()
{
	return SocketImpl::lastError();
}


std::string Socket::lastErrorDesc()
{
	return Error::getMessage(SocketImpl::lastError());
}


void Socket::error()
{
	SocketImpl::error();
}


} // namespace Poco::Net
