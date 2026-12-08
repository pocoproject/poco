//
// DerivedLocalEventTesterSkeleton.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterSkeleton
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_DerivedLocalEventTesterSkeleton_INCLUDED
#define RemotingNG_TCP_DerivedLocalEventTesterSkeleton_INCLUDED


#include "DerivedLocalEventTesterRemoteObject.h"
#include "Poco/RemotingNG/Skeleton.h"


class DerivedLocalEventTesterSkeleton: public Poco::RemotingNG::Skeleton
	/// A service with a remote event of its own, derived from a class
	/// that is not remote and has an event.
{
public:
	DerivedLocalEventTesterSkeleton();
		/// Creates a DerivedLocalEventTesterSkeleton.

	~DerivedLocalEventTesterSkeleton() override = default;
		/// Destroys a DerivedLocalEventTesterSkeleton.

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& DerivedLocalEventTesterSkeleton::remoting__typeId() const
{
	return IDerivedLocalEventTester::remoting__typeId();
}




#endif // RemotingNG_TCP_DerivedLocalEventTesterSkeleton_INCLUDED

