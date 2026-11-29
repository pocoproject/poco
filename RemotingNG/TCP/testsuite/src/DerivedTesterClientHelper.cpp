//
// DerivedTesterClientHelper.cpp
//
// Package: Generated
// Module:  DerivedTesterClientHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedTesterClientHelper.h"
#include "DerivedTesterProxyFactory.h"
#include "Poco/SingletonHolder.h"


namespace
{
	Poco::SingletonHolder<DerivedTesterClientHelper> shDerivedTesterClientHelper;
}


DerivedTesterClientHelper::DerivedTesterClientHelper():
	_pORB(nullptr)
{
	_pORB = &Poco::RemotingNG::ORB::instance();
	_pORB->registerProxyFactory("DerivedTester", new DerivedTesterProxyFactory);
}


IDerivedTester::Ptr DerivedTesterClientHelper::findImpl(const std::string& uri)
{
	Poco::RemotingNG::Identifiable::Ptr pInterface = _pORB->findObject(uri);
	return pInterface.cast<IDerivedTester>();
}


IDerivedTester::Ptr DerivedTesterClientHelper::findImpl(const std::string& uri, const std::string& protocol)
{
	Poco::RemotingNG::Identifiable::Ptr pInterface = _pORB->findObject(uri, IDerivedTester::remoting__typeId(), protocol);
	return pInterface.cast<IDerivedTester>();
}


DerivedTesterClientHelper& DerivedTesterClientHelper::instance()
{
	return *shDerivedTesterClientHelper.get();
}


