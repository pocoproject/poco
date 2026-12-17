//
// IGuardedBase.h
//
// Package: Generated
// Module:  IGuardedBase
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef IGuardedBase_INCLUDED
#define IGuardedBase_INCLUDED


#include "GuardedBase.h"
#include "Poco/AutoPtr.h"
#include "Poco/RefCountedObject.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/Listener.h"


class IGuardedBase: public virtual Poco::RefCountedObject
	/// A service base class whose methods and events need an authenticated client.
{
public:
	using Ptr = Poco::AutoPtr<IGuardedBase>;

	IGuardedBase();
		/// Creates a IGuardedBase.

	~IGuardedBase() override = default;
		/// Destroys the IGuardedBase.

	virtual int baseInt(int i) = 0;
		/// Returns i.

	virtual void fireBaseEvent(const std::string& arg) = 0;
		/// Fires baseEvent with the given argument.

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

	Poco::BasicEvent<std::string> baseEvent;
};




#endif // IGuardedBase_INCLUDED

