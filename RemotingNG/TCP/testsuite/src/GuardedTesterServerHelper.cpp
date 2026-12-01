//
// GuardedTesterServerHelper.cpp
//
// Package: Generated
// Module:  GuardedTesterServerHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "GuardedTesterServerHelper.h"
#include "GuardedTesterEventDispatcher.h"
#include "GuardedTesterSkeleton.h"
#include "Poco/RemotingNG/URIUtility.h"
#include "Poco/SingletonHolder.h"


namespace
{
	Poco::SingletonHolder<GuardedTesterServerHelper> shGuardedTesterServerHelper;
}


GuardedTesterServerHelper::GuardedTesterServerHelper():
	_pORB(nullptr)
{
	_pORB = &Poco::RemotingNG::ORB::instance();
	registerSkeleton();
}


void GuardedTesterServerHelper::shutdown()
{
	GuardedTesterServerHelper::instance().unregisterSkeleton();
	shGuardedTesterServerHelper.reset();
}


Poco::AutoPtr<GuardedTesterRemoteObject> GuardedTesterServerHelper::createRemoteObjectImpl(Poco::SharedPtr<GuardedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid)
{
	return new GuardedTesterRemoteObject(oid, pServiceObject);
}


void GuardedTesterServerHelper::enableEventsImpl(const std::string& uri, const std::string& protocol)
{
	Poco::RemotingNG::Identifiable::Ptr pIdentifiable = _pORB->findObject(uri);
	Poco::AutoPtr<GuardedTesterRemoteObject> pRemoteObject = pIdentifiable.cast<GuardedTesterRemoteObject>();
	if (pRemoteObject)
	{
		pRemoteObject->remoting__enableRemoteEvents(protocol);
	}
	else throw Poco::NotFoundException("remote object", uri);
}


GuardedTesterServerHelper& GuardedTesterServerHelper::instance()
{
	return *shGuardedTesterServerHelper.get();
}


std::string GuardedTesterServerHelper::registerObjectImpl(Poco::AutoPtr<GuardedTesterRemoteObject> pRemoteObject, const std::string& listenerId)
{
	return _pORB->registerObject(pRemoteObject, listenerId);
}


void GuardedTesterServerHelper::registerSkeleton()
{
	_pORB->registerSkeleton("GuardedTester", new GuardedTesterSkeleton);
}


void GuardedTesterServerHelper::unregisterObjectImpl(const std::string& uri)
{
	_pORB->unregisterObject(uri);
}


void GuardedTesterServerHelper::unregisterSkeleton()
{
	_pORB->unregisterSkeleton("GuardedTester", true);
}


