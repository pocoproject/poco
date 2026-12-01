//
// DerivedTesterEventSubscriber.cpp
//
// Package: Generated
// Module:  DerivedTesterEventSubscriber
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedTesterEventSubscriber.h"
#include "Poco/Delegate.h"
#include "Poco/RemotingNG/Deserializer.h"
#include "Poco/RemotingNG/MethodHandler.h"
#include "Poco/RemotingNG/Serializer.h"
#include "Poco/RemotingNG/ServerTransport.h"
#include "Poco/RemotingNG/TypeDeserializer.h"
#include "Poco/RemotingNG/TypeSerializer.h"
#include "Poco/SharedPtr.h"


class DerivedTesterEvent__baseEventMethodHandler final: public Poco::RemotingNG::MethodHandler
{
public:
	explicit DerivedTesterEvent__baseEventMethodHandler(DerivedTesterProxy* pProxy)
	{
		_pProxy = pProxy;
	}

	void invoke(Poco::RemotingNG::ServerTransport& remoting__trans, Poco::RemotingNG::Deserializer& remoting__deser, Poco::RemotingNG::RemoteObject::Ptr remoting__pRemoteObject) override
	{
		using namespace std::string_literals;
		
		static const std::string REMOTING__NAMES[] = {"baseEvent"s,"data"s};
		std::string data;
		remoting__deser.deserializeMessageBegin(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
		Poco::RemotingNG::TypeDeserializer<std::string>::deserialize(REMOTING__NAMES[1], true, remoting__deser, data);
		remoting__deser.deserializeMessageEnd(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
		try
		{
			_pProxy->baseEvent(nullptr, data);
		}
		catch (...)
		{
		}
	}

private:
	DerivedTesterProxy* _pProxy;
};


DerivedTesterEventSubscriber::DerivedTesterEventSubscriber(const std::string& uri, DerivedTesterProxy* pProxy):
	Poco::RemotingNG::EventSubscriber(uri, pProxy)

{
	using namespace std::string_literals;
	
	addMethodHandler("baseEvent"s, new DerivedTesterEvent__baseEventMethodHandler(pProxy));
}


void DerivedTesterEventSubscriber::event__baseEvent(std::string& data)
{
}


const std::string DerivedTesterEventSubscriber::DEFAULT_NS("");
