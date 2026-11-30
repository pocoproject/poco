//
// DerivedLocalEventTesterServerHelper.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterServerHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedLocalEventTesterServerHelper.h"
#include "DerivedLocalEventTesterEventDispatcher.h"
#include "DerivedLocalEventTesterSkeleton.h"
#include "Poco/RemotingNG/URIUtility.h"
#include "Poco/SingletonHolder.h"


namespace
{
	Poco::SingletonHolder<DerivedLocalEventTesterServerHelper> shDerivedLocalEventTesterServerHelper;
}


DerivedLocalEventTesterServerHelper::DerivedLocalEventTesterServerHelper():
	_pORB(nullptr)
{
	_pORB = &Poco::RemotingNG::ORB::instance();
	registerSkeleton();
}


void DerivedLocalEventTesterServerHelper::shutdown()
{
	DerivedLocalEventTesterServerHelper::instance().unregisterSkeleton();
	shDerivedLocalEventTesterServerHelper.reset();
}


Poco::AutoPtr<DerivedLocalEventTesterRemoteObject> DerivedLocalEventTesterServerHelper::createRemoteObjectImpl(Poco::SharedPtr<DerivedLocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid)
{
	return new DerivedLocalEventTesterRemoteObject(oid, pServiceObject);
}


void DerivedLocalEventTesterServerHelper::enableEventsImpl(const std::string& uri, const std::string& protocol)
{
	Poco::RemotingNG::Identifiable::Ptr pIdentifiable = _pORB->findObject(uri);
	Poco::AutoPtr<DerivedLocalEventTesterRemoteObject> pRemoteObject = pIdentifiable.cast<DerivedLocalEventTesterRemoteObject>();
	if (pRemoteObject)
	{
		pRemoteObject->remoting__enableRemoteEvents(protocol);
	}
	else throw Poco::NotFoundException("remote object", uri);
}


DerivedLocalEventTesterServerHelper& DerivedLocalEventTesterServerHelper::instance()
{
	return *shDerivedLocalEventTesterServerHelper.get();
}


std::string DerivedLocalEventTesterServerHelper::registerObjectImpl(Poco::AutoPtr<DerivedLocalEventTesterRemoteObject> pRemoteObject, const std::string& listenerId)
{
	return _pORB->registerObject(pRemoteObject, listenerId);
}


void DerivedLocalEventTesterServerHelper::registerSkeleton()
{
	_pORB->registerSkeleton("DerivedLocalEventTester", new DerivedLocalEventTesterSkeleton);
}


void DerivedLocalEventTesterServerHelper::unregisterObjectImpl(const std::string& uri)
{
	_pORB->unregisterObject(uri);
}


void DerivedLocalEventTesterServerHelper::unregisterSkeleton()
{
	_pORB->unregisterSkeleton("DerivedLocalEventTester", true);
}


