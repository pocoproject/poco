//
// DerivedLocalEventTesterProxy.h
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef RemotingNG_TCP_DerivedLocalEventTesterProxy_INCLUDED
#define RemotingNG_TCP_DerivedLocalEventTesterProxy_INCLUDED


#include "IDerivedLocalEventTester.h"
#include "Poco/RemotingNG/EventListener.h"
#include "Poco/RemotingNG/EventSubscriber.h"
#include "Poco/RemotingNG/Proxy.h"


class DerivedLocalEventTesterProxy: public IDerivedLocalEventTester, public Poco::RemotingNG::Proxy
	/// A service with a remote event of its own, derived from a class
	/// that is not remote and has an event.
{
public:
	using Ptr = Poco::AutoPtr<DerivedLocalEventTesterProxy>;

	explicit DerivedLocalEventTesterProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates a DerivedLocalEventTesterProxy.

	~DerivedLocalEventTesterProxy() override;
		/// Destroys the DerivedLocalEventTesterProxy.

	int echo(int i) override;
		/// Returns i.

	std::string remoting__enableEvents(Poco::RemotingNG::Listener::Ptr pListener, bool enable = true) override;

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

private:
	static const std::string DEFAULT_NS;
	Poco::RemotingNG::EventListener::Ptr _pEventListener;
	Poco::RemotingNG::EventSubscriber::Ptr _pEventSubscriber;
};


inline const Poco::RemotingNG::Identifiable::TypeId& DerivedLocalEventTesterProxy::remoting__typeId() const
{
	return IDerivedLocalEventTester::remoting__typeId();
}




#endif // RemotingNG_TCP_DerivedLocalEventTesterProxy_INCLUDED

