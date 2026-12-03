//
// LocalEventTesterServerHelper.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  LocalEventTesterServerHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_LocalEventTesterServerHelper_INCLUDED
#define RemotingNG_TCP_LocalEventTesterServerHelper_INCLUDED


#include "ILocalEventTester.h"
#include "LocalEventTester.h"
#include "LocalEventTesterRemoteObject.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/ORB.h"
#include "Poco/RemotingNG/ServerHelper.h"


class LocalEventTesterServerHelper
	/// A service whose only event is not remote.
{
public:
	using Service = LocalEventTester;

	LocalEventTesterServerHelper();
		/// Creates a LocalEventTesterServerHelper.

	~LocalEventTesterServerHelper() = default;
		/// Destroys the LocalEventTesterServerHelper.

	static Poco::AutoPtr<LocalEventTesterRemoteObject> createRemoteObject(Poco::SharedPtr<LocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates and returns a RemoteObject wrapper for the given LocalEventTester instance.

	static std::string registerObject(Poco::SharedPtr<LocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid, const std::string& listenerId);
		/// Creates a RemoteObject wrapper for the given LocalEventTester instance
		/// and registers it with the ORB and the Listener instance
		/// uniquely identified by the Listener's ID.
		/// 
		///	Returns the URI created for the object.

	static std::string registerRemoteObject(Poco::AutoPtr<LocalEventTesterRemoteObject> pRemoteObject, const std::string& listenerId);
		/// Registers the given RemoteObject with the ORB and the Listener instance
		/// uniquely identified by the Listener's ID.
		/// 
		///	Returns the URI created for the object.

	static void shutdown();
		/// Removes the Skeleton for LocalEventTester from the ORB.

	static void unregisterObject(const std::string& uri);
		/// Unregisters a service object identified by URI from the ORB.

private:
	static Poco::AutoPtr<LocalEventTesterRemoteObject> createRemoteObjectImpl(Poco::SharedPtr<LocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid);

	static LocalEventTesterServerHelper& instance();
		/// Returns a static instance of the helper class.

	std::string registerObjectImpl(Poco::AutoPtr<LocalEventTesterRemoteObject> pRemoteObject, const std::string& listenerId);

	void registerSkeleton();

	void unregisterObjectImpl(const std::string& uri);

	void unregisterSkeleton();

	Poco::RemotingNG::ORB* _pORB;
};


inline Poco::AutoPtr<LocalEventTesterRemoteObject> LocalEventTesterServerHelper::createRemoteObject(Poco::SharedPtr<LocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid)
{
	return LocalEventTesterServerHelper::instance().createRemoteObjectImpl(pServiceObject, oid);
}


inline std::string LocalEventTesterServerHelper::registerObject(Poco::SharedPtr<LocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid, const std::string& listenerId)
{
	return LocalEventTesterServerHelper::instance().registerObjectImpl(createRemoteObject(pServiceObject, oid), listenerId);
}


inline std::string LocalEventTesterServerHelper::registerRemoteObject(Poco::AutoPtr<LocalEventTesterRemoteObject> pRemoteObject, const std::string& listenerId)
{
	return LocalEventTesterServerHelper::instance().registerObjectImpl(pRemoteObject, listenerId);
}


inline void LocalEventTesterServerHelper::unregisterObject(const std::string& uri)
{
	LocalEventTesterServerHelper::instance().unregisterObjectImpl(uri);
}




REMOTING_SPECIALIZE_SERVER_HELPER(, LocalEventTester)


#endif // RemotingNG_TCP_LocalEventTesterServerHelper_INCLUDED

