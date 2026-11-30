//
// IDerivedLocalEventTester.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  IDerivedLocalEventTester
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "IDerivedLocalEventTester.h"


IDerivedLocalEventTester::IDerivedLocalEventTester():
	Poco::RefCountedObject(),
	derivedEvent()
{
}


const Poco::RemotingNG::Identifiable::TypeId& IDerivedLocalEventTester::remoting__typeId()
{
	static const std::string REMOTING__TYPE_ID("DerivedLocalEventTester");
	return REMOTING__TYPE_ID;
}


