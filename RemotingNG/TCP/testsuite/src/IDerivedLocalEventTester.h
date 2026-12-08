//
// IDerivedLocalEventTester.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  IDerivedLocalEventTester
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_IDerivedLocalEventTester_INCLUDED
#define RemotingNG_TCP_IDerivedLocalEventTester_INCLUDED


#include "LocalEventTester.h"
#include "Poco/AutoPtr.h"
#include "Poco/RefCountedObject.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/Listener.h"


class IDerivedLocalEventTester: public virtual Poco::RefCountedObject
	/// A service with a remote event of its own, derived from a class
	/// that is not remote and has an event.
{
public:
	using Ptr = Poco::AutoPtr<IDerivedLocalEventTester>;

	IDerivedLocalEventTester();
		/// Creates a IDerivedLocalEventTester.

	~IDerivedLocalEventTester() override = default;
		/// Destroys the IDerivedLocalEventTester.

	virtual int echo(int i) = 0;
		/// Returns i.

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

	Poco::BasicEvent<std::string> derivedEvent;
};




#endif // RemotingNG_TCP_IDerivedLocalEventTester_INCLUDED

