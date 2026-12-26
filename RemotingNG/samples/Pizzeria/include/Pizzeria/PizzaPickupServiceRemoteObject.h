//
// PizzaPickupServiceRemoteObject.h
//
// Package: Generated
// Module:  PizzaPickupServiceRemoteObject
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//
// Copyright (c) 2006-2020, Applied Informatics Software Engineering GmbH.
//


#ifndef PizzaPickupServiceRemoteObject_INCLUDED
#define PizzaPickupServiceRemoteObject_INCLUDED


#include "Pizzeria/IPizzaPickupService.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/RemoteObject.h"
#include "Poco/SharedPtr.h"


namespace Pizzeria {


class PizzaPickupServiceRemoteObject: public Pizzeria::IPizzaPickupService, public Poco::RemotingNG::RemoteObject
	/// Pizzeria that allows self pickup.
{
public:
	using Ptr = Poco::AutoPtr<PizzaPickupServiceRemoteObject>;

	PizzaPickupServiceRemoteObject(const Poco::RemotingNG::Identifiable::ObjectId& oid, Poco::SharedPtr<Pizzeria::PizzaPickupService> pServiceObject);
		/// Creates a PizzaPickupServiceRemoteObject.

	~PizzaPickupServiceRemoteObject() override;
		/// Destroys the PizzaPickupServiceRemoteObject.

	const Pizzeria::Pizza& getAnyPizza() const override;

	const Pizzeria::ExtTopping& getMostPopularTopping() const override;

	const std::set<std::string>& getPizzaNames() const override;

	const std::vector<Pizzeria::Pizza>& getPizzas() const override;
		/// Returns the different types of pizza which we offer.

	const std::vector<Pizzeria::ExtTopping>& getToppings() const override;

	Poco::Timespan getWaitTime() const override;
		/// Returns the approximate wait time.

	Poco::DateTime order(const Pizzeria::Pizza& pizza, const Pizzeria::DeliveryAddress& deliverTo) override;
		/// Order a pizza, send it to the given deliveryAddress.
		/// Returns the expected time when the Pizza will arrive.

	Poco::DateTime orderForSelfPickup(const Pizzeria::Pizza& pizza, const std::string& phoneNumber) override;
		/// Order a pizza, send it to the given deliveryAddress.
		/// Returns the expected time when the Pizza will arrive.

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

private:
	Poco::SharedPtr<Pizzeria::PizzaPickupService> _pServiceObject;
};


inline const Pizzeria::Pizza& PizzaPickupServiceRemoteObject::getAnyPizza() const
{
	return _pServiceObject->getAnyPizza();
}


inline const Pizzeria::ExtTopping& PizzaPickupServiceRemoteObject::getMostPopularTopping() const
{
	return _pServiceObject->getMostPopularTopping();
}


inline const std::set<std::string>& PizzaPickupServiceRemoteObject::getPizzaNames() const
{
	return _pServiceObject->getPizzaNames();
}


inline const std::vector<Pizzeria::Pizza>& PizzaPickupServiceRemoteObject::getPizzas() const
{
	return _pServiceObject->getPizzas();
}


inline const std::vector<Pizzeria::ExtTopping>& PizzaPickupServiceRemoteObject::getToppings() const
{
	return _pServiceObject->getToppings();
}


inline Poco::Timespan PizzaPickupServiceRemoteObject::getWaitTime() const
{
	return _pServiceObject->getWaitTime();
}


inline Poco::DateTime PizzaPickupServiceRemoteObject::order(const Pizzeria::Pizza& pizza, const Pizzeria::DeliveryAddress& deliverTo)
{
	Poco::FastMutex::ScopedLock lock(mutex());
	return _pServiceObject->order(pizza, deliverTo);
}


inline Poco::DateTime PizzaPickupServiceRemoteObject::orderForSelfPickup(const Pizzeria::Pizza& pizza, const std::string& phoneNumber)
{
	Poco::FastMutex::ScopedLock lock(mutex());
	return _pServiceObject->orderForSelfPickup(pizza, phoneNumber);
}


inline const Poco::RemotingNG::Identifiable::TypeId& PizzaPickupServiceRemoteObject::remoting__typeId() const
{
	return IPizzaPickupService::remoting__typeId();
}


} // namespace Pizzeria


#endif // PizzaPickupServiceRemoteObject_INCLUDED

