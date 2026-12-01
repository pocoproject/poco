//
// GuardedTesterClientHelper.cpp
//
// Package: Generated
// Module:  GuardedTesterClientHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "GuardedTesterClientHelper.h"
#include "GuardedTesterProxyFactory.h"
#include "Poco/SingletonHolder.h"


namespace
{
	Poco::SingletonHolder<GuardedTesterClientHelper> shGuardedTesterClientHelper;
}


GuardedTesterClientHelper::GuardedTesterClientHelper():
	_pORB(nullptr)
{
	_pORB = &Poco::RemotingNG::ORB::instance();
	_pORB->registerProxyFactory("GuardedTester", new GuardedTesterProxyFactory);
}


IGuardedTester::Ptr GuardedTesterClientHelper::findImpl(const std::string& uri)
{
	Poco::RemotingNG::Identifiable::Ptr pInterface = _pORB->findObject(uri);
	return pInterface.cast<IGuardedTester>();
}


IGuardedTester::Ptr GuardedTesterClientHelper::findImpl(const std::string& uri, const std::string& protocol)
{
	Poco::RemotingNG::Identifiable::Ptr pInterface = _pORB->findObject(uri, IGuardedTester::remoting__typeId(), protocol);
	return pInterface.cast<IGuardedTester>();
}


GuardedTesterClientHelper& GuardedTesterClientHelper::instance()
{
	return *shGuardedTesterClientHelper.get();
}


