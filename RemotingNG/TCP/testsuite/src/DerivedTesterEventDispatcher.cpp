//
// DerivedTesterEventDispatcher.cpp
//
// Package: Generated
// Module:  DerivedTesterEventDispatcher
//
// This file has been generated.
// Warning: All changes to this will be lost when the file is re-generated.
//


#include "DerivedTesterEventDispatcher.h"
#include "Poco/Delegate.h"
#include "Poco/RemotingNG/Deserializer.h"
#include "Poco/RemotingNG/RemotingException.h"
#include "Poco/RemotingNG/Serializer.h"
#include "Poco/RemotingNG/TypeDeserializer.h"
#include "Poco/RemotingNG/TypeSerializer.h"
#include "Poco/RemotingNG/URIUtility.h"


DerivedTesterEventDispatcher::DerivedTesterEventDispatcher(IDerivedTester* pInterface, const Poco::RemotingNG::Identifiable::ObjectId& objectId, const std::string& protocol):
	Poco::RemotingNG::EventDispatcher(protocol),
	_objectId(objectId),
	_pInterface(pInterface)
{
	setAuthenticationRequired(true);
	_pInterface->baseEvent += Poco::delegate(this, &DerivedTesterEventDispatcher::event__baseEvent);
}


DerivedTesterEventDispatcher::~DerivedTesterEventDispatcher()
{
	try
	{
		_pInterface->baseEvent -= Poco::delegate(this, &DerivedTesterEventDispatcher::event__baseEvent);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void DerivedTesterEventDispatcher::event__baseEvent(const void* pSender, std::string& data)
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
					event__baseEventImpl(it->first, data);
				}
				catch (const Poco::Exception&)
				{
				}
				++it;
			}
		}
	}
}


void DerivedTesterEventDispatcher::event__baseEventImpl(const std::string& subscriberURI, std::string& data)
{
	using namespace std::string_literals;
	
	static const std::string REMOTING__NAMES[] = {"baseEvent"s,"subscriberURI"s,"data"s};
	Poco::RemotingNG::Transport& remoting__trans = transportForSubscriber(subscriberURI);
	Poco::ScopedLock<Poco::RemotingNG::Transport> remoting__lock(remoting__trans);
	Poco::RemotingNG::Serializer& remoting__ser = remoting__trans.beginMessage(_objectId, remoting__typeId(), REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
	remoting__ser.serializeMessageBegin(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
	Poco::RemotingNG::TypeSerializer<std::string>::serialize(REMOTING__NAMES[2], data, remoting__ser);
	remoting__ser.serializeMessageEnd(REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
	remoting__trans.sendMessage(_objectId, remoting__typeId(), REMOTING__NAMES[0], Poco::RemotingNG::SerializerBase::MESSAGE_EVENT);
}


const std::string DerivedTesterEventDispatcher::DEFAULT_NS("");
