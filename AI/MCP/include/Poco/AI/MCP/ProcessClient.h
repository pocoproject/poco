//
// ProcessClient.h
//
// Library: AI/MCP
// Package: Core
// Module:  ProcessClient
//
// Definition of the ProcessClient class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_ProcessClient_INCLUDED
#define AIMCP_ProcessClient_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/AI/MCP/Client.h"
#include "Poco/Process.h"
#include "Poco/Pipe.h"
#include "Poco/Mutex.h"
#include "Poco/Clock.h"
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>


namespace Poco::AI::MCP {


class AIMCP_API ProcessClient: public Client
	/// The stdio transport: launches an MCP server process and talks to it
	/// over its standard input and output, one message per line. The server's
	/// standard error is the application's. Other programs that the
	/// application starts do not inherit the pipes to the server, unless
	/// another thread starts one at the moment the client makes them.
	///
	/// The server runs in a process group of its own (PROCESS_NEW_GROUP), so
	/// that what the terminal or the console sends to the group of the
	/// application, such as Ctrl+C, does not reach it, and so that close()
	/// can end it the way console programs understand.
	///
	/// Two threads talk to the server: one writes the requests, one reads
	/// what the server writes. A request times out after the client's
	/// timeout, counted from the moment it is handed to the writer: a server
	/// that stops reading its standard input times a request out too. After a
	/// timeout, or when the caller cancels the call (see callTool()), the
	/// client sends notifications/cancelled for the request, unless it took
	/// the request back before any of it was written, and throws
	/// Poco::TimeoutException or CallCancelledException.
	/// Only the reply to the request in flight is kept; notifications, late
	/// replies and lines that are not messages are passed over. A message
	/// that cannot be parsed fails the request in flight: it may be the
	/// reply. A request to a server that has ended fails with a
	/// Poco::IOException, without SIGPIPE: where a write to a closed pipe
	/// raises it for the whole process, as on Apple platforms, the pipe is
	/// set not to raise it; elsewhere the writer thread blocks it, whatever
	/// the signal mask of the thread that makes the client.
	///
	/// The process that the client launches is the server. A request in
	/// flight notices within a fraction of a second that it has ended, also
	/// when a process it started keeps its standard output open: without a
	/// reply in what the server has written, the request fails with a
	/// Poco::IOException. A command that starts the actual server, such as a
	/// script, therefore has to run as long as that server, or to replace
	/// itself with it (exec).
	///
	/// close(), which the destructor calls, ends the server: a server that
	/// does not exit by itself is asked to, and killed in the end.
{
public:
	enum class Environment
		/// The environment variables the server starts with.
	{
		INHERITED, /// Those of this process and the given ones, as Poco::Process::launch() combines them.
		CLEARED    /// Only the given ones (Poco::PROCESS_CLEAR_ENVIRONMENT).
	};

	struct Params
		/// How the server is started, and the limits of what it sends.
	{
		std::string initialDirectory;
			/// The directory the server starts in; empty for the current
			/// directory of this process.

		Poco::Process::Env env;
			/// The environment variables the server is given.

		Environment environment = Environment::INHERITED;
			/// What the server gets besides the variables in env.
			///
			/// With Environment::INHERITED, the variables in env are added to
			/// the environment of this process, as Poco::Process::launch()
			/// does it, and the server inherits it, secrets included. A server
			/// that is not trusted with the environment of the application is
			/// started with Environment::CLEARED and the variables it needs:
			/// PATH among them on POSIX platforms, where the command is looked
			/// up in it, and SystemRoot on Windows.

		std::size_t maxMessageSize = DEFAULT_MAX_MESSAGE_SIZE;
			/// The limit of a line the server writes, in bytes. A longer line
			/// fails the request it arrives during, and is passed over
			/// otherwise.

		std::size_t maxMessageValues = DEFAULT_MAX_MESSAGE_VALUES;
			/// The limit of the values of a message the server writes: its
			/// objects, arrays, strings, numbers, booleans and nulls; zero is
			/// no limit. A message with more values fails the request it
			/// arrives during, and is passed over otherwise.
	};

	ProcessClient() = delete;

	ProcessClient(const std::string& command, const std::vector<std::string>& args);
		/// Launches the server in the current directory of this process, with
		/// its environment and the default limits.
		///
		/// On Windows, throws Poco::SystemException if the process cannot be
		/// launched. On POSIX platforms a command that cannot be executed
		/// does not throw here: the process is created, ends at once with
		/// exit code PROCESS_EXIT_EXEC_FAILED (72), the first request throws
		/// Poco::IOException, and close() returns 72.

	ProcessClient(const std::string& command, const std::vector<std::string>& args, const Params& params);
		/// Launches the server with the given settings.
		///
		/// Failures are reported as by the other constructor; on POSIX
		/// platforms an initial directory that does not exist is one too.

	ProcessClient(const ProcessClient&) = delete;
	ProcessClient(ProcessClient&&) = delete;
	ProcessClient& operator = (const ProcessClient&) = delete;
	ProcessClient& operator = (ProcessClient&&) = delete;

	~ProcessClient() override;
		/// Closes the client.

	void setGracePeriod(std::chrono::milliseconds grace);
		/// Sets how long close() waits at each step, 5 seconds by default.

	[[nodiscard]] std::chrono::milliseconds getGracePeriod() const;
		/// Returns the grace period.

	[[nodiscard]] Poco::Process::PID id() const;
		/// Returns the process id of the server.

	int close();
		/// Ends the server as the stdio transport describes it, and returns
		/// its exit code: closes the server's standard input, waits for the
		/// server to exit, requests its termination after the grace period,
		/// and kills it after another. A message that is being written goes
		/// out before the end of the input, as does the cancellation of a
		/// request that timed out, unless the server does not read them in
		/// the grace period.
		///
		/// On POSIX platforms the request (SIGINT) and the kill (SIGKILL) go
		/// to the server's whole process group, so that the processes it
		/// started (npx, uvx, a shell) end with it, and to the server itself
		/// should it have left the group. On Windows the request is a
		/// CTRL_BREAK_EVENT to the group, which console programs take as a
		/// request to end, and the kill ends the server and the processes it
		/// started, also those of another group: only one that was started
		/// with CREATE_BREAKAWAY_FROM_JOB goes on.
		///
		/// The processes the server started are signalled only together with
		/// the server: a server that exits by itself at the end of its input
		/// leaves them running. When one of them keeps the server's standard
		/// input open while a request is still being written, close() waits
		/// one more grace period for the writer thread, then leaves it to end
		/// when that process does.
		///
		/// Does nothing but return the exit code if the client is closed.
		/// While another thread closes the client, waits for it to finish and
		/// returns the same exit code.
		///
		/// Can be called while another thread waits for the reply to a
		/// request, which then fails at once with a Poco::IOException.
		///
		/// Returns -1 if the exit code is lost, because this process ignores
		/// SIGCHLD or collects its children itself (see
		/// Poco::ProcessHandle::wait()). The server has ended then, and is
		/// sent no signal: its process id may belong to another process.
		/// Returns -1 as well for a server that runs as another user, if it
		/// does not end by itself and this process is not allowed to kill it.

protected:
	[[nodiscard]] Poco::JSON::Object::Ptr exchange(const Poco::JSON::Object::Ptr& request) override;
		/// Throws Poco::IOException when the server is gone or ends before
		/// the reply, or when the client is closed, Poco::TimeoutException
		/// when the request cannot be written or answered within the
		/// client's timeout, and Poco::ProtocolException for a line longer
		/// than the size limit, or a message that cannot be parsed or has too
		/// many values.

private:
	class Tree;
	struct Reader;
	struct Writer;

	static void read(const std::shared_ptr<Reader>& pReader, std::size_t maxMessageSize, std::size_t maxMessageValues);
	static void failRequest(Reader& reader, const std::string& reason);
	static void write(const std::shared_ptr<Writer>& pWriter, Poco::Pipe pipe);
	void start(std::size_t maxMessageSize, std::size_t maxMessageValues);
	[[nodiscard]] bool send(const std::string& line, const Poco::Clock& start, std::chrono::milliseconds timeout, bool wait);
	void abandon(const Request::Id& id, const std::string& reason);
	[[nodiscard]] int kill();
	[[nodiscard]] std::optional<int> waitForExit(std::chrono::milliseconds timeout);
	static void finish(std::thread& thread, bool ended);

	Poco::Pipe _inPipe;
	Poco::Pipe _outPipe;
	std::unique_ptr<Tree> _pTree;
	std::shared_ptr<Reader> _pReader;
	std::shared_ptr<Writer> _pWriter;
	std::unique_ptr<Poco::ProcessHandle> _pHandle;
	std::thread _readerThread;
	std::thread _writerThread;
	Poco::FastMutex _closeMutex;
	mutable Poco::FastMutex _mutex;
	std::chrono::milliseconds _grace;
	bool _closed = false;
	int _exitCode;
};


} // namespace Poco::AI::MCP


#endif // AIMCP_ProcessClient_INCLUDED
