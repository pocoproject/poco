//
// EventSubscriptionOwner.cpp
//
// Library: RemotingNG
// Package: ORB
// Module:  EventSubscriptionOwner
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RemotingNG/EventSubscriptionOwner.h"
#include "Poco/RemotingNG/Transport.h"


namespace Poco::RemotingNG {


EventSubscriptionOwner::EventSubscriptionOwner() = default;


EventSubscriptionOwner::~EventSubscriptionOwner() = default;


Poco::AutoPtr<Transport> EventSubscriptionOwner::createEventTransport(const std::string& /*endpointURI*/) const
{
	return nullptr;
}


} // namespace Poco::RemotingNG
