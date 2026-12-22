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
#include "Poco/Exception.h"
#include <atomic>
#include <cerrno>
#include <iterator>
#include <fcntl.h>
#include <poll.h>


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
		std::streamsize readFromDevice(char* buffer, std::streamsize length) override;

	private:
		Poco::Pipe _output;
		Poco::Pipe _end;
			/// Holds a byte once the server has ended, which wakes the reader.
		std::atomic<bool> _ended{false};
	};


	ServerOutput::ServerOutput(const Poco::Pipe& pipe):
		Poco::PipeStreamBuf(pipe, std::ios::in),
		_output(pipe)
	{
		closeOnExec(_end);
	}


	void ServerOutput::serverEnded()
	{
		if (!_ended.exchange(true)) (void) _end.writeBytes("", 1);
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


} // namespace Poco::AI::MCP
