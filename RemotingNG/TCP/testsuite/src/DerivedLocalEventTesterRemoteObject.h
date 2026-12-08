//
// DerivedLocalEventTesterRemoteObject.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterRemoteObject
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_DerivedLocalEventTesterRemoteObject_INCLUDED
#define RemotingNG_TCP_DerivedLocalEventTesterRemoteObject_INCLUDED


#include "IDerivedLocalEventTester.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/RemoteObject.h"
#include "Poco/SharedPtr.h"


class DerivedLocalEventTesterRemoteObject: public IDerivedLocalEventTester, public Poco::RemotingNG::RemoteObject
	/// A service with a remote event of its own, derived from a class
	/// that is not remote and has an event.
{
public:
	using Ptr = Poco::AutoPtr<DerivedLocalEventTesterRemoteObject>;

	DerivedLocalEventTesterRemoteObject(const Poco::RemotingNG::Identifiable::ObjectId& oid, Poco::SharedPtr<DerivedLocalEventTester> pServiceObject);
		/// Creates a DerivedLocalEventTesterRemoteObject.

	~DerivedLocalEventTesterRemoteObject() override;
		/// Destroys the DerivedLocalEventTesterRemoteObject.

	int echo(int i) override;
		/// Returns i.

	std::string remoting__enableEvents(Poco::RemotingNG::Listener::Ptr, bool = true) override;

	void remoting__enableRemoteEvents(const std::string& protocol) override;

	[[nodiscard]] bool remoting__hasEvents() const override;

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

protected:
	void event__derivedEvent(std::string& data);

private:
	Poco::SharedPtr<DerivedLocalEventTester> _pServiceObject;
};


inline int DerivedLocalEventTesterRemoteObject::echo(int i)
{
	return _pServiceObject->echo(i);
}


inline const Poco::RemotingNG::Identifiable::TypeId& DerivedLocalEventTesterRemoteObject::remoting__typeId() const
{
	return IDerivedLocalEventTester::remoting__typeId();
}




#endif // RemotingNG_TCP_DerivedLocalEventTesterRemoteObject_INCLUDED

