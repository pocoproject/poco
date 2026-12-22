//
// ChatLog.h
//
// Library: AI
// Package: Chat
// Module:  ChatLog
//
// The log entries of the chat service, its endpoint and the MCP host. Not
// installed.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AI_ChatLog_INCLUDED
#define AI_ChatLog_INCLUDED


#include "Poco/Logger.h"
#include "Poco/Message.h"
#include <string>


namespace Poco::AI {


inline void logChat(const std::string& loggerName, Poco::Message::Priority priority, const std::string& text)
	/// Logs text with the logger of that name. What its channel throws is
	/// dropped: a log that cannot be written stops neither a turn nor a reply.
{
	try
	{
		Poco::Logger::get(loggerName).log(Poco::Message(loggerName, text, priority));
	}
	catch (...)
	{
	}
}


} // namespace Poco::AI


#endif // AI_ChatLog_INCLUDED
