//
// LocalEventTesterProxy.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  LocalEventTesterProxy
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "LocalEventTesterProxy.h"
#include "Poco/RemotingNG/Deserializer.h"
#include "Poco/RemotingNG/Serializer.h"
#include "Poco/RemotingNG/TypeDeserializer.h"
#include "Poco/RemotingNG/TypeSerializer.h"
#include "Poco/RemotingNG/URIUtility.h"


LocalEventTesterProxy::LocalEventTesterProxy(const Poco::RemotingNG::Identifiable::ObjectId& oid):
	ILocalEventTester(),
	Poco::RemotingNG::Proxy(oid)

{
}


LocalEventTesterProxy::~LocalEventTesterProxy()
{
}


int LocalEventTesterProxy::echo(int i)
{
	using namespace std::string_literals;
	
	static const std::string REMOTING__NAMES[] = {"echo"s,"i"s};
	Poco::RemotingNG::Transport& remoting__trans = remoting__transport();
	Poco::RemotingNG::Serializer& remoting__ser = remoting__trans.beginRequest(remoting__objectId(), remoting__typeId(), REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST);
	remoting__ser.serializeMessageBegin(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST);
	Poco::RemotingNG::TypeSerializer<int>::serialize(REMOTING__NAMES[1], i, remoting__ser);
	remoting__ser.serializeMessageEnd(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST);
	Poco::RemotingNG::Deserializer& remoting__deser = remoting__trans.sendRequest(remoting__objectId(), remoting__typeId(), REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_REQUEST);
	static const std::string REMOTING__REPLY_NAME("echoReply");
	remoting__deser.deserializeMessageBegin(REMOTING__REPLY_NAME, Poco::RemotingNG::SerializerBase::MESSAGE_REPLY);
	int remoting__return{};
	Poco::RemotingNG::TypeDeserializer<int>::deserialize(Poco::RemotingNG::SerializerBase::RETURN_PARAM, true, remoting__deser, remoting__return);
	remoting__deser.deserializeMessageEnd(REMOTING__REPLY_NAME, Poco::RemotingNG::SerializerBase::MESSAGE_REPLY);
	remoting__trans.endRequest();
	return remoting__return;
}


const std::string LocalEventTesterProxy::DEFAULT_NS;
