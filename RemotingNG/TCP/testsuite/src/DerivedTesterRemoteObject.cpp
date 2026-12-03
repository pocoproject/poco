//
// DerivedTesterRemoteObject.cpp
//
// Package: Generated
// Module:  DerivedTesterRemoteObject
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedTesterRemoteObject.h"
#include "DerivedTesterEventDispatcher.h"
#include "Poco/Delegate.h"
#include "Poco/RemotingNG/ORB.h"


DerivedTesterRemoteObject::DerivedTesterRemoteObject(const Poco::RemotingNG::Identifiable::ObjectId& oid, Poco::SharedPtr<DerivedTester> pServiceObject):
	IDerivedTester(),
	Poco::RemotingNG::RemoteObject(oid),
	_pServiceObject(pServiceObject)
{
	_pServiceObject->baseEvent += Poco::delegate(this, &DerivedTesterRemoteObject::event__baseEvent);
}


DerivedTesterRemoteObject::~DerivedTesterRemoteObject()
{
	try
	{
		_pServiceObject->baseEvent -= Poco::delegate(this, &DerivedTesterRemoteObject::event__baseEvent);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


std::string DerivedTesterRemoteObject::remoting__enableEvents(Poco::RemotingNG::Listener::Ptr pListener, bool enable)
{
	return std::string();
}


void DerivedTesterRemoteObject::remoting__enableRemoteEvents(const std::string& protocol)
{
	Poco::RemotingNG::EventDispatcher::Ptr pEventDispatcher = new DerivedTesterEventDispatcher(this, remoting__objectId(), protocol);
	Poco::RemotingNG::ORB::instance().registerEventDispatcher(remoting__getURI().toString(), pEventDispatcher);
}


bool DerivedTesterRemoteObject::remoting__hasEvents() const
{
	return true;
}


void DerivedTesterRemoteObject::event__baseEvent(std::string& data)
{
	baseEvent(this, data);
}


