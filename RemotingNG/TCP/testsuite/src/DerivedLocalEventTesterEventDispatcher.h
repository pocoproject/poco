//
// DerivedLocalEventTesterEventDispatcher.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterEventDispatcher
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_DerivedLocalEventTesterEventDispatcher_INCLUDED
#define RemotingNG_TCP_DerivedLocalEventTesterEventDispatcher_INCLUDED


#include "IDerivedLocalEventTester.h"
#include "Poco/RemotingNG/EventDispatcher.h"


class DerivedLocalEventTesterEventDispatcher: public Poco::RemotingNG::EventDispatcher
	/// A service with a remote event of its own, derived from a class
	/// that is not remote and has an event.
{
public:
	DerivedLocalEventTesterEventDispatcher(IDerivedLocalEventTester* pInterface, const Poco::RemotingNG::Identifiable::ObjectId& objectId, const std::string& protocol);
		/// Creates a DerivedLocalEventTesterEventDispatcher.

	~DerivedLocalEventTesterEventDispatcher() override;
		/// Destroys the DerivedLocalEventTesterEventDispatcher.

	void event__derivedEvent(const void* pSender, std::string& data);

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

private:
	void event__derivedEventImpl(const std::string& subscriberURI, std::string& data);

	static const std::string DEFAULT_NS;
	Poco::RemotingNG::Identifiable::ObjectId _objectId;
	IDerivedLocalEventTester* _pInterface;
};


inline const Poco::RemotingNG::Identifiable::TypeId& DerivedLocalEventTesterEventDispatcher::remoting__typeId() const
{
	return IDerivedLocalEventTester::remoting__typeId();
}




#endif // RemotingNG_TCP_DerivedLocalEventTesterEventDispatcher_INCLUDED

