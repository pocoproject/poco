//
// LocalEventTesterRemoteObject.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  LocalEventTesterRemoteObject
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_LocalEventTesterRemoteObject_INCLUDED
#define RemotingNG_TCP_LocalEventTesterRemoteObject_INCLUDED


#include "ILocalEventTester.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/RemoteObject.h"
#include "Poco/SharedPtr.h"


class LocalEventTesterRemoteObject: public ILocalEventTester, public Poco::RemotingNG::RemoteObject
	/// A service whose only event is not remote.
{
public:
	using Ptr = Poco::AutoPtr<LocalEventTesterRemoteObject>;

	LocalEventTesterRemoteObject(const Poco::RemotingNG::Identifiable::ObjectId& oid, Poco::SharedPtr<LocalEventTester> pServiceObject);
		/// Creates a LocalEventTesterRemoteObject.

	~LocalEventTesterRemoteObject() override;
		/// Destroys the LocalEventTesterRemoteObject.

	int echo(int i) override;
		/// Returns i.

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

private:
	Poco::SharedPtr<LocalEventTester> _pServiceObject;
};


inline int LocalEventTesterRemoteObject::echo(int i)
{
	return _pServiceObject->echo(i);
}


inline const Poco::RemotingNG::Identifiable::TypeId& LocalEventTesterRemoteObject::remoting__typeId() const
{
	return ILocalEventTester::remoting__typeId();
}




#endif // RemotingNG_TCP_LocalEventTesterRemoteObject_INCLUDED

