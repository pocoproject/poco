//
// GuardedTesterServerHelper.h
//
// Package: Generated
// Module:  GuardedTesterServerHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedTesterServerHelper_INCLUDED
#define GuardedTesterServerHelper_INCLUDED


#include "GuardedTester.h"
#include "GuardedTesterRemoteObject.h"
#include "IGuardedTester.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/ORB.h"
#include "Poco/RemotingNG/ServerHelper.h"


class GuardedTesterServerHelper
	/// A service whose methods and events need the permission "perm1".
{
public:
	using Service = GuardedTester;

	GuardedTesterServerHelper();
		/// Creates a GuardedTesterServerHelper.

	~GuardedTesterServerHelper() = default;
		/// Destroys the GuardedTesterServerHelper.

	static Poco::AutoPtr<GuardedTesterRemoteObject> createRemoteObject(Poco::SharedPtr<GuardedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates and returns a RemoteObject wrapper for the given GuardedTester instance.

	static void enableEvents(const std::string& uri, const std::string& protocol);
		/// Enables remote events for the RemoteObject identified by the given URI.
		///
		/// Events will be delivered using the Transport for the given protocol.
		/// Can be called multiple times for the same URI with different protocols.

	static std::string registerObject(Poco::SharedPtr<GuardedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid, const std::string& listenerId);
		/// Creates a RemoteObject wrapper for the given GuardedTester instance
		/// and registers it with the ORB and the Listener instance
		/// uniquely identified by the Listener's ID.
		/// 
		///	Returns the URI created for the object.

	static std::string registerRemoteObject(Poco::AutoPtr<GuardedTesterRemoteObject> pRemoteObject, const std::string& listenerId);
		/// Registers the given RemoteObject with the ORB and the Listener instance
		/// uniquely identified by the Listener's ID.
		/// 
		///	Returns the URI created for the object.

	static void shutdown();
		/// Removes the Skeleton for GuardedTester from the ORB.

	static void unregisterObject(const std::string& uri);
		/// Unregisters a service object identified by URI from the ORB.

private:
	static Poco::AutoPtr<GuardedTesterRemoteObject> createRemoteObjectImpl(Poco::SharedPtr<GuardedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid);

	void enableEventsImpl(const std::string& uri, const std::string& protocol);

	static GuardedTesterServerHelper& instance();
		/// Returns a static instance of the helper class.

	std::string registerObjectImpl(Poco::AutoPtr<GuardedTesterRemoteObject> pRemoteObject, const std::string& listenerId);

	void registerSkeleton();

	void unregisterObjectImpl(const std::string& uri);

	void unregisterSkeleton();

	Poco::RemotingNG::ORB* _pORB;
};


inline Poco::AutoPtr<GuardedTesterRemoteObject> GuardedTesterServerHelper::createRemoteObject(Poco::SharedPtr<GuardedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid)
{
	return GuardedTesterServerHelper::instance().createRemoteObjectImpl(pServiceObject, oid);
}


inline void GuardedTesterServerHelper::enableEvents(const std::string& uri, const std::string& protocol)
{
	GuardedTesterServerHelper::instance().enableEventsImpl(uri, protocol);
}


inline std::string GuardedTesterServerHelper::registerObject(Poco::SharedPtr<GuardedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid, const std::string& listenerId)
{
	return GuardedTesterServerHelper::instance().registerObjectImpl(createRemoteObject(pServiceObject, oid), listenerId);
}


inline std::string GuardedTesterServerHelper::registerRemoteObject(Poco::AutoPtr<GuardedTesterRemoteObject> pRemoteObject, const std::string& listenerId)
{
	return GuardedTesterServerHelper::instance().registerObjectImpl(pRemoteObject, listenerId);
}


inline void GuardedTesterServerHelper::unregisterObject(const std::string& uri)
{
	GuardedTesterServerHelper::instance().unregisterObjectImpl(uri);
}




REMOTING_SPECIALIZE_SERVER_HELPER(, GuardedTester)


#endif // GuardedTesterServerHelper_INCLUDED

