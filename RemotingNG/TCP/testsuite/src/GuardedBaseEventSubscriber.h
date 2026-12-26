//
// GuardedBaseEventSubscriber.h
//
// Package: Generated
// Module:  GuardedBaseEventSubscriber
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedBaseEventSubscriber_INCLUDED
#define GuardedBaseEventSubscriber_INCLUDED


#include "GuardedBaseProxy.h"
#include "Poco/RemotingNG/EventSubscriber.h"


class GuardedBaseEventSubscriber: public Poco::RemotingNG::EventSubscriber
	/// A service base class whose methods and events need an authenticated client.
{
public:
	GuardedBaseEventSubscriber(const std::string& uri, GuardedBaseProxy* pProxy);
		/// Creates a GuardedBaseEventSubscriber.

	~GuardedBaseEventSubscriber() override = default;
		/// Destroys the GuardedBaseEventSubscriber.

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

private:
	void event__baseEvent(std::string&);

public:
	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& GuardedBaseEventSubscriber::remoting__typeId() const
{
	return IGuardedBase::remoting__typeId();
}




#endif // GuardedBaseEventSubscriber_INCLUDED

