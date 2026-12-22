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


#include "Poco/PipeStream.h"
#include <ioapiset.h>


namespace Poco::AI::MCP {


namespace
{
	void closeOnExec([[maybe_unused]] const Poco::Pipe& pipe)
		/// Does nothing: other programs do not inherit the handles of a
		/// Poco::Pipe.
	{
	}


	class ServerOutput: public Poco::PipeStreamBuf
		/// Reads the standard output of the server up to the end of the
		/// server, also when a process that the server started keeps the pipe
		/// open for longer.
	{
	public:
		ServerOutput() = delete;

		explicit ServerOutput(const Poco::Pipe& pipe);
			/// Creates the ServerOutput, which reads from the pipe.

		void serverEnded();
			/// Tells the reader that the server has ended. Only a reader that
			/// waits at the time of the call comes to the end: to be called
			/// again until it has.

	private:
		Poco::Pipe _output;
	};


	ServerOutput::ServerOutput(const Poco::Pipe& pipe):
		Poco::PipeStreamBuf(pipe, std::ios::in),
		_output(pipe)
	{
	}


	void ServerOutput::serverEnded()
	{
		// A read waits only while the pipe is empty, so that nothing the
		// server left in it is lost.
		::CancelIoEx(_output.readHandle(), nullptr);
	}
}


} // namespace Poco::AI::MCP
