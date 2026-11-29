//
// DerivedTesterProxyFactory.cpp
//
// Package: Generated
// Module:  DerivedTesterProxyFactory
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedTesterProxyFactory.h"


DerivedTesterProxyFactory::DerivedTesterProxyFactory():
	Poco::RemotingNG::ProxyFactory()

{
}


Poco::RemotingNG::Proxy* DerivedTesterProxyFactory::createProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid) const
{
	return new DerivedTesterProxy(oid);
}


