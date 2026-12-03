//
// LocalEventTesterClientHelper.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  LocalEventTesterClientHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_LocalEventTesterClientHelper_INCLUDED
#define RemotingNG_TCP_LocalEventTesterClientHelper_INCLUDED


#include "ILocalEventTester.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/ORB.h"


class LocalEventTesterClientHelper
	/// A service whose only event is not remote.
{
public:
	LocalEventTesterClientHelper();
		/// Creates a LocalEventTesterClientHelper.

	~LocalEventTesterClientHelper() = default;
		/// Destroys the LocalEventTesterClientHelper.

	static ILocalEventTester::Ptr find(const std::string& uri);
		/// Return an interface for the service object identified by the given URI.
		///
		/// Depending on whether the service object has been registered on the same ORB, or not,
		/// the ORB will either return a RemoteObject (with forwards calls locally, without the
		/// need for serialization/deserialization), or a Proxy.
		///
		/// The URI must have the following format: <scheme>://<authority>/<protocol>/<typeId>/<objectId>

	static ILocalEventTester::Ptr find(const std::string& uri, const std::string& protocol);
		/// Return a Proxy for the service object identified by the given URI.
		///
		/// The given protocol name is used to determine the Transport used by
		/// the Proxy. This is used for objects identified by URIs that do not
		/// follow the standard Remoting URI structure.

private:
	ILocalEventTester::Ptr findImpl(const std::string& uri);

	ILocalEventTester::Ptr findImpl(const std::string& uri, const std::string& protocol);

	static LocalEventTesterClientHelper& instance();

	Poco::RemotingNG::ORB* _pORB;
};


inline ILocalEventTester::Ptr LocalEventTesterClientHelper::find(const std::string& uri)
{
	return LocalEventTesterClientHelper::instance().findImpl(uri);
}


inline ILocalEventTester::Ptr LocalEventTesterClientHelper::find(const std::string& uri, const std::string& protocol)
{
	return LocalEventTesterClientHelper::instance().findImpl(uri, protocol);
}




#endif // RemotingNG_TCP_LocalEventTesterClientHelper_INCLUDED

