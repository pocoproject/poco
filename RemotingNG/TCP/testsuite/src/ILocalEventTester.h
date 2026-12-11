//
// ILocalEventTester.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  ILocalEventTester
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_ILocalEventTester_INCLUDED
#define RemotingNG_TCP_ILocalEventTester_INCLUDED


#include "LocalEventTester.h"
#include "Poco/AutoPtr.h"
#include "Poco/RefCountedObject.h"
#include "Poco/RemotingNG/Identifiable.h"


class ILocalEventTester: public virtual Poco::RefCountedObject
	/// A service whose only event is not remote.
{
public:
	using Ptr = Poco::AutoPtr<ILocalEventTester>;

	ILocalEventTester();
		/// Creates a ILocalEventTester.

	~ILocalEventTester() override = default;
		/// Destroys the ILocalEventTester.

	virtual int echo(int i) = 0;
		/// Returns i.

	[[nodiscard]] static const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId();
		/// Returns the TypeId of the class.

};




#endif // RemotingNG_TCP_ILocalEventTester_INCLUDED

