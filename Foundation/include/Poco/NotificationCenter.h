//
// NotificationCenter.h
//
// Library: Foundation
// Package: Notifications
// Module:  NotificationCenter
//
// Definition of the NotificationCenter class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_NotificationCenter_INCLUDED
#define Foundation_NotificationCenter_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Notification.h"
#include "Poco/RWLock.h"
#include "Poco/SharedPtr.h"
#include "Poco/NObserver.h"
#include <vector>
#include <cstddef>


namespace Poco {


class AbstractObserver;


class Foundation_API NotificationCenter
	/// A NotificationCenter is essentially a notification dispatcher.
	/// It notifies all observers of notifications meeting specific criteria.
	/// This information is encapsulated in Notification objects.
	/// Client objects register themselves with the notification center as observers of
	/// specific notifications posted by other objects. When an event occurs, an object
	/// posts an appropriate notification to the notification center. The notification
	/// center invokes the registered method on each matching observer, passing the notification
	/// as argument.
	///
	/// The order in which observers receive notifications is undefined.
	/// It is possible for the posting object and the observing object to be the same.
	/// The NotificationCenter delivers notifications to observers synchronously.
	/// In other words the postNotification() method does not return until all observers have
	/// received and processed the notification.
	/// If an observer throws an exception while handling a notification, the NotificationCenter
	/// stops dispatching the notification and postNotification() rethrows the exception.
	///
	/// In a multithreaded scenario, notifications are always delivered in the thread in which the
	/// notification was posted, which may not be the same thread in which an observer registered itself.
	///
	/// The NotificationCenter class is basically a C++ implementation of the NSNotificationCenter class
	/// found in Apple's Cocoa (or OpenStep).
	///
	/// While handling a notification, an observer (not an AsyncObserver) can unregister itself from the
	/// notification center, or it can register or unregister other observers. Observers added during a dispatch cycle
	/// will not receive the current notification.
	///
	/// The method receiving the notification is registered with addNObserver(), or with
	/// addObserver() and an NObserver. It receives the Notification in an AutoPtr and
	/// thus does not have to deal with object ownership issues:
	///     void MyClass::handleNotification(const AutoPtr<MyNotification>& pNf)
	///     {
	///         ...
	///     }
{
public:

	NotificationCenter();
		/// Creates the NotificationCenter.

	virtual ~NotificationCenter();
		/// Destroys the NotificationCenter.

	void addObserver(const AbstractObserver& observer);
		/// Registers an observer with the NotificationCenter.
		/// Usage:
		///     NObserver<MyClass, MyNotification> obs(*this, &MyClass::handleNotification);
		///     notificationCenter.addObserver(obs);
		///
		/// The observer is started before it is registered. An exception of its
		/// start() is passed on, and the observer is not registered.

	bool removeObserver(const AbstractObserver& observer);
		/// Unregisters an observer with the NotificationCenter.
		/// Returns true if the observer was registered.

	template <class C, class N>
	void addNObserver(C& object, void (C::*method)(const AutoPtr<N>&), bool (C::*matcher)(const std::string&) const = nullptr)
		/// Convenience method for registering an NObserver.
		/// Creates an NObserver<C, N> with optional matcher and registers it.
		/// Usage:
		///     notificationCenter.addNObserver(*this, &MyClass::handleNotification);
		///     notificationCenter.addNObserver(*this, &MyClass::handleNotification, &MyClass::matchNotification);
	{
		addObserver(NObserver<C, N>(object, method, matcher));
	}

	template <class C, class N>
	void removeNObserver(C& object, void (C::*method)(const AutoPtr<N>&), bool (C::*matcher)(const std::string&) const = nullptr)
		/// Convenience method for unregistering an NObserver.
		/// Removes the NObserver<C, N> with the given callback and matcher.
	{
		removeObserver(NObserver<C, N>(object, method, matcher));
	}

	[[nodiscard]] bool hasObserver(const AbstractObserver& observer) const;
		/// Returns true if the observer is registered with this NotificationCenter.

	virtual void postNotification(Notification::Ptr pNotification);
		/// Posts a notification to the NotificationCenter.
		/// The NotificationCenter then delivers the notification
		/// to all interested observers.
		/// If an observer throws an exception, dispatching terminates
		/// and the exception is rethrown to the caller.
		/// Ownership of the notification object is claimed and the
		/// notification is released before returning. Therefore,
		/// a call like
		///    notificationCenter.postNotification(new MyNotification);
		/// does not result in a memory leak.

	[[nodiscard]] bool hasObservers() const;
		/// Returns true iff there is at least one registered observer.
		///
		/// Can be used to improve performance if an expensive notification
		/// shall only be created and posted if there are any observers.

	[[nodiscard]] std::size_t countObservers() const;
		/// Returns the number of registered observers.

	[[nodiscard]] virtual int backlog() const;
		/// Returns the sum of queued notifications
		/// for all observers (applies only to asynchronous observers,
		/// regular observers post notifications synchronously and
		/// never have a backlog).

	[[nodiscard]] static NotificationCenter& defaultCenter();
		/// Returns a reference to the default
		/// NotificationCenter.

	void clear();
		/// Disables and removes all observers.
		///
		/// This can be called to ensure that no more
		/// notifications will be dispatched to observers,
		/// even if they are currently being dispatched.

protected:
	using AbstractObserverPtr = SharedPtr<AbstractObserver>;
	using ObserverList = std::vector<AbstractObserverPtr>;

	[[nodiscard]] RWLock& mutex()
	{
		return _mutex;
	}

	[[nodiscard]] ObserverList observersToNotify(const Notification::Ptr& pNotification) const;
	virtual void notifyObservers(Notification::Ptr& pNotification);
	virtual void observerRemoved(const AbstractObserverPtr& pObserver);
		/// Called after an observer has been disabled and removed.

private:

	ObserverList   _observers;
	mutable RWLock _mutex;
};
} // namespace Poco


#endif // Foundation_NotificationCenter_INCLUDED
