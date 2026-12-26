//
// EventDispatcher.h
//
// Library: RemotingNG
// Package: ORB
// Module:  EventDispatcher
//
// Definition of the EventDispatcher class.
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_EventDispatcher_INCLUDED
#define RemotingNG_EventDispatcher_INCLUDED


#include "Poco/RemotingNG/RemotingNG.h"
#include "Poco/RemotingNG/Transport.h"
#include "Poco/RemotingNG/EventFilter.h"
#include "Poco/RemotingNG/EventSubscriptionOwner.h"
#include "Poco/Clock.h"
#include "Poco/SharedPtr.h"
#include "Poco/AutoPtr.h"
#include "Poco/RefCountedObject.h"
#include "Poco/Mutex.h"
#include "Poco/Any.h"
#include <map>


namespace Poco::RemotingNG {


class ORB;


class RemotingNG_API EventDispatcher: public Poco::RefCountedObject
	/// The EventDispatcher is responsible for delivering
	/// events fired by service objects to remote subscribers.
	///
	/// Event dispatching and delivery in RemotingNG works as follows:
	/// If a service object has events, the corresponding RemoteObject class 
	/// will have a delegate member function for every service object
	/// event, as well as providing all the events itself (inherited from the
	/// interface class). During construction of the RemoteObject, its delegates
	/// will be bound to the service objects' events. The delegates will then
	/// simply fire the RemoteObject's event, when invoked.
	/// 
	/// The EventDispatcher subclass for a specific service will have
	/// delegate functions for all service object events, which will
	/// be bound to the RemoteObject's events. The EventDispatcher class
	/// maintains a list of event subscribers. When an event is fired,
	/// the EventDispatcher's delegate will dispatch the event to
	/// all registered event subscribers, using a Transport. This works
	/// in a very similar way to a Proxy.
	///
	/// Each subscriber has attributes: name-value pairs kept in the Transport
	/// for its events, which stay with the subscription when it changes its
	/// owner. The member functions for the attributes create that Transport
	/// if needed, and throw what its creation throws; they throw a
	/// Poco::NotFoundException if the subscriber is not known, or if the
	/// owner of its subscription is gone. They wait while an event is
	/// delivered, so an EventFilter, an EventSubscriptionOwner or a Transport
	/// must not call them during a delivery.
{
public:
	using Ptr = Poco::AutoPtr<EventDispatcher>;
	using NameValueMap = Transport::NameValueMap;

	EventDispatcher(const std::string& protocol);
		/// Creates an EventDispatcher. 

	~EventDispatcher() override;
		/// Destroys the EventDispatcher.

	EventDispatcher(const EventDispatcher&) = delete;
	EventDispatcher& operator = (const EventDispatcher&) = delete;

	void subscribe(const std::string& subscriberURI, const std::string& endpointURI, Poco::Clock expireTime = 0);
		/// Registers a remote EventSubscriber identified by
		/// the given subscriberURI. Events will be sent to the
		/// specified endpoint, which must be a proper RemotingNG URI.
		/// Depending on the actual transport-specific events implementation,
		/// subscriberURI and endpointURI may be the same or different.
		///
		/// If a non-null expireTime is given, the subscription will automatically
		/// expire at the time given in expireTime.
		///
		/// If a subscription with the given subscriberURI already exists,
		/// the expireTime of the existing subscription will be updated,
		/// and events go to the given endpoint from then on. If the owner
		/// of the subscription sends its events over a connection of its
		/// own, the endpoint only names the subscriber: the events stay on
		/// the owner's connection.

	void unsubscribe(const std::string& subscriberURI);
		/// Unregisters the remote EventSubscriber identified
		/// by the given URI.
		///
		/// Throws a Poco::NotFoundException if no subscription exists.

	[[nodiscard]] bool trySubscribe(const std::string& subscriberURI, const std::string& endpointURI, Poco::Clock expireTime = 0);
		/// Does what subscribe() does, but does not wait if the
		/// EventDispatcher is busy, which it is for as long as it
		/// delivers an event: then nothing is changed, and false
		/// is returned.
		///
		/// For a caller that must not wait for the delivery of an
		/// event to end, such as a thread which the reply to that
		/// event has to pass.

	[[nodiscard]] bool tryUnsubscribe(const std::string& subscriberURI);
		/// Does what unsubscribe() does, but does not wait if the
		/// EventDispatcher is busy: then nothing is changed, and
		/// false is returned.
		///
		/// Throws a Poco::NotFoundException if no subscription exists.

	void subscribe(const std::string& subscriberURI, const std::string& endpointURI, Poco::Clock expireTime, EventSubscriptionOwner::Ptr pOwner);
		/// Does what subscribe() without an owner does, for the given owner,
		/// which must not be null. The subscription then belongs to pOwner.
		///
		/// A subscription that has not expired and belongs to another owner is
		/// changed only if that owner yields to pOwner; otherwise nothing is
		/// changed and a NoPermissionException is thrown.
		///
		/// A subscription that changes its owner gets a new Transport at its
		/// next event, from the new owner, with the attributes of the previous
		/// one.

	void unsubscribe(const std::string& subscriberURI, EventSubscriptionOwner::Ptr pOwner);
		/// Does what unsubscribe() without an owner does, for the given owner,
		/// which must not be null, under the same condition as
		/// subscribe() with an owner.

	[[nodiscard]] bool trySubscribe(const std::string& subscriberURI, const std::string& endpointURI, Poco::Clock expireTime, EventSubscriptionOwner::Ptr pOwner);
		/// Does what subscribe() with an owner does, but does not wait if
		/// the EventDispatcher is busy: then nothing is changed, and false
		/// is returned.

	[[nodiscard]] bool tryUnsubscribe(const std::string& subscriberURI, EventSubscriptionOwner::Ptr pOwner);
		/// Does what unsubscribe() with an owner does, but does not wait if
		/// the EventDispatcher is busy: then nothing is changed, and false
		/// is returned.

	[[nodiscard]] bool authenticationRequired() const;
		/// Returns true if only a subscriber that has authenticated may
		/// subscribe to the events; always true if a permission is set.
		///
		/// The EventDispatcher does not check this itself: the Transport
		/// that accepts a subscription does, before it calls subscribe().

	[[nodiscard]] const std::string& permission() const;
		/// Returns the permission a subscriber needs, or an empty string.
		/// The Transport checks it, like authenticationRequired().

	template <typename T>
	void setEventFilter(const std::string& subscriberURI, const std::string& event, typename EventFilter<T>::Ptr pFilter)
		/// Sets an event filter for the given subscriber and event.
		///
		/// If pFilter is null, removes the filter.
	{
		if (pFilter)
			setEventFilterImpl(subscriberURI, event, pFilter);
		else
			removeEventFilter(subscriberURI, event);
	}
	
	void removeEventFilter(const std::string& subscriberURI, const std::string& event);
		/// Removes the event filter for the given subscriber and event.

	[[nodiscard]] const std::string& protocol() const;
		/// Returns the protocol to be used for delivering
		/// event messages to subscribers.

	void setAttribute(const std::string& subscriberURI, const std::string& name, const std::string& value);
		/// Adds or modifies the attribute with the given name of the subscriber.

	[[nodiscard]] std::string getAttribute(const std::string& subscriberURI, const std::string& name, const std::string& deflt);
		/// Returns the value of the attribute with the given name of the subscriber,
		/// or the given default value if the subscriber has no such attribute.

	[[nodiscard]] bool hasAttribute(const std::string& subscriberURI, const std::string& name);
		/// Returns true if the subscriber has an attribute with the given name.

	void removeAttribute(const std::string& subscriberURI, const std::string& name);
		/// Removes the attribute with the given name of the subscriber.
		/// Does nothing if the subscriber has no such attribute.
		
protected:	
	[[nodiscard]] Transport& transportForSubscriber(const std::string& subscriberURI);
		/// Returns the Transport object for communicating
		/// with the remote EventSubscriber identified by the 
		/// given URI.
		///
		/// Throws a Poco::NotFoundException if the subscriber is not known,
		/// or if the owner of its subscription is gone.
		
	void setAuthenticationRequired(bool required);
		/// Sets whether the events go only to a subscriber that has
		/// authenticated.
		///
		/// For the constructor of a subclass: it is not synchronized, and must
		/// be called before the EventDispatcher is shared.

	void setPermission(const std::string& permission);
		/// Sets the permission a subscriber needs.
		///
		/// For the constructor of a subclass: it is not synchronized, and must
		/// be called before the EventDispatcher is shared.

	void setEventFilterImpl(const std::string& subscriberURI, const std::string& event, const Poco::Any& filter);
		/// Sets the event filter for the given subscriber and event.
		///
		/// If the given filter is empty, removes the filter.
		
	using FilterMap = std::map<std::string, Poco::Any>;
	
	template <typename T>
	[[nodiscard]] bool accept(const FilterMap& filters, const std::string& event, const T& value)
	{
		FilterMap::const_iterator it = filters.find(event);
		if (it != filters.end())
		{
			typename EventFilter<T>::Ptr pFilter = Poco::AnyCast<typename EventFilter<T>::Ptr>(it->second);
			return pFilter->accept(value);
		}
		return true;
	}

	struct SubscriberInfo: public Poco::RefCountedObject
	{
		using Ptr = Poco::AutoPtr<SubscriberInfo>;
		
		std::string     endpoint;
		Transport::Ptr  pTransport;
		Poco::Clock     expireTime;
		FilterMap       filters;
		EventSubscriptionOwner::Ptr pOwner;
		bool            staleTransport = false; // pTransport was made for a previous owner
	};
	using SubscriberMap = std::map<std::string, SubscriberInfo::Ptr>;

	SubscriberMap   _subscribers;
	Poco::FastMutex _mutex;

private:
	void addSubscriber(const std::string& subscriberURI, const std::string& endpointURI, Poco::Clock expireTime, EventSubscriptionOwner::Ptr pOwner = nullptr);
		/// Registers the subscriber, or gives its subscription the new
		/// expireTime. The mutex is locked by the caller.
		///
		/// With a non-null pOwner, checks the ownership of the subscription
		/// and gives it to pOwner.

	void removeSubscriber(const std::string& subscriberURI, EventSubscriptionOwner::Ptr pOwner = nullptr);
		/// Unregisters the subscriber. The mutex is locked by the caller.
		///
		/// With a non-null pOwner, checks the ownership of the subscription.
		///
		/// Throws a Poco::NotFoundException if no subscription exists.

	void setOwner(const Poco::AutoPtr<Poco::RefCountedObject>& pOwner);
		/// Keeps the object whose events this dispatcher forwards alive for the
		/// lifetime of the dispatcher. The ORB calls this when the dispatcher is
		/// registered: generated dispatchers hold the remote object by plain pointer
		/// and unsubscribe from its events in their destructor, so the object must
		/// not be destroyed while a dispatcher reference is held elsewhere.

	std::string _protocol;
	Poco::AutoPtr<Poco::RefCountedObject> _pOwner;
	bool _authenticationRequired = false;
	std::string _permission;

	friend class ORB;
};


//
// inlines
//
inline const std::string& EventDispatcher::protocol() const
{
	return _protocol;
}


inline bool EventDispatcher::authenticationRequired() const
{
	return _authenticationRequired || !_permission.empty();
}


inline const std::string& EventDispatcher::permission() const
{
	return _permission;
}


} // namespace Poco::RemotingNG


#endif // RemotingNG_EventDispatcher_INCLUDED
