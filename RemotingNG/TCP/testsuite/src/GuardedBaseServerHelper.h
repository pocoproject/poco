//
// GuardedBaseServerHelper.h
//
// Package: Generated
// Module:  GuardedBaseServerHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedBaseServerHelper_INCLUDED
#define GuardedBaseServerHelper_INCLUDED


#include "GuardedBase.h"
#include "GuardedBaseRemoteObject.h"
#include "IGuardedBase.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/ORB.h"
#include "Poco/RemotingNG/ServerHelper.h"


class GuardedBaseServerHelper
	/// A service base class whose methods and events need an authenticated client.
{
public:
	using Service = GuardedBase;

	GuardedBaseServerHelper();
		/// Creates a GuardedBaseServerHelper.

	~GuardedBaseServerHelper() = default;
		/// Destroys the GuardedBaseServerHelper.

	static Poco::AutoPtr<GuardedBaseRemoteObject> createRemoteObject(Poco::SharedPtr<GuardedBase> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates and returns a RemoteObject wrapper for the given GuardedBase instance.

	static void enableEvents(const std::string& uri, const std::string& protocol);
		/// Enables remote events for the RemoteObject identified by the given URI.
		///
		/// Events will be delivered using the Transport for the given protocol.
		/// Can be called multiple times for the same URI with different protocols.

	static std::string registerObject(Poco::SharedPtr<GuardedBase> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid, const std::string& listenerId);
		/// Creates a RemoteObject wrapper for the given GuardedBase instance
		/// and registers it with the ORB and the Listener instance
		/// uniquely identified by the Listener's ID.
		/// 
		///	Returns the URI created for the object.

	static std::string registerRemoteObject(Poco::AutoPtr<GuardedBaseRemoteObject> pRemoteObject, const std::string& listenerId);
		/// Registers the given RemoteObject with the ORB and the Listener instance
		/// uniquely identified by the Listener's ID.
		/// 
		///	Returns the URI created for the object.

	static void shutdown();
		/// Removes the Skeleton for GuardedBase from the ORB.

	static void unregisterObject(const std::string& uri);
		/// Unregisters a service object identified by URI from the ORB.

private:
	static Poco::AutoPtr<GuardedBaseRemoteObject> createRemoteObjectImpl(Poco::SharedPtr<GuardedBase> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid);

	void enableEventsImpl(const std::string& uri, const std::string& protocol);

	static GuardedBaseServerHelper& instance();
		/// Returns a static instance of the helper class.

	std::string registerObjectImpl(Poco::AutoPtr<GuardedBaseRemoteObject> pRemoteObject, const std::string& listenerId);

	void registerSkeleton();

	void unregisterObjectImpl(const std::string& uri);

	void unregisterSkeleton();

	Poco::RemotingNG::ORB* _pORB;
};


inline Poco::AutoPtr<GuardedBaseRemoteObject> GuardedBaseServerHelper::createRemoteObject(Poco::SharedPtr<GuardedBase> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid)
{
	return GuardedBaseServerHelper::instance().createRemoteObjectImpl(pServiceObject, oid);
}


inline void GuardedBaseServerHelper::enableEvents(const std::string& uri, const std::string& protocol)
{
	GuardedBaseServerHelper::instance().enableEventsImpl(uri, protocol);
}


inline std::string GuardedBaseServerHelper::registerObject(Poco::SharedPtr<GuardedBase> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid, const std::string& listenerId)
{
	return GuardedBaseServerHelper::instance().registerObjectImpl(createRemoteObject(pServiceObject, oid), listenerId);
}


inline std::string GuardedBaseServerHelper::registerRemoteObject(Poco::AutoPtr<GuardedBaseRemoteObject> pRemoteObject, const std::string& listenerId)
{
	return GuardedBaseServerHelper::instance().registerObjectImpl(pRemoteObject, listenerId);
}


inline void GuardedBaseServerHelper::unregisterObject(const std::string& uri)
{
	GuardedBaseServerHelper::instance().unregisterObjectImpl(uri);
}




REMOTING_SPECIALIZE_SERVER_HELPER(, GuardedBase)


#endif // GuardedBaseServerHelper_INCLUDED

