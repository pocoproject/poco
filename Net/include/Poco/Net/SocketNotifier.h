//
// SocketNotifier.h
//
// Library: Net
// Package: Reactor
// Module:  SocketNotifier
//
// Definition of the SocketNotifier class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_SocketNotifier_INCLUDED
#define Net_SocketNotifier_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/Socket.h"
#include "Poco/RefCountedObject.h"
#include "Poco/NotificationCenter.h"
#include <set>


namespace Poco::Net {


class Socket;
class SocketReactor;
class SocketNotification;


class Net_API SocketNotifier: public Poco::RefCountedObject
	/// This class is used internally by SocketReactor
	/// to notify registered event handlers of socket events.
{
public:
	explicit SocketNotifier(const Socket& socket);
		/// Creates the SocketNotifier for the given socket.

	void addObserver(SocketReactor* pReactor, const Poco::AbstractObserver& observer);
		/// Adds the given observer.

	[[nodiscard]] bool removeObserver(SocketReactor* pReactor, const Poco::AbstractObserver& observer);
		/// Removes the given observer. Returns true if it was registered.

	[[nodiscard]] bool hasObserver(const Poco::AbstractObserver& observer) const;
		/// Returns true if the given observer is registered.

	[[nodiscard]] bool accepts(SocketNotification* pNotification);
		/// Returns true if there is at least one observer for the given notification.

	void dispatch(SocketNotification* pNotification);
		/// Dispatches the notification to all observers.

	[[nodiscard]] bool hasObservers() const;
		/// Returns true if there are subscribers.

	[[nodiscard]] std::size_t countObservers() const;
		/// Returns the number of subscribers

	[[nodiscard]] Socket socket() const;
		/// Returns the socket.

	void disableObservers();
		/// Disables all observers, preventing any further
		/// handler calls even if notifications are in flight.

protected:
	~SocketNotifier() override;
		/// Destroys the SocketNotifier.

private:
	using EventSet = std::multiset<SocketNotification *>;
	using MutexType = Poco::FastMutex;
	using ScopedLock = MutexType::ScopedLock;

	EventSet                 _events;
	Poco::NotificationCenter _nc;
	Socket                   _socket;
	MutexType                _mutex;
};


//
// inlines
//
inline bool SocketNotifier::accepts(SocketNotification* pNotification)
{
	ScopedLock l(_mutex);
	return _events.find(pNotification) != _events.end();
}


inline bool SocketNotifier::hasObserver(const Poco::AbstractObserver& observer) const
{
	return _nc.hasObserver(observer);
}


inline bool SocketNotifier::hasObservers() const
{
	return _nc.hasObservers();
}


inline Socket SocketNotifier::socket() const
{
	return _socket;
}


inline std::size_t SocketNotifier::countObservers() const
{
	return _nc.countObservers();
}


} // namespace Poco::Net


#endif // Net_SocketNotifier_INCLUDED
