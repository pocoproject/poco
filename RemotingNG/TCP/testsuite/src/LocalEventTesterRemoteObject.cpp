//
// LocalEventTesterRemoteObject.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  LocalEventTesterRemoteObject
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "LocalEventTesterRemoteObject.h"


LocalEventTesterRemoteObject::LocalEventTesterRemoteObject(const Poco::RemotingNG::Identifiable::ObjectId& oid, Poco::SharedPtr<LocalEventTester> pServiceObject):
	ILocalEventTester(),
	Poco::RemotingNG::RemoteObject(oid),
	_pServiceObject(pServiceObject)
{
}


LocalEventTesterRemoteObject::~LocalEventTesterRemoteObject()
{
	try
	{
	}
	catch (...)
	{
		poco_unexpected();
	}
}


