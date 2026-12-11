//
// EventSubscriptionOwner.h
//
// Library: RemotingNG
// Package: ORB
// Module:  EventSubscriptionOwner
//
// Definition of the EventSubscriptionOwner class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_EventSubscriptionOwner_INCLUDED
#define RemotingNG_EventSubscriptionOwner_INCLUDED


#include "Poco/RemotingNG/RemotingNG.h"
#include "Poco/RefCountedObject.h"
#include "Poco/AutoPtr.h"
#include <string>


namespace Poco::RemotingNG {


class Transport;


class RemotingNG_API EventSubscriptionOwner: public Poco::RefCountedObject
	/// Whoever an event subscription was made for, such as a connection of a
	/// Transport. The overloads of the EventDispatcher that take an owner let
	/// only the owner of a subscription, and whoever the owner yields to,
	/// change or end it.
{
public:
	using Ptr = Poco::AutoPtr<EventSubscriptionOwner>;

	EventSubscriptionOwner();
		/// Creates the EventSubscriptionOwner.

	~EventSubscriptionOwner() override;
		/// Destroys the EventSubscriptionOwner.

	[[nodiscard]] virtual bool yieldsTo(const EventSubscriptionOwner& other) const = 0;
		/// Returns true if other may change or end a subscription of this owner.
		///
		/// Called with the mutex of the EventDispatcher locked: it must not
		/// block and must not call the EventDispatcher.

	[[nodiscard]] virtual bool gone() const = 0;
		/// Returns true if the owner no longer exists, for example because its
		/// connection is closed. A subscription of an owner that is gone gets
		/// no events.
		///
		/// Called with the mutex of the EventDispatcher locked: it must not
		/// block and must not call the EventDispatcher.

	[[nodiscard]] virtual Poco::AutoPtr<Transport> createEventTransport(const std::string& endpointURI) const;
		/// Returns a new Transport for the protocol of the EventDispatcher, connected
		/// to endpointURI, for the events of a subscription of this owner, or a null
		/// pointer if the EventDispatcher creates the Transport for the endpoint with
		/// the TransportFactoryManager. The default returns a null pointer.
		///
		/// May throw a Poco::NotFoundException if the owner is gone.
		///
		/// Called with the mutex of the EventDispatcher locked: it must not
		/// block and must not call the EventDispatcher.
};


} // namespace Poco::RemotingNG


#endif // RemotingNG_EventSubscriptionOwner_INCLUDED
