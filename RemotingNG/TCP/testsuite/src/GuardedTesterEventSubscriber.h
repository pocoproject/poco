//
// GuardedTesterEventSubscriber.h
//
// Package: Generated
// Module:  GuardedTesterEventSubscriber
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedTesterEventSubscriber_INCLUDED
#define GuardedTesterEventSubscriber_INCLUDED


#include "GuardedTesterProxy.h"
#include "Poco/RemotingNG/EventSubscriber.h"


class GuardedTesterEventSubscriber: public Poco::RemotingNG::EventSubscriber
	/// A service whose methods and events need the permission "perm1".
{
public:
	GuardedTesterEventSubscriber(const std::string& uri, GuardedTesterProxy* pProxy);
		/// Creates a GuardedTesterEventSubscriber.

	~GuardedTesterEventSubscriber() override = default;
		/// Destroys the GuardedTesterEventSubscriber.

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

private:
	void event__testOneWayEvent(std::string&);

public:
	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& GuardedTesterEventSubscriber::remoting__typeId() const
{
	return IGuardedTester::remoting__typeId();
}




#endif // GuardedTesterEventSubscriber_INCLUDED

