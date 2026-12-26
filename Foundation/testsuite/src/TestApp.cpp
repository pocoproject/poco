//
// TestApp.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#if defined(_WIN32)
#define _CRT_SECURE_NO_DEPRECATE
#endif

#include "Poco/PIDFile.h"

#include <string>
#include <iostream>
#include <fstream>
#include <cstdlib>
#include <functional>
#include <memory>
#include <thread>
#include <utility>
#include <vector>
#include <signal.h>

#include "Poco/AsyncChannel.h"
#include "Poco/Channel.h"
#include "Poco/FileChannel.h"
#include "Poco/FormattingChannel.h"
#include "Poco/FileStreamRWLock.h"
#include "Poco/Event.h"
#include "Poco/Exception.h"
#include "Poco/File.h"
#include "Poco/Logger.h"
#include "Poco/LoggingRegistry.h"
#include "Poco/Message.h"
#include "Poco/NullChannel.h"
#include "Poco/NumberParser.h"
#include "Poco/PatternFormatter.h"
#include "Poco/Process.h"
#include "Poco/ProcessOptions.h"
#include "Poco/SplitterChannel.h"
#include "Poco/Stopwatch.h"
#include "Poco/Thread.h"

#if defined(POCO_OS_FAMILY_UNIX)
#include "Poco/Thread.h"
#include "Poco/Runnable.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>
#elif defined(POCO_OS_FAMILY_WINDOWS)
#include "Poco/Thread.h"
#include "Poco/Process.h"
#include "Poco/Event.h"
#include "Poco/NamedEvent.h"
#endif

#if defined(__linux__) && !defined(__ANDROID__)
#include "Poco/RandomStream.h"
#include "Poco/ULIDGenerator.h"
#include "Poco/UUIDGenerator.h"
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <iterator>
#endif

using namespace Poco;

#if defined(POCO_OS_FAMILY_UNIX)
class MyRunnable: public Runnable
{
public:
	MyRunnable() = default;

	void run() override
	{
		Thread* pThread = Thread::current();
		if (pThread != nullptr)
		{
			_threadName = pThread->name();
		}
		_ran = true;
	}

	bool ran() const
	{
		return _ran;
	}

private:
	bool _ran = false;
	std::string _threadName;
};
#endif

#if POCO_OS != POCO_OS_ANDROID
class MyApp
{
public:
	MyApp()
	{
#if defined(POCO_OS_FAMILY_UNIX)
		// The termination signals are blocked before a PID file tells the parent
		// that this process runs, so that a request to end that comes at once
		// waits for waitForTerminationRequest() instead of ending the process.
		const sigset_t sset = terminationSignals();
		sigprocmask(SIG_BLOCK, &sset, nullptr);
#endif
	}

	~MyApp() = default;

	std::unique_ptr<PIDFile> _pPIDFile;
#if defined(POCO_OS_FAMILY_WINDOWS)
	static Poco::Event _terminated;
	static Poco::NamedEvent _terminate;


	static void terminate()
	{
		_terminate.set();
	}


	static BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlType)
	{
		switch (ctrlType)
		{
		case CTRL_C_EVENT:
		case CTRL_CLOSE_EVENT:
		case CTRL_BREAK_EVENT:
			terminate();
			return _terminated.tryWait(10000) ? TRUE : FALSE;
		default:
			return FALSE;
		}
	}

	void waitForTerminationRequest()
	{
		SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);
		_terminate.wait();
		_terminated.set();
	}

	int runWithChild(std::string pidPath, const std::string& childPidPath, const std::string& exePath)
	{
		_pPIDFile = std::make_unique<PIDFile>(pidPath, true);
		// Launch a child TestApp with its own PID file.
		// The child auto-joins the Job Object created by ProcessRunner
		// (PROCESS_KILL_TREE), so closing the Job handle kills both.
		Process::Args childArgs;
		childArgs.push_back(std::string("--pidfile=").append(childPidPath));
		ProcessHandle ph = Process::launch(exePath, childArgs);
		waitForTerminationRequest();
		// Child may already be killed by Job Object; ignore errors
		try
		{
			if (Process::isRunning(ph))
				Process::requestTermination(ph.id());
		}
		catch (...) {}
		return 0;
	}

#elif defined(POCO_OS_FAMILY_UNIX)
	static sigset_t terminationSignals()
	{
		sigset_t sset;
		sigemptyset(&sset);
		if (std::getenv("POCO_ENABLE_DEBUGGER") == nullptr)
		{
			sigaddset(&sset, SIGINT);
		}
		sigaddset(&sset, SIGQUIT);
		sigaddset(&sset, SIGTERM);
		return sset;
	}

	void waitForTerminationRequest()
	{
		const sigset_t sset = terminationSignals();
		int sig;
		sigwait(&sset, &sig);
	}

	int runThreads(std::string pidPath)
	{
		_pPIDFile = std::make_unique<PIDFile>(pidPath, true);

		uint32_t sigMask = 4; // Block SIGINT

		Thread thread1(sigMask);
		Thread thread2(sigMask);
		Thread thread3(sigMask);
		Thread thread4(sigMask);

		MyRunnable r1;
		MyRunnable r2;
		MyRunnable r3;
		MyRunnable r4;

		thread1.start(r1);
		thread2.start(r2);
		thread3.start(r3);
		thread4.start(r4);

		waitForTerminationRequest();

		thread1.join();
		thread2.join();
		thread3.join();
		thread4.join();
		return 0;
	}

	int runWithChild(std::string pidPath, const std::string& childPidPath)
	{
		// Fork a child that writes its own PID file and sleeps.
		// Both parent and child are in the same process group
		// (set by PROCESS_KILL_TREE via setpgid), so sending a signal
		// to the process group should terminate both.
		pid_t child = fork();
		if (child == 0)
		{
			// Child process: write PID file and wait
			PIDFile childPID(childPidPath, true);
			sigset_t sset;
			sigemptyset(&sset);
			sigaddset(&sset, SIGINT);
			sigaddset(&sset, SIGQUIT);
			sigaddset(&sset, SIGTERM);
			sigprocmask(SIG_BLOCK, &sset, nullptr);
			int sig;
			sigwait(&sset, &sig);
			_exit(0);
		}
		else if (child > 0)
		{
			// Parent process
			_pPIDFile = std::make_unique<PIDFile>(pidPath, true);
			waitForTerminationRequest();
			// Reap child
			int status = 0;
			waitpid(child, &status, WNOHANG);
			return 0;
		}
		else
		{
			return 1; // fork failed
		}
	}
#endif

	int run(std::string pidPath)
	{
		_pPIDFile = std::make_unique<PIDFile>(pidPath, true);
		waitForTerminationRequest();
		return 0;
	}
};
#endif
#if defined(POCO_OS_FAMILY_WINDOWS)
Poco::Event MyApp::_terminated;
Poco::NamedEvent      MyApp::_terminate(Poco::ProcessImpl::terminationEventName(Poco::Process::id()));

#include "Poco/File.h"
#include "Poco/File_WIN32U.h"

HANDLE openFileWithRWAccess(const std::string& path)
{
	DWORD access = GENERIC_READ | GENERIC_WRITE;
	DWORD shareMode = FILE_SHARE_READ | FILE_SHARE_WRITE;

	HANDLE handle = CreateFileA(path.c_str(), access, shareMode, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

	if (handle == INVALID_HANDLE_VALUE)
		Poco::File::handleLastError(path);

	return handle;
}
#endif

#if defined(POCO_OS_FAMILY_WINDOWS)
Poco::Event breakArrived;


BOOL WINAPI breakHandler(DWORD ctrlType)
{
	if (ctrlType != CTRL_BREAK_EVENT && ctrlType != CTRL_C_EVENT) return FALSE;
	breakArrived.set();
	return TRUE;
}
#endif


constexpr int BREAK_EXIT_CODE = 42;


int waitForBreak(const std::string& readyPath, int exitCode)
	/// Exits with the given code when a CTRL_BREAK_EVENT (Windows) or SIGINT
	/// (POSIX) arrives, the request to end a console program understands.
	/// The ready file is written once that request is waited for.
{
#if defined(POCO_OS_FAMILY_WINDOWS)
	SetConsoleCtrlHandler(breakHandler, TRUE);
	{
		std::ofstream ready(readyPath);
		ready << "ready";
	}
	return breakArrived.tryWait(60000) ? exitCode : 1;
#elif defined(POCO_OS_FAMILY_UNIX)
	// Reset SIGINT to default disposition so sigwait() receives it even when
	// the parent process (e.g. a non-interactive shell or nohup) ignored it.
	struct sigaction sa {};
	sa.sa_handler = SIG_DFL;
	// No :: prefix: macOS defines sigemptyset() as a macro.
	sigemptyset(&sa.sa_mask);
	::sigaction(SIGINT, &sa, nullptr);

	sigset_t sset;
	sigemptyset(&sset);
	sigaddset(&sset, SIGINT);
	sigprocmask(SIG_BLOCK, &sset, nullptr);
	{
		std::ofstream ready(readyPath);
		ready << "ready";
	}
	int sig = 0;
	sigwait(&sset, &sig);
	return sig == SIGINT ? exitCode : 1;
#else
	return 1;
#endif
}


int breakOwnChild(const std::string& self, const std::string& readyPath)
	/// Without a console of its own, starts a child that waits for the
	/// request to end, asks it to end, and exits with its exit code, or with
	/// 2 if the child never became ready, 3 if its own standard handles were
	/// not the same afterwards (Windows), 4 if CreatePipe() failed (Windows),
	/// or 5 if the child did not end after the request.
{
#if defined(POCO_OS_FAMILY_WINDOWS)
	FreeConsole();
	// Standard handles of its own, as a program without a console sets them.
	HANDLE readEnd = nullptr;
	HANDLE writeEnd = nullptr;
	if (!CreatePipe(&readEnd, &writeEnd, nullptr, 0)) return 4;
	SetStdHandle(STD_INPUT_HANDLE, readEnd);
	SetStdHandle(STD_OUTPUT_HANDLE, writeEnd);
	SetStdHandle(STD_ERROR_HANDLE, writeEnd);
#endif
	Poco::Process::Args args;
	args.push_back("-wait-break");
	args.push_back(readyPath);
	Poco::ProcessHandle child = Poco::Process::launch(self, args, Poco::PROCESS_NEW_GROUP);
	Poco::Stopwatch sw;
	sw.start();
	while (!Poco::File(readyPath).exists())
	{
		if (sw.elapsedSeconds() > 30)
		{
			Poco::Process::kill(child);
			child.wait();
			return 2;
		}
		Poco::Thread::sleep(10);
	}
	Poco::Process::requestTermination(child.id(), Poco::PROCESS_NEW_GROUP);
	int rc = -1;
	sw.restart();
	while ((rc = child.tryWait()) == -1)
	{
		if (sw.elapsedSeconds() > 30)
		{
			Poco::Process::kill(child);
			child.wait();
			rc = 5;
			break;
		}
		Poco::Thread::sleep(10);
	}
#if defined(POCO_OS_FAMILY_WINDOWS)
	const bool kept = GetStdHandle(STD_INPUT_HANDLE) == readEnd
		&& GetStdHandle(STD_OUTPUT_HANDLE) == writeEnd
		&& GetStdHandle(STD_ERROR_HANDLE) == writeEnd;
	CloseHandle(readEnd);
	CloseHandle(writeEnd);
	if (!kept) return 3;
#endif
	return rc;
}


int signalInvalidPids()
	/// Exits with 42 if Process::kill() and Process::requestTermination()
	/// refuse a PID that names no single process, and Process::isRunning()
	/// takes it as not running. Meant to run in a process group of its own,
	/// which a signal sent to that group anyway would reach alone.
{
	std::vector<Poco::Process::PID> pids;
	pids.push_back(0);
#if defined(POCO_OS_FAMILY_UNIX)
	pids.push_back(-Poco::Process::id()); // its own process group
#endif
	for (const auto pid: pids)
	{
		if (Poco::Process::isRunning(pid)) return 1;
		try
		{
			Poco::Process::requestTermination(pid);
			return 2;
		}
		catch (Poco::InvalidArgumentException&)
		{
		}
		try
		{
			Poco::Process::kill(pid);
			return 3;
		}
		catch (Poco::InvalidArgumentException&)
		{
		}
	}
	return 42;
}


int breakOwnChildWithoutStdHandles(const std::string& self, const std::string& readyPath)
	/// Runs breakOwnChild() in a child that inherits no standard handles, and
	/// exits with its exit code. On Windows, that child starts without
	/// STARTF_USESTDHANDLES, whose standard handles attaching to a console
	/// replaces.
{
#if defined(POCO_OS_FAMILY_WINDOWS)
	SetStdHandle(STD_INPUT_HANDLE, nullptr);
	SetStdHandle(STD_OUTPUT_HANDLE, nullptr);
	SetStdHandle(STD_ERROR_HANDLE, nullptr);
#endif
	Poco::Process::Args args;
	args.push_back("-break-own-child");
	args.push_back(readyPath);
	Poco::ProcessHandle child = Poco::Process::launch(self, args);
	return child.wait();
}


#if defined(__linux__) && !defined(__ANDROID__)
[[nodiscard]] bool denyGetrandom(int error)
	/// Makes every getrandom() system call of this process fail with the
	/// given error. Returns false if the filter cannot be installed, or if
	/// getrandom() still delivers: the C library may serve it without a
	/// system call once the process has called it.
{
	struct sock_filter filter[] = {
		BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
		BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_getrandom, 0, 1),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (static_cast<unsigned>(error) & SECCOMP_RET_DATA)),
		BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)
	};
	struct sock_fprog program = {static_cast<unsigned short>(std::size(filter)), filter};
	if (::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return false;
	if (::prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program) != 0) return false;
	char probe[16];
	if (::syscall(SYS_getrandom, probe, sizeof(probe), 0) != -1) return false;
	return ::getrandom(probe, sizeof(probe), GRND_NONBLOCK) == -1;
}


[[nodiscard]] int randomWithoutSource()
	/// Exits with 0 if, without getrandom() and without free file
	/// descriptors, RandomBuf::fillFromSystem() and the UUID and ULID
	/// generators throw a SystemException, a default RandomInputStream
	/// still delivers, and a ULID generator whose source failed draws new
	/// random bits once the device file is available again; with 1
	/// otherwise, and with 2 if getrandom() cannot be made to fail.
{
	if (!denyGetrandom(ENOSYS)) return 2;
	struct rlimit limit;
	if (::getrlimit(RLIMIT_NOFILE, &limit) != 0) return 1;
	struct rlimit none = limit;
	none.rlim_cur = 0;
	if (::setrlimit(RLIMIT_NOFILE, &none) != 0) return 1;
	const auto refuses = [](const auto& call)
	{
		bool refused = false;
		try
		{
			call();
		}
		catch (const Poco::SystemException&)
		{
			refused = true;
		}
		return refused;
	};
	char bytes[16];
	if (!refuses([&bytes]() { Poco::RandomBuf::fillFromSystem(bytes, sizeof(bytes)); })) return 1;
	if (!refuses([]() { return Poco::UUIDGenerator().createRandom(); })) return 1;
	if (!refuses([]() { return Poco::UUIDGenerator().createV7(); })) return 1;
	if (!refuses([]() { return Poco::ULIDGenerator().create(); })) return 1;
	Poco::ULIDGenerator ulids;
	if (!refuses([&ulids]() { return ulids.create(1000); })) return 1;
	char streamBytes[64];
	Poco::RandomInputStream stream;
	stream.read(streamBytes, sizeof(streamBytes));
	if (stream.gcount() != static_cast<std::streamsize>(sizeof(streamBytes))) return 1;
	// Had the failed call kept its time, the generator would count on from
	// the old random bits, which are 0.
	if (::setrlimit(RLIMIT_NOFILE, &limit) != 0) return 1;
	const Poco::ULID ulid = ulids.create(1000);
	return ulid.randomHigh() == 0 && ulid.randomLow() == 1 ? 1 : 0;
}


[[nodiscard]] int randomFromDevice()
	/// Exits with 0 if, with getrandom() refused, RandomBuf::fillFromSystem()
	/// delivers from the device file; with 1 otherwise, and with 2 if
	/// getrandom() cannot be made to fail.
{
	if (!denyGetrandom(EPERM)) return 2;
	unsigned char bytes[64] = {};
	try
	{
		Poco::RandomBuf::fillFromSystem(bytes, sizeof(bytes));
	}
	catch (const Poco::SystemException&)
	{
		return 1;
	}
	return std::any_of(std::begin(bytes), std::end(bytes), [](unsigned char c) { return c != 0; }) ? 0 : 1;
}
#endif


class ReleaseLoggingChannel: public Poco::Channel
	/// Passes messages on to another channel, slowly, and logs "released"
	/// to it when it is destroyed.
{
public:
	ReleaseLoggingChannel() = delete;

	ReleaseLoggingChannel(Poco::Channel::Ptr pChannel, long delay);
		/// The delay is the time in milliseconds that a message takes.

	void log(const Poco::Message& msg) override;

	void waitForMessage();
		/// Returns when a message is on its way.

protected:
	~ReleaseLoggingChannel() override;

private:
	Poco::Channel::Ptr _pChannel;
	long _delay;
	Poco::Event _arrived;
};


ReleaseLoggingChannel::ReleaseLoggingChannel(Poco::Channel::Ptr pChannel, long delay):
	_pChannel(pChannel),
	_delay(delay)
{
}


ReleaseLoggingChannel::~ReleaseLoggingChannel()
{
	try
	{
		_pChannel->log(Poco::Message("TestApp", "released", Poco::Message::PRIO_INFORMATION));
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void ReleaseLoggingChannel::log(const Poco::Message& msg)
{
	// Keeps the thread that logs within the channel in front of this one,
	// where it is a DeferredRelease reader, when main() returns.
	_arrived.set();
	Poco::Thread::sleep(_delay);
	_pChannel->log(msg);
}


void ReleaseLoggingChannel::waitForMessage()
{
	_arrived.wait();
}


class CallingChannel: public Poco::Channel
	/// Calls one function for every message, and another one when it is
	/// destroyed.
{
public:
	CallingChannel() = delete;

	CallingChannel(std::function<void()> logCall, std::function<void()> lastCall);

	void log(const Poco::Message&) override;

protected:
	~CallingChannel() override;

private:
	std::function<void()> _logCall;
	std::function<void()> _lastCall;
};


CallingChannel::CallingChannel(std::function<void()> logCall, std::function<void()> lastCall):
	_logCall(std::move(logCall)),
	_lastCall(std::move(lastCall))
{
}


CallingChannel::~CallingChannel()
{
	if (_lastCall != nullptr) _lastCall();
}


void CallingChannel::log(const Poco::Message&)
{
	if (_logCall != nullptr) _logCall();
}


void logAsync(const std::string& path, int count, bool replaced)
	/// Logs count numbered messages to the file at path through an
	/// AsyncChannel and a FormattingChannel and returns without
	/// Logger::shutdown(). The last line, "released", is written only if
	/// the AsyncChannel is destroyed at exit. If replaced is true, another
	/// channel is in front of the AsyncChannel, and the logger lets go of
	/// it after the last message.
{
	Poco::Logger& root = Poco::Logger::root();
	Poco::Channel::Ptr pFormatting = new Poco::FormattingChannel(new Poco::PatternFormatter("%t"), new ReleaseLoggingChannel(new Poco::FileChannel(path), 1));
	Poco::Channel::Ptr pChannel = new Poco::AsyncChannel(pFormatting);
	if (replaced) pChannel = new Poco::FormattingChannel(nullptr, pChannel);
	root.setChannel(pChannel);
	for (int i = 0; i < count; ++i)
	{
		root.information("message %d", i);
	}
	if (replaced) root.setChannel(new Poco::NullChannel);
}


void logAsyncToLogger(const std::string& path, int count)
	/// Logs count numbered messages to the file at path through an
	/// AsyncChannel with a logger behind it, and returns without
	/// Logger::shutdown(). The last line, "released", is written when the
	/// channel of that logger is destroyed.
{
	Poco::Logger& target = Poco::Logger::get("Target");
	target.setChannel(new ReleaseLoggingChannel(new Poco::FileChannel(path), 1));
	Poco::Logger& root = Poco::Logger::root();
	root.setChannel(new Poco::AsyncChannel(Poco::Channel::Ptr(&target, true)));
	for (int i = 0; i < count; ++i)
	{
		root.information("message %d", i);
	}
}


void logAsyncWhileStuck(const std::string& path, int count)
	/// Does the same as logAsync(), and returns while three other threads are
	/// in the middle of messages:
	///   - Those of the first two have passed a FormattingChannel, and get
	///     through only when the last loggers let go of their channels at exit.
	///     The second FormattingChannel has let go of the channel behind it
	///     before. The channels of both messages write another line "released" if
	///     they are destroyed.
	///   - That of the third one is in front of the AsyncChannel, whose logger is
	///     one of the last. It gets through a little later.
{
	constexpr long WHILE = 200;

	struct Shared
	{
		Poco::Event arrived;
		Poco::Event lastOnes{Poco::Event::EVENT_MANUALRESET};
		std::vector<std::thread> threads;
		std::vector<Poco::Channel::Ptr> loggers;
	};
	// Never destroyed: the threads use it at exit.
	static Shared& shared = *new Shared;

	logAsync(path, count, false);
	for (const bool replaced: {false, true})
	{
		Poco::Logger& stuck = Poco::Logger::get(replaced ? "StuckReplaced" : "Stuck");
		Poco::Channel::Ptr pFile = new Poco::FileChannel(path);
		Poco::AutoPtr<Poco::FormattingChannel> pFormatting = new Poco::FormattingChannel(nullptr, new CallingChannel([]
		{
			shared.arrived.set();
			shared.lastOnes.wait();
		}, [pFile]() mutable
		{
			pFile->log(Poco::Message("TestApp", "released", Poco::Message::PRIO_INFORMATION));
		}));
		stuck.setChannel(pFormatting);
		shared.threads.emplace_back([&stuck, replaced]
		{
			// Two ways through the logger and the FormattingChannel.
			const Poco::Message message("TestApp", "message", Poco::Message::PRIO_INFORMATION);
			if (replaced) stuck.information("message");
			else stuck.log(message);
		});
		shared.arrived.wait();
		if (replaced) pFormatting->setChannel(nullptr);
	}

	// The last loggers are those that something has a reference to.
	Poco::Logger& root = Poco::Logger::root();
	Poco::Logger& last = Poco::Logger::get("Last");
	shared.loggers = {Poco::Channel::Ptr(&root, true), Poco::Channel::Ptr(&last, true)};
	root.setChannel(new CallingChannel([pAsync = root.getChannel()]
	{
		shared.arrived.set();
		shared.lastOnes.wait();
		Poco::Thread::sleep(WHILE);
	}, nullptr));
	std::thread([&root] { root.information("message"); }).detach();
	shared.arrived.wait();
	last.setChannel(new CallingChannel(nullptr, []
	{
		shared.lastOnes.set();
		for (auto& thread: shared.threads) thread.join();
	}));
}


void logAsyncWhileReplacing(const std::string& path, int count)
	/// Does the same as logAsync(), and returns while another thread goes on
	/// replacing the channel of a logger. That is faster than destroying these
	/// channels.
{
	constexpr int REPLACED = 5;

	// Never destroyed: the thread uses it at exit.
	static Poco::Event& replacing = *new Poco::Event;

	logAsync(path, count, false);
	std::thread([&logger = Poco::Logger::get("Replacing")]
	{
		while (true)
		{
			for (int i = 0; i < REPLACED; ++i) logger.setChannel(new CallingChannel(nullptr, [] { Poco::Thread::sleep(1); }));
			replacing.set();
			Poco::Thread::sleep(1);
		}
	}).detach();
	replacing.wait();
}


void logAsyncAndDetachLate(const std::string& path, int count)
	/// Does the same as logAsync(), but the background thread of another
	/// AsyncChannel has the channel and lets go of it, through the logger, when
	/// the last loggers let go of their channels at exit.
{
	struct Shared
	{
		Poco::Event lastOnes;
		Poco::Event detached;
		Poco::Channel::Ptr pLogger;
	};
	// Never destroyed: the thread uses it at exit.
	static Shared& shared = *new Shared;

	logAsync(path, count, false);
	Poco::Logger& root = Poco::Logger::root();
	Poco::Channel::Ptr pOther = new Poco::AsyncChannel(new CallingChannel([&root, pAsync = root.getChannel()]() mutable
	{
		shared.lastOnes.wait();
		root.setChannel(std::move(pAsync));
		root.setChannel(nullptr);
		shared.detached.set();
	}, nullptr));
	root.setChannel(nullptr);
	pOther->log(Poco::Message("TestApp", "message", Poco::Message::PRIO_INFORMATION));

	// The last loggers are those that something has a reference to.
	Poco::Logger& last = Poco::Logger::get("Last");
	shared.pLogger = Poco::Channel::Ptr(&last, true);
	last.setChannel(new CallingChannel(nullptr, [pOther]
	{
		shared.lastOnes.set();
		shared.detached.wait();
	}));
}


void logAsyncAndExit(const std::string& path, int count, const std::string& option)
	/// Does the same as logAsync(), and then a channel of another logger ends
	/// the program. The option tells where that channel is:
	///   -log-async-exit-splitter    in a SplitterChannel. The channel detaches
	///                               it from the logger before it calls exit().
	///   -log-async-exit-async       behind an AsyncChannel.
	///   -log-async-exit-formatting  behind an AsyncChannel, with a
	///                               FormattingChannel in front of each of the
	///                               two. The channel detaches the first one
	///                               before it calls exit().
	///   -log-async-exit-registered  behind an AsyncChannel, which the logger
	///                               has let go of, but not the registry.
{
	constexpr long FOREVER = 60000;

	logAsync(path, count, false);
	Poco::Logger& logger = Poco::Logger::get("Exiting");
	const bool detaching = option == "-log-async-exit-splitter" || option == "-log-async-exit-formatting";
	Poco::Event mayExit;
	Poco::Channel::Ptr pChannel = new CallingChannel([&logger, &mayExit, detaching]
	{
		mayExit.wait();
		if (detaching) logger.setChannel(nullptr);
		std::exit(0);
	}, nullptr);

	if (option == "-log-async-exit-splitter")
	{
		Poco::AutoPtr<Poco::SplitterChannel> pSplitter = new Poco::SplitterChannel;
		pSplitter->addChannel(pChannel);
		pChannel = pSplitter;
		// This thread is the one that ends the program.
		mayExit.set();
	}
	else if (option == "-log-async-exit-formatting")
	{
		pChannel = new Poco::AsyncChannel(new Poco::FormattingChannel(nullptr, pChannel));
		pChannel = new Poco::FormattingChannel(nullptr, pChannel);
	}
	else pChannel = new Poco::AsyncChannel(pChannel);

	const bool registered = option == "-log-async-exit-registered";
	if (registered) Poco::LoggingRegistry::defaultRegistry().registerChannel("Exiting", pChannel);
	logger.setChannel(pChannel);
	pChannel = nullptr;
	logger.fatal("exit");
	if (registered) logger.setChannel(nullptr);
	mayExit.set();
	Poco::Thread::sleep(FOREVER);
}


void logAsyncAndExitWhileJoined(const std::string& path, int count)
	/// Does the same as logAsync(), and then a channel behind an AsyncChannel
	/// and a FormattingChannel ends the program. Before that it detaches the
	/// AsyncChannel, and another thread that logs gets through with its message.
	/// A static object waits for the end of that thread.
{
	constexpr long FOREVER = 60000;
	constexpr long WHILE = 200;

	struct Shared
	{
		Poco::Event logging;
		Poco::Event detached;
	};
	static Shared& shared = *new Shared;

	logAsync(path, count, false);
	Poco::Logger& other = Poco::Logger::get("Other");
	other.setChannel(new CallingChannel([]
	{
		shared.logging.set();
		shared.detached.wait();
	}, nullptr));
	static const std::shared_ptr<std::thread> joined(new std::thread([&other] { other.information("message"); }), [](std::thread* pThread)
	{
		pThread->join();
		delete pThread;
	});
	shared.logging.wait();

	Poco::Logger& logger = Poco::Logger::get("Exiting");
	logger.setChannel(new Poco::AsyncChannel(new Poco::FormattingChannel(nullptr, new CallingChannel([&logger]
	{
		logger.setChannel(nullptr);
		shared.detached.set();
		Poco::Thread::sleep(WHILE);
		std::exit(0);
	}, nullptr))));
	logger.fatal("exit");
	Poco::Thread::sleep(FOREVER);
}


void logWhileExiting(const std::string& path)
	/// Returns while another thread is in the middle of a message to the file
	/// at path. The last line, "released", is written when the channel is
	/// destroyed.
{
	Poco::Logger& root = Poco::Logger::root();
	Poco::AutoPtr<ReleaseLoggingChannel> pChannel = new ReleaseLoggingChannel(new Poco::FileChannel(path), 200);
	root.setChannel(pChannel);
	std::thread([&root] { root.information("message"); }).detach();
	pChannel->waitForMessage();
}


void logWhileChannelExits(const std::string& path)
	/// Does the same as logWhileExiting(), but the background thread of an
	/// AsyncChannel ends the program.
{
	constexpr long FOREVER = 60000;

	logWhileExiting(path);
	Poco::Logger& logger = Poco::Logger::get("Exiting");
	logger.setChannel(new Poco::AsyncChannel(new CallingChannel([] { std::exit(0); }, nullptr)));
	logger.fatal("exit");
	Poco::Thread::sleep(FOREVER);
}


void exitWhileReleasing(const std::string& path)
	/// Logs a message to the file at path, and then a channel ends the program
	/// while another thread is releasing a channel. That takes a while, and
	/// writes the last line, "released", at the end.
{
	constexpr long WHILE = 200;

	// Never destroyed: the other thread uses it at exit.
	static Poco::Event& releasing = *new Poco::Event;

	Poco::Channel::Ptr pFile = new Poco::FileChannel(path);
	pFile->log(Poco::Message("TestApp", "message", Poco::Message::PRIO_INFORMATION));
	Poco::Logger& root = Poco::Logger::root();
	root.setChannel(new CallingChannel(nullptr, [pFile]() mutable
	{
		releasing.set();
		Poco::Thread::sleep(WHILE);
		pFile->log(Poco::Message("TestApp", "released", Poco::Message::PRIO_INFORMATION));
	}));
	std::thread([&root] { root.setChannel(nullptr); }).detach();
	releasing.wait();
	root.setChannel(new CallingChannel([] { std::exit(0); }, nullptr));
	root.fatal("exit");
}


void releaseWhileExiting(const std::string& path)
	/// Logs a message to the file at path and ends the program. Another thread
	/// is in the middle of a message then, which gets through while the channel
	/// of the first logger is released. The channel of the second logger takes a
	/// while to be destroyed, and writes the last line, "released", at the end.
{
	constexpr long TIMEOUT = 10000;
	constexpr long WHILE = 200;

	struct Shared
	{
		Poco::Event logging;
		Poco::Event exiting;
		Poco::Event releasing;
		Poco::Channel::Ptr pOther;
	};
	// Never destroyed: the thread and the channels use it at exit.
	static Shared& shared = *new Shared;

	Poco::Channel::Ptr pFile = new Poco::FileChannel(path);
	pFile->log(Poco::Message("TestApp", "message", Poco::Message::PRIO_INFORMATION));

	Poco::Logger::get("First").setChannel(new CallingChannel(nullptr, []
	{
		shared.exiting.set();
		shared.releasing.tryWait(WHILE);
	}));
	Poco::Logger::get("Second").setChannel(new CallingChannel(nullptr, [pFile]() mutable
	{
		shared.releasing.set();
		Poco::Thread::sleep(WHILE);
		pFile->log(Poco::Message("TestApp", "released", Poco::Message::PRIO_INFORMATION));
	}));
	Poco::Logger& other = Poco::Logger::get("Other");
	shared.pOther = new CallingChannel([]
	{
		shared.logging.set();
		shared.exiting.tryWait(TIMEOUT);
	}, nullptr);
	other.setChannel(shared.pOther);

	// The program ends in the destructor of a channel: the thread that ends it is
	// releasing that channel then. If it waited for that, the program would end a
	// few seconds later.
	Poco::Logger& root = Poco::Logger::root();
	root.setChannel(new CallingChannel(nullptr, [&other]
	{
		std::thread([&other] { other.information("message"); }).detach();
		shared.logging.wait();
		std::exit(0);
	}));
	root.setChannel(nullptr);
}


int main(int argc, char** argv)
{
	if (argc > 1)
	{
		std::string arg(argv[1]);
		if (arg == "-hello")
		{
			std::cout << "Hello, world!";
		}
		else if (arg == "-count")
		{
			int n = 0;
			int c = std::cin.get();
			while (c != -1) { ++n; c = std::cin.get(); }
			return n;
		}
		else if (arg == "-env")
		{
			const char* s = std::getenv("TESTENV");
			if (s != nullptr)
			{
				std::cout << s;
				return 0;
			}
			else return 1;
		}
		else if (arg == "-getenv" && argc > 2)
		{
			const char* s = std::getenv(argv[2]);
			if (s != nullptr)
			{
				std::cout << s;
				return 0;
			}
			else return 1;
		}
		else if (arg == "-raise-int")
		{
			signal(SIGINT, SIG_DFL);
			raise(SIGINT);
		}
		else if (arg == "-wait-break" && argc > 2)
		{
			return waitForBreak(argv[2], argc > 3 ? Poco::NumberParser::parse(argv[3]) : BREAK_EXIT_CODE);
		}
		else if (arg == "-break-own-child" && argc > 2)
		{
			return breakOwnChild(argv[0], argv[2]);
		}
		else if (arg == "-break-own-child-without-std-handles" && argc > 2)
		{
			return breakOwnChildWithoutStdHandles(argv[0], argv[2]);
		}
		else if (arg == "-signal-invalid-pids")
		{
			return signalInvalidPids();
		}
		else if ((arg == "-log-async" || arg == "-log-async-replaced") && argc > 3)
		{
			logAsync(argv[2], Poco::NumberParser::parse(argv[3]), arg == "-log-async-replaced");
			return 0;
		}
		else if (arg == "-log-async-logger" && argc > 3)
		{
			logAsyncToLogger(argv[2], Poco::NumberParser::parse(argv[3]));
			return 0;
		}
		else if (arg == "-log-async-exit" && argc > 3)
		{
			// The channel lets all loggers let go of their channels before it ends
			// the program.
			logAsync(argv[2], Poco::NumberParser::parse(argv[3]), false);
			Poco::Logger& logger = Poco::Logger::get("Exiting");
			logger.setChannel(new CallingChannel([]
			{
				Poco::Logger::setChannel("", nullptr);
				std::exit(0);
			}, nullptr));
			logger.fatal("exit");
			return 1;
		}
		else if (arg == "-log-async-stuck" && argc > 3)
		{
			logAsyncWhileStuck(argv[2], Poco::NumberParser::parse(argv[3]));
			return 0;
		}
		else if (arg == "-log-async-replacing" && argc > 3)
		{
			logAsyncWhileReplacing(argv[2], Poco::NumberParser::parse(argv[3]));
			return 0;
		}
		else if (arg == "-log-async-late" && argc > 3)
		{
			logAsyncAndDetachLate(argv[2], Poco::NumberParser::parse(argv[3]));
			return 0;
		}
		else if (arg == "-log-async-exit-front" && argc > 3)
		{
			// The channel has the last reference to the AsyncChannel, as if it
			// were in front of it.
			logAsync(argv[2], Poco::NumberParser::parse(argv[3]), false);
			Poco::Logger& root = Poco::Logger::root();
			root.setChannel(new CallingChannel([pAsync = root.getChannel()] { std::exit(0); }, nullptr));
			root.fatal("exit");
			return 1;
		}
		else if (arg == "-log-async-exit-joined" && argc > 3)
		{
			logAsyncAndExitWhileJoined(argv[2], Poco::NumberParser::parse(argv[3]));
			return 1;
		}
		else if (arg.starts_with("-log-async-exit-") && argc > 3)
		{
			logAsyncAndExit(argv[2], Poco::NumberParser::parse(argv[3]), arg);
			return 1;
		}
		else if (arg == "-log-while-exiting" && argc > 2)
		{
			logWhileExiting(argv[2]);
			return 0;
		}
		else if (arg == "-log-while-channel-exits" && argc > 2)
		{
			logWhileChannelExits(argv[2]);
			return 1;
		}
		else if (arg == "-exit-while-releasing" && argc > 2)
		{
			exitWhileReleasing(argv[2]);
			return 1;
		}
		else if (arg == "-release-while-exiting" && argc > 2)
		{
			releaseWhileExiting(argv[2]);
			return 1;
		}
		else if (arg == "-echo-args")
		{
			for (int i = 2; i < argc; ++i)
			{
				std::cout << argv[i] << std::endl;
			}
		}
#if defined(__linux__) && !defined(__ANDROID__)
		else if (arg == "-random-no-source")
		{
			return randomWithoutSource();
		}
		else if (arg == "-random-device-fallback")
		{
			return randomFromDevice();
		}
#endif
#if defined(POCO_OS_FAMILY_UNIX)
		else if (arg == "-std-fds")
		{
			// Which of the standard descriptors this process has: 1 for
			// standard input, 2 for standard output and 4 for standard
			// error, added up.
			int taken = 0;
			for (int fd = 0; fd < 3; ++fd)
			{
				if (::fcntl(fd, F_GETFD) != -1) taken |= 1 << fd;
			}
			return taken;
		}
		else if (argc > 2 && arg.find("--pidfile") != std::string::npos && std::string(argv[2]) == "--launch-thread")
		{
			size_t equals_pos = arg.find('=');
			if (equals_pos != std::string::npos)
			{
				std::string pidPath = arg.substr(equals_pos + 1);
				MyApp myApp;
				int result = myApp.runThreads(pidPath);
				return result;
			}
		}
#endif
#if POCO_OS != POCO_OS_ANDROID
		else if (argc > 2 && arg.find("--pidfile") != std::string::npos && std::string(argv[2]).starts_with("--spawn-child="))
		{
			size_t equals_pos = arg.find('=');
			if (equals_pos != std::string::npos)
			{
				std::string pidPath = arg.substr(equals_pos + 1);
				std::string childPidPath = std::string(argv[2]).substr(std::string("--spawn-child=").length());
				MyApp myApp;
#if defined(POCO_OS_FAMILY_UNIX)
				return myApp.runWithChild(pidPath, childPidPath);
#else
				return myApp.runWithChild(pidPath, childPidPath, argv[0]);
#endif
			}
		}
		else if (arg.find("--pidfile") != std::string::npos || arg.find("-p") != std::string::npos)
		{
			size_t equals_pos = arg.find('=');
			if (equals_pos != std::string::npos)
			{
				std::string pidPath = arg.substr(equals_pos + 1);
				MyApp myApp;
				int result = myApp.run(pidPath);
				return result;
			}
		}
#endif
		else if (argc > 2 && arg.find("--lock-file") != std::string::npos && std::string(argv[2]).find("--pidfile") != std::string::npos) 
		{
			std::string pidfArg = std::string(argv[2]);
			std::unique_ptr<PIDFile> pidF;
			size_t equals_pos = pidfArg.find('=');
			if (equals_pos != std::string::npos)
			{
				std::string pidPath = pidfArg.substr(equals_pos + 1);
				pidF = std::make_unique<PIDFile>(pidPath, true);
			}
			if (pidF == nullptr)
			{
				return -1;
			}
			equals_pos = arg.find('=');
			if (equals_pos != std::string::npos)
			{
				std::string fl = arg.substr(equals_pos + 1);
#if POCO_OS != POCO_OS_WINDOWS_NT
				FileStream fs(fl, std::ios::in | std::ios::out | std::ios::binary);
#else
				FileStream fs;
				fs.openHandle(openFileWithRWAccess(fl), std::ios::in | std::ios::out | std::ios::binary);
#endif // POCO_OS != POCO_OS_WINDOWS_NT
				Poco::Int32 ok = 1;
				Poco::Int32 lastCount = 0;
				Poco::Int32 counter = 0;
				FileStreamRWLock lock(fs, 0, sizeof(counter));
				for (int i = 0; i < 100; ++i)
				{
					lock.readLock();
					fs.seekg(0, std::ios::beg);
					fs.read(reinterpret_cast<char*>(&counter), sizeof(counter));
					lastCount = counter;
					for (int k = 0; k < 100; ++k)
					{
						if (counter != lastCount) ok = -1;
					}
					lock.unlock();
					lock.writeLock();
					for (int k = 0; k < 100; ++k)
					{
						counter = 0;
						fs.seekg(0, std::ios::beg);
						fs.read(reinterpret_cast<char*>(&counter), sizeof(counter));
						--counter;
						fs.seekp(0, std::ios::beg);
						fs.write(reinterpret_cast<char*>(&counter), sizeof(counter));
						fs.flushToDisk();
					}
					for (int k = 0; k < 100; ++k)
					{
						fs.seekg(0, std::ios::beg);
						fs.read(reinterpret_cast<char*>(&counter), sizeof(counter));
						++counter;
						fs.seekp(0, std::ios::beg);
						fs.write(reinterpret_cast<char*>(&counter), sizeof(counter));
						fs.flushToDisk();
					}
					fs.seekg(0, std::ios::beg);
					fs.read(reinterpret_cast<char*>(&counter), sizeof(counter));
					++counter;
					fs.seekp(0, std::ios::beg);
					fs.write(reinterpret_cast<char*>(&counter), sizeof(counter));
					fs.flushToDisk();
					if (counter <= lastCount) ok = -1;
					lock.unlock();
				}
				return ok * counter;
			}
			return -1;
		}
		else if (argc > 2 && arg.find("--trylock-file") != std::string::npos && std::string(argv[2]).find("--pidfile") != std::string::npos) 
		{
			std::string pidfArg = std::string(argv[2]);
			std::unique_ptr<PIDFile> pidF;
			size_t equals_pos = pidfArg.find('=');
			if (equals_pos != std::string::npos)
			{
				std::string pidPath = pidfArg.substr(equals_pos + 1);
				pidF = std::make_unique<PIDFile>(pidPath, true);
			}
			if (pidF == nullptr)
			{
				return -1;
			}
			equals_pos = arg.find('=');
			if (equals_pos != std::string::npos)
			{
				std::string fl = arg.substr(equals_pos + 1);
#if POCO_OS != POCO_OS_WINDOWS_NT
				FileStream fs(fl, std::ios::in | std::ios::out | std::ios::binary);
#else
				FileStream fs;
				fs.openHandle(openFileWithRWAccess(fl), std::ios::in | std::ios::out | std::ios::binary);
#endif // POCO_OS != POCO_OS_WINDOWS_NT
				Poco::Int32 ok = 1;
				Poco::Int32 lastCount = 0;
				Poco::Int32 counter = 0;
				FileStreamRWLock lock(fs, 0, sizeof(counter));
				for (int i = 0; i < 100; ++i)
				{
					while (!lock.tryReadLock()) Thread::yield();
					fs.seekg(0, std::ios::beg);
					fs.read(reinterpret_cast<char*>(&counter), sizeof(counter));
					lastCount = counter;
					for (int k = 0; k < 100; ++k)
					{
						if (counter != lastCount) ok = -1;
						Thread::yield();
					}
					lock.unlock();
					while (!lock.tryWriteLock()) Thread::yield();
					for (int k = 0; k < 100; ++k)
					{
						counter = 0;
						fs.seekg(0, std::ios::beg);
						fs.read(reinterpret_cast<char*>(&counter), sizeof(counter));
						--counter;
						fs.seekp(0, std::ios::beg);
						fs.write(reinterpret_cast<char*>(&counter), sizeof(counter));
						fs.flushToDisk();
						Thread::yield();
					}
					for (int k = 0; k < 100; ++k)
					{
						fs.seekg(0, std::ios::beg);
						fs.read(reinterpret_cast<char*>(&counter), sizeof(counter));
						++counter;
						fs.seekp(0, std::ios::beg);
						fs.write(reinterpret_cast<char*>(&counter), sizeof(counter));
						fs.flushToDisk();
						Thread::yield();
					}
					fs.seekg(0, std::ios::beg);
					fs.read(reinterpret_cast<char*>(&counter), sizeof(counter));
					++counter;
					fs.seekp(0, std::ios::beg);
					fs.write(reinterpret_cast<char*>(&counter), sizeof(counter));
					fs.flushToDisk();
					if (counter <= lastCount) ok = -1;
					lock.unlock();
				}
				return ok * counter;
			}
			return -1;
		}
	}
	return argc - 1;
}
