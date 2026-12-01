//
// GuardedTesterProxyFactory.cpp
//
// Package: Generated
// Module:  GuardedTesterProxyFactory
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "GuardedTesterProxyFactory.h"


GuardedTesterProxyFactory::GuardedTesterProxyFactory():
	Poco::RemotingNG::ProxyFactory()

{
}


Poco::RemotingNG::Proxy* GuardedTesterProxyFactory::createProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid) const
{
	return new GuardedTesterProxy(oid);
}


