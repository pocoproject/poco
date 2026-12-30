//
// PizzeriaClient.cpp
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//
// NOTE: The code for invoking the PizzaDeliveryService web service has been
// generated from the WSDL document for PizzaDeliveryService using the
// XSDCodeGen and RemoteGenNG tools.
//


#include "Pizzeria/PizzaDeliveryServiceClientHelper.h"
#include "Pizzeria/DeliveryAddress.h"
#include "Pizzeria/Topping.h"
#include "Pizzeria/Pizza.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/RemotingNG/SOAP/TransportFactory.h"
#include <iostream>


int main(int argc, char** argv)
{
	try
	{
		// register transport
		Poco::RemotingNG::SOAP::TransportFactory::registerFactory();

		// get proxy for remote object
		Pizzeria::IPizzaDeliveryService::Ptr pPizzeria = Pizzeria::PizzaDeliveryServiceClientHelper::find("http://127.0.0.1:8080/soap/Pizzeria.PizzaDeliveryService/ThePizzeria");

		// invoke methods on remote object

		std::cout << "Toppings: " << std::endl;
		std::vector<Pizzeria::ExtTopping> toppings;
		pPizzeria->getToppings(toppings);
		for (const auto& topping: toppings)
		{
			std::cout << topping.getName() << std::endl;
		}

		std::cout << std::endl;
		std::cout << "Pizzas: " << std::endl;
		std::vector<std::string> names;
		pPizzeria->getPizzaNames(names);
		for (const auto& name: names)
		{
			std::cout << name << std::endl;
		}

		std::vector<Pizzeria::Pizza> pizzas;
		pPizzeria->getPizzas(pizzas);
		if (pizzas.empty())
		{
			std::cerr << "The pizzeria does not offer any pizzas." << std::endl;
			return 1;
		}

		Pizzeria::DeliveryAddress addr;
		addr.setPersonName("Jane Doe");
		addr.setStreetName("Walnut Street");
		addr.setHouseNo(4231);
		addr.setCityName("Springfield");
		addr.setZip("76543");
		addr.setState("NT");
		addr.setPhoneNo("(939) 123 4567");

		Poco::DateTime deliveryTime;
		pPizzeria->order(addr, pizzas.back(), deliveryTime);
		std::cout << std::endl << "Delivery Time: " << Poco::DateTimeFormatter::format(deliveryTime, Poco::DateTimeFormat::SORTABLE_FORMAT) << std::endl;
	}
	catch (Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}
	return 0;
}
