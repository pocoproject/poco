//
// GuardedTesterEventDispatcher.h
//
// Package: Generated
// Module:  GuardedTesterEventDispatcher
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedTesterEventDispatcher_INCLUDED
#define GuardedTesterEventDispatcher_INCLUDED


#include "IGuardedTester.h"
#include "Poco/RemotingNG/EventDispatcher.h"


class GuardedTesterEventDispatcher: public Poco::RemotingNG::EventDispatcher
	/// A service whose methods and events need the permission "perm1".
{
public:
	GuardedTesterEventDispatcher(IGuardedTester* pInterface, const Poco::RemotingNG::Identifiable::ObjectId& objectId, const std::string& protocol);
		/// Creates a GuardedTesterEventDispatcher.

	~GuardedTesterEventDispatcher() override;
		/// Destroys the GuardedTesterEventDispatcher.

	void event__testOneWayEvent(const void* pSender, std::string& data);

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

private:
	void event__testOneWayEventImpl(const std::string& subscriberURI, std::string& data);

	static const std::string DEFAULT_NS;
	Poco::RemotingNG::Identifiable::ObjectId _objectId;
	IGuardedTester* _pInterface;
};


inline const Poco::RemotingNG::Identifiable::TypeId& GuardedTesterEventDispatcher::remoting__typeId() const
{
	return IGuardedTester::remoting__typeId();
}




#endif // GuardedTesterEventDispatcher_INCLUDED

