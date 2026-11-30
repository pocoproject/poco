//
// DerivedLocalEventTesterRemoteObject.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterRemoteObject
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedLocalEventTesterRemoteObject.h"
#include "DerivedLocalEventTesterEventDispatcher.h"
#include "Poco/Delegate.h"
#include "Poco/RemotingNG/ORB.h"


DerivedLocalEventTesterRemoteObject::DerivedLocalEventTesterRemoteObject(const Poco::RemotingNG::Identifiable::ObjectId& oid, Poco::SharedPtr<DerivedLocalEventTester> pServiceObject):
	IDerivedLocalEventTester(),
	Poco::RemotingNG::RemoteObject(oid),
	_pServiceObject(pServiceObject)
{
	_pServiceObject->derivedEvent += Poco::delegate(this, &DerivedLocalEventTesterRemoteObject::event__derivedEvent);
}


DerivedLocalEventTesterRemoteObject::~DerivedLocalEventTesterRemoteObject()
{
	try
	{
		_pServiceObject->derivedEvent -= Poco::delegate(this, &DerivedLocalEventTesterRemoteObject::event__derivedEvent);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


std::string DerivedLocalEventTesterRemoteObject::remoting__enableEvents(Poco::RemotingNG::Listener::Ptr pListener, bool enable)
{
	return std::string();
}


void DerivedLocalEventTesterRemoteObject::remoting__enableRemoteEvents(const std::string& protocol)
{
	Poco::RemotingNG::EventDispatcher::Ptr pEventDispatcher = new DerivedLocalEventTesterEventDispatcher(this, remoting__objectId(), protocol);
	Poco::RemotingNG::ORB::instance().registerEventDispatcher(remoting__getURI().toString(), pEventDispatcher);
}


bool DerivedLocalEventTesterRemoteObject::remoting__hasEvents() const
{
	return true;
}


void DerivedLocalEventTesterRemoteObject::event__derivedEvent(std::string& data)
{
	derivedEvent(this, data);
}


