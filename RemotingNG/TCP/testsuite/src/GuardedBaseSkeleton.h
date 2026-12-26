//
// GuardedBaseSkeleton.h
//
// Package: Generated
// Module:  GuardedBaseSkeleton
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedBaseSkeleton_INCLUDED
#define GuardedBaseSkeleton_INCLUDED


#include "GuardedBaseRemoteObject.h"
#include "Poco/RemotingNG/Skeleton.h"


class GuardedBaseSkeleton: public Poco::RemotingNG::Skeleton
	/// A service base class whose methods and events need an authenticated client.
{
public:
	GuardedBaseSkeleton();
		/// Creates a GuardedBaseSkeleton.

	~GuardedBaseSkeleton() override = default;
		/// Destroys a GuardedBaseSkeleton.

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& GuardedBaseSkeleton::remoting__typeId() const
{
	return IGuardedBase::remoting__typeId();
}




#endif // GuardedBaseSkeleton_INCLUDED

