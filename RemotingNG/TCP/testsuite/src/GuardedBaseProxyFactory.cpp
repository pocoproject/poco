//
// GuardedBaseProxyFactory.cpp
//
// Package: Generated
// Module:  GuardedBaseProxyFactory
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "GuardedBaseProxyFactory.h"


GuardedBaseProxyFactory::GuardedBaseProxyFactory():
	Poco::RemotingNG::ProxyFactory()

{
}


Poco::RemotingNG::Proxy* GuardedBaseProxyFactory::createProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid) const
{
	return new GuardedBaseProxy(oid);
}


