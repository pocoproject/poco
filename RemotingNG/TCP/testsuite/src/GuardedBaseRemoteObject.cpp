//
// GuardedBaseRemoteObject.cpp
//
// Package: Generated
// Module:  GuardedBaseRemoteObject
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "GuardedBaseRemoteObject.h"
#include "GuardedBaseEventDispatcher.h"
#include "Poco/Delegate.h"
#include "Poco/RemotingNG/ORB.h"


GuardedBaseRemoteObject::GuardedBaseRemoteObject(const Poco::RemotingNG::Identifiable::ObjectId& oid, Poco::SharedPtr<GuardedBase> pServiceObject):
	IGuardedBase(),
	Poco::RemotingNG::RemoteObject(oid),
	_pServiceObject(pServiceObject)
{
	_pServiceObject->baseEvent += Poco::delegate(this, &GuardedBaseRemoteObject::event__baseEvent);
}


GuardedBaseRemoteObject::~GuardedBaseRemoteObject()
{
	try
	{
		_pServiceObject->baseEvent -= Poco::delegate(this, &GuardedBaseRemoteObject::event__baseEvent);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


std::string GuardedBaseRemoteObject::remoting__enableEvents(Poco::RemotingNG::Listener::Ptr pListener, bool enable)
{
	return std::string();
}


void GuardedBaseRemoteObject::remoting__enableRemoteEvents(const std::string& protocol)
{
	Poco::RemotingNG::EventDispatcher::Ptr pEventDispatcher = new GuardedBaseEventDispatcher(this, remoting__objectId(), protocol);
	Poco::RemotingNG::ORB::instance().registerEventDispatcher(remoting__getURI().toString(), pEventDispatcher);
}


bool GuardedBaseRemoteObject::remoting__hasEvents() const
{
	return true;
}


void GuardedBaseRemoteObject::event__baseEvent(std::string& data)
{
	baseEvent(this, data);
}


