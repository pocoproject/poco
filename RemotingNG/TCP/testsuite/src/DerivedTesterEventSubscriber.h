//
// DerivedTesterEventSubscriber.h
//
// Package: Generated
// Module:  DerivedTesterEventSubscriber
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef DerivedTesterEventSubscriber_INCLUDED
#define DerivedTesterEventSubscriber_INCLUDED


#include "DerivedTesterProxy.h"
#include "Poco/RemotingNG/EventSubscriber.h"


class DerivedTesterEventSubscriber: public Poco::RemotingNG::EventSubscriber
	/// A service without attributes of its own that inherits the methods
	/// and events of GuardedBase and their requirement of an authenticated client.
{
public:
	DerivedTesterEventSubscriber(const std::string& uri, DerivedTesterProxy* pProxy);
		/// Creates a DerivedTesterEventSubscriber.

	~DerivedTesterEventSubscriber() override = default;
		/// Destroys the DerivedTesterEventSubscriber.

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

private:
	void event__baseEvent(std::string&);

public:
	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& DerivedTesterEventSubscriber::remoting__typeId() const
{
	return IDerivedTester::remoting__typeId();
}




#endif // DerivedTesterEventSubscriber_INCLUDED

