//
// PizzeriaClient.cpp
//
// Copyright (c) 2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Pizzeria/ToppingCollectionEndpointClientHelper.h"
#include "Pizzeria/PizzaCollectionEndpointClientHelper.h"
#include "Pizzeria/OrderCollectionEndpointClientHelper.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/RemotingNG/REST/TransportFactory.h"
#include <iostream>


int main(int argc, char** argv)
{
	try
	{
		// register transport
		Poco::RemotingNG::REST::TransportFactory::registerFactory();

		// get proxies for remote objects
		Pizzeria::IToppingCollectionEndpoint::Ptr pToppings = Pizzeria::ToppingCollectionEndpointClientHelper::find("http://127.0.0.1:8080/pizzeria/toppings", "rest");
		Pizzeria::IPizzaCollectionEndpoint::Ptr pPizzas = Pizzeria::PizzaCollectionEndpointClientHelper::find("http://127.0.0.1:8080/pizzeria/pizzas", "rest");
		Pizzeria::IOrderCollectionEndpoint::Ptr pOrders = Pizzeria::OrderCollectionEndpointClientHelper::find("http://127.0.0.1:8080/pizzeria/orders", "rest");

		// invoke methods on remote object

		std::cout << "Toppings: " << std::endl;
		std::vector<Pizzeria::ExtTopping> toppings = pToppings->get();
		for (const auto& topping: toppings)
		{
			std::cout << topping.getName() << std::endl;
		}

		std::cout << std::endl;
		std::cout << "Pizzas: " << std::endl;
		std::vector<Pizzeria::Pizza> pizzas = pPizzas->get();
		for (const auto& pizza: pizzas)
		{
			std::cout << pizza.getName() << std::endl;
		}
		if (pizzas.empty())
		{
			std::cerr << "The pizzeria does not offer any pizzas." << std::endl;
			return 1;
		}

		Pizzeria::DeliveryAddress addr;
		addr.setPersonName("Jane Doe");
		addr.setStreet("Walnut Street");
		addr.setHouseNumber(4231);
		addr.setCityName("Springfield");
		addr.setZip("76543");
		addr.setState("NT");
		addr.setPhoneNumber("(939) 123 4567");

		Pizzeria::Order order;
		order.pizza = pizzas.back();
		order.deliveryAddress = addr;

		Pizzeria::Order confirmedOrder = pOrders->post(order);
		std::cout << std::endl << "Delivery Time: " << Poco::DateTimeFormatter::format(confirmedOrder.deliveryTime.value(), Poco::DateTimeFormat::SORTABLE_FORMAT) << std::endl;

		std::cout << std::endl;
		std::cout << "Orders: " << std::endl;
		std::vector<Pizzeria::Order> orders = pOrders->get();
		for (const auto& placedOrder: orders)
		{
			std::cout << placedOrder.pizza.getName() << " --> " << placedOrder.deliveryAddress.getPersonName() << " at " << Poco::DateTimeFormatter::format(placedOrder.deliveryTime.value(), Poco::DateTimeFormat::SORTABLE_FORMAT) << std::endl;
		}
	}
	catch (Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}
	return 0;
}
