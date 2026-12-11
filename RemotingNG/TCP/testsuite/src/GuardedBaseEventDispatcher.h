//
// GuardedBaseEventDispatcher.h
//
// Package: Generated
// Module:  GuardedBaseEventDispatcher
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedBaseEventDispatcher_INCLUDED
#define GuardedBaseEventDispatcher_INCLUDED


#include "IGuardedBase.h"
#include "Poco/RemotingNG/EventDispatcher.h"


class GuardedBaseEventDispatcher: public Poco::RemotingNG::EventDispatcher
	/// A service base class whose methods and events need an authenticated client.
{
public:
	GuardedBaseEventDispatcher(IGuardedBase* pInterface, const Poco::RemotingNG::Identifiable::ObjectId& objectId, const std::string& protocol);
		/// Creates a GuardedBaseEventDispatcher.

	~GuardedBaseEventDispatcher() override;
		/// Destroys the GuardedBaseEventDispatcher.

	void event__baseEvent(const void* pSender, std::string& data);

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

private:
	void event__baseEventImpl(const std::string& subscriberURI, std::string& data);

	static const std::string DEFAULT_NS;
	Poco::RemotingNG::Identifiable::ObjectId _objectId;
	IGuardedBase* _pInterface;
};


inline const Poco::RemotingNG::Identifiable::TypeId& GuardedBaseEventDispatcher::remoting__typeId() const
{
	return IGuardedBase::remoting__typeId();
}




#endif // GuardedBaseEventDispatcher_INCLUDED

