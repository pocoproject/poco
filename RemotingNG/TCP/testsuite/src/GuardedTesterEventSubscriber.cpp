//
// GuardedTesterEventSubscriber.cpp
//
// Package: Generated
// Module:  GuardedTesterEventSubscriber
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "GuardedTesterEventSubscriber.h"
#include "Poco/Delegate.h"
#include "Poco/RemotingNG/Deserializer.h"
#include "Poco/RemotingNG/MethodHandler.h"
#include "Poco/RemotingNG/Serializer.h"
#include "Poco/RemotingNG/ServerTransport.h"
#include "Poco/RemotingNG/TypeDeserializer.h"
#include "Poco/RemotingNG/TypeSerializer.h"
#include "Poco/SharedPtr.h"


class GuardedTesterEvent__testOneWayEventMethodHandler final: public Poco::RemotingNG::MethodHandler
{
public:
	explicit GuardedTesterEvent__testOneWayEventMethodHandler(GuardedTesterProxy* pProxy)
	{
		_pProxy = pProxy;
	}

	void invoke(Poco::RemotingNG::ServerTransport& remoting__trans, Poco::RemotingNG::Deserializer& remoting__deser, Poco::RemotingNG::RemoteObject::Ptr remoting__pRemoteObject) override
	{
		using namespace std::string_literals;
		
		static const std::string REMOTING__NAMES[] = {"testOneWayEvent"s,"data"s};
		std::string data;
		remoting__deser.deserializeMessageBegin(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
		Poco::RemotingNG::TypeDeserializer<std::string>::deserialize(REMOTING__NAMES[1], true, remoting__deser, data);
		remoting__deser.deserializeMessageEnd(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
		try
		{
			_pProxy->testOneWayEvent(nullptr, data);
		}
		catch (...)
		{
		}
	}

private:
	GuardedTesterProxy* _pProxy;
};


GuardedTesterEventSubscriber::GuardedTesterEventSubscriber(const std::string& uri, GuardedTesterProxy* pProxy):
	Poco::RemotingNG::EventSubscriber(uri, pProxy)

{
	using namespace std::string_literals;
	
	addMethodHandler("testOneWayEvent"s, new GuardedTesterEvent__testOneWayEventMethodHandler(pProxy));
}


void GuardedTesterEventSubscriber::event__testOneWayEvent(std::string& data)
{
}


const std::string GuardedTesterEventSubscriber::DEFAULT_NS("");
