//
// DerivedLocalEventTesterEventDispatcher.cpp
//
// Library: RemotingNG/TCP
// Package: Generated
// Module:  DerivedLocalEventTesterEventDispatcher
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedLocalEventTesterEventDispatcher.h"
#include "Poco/Delegate.h"
#include "Poco/RemotingNG/Deserializer.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/RemotingNG/Serializer.h"
#include "Poco/RemotingNG/TypeDeserializer.h"
#include "Poco/RemotingNG/TypeSerializer.h"
#include "Poco/RemotingNG/URIUtility.h"


DerivedLocalEventTesterEventDispatcher::DerivedLocalEventTesterEventDispatcher(IDerivedLocalEventTester* pInterface, const Poco::RemotingNG::Identifiable::ObjectId& objectId, const std::string& protocol):
	Poco::RemotingNG::EventDispatcher(protocol),
	_objectId(objectId),
	_pInterface(pInterface)
{
	_pInterface->derivedEvent += Poco::delegate(this, &DerivedLocalEventTesterEventDispatcher::event__derivedEvent);
}


DerivedLocalEventTesterEventDispatcher::~DerivedLocalEventTesterEventDispatcher()
{
	try
	{
		_pInterface->derivedEvent -= Poco::delegate(this, &DerivedLocalEventTesterEventDispatcher::event__derivedEvent);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void DerivedLocalEventTesterEventDispatcher::event__derivedEvent(const void* pSender, std::string& data)
{
	if (pSender)
	{
		Poco::Clock now;
		Poco::FastMutex::ScopedLock lock(_mutex);
		auto it = _subscribers.begin();
		while (it != _subscribers.end())
		{
			if (it->second->expireTime != Poco::Clock(0) && it->second->expireTime < now)
			{
				it = _subscribers.erase(it);
			}
			else
			{
				try
				{
					event__derivedEventImpl(it->first, data);
				}
				catch (const Poco::RemotingNG::RemoteException&)
				{
					throw;
				}
				catch (const Poco::Exception&)
				{
				}
				++it;
			}
		}
	}
}


void DerivedLocalEventTesterEventDispatcher::event__derivedEventImpl(const std::string& subscriberURI, std::string& data)
{
	using namespace std::string_literals;
	
	static const std::string REMOTING__NAMES[] = {"derivedEvent"s,"subscriberURI"s,"data"s};
	Poco::RemotingNG::Transport& remoting__trans = transportForSubscriber(subscriberURI);
	Poco::ScopedLock<Poco::RemotingNG::Transport> remoting__lock(remoting__trans);
	Poco::RemotingNG::Serializer& remoting__ser = remoting__trans.beginRequest(_objectId, remoting__typeId(), REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
	remoting__ser.serializeMessageBegin(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
	Poco::RemotingNG::TypeSerializer<std::string>::serialize(REMOTING__NAMES[2], data, remoting__ser);
	remoting__ser.serializeMessageEnd(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
	Poco::RemotingNG::Deserializer& remoting__deser = remoting__trans.sendRequest(_objectId, remoting__typeId(), REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
	static const std::string REMOTING__REPLY_NAME("derivedEventReply");
	remoting__deser.deserializeMessageBegin(REMOTING__REPLY_NAME, Poco::RemotingNG::SerializerBase::MESSAGE_EVENT_REPLY);
	Poco::RemotingNG::TypeDeserializer<std::string>::deserialize(REMOTING__NAMES[2], true, remoting__deser, data);
	remoting__deser.deserializeMessageEnd(REMOTING__REPLY_NAME, Poco::RemotingNG::SerializerBase::MESSAGE_EVENT_REPLY);
	remoting__trans.endRequest();
}


const std::string DerivedLocalEventTesterEventDispatcher::DEFAULT_NS("");
