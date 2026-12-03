//
// LocalEventTesterProxyFactory.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  LocalEventTesterProxyFactory
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_LocalEventTesterProxyFactory_INCLUDED
#define RemotingNG_TCP_LocalEventTesterProxyFactory_INCLUDED


#include "LocalEventTesterProxy.h"
#include "Poco/RemotingNG/ProxyFactory.h"


class LocalEventTesterProxyFactory: public Poco::RemotingNG::ProxyFactory
	/// A service whose only event is not remote.
{
public:
	LocalEventTesterProxyFactory();
		/// Creates a LocalEventTesterProxyFactory.

	~LocalEventTesterProxyFactory() override = default;
		/// Destroys the LocalEventTesterProxyFactory.

	Poco::RemotingNG::Proxy* createProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid) const override;
		/// Creates and returns a new Proxy object.

};




#endif // RemotingNG_TCP_LocalEventTesterProxyFactory_INCLUDED

