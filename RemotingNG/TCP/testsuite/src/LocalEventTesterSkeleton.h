//
// LocalEventTesterSkeleton.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  LocalEventTesterSkeleton
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_LocalEventTesterSkeleton_INCLUDED
#define RemotingNG_TCP_LocalEventTesterSkeleton_INCLUDED


#include "LocalEventTesterRemoteObject.h"
#include "Poco/RemotingNG/Skeleton.h"


class LocalEventTesterSkeleton: public Poco::RemotingNG::Skeleton
	/// A service whose only event is not remote.
{
public:
	LocalEventTesterSkeleton();
		/// Creates a LocalEventTesterSkeleton.

	~LocalEventTesterSkeleton() override = default;
		/// Destroys a LocalEventTesterSkeleton.

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& LocalEventTesterSkeleton::remoting__typeId() const
{
	return ILocalEventTester::remoting__typeId();
}




#endif // RemotingNG_TCP_LocalEventTesterSkeleton_INCLUDED

