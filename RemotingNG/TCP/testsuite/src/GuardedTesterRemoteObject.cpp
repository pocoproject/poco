//
// GuardedTesterRemoteObject.cpp
//
// Package: Generated
// Module:  GuardedTesterRemoteObject
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "GuardedTesterRemoteObject.h"
#include "GuardedTesterEventDispatcher.h"
#include "Poco/Delegate.h"
#include "Poco/RemotingNG/ORB.h"


GuardedTesterRemoteObject::GuardedTesterRemoteObject(const Poco::RemotingNG::Identifiable::ObjectId& oid, Poco::SharedPtr<GuardedTester> pServiceObject):
	IGuardedTester(),
	Poco::RemotingNG::RemoteObject(oid),
	_pServiceObject(pServiceObject)
{
	_pServiceObject->testOneWayEvent += Poco::delegate(this, &GuardedTesterRemoteObject::event__testOneWayEvent);
}


GuardedTesterRemoteObject::~GuardedTesterRemoteObject()
{
	try
	{
		_pServiceObject->testOneWayEvent -= Poco::delegate(this, &GuardedTesterRemoteObject::event__testOneWayEvent);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


std::string GuardedTesterRemoteObject::remoting__enableEvents(Poco::RemotingNG::Listener::Ptr pListener, bool enable)
{
	return std::string();
}


void GuardedTesterRemoteObject::remoting__enableRemoteEvents(const std::string& protocol)
{
	Poco::RemotingNG::EventDispatcher::Ptr pEventDispatcher = new GuardedTesterEventDispatcher(this, remoting__objectId(), protocol);
	Poco::RemotingNG::ORB::instance().registerEventDispatcher(remoting__getURI().toString(), pEventDispatcher);
}


bool GuardedTesterRemoteObject::remoting__hasEvents() const
{
	return true;
}


void GuardedTesterRemoteObject::event__testOneWayEvent(std::string& data)
{
	testOneWayEvent(this, data);
}


