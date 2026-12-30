//
// OrderCollection.cpp
//
// Copyright (c) 2016, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Pizzeria/OrderCollection.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/NetException.h"
#include "Poco/Exception.h"


namespace Pizzeria { 


OrderCollection::OrderCollection():
	_nextOrderNumber(1)
{
}

	
OrderCollection::~OrderCollection() = default;

	
Order OrderCollection::add(const Order& order)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	if (_orders.size() >= MAX_ORDERS)
		throw Poco::Net::HTTPException("Too many orders", Poco::Net::HTTPResponse::HTTP_SERVICE_UNAVAILABLE);

	Poco::DateTime deliveryTime;
	deliveryTime += Poco::Timespan(20*60, 0);
	_orders.push_back(order);
	_orders.back().deliveryTime = deliveryTime;
	_orders.back().orderNumber = _nextOrderNumber++;
	return _orders.back();
}

	
Order OrderCollection::get(int orderNumber) const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	
	for (const auto& order: _orders)
	{
		if (order.orderNumber.value() == orderNumber)
			return order;
	}
	throw Poco::NotFoundException();
}


Order OrderCollection::update(int orderNumber, const Order& newOrder)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	
	for (auto& order: _orders)
	{
		if (order.orderNumber.value() == orderNumber)
		{
			order.pizza = newOrder.pizza;
			order.deliveryAddress = newOrder.deliveryAddress;
			return order;
		}
	}
	throw Poco::NotFoundException();
}

	
void OrderCollection::remove(int orderNumber)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	for (std::vector<Order>::iterator it = _orders.begin(); it != _orders.end(); ++it)
	{
		if (it->orderNumber.value() == orderNumber)
		{
			_orders.erase(it);
			return;
		}
	}
	throw Poco::NotFoundException();
}

	
std::vector<Order> OrderCollection::list(int maxOrders) const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	
	std::vector<Order> result;
	for (std::vector<Order>::const_reverse_iterator it = _orders.rbegin(); maxOrders-- > 0 && it != _orders.rend(); ++it)
	{
		result.push_back(*it);
	}
	
	return result;
}


} // namespace Pizzeria
