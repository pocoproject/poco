//
// PollSet.h
//
// Library: Net
// Package: Sockets
// Module:  PollSet
//
// Definition of the PollSet class.
//
// Copyright (c) 2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_PollSet_INCLUDED
#define Net_PollSet_INCLUDED


#include "Poco/Net/Socket.h"
#include <map>


namespace Poco::Net {


class PollSetImpl;


class Net_API PollSet
	/// A set of sockets that can be efficiently polled as a whole.
	///
	/// PollSet uses epoll on Linux, Android and Windows (wepoll), kqueue
	/// on macOS and FreeBSD, poll() on NetBSD, OpenBSD and Emscripten, and
	/// select() elsewhere.
	///
	/// Note: Where PollSet uses kqueue, a socket polled for POLL_ERROR
	/// alone is not reported, and errors are reported with POLL_READ or
	/// POLL_WRITE.
	///
	/// Note: Where PollSet uses kqueue, a PollSet created before fork()
	/// can only be destroyed in the child process.
	///
	/// Note: Where PollSet uses wepoll (Windows), a reset by the peer is
	/// reported as POLL_READ and POLL_ERROR, as on Linux.
{
public:
	enum Mode
	{
		POLL_READ  = Socket::SELECT_READ,
		POLL_WRITE = Socket::SELECT_WRITE,
		POLL_ERROR = Socket::SELECT_ERROR
	};

	using SocketModeMap = std::map<Poco::Net::Socket, int>;

	PollSet();
		/// Creates an empty PollSet.

	PollSet(const PollSet&) = delete;
	PollSet& operator = (const PollSet&) = delete;

	~PollSet();
		/// Destroys the PollSet.
		///
		/// Waits until a wakeUp() and a poll() in progress have returned.
		/// Ends the wait of the poll(), except where PollSet uses select().

	void add(const Poco::Net::Socket& socket, int mode);
		/// Adds the given socket to the set, for polling with
		/// the given mode, which can be an OR'd combination of
		/// POLL_READ, POLL_WRITE and POLL_ERROR.
		/// Subsequent socket additions to the PollSet are mode-cumulative,
		/// so the following code:
		///
		/// StreamSocket ss(SocketAddress::IPv4);
		/// PollSet ps;
		/// ps.add(ss, PollSet::POLL_READ);
		/// ps.add(ss, PollSet::POLL_WRITE);
		///
		/// shall result in the socket being monitored for read and write,
		/// equivalent to this:
		///
		/// ps.update(ss, PollSet::POLL_READ | PollSet::POLL_WRITE);
		///
		/// A socket added while poll() waits is polled by that wait,
		/// except where PollSet uses select(), which polls it from the
		/// next call of poll().
		///
		/// A socket with the descriptor of another socket in the set,
		/// such as a SecureStreamSocket attached to a connected
		/// StreamSocket, takes over the events of the descriptor;
		/// removing the other socket afterwards does not affect it.
		/// After its own removal, the other socket gets no events
		/// until it is added again.
		/// Where PollSet uses select(), both sockets are reported.
		///
		/// Throws an InvalidSocketException if the socket has no
		/// descriptor, for example because it has been closed, or if
		/// PollSet uses select() and the descriptor is not below FD_SETSIZE.

	void remove(const Poco::Net::Socket& socket);
		/// Removes the given socket from the set.
		///
		/// A socket is to be removed before it is closed. A socket that
		/// is closed while in the set stays in it until it is removed,
		/// and poll() does not report it.
		///
		/// A socket without a SocketImpl removes nothing.
		///
		/// Note: On platforms where PollSet uses poll(), such as Emscripten,
		/// a socket that is added with the descriptor number of a closed
		/// socket in the set replaces the closed socket.

	void update(const Poco::Net::Socket& socket, int mode);
		/// Updates the mode of the given socket. Any prior mode
		/// is overwritten.
		/// Updating socket is non-mode-cumulative.
		///
		/// The following code:
		///
		/// StreamSocket ss(SocketAddress::IPv4);
		/// PollSet ps;
		/// ps.add(ss, PollSet::POLL_READ);
		/// ps.update(ss, PollSet::POLL_WRITE);
		///
		/// shall result in the socket being monitored for write only.
		///
		/// A mode updated while poll() waits is polled by that wait,
		/// except where PollSet uses select(), which polls it from the
		/// next call of poll().
		///
		/// Throws an InvalidSocketException if the socket has no
		/// descriptor, for example because it has been closed, or if
		/// PollSet uses select() and the descriptor is not below
		/// FD_SETSIZE, and an IOException if the socket is not in the
		/// PollSet.

	[[nodiscard]] bool has(const Socket& socket) const;
		/// Returns true if socket is registered for polling.

	[[nodiscard]] bool empty() const;
		/// Returns true if no socket is registered for polling.

	[[nodiscard]] std::size_t size() const;
		/// Returns the number of sockets monitored.

	void clear();
		/// Removes all sockets from the PollSet.

	SocketModeMap poll(const Poco::Timespan& timeout);
		/// Waits until the state of at least one of the PollSet's sockets
		/// changes accordingly to its mode, or the timeout expires.
		/// Returns a PollMap containing the sockets that have had
		/// their state changed.
		///
		/// A negative timeout waits without limit, also when a signal
		/// interrupts the wait.

	void wakeUp();
		/// Wakes up a waiting PollSet.
		/// Any errors that occur during this call are ignored.
		/// On platforms/implementations where this functionality
		/// is not available, it does nothing.

private:
	PollSetImpl* _pImpl;
};


} // namespace Poco::Net


#endif // Net_PollSet_INCLUDED
