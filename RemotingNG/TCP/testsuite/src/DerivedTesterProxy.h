//
// DerivedTesterProxy.h
//
// Package: Generated
// Module:  DerivedTesterProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef DerivedTesterProxy_INCLUDED
#define DerivedTesterProxy_INCLUDED


#include "IDerivedTester.h"
#include "Poco/RemotingNG/EventListener.h"
#include "Poco/RemotingNG/EventSubscriber.h"
#include "Poco/RemotingNG/Proxy.h"


class DerivedTesterProxy: public IDerivedTester, public Poco::RemotingNG::Proxy
	/// A service without attributes of its own that inherits the methods
	/// and events of GuardedBase and their requirement of an authenticated client.
{
public:
	using Ptr = Poco::AutoPtr<DerivedTesterProxy>;

	explicit DerivedTesterProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates a DerivedTesterProxy.

	~DerivedTesterProxy() override;
		/// Destroys the DerivedTesterProxy.

	int baseInt(int i) override;
		/// Returns i.

	void fireBaseEvent(const std::string& arg) override;
		/// Fires baseEvent with the given argument.

	std::string remoting__enableEvents(Poco::RemotingNG::Listener::Ptr pListener, bool enable = true) override;

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

	int testInt1(int i) override;
		/// Returns i.

private:
	static const std::string DEFAULT_NS;
	Poco::RemotingNG::EventListener::Ptr _pEventListener;
	Poco::RemotingNG::EventSubscriber::Ptr _pEventSubscriber;
};


inline const Poco::RemotingNG::Identifiable::TypeId& DerivedTesterProxy::remoting__typeId() const
{
	return IDerivedTester::remoting__typeId();
}




#endif // DerivedTesterProxy_INCLUDED

