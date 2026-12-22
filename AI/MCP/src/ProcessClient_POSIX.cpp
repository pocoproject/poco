//
// ProcessClient_POSIX.cpp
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
#include "Poco/Exception.h"
#include <fcntl.h>


namespace Poco::AI::MCP {


namespace
{
	void closeOnExec(const Poco::Pipe& pipe)
		/// Keeps other programs that this process starts from inheriting the
		/// pipe: while such a program has the writing end, the server gets no
		/// end of its input. The server itself is given duplicates, which do
		/// not close.
	{
		if (::fcntl(pipe.readHandle(), F_SETFD, FD_CLOEXEC) == -1 || ::fcntl(pipe.writeHandle(), F_SETFD, FD_CLOEXEC) == -1)
		{
			throw Poco::SystemException("Cannot make the pipes to an MCP server process");
		}
	}
}


} // namespace Poco::AI::MCP
