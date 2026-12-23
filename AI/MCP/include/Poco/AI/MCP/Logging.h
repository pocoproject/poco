//
// Logging.h
//
// Library: AI/MCP
// Package: Core
// Module:  Logging
//
// The logging of the AI libraries, which stops no request.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_Logging_INCLUDED
#define AIMCP_Logging_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/Format.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include <string>


namespace Poco::AI::MCP {


namespace Impl {
	// Internal to the AI libraries, which share these helpers: they are no
	// part of the public interface and may change.


template <typename... Args>
void log(const std::string& loggerName, Poco::Message::Priority priority, const std::string& format, const Args&... args)
	/// Logs a message, formatted with Poco::format(), with the logger of that
	/// name. Never throws: a log that cannot be written stops no request, no
	/// reply and no turn.
{
	try
	{
		Poco::Logger& logger = Poco::Logger::get(loggerName);
		if (logger.is(priority)) logger.log(Poco::Message(logger.name(), Poco::format(format, args...), priority));
	}
	catch (...)
	{
		// There is no other place to report it.
	}
}


} // namespace Impl


} // namespace Poco::AI::MCP


#endif // AIMCP_Logging_INCLUDED
