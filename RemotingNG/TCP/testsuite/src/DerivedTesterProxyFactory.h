//
// DerivedTesterProxyFactory.h
//
// Package: Generated
// Module:  DerivedTesterProxyFactory
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef DerivedTesterProxyFactory_INCLUDED
#define DerivedTesterProxyFactory_INCLUDED


#include "DerivedTesterProxy.h"
#include "Poco/RemotingNG/ProxyFactory.h"


class DerivedTesterProxyFactory: public Poco::RemotingNG::ProxyFactory
	/// A service without attributes of its own that inherits the methods
	/// and events of GuardedBase and their requirement of an authenticated client.
{
public:
	DerivedTesterProxyFactory();
		/// Creates a DerivedTesterProxyFactory.

	~DerivedTesterProxyFactory() override = default;
		/// Destroys the DerivedTesterProxyFactory.

	Poco::RemotingNG::Proxy* createProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid) const override;
		/// Creates and returns a new Proxy object.

};




#endif // DerivedTesterProxyFactory_INCLUDED

