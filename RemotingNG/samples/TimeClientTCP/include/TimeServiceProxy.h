//
// TimeServiceProxy.h
//
// Package: Generated
// Module:  TimeServiceProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//
// Copyright (c) 2006-2020, Applied Informatics Software Engineering GmbH.
//


#ifndef TimeServiceProxy_INCLUDED
#define TimeServiceProxy_INCLUDED


#include "ITimeService.h"
#include "Poco/RemotingNG/EventListener.h"
#include "Poco/RemotingNG/EventSubscriber.h"
#include "Poco/RemotingNG/Proxy.h"


namespace Services {


class TimeServiceProxy: public Services::ITimeService, public Poco::RemotingNG::Proxy
{
public:
	using Ptr = Poco::AutoPtr<TimeServiceProxy>;

	explicit TimeServiceProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid);
		/// Creates a TimeServiceProxy.

	~TimeServiceProxy() override;
		/// Destroys the TimeServiceProxy.

	Poco::DateTime currentTime() const override;
		/// Returns the current date and time.

	std::string remoting__enableEvents(Poco::RemotingNG::Listener::Ptr pListener, bool enable = bool(true)) override;

	const Poco::RemotingNG::Identifiable::TypeId& remoting__typeId() const override;

	void wakeMeUp(const Poco::DateTime& time, const std::string& message) override;
		/// Schedules a wakeup call.
		///
		/// Fires the wakeUp event at the given time, passing
		/// the given message as argument.

private:
	static const std::string DEFAULT_NS;
	mutable Poco::DateTime _currentTimeRet;
	Poco::RemotingNG::EventListener::Ptr _pEventListener;
	Poco::RemotingNG::EventSubscriber::Ptr _pEventSubscriber;
};


inline const Poco::RemotingNG::Identifiable::TypeId& TimeServiceProxy::remoting__typeId() const
{
	return ITimeService::remoting__typeId();
}


} // namespace Services


#endif // TimeServiceProxy_INCLUDED

