//
// EventSubscriber.h
//
// Library: RemotingNG
// Package: ORB
// Module:  EventSubscriber
//
// Definition of the EventSubscriber class.
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_EventSubscriber_INCLUDED
#define RemotingNG_EventSubscriber_INCLUDED


#include "Poco/RefCountedObject.h"
#include "Poco/AutoPtr.h"
#include "Poco/RemotingNG/RemotingNG.h"
#include "Poco/RemotingNG/Transport.h"
#include "Poco/RemotingNG/Skeleton.h"
#include "Poco/Mutex.h"
#include "Poco/SharedPtr.h"
#include <set>
#include <map>


namespace Poco::RemotingNG {


class Proxy;


class RemotingNG_API EventSubscriber: public Skeleton
	/// The EventSubscriber is responsible for deserializing
	/// and dispatching event messages received from a
	/// server via an EventListener to a Proxy object.
{
public:
	using Ptr = Poco::AutoPtr<EventSubscriber>;

	explicit EventSubscriber(const std::string& uri, Proxy* pProxy = nullptr);
		/// Creates an EventSubscriber, using the given URI, for
		/// the given Proxy, which receives the events.
		///
		/// The given URI is used for subscribing to the event.
		/// Usually, this will be the URI of the remote object
		/// providing the events for this EventSubscriber.

	~EventSubscriber() override;
		/// Destroys the EventSubscriber.

	EventSubscriber(const EventSubscriber&) = delete;
	EventSubscriber& operator = (const EventSubscriber&) = delete;

	[[nodiscard]] const std::string& uri() const;
		/// Returns the URI of the remote object providing the
		/// events for this EventSubscriber.

	[[nodiscard]] Proxy* proxy() const;
		/// Returns the Proxy the events are delivered to, or a null pointer
		/// if the EventSubscriber was created without one.

private:
	std::string _uri;
	Proxy* _pProxy = nullptr;
};


//
// inlines
//
inline const std::string& EventSubscriber::uri() const
{
	return _uri;
}


inline Proxy* EventSubscriber::proxy() const
{
	return _pProxy;
}


} // namespace Poco::RemotingNG


#endif // RemotingNG_EventSubscriber_INCLUDED
