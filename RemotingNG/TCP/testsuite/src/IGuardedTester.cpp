//
// IGuardedTester.cpp
//
// Package: Generated
// Module:  IGuardedTester
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "IGuardedTester.h"


IGuardedTester::IGuardedTester():
	Poco::RefCountedObject(),
	testOneWayEvent()
{
}


const Poco::RemotingNG::Identifiable::TypeId& IGuardedTester::remoting__typeId()
{
	static const std::string REMOTING__TYPE_ID("GuardedTester");
	return REMOTING__TYPE_ID;
}


