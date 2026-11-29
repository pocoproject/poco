//
// GuardedBaseClientHelper.cpp
//
// Package: Generated
// Module:  GuardedBaseClientHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "GuardedBaseClientHelper.h"
#include "GuardedBaseProxyFactory.h"
#include "Poco/SingletonHolder.h"


namespace
{
	Poco::SingletonHolder<GuardedBaseClientHelper> shGuardedBaseClientHelper;
}


GuardedBaseClientHelper::GuardedBaseClientHelper():
	_pORB(nullptr)
{
	_pORB = &Poco::RemotingNG::ORB::instance();
	_pORB->registerProxyFactory("GuardedBase", new GuardedBaseProxyFactory);
}


IGuardedBase::Ptr GuardedBaseClientHelper::findImpl(const std::string& uri)
{
	Poco::RemotingNG::Identifiable::Ptr pInterface = _pORB->findObject(uri);
	return pInterface.cast<IGuardedBase>();
}


IGuardedBase::Ptr GuardedBaseClientHelper::findImpl(const std::string& uri, const std::string& protocol)
{
	Poco::RemotingNG::Identifiable::Ptr pInterface = _pORB->findObject(uri, IGuardedBase::remoting__typeId(), protocol);
	return pInterface.cast<IGuardedBase>();
}


GuardedBaseClientHelper& GuardedBaseClientHelper::instance()
{
	return *shGuardedBaseClientHelper.get();
}


