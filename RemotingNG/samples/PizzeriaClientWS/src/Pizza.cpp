// 
// Pizza.cpp
// 
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
// 
// 


#include "Pizzeria/Pizza.h"


namespace Pizzeria {


Pizza::Pizza():
	_name(),
	_toppings(),
	_basePrice(),
	_details()
{
}


Pizza::Pizza(const std::string& name, const std::vector<ExtTopping>& toppings, Poco::UInt32 basePrice, const PizzaDetails& details):
	_name(name),
	_toppings(toppings),
	_basePrice(basePrice),
	_details(details)
{
}


Pizza::~Pizza()
{
}


} // Pizzeria


