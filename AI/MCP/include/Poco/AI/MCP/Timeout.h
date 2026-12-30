//
// Timeout.h
//
// Library: AI/MCP
// Package: Core
// Module:  Timeout
//
// The time limits of the AI libraries, which are std::chrono durations, for
// the clocks and the sockets of the other POCO libraries.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_Timeout_INCLUDED
#define AIMCP_Timeout_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/Clock.h"
#include "Poco/Timespan.h"
#include <algorithm>
#include <chrono>
#include <limits>


POCO_CHECK_MINMAX_MACROS


namespace Poco::AI::MCP {


namespace Impl {
	// Internal to the AI libraries, which share these helpers: they are no
	// part of the public interface and may change.


[[nodiscard]] inline Poco::Timespan timespanOf(std::chrono::milliseconds timeout)
	/// The timeout for a socket, or to be added to a Poco::Clock. One beyond
	/// some 24 days, such as std::chrono::milliseconds::max() for no limit,
	/// is cut to these: no socket can wait longer on a platform that takes
	/// the milliseconds as an int, and a Poco::Timespan or a sum with it
	/// would overflow.
{
	constexpr std::chrono::milliseconds MAX_TIMEOUT{std::numeric_limits<int>::max()};
	return Poco::Timespan(std::clamp(timeout, -MAX_TIMEOUT, MAX_TIMEOUT));
}


[[nodiscard]] inline std::chrono::milliseconds elapsedSince(const Poco::Clock& start)
	/// The time since start in whole milliseconds. Unlike the microseconds of
	/// a Poco::Clock, they can be compared with a duration of any length.
{
	return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::microseconds(start.elapsed()));
}


} // namespace Impl


} // namespace Poco::AI::MCP


#endif // AIMCP_Timeout_INCLUDED
