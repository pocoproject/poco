//
// DerivedTesterEventDispatcher.h
//
// Package: Generated
// Module:  DerivedTesterEventDispatcher
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef DerivedTesterEventDispatcher_INCLUDED
#define DerivedTesterEventDispatcher_INCLUDED


#include "IDerivedTester.h"
#include "Poco/RemotingNG/EventDispatcher.h"


class DerivedTesterEventDispatcher: public Poco::RemotingNG::EventDispatcher
	/// A service without attributes of its own that inherits the methods
	/// and events of GuardedBase and their requirement of an authenticated client.
{
public:
	DerivedTesterEventDispatcher(IDerivedTester* pInterface, const Poco::RemotingNG::Identifiable::ObjectId& objectId, const std::string& protocol);
		/// Creates a DerivedTesterEventDispatcher.

	~DerivedTesterEventDispatcher() override;
		/// Destroys the DerivedTesterEventDispatcher.

	void event__baseEvent(const void* pSender, std::string& data);

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

private:
	void event__baseEventImpl(const std::string& subscriberURI, std::string& data);

	static const std::string DEFAULT_NS;
	Poco::RemotingNG::Identifiable::ObjectId _objectId;
	IDerivedTester* _pInterface;
};


inline const Poco::RemotingNG::Identifiable::TypeId& DerivedTesterEventDispatcher::remoting__typeId() const
{
	return IDerivedTester::remoting__typeId();
}




#endif // DerivedTesterEventDispatcher_INCLUDED

