//
// Process_UNIX.cpp
//
// Library: Foundation
// Package: Processes
// Module:  Process
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/ProcessOptions.h"
#include "Poco/Process_UNIX.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Pipe.h"
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/resource.h>
#include <sys/wait.h>


#if defined(__QNX__)
#include <process.h>
#include <spawn.h>
#include <cstring>
#endif
#if !defined(POCO_NO_FORK_EXEC)
#if defined(__APPLE__)
#include <crt_externs.h>
#else
extern char** environ;
#endif
#endif


namespace Poco {


//
// ProcessHandleImpl
//
ProcessHandleImpl::ProcessHandleImpl(pid_t pid):
	_pid(pid)
{
}


ProcessHandleImpl::~ProcessHandleImpl() = default;


pid_t ProcessHandleImpl::id() const
{
	return _pid;
}


// Converts a raw waitpid status to a Poco exit code.
// Normal exit: WEXITSTATUS (0-255).
// Signal death: 256 + signal_number.
int ProcessHandleImpl::statusToExitCode(int status)
{
	if (WIFEXITED(status))
		return WEXITSTATUS(status);
	else
		return 256 + WTERMSIG(status);
}


int ProcessHandleImpl::wait() const
{
	if (wait(0) != _pid)
		throw SystemException("Cannot wait for process", NumberFormatter::format(_pid));

	return statusToExitCode(_status.load());
}


int ProcessHandleImpl::wait(int options) const
{
	if (_hasStatus.load()) return _pid;

	// The system hands out the status of a process only once. One thread at
	// a time therefore collects the process, and the threads after it find
	// the status it has stored.
	std::unique_lock lock(_mutex, std::defer_lock);
	if ((options & WNOHANG) == 0)
		lock.lock();
	else if (!lock.try_lock())
		return 0; // another thread waits for the process, or is about to store its status

	if (_hasStatus.load()) return _pid;

	int status;
	int rc;
	do
	{
		rc = ::waitpid(_pid, &status, options);
	}
	while (rc < 0 && errno == EINTR);
	if (rc == _pid)
	{
		_status.store(status);
		_hasStatus.store(true);
	}

	return rc;
}


int ProcessHandleImpl::tryWait() const
{
	int rc = wait(WNOHANG);
	if (rc == 0)
		return -1;
	if (rc != _pid)
		throw SystemException("Cannot wait for process", NumberFormatter::format(_pid));
	return statusToExitCode(_status.load());
}


bool ProcessHandleImpl::isRunning() const
{
	const int rc = wait(WNOHANG);
	// Without a status, the process was collected elsewhere, or it is not a
	// child of this process, which may be a copy made with fork().
	if (rc < 0) return ProcessImpl::isRunningImpl(_pid);
	return rc == 0;
}


#if !defined(POCO_NO_FORK_EXEC)
namespace
{
	void closeStandardStream(int fd)
		/// Cuts a standard stream of the process off without leaving its
		/// descriptor free: the descriptor is attached to the null device,
		/// so that the next file or socket the process opens does not take
		/// the place of its standard input, output or error. If the null
		/// device cannot be opened, or the descriptor cannot be attached
		/// to it, the descriptor is closed.
		///
		/// For a child between fork() and exec(): uses only what is safe
		/// to call there.
	{
		int null = -1;
		do
		{
			null = ::open("/dev/null", fd == STDIN_FILENO ? O_RDONLY : O_WRONLY);
		}
		while (null < 0 && errno == EINTR);
		if (null == fd) return;

		int rc = -1;
		if (null >= 0)
		{
			do
			{
				rc = ::dup2(null, fd);
			}
			while (rc < 0 && errno == EINTR);
			::close(null);
		}
		if (rc < 0) ::close(fd);
	}
}
#endif


#if defined(__QNX__) || !defined(POCO_NO_FORK_EXEC)
namespace
{
	[[nodiscard]] sigset_t launchedSignalMask()
		/// Returns the signal mask for a process launched by the calling
		/// thread: that of the thread, without the signals that Poco::Thread
		/// blocks in its threads. A program keeps the mask it is started
		/// with, and would not end when it is sent one of these signals.
	{
		sigset_t signals;
		// No :: prefix for the sig...set() functions: macOS defines them as macros.
		sigemptyset(&signals);
		::pthread_sigmask(SIG_BLOCK, nullptr, &signals);
		sigdelset(&signals, SIGTERM);
		sigdelset(&signals, SIGQUIT);
		sigdelset(&signals, SIGPIPE);
		return signals;
	}
}
#endif


//
// ProcessImpl
//
ProcessImpl::PIDImpl ProcessImpl::idImpl()
{
	return ::getpid();
}


void ProcessImpl::timesImpl(long& userTime, long& kernelTime)
{
	struct rusage usage;
	::getrusage(RUSAGE_SELF, &usage);
	userTime   = usage.ru_utime.tv_sec;
	kernelTime = usage.ru_stime.tv_sec;
}


void ProcessImpl::timesMicrosecondsImpl(Poco::Int64& userTime, Poco::Int64& kernelTime)
{
	struct rusage usage;
	::getrusage(RUSAGE_SELF, &usage);
	userTime   = static_cast<Poco::Int64>(usage.ru_utime.tv_sec)*1000000 + usage.ru_utime.tv_usec;
	kernelTime = static_cast<Poco::Int64>(usage.ru_stime.tv_sec)*1000000 + usage.ru_stime.tv_usec;
}


ProcessHandleImpl* ProcessImpl::launchImpl(const std::string& command, const ArgsImpl& args, const std::string& initialDirectory, Pipe* inPipe, Pipe* outPipe, Pipe* errPipe, const EnvImpl& env, int options)
{
#if defined(__QNX__)
	if (initialDirectory.empty())
	{
		/// use QNX's spawn system call which is more efficient than fork/exec.
		char** argv = new char*[args.size() + 2];
		int i = 0;
		argv[i++] = const_cast<char*>(command.c_str());
		for (const auto& a: args)
			argv[i++] = const_cast<char*>(a.c_str());
		argv[i] = nullptr;
		struct inheritance inherit;
		std::memset(&inherit, 0, sizeof(inherit));
		inherit.flags = SPAWN_ALIGN_DEFAULT | SPAWN_CHECK_SCRIPT | SPAWN_SEARCH_PATH | SPAWN_SETSIGMASK;
		inherit.sigmask = launchedSignalMask();
		if (options & (PROCESS_KILL_TREE | PROCESS_NEW_GROUP))
		{
			inherit.flags |= SPAWN_SETGROUP;
			inherit.pgroup = SPAWN_NEWPGROUP;
		}
		// A stream that is closed for the child is attached to the null
		// device, as launchByForkExecImpl() does it, and closed in the
		// child if the null device cannot be opened. The descriptors of
		// this process stay as they are.
		int nullIn = (options & PROCESS_CLOSE_STDIN) ? ::open("/dev/null", O_RDONLY) : -1;
		int nullOut = (options & (PROCESS_CLOSE_STDOUT | PROCESS_CLOSE_STDERR)) ? ::open("/dev/null", O_WRONLY) : -1;
		int fdmap[3];
		fdmap[0] = inPipe  ? inPipe->readHandle()   : 0;
		fdmap[1] = outPipe ? outPipe->writeHandle() : 1;
		fdmap[2] = errPipe ? errPipe->writeHandle() : 2;
		if (options & PROCESS_CLOSE_STDIN) fdmap[0] = nullIn >= 0 ? nullIn : SPAWN_FDCLOSED;
		if (options & PROCESS_CLOSE_STDOUT) fdmap[1] = nullOut >= 0 ? nullOut : SPAWN_FDCLOSED;
		if (options & PROCESS_CLOSE_STDERR) fdmap[2] = nullOut >= 0 ? nullOut : SPAWN_FDCLOSED;

		char** envPtr = 0;
		std::vector<char> envChars;
		std::vector<char*> envPtrs;
		if (!env.empty() || (options & PROCESS_CLEAR_ENVIRONMENT))
		{
			envChars = getEnvironmentVariablesBuffer(env);
			envPtrs = getEnvironmentPointers(envChars);
			envPtr = &envPtrs[0];
		}

		int pid = ::spawn(command.c_str(), 3, fdmap, &inherit, argv, envPtr);
		delete [] argv;
		if (nullIn >= 0) ::close(nullIn);
		if (nullOut >= 0) ::close(nullOut);
		if (pid == -1)
			throw SystemException("cannot spawn", command);

		if (inPipe)  inPipe->close(Pipe::CLOSE_READ);
		if (outPipe) outPipe->close(Pipe::CLOSE_WRITE);
		if (errPipe) errPipe->close(Pipe::CLOSE_WRITE);
		return new ProcessHandleImpl(pid);
	}
	else
	{
		return launchByForkExecImpl(command, args, initialDirectory, inPipe, outPipe, errPipe, env, options);
	}
#else
	return launchByForkExecImpl(command, args, initialDirectory, inPipe, outPipe, errPipe, env, options);
#endif
}


ProcessHandleImpl* ProcessImpl::launchByForkExecImpl(const std::string& command, const ArgsImpl& args, const std::string& initialDirectory, Pipe* inPipe, Pipe* outPipe, Pipe* errPipe, const EnvImpl& env, int options)
{
#if !defined(POCO_NO_FORK_EXEC)
	// On some systems, sysconf(_SC_OPEN_MAX) returns a ridiculously high number,
	// which would closing all file descriptors up to that number extremely slow.
	// We therefore limit the maximum number of file descriptors we close.
	constexpr long CLOSE_FD_MAX = 100000;

	do
	{
		// We must not allocate memory after fork(),
		// therefore allocate all required buffers first.

		std::vector<char> envChars = getEnvironmentVariablesBuffer(env);
		// A cleared environment is replaced in the child by an array of the
		// given variables, which needs no allocation there.
		const bool clearEnvironment = (options & PROCESS_CLEAR_ENVIRONMENT) != 0;
		std::vector<char*> envPtrs;
		if (clearEnvironment)
		{
			envPtrs = getEnvironmentPointers(envChars);
		}
#if defined(__APPLE__)
		char*** pEnviron = _NSGetEnviron();
#else
		char*** pEnviron = &environ;
#endif
		std::vector<char*> argv(args.size() + 2);
		int i = 0;
		argv[i++] = const_cast<char*>(command.c_str());
		for (const auto& a: args)
		{
			argv[i++] = const_cast<char*>(a.c_str());
		}
		argv[i] = nullptr;

		const char* pInitialDirectory = initialDirectory.empty() ? nullptr : initialDirectory.c_str();
		const sigset_t signalMask = launchedSignalMask();

		int pid = ::fork();
		if (pid < 0)
		{
			throw SystemException("Cannot fork process for", command);
		}
		else if (pid == 0)
		{
			if (pInitialDirectory != nullptr)
			{
				if (::chdir(pInitialDirectory) != 0)
				{
					break;
				}
			}

			// set environment variables; execvp() looks the command up in
			// the PATH of the environment set here
			if (clearEnvironment)
			{
				*pEnviron = &envPtrs[0];
			}
			else
			{
				char* p = &envChars[0];
				while (*p)
				{
					::putenv(p);
					while (*p) ++p;
					++p;
				}
			}

			// setup redirection
			if (inPipe != nullptr)
			{
				::dup2(inPipe->readHandle(), STDIN_FILENO);
				inPipe->close(Pipe::CLOSE_BOTH);
			}
			if (options & PROCESS_CLOSE_STDIN) closeStandardStream(STDIN_FILENO);

			// outPipe and errPipe may be the same, so we dup first and close later
			if (outPipe != nullptr) ::dup2(outPipe->writeHandle(), STDOUT_FILENO);
			if (errPipe != nullptr) ::dup2(errPipe->writeHandle(), STDERR_FILENO);
			if (outPipe != nullptr) outPipe->close(Pipe::CLOSE_BOTH);
			if (options & PROCESS_CLOSE_STDOUT) closeStandardStream(STDOUT_FILENO);
			if (errPipe != nullptr) errPipe->close(Pipe::CLOSE_BOTH);
			if (options & PROCESS_CLOSE_STDERR) closeStandardStream(STDERR_FILENO);
			// close all open file descriptors other than stdin, stdout, stderr
			long fdMax = ::sysconf(_SC_OPEN_MAX);
			// on some systems, sysconf(_SC_OPEN_MAX) returns a ridiculously high number
			if (fdMax > CLOSE_FD_MAX) fdMax = CLOSE_FD_MAX;
			for (long j = 3; j < fdMax; ++j)
			{
				::close(j);
			}

			// Create a new process group so the entire tree can be signaled,
			// or so that the child is apart from the group of the parent.
			if (options & (PROCESS_KILL_TREE | PROCESS_NEW_GROUP))
			{
				if (setpgid(0, 0) != 0)
					_exit(PROCESS_EXIT_SETPGID_FAILED);
			}

			::sigprocmask(SIG_SETMASK, &signalMask, nullptr);
			::execvp(argv[0], &argv[0]);
			break;
		}

		// Close the race window where stop() could be called before the
		// child reaches setpgid(0, 0). setpgid(pid, pid) is idempotent
		// with the child's call; if the child already called it, this
		// is a harmless no-op (EACCES after exec is also benign).
		if (options & (PROCESS_KILL_TREE | PROCESS_NEW_GROUP))
			setpgid(pid, pid);

		if (inPipe != nullptr)  inPipe->close(Pipe::CLOSE_READ);
		if (outPipe != nullptr) outPipe->close(Pipe::CLOSE_WRITE);
		if (errPipe != nullptr) errPipe->close(Pipe::CLOSE_WRITE);
		return new ProcessHandleImpl(pid);
	}
	while (false);

	_exit(PROCESS_EXIT_EXEC_FAILED);
#else
	throw Poco::NotImplementedException("platform does not allow fork/exec");
#endif
}


void ProcessImpl::killImpl(ProcessHandleImpl& handle)
{
	killImpl(handle.id());
}


void ProcessImpl::killImpl(PIDImpl pid)
{
	if (::kill(pid, SIGKILL) != 0)
	{
		switch (errno)
		{
		case ESRCH:
			throw NotFoundException("cannot kill process");
		case EPERM:
			throw NoPermissionException("cannot kill process");
		default:
			throw SystemException("cannot kill process");
		}
	}
}


bool ProcessImpl::isRunningImpl(const ProcessHandleImpl& handle)
{
	return handle.isRunning();
}


bool ProcessImpl::isRunningImpl(PIDImpl pid)
{
	// Use waitid with WNOWAIT to check zombie status without reaping.
	// This avoids consuming the waitable state, so a subsequent
	// ProcessHandle::wait() on the same child still works.
	siginfo_t info{};
	int rc = ::waitid(P_PID, pid, &info, WEXITED | WNOHANG | WNOWAIT);
	if (rc == 0 && info.si_pid == pid)
		return false; // exited/zombie, but NOT reaped
	if (rc == 0 && info.si_pid == 0)
		return true; // still running
	// Not our child or error (ECHILD); fall back to kill check
	if (::kill(pid, 0) == 0) return true;
	return errno == EPERM;
}


void ProcessImpl::requestTerminationImpl(PIDImpl pid, int /*options*/)
{
	// SIGINT is a request every process can handle, in a group of its own
	// or not.
	if (::kill(pid, SIGINT) != 0)
	{
		switch (errno)
		{
		case ESRCH:
			throw NotFoundException("cannot terminate process");
		case EPERM:
			throw NoPermissionException("cannot terminate process");
		default:
			throw SystemException("cannot terminate process");
		}
	}
}


} // namespace Poco
