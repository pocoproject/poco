//
// GuardedTesterProxy.h
//
// Package: Generated
// Module:  GuardedTesterProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedTesterProxy_INCLUDED
#define GuardedTesterProxy_INCLUDED


#include "IGuardedTester.h"
#include "Poco/RemotingNG/EventListener.h"
#include "Poco/RemotingNG/EventSubscriber.h"
#include "Poco/RemotingNG/Proxy.h"


class GuardedTesterProxy: public IGuardedTester, public Poco::RemotingNG::Proxy
	/// A service whose methods and events need the permission "perm1".
{
public:
	using Ptr = Poco::AutoPtr<GuardedTesterProxy>;

	explicit GuardedTesterProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates a GuardedTesterProxy.

	~GuardedTesterProxy() override;
		/// Destroys the GuardedTesterProxy.

	void fireTestOneWayEvent(const std::string& arg) override;
		/// Fires testOneWayEvent with the given argument.

	std::string remoting__enableEvents(Poco::RemotingNG::Listener::Ptr pListener, bool enable = true) override;

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

	int testInt1(int i) override;
		/// Returns i.

private:
	static const std::string DEFAULT_NS;
	Poco::RemotingNG::EventListener::Ptr _pEventListener;
	Poco::RemotingNG::EventSubscriber::Ptr _pEventSubscriber;
};


inline const Poco::RemotingNG::Identifiable::TypeId& GuardedTesterProxy::remoting__typeId() const
{
	return IGuardedTester::remoting__typeId();
}




#endif // GuardedTesterProxy_INCLUDED

