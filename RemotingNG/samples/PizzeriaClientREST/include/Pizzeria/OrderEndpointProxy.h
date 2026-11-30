//
// OrderEndpointProxy.h
//
// Package: Generated
// Module:  OrderEndpointProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//
// Copyright (c) 2016-2020, Applied Informatics Software Engineering GmbH.
//


#ifndef OrderEndpointProxy_INCLUDED
#define OrderEndpointProxy_INCLUDED


#include "Pizzeria/IOrderEndpoint.h"
#include "Poco/RemotingNG/Proxy.h"


namespace Pizzeria {


class OrderEndpointProxy: public Pizzeria::IOrderEndpoint, public Poco::RemotingNG::Proxy
{
public:
	using Ptr = Poco::AutoPtr<OrderEndpointProxy>;

	explicit OrderEndpointProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates a OrderEndpointProxy.

	~OrderEndpointProxy() override;
		/// Destroys the OrderEndpointProxy.

	void delete_(int orderNumber) override;
		/// Deletes the Order with the given ID.

	Pizzeria::Order get(int orderNumber) const override;
		/// Returns the Order with the given orderId.

	Pizzeria::Order patch(int orderNumber, const Pizzeria::Order& order) override;
		/// Changes the given order.

	const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

private:
	static const std::string DEFAULT_NS;
	mutable Pizzeria::Order _getRet;
	mutable Pizzeria::Order _patchRet;
};


inline const Poco::RemotingNG::Identifiable::TypeId& OrderEndpointProxy::remoting__typeId() const
{
	return IOrderEndpoint::remoting__typeId();
}


} // namespace Pizzeria


#endif // OrderEndpointProxy_INCLUDED

