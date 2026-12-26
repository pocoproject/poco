//
// GuardedBaseProxy.h
//
// Package: Generated
// Module:  GuardedBaseProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#ifndef GuardedBaseProxy_INCLUDED
#define GuardedBaseProxy_INCLUDED


#include "IGuardedBase.h"
#include "Poco/RemotingNG/EventListener.h"
#include "Poco/RemotingNG/EventSubscriber.h"
#include "Poco/RemotingNG/Proxy.h"


class GuardedBaseProxy: public IGuardedBase, public Poco::RemotingNG::Proxy
	/// A service base class whose methods and events need an authenticated client.
{
public:
	using Ptr = Poco::AutoPtr<GuardedBaseProxy>;

	explicit GuardedBaseProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates a GuardedBaseProxy.

	~GuardedBaseProxy() override;
		/// Destroys the GuardedBaseProxy.

	int baseInt(int i) override;
		/// Returns i.

	void fireBaseEvent(const std::string& arg) override;
		/// Fires baseEvent with the given argument.

	std::string remoting__enableEvents(Poco::RemotingNG::Listener::Ptr pListener, bool enable = true) override;

	[[nodiscard]] const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

private:
	static const std::string DEFAULT_NS;
	Poco::RemotingNG::EventListener::Ptr _pEventListener;
	Poco::RemotingNG::EventSubscriber::Ptr _pEventSubscriber;
};


inline const Poco::RemotingNG::Identifiable::TypeId& GuardedBaseProxy::remoting__typeId() const
{
	return IGuardedBase::remoting__typeId();
}




#endif // GuardedBaseProxy_INCLUDED

