//
// PollSet.cpp
//
// Library: Net
// Package: Sockets
// Module:  PollSet
//
// Copyright (c) 2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/PollSet.h"
#include "Poco/Net/SocketImpl.h"
#include "Poco/Net/NetException.h"
#include <algorithm>
#include <limits>


namespace Poco::Net {


#if defined(POCO_HAVE_FD_EPOLL) || defined(POCO_HAVE_FD_POLL)


namespace {


int pollMilliseconds(const Poco::Timespan& remainingTime)
	/// Returns the remaining time in milliseconds for epoll_wait() and poll(),
	/// limited to INT_MAX; a negative time is returned as -1, which they take
	/// as no timeout.
{
	if (remainingTime < 0) return -1;
	return static_cast<int>(std::min<Poco::Int64>(remainingTime.totalMilliseconds(), std::numeric_limits<int>::max()));
}


} // namespace


#endif


} // namespace Poco::Net


#if defined(POCO_HAVE_FD_EPOLL)
#include "PollSet_EPOLL.cpp"
#elif defined(POCO_HAVE_FD_POLL)
#include "PollSet_POLL.cpp"
#else
#include "PollSet_SELECT.cpp"
#endif


namespace Poco::Net {


namespace
{
	void checkDescriptor(const Socket& socket)
	{
		// The poll() and select() implementations ignore a socket without a
		// descriptor, while epoll_ctl() fails; checking here makes all of them reject it.
		const SocketImpl* pImpl = socket.impl();
		poco_check_ptr (pImpl);
		if (pImpl->sockfd() == POCO_INVALID_SOCKET) throw InvalidSocketException();
	}
}


PollSet::PollSet():
	_pImpl(new PollSetImpl)
{
}


PollSet::~PollSet()
{
	delete _pImpl;
}


void PollSet::add(const Socket& socket, int mode)
{
	checkDescriptor(socket);
	_pImpl->add(socket, mode);
}


void PollSet::remove(const Socket& socket)
{
	_pImpl->remove(socket);
}


void PollSet::update(const Socket& socket, int mode)
{
	checkDescriptor(socket);
	_pImpl->update(socket, mode);
}


bool PollSet::has(const Socket& socket) const
{
	return _pImpl->has(socket);
}


bool PollSet::empty() const
{
	return _pImpl->empty();
}


void PollSet::clear()
{
	_pImpl->clear();
}


PollSet::SocketModeMap PollSet::poll(const Poco::Timespan& timeout)
{
	return _pImpl->poll(timeout);
}


int PollSet::count() const
{
	return static_cast<int>(_pImpl->size());
}


std::size_t PollSet::size() const
{
	return _pImpl->size();
}


void PollSet::wakeUp()
{
	_pImpl->wakeUp();
}


} // namespace Poco::Net
