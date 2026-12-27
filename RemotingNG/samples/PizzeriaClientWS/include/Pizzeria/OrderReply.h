// 
// OrderReply.h
// 
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
// 
// 


#ifndef Pizzeria_OrderReply_INCLUDED
#define Pizzeria_OrderReply_INCLUDED


#include "Poco/DateTime.h"
#include "Poco/Nullable.h"
#include "Poco/Optional.h"
#include "Poco/SharedPtr.h"
#include <string>
#include <vector>


namespace Pizzeria {


//@ name=orderReply
//@ namespace="http://www.appinf.com/webservices/PizzaDeliveryService/"
//@ serialize
class OrderReply
{
public:
	OrderReply();

	OrderReply(const Poco::DateTime& return_);

	virtual ~OrderReply();

	//@ return={xsdType=dateTime}
	const Poco::DateTime& getReturn() const;

	//@ $val={xsdType=dateTime}
	void setReturn(const Poco::DateTime& val);

	//@ $val={xsdType=dateTime}
	void setReturn(Poco::DateTime&& val);

private:
	//@ name=return
	//@ order=0
	//@ xsdType=dateTime
	Poco::DateTime _return;

};


inline const Poco::DateTime& OrderReply::getReturn() const
{
	return _return;
}


inline void OrderReply::setReturn(const Poco::DateTime& val)
{
	_return = val;
}


inline void OrderReply::setReturn(Poco::DateTime&& val)
{
	_return = std::move(val);
}


} // Pizzeria


#endif // Pizzeria_OrderReply_INCLUDED
