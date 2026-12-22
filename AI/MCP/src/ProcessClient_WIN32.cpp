//
// ProcessClient_WIN32.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  ProcessClient
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Pipe.h"


namespace Poco::AI::MCP {


namespace
{
	void closeOnExec([[maybe_unused]] const Poco::Pipe& pipe)
		/// Does nothing: other programs do not inherit the handles of a
		/// Poco::Pipe.
	{
	}
}


} // namespace Poco::AI::MCP
