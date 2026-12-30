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


#include "Poco/PipeStream.h"
#include "Poco/Process.h"
#include "Poco/Exception.h"
#include <atomic>
#include <cerrno>
#include <iterator>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>


namespace Poco::AI::MCP {


namespace
{
	[[nodiscard]] Poco::Pipe privatePipe()
		/// Returns a pipe that other programs which this process starts do not
		/// inherit: while such a program has the writing end, the server gets
		/// no end of its input. A program that another thread starts before
		/// the flags are set has the pipe. The server itself is given
		/// duplicates, which do not close.
	{
		Poco::Pipe pipe;
		if (::fcntl(pipe.readHandle(), F_SETFD, FD_CLOEXEC) == -1 || ::fcntl(pipe.writeHandle(), F_SETFD, FD_CLOEXEC) == -1)
		{
			throw Poco::SystemException("Cannot make the pipes to an MCP server process");
		}
		return pipe;
	}


	[[nodiscard]] bool isRunning(const Poco::ProcessHandle& server)
		/// Returns true while the server runs. Asks for the process id: to ask
		/// for the handle would collect a server that has ended, and its id
		/// could belong to another process by the time close() signals it.
	{
		return Poco::Process::isRunning(server.id());
	}


	void requestTermination(const Poco::ProcessHandle& server)
		/// Asks the server to end. It leads a process group of its own: the
		/// request goes to every process of it, as Ctrl+C in a terminal does.
		/// While the server has not been waited for, its group exists, and its
		/// id names no other.
	{
		const pid_t pid = static_cast<pid_t>(server.id());
		::killpg(pid, SIGINT);
		// A server that moved to another group gets the request by itself.
		if (::getpgid(pid) != pid) ::kill(pid, SIGINT);
	}


	void keepSignalFrom([[maybe_unused]] const Poco::Pipe& pipe)
		/// Where a write to a closed pipe raises SIGPIPE for the whole
		/// process, as on Apple platforms, no signal mask of one thread keeps
		/// it away: sets the pipe not to raise it.
	{
#if defined(F_SETNOSIGPIPE)
		::fcntl(pipe.writeHandle(), F_SETNOSIGPIPE, 1);
#endif
	}


	void blockPipeSignal()
		/// Lets a write of the calling thread to a server that has ended fail
		/// with EPIPE instead of ending the process with SIGPIPE, which most
		/// systems raise for the thread that writes. The thread has taken over
		/// the signal mask of the one that made the client, which need not
		/// block it as a Poco::Thread does.
	{
#if !defined(POCO_VXWORKS)
		sigset_t pipeSignal;
		// No :: prefix: macOS defines sigemptyset() and sigaddset() as macros.
		sigemptyset(&pipeSignal);
		sigaddset(&pipeSignal, SIGPIPE);
		::pthread_sigmask(SIG_BLOCK, &pipeSignal, nullptr);
#endif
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
			/// Tells the reader that the server has ended: it still reads what
			/// the server left in the pipe, and then comes to the end.

	protected:
		[[nodiscard]] std::streamsize readFromDevice(char* buffer, std::streamsize length) override;

	private:
		Poco::Pipe _output;
		Poco::Pipe _end;
			/// Holds a byte once the server has ended, which wakes the reader.
		std::atomic<bool> _ended{false};
	};


	ServerOutput::ServerOutput(const Poco::Pipe& pipe):
		Poco::PipeStreamBuf(pipe, std::ios::in),
		_output(pipe),
		_end(privatePipe())
	{
	}


	void ServerOutput::serverEnded()
	{
		if (!_ended.exchange(true)) static_cast<void>(_end.writeBytes("", 1));
	}


	std::streamsize ServerOutput::readFromDevice(char* buffer, std::streamsize length)
	{
		pollfd sources[] = {{_output.readHandle(), POLLIN, 0}, {_end.readHandle(), POLLIN, 0}};
		int rc = 0;
		do
		{
			rc = ::poll(sources, std::size(sources), -1);
		}
		while (rc < 0 && errno == EINTR);
		// The end counts only when the pipe is empty.
		if (rc > 0 && sources[0].revents == 0) return 0;
		return Poco::PipeStreamBuf::readFromDevice(buffer, length);
	}
}


class ProcessClient::Tree
	/// The server and the processes it starts, which are in its process group
	/// unless they leave it.
{
public:
	[[nodiscard]] Poco::ProcessHandle launch(const std::string& command, const std::vector<std::string>& args, const Params& params, int options, Poco::Pipe& inPipe, Poco::Pipe& outPipe);
		/// Launches the server, which leads its group from its start if the
		/// options have PROCESS_NEW_GROUP.

	[[nodiscard]] bool kill(const Poco::ProcessHandle& server);
		/// Kills the server and its process group. Returns false if this
		/// process is not allowed to kill the server.
};


Poco::ProcessHandle ProcessClient::Tree::launch(const std::string& command, const std::vector<std::string>& args, const Params& params, int options, Poco::Pipe& inPipe, Poco::Pipe& outPipe)
{
	return Poco::Process::launch(command, args, params.initialDirectory, &inPipe, &outPipe, nullptr, params.env, options);
}


bool ProcessClient::Tree::kill(const Poco::ProcessHandle& server)
{
	const pid_t pid = static_cast<pid_t>(server.id());
	::killpg(pid, SIGKILL);
	// The server itself as well, should it have moved to another group.
	return ::kill(pid, SIGKILL) == 0 || errno != EPERM;
}


} // namespace Poco::AI::MCP
