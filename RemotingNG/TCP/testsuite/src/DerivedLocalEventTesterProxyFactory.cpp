//
// DerivedLocalEventTesterProxyFactory.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterProxyFactory
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedLocalEventTesterProxyFactory.h"


DerivedLocalEventTesterProxyFactory::DerivedLocalEventTesterProxyFactory():
	Poco::RemotingNG::ProxyFactory()

{
}


Poco::RemotingNG::Proxy* DerivedLocalEventTesterProxyFactory::createProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid) const
{
	return new DerivedLocalEventTesterProxy(oid);
}


