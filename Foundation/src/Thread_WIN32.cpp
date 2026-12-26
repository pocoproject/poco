//
// Thread_WIN32.h
//
// Library: Foundation
// Package: Threading
// Module:  Thread
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Thread_WIN32.h"
#include "Poco/Exception.h"
#include "Poco/ErrorHandler.h"
#include <process.h>
#include <limits>


namespace
{
	/// See <http://msdn.microsoft.com/en-us/library/xcb2z8hs.aspx>
	/// and <http://blogs.msdn.com/b/stevejs/archive/2005/12/19/505815.aspx> for
	/// more information on the code below.

	const DWORD MS_VC_EXCEPTION = 0x406D1388;

	#pragma pack(push,8)
	struct THREADNAME_INFO
	{
		DWORD dwType;     // Must be 0x1000.
		LPCSTR szName;    // Pointer to name (in user addr space).
		DWORD dwThreadID; // Thread ID (-1=caller thread).
		DWORD dwFlags;    // Reserved for future use, must be zero.
	};
	#pragma pack(pop)
	
	void setThreadName(DWORD dwThreadID, const std::string& threadName)
	{
		THREADNAME_INFO info;
		info.dwType     = 0x1000;
		info.szName     = threadName.c_str();
		info.dwThreadID = dwThreadID;
		info.dwFlags    = 0;

#if !defined(POCO_COMPILER_MINGW)
		__try
		{
			RaiseException(MS_VC_EXCEPTION, 0, sizeof(info)/sizeof(ULONG_PTR), reinterpret_cast<ULONG_PTR*>(&info));
		}
		__except (EXCEPTION_CONTINUE_EXECUTION)
		{
		}
#endif
	}
}


namespace Poco {


ThreadImpl::CurrentThreadHolder ThreadImpl::_currentThreadHolder;


ThreadImpl::ThreadImpl() = default;


ThreadImpl::~ThreadImpl()
{
	if (_thread != nullptr) CloseHandle(_thread);
}


void ThreadImpl::setNameImpl(const std::string& threadName)
{
	std::string realName = threadName;
	if (threadName.size() > POCO_MAX_THREAD_NAME_LEN)
	{
		int half = (POCO_MAX_THREAD_NAME_LEN - 1) / 2;
		std::string truncName(threadName, 0, half);
		truncName.append("~");
		truncName.append(threadName, threadName.size() - half);
		realName = truncName;
	}

	if (realName != _name)
	{
		_name = realName;
	}
}


std::string ThreadImpl::getNameImpl() const
{
	return _name;
}

std::string ThreadImpl::getOSThreadNameImpl()
{
	// return fake thread name
	return isRunningImpl() ? _name : "";
}


void ThreadImpl::setPriorityImpl(int prio)
{
	if (prio != _prio)
	{
		if (_thread != nullptr)
		{
			if (SetThreadPriority(_thread, prio) == 0)
				throw SystemException("cannot set thread priority");
		}
		_prio = prio;
	}
}


void ThreadImpl::setOSPriorityImpl(int prio, int /* policy */)
{
	setPriorityImpl(prio);
}


void ThreadImpl::startImpl(SharedPtr<Runnable> pTarget)
{
	if (isRunningImpl())
		throw SystemException("thread already running");

	_pRunnableTarget = pTarget;
	createImpl(runnableEntry, this);
}


void ThreadImpl::createImpl(Entry ent, void* pData)
{
	const bool applyPriority = _prio != PRIO_NORMAL_IMPL;
#if defined(_DLL)
	_thread = CreateThread(nullptr, _stackSize, ent, pData, applyPriority ? CREATE_SUSPENDED : 0, &_threadId);
#else
	unsigned threadId;
	_thread = reinterpret_cast<HANDLE>(
		_beginthreadex(nullptr, _stackSize, ent, this, applyPriority ? CREATE_SUSPENDED : 0, &threadId));
	_threadId = static_cast<DWORD>(threadId);
#endif
	if (_thread == nullptr)
		throw SystemException("cannot create thread");
	if (applyPriority)
	{
		const bool prioritySet = SetThreadPriority(_thread, _prio) != 0;
		// Without a target the thread returns at once.
		if (!prioritySet) _pRunnableTarget = nullptr;
		if (ResumeThread(_thread) == static_cast<DWORD>(-1))
		{
			// The thread stays suspended and never runs.
			_pRunnableTarget = nullptr;
			threadCleanup();
			throw SystemException("cannot resume thread");
		}
		if (!prioritySet)
		{
			joinImpl();
			throw SystemException("cannot set thread priority");
		}
	}
}


void ThreadImpl::joinImpl()
{
	if (_thread == nullptr) return;

	switch (WaitForSingleObject(_thread, INFINITE))
	{
	case WAIT_OBJECT_0:
		threadCleanup();
		return;
	default:
		throw SystemException("cannot join thread");
	}
}


bool ThreadImpl::joinImpl(long milliseconds)
{
	if (_thread == nullptr) return true;

	switch (WaitForSingleObject(_thread, milliseconds + 1))
	{
	case WAIT_TIMEOUT:
		return false;
	case WAIT_OBJECT_0:
		threadCleanup();
		return true;
	default:
		throw SystemException("cannot join thread");
	}
}


bool ThreadImpl::isRunningImpl() const
{
	if (_thread != nullptr)
	{
		DWORD ec = 0;
		return GetExitCodeThread(_thread, &ec) && ec == STILL_ACTIVE;
	}
	return false;
}


void ThreadImpl::threadCleanup()
{
	if (_thread == nullptr) return;
	if (CloseHandle(_thread)) _thread = nullptr;
}


ThreadImpl* ThreadImpl::currentImpl()
{
	return _currentThreadHolder.get();
}


ThreadImpl::TIDImpl ThreadImpl::currentTidImpl()
{
	return GetCurrentThreadId();
}

long ThreadImpl::currentOsTidImpl()
{
	return GetCurrentThreadId();
}


namespace
{
	// SetThreadDescription/GetThreadDescription require Windows 10 version 1607+
	// Use dynamic loading for compatibility with older Windows versions
	using SetThreadDescriptionFunc = HRESULT (WINAPI *)(HANDLE, PCWSTR);
	using GetThreadDescriptionFunc = HRESULT (WINAPI *)(HANDLE, PWSTR*);

	SetThreadDescriptionFunc getSetThreadDescriptionFunc()
	{
		static SetThreadDescriptionFunc func = reinterpret_cast<SetThreadDescriptionFunc>(
			GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "SetThreadDescription"));
		return func;
	}

	GetThreadDescriptionFunc getGetThreadDescriptionFunc()
	{
		static GetThreadDescriptionFunc func = reinterpret_cast<GetThreadDescriptionFunc>(
			GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetThreadDescription"));
		return func;
	}
}


void ThreadImpl::setCurrentNameImpl(const std::string& threadName)
{
	// Try modern API first (Windows 10 1607+)
	auto setDesc = getSetThreadDescriptionFunc();
	if (setDesc != nullptr)
	{
		int wideLen = MultiByteToWideChar(CP_UTF8, 0, threadName.c_str(), -1, nullptr, 0);
		if (wideLen > 0)
		{
			std::wstring wname(wideLen, L'\0');
			MultiByteToWideChar(CP_UTF8, 0, threadName.c_str(), -1, &wname[0], wideLen);
			if (SUCCEEDED(setDesc(GetCurrentThread(), wname.c_str())))
				return;
		}
	}

	// Fall back to legacy exception method for older Windows/debuggers
	setThreadName(static_cast<DWORD>(-1), threadName);
}


std::string ThreadImpl::getCurrentNameImpl()
{
	auto getDesc = getGetThreadDescriptionFunc();
	if (getDesc == nullptr) return std::string();

	PWSTR data = nullptr;
	HRESULT hr = getDesc(GetCurrentThread(), &data);
	if (SUCCEEDED(hr) && data != nullptr)
	{
		std::string result;
		int convSize = WideCharToMultiByte(CP_UTF8, 0, data, -1, nullptr, 0, nullptr, nullptr);
		if (convSize > 0)
		{
			result.resize(convSize);
			WideCharToMultiByte(CP_UTF8, 0, data, -1, &result[0], convSize, nullptr, nullptr);
			// Remove null terminator from string
			if (!result.empty() && result.back() == '\0')
				result.pop_back();
		}
		LocalFree(data);
		return result;
	}
	return std::string();
}


bool ThreadImpl::setAffinityImpl(int affinity)
{
	HANDLE hProcess = GetCurrentProcess();
	DWORD_PTR procMask = 0, sysMask = 0;
	if (GetProcessAffinityMask(hProcess, &procMask, &sysMask))
	{
		HANDLE hThread = GetCurrentThread();
		DWORD_PTR threadMask = 0;
		threadMask |= 1ULL << affinity;

		// thread and process affinities must match
		if (!(threadMask & procMask)) return false;

		if (SetThreadAffinityMask(hThread, threadMask))
			return true;
	}
	return false;
}


int ThreadImpl::getAffinityImpl() const
{
	// bit ugly, but there's no explicit API for this
	// https://stackoverflow.com/a/6601917/205386
	HANDLE hThread = GetCurrentThread();
	DWORD_PTR mask = 1;
	DWORD_PTR old = 0;

	// try every CPU one by one until one works or none are left
	while (mask)
	{
		old = SetThreadAffinityMask(hThread, mask);
		if (old)
		{	// this one worked
			SetThreadAffinityMask(hThread, old); // restore original
			if (old > std::numeric_limits<int>::max()) return -1;
			return static_cast<int>(old);
		}
		else
		{
			if (GetLastError() != ERROR_INVALID_PARAMETER)
				return -1;
		}
		mask <<= 1;
	}
	return -1;
}


#if defined(_DLL)
DWORD WINAPI ThreadImpl::runnableEntry(LPVOID pThread)
#else
unsigned __stdcall ThreadImpl::runnableEntry(void* pThread)
#endif
{
	auto * pThreadImpl = reinterpret_cast<ThreadImpl*>(pThread);
	_currentThreadHolder.set(pThreadImpl);
	setThreadName(-1, pThreadImpl->_name);
	if (pThreadImpl->_pRunnableTarget.isNull()) return 0;
	try
	{
		reinterpret_cast<ThreadImpl*>(pThread)->_pRunnableTarget->run();
	}
	catch (Exception& exc)
	{
		ErrorHandler::handle(exc);
	}
	catch (std::exception& exc)
	{
		ErrorHandler::handle(exc);
	}
	catch (...)
	{
		ErrorHandler::handle();
	}
	return 0;
}


} // namespace Poco
