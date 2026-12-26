//
// ProcessRunner.h
//
// Library: Foundation
// Package: Processes
// Module:  ProcessRunner
//
// Definition of the ProcessRunner class.
//
// Copyright (c) 2023, Applied Informatics Software Engineering GmbH.
// Aleph ONE Software Engineering LLC,
// and Contributors.
//
// SPDX-License-Identifier:    BSL-1.0
//


#ifndef Foundation_ProcessRunner_INCLUDED
#define Foundation_ProcessRunner_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Process.h"
#include "Poco/ProcessOptions.h"
#include "Poco/Runnable.h"
#include "Poco/Thread.h"
#include "Poco/Format.h"
#include "Poco/Stopwatch.h"
#include <atomic>
#include <vector>


namespace Poco {


class Foundation_API ProcessRunner: public Poco::Runnable
	/// ProcessRunner is a wrapper class for `Poco::ProcessHandle.
	/// It starts and terminates a process with enabled or disabled (default)
	/// `stdio` pipes, and optionally waits for process PID to be created before
	/// returning control to the caller. The process is spawned from an
	/// internal thread. Starting/stopping the process may block up to
	/// a certain (configurable) period of time.
	///
	/// ProcessRunner can hold and control only one process at a time, which
	/// can be started/stopped multiple times during the ProcessRunner lifetime.
	/// Only one thread at a time may call start() or stop().
{
public:
	using Args = Poco::Process::Args;
	using PID = Poco::ProcessHandle::PID;

	static constexpr int NO_OUT = Poco::PROCESS_CLOSE_STDOUT|Poco::PROCESS_CLOSE_STDERR;
		/// Constant to prevent std out and err from being received from the process.

	ProcessRunner(const std::string& cmd,
		const Args& args,
		const std::string& pidFile = "",
		int options = NO_OUT,
		int timeout = 10, /*seconds*/
		bool startProcess = true,
		const Args& pidArgFmt = pidArgFormat());
		/// Creates the ProcessRunner.
		///
		/// If `pidFile` is not empty, the starting of the process waits
		/// until the pid file has been updated with the new pid, and
		/// the stopping of the process waits until the pid file is gone.
		/// Waiting is terminated after timeout seconds.
		///
		/// If `pidFile` is empty and `pidArgFmt` is not empty, autodetect
		/// of PID file from `args` is attempted; the default PID file
		/// argument format corresponds to the one used by
		/// `Poco::Util::Application`
		///
		/// The `options` are passed to the process, defaulting to
		/// closed stdio output pipes. With PROCESS_NEW_GROUP, stop()
		/// asks a console program on Windows to end with a
		/// CTRL_BREAK_EVENT before it kills it after the timeout.
		///
		/// The `timeout` in seconds determines how long the ProcessRunner
		/// waits for the process to start; if PID file name is provided or
		/// autodetected from arguments, ProcessRunner will wait until the file
		/// exists and contains the process PID or timeout expires (in which
		/// case a TimeoutException is thrown).
		///
		/// If `startProcess` is true, the process is started on object creation.

	~ProcessRunner() override;
		/// Destroys the ProcessRunner.

	[[nodiscard]] PID pid() const;
		/// Returns the process PID.

	[[nodiscard]] const std::string& pidFile() const;
		/// Returns the process PID filename.
		/// Returns empty string when pid filename
		/// is not specified at construction, either
		/// explicitly, or implicitly through
		/// command line argument.

	[[nodiscard]] bool running() const;
		/// Returns true if process is running.

	void start();
		/// Starts the process and waits for it to be fully initialized.
		/// Process initialization completion is indicated by a new pid in
		/// the pid file (if specified at construction, otherwise there
		/// is no waiting for pid).
		/// If pid file is not specified, start() waits only for the
		/// launch, and a process that ends with an error is not
		/// reported here, see error() and result(). This includes a
		/// command that is found, but that execvp() cannot execute
		/// (PROCESS_EXIT_EXEC_FAILED).
		///
		/// Attempting to start a started process results in
		/// Poco::InvalidAccessException being thrown. This includes a
		/// process that has ended by itself: call stop() first. After
		/// any other exception, such as the Poco::RuntimeException for
		/// a process that cannot be created, start() can be called again.

	void stop();
		/// Stops the process.
		///
		/// Calling stop() on a stopped process is a no-op.

	[[nodiscard]] std::string cmdLine() const;
		/// Returns process full command line.

	[[nodiscard]] int result() const;
		/// Returns the return code of the process, or -1 if there is none:
		/// before the first start(), while the process runs, and when no
		/// process was created.

	[[nodiscard]] int runCount() const;
		/// Returns the number of times the process has been executed.

	[[nodiscard]] std::string error() const;
		/// Returns the error message.

private:
#if defined(POCO_OS_FAMILY_WINDOWS)
	// On Windows, 0 is the invalid/error value returned by GetProcessId()
	static constexpr Poco::ProcessHandle::PID INVALID_PID = 0;
#else
	static constexpr Poco::ProcessHandle::PID INVALID_PID = -1;
#endif
	static constexpr int RESULT_UNKNOWN = -1;

	[[nodiscard]] static Args pidArgFormat()
	{
#if defined(POCO_OS_FAMILY_WINDOWS)
		return Args{"-p", "--pidfile=", "/p", "/pidfile="};
#else
		return Args{"-p", "--pidfile="};
#endif
	}

	void run() override;
		/// Starts the process and waits for it to be fully initialized.
		/// Process initialization completion is indicated by new pid in
		/// the pid file. If pid file is not specified, there is no waiting.

	void checkError();
		/// If timeout is exceeded, throws TimeoutException with `msg`
		/// message.

	void checkTimeout(const std::string& msg);
		/// If timeout is exceeded, throws TimeoutException with `msg`
		/// message.

	void checkStatus(const std::string& msg, bool tOut = true);
		/// If there were andy errors during process start/stop,
		/// throws RuntimeException with the error message;
		/// otherwise, if tOut is true and timeout is exceeded, throws
		/// TimeoutException with `msg` message.

	void setError(const std::string& msg);
		/// Sets the error message.

	Poco::Thread _t;
	std::string _cmd;
	Args _args;
	std::atomic<PID> _pid;
	std::string _pidFile;
	int _options;
	int _timeout;
	std::atomic<Poco::ProcessHandle*> _pPH;
	std::atomic<bool> _started;
	std::atomic<bool> _launched; // this run has a process, or had one
	std::atomic<int> _rc;
	std::atomic<int> _runCount;
	Stopwatch _sw;
	std::string _error;
	mutable Poco::FastMutex _mutex;
#if defined(POCO_OS_FAMILY_WINDOWS)
	struct HandleGuard
		/// RAII wrapper for a Windows HANDLE.
		/// Closes the handle on destruction or reset.
	{
		HandleGuard() = default;
		~HandleGuard() { close(); }

		HandleGuard(const HandleGuard&) = delete;
		HandleGuard& operator=(const HandleGuard&) = delete;

		HandleGuard(HandleGuard&& other) noexcept: _handle(other._handle)
		{
			other._handle = nullptr;
		}

		HandleGuard& operator=(HandleGuard&& other) noexcept
		{
			if (this != &other)
			{
				close();
				_handle = other._handle;
				other._handle = nullptr;
			}
			return *this;
		}

		[[nodiscard]] HANDLE handle() const { return _handle; }

		void reset(HANDLE h = nullptr)
		{
			if (h != _handle)
			{
				close();
				_handle = h;
			}
		}

		explicit operator bool() const { return _handle != nullptr; }

	private:
		void close()
		{
			if (_handle != nullptr) CloseHandle(_handle);
			_handle = nullptr;
		}

		HANDLE _handle = nullptr;
	};

	HandleGuard _hJob;
#endif
};


//
// inlines
//

inline const std::string& ProcessRunner::pidFile() const
{
	return _pidFile;
}


inline bool ProcessRunner::running() const
{
	return _pid != INVALID_PID;
}


inline ProcessRunner::PID ProcessRunner::pid() const
{
	return _pid;
}


inline int ProcessRunner::result() const
{
	return _rc;
}


inline int ProcessRunner::runCount() const
{
	return _runCount;
}


inline void ProcessRunner::setError(const std::string& msg)
{
	Poco::FastMutex::ScopedLock l(_mutex);

	_error = Poco::format("ProcessRunner(%s): %s", cmdLine(), msg);
}


inline std::string ProcessRunner::error() const
{
	Poco::FastMutex::ScopedLock l(_mutex);

	return _error;
}


} // namespace Poco


#endif // Foundation_ProcessRunner_INCLUDED
