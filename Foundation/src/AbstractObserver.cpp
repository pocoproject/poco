//
// AbstractObserver.cpp
//
// Library: Foundation
// Package: Notifications
// Module:  NotificationCenter
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AbstractObserver.h"
#include "Poco/Exception.h"
#include "Poco/Types.h"
#include <typeinfo>


namespace Poco {

AbstractObserver::AbstractObserver() = default;
AbstractObserver::AbstractObserver(const AbstractObserver& /*observer*/) = default;
AbstractObserver::AbstractObserver(AbstractObserver&& /*observer*/) noexcept = default;
AbstractObserver::~AbstractObserver() = default;
AbstractObserver& AbstractObserver::operator = (const AbstractObserver& /*observer*/) = default;
AbstractObserver& AbstractObserver::operator = (AbstractObserver&& /*observer*/) noexcept = default;

NotificationResult AbstractObserver::notifySync(Notification* pNf) const
{
	throw Poco::NotImplementedException("Synchronous notification not implemented.");
}

bool AbstractObserver::acceptsSync() const
{
	return false;
}


void AbstractObserver::setName(const std::string& name)
{
	_name = name;
}


std::string AbstractObserver::getName() const
{
	if (_name.empty())
		return Poco::demangle(typeid(*this).name());
	return _name;
}


} // namespace Poco
