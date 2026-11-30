//
// LocalEventTesterServerHelper.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  LocalEventTesterServerHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "LocalEventTesterServerHelper.h"
#include "LocalEventTesterSkeleton.h"
#include "Poco/RemotingNG/URIUtility.h"
#include "Poco/SingletonHolder.h"


namespace
{
	Poco::SingletonHolder<LocalEventTesterServerHelper> shLocalEventTesterServerHelper;
}


LocalEventTesterServerHelper::LocalEventTesterServerHelper():
	_pORB(nullptr)
{
	_pORB = &Poco::RemotingNG::ORB::instance();
	registerSkeleton();
}


void LocalEventTesterServerHelper::shutdown()
{
	LocalEventTesterServerHelper::instance().unregisterSkeleton();
	shLocalEventTesterServerHelper.reset();
}


Poco::AutoPtr<LocalEventTesterRemoteObject> LocalEventTesterServerHelper::createRemoteObjectImpl(Poco::SharedPtr<LocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid)
{
	return new LocalEventTesterRemoteObject(oid, pServiceObject);
}


LocalEventTesterServerHelper& LocalEventTesterServerHelper::instance()
{
	return *shLocalEventTesterServerHelper.get();
}


std::string LocalEventTesterServerHelper::registerObjectImpl(Poco::AutoPtr<LocalEventTesterRemoteObject> pRemoteObject, const std::string& listenerId)
{
	return _pORB->registerObject(pRemoteObject, listenerId);
}


void LocalEventTesterServerHelper::registerSkeleton()
{
	_pORB->registerSkeleton("LocalEventTester", new LocalEventTesterSkeleton);
}


void LocalEventTesterServerHelper::unregisterObjectImpl(const std::string& uri)
{
	_pORB->unregisterObject(uri);
}


void LocalEventTesterServerHelper::unregisterSkeleton()
{
	_pORB->unregisterSkeleton("LocalEventTester", true);
}


