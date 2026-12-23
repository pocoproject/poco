//
// ProcessClient.cpp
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


#include "Poco/AI/MCP/ProcessClient.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/Timeout.h"
#include "Poco/Condition.h"
#include "Poco/ProcessOptions.h"
#include "Poco/Thread.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <chrono>
#include <deque>
#include <istream>
#include <utility>
#if defined(POCO_OS_FAMILY_UNIX)
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>
#endif


#if defined(POCO_OS_FAMILY_WINDOWS)
#include "ProcessClient_WIN32.cpp"
#else
#include "ProcessClient_POSIX.cpp"
#endif


namespace Poco::AI::MCP {


namespace
{
	using Id = Request::Id;

	constexpr int UNKNOWN_EXIT_CODE = -1;
		/// What close() returns when it cannot get the exit code of the server.

	constexpr std::chrono::milliseconds DEFAULT_GRACE_PERIOD = std::chrono::seconds(5);
		/// The grace period of a client that sets no other.

	constexpr Poco::Int64 LOOK_INTERVAL = 100;
		/// The milliseconds after which a request that waits looks whether the
		/// server still runs.

	constexpr long EXIT_POLL_MILLISECONDS = 10;
		/// The time between two looks for the end of the server.

	constexpr std::size_t MAX_WRITE_SIZE = 65536;
		/// The most bytes of a line that are handed to the pipe at once.


	[[nodiscard]] std::chrono::milliseconds timeLeft(const Poco::Clock& start, std::chrono::milliseconds timeout)
		/// Returns what is left of a timeout since start; zero once it is over.
	{
		const std::chrono::milliseconds elapsed = Impl::elapsedSince(start);
		return elapsed < timeout ? timeout - elapsed : std::chrono::milliseconds::zero();
	}


	[[nodiscard]] long nextWait(std::chrono::milliseconds left)
		/// Returns the milliseconds to wait before the next look, at most the
		/// time that is left.
	{
		return static_cast<long>(std::min<Poco::Int64>(left.count(), LOOK_INTERVAL));
	}
}


struct ProcessClient::Reader
	/// What the reader thread shares with the client. Shared ownership: the
	/// thread is left to end by itself, and outlives the client, when a
	/// process the server started keeps it from ending.
{
	Reader() = delete;

	explicit Reader(const Poco::Pipe& pipe);
		/// Creates the Reader for the standard output of the server.

	void failRequest(const std::string& reason);
		/// Fails the request in flight, if there is one, for a line that
		/// cannot be taken: it may be the reply, which is then lost.

	ServerOutput output;
	Poco::Mutex mutex;
	Poco::Condition ready;
	Id outstanding;
		/// The id of the request in flight; empty when there is none.
	Poco::JSON::Object::Ptr pReply;
		/// Its reply, once it has come.
	std::string failure;
		/// What is wrong with a line that came while the request was in
		/// flight and could not be taken; empty when there was none.
	bool ended = false;
		/// The server has ended, or closed its standard output.
	bool closing = false;
		/// The client is being closed: the request in flight ends.
};


ProcessClient::Reader::Reader(const Poco::Pipe& pipe):
	output(pipe)
{
}


void ProcessClient::Reader::failRequest(const std::string& reason)
{
	Poco::Mutex::ScopedLock lock(mutex);
	if (!outstanding.isEmpty())
	{
		failure = reason;
		ready.broadcast();
	}
}


struct ProcessClient::Writer
	/// What the writer thread shares with the client: the lines to write, in
	/// order. A write that blocks, because the server does not read its
	/// standard input, holds up the requests, whose time runs out, and
	/// close() for the grace period at most.
{
	static constexpr std::size_t MAX_QUEUED = 16;

	struct Line
		/// A line to be written, with its ticket.
	{
		Poco::UInt64 ticket = 0;
		std::string text;
		bool isAwaited = false;
			/// Its sender waits until it is written: a request.
	};

	Poco::Mutex mutex;
	Poco::Condition ready;
	std::deque<Line> lines;
		/// What is to be written.
	Poco::UInt64 issued = 0;
		/// The ticket of the last line handed to the thread.
	Poco::UInt64 done = 0;
		/// The ticket of the last line written, or given up on.
	bool failed = false;
		/// A write failed, or the server has ended: nothing more is written.
	bool closing = false;
		/// Close the server's standard input once the thread is idle.
	bool ended = false;
		/// The thread is done, and the server's standard input closed.
};


ProcessClient::ProcessClient(const std::string& command, const std::vector<std::string>& args):
	ProcessClient(command, args, Params())
{
}


ProcessClient::ProcessClient(const std::string& command, const std::vector<std::string>& args, const Params& params):
	_inPipe(privatePipe()),
	_outPipe(privatePipe()),
	_pReader(std::make_shared<Reader>(_outPipe)),
	_pWriter(std::make_shared<Writer>()),
	_grace(DEFAULT_GRACE_PERIOD),
	_closed(false),
	_exitCode(UNKNOWN_EXIT_CODE)
{
	const int options = Poco::PROCESS_NEW_GROUP | (params.environment == Environment::CLEARED ? Poco::PROCESS_CLEAR_ENVIRONMENT : 0);
	_pHandle = std::make_unique<Poco::ProcessHandle>(Poco::Process::launch(command, args, params.initialDirectory, &_inPipe, &_outPipe, nullptr, params.env, options));
	start(params.maxMessageSize, params.maxMessageValues);
}


ProcessClient::~ProcessClient()
{
	try
	{
		close();
	}
	catch (...)
	{
		poco_unexpected();
	}
	// A thread object must not be destroyed while it can still be joined.
	if (_readerThread.joinable()) _readerThread.detach();
	if (_writerThread.joinable()) _writerThread.detach();
}


void ProcessClient::start(std::size_t maxMessageSize, std::size_t maxMessageValues)
{
#if defined(F_SETNOSIGPIPE)
	// Where a write to a closed pipe raises SIGPIPE for the whole process, as
	// on Apple platforms, no signal mask of one thread keeps it away: the
	// pipe is set not to raise it.
	(void) ::fcntl(_inPipe.writeHandle(), F_SETNOSIGPIPE, 1);
#endif
	try
	{
		_readerThread = std::thread(&ProcessClient::read, _pReader, maxMessageSize, maxMessageValues);
		_writerThread = std::thread(&ProcessClient::write, _pWriter, _inPipe);
	}
	catch (...)
	{
		// The server must not outlive a client that could not be made.
		if (!waitForExit(std::chrono::milliseconds::zero()).has_value()) (void) kill();
		if (_readerThread.joinable()) _readerThread.detach();
		throw;
	}
}


void ProcessClient::read(const std::shared_ptr<Reader>& pReader, std::size_t maxMessageSize, std::size_t maxMessageValues)
{
	try
	{
		std::istream in(&pReader->output);
		for (;;)
		{
			Poco::JSON::Object::Ptr pMessage;
			try
			{
				pMessage = readMessage(in, maxMessageSize, maxMessageValues);
			}
			catch (const MessageTooLargeException&)
			{
				pReader->failRequest("exceeds the size limit");
				continue;
			}
			catch (const UnreadableMessageException& exc)
			{
				// One that the end of the server cut off is no reply.
				if (!in.eof()) pReader->failRequest("cannot be read (" + exc.message() + ")");
				continue;
			}
			catch (const MCPException&)
			{
				// Not a message: passed over.
				continue;
			}
			if (pMessage == nullptr) break;
			// Only the reply to the request in flight is kept; the client
			// delivers nothing else. After a line that failed the request it
			// comes too late.
			Poco::Mutex::ScopedLock lock(pReader->mutex);
			if (!pReader->outstanding.isEmpty() && pReader->failure.empty() && isReply(pMessage, pReader->outstanding))
			{
				pReader->pReply = pMessage;
				pReader->ready.broadcast();
			}
		}
	}
	catch (...)
	{
		// The pipe failed: the server is as good as gone.
	}
	Poco::Mutex::ScopedLock lock(pReader->mutex);
	pReader->ended = true;
	pReader->ready.broadcast();
}


void ProcessClient::write(const std::shared_ptr<Writer>& pWriter, Poco::Pipe pipe)
{
#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_VXWORKS)
	// A write to a server that has ended fails with EPIPE instead of ending
	// the process with SIGPIPE, which these systems raise for the thread
	// that writes. The thread takes over the signal mask of the one that
	// made the client, which need not block it as a Poco::Thread does.
	sigset_t pipeSignal;
	sigemptyset(&pipeSignal);
	sigaddset(&pipeSignal, SIGPIPE);
	pthread_sigmask(SIG_BLOCK, &pipeSignal, nullptr);
#endif
	for (;;)
	{
		std::string line;
		Poco::UInt64 ticket = 0;
		{
			Poco::Mutex::ScopedLock lock(pWriter->mutex);
			while (pWriter->lines.empty() && !pWriter->closing)
			{
				pWriter->ready.wait(pWriter->mutex);
			}
			if (pWriter->lines.empty()) break;
			ticket = pWriter->lines.front().ticket;
			line.swap(pWriter->lines.front().text);
			pWriter->lines.pop_front();
		}
		bool written = true;
		try
		{
			std::size_t offset = 0;
			while (offset < line.size())
			{
				const int chunk = static_cast<int>(std::min<std::size_t>(line.size() - offset, MAX_WRITE_SIZE));
				const int n = pipe.writeBytes(line.data() + offset, chunk);
				if (n <= 0)
				{
					written = false;
					break;
				}
				offset += static_cast<std::size_t>(n);
			}
		}
		catch (...)
		{
			written = false;
		}
		Poco::Mutex::ScopedLock lock(pWriter->mutex);
		pWriter->done = ticket;
		if (!written)
		{
			pWriter->failed = true;
			pWriter->lines.clear();
		}
		pWriter->ready.broadcast();
		if (!written) break;
	}
	try
	{
		// End of file for the server, or the end of a pipe that failed.
		pipe.close(Poco::Pipe::CLOSE_WRITE);
	}
	catch (...)
	{
	}
	Poco::Mutex::ScopedLock lock(pWriter->mutex);
	pWriter->ended = true;
	pWriter->ready.broadcast();
}


void ProcessClient::setGracePeriod(std::chrono::milliseconds grace)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_grace = grace;
}


std::chrono::milliseconds ProcessClient::getGracePeriod() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _grace;
}


Poco::Process::PID ProcessClient::id() const
{
	return _pHandle->id();
}


bool ProcessClient::send(const std::string& line, const Poco::Clock& start, std::chrono::milliseconds timeout, bool wait)
{
	Poco::Mutex::ScopedLock lock(_pWriter->mutex);
	if (_pWriter->failed)
	{
		throw Poco::IOException("Cannot write to the MCP server process");
	}
	if (_pWriter->closing)
	{
		throw Poco::IOException("The MCP server process is closed");
	}
	if (_pWriter->lines.size() >= Writer::MAX_QUEUED)
	{
		throw Poco::TimeoutException("The MCP server process does not read its standard input");
	}
	const Poco::UInt64 ticket = ++_pWriter->issued;
	_pWriter->lines.push_back(Writer::Line{ticket, line, wait});
	_pWriter->ready.broadcast();
	if (!wait) return true;

	while (_pWriter->done < ticket)
	{
		if (_pWriter->failed)
		{
			throw Poco::IOException("Cannot write to the MCP server process");
		}
		if (_pWriter->closing)
		{
			throw Poco::IOException("The MCP server process is closed");
		}
		const std::chrono::milliseconds left = timeLeft(start, timeout);
		if (left.count() <= 0)
		{
			// A line that is not being written yet is taken back; one that
			// is goes out whole once the server reads again.
			const auto it = std::find_if(_pWriter->lines.begin(), _pWriter->lines.end(), [ticket](const Writer::Line& entry)
			{
				return entry.ticket == ticket;
			});
			if (it == _pWriter->lines.end()) return false;
			_pWriter->lines.erase(it);
			throw Poco::TimeoutException("The MCP server process does not read its standard input");
		}
		if (!_pWriter->ready.tryWait(_pWriter->mutex, nextWait(left)) && !isRunning(*_pHandle))
		{
			// The server reads no more, though a process that it started keeps
			// the pipe open. Its output tells whether it has replied.
			_pWriter->failed = true;
			_pWriter->lines.clear();
			return true;
		}
	}
	if (_pWriter->failed && _pWriter->done == ticket)
	{
		throw Poco::IOException("Cannot write to the MCP server process");
	}
	return true;
}


void ProcessClient::abandon(const Id& id)
{
	Poco::JSON::Object::Ptr pParams = new Poco::JSON::Object;
	pParams->set("requestId", id);
	pParams->set("reason", "timeout");
	try
	{
		(void) send(serialize(Request::makeNotification("notifications/cancelled", pParams)) + '\n', Poco::Clock(), std::chrono::milliseconds::zero(), false);
	}
	catch (const Poco::Exception&)
	{
	}
}


Poco::JSON::Object::Ptr ProcessClient::exchange(const Poco::JSON::Object::Ptr& request)
{
	const Id id = request->get("id");
	const std::string method = request->getValue<std::string>("method");
	const std::chrono::milliseconds timeout = getTimeout();
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (_closed)
		{
			throw Poco::IOException("The MCP server process is closed");
		}
	}
	const std::string line = serialize(request) + '\n';
	{
		Poco::Mutex::ScopedLock lock(_pReader->mutex);
		_pReader->outstanding = id;
		_pReader->pReply = nullptr;
		_pReader->failure.clear();
	}
	// The timeout counts from the moment the request is handed to the
	// writer, not while it is serialized.
	const Poco::Clock start;
	bool written = false;
	try
	{
		written = send(line, start, timeout, true);
	}
	catch (...)
	{
		Poco::Mutex::ScopedLock lock(_pReader->mutex);
		_pReader->outstanding = Id();
		throw;
	}
	if (!written)
	{
		// The server gets the request once it reads again, and runs it.
		{
			Poco::Mutex::ScopedLock lock(_pReader->mutex);
			_pReader->outstanding = Id();
		}
		abandon(id);
		throw Poco::TimeoutException("The MCP server process does not read its standard input");
	}

	{
		Poco::Mutex::ScopedLock lock(_pReader->mutex);
		for (;;)
		{
			if (_pReader->pReply != nullptr)
			{
				Poco::JSON::Object::Ptr pReply;
				std::swap(pReply, _pReader->pReply);
				_pReader->outstanding = Id();
				return pReply;
			}
			if (!_pReader->failure.empty())
			{
				_pReader->outstanding = Id();
				throw Poco::ProtocolException("A message of the MCP server process " + _pReader->failure + ", during " + method);
			}
			if (_pReader->closing)
			{
				_pReader->outstanding = Id();
				throw Poco::IOException("The MCP server process is closed");
			}
			if (_pReader->ended)
			{
				_pReader->outstanding = Id();
				throw Poco::IOException("The MCP server process ended before the reply to " + method);
			}
			const std::chrono::milliseconds left = timeLeft(start, timeout);
			if (left.count() <= 0) break;
			if (!isRunning(*_pHandle)) _pReader->output.serverEnded();
			(void) _pReader->ready.tryWait(_pReader->mutex, nextWait(left));
		}
		_pReader->outstanding = Id();
	}

	abandon(id);
	throw Poco::TimeoutException("No reply from the MCP server process to " + method);
}


void ProcessClient::requestTermination()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// The server leads a process group of its own: the request goes to every
	// process of it, as Ctrl+C in a terminal does. While the server has not
	// been waited for, its group exists, and its id names no other. A server
	// that moved to another group gets the request by itself.
	const pid_t pid = static_cast<pid_t>(_pHandle->id());
	::killpg(pid, SIGINT);
	if (::getpgid(pid) != pid) ::kill(pid, SIGINT);
#else
	try
	{
		Poco::Process::requestTermination(_pHandle->id(), Poco::PROCESS_NEW_GROUP);
	}
	catch (const Poco::Exception&)
	{
	}
#endif
}


int ProcessClient::kill()
{
	// A server that this process is not allowed to kill, as it runs as
	// another user, is not waited for: it may never end.
#if defined(POCO_OS_FAMILY_UNIX)
	// The server itself as well, should it have moved to another group.
	const pid_t pid = static_cast<pid_t>(_pHandle->id());
	::killpg(pid, SIGKILL);
	if (::kill(pid, SIGKILL) != 0 && errno == EPERM) return UNKNOWN_EXIT_CODE;
#else
	try
	{
		// By its ID: killing through the handle closes it, and the handle is
		// still needed for the wait. While the handle is open, the ID cannot
		// name another process.
		Poco::Process::kill(_pHandle->id());
	}
	catch (const Poco::NoPermissionException&)
	{
		return UNKNOWN_EXIT_CODE;
	}
	catch (const Poco::Exception&)
	{
	}
#endif
	try
	{
		return _pHandle->wait();
	}
	catch (const Poco::SystemException&)
	{
		return UNKNOWN_EXIT_CODE;
	}
}


std::optional<int> ProcessClient::waitForExit(std::chrono::milliseconds timeout)
{
	const Poco::Clock start;
	for (;;)
	{
		try
		{
			// Asked first: on Windows -1 is an exit code like any other.
			const bool running = isRunning(*_pHandle);
			const int rc = _pHandle->tryWait();
			if (rc != -1 || !running) return rc;
		}
		catch (const Poco::SystemException&)
		{
			// The server has ended, and its exit code is lost.
			return UNKNOWN_EXIT_CODE;
		}
		if (Impl::elapsedSince(start) >= timeout) return std::nullopt;
		Poco::Thread::sleep(EXIT_POLL_MILLISECONDS);
	}
}


void ProcessClient::finish(std::thread& thread, bool ended)
{
	if (!thread.joinable()) return;
	// A thread that has ended its work returns at once; one that has not is
	// left to end by itself, with what it shares with the client.
	if (ended) thread.join();
	else thread.detach();
}


int ProcessClient::close()
{
	// Held until the server has ended: a second call finds its exit code.
	Poco::FastMutex::ScopedLock closing(_closeMutex);
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (_closed) return _exitCode;
		_closed = true;
	}
	{
		Poco::Mutex::ScopedLock lock(_pReader->mutex);
		_pReader->closing = true;
		_pReader->ready.broadcast();
	}
	const std::chrono::milliseconds grace = getGracePeriod();

	// The writer closes the server's standard input once it has written the
	// line it is at, and the cancellations that wait behind it. The server has
	// the grace period to read them and to end by itself.
	const Poco::Clock begin;
	{
		Poco::Mutex::ScopedLock lock(_pWriter->mutex);
		_pWriter->closing = true;
		std::erase_if(_pWriter->lines, [](const Writer::Line& entry) { return entry.isAwaited; });
		_pWriter->ready.broadcast();
		while (!_pWriter->ended && isRunning(*_pHandle))
		{
			const std::chrono::milliseconds left = timeLeft(begin, grace);
			if (left.count() <= 0) break;
			(void) _pWriter->ready.tryWait(_pWriter->mutex, nextWait(left));
		}
	}
	std::optional<int> exitCode = waitForExit(timeLeft(begin, grace));
	if (!exitCode.has_value())
	{
		requestTermination();
		exitCode = waitForExit(grace);
	}
	const int rc = exitCode.has_value() ? *exitCode : kill();

	// Nothing more is expected of the server: the reader ends, and the
	// writer once its last write fails or completes, which a process that
	// the server started may hold up.
	const auto awaitEnd = [this, &grace](Poco::Mutex& mutex, Poco::Condition& ready, const bool& ended)
	{
		Poco::Mutex::ScopedLock lock(mutex);
		const Poco::Clock start;
		while (!ended)
		{
			_pReader->output.serverEnded();
			const std::chrono::milliseconds left = timeLeft(start, grace);
			if (left.count() <= 0) break;
			(void) ready.tryWait(mutex, nextWait(left));
		}
		return ended;
	};
	finish(_readerThread, awaitEnd(_pReader->mutex, _pReader->ready, _pReader->ended));
	finish(_writerThread, awaitEnd(_pWriter->mutex, _pWriter->ready, _pWriter->ended));

	Poco::FastMutex::ScopedLock lock(_mutex);
	_exitCode = rc;
	return rc;
}


} // namespace Poco::AI::MCP
