//
// GuardedTesterProxyFactory.h
//
// Package: Generated
// Module:  GuardedTesterProxyFactory
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedTesterProxyFactory_INCLUDED
#define GuardedTesterProxyFactory_INCLUDED


#include "GuardedTesterProxy.h"
#include "Poco/RemotingNG/ProxyFactory.h"


class GuardedTesterProxyFactory: public Poco::RemotingNG::ProxyFactory
	/// A service whose methods and events need the permission "perm1".
{
public:
	GuardedTesterProxyFactory();
		/// Creates a GuardedTesterProxyFactory.

	~GuardedTesterProxyFactory() override = default;
		/// Destroys the GuardedTesterProxyFactory.

	Poco::RemotingNG::Proxy* createProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid) const override;
		/// Creates and returns a new Proxy object.

};




#endif // GuardedTesterProxyFactory_INCLUDED

