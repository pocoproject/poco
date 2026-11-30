//
// DerivedLocalEventTesterClientHelper.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterClientHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_DerivedLocalEventTesterClientHelper_INCLUDED
#define RemotingNG_TCP_DerivedLocalEventTesterClientHelper_INCLUDED


#include "IDerivedLocalEventTester.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/ORB.h"


class DerivedLocalEventTesterClientHelper
	/// A service with a remote event of its own, derived from a class
	/// that is not remote and has an event.
{
public:
	DerivedLocalEventTesterClientHelper();
		/// Creates a DerivedLocalEventTesterClientHelper.

	~DerivedLocalEventTesterClientHelper() = default;
		/// Destroys the DerivedLocalEventTesterClientHelper.

	static IDerivedLocalEventTester::Ptr find(const std::string& uri);
		/// Return an interface for the service object identified by the given URI.
		///
		/// Depending on whether the service object has been registered on the same ORB, or not,
		/// the ORB will either return a RemoteObject (with forwards calls locally, without the
		/// need for serialization/deserialization), or a Proxy.
		///
		/// The URI must have the following format: <scheme>://<authority>/<protocol>/<typeId>/<objectId>

	static IDerivedLocalEventTester::Ptr find(const std::string& uri, const std::string& protocol);
		/// Return a Proxy for the service object identified by the given URI.
		///
		/// The given protocol name is used to determine the Transport used by
		/// the Proxy. This is used for objects identified by URIs that do not
		/// follow the standard Remoting URI structure.

private:
	IDerivedLocalEventTester::Ptr findImpl(const std::string& uri);

	IDerivedLocalEventTester::Ptr findImpl(const std::string& uri, const std::string& protocol);

	static DerivedLocalEventTesterClientHelper& instance();

	Poco::RemotingNG::ORB* _pORB;
};


inline IDerivedLocalEventTester::Ptr DerivedLocalEventTesterClientHelper::find(const std::string& uri)
{
	return DerivedLocalEventTesterClientHelper::instance().findImpl(uri);
}


inline IDerivedLocalEventTester::Ptr DerivedLocalEventTesterClientHelper::find(const std::string& uri, const std::string& protocol)
{
	return DerivedLocalEventTesterClientHelper::instance().findImpl(uri, protocol);
}




#endif // RemotingNG_TCP_DerivedLocalEventTesterClientHelper_INCLUDED

