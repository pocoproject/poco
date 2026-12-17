//
// GuardedTesterSkeleton.h
//
// Package: Generated
// Module:  GuardedTesterSkeleton
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedTesterSkeleton_INCLUDED
#define GuardedTesterSkeleton_INCLUDED


#include "GuardedTesterRemoteObject.h"
#include "Poco/RemotingNG/Skeleton.h"


class GuardedTesterSkeleton: public Poco::RemotingNG::Skeleton
	/// A service whose methods and events need the permission "perm1".
{
public:
	GuardedTesterSkeleton();
		/// Creates a GuardedTesterSkeleton.

	~GuardedTesterSkeleton() override = default;
		/// Destroys a GuardedTesterSkeleton.

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& GuardedTesterSkeleton::remoting__typeId() const
{
	return IGuardedTester::remoting__typeId();
}




#endif // GuardedTesterSkeleton_INCLUDED

