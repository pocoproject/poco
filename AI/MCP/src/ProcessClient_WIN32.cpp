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
#include "Poco/Process.h"
#include "Poco/ProcessOptions.h"
#include "Poco/Exception.h"
#include <ioapiset.h>


namespace Poco::AI::MCP {


namespace
{
	[[nodiscard]] Poco::Pipe privatePipe()
		/// Returns a pipe. Other programs do not inherit the handles of a
		/// Poco::Pipe.
	{
		return Poco::Pipe();
	}


	[[nodiscard]] bool isRunning(const Poco::ProcessHandle& server)
		/// Returns true while the server runs. Asks for the handle, which has
		/// the rights to do so also when the server restricts the access to
		/// its process.
	{
		return Poco::Process::isRunning(server);
	}


	void requestTermination(const Poco::ProcessHandle& server)
		/// Asks the server to end.
	{
		try
		{
			Poco::Process::requestTermination(server.id(), Poco::PROCESS_NEW_GROUP);
		}
		catch (const Poco::Exception&)
		{
			// It is killed after the grace period.
		}
	}


	[[nodiscard]] bool killServer(const Poco::ProcessHandle& server)
		/// Kills the server. Returns false if this process is not allowed to
		/// kill it.
	{
		try
		{
			// By its ID: killing through the handle closes it, and the handle is
			// still needed for the wait. While the handle is open, the ID cannot
			// name another process.
			Poco::Process::kill(server.id());
		}
		catch (const Poco::NoPermissionException&)
		{
			return false;
		}
		catch (const Poco::Exception&)
		{
			// The server has ended already.
		}
		return true;
	}


	void keepSignalFrom(const Poco::Pipe&)
		/// Does nothing: a write to a closed pipe raises no signal.
	{
	}


	void blockPipeSignal()
		/// Does nothing: a write to a closed pipe raises no signal.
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
