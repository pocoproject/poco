//
// LoggingRegistry.cpp
//
// Library: Foundation
// Package: Logging
// Module:  LoggingRegistry
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/LoggingRegistry.h"


namespace Poco {


LoggingRegistry::LoggingRegistry() = default;


LoggingRegistry::~LoggingRegistry() = default;


Channel::Ptr LoggingRegistry::channelForName(const std::string& name) const
{
	FastMutex::ScopedLock lock(_mutex);

	ChannelMap::const_iterator it = _channelMap.find(name);
	if (it != _channelMap.end())
		return it->second;
	else
		throw NotFoundException("logging channel", name);
}


Formatter::Ptr LoggingRegistry::formatterForName(const std::string& name) const
{
	FastMutex::ScopedLock lock(_mutex);

	FormatterMap::const_iterator it = _formatterMap.find(name);
	if (it != _formatterMap.end())
		return it->second;
	else
		throw NotFoundException("logging formatter", name);
}


bool LoggingRegistry::hasChannel(const std::string& name) const
{
	FastMutex::ScopedLock lock(_mutex);
	return _channelMap.find(name) != _channelMap.end();
}


bool LoggingRegistry::hasFormatter(const std::string& name) const
{
	FastMutex::ScopedLock lock(_mutex);
	return _formatterMap.find(name) != _formatterMap.end();
}


void LoggingRegistry::registerChannel(const std::string& name, Channel::Ptr pChannel)
{
	// The channel that is replaced is let go of when the mutex is free again:
	// its destructor may wait for a thread that looks up a channel.
	ChannelPtr pRegistered(pChannel, true);
	FastMutex::ScopedLock lock(_mutex);

	_channelMap[name].swap(pRegistered);
}


void LoggingRegistry::registerFormatter(const std::string& name, Formatter::Ptr pFormatter)
{
	FastMutex::ScopedLock lock(_mutex);

	_formatterMap[name] = FormatterPtr(pFormatter, true);
}


void LoggingRegistry::unregisterChannel(const std::string& name)
{
	// Let go of when the mutex is free again, as in registerChannel().
	ChannelPtr pChannel;
	FastMutex::ScopedLock lock(_mutex);

	ChannelMap::iterator it = _channelMap.find(name);
	if (it != _channelMap.end())
	{
		pChannel.swap(it->second);
		_channelMap.erase(it);
	}
	else
		throw NotFoundException("logging channel", name);
}


void LoggingRegistry::unregisterFormatter(const std::string& name)
{
	FastMutex::ScopedLock lock(_mutex);

	FormatterMap::iterator it = _formatterMap.find(name);
	if (it != _formatterMap.end())
		_formatterMap.erase(it);
	else
		throw NotFoundException("logging formatter", name);
}


void LoggingRegistry::clear()
{
	// Let go of when the mutex is free again, as in registerChannel().
	ChannelMap channels;
	FormatterMap formatters;
	FastMutex::ScopedLock lock(_mutex);

	channels.swap(_channelMap);
	formatters.swap(_formatterMap);
}


LoggingRegistry& LoggingRegistry::defaultRegistry()
{
	static LoggingRegistry lr;
	return lr;
}


} // namespace Poco
