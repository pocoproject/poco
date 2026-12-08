//
// GuardedTesterRemoteObject.h
//
// Package: Generated
// Module:  GuardedTesterRemoteObject
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedTesterRemoteObject_INCLUDED
#define GuardedTesterRemoteObject_INCLUDED


#include "IGuardedTester.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/RemoteObject.h"
#include "Poco/SharedPtr.h"


class GuardedTesterRemoteObject: public IGuardedTester, public Poco::RemotingNG::RemoteObject
	/// A service whose methods and events need the permission "perm1".
{
public:
	using Ptr = Poco::AutoPtr<GuardedTesterRemoteObject>;

	GuardedTesterRemoteObject(const Poco::RemotingNG::Identifiable::ObjectId& oid, Poco::SharedPtr<GuardedTester> pServiceObject);
		/// Creates a GuardedTesterRemoteObject.

	~GuardedTesterRemoteObject() override;
		/// Destroys the GuardedTesterRemoteObject.

	void fireTestOneWayEvent(const std::string& arg) override;
		/// Fires testOneWayEvent with the given argument.

	std::string remoting__enableEvents(Poco::RemotingNG::Listener::Ptr, bool = true) override;

	void remoting__enableRemoteEvents(const std::string& protocol) override;

	[[nodiscard]] bool remoting__hasEvents() const override;

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

	int testInt1(int i) override;
		/// Returns i.

protected:
	void event__testOneWayEvent(std::string& data);

private:
	Poco::SharedPtr<GuardedTester> _pServiceObject;
};


inline void GuardedTesterRemoteObject::fireTestOneWayEvent(const std::string& arg)
{
	_pServiceObject->fireTestOneWayEvent(arg);
}


inline const Poco::RemotingNG::Identifiable::TypeId& GuardedTesterRemoteObject::remoting__typeId() const
{
	return IGuardedTester::remoting__typeId();
}


inline int GuardedTesterRemoteObject::testInt1(int i)
{
	return _pServiceObject->testInt1(i);
}




#endif // GuardedTesterRemoteObject_INCLUDED

