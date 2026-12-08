//
// GuardedBaseRemoteObject.h
//
// Package: Generated
// Module:  GuardedBaseRemoteObject
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedBaseRemoteObject_INCLUDED
#define GuardedBaseRemoteObject_INCLUDED


#include "IGuardedBase.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/RemoteObject.h"
#include "Poco/SharedPtr.h"


class GuardedBaseRemoteObject: public IGuardedBase, public Poco::RemotingNG::RemoteObject
	/// A service base class whose methods and events need an authenticated client.
{
public:
	using Ptr = Poco::AutoPtr<GuardedBaseRemoteObject>;

	GuardedBaseRemoteObject(const Poco::RemotingNG::Identifiable::ObjectId& oid, Poco::SharedPtr<GuardedBase> pServiceObject);
		/// Creates a GuardedBaseRemoteObject.

	~GuardedBaseRemoteObject() override;
		/// Destroys the GuardedBaseRemoteObject.

	int baseInt(int i) override;
		/// Returns i.

	void fireBaseEvent(const std::string& arg) override;
		/// Fires baseEvent with the given argument.

	std::string remoting__enableEvents(Poco::RemotingNG::Listener::Ptr, bool = true) override;

	void remoting__enableRemoteEvents(const std::string& protocol) override;

	[[nodiscard]] bool remoting__hasEvents() const override;

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

protected:
	void event__baseEvent(std::string& data);

private:
	Poco::SharedPtr<GuardedBase> _pServiceObject;
};


inline int GuardedBaseRemoteObject::baseInt(int i)
{
	return _pServiceObject->baseInt(i);
}


inline void GuardedBaseRemoteObject::fireBaseEvent(const std::string& arg)
{
	_pServiceObject->fireBaseEvent(arg);
}


inline const Poco::RemotingNG::Identifiable::TypeId& GuardedBaseRemoteObject::remoting__typeId() const
{
	return IGuardedBase::remoting__typeId();
}




#endif // GuardedBaseRemoteObject_INCLUDED

