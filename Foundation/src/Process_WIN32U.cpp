//
// Process_WIN32U.cpp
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
#include "Poco/Process_WIN32U.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "Poco/NamedEvent.h"
#include "Poco/UnicodeConverter.h"
#include "Poco/Pipe.h"
#include "Poco/File.h"
#include "Poco/Path.h"
#include "Poco/String.h"
#include "Poco/Ascii.h"
#include "Poco/Mutex.h"
#include <algorithm>
#include <cwchar>
#include <memory>


namespace
{
	Poco::FastMutex consoleMutex;
		// The calling process attaches to the console of one child at a time,
		// and not while it creates a child: a child created meanwhile would
		// inherit that console and the standard handles it brings.

	bool hasConsole()
		/// Whether the calling process is attached to a console, with a
		/// window or without one.
	{
		DWORD pid = 0;
		return GetConsoleProcessList(&pid, 1) > 0;
	}

	void sendBreak(DWORD group)
		/// Sends a CTRL_BREAK_EVENT to a child that was created in a process
		/// group of its own: on the console of the calling process, which
		/// the child shares, or, when the calling process has no console,
		/// on the console of the child, to which the calling process attaches
		/// for that moment. The calling process is not in the group of the
		/// child, so the event does not reach it. Attaching to a console can
		/// replace the standard handles of the calling process and detaching
		/// does not restore them, so they are restored here.
	{
		Poco::FastMutex::ScopedLock lock(consoleMutex);
		if (hasConsole())
		{
			GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, group);
		}
		else
		{
			const HANDLE stdInput = GetStdHandle(STD_INPUT_HANDLE);
			const HANDLE stdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
			const HANDLE stdError = GetStdHandle(STD_ERROR_HANDLE);
			if (AttachConsole(group))
			{
				GenerateConsoleCtrlEvent(CTRL_BREAK_EVENT, group);
				FreeConsole();
				SetStdHandle(STD_INPUT_HANDLE, stdInput);
				SetStdHandle(STD_OUTPUT_HANDLE, stdOutput);
				SetStdHandle(STD_ERROR_HANDLE, stdError);
			}
		}
	}

	struct EnvNameLess
		/// Orders the names of environment variables as Windows compares
		/// them: by code unit, without regard to case.
	{
		[[nodiscard]] bool operator () (const std::wstring& name1, const std::wstring& name2) const
		{
			return CompareStringOrdinal(name1.c_str(), static_cast<int>(name1.size()), name2.c_str(), static_cast<int>(name2.size()), TRUE) == CSTR_LESS_THAN;
		}
	};

	std::vector<wchar_t> getUnicodeEnvironmentVariablesBuffer(const Poco::Process::Env& env, bool clearEnvironment)
		/// Returns the environment of the calling process, in which the
		/// variables in env are added or replace those of the same name,
		/// as an environment block for CreateProcessW(). If clearEnvironment
		/// is true, the block holds only the variables in env.
	{
		std::map<std::wstring, std::wstring, EnvNameLess> vars;
		if (!clearEnvironment)
		{
			const std::unique_ptr<wchar_t, decltype(&FreeEnvironmentStringsW)> parentEnv(GetEnvironmentStringsW(), &FreeEnvironmentStringsW);
			if (parentEnv == nullptr) throw Poco::SystemException("Cannot get the environment of the process");
			for (const wchar_t* p = parentEnv.get(); *p; p += std::wcslen(p) + 1)
			{
				// The names of the variables that hold the current directory of each drive start with '='.
				const wchar_t* pSep = std::wcschr(p + 1, L'=');
				if (pSep != nullptr) vars.emplace(std::wstring(p, pSep), std::wstring(pSep + 1));
			}
		}

		for (const auto& [name, value]: env)
		{
			std::wstring uname;
			Poco::UnicodeConverter::convert(name, uname);
			std::wstring uvalue;
			Poco::UnicodeConverter::convert(value, uvalue);
			// The variable keeps the name as the caller wrote it.
			vars.erase(uname);
			vars.emplace(std::move(uname), std::move(uvalue));
		}

		std::vector<wchar_t> envbuf;
		for (const auto& [name, value]: vars)
		{
			envbuf.insert(envbuf.end(), name.begin(), name.end());
			envbuf.push_back(L'=');
			envbuf.insert(envbuf.end(), value.begin(), value.end());
			envbuf.push_back(L'\0');
		}
		envbuf.push_back(L'\0');

		return envbuf;
	}
}


namespace Poco {


//
// ProcessHandleImpl
//
ProcessHandleImpl::ProcessHandleImpl(HANDLE hProcess, UInt32 pid) :
	_hProcess(hProcess),
	_pid(pid)
{
}


ProcessHandleImpl::~ProcessHandleImpl()
{
	closeHandle();
}


void ProcessHandleImpl::closeHandle()
{
	if (_hProcess != nullptr)
	{
		CloseHandle(_hProcess);
		_hProcess = nullptr;
	}
}


UInt32 ProcessHandleImpl::id() const
{
	return _pid;
}


HANDLE ProcessHandleImpl::process() const
{
	return _hProcess;
}


int ProcessHandleImpl::wait() const
{
	DWORD rc = WaitForSingleObject(_hProcess, INFINITE);
	if (rc != WAIT_OBJECT_0)
		throw SystemException("Wait failed for process", NumberFormatter::format(_pid));

	DWORD exitCode;
	if (GetExitCodeProcess(_hProcess, &exitCode) == 0)
		throw SystemException("Cannot get exit code for process", NumberFormatter::format(_pid));

	return exitCode;
}


int ProcessHandleImpl::tryWait() const
{
	return WaitForSingleObject(_hProcess, 0) == WAIT_TIMEOUT ? -1 : wait();
}


//
// ProcessImpl
//
ProcessImpl::PIDImpl ProcessImpl::idImpl()
{
	return GetCurrentProcessId();
}


void ProcessImpl::timesImpl(long& userTime, long& kernelTime)
{
	FILETIME ftCreation;
	FILETIME ftExit;
	FILETIME ftKernel;
	FILETIME ftUser;

	if (GetProcessTimes(GetCurrentProcess(), &ftCreation, &ftExit, &ftKernel, &ftUser) != 0)
	{
		ULARGE_INTEGER time;
		time.LowPart = ftKernel.dwLowDateTime;
		time.HighPart = ftKernel.dwHighDateTime;
		kernelTime = static_cast<long>(time.QuadPart / 10000000L);
		time.LowPart = ftUser.dwLowDateTime;
		time.HighPart = ftUser.dwHighDateTime;
		userTime = static_cast<long>(time.QuadPart / 10000000L);
	}
	else
	{
		userTime = kernelTime = -1;
	}
}


void ProcessImpl::timesMicrosecondsImpl(Poco::Int64& userTime, Poco::Int64& kernelTime)
{
	FILETIME ftCreation;
	FILETIME ftExit;
	FILETIME ftKernel;
	FILETIME ftUser;

	if (GetProcessTimes(GetCurrentProcess(), &ftCreation, &ftExit, &ftKernel, &ftUser) != 0)
	{
		ULARGE_INTEGER time;
		time.LowPart = ftKernel.dwLowDateTime;
		time.HighPart = ftKernel.dwHighDateTime;
		kernelTime = static_cast<Poco::Int64>(time.QuadPart/10);
		time.LowPart = ftUser.dwLowDateTime;
		time.HighPart = ftUser.dwHighDateTime;
		userTime = static_cast<Poco::Int64>(time.QuadPart/10);
	}
	else
	{
		userTime = kernelTime = -1;
	}
}


bool ProcessImpl::mustEscapeArg(const std::string& arg)
{
	// The argument is quoted whenever it would not arrive whole otherwise:
	// an empty argument disappears from the command line, white space
	// separates arguments, and the child's parser removes a double quote
	// and treats a preceding backslash as an escape.
	if (arg.empty()) return true;

	return std::ranges::any_of(arg, [](char c)
	{
		return Poco::Ascii::isSpace(c) || c == '"';
	});
}


// Based on code from https://blogs.msdn.microsoft.com/twistylittlepassagesallalike/2011/04/23/everyone-quotes-command-line-arguments-the-wrong-way/
std::string ProcessImpl::escapeArg(const std::string& arg)
{
	if (mustEscapeArg(arg))
	{
		std::string quotedArg("\"");
		for (std::string::const_iterator it = arg.begin(); ; ++it)
		{
			unsigned backslashCount = 0;
			while (it != arg.end() && '\\' == *it)
			{
				++it;
				++backslashCount;
			}

			if (it == arg.end())
			{
				quotedArg.append(2 * backslashCount, '\\');
				break;
			}
			else if ('"' == *it)
			{
				quotedArg.append(2 * backslashCount + 1, '\\');
				quotedArg.push_back('"');
			}
			else
			{
				quotedArg.append(backslashCount, '\\');
				quotedArg.push_back(*it);
			}
		}
		quotedArg.push_back('"');
		return quotedArg;
	}
	else return arg;
}


ProcessHandleImpl* ProcessImpl::launchImpl(const std::string& command, const ArgsImpl& args, const std::string& initialDirectory, Pipe* inPipe, Pipe* outPipe, Pipe* errPipe, const EnvImpl& env, int options, HANDLE job)
{
	std::string commandLine = escapeArg(command);
	for (const auto& a: args)
	{
		commandLine.append(" ");
		commandLine.append(escapeArg(a));
	}

	std::wstring ucommandLine;
	UnicodeConverter::toUTF16(commandLine, ucommandLine);

	const wchar_t* applicationName = nullptr;
	std::wstring uapplicationName;
	if (command.size() > MAX_PATH)
	{
		Poco::Path p(command);
		if (p.isAbsolute())
		{
			UnicodeConverter::toUTF16(command, uapplicationName);
			if (p.getExtension().empty()) uapplicationName += L".EXE";
			applicationName = uapplicationName.c_str();
		}
	}

	// The environment block is built before the standard handles are
	// duplicated: building it can throw.
	const wchar_t* pEnv = nullptr;
	std::vector<wchar_t> envChars;
	const bool clearEnvironment = (options & PROCESS_CLEAR_ENVIRONMENT) != 0;
	if (!env.empty() || clearEnvironment)
	{
		envChars = getUnicodeEnvironmentVariablesBuffer(env, clearEnvironment);
		// An empty block ends in two terminators, as one with variables does.
		if (env.empty()) envChars.push_back(L'\0');
		pEnv = envChars.data();
	}

	STARTUPINFOW startupInfo;
	GetStartupInfoW(&startupInfo); // take defaults from current process
	startupInfo.cb = sizeof(STARTUPINFOW);
	startupInfo.lpReserved = nullptr;
	startupInfo.lpDesktop = nullptr;
	startupInfo.lpTitle = nullptr;
	startupInfo.dwFlags = STARTF_FORCEOFFFEEDBACK;
	startupInfo.cbReserved2 = 0;
	startupInfo.lpReserved2 = nullptr;

	// A termination request may attach to the console of a child for a moment
	// (sendBreak()): the standard handles and the console are read, and the
	// child is created, before or after that moment.
	Poco::FastMutex::ScopedLock lock(consoleMutex);

	HANDLE hProc = GetCurrentProcess();
	bool mustInheritHandles = false;
	if (inPipe != nullptr)
	{
		DuplicateHandle(hProc, inPipe->readHandle(), hProc, &startupInfo.hStdInput, 0, TRUE, DUPLICATE_SAME_ACCESS);
		mustInheritHandles = true;
		inPipe->close(Pipe::CLOSE_READ);
	}
	else if (GetStdHandle(STD_INPUT_HANDLE) != nullptr)
	{
		DuplicateHandle(hProc, GetStdHandle(STD_INPUT_HANDLE), hProc, &startupInfo.hStdInput, 0, TRUE, DUPLICATE_SAME_ACCESS);
		mustInheritHandles = true;
	}
	else
	{
		startupInfo.hStdInput = nullptr;
	}
	if (options & PROCESS_CLOSE_STDIN)
	{
		if (startupInfo.hStdInput != nullptr) CloseHandle(startupInfo.hStdInput);
		startupInfo.hStdInput = nullptr;
	}

	// outPipe may be the same as errPipe, so we duplicate first and close later.
	if (outPipe != nullptr)
	{
		DuplicateHandle(hProc, outPipe->writeHandle(), hProc, &startupInfo.hStdOutput, 0, TRUE, DUPLICATE_SAME_ACCESS);
		mustInheritHandles = true;
	}
	else if (GetStdHandle(STD_OUTPUT_HANDLE) != nullptr)
	{
		DuplicateHandle(hProc, GetStdHandle(STD_OUTPUT_HANDLE), hProc, &startupInfo.hStdOutput, 0, TRUE, DUPLICATE_SAME_ACCESS);
		mustInheritHandles = true;
	}
	else
	{
		startupInfo.hStdOutput = nullptr;
	}
	if (errPipe != nullptr)
	{
		DuplicateHandle(hProc, errPipe->writeHandle(), hProc, &startupInfo.hStdError, 0, TRUE, DUPLICATE_SAME_ACCESS);
		mustInheritHandles = true;
	}
	else if (GetStdHandle(STD_ERROR_HANDLE) != nullptr)
	{
		DuplicateHandle(hProc, GetStdHandle(STD_ERROR_HANDLE), hProc, &startupInfo.hStdError, 0, TRUE, DUPLICATE_SAME_ACCESS);
		mustInheritHandles = true;
	}
	else
	{
		startupInfo.hStdError = nullptr;
	}
	if (outPipe != nullptr) outPipe->close(Pipe::CLOSE_WRITE);
	if (options & PROCESS_CLOSE_STDOUT)
	{
		if (startupInfo.hStdOutput != nullptr) CloseHandle(startupInfo.hStdOutput);
		startupInfo.hStdOutput = nullptr;
	}
	if (errPipe != nullptr) errPipe->close(Pipe::CLOSE_WRITE);
	if (options & PROCESS_CLOSE_STDERR)
	{
		if (startupInfo.hStdError != nullptr) CloseHandle(startupInfo.hStdError);
		startupInfo.hStdError = nullptr;
	}

	if (mustInheritHandles)
	{
		startupInfo.dwFlags |= STARTF_USESTDHANDLES;
	}

	std::wstring uinitialDirectory;
	UnicodeConverter::toUTF16(initialDirectory, uinitialDirectory);
	const wchar_t* workingDirectory = uinitialDirectory.empty() ? nullptr : uinitialDirectory.c_str();

	PROCESS_INFORMATION processInfo;
	DWORD creationFlags = GetConsoleWindow() != nullptr ? 0 : CREATE_NO_WINDOW;
	if (options & PROCESS_NEW_GROUP)
	{
		// A console control event reaches a process on the same console:
		// the child shares the console of the parent where the parent has
		// one, and has a console of its own, without a window, otherwise.
		creationFlags = CREATE_NEW_PROCESS_GROUP | (hasConsole() ? 0 : CREATE_NO_WINDOW);
	}
	if (pEnv != nullptr) creationFlags |= CREATE_UNICODE_ENVIRONMENT;
	if (job != nullptr) creationFlags |= CREATE_SUSPENDED;
	BOOL rc = CreateProcessW(
		applicationName,
		const_cast<wchar_t*>(ucommandLine.c_str()),
		nullptr, // processAttributes
		nullptr, // threadAttributes
		mustInheritHandles,
		creationFlags,
		const_cast<wchar_t*>(pEnv),
		workingDirectory,
		&startupInfo,
		&processInfo
	);
	if (startupInfo.hStdInput != nullptr) CloseHandle(startupInfo.hStdInput);
	if (startupInfo.hStdOutput != nullptr) CloseHandle(startupInfo.hStdOutput);
	if (startupInfo.hStdError != nullptr) CloseHandle(startupInfo.hStdError);
	if (rc)
	{
		if (job != nullptr)
		{
			// The process begins to run only in the job, so that it cannot
			// start another one outside of it.
			AssignProcessToJobObject(job, processInfo.hProcess);
			ResumeThread(processInfo.hThread);
		}
		CloseHandle(processInfo.hThread);
		return new ProcessHandleImpl(processInfo.hProcess, processInfo.dwProcessId);
	}
	else throw SystemException("Cannot launch process", command);
}


void ProcessImpl::killImpl(ProcessHandleImpl& handle)
{
	if (handle.process() != nullptr)
	{
		// TerminateProcess() fails for a process that has ended or is ending,
		// which, as on POSIX before wait(), is not an error.
		// The handle of an ended process is signalled, while its exit code
		// can be STILL_ACTIVE (259); the exit code tells one that is ending.
		DWORD exitCode = 0;
		if (TerminateProcess(handle.process(), 0) == 0
			&& WaitForSingleObject(handle.process(), 0) != WAIT_OBJECT_0
			&& (GetExitCodeProcess(handle.process(), &exitCode) == 0 || exitCode == STILL_ACTIVE))
		{
			throw SystemException("cannot kill process");
		}
	}
}

void ProcessImpl::killImpl(PIDImpl pid)
{
	HANDLE hProc = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
	if (hProc != nullptr)
	{
		if (TerminateProcess(hProc, 0) == 0)
		{
			CloseHandle(hProc);
			throw SystemException("cannot kill process");
		}
		CloseHandle(hProc);
	}
	else
	{
		switch (GetLastError())
		{
		case ERROR_ACCESS_DENIED:
			throw NoPermissionException("cannot kill process");
		case ERROR_NOT_FOUND:
			throw NotFoundException("cannot kill process");
		case ERROR_INVALID_PARAMETER:
			throw NotFoundException("cannot kill process");
		default:
			throw SystemException("cannot kill process");
		}
	}
}


bool ProcessImpl::isRunningImpl(const ProcessHandleImpl& handle)
{
	// The exit code does not tell: a process can end with STILL_ACTIVE (259).
	return WaitForSingleObject(handle.process(), 0) == WAIT_TIMEOUT;
}


bool ProcessImpl::isRunningImpl(PIDImpl pid)
{
	HANDLE hProc = OpenProcess(SYNCHRONIZE, FALSE, pid);
	bool result = false;
	if (hProc != nullptr)
	{
		result = WaitForSingleObject(hProc, 0) == WAIT_TIMEOUT;
		CloseHandle(hProc);
	}
	return result;
}


void ProcessImpl::requestTerminationImpl(PIDImpl pid, int options)
{
	if (options & PROCESS_NEW_GROUP) sendBreak(pid);
	NamedEvent ev(terminationEventName(pid));
	ev.set();
}


std::string ProcessImpl::terminationEventName(PIDImpl pid)
{
	std::string evName("POCOTRM");
	NumberFormatter::appendHex(evName, pid, 8);
	return evName;
}


} // namespace Poco
