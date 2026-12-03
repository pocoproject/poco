//
// LocalEventTesterProxyFactory.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  LocalEventTesterProxyFactory
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "LocalEventTesterProxyFactory.h"


LocalEventTesterProxyFactory::LocalEventTesterProxyFactory():
	Poco::RemotingNG::ProxyFactory()

{
}


Poco::RemotingNG::Proxy* LocalEventTesterProxyFactory::createProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid) const
{
	return new LocalEventTesterProxy(oid);
}


