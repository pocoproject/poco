//
// Process.h
//
// Library: Foundation
// Package: Processes
// Module:  Process
//
// Definition of the Process class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Process_INCLUDED
#define Foundation_Process_INCLUDED


#include "Poco/Foundation.h"


#if defined(POCO_OS_FAMILY_WINDOWS)
#include "Poco/Process_WIN32U.h"
#elif defined(POCO_VXWORKS)
#include "Poco/Process_VX.h"
#elif defined(POCO_OS_FAMILY_UNIX)
#include "Poco/Process_UNIX.h"
#endif


namespace Poco {


class Pipe;


class Foundation_API ProcessHandle
	/// A handle for a process created with Process::launch().
	///
	/// This handle can be used to determine the process ID of
	/// the newly created process and it can be used to wait for
	/// the completion of a process.
{
public:
	using PID = ProcessImpl::PIDImpl;

	ProcessHandle(const ProcessHandle& handle);
		/// Creates a ProcessHandle by copying another one.

	~ProcessHandle();
		/// Destroys the ProcessHandle.

	ProcessHandle& operator = (const ProcessHandle& handle);
		/// Assigns another handle.

	[[nodiscard]] PID id() const;
		/// Returns the process ID.

	int wait() const;
		/// Waits for the process to terminate
		/// and returns the exit code of the process.
		///
		/// The exit code can be asked for again, and by several threads.
		///
		/// On Unix platforms, the exit code is lost if the calling process
		/// ignores SIGCHLD, or collects its children itself, for example
		/// with waitpid(-1, ...). Throws a SystemException then, once the
		/// process has terminated.

	[[nodiscard]] int tryWait() const;
		/// Checks that process is terminated
		/// and returns the exit code of the process.
		/// If the process is still running, returns -1.
		///
		/// Throws a SystemException if the process has terminated
		/// and its exit code is lost, as wait() does.

protected:
	explicit ProcessHandle(ProcessHandleImpl* pImpl);

private:
	ProcessHandleImpl* _pImpl;

	friend class Process;
};


class Foundation_API Process: public ProcessImpl
	/// This class provides methods for working with processes.
	///
	/// On Unix platforms, a launched process starts with the signal mask
	/// of the thread that calls launch(), except that SIGTERM, SIGQUIT and
	/// SIGPIPE, which Poco::Thread blocks in its threads, are not blocked.
{
public:
	using PID = PIDImpl;
	using Args = ArgsImpl;
	using Env = EnvImpl;

	[[nodiscard]] static PID id();
		/// Returns the process ID of the current process.

	static void times(long& userTime, long& kernelTime);
		/// Returns the number of seconds spent by the
		/// current process in user and kernel mode.

	static void timesMicroseconds(Poco::Int64& userTime, Poco::Int64& kernelTime);
		/// Returns the number of microseconds spent by the
		/// current process in user and kernel mode.

	static ProcessHandle launch(const std::string& command, const Args& args, int options = 0);
		/// Creates a new process for the given command and returns
		/// a ProcessHandle of the new process. The given arguments are
		/// passed to the command on the command line.

	static ProcessHandle launch(
		const std::string& command,
		const Args& args,
		const std::string& initialDirectory,
		int options = 0);
		/// Creates a new process for the given command and returns
		/// a ProcessHandle of the new process. The given arguments are
		/// passed to the command on the command line.
		/// The process starts executing in the specified initial directory.

	static ProcessHandle launch(
		const std::string& command,
		const Args& args,
		Pipe* inPipe,
		Pipe* outPipe,
		Pipe* errPipe,
		int options = 0);
		/// Creates a new process for the given command and returns
		/// a ProcessHandle of the new process. The given arguments are
		/// passed to the command on the command line.
		///
		/// If inPipe, outPipe or errPipe is non-null, the corresponding
		/// standard input, standard output or standard error stream
		/// of the launched process is redirected to the Pipe.
		/// PipeInputStream or PipeOutputStream can be used to
		/// send receive data from, or send data to the process.
		///
		/// Note: the same Pipe can be used for both outPipe and errPipe.
		///
		/// After a Pipe has been passed as inPipe, only write operations
		/// are valid. After a Pipe has been passed as outPipe or errPipe,
		/// only read operations are valid.
		///
		/// It is forbidden to pass the same pipe as inPipe and outPipe or errPipe.
		///
		/// Usage example:
		///     Pipe outPipe;
		///     Process::Args args;
		///     ProcessHandle ph(launch("/bin/ps", args, 0, &outPipe, 0));
		///     PipeInputStream istr(outPipe);
		///     ... // read output of ps from istr
		///     int rc = ph.wait();

	static ProcessHandle launch(
		const std::string& command,
		const Args& args,
		const std::string& initialDirectory,
		Pipe* inPipe,
		Pipe* outPipe,
		Pipe* errPipe,
		int options = 0);
		/// Creates a new process for the given command and returns
		/// a ProcessHandle of the new process. The given arguments are
		/// passed to the command on the command line.
		/// The process starts executing in the specified initial directory.
		///
		/// If inPipe, outPipe or errPipe is non-null, the corresponding
		/// standard input, standard output or standard error stream
		/// of the launched process is redirected to the Pipe.
		/// PipeInputStream or PipeOutputStream can be used to
		/// send receive data from, or send data to the process.
		///
		/// Note: the same Pipe can be used for both outPipe and errPipe.
		///
		/// After a Pipe has been passed as inPipe, only write operations
		/// are valid. After a Pipe has been passed as outPipe or errPipe,
		/// only read operations are valid.
		///
		/// It is forbidden to pass the same pipe as inPipe and outPipe or errPipe.
		///
		/// Usage example:
		///     Pipe outPipe;
		///     Process::Args args;
		///     ProcessHandle ph(launch("/bin/ps", args, 0, &outPipe, 0));
		///     PipeInputStream istr(outPipe);
		///     ... // read output of ps from istr
		///     int rc = ph.wait();

	static ProcessHandle launch(
		const std::string& command,
		const Args& args,
		Pipe* inPipe,
		Pipe* outPipe,
		Pipe* errPipe,
		const Env& env,
		int options = 0);
		/// Creates a new process for the given command and returns
		/// a ProcessHandle of the new process. The given arguments are
		/// passed to the command on the command line.
		///
		/// If inPipe, outPipe or errPipe is non-null, the corresponding
		/// standard input, standard output or standard error stream
		/// of the launched process is redirected to the Pipe.
		///
		/// The launched process is given the environment of the calling
		/// process, to which the specified environment variables are added.
		/// A specified variable replaces a variable of the same name.
		/// On QNX, if env is not empty, the launched process is given only
		/// the specified environment variables.
		/// With PROCESS_CLEAR_ENVIRONMENT, it is given only the specified
		/// environment variables.

	static ProcessHandle launch(
		const std::string& command,
		const Args& args,
		const std::string& initialDirectory,
		Pipe* inPipe,
		Pipe* outPipe,
		Pipe* errPipe,
		const Env& env,
		int options = 0);
		/// Creates a new process for the given command and returns
		/// a ProcessHandle of the new process. The given arguments are
		/// passed to the command on the command line.
		/// The process starts executing in the specified initial directory.
		/// If inPipe, outPipe or errPipe is non-null, the corresponding
		/// standard input, standard output or standard error stream
		/// of the launched process is redirected to the Pipe.
		/// The launched process is given the environment of the calling
		/// process, to which the specified environment variables are added.
		/// A specified variable replaces a variable of the same name.
		/// On QNX, if initialDirectory is empty and env is not empty, the
		/// launched process is given only the specified environment variables.
		/// With PROCESS_CLEAR_ENVIRONMENT, it is given only the specified
		/// environment variables.

#if defined(POCO_OS_FAMILY_WINDOWS)
	static ProcessHandle launch(
		const std::string& command,
		const Args& args,
		const std::string& initialDirectory,
		Pipe* inPipe,
		Pipe* outPipe,
		Pipe* errPipe,
		const Env& env,
		int options,
		HANDLE job);
		/// Like the function above, but starts the process in the given job
		/// object: it runs no code before it is in the job, so that every
		/// process it starts is in the job as well, unless the job lets it
		/// break away. A null job is no job.
		///
		/// If the system refuses to put the process into the job, the process
		/// runs outside of it. IsProcessInJob() tells.
		///
		/// Available on Windows only.
#endif

	static int wait(const ProcessHandle& handle);
		/// Waits for the process specified by handle to terminate
		/// and returns the exit code of the process.
		/// See ProcessHandle::wait() for an exit code that is lost.

	[[nodiscard]] static int tryWait(const ProcessHandle& handle);
		/// Checks that process is finished and returns the exit code of the
		/// process. If the process is still running, returns -1.
		/// See ProcessHandle::wait() for an exit code that is lost.

	[[nodiscard]] static bool isRunning(const ProcessHandle& handle);
		/// check if the process specified by handle is running or not
		///
		/// This is preferable on Windows where process IDs
		/// may be reused.

	[[nodiscard]] static bool isRunning(PID pid);
		/// Check if the process specified by given pid is running or not.
		///
		/// Returns false for a PID that is not greater than 0, which
		/// names no single process.

	static void kill(ProcessHandle& handle);
		/// Kills the process specified by handle.
		/// ProcessHandle::wait() then returns the exit code of the process.
		///
		/// This is preferable on Windows where process IDs
		/// may be reused.

	static void kill(PID pid);
		/// Kills the process with the given pid.
		///
		/// Throws an InvalidArgumentException for a PID that is not
		/// greater than 0, which on Unix platforms names a process group
		/// or every process.

	static void requestTermination(PID pid, int options = 0);
		/// Requests termination of the process with the given PID, which
		/// was launched with the given options.
		///
		/// On Unix platforms, this will send a SIGINT to the
		/// process and thus work with arbitrary processes.
		///
		/// On other platforms, a global event flag
		/// will be set. Setting the flag will cause
		/// Util::ServerApplication::waitForTerminationRequest() to
		/// return. Therefore this will only work with applications
		/// based on Util::ServerApplication. For a process launched with
		/// PROCESS_NEW_GROUP on Windows, a CTRL_BREAK_EVENT is sent to its
		/// process group as well, which console programs take as a request
		/// to end; when the calling process has no console, it attaches to
		/// the console of that process for the time it takes to send the
		/// event. As with SIGINT, whether the process ends is for the
		/// process to decide.
		///
		/// Throws an InvalidArgumentException for a PID that is not
		/// greater than 0, which on Unix platforms names a process group
		/// or every process, and on Windows, with PROCESS_NEW_GROUP, would
		/// name every process on the console of the calling process.
};


//
// inlines
//
inline Process::PID Process::id()
{
	return ProcessImpl::idImpl();
}


inline void Process::times(long& userTime, long& kernelTime)
{
	ProcessImpl::timesImpl(userTime, kernelTime);
}


inline void Process::timesMicroseconds(Poco::Int64& userTime, Poco::Int64& kernelTime)
{
	ProcessImpl::timesMicrosecondsImpl(userTime, kernelTime);
}


} // namespace Poco


#endif // Foundation_Process_INCLUDED
