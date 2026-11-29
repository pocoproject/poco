//
// GuardedTesterClientHelper.h
//
// Package: Generated
// Module:  GuardedTesterClientHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedTesterClientHelper_INCLUDED
#define GuardedTesterClientHelper_INCLUDED


#include "IGuardedTester.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/ORB.h"


class GuardedTesterClientHelper
	/// A service whose methods and events need the permission "perm1".
{
public:
	GuardedTesterClientHelper();
		/// Creates a GuardedTesterClientHelper.

	~GuardedTesterClientHelper() = default;
		/// Destroys the GuardedTesterClientHelper.

	static IGuardedTester::Ptr find(const std::string& uri);
		/// Return an interface for the service object identified by the given URI.
		///
		/// Depending on whether the service object has been registered on the same ORB, or not,
		/// the ORB will either return a RemoteObject (with forwards calls locally, without the
		/// need for serialization/deserialization), or a Proxy.
		///
		/// The URI must have the following format: <scheme>://<authority>/<protocol>/<typeId>/<objectId>

	static IGuardedTester::Ptr find(const std::string& uri, const std::string& protocol);
		/// Return a Proxy for the service object identified by the given URI.
		///
		/// The given protocol name is used to determine the Transport used by
		/// the Proxy. This is used for objects identified by URIs that do not
		/// follow the standard Remoting URI structure.

private:
	IGuardedTester::Ptr findImpl(const std::string& uri);

	IGuardedTester::Ptr findImpl(const std::string& uri, const std::string& protocol);

	static GuardedTesterClientHelper& instance();

	Poco::RemotingNG::ORB* _pORB;
};


inline IGuardedTester::Ptr GuardedTesterClientHelper::find(const std::string& uri)
{
	return GuardedTesterClientHelper::instance().findImpl(uri);
}


inline IGuardedTester::Ptr GuardedTesterClientHelper::find(const std::string& uri, const std::string& protocol)
{
	return GuardedTesterClientHelper::instance().findImpl(uri, protocol);
}




#endif // GuardedTesterClientHelper_INCLUDED

