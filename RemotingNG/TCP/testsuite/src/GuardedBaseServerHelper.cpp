//
// GuardedBaseServerHelper.cpp
//
// Package: Generated
// Module:  GuardedBaseServerHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "GuardedBaseServerHelper.h"
#include "GuardedBaseEventDispatcher.h"
#include "GuardedBaseSkeleton.h"
#include "Poco/RemotingNG/URIUtility.h"
#include "Poco/SingletonHolder.h"


namespace
{
	Poco::SingletonHolder<GuardedBaseServerHelper> shGuardedBaseServerHelper;
}


GuardedBaseServerHelper::GuardedBaseServerHelper():
	_pORB(nullptr)
{
	_pORB = &Poco::RemotingNG::ORB::instance();
	registerSkeleton();
}


void GuardedBaseServerHelper::shutdown()
{
	GuardedBaseServerHelper::instance().unregisterSkeleton();
	shGuardedBaseServerHelper.reset();
}


Poco::AutoPtr<GuardedBaseRemoteObject> GuardedBaseServerHelper::createRemoteObjectImpl(Poco::SharedPtr<GuardedBase> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid)
{
	return new GuardedBaseRemoteObject(oid, pServiceObject);
}


void GuardedBaseServerHelper::enableEventsImpl(const std::string& uri, const std::string& protocol)
{
	Poco::RemotingNG::Identifiable::Ptr pIdentifiable = _pORB->findObject(uri);
	Poco::AutoPtr<GuardedBaseRemoteObject> pRemoteObject = pIdentifiable.cast<GuardedBaseRemoteObject>();
	if (pRemoteObject)
	{
		pRemoteObject->remoting__enableRemoteEvents(protocol);
	}
	else throw Poco::NotFoundException("remote object", uri);
}


GuardedBaseServerHelper& GuardedBaseServerHelper::instance()
{
	return *shGuardedBaseServerHelper.get();
}


std::string GuardedBaseServerHelper::registerObjectImpl(Poco::AutoPtr<GuardedBaseRemoteObject> pRemoteObject, const std::string& listenerId)
{
	return _pORB->registerObject(pRemoteObject, listenerId);
}


void GuardedBaseServerHelper::registerSkeleton()
{
	_pORB->registerSkeleton("GuardedBase", new GuardedBaseSkeleton);
}


void GuardedBaseServerHelper::unregisterObjectImpl(const std::string& uri)
{
	_pORB->unregisterObject(uri);
}


void GuardedBaseServerHelper::unregisterSkeleton()
{
	_pORB->unregisterSkeleton("GuardedBase", true);
}


