//
// LocalEventTesterProxy.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  LocalEventTesterProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_LocalEventTesterProxy_INCLUDED
#define RemotingNG_TCP_LocalEventTesterProxy_INCLUDED


#include "ILocalEventTester.h"
#include "Poco/RemotingNG/Proxy.h"


class LocalEventTesterProxy: public ILocalEventTester, public Poco::RemotingNG::Proxy
	/// A service whose only event is not remote.
{
public:
	using Ptr = Poco::AutoPtr<LocalEventTesterProxy>;

	explicit LocalEventTesterProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates a LocalEventTesterProxy.

	~LocalEventTesterProxy() override = default;
		/// Destroys the LocalEventTesterProxy.

	int echo(int i) override;
		/// Returns i.

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

private:
	static const std::string DEFAULT_NS;
};


inline const Poco::RemotingNG::Identifiable::TypeId& LocalEventTesterProxy::remoting__typeId() const
{
	return ILocalEventTester::remoting__typeId();
}




#endif // RemotingNG_TCP_LocalEventTesterProxy_INCLUDED

