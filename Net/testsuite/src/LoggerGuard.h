//
// LoggerGuard.h
//
// Definition of the LoggerGuard class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef LoggerGuard_INCLUDED
#define LoggerGuard_INCLUDED


#include "Poco/Logger.h"
#include "Poco/Channel.h"
#include "Poco/Message.h"
#include "Poco/Bugcheck.h"
#include <utility>


class LoggerGuard
	/// Sends all messages of a logger to a channel until the test leaves its scope.
{
public:
	POCO_NODISCARD_CTOR LoggerGuard(Poco::Logger& logger, Poco::Channel::Ptr pChannel);
	~LoggerGuard();

	LoggerGuard() = delete;
	LoggerGuard(const LoggerGuard&) = delete;
	LoggerGuard(LoggerGuard&&) = delete;
	LoggerGuard& operator = (const LoggerGuard&) = delete;
	LoggerGuard& operator = (LoggerGuard&&) = delete;

private:
	Poco::Logger& _logger;
	Poco::Channel::Ptr _pChannel;
	int _level;
};


//
// inlines
//
inline LoggerGuard::LoggerGuard(Poco::Logger& logger, Poco::Channel::Ptr pChannel):
	_logger(logger),
	_pChannel(logger.getChannel()),
	_level(logger.getLevel())
{
	_logger.setChannel(std::move(pChannel));
	_logger.setLevel(Poco::Message::PRIO_TRACE);
}


inline LoggerGuard::~LoggerGuard()
{
	try
	{
		_logger.setChannel(_pChannel);
		_logger.setLevel(_level);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


#endif // LoggerGuard_INCLUDED
