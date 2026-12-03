//
// IGuardedBase.cpp
//
// Package: Generated
// Module:  IGuardedBase
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "IGuardedBase.h"


IGuardedBase::IGuardedBase():
	Poco::RefCountedObject(),
	baseEvent()
{
}


const Poco::RemotingNG::Identifiable::TypeId& IGuardedBase::remoting__typeId()
{
	static const std::string REMOTING__TYPE_ID("GuardedBase");
	return REMOTING__TYPE_ID;
}


