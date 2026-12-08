//
// DerivedTesterSkeleton.h
//
// Package: Generated
// Module:  DerivedTesterSkeleton
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef DerivedTesterSkeleton_INCLUDED
#define DerivedTesterSkeleton_INCLUDED


#include "DerivedTesterRemoteObject.h"
#include "Poco/RemotingNG/Skeleton.h"


class DerivedTesterSkeleton: public Poco::RemotingNG::Skeleton
	/// A service without attributes of its own that inherits the methods
	/// and events of GuardedBase and their requirement of an authenticated client.
{
public:
	DerivedTesterSkeleton();
		/// Creates a DerivedTesterSkeleton.

	~DerivedTesterSkeleton() override = default;
		/// Destroys a DerivedTesterSkeleton.

	[[nodiscard]] virtual const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const;

	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& DerivedTesterSkeleton::remoting__typeId() const
{
	return IDerivedTester::remoting__typeId();
}




#endif // DerivedTesterSkeleton_INCLUDED

