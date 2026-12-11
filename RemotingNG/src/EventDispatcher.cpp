//
// EventDispatcher.cpp
//
// Library: RemotingNG
// Package: ORB
// Module:  EventDispatcher
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RemotingNG/EventDispatcher.h"
#include "Poco/RemotingNG/TransportFactoryManager.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/Exception.h"


namespace
{
	class Unlocker
		/// Unlocks a mutex that tryLock() has locked.
	{
	public:
		explicit Unlocker(Poco::FastMutex& mutex):
			_mutex(mutex)
		{
		}

		~Unlocker()
		{
			_mutex.unlock();
		}

		Unlocker(const Unlocker&) = delete;
		Unlocker& operator = (const Unlocker&) = delete;

	private:
		Poco::FastMutex& _mutex;
	};

	void checkOwner(const std::string& subscriberURI, Poco::Clock expireTime, const Poco::RemotingNG::EventSubscriptionOwner::Ptr& pCurrentOwner, const Poco::RemotingNG::EventSubscriptionOwner& owner)
		/// Throws a NoPermissionException if the subscription has not
		/// expired and owner may not change it.
	{
		const bool expired = expireTime != 0 && expireTime < Poco::Clock();
		if (expired || pCurrentOwner == nullptr || pCurrentOwner == &owner || pCurrentOwner->yieldsTo(owner)) return;
		throw Poco::RemotingNG::NoPermissionException("event subscriber", subscriberURI);
	}
}


namespace Poco::RemotingNG {


EventDispatcher::EventDispatcher(const std::string& protocol):
	_protocol(protocol)
{
}


EventDispatcher::~EventDispatcher() = default;


void EventDispatcher::setOwner(const Poco::AutoPtr<Poco::RefCountedObject>& pOwner)
{
	_pOwner = pOwner;
}


void EventDispatcher::subscribe(const std::string& subscriberURI, const std::string& endpointURI, Poco::Clock expireTime)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	addSubscriber(subscriberURI, endpointURI, expireTime);
}


void EventDispatcher::unsubscribe(const std::string& subscriberURI)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	removeSubscriber(subscriberURI);
}


bool EventDispatcher::trySubscribe(const std::string& subscriberURI, const std::string& endpointURI, Poco::Clock expireTime)
{
	if (!_mutex.tryLock()) return false;
	Unlocker unlocker(_mutex);

	addSubscriber(subscriberURI, endpointURI, expireTime);
	return true;
}


bool EventDispatcher::tryUnsubscribe(const std::string& subscriberURI)
{
	if (!_mutex.tryLock()) return false;
	Unlocker unlocker(_mutex);

	removeSubscriber(subscriberURI);
	return true;
}


void EventDispatcher::subscribe(const std::string& subscriberURI, const std::string& endpointURI, Poco::Clock expireTime, EventSubscriptionOwner::Ptr pOwner)
{
	poco_check_ptr (pOwner);

	Poco::FastMutex::ScopedLock lock(_mutex);

	addSubscriber(subscriberURI, endpointURI, expireTime, pOwner);
}


void EventDispatcher::unsubscribe(const std::string& subscriberURI, EventSubscriptionOwner::Ptr pOwner)
{
	poco_check_ptr (pOwner);

	Poco::FastMutex::ScopedLock lock(_mutex);

	removeSubscriber(subscriberURI, pOwner);
}


bool EventDispatcher::trySubscribe(const std::string& subscriberURI, const std::string& endpointURI, Poco::Clock expireTime, EventSubscriptionOwner::Ptr pOwner)
{
	poco_check_ptr (pOwner);

	if (!_mutex.tryLock()) return false;
	Unlocker unlocker(_mutex);

	addSubscriber(subscriberURI, endpointURI, expireTime, pOwner);
	return true;
}


bool EventDispatcher::tryUnsubscribe(const std::string& subscriberURI, EventSubscriptionOwner::Ptr pOwner)
{
	poco_check_ptr (pOwner);

	if (!_mutex.tryLock()) return false;
	Unlocker unlocker(_mutex);

	removeSubscriber(subscriberURI, pOwner);
	return true;
}


void EventDispatcher::setAuthenticationRequired(bool required)
{
	_authenticationRequired = required;
}


void EventDispatcher::setPermission(const std::string& permission)
{
	_permission = permission;
}


void EventDispatcher::addSubscriber(const std::string& subscriberURI, const std::string& endpointURI, Poco::Clock expireTime, EventSubscriptionOwner::Ptr pOwner)
{
	SubscriberMap::iterator it = _subscribers.find(subscriberURI);
	if (it == _subscribers.end())
	{
		SubscriberInfo::Ptr pInfo = new SubscriberInfo;
		pInfo->endpoint = endpointURI;
		pInfo->expireTime = expireTime;
		pInfo->pOwner = pOwner;
		_subscribers[subscriberURI] = pInfo;
	}
	else 
	{
		if (pOwner != nullptr)
		{
			checkOwner(subscriberURI, it->second->expireTime, it->second->pOwner, *pOwner);
			// The Transport of the previous owner is replaced at its next use, not here:
			// creating the new owner's can fail, and a change of the subscription must not.
			if (it->second->pOwner != pOwner && it->second->pTransport != nullptr) it->second->staleTransport = true;
			it->second->pOwner = pOwner;
		}
		if (it->second->endpoint != endpointURI)
		{
			// The subscriber renews its subscription from another endpoint,
			// for example over a new connection. The Transport keeps the
			// attributes of the subscriber.
			it->second->endpoint = endpointURI;
			if (it->second->pTransport != nullptr && !it->second->staleTransport)
			{
				it->second->pTransport->disconnect();
				it->second->pTransport->connect(endpointURI);
			}
		}
		it->second->expireTime = expireTime;
	}
}


void EventDispatcher::removeSubscriber(const std::string& subscriberURI, EventSubscriptionOwner::Ptr pOwner)
{
	SubscriberMap::iterator it = _subscribers.find(subscriberURI);
	if (it != _subscribers.end())
	{
		if (pOwner != nullptr) checkOwner(subscriberURI, it->second->expireTime, it->second->pOwner, *pOwner);
		_subscribers.erase(it);
	}
	else throw Poco::NotFoundException("event subscriber", subscriberURI);
}


void EventDispatcher::setEventFilterImpl(const std::string& subscriberURI, const std::string& event, const Poco::Any& filter)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	SubscriberMap::iterator it = _subscribers.find(subscriberURI);
	if (it != _subscribers.end())
	{
		it->second->filters[event] = filter;
	}
	else throw Poco::NotFoundException("event subscriber", subscriberURI);
}


void EventDispatcher::removeEventFilter(const std::string& subscriberURI, const std::string& event)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	SubscriberMap::iterator it = _subscribers.find(subscriberURI);
	if (it != _subscribers.end())
	{
		it->second->filters.erase(event);
	}
}


void EventDispatcher::setAttribute(const std::string& subscriberURI, const std::string& name, const std::string& value)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	transportForSubscriber(subscriberURI).setAttribute(name, value);
}


std::string EventDispatcher::getAttribute(const std::string& subscriberURI, const std::string& name, const std::string& deflt)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	return transportForSubscriber(subscriberURI).getAttribute(name, deflt);
}


bool EventDispatcher::hasAttribute(const std::string& subscriberURI, const std::string& name)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	return transportForSubscriber(subscriberURI).hasAttribute(name);
}


void EventDispatcher::removeAttribute(const std::string& subscriberURI, const std::string& name)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	transportForSubscriber(subscriberURI).removeAttribute(name);
}


Transport& EventDispatcher::transportForSubscriber(const std::string& subscriberURI)
{
	// Note: the mutex will have already been locked by the caller
	
	static TransportFactoryManager& tfm = TransportFactoryManager::instance();
	
	SubscriberMap::iterator it = _subscribers.find(subscriberURI);
	if (it != _subscribers.end())
	{
		// Events go to the address of the subscriber, which may belong to someone else once its owner is gone.
		if (it->second->pOwner != nullptr && it->second->pOwner->gone()) throw Poco::NotFoundException("event subscriber", subscriberURI);
		if (it->second->pTransport == nullptr || it->second->staleTransport)
		{
			Transport::Ptr pTransport;
			if (it->second->pOwner != nullptr) pTransport = it->second->pOwner->createEventTransport(it->second->endpoint);
			if (pTransport == nullptr) pTransport = tfm.createTransport(_protocol, it->second->endpoint);
			// The attributes belong to the subscriber, not to the Transport of an owner.
			if (it->second->pTransport != nullptr) static_cast<AttributedObject&>(*pTransport) = *it->second->pTransport;
			it->second->pTransport = pTransport;
			it->second->staleTransport = false;
		}
		return *it->second->pTransport;
	}
	else throw Poco::NotFoundException("event subscriber", subscriberURI);
}


} // namespace Poco::RemotingNG
