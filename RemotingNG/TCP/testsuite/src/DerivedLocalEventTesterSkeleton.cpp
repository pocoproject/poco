//
// DerivedLocalEventTesterSkeleton.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterSkeleton
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedLocalEventTesterSkeleton.h"
#include "Poco/RemotingNG/Deserializer.h"
#include "Poco/RemotingNG/MethodHandler.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/RemotingNG/Serializer.h"
#include "Poco/RemotingNG/ServerTransport.h"
#include "Poco/RemotingNG/TypeDeserializer.h"
#include "Poco/RemotingNG/TypeSerializer.h"
#include "Poco/SharedPtr.h"


class DerivedLocalEventTesterEchoMethodHandler final: public Poco::RemotingNG::MethodHandler
{
public:
	void invoke(Poco::RemotingNG::ServerTransport& remoting__trans, Poco::RemotingNG::Deserializer& remoting__deser, Poco::RemotingNG::RemoteObject::Ptr remoting__pRemoteObject) override
	{
		using namespace std::string_literals;
		
		static const std::string REMOTING__NAMES[] = {"echo"s,"i"s};
		bool remoting__requestSucceeded = false;
		try
		{
			int i;
			remoting__deser.deserializeMessageBegin(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST);
			Poco::RemotingNG::TypeDeserializer<int>::deserialize(REMOTING__NAMES[1], true, remoting__deser, i);
			remoting__deser.deserializeMessageEnd(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST);
			DerivedLocalEventTesterRemoteObject* remoting__pCastedRO = static_cast<DerivedLocalEventTesterRemoteObject*>(remoting__pRemoteObject.get());
			int remoting__return = remoting__pCastedRO->echo(i);
			remoting__requestSucceeded = true;
			Poco::RemotingNG::Serializer& remoting__ser = remoting__trans.sendReply(Poco::RemotingNG::SerializerBase::MESSAGE_REPLY);
			static const std::string REMOTING__REPLY_NAME("echoReply");
			remoting__ser.serializeMessageBegin(REMOTING__REPLY_NAME, Poco::RemotingNG::SerializerBase::MESSAGE_REPLY);
			Poco::RemotingNG::TypeSerializer<int>::serialize(Poco::RemotingNG::SerializerBase::RETURN_PARAM, remoting__return, remoting__ser);
			remoting__ser.serializeMessageEnd(REMOTING__REPLY_NAME, Poco::RemotingNG::SerializerBase::MESSAGE_REPLY);
		}
		catch (...)
		{
			if (!remoting__requestSucceeded)
			{
				reportAndReplyFault(remoting__trans, "DerivedLocalEventTester::echo"s, REMOTING__NAMES[0]);
			}
		}
	}

};


DerivedLocalEventTesterSkeleton::DerivedLocalEventTesterSkeleton():
	Poco::RemotingNG::Skeleton()

{
	using namespace std::string_literals;
	
	addMethodHandler("echo"s, new DerivedLocalEventTesterEchoMethodHandler);
}


const std::string DerivedLocalEventTesterSkeleton::DEFAULT_NS;
