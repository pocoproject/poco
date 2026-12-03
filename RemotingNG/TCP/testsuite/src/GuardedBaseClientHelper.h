//
// GuardedBaseClientHelper.h
//
// Package: Generated
// Module:  GuardedBaseClientHelper
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedBaseClientHelper_INCLUDED
#define GuardedBaseClientHelper_INCLUDED


#include "IGuardedBase.h"
#include "Poco/RemotingNG/Identifiable.h"
#include "Poco/RemotingNG/ORB.h"


class GuardedBaseClientHelper
	/// A service base class whose methods and events need an authenticated client.
{
public:
	GuardedBaseClientHelper();
		/// Creates a GuardedBaseClientHelper.

	~GuardedBaseClientHelper() = default;
		/// Destroys the GuardedBaseClientHelper.

	static IGuardedBase::Ptr find(const std::string& uri);
		/// Return an interface for the service object identified by the given URI.
		///
		/// Depending on whether the service object has been registered on the same ORB, or not,
		/// the ORB will either return a RemoteObject (with forwards calls locally, without the
		/// need for serialization/deserialization), or a Proxy.
		///
		/// The URI must have the following format: <scheme>://<authority>/<protocol>/<typeId>/<objectId>

	static IGuardedBase::Ptr find(const std::string& uri, const std::string& protocol);
		/// Return a Proxy for the service object identified by the given URI.
		///
		/// The given protocol name is used to determine the Transport used by
		/// the Proxy. This is used for objects identified by URIs that do not
		/// follow the standard Remoting URI structure.

private:
	IGuardedBase::Ptr findImpl(const std::string& uri);

	IGuardedBase::Ptr findImpl(const std::string& uri, const std::string& protocol);

	static GuardedBaseClientHelper& instance();

	Poco::RemotingNG::ORB* _pORB;
};


inline IGuardedBase::Ptr GuardedBaseClientHelper::find(const std::string& uri)
{
	return GuardedBaseClientHelper::instance().findImpl(uri);
}


inline IGuardedBase::Ptr GuardedBaseClientHelper::find(const std::string& uri, const std::string& protocol)
{
	return GuardedBaseClientHelper::instance().findImpl(uri, protocol);
}




#endif // GuardedBaseClientHelper_INCLUDED

