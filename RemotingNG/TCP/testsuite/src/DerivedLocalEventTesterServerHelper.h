//
// DerivedLocalEventTesterServerHelper.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterServerHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_DerivedLocalEventTesterServerHelper_INCLUDED
#define RemotingNG_TCP_DerivedLocalEventTesterServerHelper_INCLUDED


#include "DerivedLocalEventTesterRemoteObject.h"
#include "IDerivedLocalEventTester.h"
#include "LocalEventTester.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/ORB.h"
#include "Poco/RemotingNG/ServerHelper.h"


class DerivedLocalEventTesterServerHelper
	/// A service with a remote event of its own, derived from a class
	/// that is not remote and has an event.
{
public:
	using Service = DerivedLocalEventTester;

	DerivedLocalEventTesterServerHelper();
		/// Creates a DerivedLocalEventTesterServerHelper.

	~DerivedLocalEventTesterServerHelper() = default;
		/// Destroys the DerivedLocalEventTesterServerHelper.

	static Poco::AutoPtr<DerivedLocalEventTesterRemoteObject> createRemoteObject(Poco::SharedPtr<DerivedLocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates and returns a RemoteObject wrapper for the given DerivedLocalEventTester instance.

	static void enableEvents(const std::string& uri, const std::string& protocol);
		/// Enables remote events for the RemoteObject identified by the given URI.
		///
		/// Events will be delivered using the Transport for the given protocol.
		/// Can be called multiple times for the same URI with different protocols.

	static std::string registerObject(Poco::SharedPtr<DerivedLocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid, const std::string& listenerId);
		/// Creates a RemoteObject wrapper for the given DerivedLocalEventTester instance
		/// and registers it with the ORB and the Listener instance
		/// uniquely identified by the Listener's ID.
		/// 
		///	Returns the URI created for the object.

	static std::string registerRemoteObject(Poco::AutoPtr<DerivedLocalEventTesterRemoteObject> pRemoteObject, const std::string& listenerId);
		/// Registers the given RemoteObject with the ORB and the Listener instance
		/// uniquely identified by the Listener's ID.
		/// 
		///	Returns the URI created for the object.

	static void shutdown();
		/// Removes the Skeleton for DerivedLocalEventTester from the ORB.

	static void unregisterObject(const std::string& uri);
		/// Unregisters a service object identified by URI from the ORB.

private:
	static Poco::AutoPtr<DerivedLocalEventTesterRemoteObject> createRemoteObjectImpl(Poco::SharedPtr<DerivedLocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid);

	void enableEventsImpl(const std::string& uri, const std::string& protocol);

	static DerivedLocalEventTesterServerHelper& instance();
		/// Returns a static instance of the helper class.

	std::string registerObjectImpl(Poco::AutoPtr<DerivedLocalEventTesterRemoteObject> pRemoteObject, const std::string& listenerId);

	void registerSkeleton();

	void unregisterObjectImpl(const std::string& uri);

	void unregisterSkeleton();

	Poco::RemotingNG::ORB* _pORB;
};


inline Poco::AutoPtr<DerivedLocalEventTesterRemoteObject> DerivedLocalEventTesterServerHelper::createRemoteObject(Poco::SharedPtr<DerivedLocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid)
{
	return DerivedLocalEventTesterServerHelper::instance().createRemoteObjectImpl(pServiceObject, oid);
}


inline void DerivedLocalEventTesterServerHelper::enableEvents(const std::string& uri, const std::string& protocol)
{
	DerivedLocalEventTesterServerHelper::instance().enableEventsImpl(uri, protocol);
}


inline std::string DerivedLocalEventTesterServerHelper::registerObject(Poco::SharedPtr<DerivedLocalEventTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid, const std::string& listenerId)
{
	return DerivedLocalEventTesterServerHelper::instance().registerObjectImpl(createRemoteObject(pServiceObject, oid), listenerId);
}


inline std::string DerivedLocalEventTesterServerHelper::registerRemoteObject(Poco::AutoPtr<DerivedLocalEventTesterRemoteObject> pRemoteObject, const std::string& listenerId)
{
	return DerivedLocalEventTesterServerHelper::instance().registerObjectImpl(pRemoteObject, listenerId);
}


inline void DerivedLocalEventTesterServerHelper::unregisterObject(const std::string& uri)
{
	DerivedLocalEventTesterServerHelper::instance().unregisterObjectImpl(uri);
}




REMOTING_SPECIALIZE_SERVER_HELPER(, DerivedLocalEventTester)


#endif // RemotingNG_TCP_DerivedLocalEventTesterServerHelper_INCLUDED

