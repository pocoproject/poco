//
// IGuardedTester.h
//
// Package: Generated
// Module:  IGuardedTester
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef IGuardedTester_INCLUDED
#define IGuardedTester_INCLUDED


#include "GuardedTester.h"
#include "Poco/AutoPtr.h"
#include "Poco/RefCountedObject.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/Listener.h"


class IGuardedTester: public virtual Poco::RefCountedObject
	/// A service whose methods and events need the permission "perm1".
{
public:
	using Ptr = Poco::AutoPtr<IGuardedTester>;

	IGuardedTester();
		/// Creates a IGuardedTester.

	~IGuardedTester() override = default;
		/// Destroys the IGuardedTester.

	virtual void fireTestOneWayEvent(const std::string& arg) = 0;
		/// Fires testOneWayEvent with the given argument.

	virtual std::string remoting__enableEvents(Poco::RemotingNG::Listener::Ptr pListener, bool enable = true) = 0;
		/// Enable or disable delivery of remote events.
		///
		/// The given Listener instance must implement the Poco::RemotingNG::EventListener
		/// interface, otherwise this method will fail with a RemotingException.
		///
		/// This method is only used with Proxy objects; calling this method on a
		/// RemoteObject will do nothing.

	[[nodiscard]] static const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId();
		/// Returns the TypeId of the class.

	virtual int testInt1(int i) = 0;
		/// Returns i.

	Poco::BasicEvent<std::string> testOneWayEvent;
};




#endif // IGuardedTester_INCLUDED

