//
// LocalEventTesterClientHelper.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  LocalEventTesterClientHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "LocalEventTesterClientHelper.h"
#include "LocalEventTesterProxyFactory.h"
#include "Poco/SingletonHolder.h"


namespace
{
	Poco::SingletonHolder<LocalEventTesterClientHelper> shLocalEventTesterClientHelper;
}


LocalEventTesterClientHelper::LocalEventTesterClientHelper():
	_pORB(nullptr)
{
	_pORB = &Poco::RemotingNG::ORB::instance();
	_pORB->registerProxyFactory("LocalEventTester", new LocalEventTesterProxyFactory);
}


ILocalEventTester::Ptr LocalEventTesterClientHelper::findImpl(const std::string& uri)
{
	Poco::RemotingNG::Identifiable::Ptr pInterface = _pORB->findObject(uri);
	return pInterface.cast<ILocalEventTester>();
}


ILocalEventTester::Ptr LocalEventTesterClientHelper::findImpl(const std::string& uri, const std::string& protocol)
{
	Poco::RemotingNG::Identifiable::Ptr pInterface = _pORB->findObject(uri, ILocalEventTester::remoting__typeId(), protocol);
	return pInterface.cast<ILocalEventTester>();
}


LocalEventTesterClientHelper& LocalEventTesterClientHelper::instance()
{
	return *shLocalEventTesterClientHelper.get();
}


