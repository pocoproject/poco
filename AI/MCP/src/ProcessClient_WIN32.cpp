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
#include "Poco/UnWindows.h"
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


class ProcessClient::Tree
	/// The server and the processes it starts, in a job of the system. A
	/// process that is started with CREATE_BREAKAWAY_FROM_JOB is not in it.
	/// The end of the job object ends none of them.
{
public:
	POCO_NODISCARD_CTOR Tree();
	~Tree();

	Tree(const Tree&) = delete;
	Tree(Tree&&) = delete;
	Tree& operator = (const Tree&) = delete;
	Tree& operator = (Tree&&) = delete;

	[[nodiscard]] Poco::ProcessHandle launch(const std::string& command, const std::vector<std::string>& args, const Params& params, int options, Poco::Pipe& inPipe, Poco::Pipe& outPipe);
		/// Launches the server in the job, and so every process it starts. If
		/// the system does not allow it, kill() ends the server only.

	[[nodiscard]] bool kill(const Poco::ProcessHandle& server);
		/// Kills the server and the processes of the job. Returns false if
		/// this process is not allowed to kill the server.

private:
	[[nodiscard]] bool contains(const Poco::ProcessHandle& server) const;
	void closeJob() noexcept;

	HANDLE _job;
		/// The job; null if there is none, or the server is not in it.
};


ProcessClient::Tree::Tree():
	_job(::CreateJobObjectW(nullptr, nullptr))
{
	if (_job == nullptr) return;
	// Without the limit, a server could not start a process outside the job.
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
	limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_BREAKAWAY_OK;
	if (::SetInformationJobObject(_job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) == 0) closeJob();
}


ProcessClient::Tree::~Tree()
{
	closeJob();
}


void ProcessClient::Tree::closeJob() noexcept
{
	if (_job != nullptr) ::CloseHandle(_job);
	_job = nullptr;
}


Poco::ProcessHandle ProcessClient::Tree::launch(const std::string& command, const std::vector<std::string>& args, const Params& params, int options, Poco::Pipe& inPipe, Poco::Pipe& outPipe)
{
	const Poco::ProcessHandle server = Poco::Process::launch(command, args, params.initialDirectory, &inPipe, &outPipe, nullptr, params.env, options, _job);
	if (!contains(server)) closeJob();
	return server;
}


bool ProcessClient::Tree::contains(const Poco::ProcessHandle& server) const
{
	if (_job == nullptr) return false;
	const HANDLE process = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(server.id()));
	if (process == nullptr) return false;
	BOOL isInJob = FALSE;
	const bool isKnown = ::IsProcessInJob(process, _job, &isInJob) != 0;
	::CloseHandle(process);
	return isKnown && isInJob != FALSE;
}


bool ProcessClient::Tree::kill(const Poco::ProcessHandle& server)
{
	return (_job != nullptr && ::TerminateJobObject(_job, 0) != 0) || killServer(server);
}


} // namespace Poco::AI::MCP
