// 
// DeliveryAddress.cpp
// 
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
// 
// 


#include "Pizzeria/DeliveryAddress.h"


namespace Pizzeria {


DeliveryAddress::DeliveryAddress():
	_personName(),
	_streetName(),
	_houseNo(),
	_cityName(),
	_zip(),
	_state(),
	_phoneNo(),
	_details()
{
}


DeliveryAddress::DeliveryAddress(const std::string& personName, const std::string& streetName, Poco::Int16 houseNo, const std::string& cityName, const std::string& zip, const std::string& state, const std::string& phoneNo, const DeliveryAddressDetails& details):
	_personName(personName),
	_streetName(streetName),
	_houseNo(houseNo),
	_cityName(cityName),
	_zip(zip),
	_state(state),
	_phoneNo(phoneNo),
	_details(details)
{
}


DeliveryAddress::~DeliveryAddress()
{
}


} // Pizzeria


