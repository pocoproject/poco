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


#include "Poco/AI/MCP/Logging.h"
#include "Poco/Message.h"
#include <string>


namespace Poco::AI {


inline void logChat(const std::string& loggerName, Poco::Message::Priority priority, const std::string& text)
	/// Logs text as it is with the logger of that name. Never throws: a log
	/// that cannot be written stops neither a turn nor a reply.
{
	Poco::AI::MCP::Impl::log(loggerName, priority, "%s", text);
}


} // namespace Poco::AI


#endif // AI_ChatLog_INCLUDED
