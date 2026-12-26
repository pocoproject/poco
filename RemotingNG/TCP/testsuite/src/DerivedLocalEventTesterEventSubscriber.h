//
// DerivedLocalEventTesterEventSubscriber.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterEventSubscriber
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_DerivedLocalEventTesterEventSubscriber_INCLUDED
#define RemotingNG_TCP_DerivedLocalEventTesterEventSubscriber_INCLUDED


#include "DerivedLocalEventTesterProxy.h"
#include "Poco/RemotingNG/EventSubscriber.h"


class DerivedLocalEventTesterEventSubscriber: public Poco::RemotingNG::EventSubscriber
	/// A service with a remote event of its own, derived from a class
	/// that is not remote and has an event.
{
public:
	DerivedLocalEventTesterEventSubscriber(const std::string& uri, DerivedLocalEventTesterProxy* pProxy);
		/// Creates a DerivedLocalEventTesterEventSubscriber.

	~DerivedLocalEventTesterEventSubscriber() override = default;
		/// Destroys the DerivedLocalEventTesterEventSubscriber.

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

private:
	void event__derivedEvent(std::string&);

public:
	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& DerivedLocalEventTesterEventSubscriber::remoting__typeId() const
{
	return IDerivedLocalEventTester::remoting__typeId();
}




#endif // RemotingNG_TCP_DerivedLocalEventTesterEventSubscriber_INCLUDED

