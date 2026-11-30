//
// DerivedLocalEventTesterClientHelper.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterClientHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedLocalEventTesterClientHelper.h"
#include "DerivedLocalEventTesterProxyFactory.h"
#include "Poco/SingletonHolder.h"


namespace
{
	Poco::SingletonHolder<DerivedLocalEventTesterClientHelper> shDerivedLocalEventTesterClientHelper;
}


DerivedLocalEventTesterClientHelper::DerivedLocalEventTesterClientHelper():
	_pORB(nullptr)
{
	_pORB = &Poco::RemotingNG::ORB::instance();
	_pORB->registerProxyFactory("DerivedLocalEventTester", new DerivedLocalEventTesterProxyFactory);
}


IDerivedLocalEventTester::Ptr DerivedLocalEventTesterClientHelper::findImpl(const std::string& uri)
{
	Poco::RemotingNG::Identifiable::Ptr pInterface = _pORB->findObject(uri);
	return pInterface.cast<IDerivedLocalEventTester>();
}


IDerivedLocalEventTester::Ptr DerivedLocalEventTesterClientHelper::findImpl(const std::string& uri, const std::string& protocol)
{
	Poco::RemotingNG::Identifiable::Ptr pInterface = _pORB->findObject(uri, IDerivedLocalEventTester::remoting__typeId(), protocol);
	return pInterface.cast<IDerivedLocalEventTester>();
}


DerivedLocalEventTesterClientHelper& DerivedLocalEventTesterClientHelper::instance()
{
	return *shDerivedLocalEventTesterClientHelper.get();
}


