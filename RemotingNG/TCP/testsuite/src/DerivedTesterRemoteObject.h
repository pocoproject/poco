//
// DerivedTesterRemoteObject.h
//
// Package: Generated
// Module:  DerivedTesterRemoteObject
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef DerivedTesterRemoteObject_INCLUDED
#define DerivedTesterRemoteObject_INCLUDED


#include "IDerivedTester.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/RemoteObject.h"
#include "Poco/SharedPtr.h"


class DerivedTesterRemoteObject: public IDerivedTester, public Poco::RemotingNG::RemoteObject
	/// A service without attributes of its own that inherits the methods
	/// and events of GuardedBase and their requirement of an authenticated client.
{
public:
	using Ptr = Poco::AutoPtr<DerivedTesterRemoteObject>;

	DerivedTesterRemoteObject(const Poco::RemotingNG::Identifiable::ObjectId& oid, Poco::SharedPtr<DerivedTester> pServiceObject);
		/// Creates a DerivedTesterRemoteObject.

	~DerivedTesterRemoteObject() override;
		/// Destroys the DerivedTesterRemoteObject.

	int baseInt(int i) override;
		/// Returns i.

	void fireBaseEvent(const std::string& arg) override;
		/// Fires baseEvent with the given argument.

	std::string remoting__enableEvents(Poco::RemotingNG::Listener::Ptr, bool = true) override;

	void remoting__enableRemoteEvents(const std::string& protocol) override;

	[[nodiscard]] bool remoting__hasEvents() const override;

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

	int testInt1(int i) override;
		/// Returns i.

protected:
	void event__baseEvent(std::string& data);

private:
	Poco::SharedPtr<DerivedTester> _pServiceObject;
};


inline int DerivedTesterRemoteObject::baseInt(int i)
{
	return _pServiceObject->baseInt(i);
}


inline void DerivedTesterRemoteObject::fireBaseEvent(const std::string& arg)
{
	_pServiceObject->fireBaseEvent(arg);
}


inline const Poco::RemotingNG::Identifiable::TypeId& DerivedTesterRemoteObject::remoting__typeId() const
{
	return IDerivedTester::remoting__typeId();
}


inline int DerivedTesterRemoteObject::testInt1(int i)
{
	return _pServiceObject->testInt1(i);
}




#endif // DerivedTesterRemoteObject_INCLUDED

