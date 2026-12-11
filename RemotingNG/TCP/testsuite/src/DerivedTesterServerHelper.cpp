//
// DerivedTesterServerHelper.cpp
//
// Package: Generated
// Module:  DerivedTesterServerHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedTesterServerHelper.h"
#include "DerivedTesterEventDispatcher.h"
#include "DerivedTesterSkeleton.h"
#include "Poco/RemotingNG/URIUtility.h"
#include "Poco/SingletonHolder.h"


namespace
{
	Poco::SingletonHolder<DerivedTesterServerHelper> shDerivedTesterServerHelper;
}


DerivedTesterServerHelper::DerivedTesterServerHelper():
	_pORB(&Poco::RemotingNG::ORB::instance())
{
	registerSkeleton();
}


void DerivedTesterServerHelper::shutdown()
{
	DerivedTesterServerHelper::instance().unregisterSkeleton();
	shDerivedTesterServerHelper.reset();
}


Poco::AutoPtr<DerivedTesterRemoteObject> DerivedTesterServerHelper::createRemoteObjectImpl(Poco::SharedPtr<DerivedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid)
{
	return new DerivedTesterRemoteObject(oid, pServiceObject);
}


void DerivedTesterServerHelper::enableEventsImpl(const std::string& uri, const std::string& protocol)
{
	Poco::RemotingNG::Identifiable::Ptr pIdentifiable = _pORB->findObject(uri);
	Poco::AutoPtr<DerivedTesterRemoteObject> pRemoteObject = pIdentifiable.cast<DerivedTesterRemoteObject>();
	if (pRemoteObject)
	{
		pRemoteObject->remoting__enableRemoteEvents(protocol);
	}
	else throw Poco::NotFoundException("remote object", uri);
}


DerivedTesterServerHelper& DerivedTesterServerHelper::instance()
{
	return *shDerivedTesterServerHelper.get();
}


std::string DerivedTesterServerHelper::registerObjectImpl(Poco::AutoPtr<DerivedTesterRemoteObject> pRemoteObject, const std::string& listenerId)
{
	return _pORB->registerObject(pRemoteObject, listenerId);
}


void DerivedTesterServerHelper::registerSkeleton()
{
	_pORB->registerSkeleton("DerivedTester", new DerivedTesterSkeleton);
}


void DerivedTesterServerHelper::unregisterObjectImpl(const std::string& uri)
{
	_pORB->unregisterObject(uri);
}


void DerivedTesterServerHelper::unregisterSkeleton()
{
	_pORB->unregisterSkeleton("DerivedTester", true);
}


