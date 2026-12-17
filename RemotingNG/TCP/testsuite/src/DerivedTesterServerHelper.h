//
// DerivedTesterServerHelper.h
//
// Package: Generated
// Module:  DerivedTesterServerHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef DerivedTesterServerHelper_INCLUDED
#define DerivedTesterServerHelper_INCLUDED


#include "DerivedTester.h"
#include "DerivedTesterRemoteObject.h"
#include "IDerivedTester.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/ORB.h"
#include "Poco/RemotingNG/ServerHelper.h"


class DerivedTesterServerHelper
	/// A service without attributes of its own that inherits the methods
	/// and events of GuardedBase and their requirement of an authenticated client.
{
public:
	using Service = DerivedTester;

	DerivedTesterServerHelper();
		/// Creates a DerivedTesterServerHelper.

	~DerivedTesterServerHelper() = default;
		/// Destroys the DerivedTesterServerHelper.

	static Poco::AutoPtr<DerivedTesterRemoteObject> createRemoteObject(Poco::SharedPtr<DerivedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates and returns a RemoteObject wrapper for the given DerivedTester instance.

	static void enableEvents(const std::string& uri, const std::string& protocol);
		/// Enables remote events for the RemoteObject identified by the given URI.
		///
		/// Events will be delivered using the Transport for the given protocol.
		/// Can be called multiple times for the same URI with different protocols.

	static std::string registerObject(Poco::SharedPtr<DerivedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid, const std::string& listenerId);
		/// Creates a RemoteObject wrapper for the given DerivedTester instance
		/// and registers it with the ORB and the Listener instance
		/// uniquely identified by the Listener's ID.
		/// 
		///	Returns the URI created for the object.

	static std::string registerRemoteObject(Poco::AutoPtr<DerivedTesterRemoteObject> pRemoteObject, const std::string& listenerId);
		/// Registers the given RemoteObject with the ORB and the Listener instance
		/// uniquely identified by the Listener's ID.
		/// 
		///	Returns the URI created for the object.

	static void shutdown();
		/// Removes the Skeleton for DerivedTester from the ORB.

	static void unregisterObject(const std::string& uri);
		/// Unregisters a service object identified by URI from the ORB.

private:
	static Poco::AutoPtr<DerivedTesterRemoteObject> createRemoteObjectImpl(Poco::SharedPtr<DerivedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid);

	void enableEventsImpl(const std::string& uri, const std::string& protocol);

	static DerivedTesterServerHelper& instance();
		/// Returns a static instance of the helper class.

	std::string registerObjectImpl(Poco::AutoPtr<DerivedTesterRemoteObject> pRemoteObject, const std::string& listenerId);

	void registerSkeleton();

	void unregisterObjectImpl(const std::string& uri);

	void unregisterSkeleton();

	Poco::RemotingNG::ORB* _pORB;
};


inline Poco::AutoPtr<DerivedTesterRemoteObject> DerivedTesterServerHelper::createRemoteObject(Poco::SharedPtr<DerivedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid)
{
	return DerivedTesterServerHelper::instance().createRemoteObjectImpl(pServiceObject, oid);
}


inline void DerivedTesterServerHelper::enableEvents(const std::string& uri, const std::string& protocol)
{
	DerivedTesterServerHelper::instance().enableEventsImpl(uri, protocol);
}


inline std::string DerivedTesterServerHelper::registerObject(Poco::SharedPtr<DerivedTester> pServiceObject, const Poco::RemotingNG::Identifiable::ObjectId& oid, const std::string& listenerId)
{
	return DerivedTesterServerHelper::instance().registerObjectImpl(createRemoteObject(pServiceObject, oid), listenerId);
}


inline std::string DerivedTesterServerHelper::registerRemoteObject(Poco::AutoPtr<DerivedTesterRemoteObject> pRemoteObject, const std::string& listenerId)
{
	return DerivedTesterServerHelper::instance().registerObjectImpl(pRemoteObject, listenerId);
}


inline void DerivedTesterServerHelper::unregisterObject(const std::string& uri)
{
	DerivedTesterServerHelper::instance().unregisterObjectImpl(uri);
}




REMOTING_SPECIALIZE_SERVER_HELPER(, DerivedTester)


#endif // DerivedTesterServerHelper_INCLUDED

