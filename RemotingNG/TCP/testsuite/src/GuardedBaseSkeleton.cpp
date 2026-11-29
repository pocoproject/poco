//
// GuardedBaseSkeleton.cpp
//
// Package: Generated
// Module:  GuardedBaseSkeleton
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "GuardedBaseSkeleton.h"
#include "Poco/RemotingNG/Deserializer.h"
#include "Poco/RemotingNG/MethodHandler.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/RemotingNG/Serializer.h"
#include "Poco/RemotingNG/ServerTransport.h"
#include "Poco/RemotingNG/TypeDeserializer.h"
#include "Poco/RemotingNG/TypeSerializer.h"
#include "Poco/SharedPtr.h"


class GuardedBaseBaseIntMethodHandler final: public Poco::RemotingNG::MethodHandler
{
public:
	void invoke(Poco::RemotingNG::ServerTransport& remoting__trans, Poco::RemotingNG::Deserializer& remoting__deser, Poco::RemotingNG::RemoteObject::Ptr remoting__pRemoteObject) override
	{
		using namespace std::string_literals;
		
		static const std::string REMOTING__NAMES[] = {"baseInt"s,"i"s};
		bool remoting__requestSucceeded = false;
		try
		{
			int i;
			remoting__deser.deserializeMessageBegin(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST);
			Poco::RemotingNG::TypeDeserializer<int>::deserialize(REMOTING__NAMES[1], true, remoting__deser, i);
			remoting__deser.deserializeMessageEnd(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST);
			if (!remoting__trans.authenticate(REMOTING__NAMES[0]))
				throw Poco::RemotingNG::AuthenticationFailedException();
			GuardedBaseRemoteObject* remoting__pCastedRO = static_cast<GuardedBaseRemoteObject*>(remoting__pRemoteObject.get());
			int remoting__return = remoting__pCastedRO->baseInt(i);
			remoting__requestSucceeded = true;
			Poco::RemotingNG::Serializer& remoting__ser = remoting__trans.sendReply(Poco::RemotingNG::SerializerBase::MESSAGE_REPLY);
			static const std::string REMOTING__REPLY_NAME("baseIntReply");
			remoting__ser.serializeMessageBegin(REMOTING__REPLY_NAME, Poco::RemotingNG::SerializerBase::MESSAGE_REPLY);
			Poco::RemotingNG::TypeSerializer<int>::serialize(Poco::RemotingNG::SerializerBase::RETURN_PARAM, remoting__return, remoting__ser);
			remoting__ser.serializeMessageEnd(REMOTING__REPLY_NAME, Poco::RemotingNG::SerializerBase::MESSAGE_REPLY);
		}
		catch (...)
		{
			if (!remoting__requestSucceeded)
			{
				reportAndReplyFault(remoting__trans, "GuardedBase::baseInt"s, REMOTING__NAMES[0]);
			}
		}
	}

};


class GuardedBaseFireBaseEventMethodHandler final: public Poco::RemotingNG::MethodHandler
{
public:
	void invoke(Poco::RemotingNG::ServerTransport& remoting__trans, Poco::RemotingNG::Deserializer& remoting__deser, Poco::RemotingNG::RemoteObject::Ptr remoting__pRemoteObject) override
	{
		using namespace std::string_literals;
		
		static const std::string REMOTING__NAMES[] = {"fireBaseEvent"s,"arg"s};
		std::string arg;
		remoting__deser.deserializeMessageBegin(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST);
		Poco::RemotingNG::TypeDeserializer<std::string>::deserialize(REMOTING__NAMES[1], true, remoting__deser, arg);
		remoting__deser.deserializeMessageEnd(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST);
		if (!remoting__trans.authenticate(REMOTING__NAMES[0]))
			throw Poco::RemotingNG::AuthenticationFailedException();
		GuardedBaseRemoteObject* remoting__pCastedRO = static_cast<GuardedBaseRemoteObject*>(remoting__pRemoteObject.get());
		try
		{
			remoting__pCastedRO->fireBaseEvent(arg);
		}
		catch (...)
		{
		}
	}

};


GuardedBaseSkeleton::GuardedBaseSkeleton():
	Poco::RemotingNG::Skeleton()

{
	using namespace std::string_literals;
	
	addMethodHandler("baseInt"s, new GuardedBaseBaseIntMethodHandler);
	addMethodHandler("fireBaseEvent"s, new GuardedBaseFireBaseEventMethodHandler);
}


const std::string GuardedBaseSkeleton::DEFAULT_NS;
