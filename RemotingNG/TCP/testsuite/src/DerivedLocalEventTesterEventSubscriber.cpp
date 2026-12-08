//
// DerivedLocalEventTesterEventSubscriber.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterEventSubscriber
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedLocalEventTesterEventSubscriber.h"
#include "Poco/Delegate.h"
#include "Poco/RemotingNG/Deserializer.h"
#include "Poco/RemotingNG/MethodHandler.h"
#include "Poco/RemotingNG/Serializer.h"
#include "Poco/RemotingNG/ServerTransport.h"
#include "Poco/RemotingNG/TypeDeserializer.h"
#include "Poco/RemotingNG/TypeSerializer.h"
#include "Poco/SharedPtr.h"


class DerivedLocalEventTesterEvent__derivedEventMethodHandler final: public Poco::RemotingNG::MethodHandler
{
public:
	explicit DerivedLocalEventTesterEvent__derivedEventMethodHandler(DerivedLocalEventTesterProxy* pProxy):
		Poco::RemotingNG::MethodHandler(),
		_pProxy(pProxy)
	{
	}

	void invoke(Poco::RemotingNG::ServerTransport& remoting__trans, Poco::RemotingNG::Deserializer& remoting__deser, Poco::RemotingNG::RemoteObject::Ptr) override
	{
		using namespace std::string_literals;
		
		static const std::string REMOTING__NAMES[] = {"derivedEvent"s,"data"s};
		bool remoting__requestSucceeded = false;
		try
		{
			std::string data;
			remoting__deser.deserializeMessageBegin(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
			Poco::RemotingNG::TypeDeserializer<std::string>::deserialize(REMOTING__NAMES[1], true, remoting__deser, data);
			remoting__deser.deserializeMessageEnd(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
			_pProxy->derivedEvent(nullptr, data);
			remoting__requestSucceeded = true;
			Poco::RemotingNG::Serializer& remoting__ser = remoting__trans.sendReply(Poco::RemotingNG::SerializerBase::MESSAGE_REPLY);
			static const std::string REMOTING__REPLY_NAME("derivedEventReply");
			remoting__ser.serializeMessageBegin(REMOTING__REPLY_NAME, Poco::RemotingNG::SerializerBase::MESSAGE_EVENT_REPLY);
			Poco::RemotingNG::TypeSerializer<std::string>::serialize(REMOTING__NAMES[1], data, remoting__ser);
			remoting__ser.serializeMessageEnd(REMOTING__REPLY_NAME, Poco::RemotingNG::SerializerBase::MESSAGE_EVENT_REPLY);
		}
		catch (...)
		{
			if (!remoting__requestSucceeded)
			{
				replyFault(remoting__trans, REMOTING__NAMES[0]);
			}
		}
	}

private:
	DerivedLocalEventTesterProxy* _pProxy;
};


DerivedLocalEventTesterEventSubscriber::DerivedLocalEventTesterEventSubscriber(const std::string& uri, DerivedLocalEventTesterProxy* pProxy):
	Poco::RemotingNG::EventSubscriber(uri, pProxy)

{
	using namespace std::string_literals;
	
	addMethodHandler("derivedEvent"s, new DerivedLocalEventTesterEvent__derivedEventMethodHandler(pProxy));
}


void DerivedLocalEventTesterEventSubscriber::event__derivedEvent(std::string&)
{
}


const std::string DerivedLocalEventTesterEventSubscriber::DEFAULT_NS("");
