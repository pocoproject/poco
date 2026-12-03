//
// DerivedLocalEventTesterProxyFactory.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterProxyFactory
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_DerivedLocalEventTesterProxyFactory_INCLUDED
#define RemotingNG_TCP_DerivedLocalEventTesterProxyFactory_INCLUDED


#include "DerivedLocalEventTesterProxy.h"
#include "Poco/RemotingNG/ProxyFactory.h"


class DerivedLocalEventTesterProxyFactory: public Poco::RemotingNG::ProxyFactory
	/// A service with a remote event of its own, derived from a class
	/// that is not remote and has an event.
{
public:
	DerivedLocalEventTesterProxyFactory();
		/// Creates a DerivedLocalEventTesterProxyFactory.

	~DerivedLocalEventTesterProxyFactory() override = default;
		/// Destroys the DerivedLocalEventTesterProxyFactory.

	Poco::RemotingNG::Proxy* createProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid) const override;
		/// Creates and returns a new Proxy object.

};




#endif // RemotingNG_TCP_DerivedLocalEventTesterProxyFactory_INCLUDED

