//
// GuardedBaseProxyFactory.h
//
// Package: Generated
// Module:  GuardedBaseProxyFactory
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedBaseProxyFactory_INCLUDED
#define GuardedBaseProxyFactory_INCLUDED


#include "GuardedBaseProxy.h"
#include "Poco/RemotingNG/ProxyFactory.h"


class GuardedBaseProxyFactory: public Poco::RemotingNG::ProxyFactory
	/// A service base class whose methods and events need an authenticated client.
{
public:
	GuardedBaseProxyFactory();
		/// Creates a GuardedBaseProxyFactory.

	~GuardedBaseProxyFactory() override = default;
		/// Destroys the GuardedBaseProxyFactory.

	Poco::RemotingNG::Proxy* createProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid) const override;
		/// Creates and returns a new Proxy object.

};




#endif // GuardedBaseProxyFactory_INCLUDED

