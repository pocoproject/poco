//
// IDerivedTester.h
//
// Package: Generated
// Module:  IDerivedTester
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef IDerivedTester_INCLUDED
#define IDerivedTester_INCLUDED


#include "DerivedTester.h"
#include "IGuardedBase.h"


class IDerivedTester: public IGuardedBase
	/// A service without attributes of its own that inherits the methods
	/// and events of GuardedBase and their requirement of an authenticated client.
{
public:
	using Ptr = Poco::AutoPtr<IDerivedTester>;

	IDerivedTester();
		/// Creates a IDerivedTester.

	~IDerivedTester() override = default;
		/// Destroys the IDerivedTester.

	[[nodiscard]] static const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId();
		/// Returns the TypeId of the class.

	virtual int testInt1(int i) = 0;
		/// Returns i.

};




#endif // IDerivedTester_INCLUDED

