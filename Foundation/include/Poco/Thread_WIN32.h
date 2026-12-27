//
// Thread_WIN32.h
//
// Library: Foundation
// Package: Threading
// Module:  Thread
//
// Definition of the ThreadImpl class for WIN32.
//
// Copyright (c) 2004-2009, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Thread_WIN32_INCLUDED
#define Foundation_Thread_WIN32_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Runnable.h"
#include "Poco/SharedPtr.h"
#include "Poco/UnWindows.h"


namespace Poco {


class Foundation_API ThreadImpl
{
public:
	using TIDImpl = DWORD;
	using Callable = void (*)(void*);

#if defined(_DLL)
	using Entry = DWORD (WINAPI *)(LPVOID);
#else
	using Entry = unsigned (__stdcall *)(void*);
#endif

	enum Priority
	{
		PRIO_LOWEST_IMPL  = THREAD_PRIORITY_LOWEST,
		PRIO_LOW_IMPL     = THREAD_PRIORITY_BELOW_NORMAL,
		PRIO_NORMAL_IMPL  = THREAD_PRIORITY_NORMAL,
		PRIO_HIGH_IMPL    = THREAD_PRIORITY_ABOVE_NORMAL,
		PRIO_HIGHEST_IMPL = THREAD_PRIORITY_HIGHEST
	};

	enum Policy
	{
		POLICY_DEFAULT_IMPL = 0
	};

	ThreadImpl();
	~ThreadImpl();

	[[nodiscard]] TIDImpl tidImpl() const;
	void setNameImpl(const std::string& threadName);
	[[nodiscard]] std::string getNameImpl() const;
	[[nodiscard]] std::string getOSThreadNameImpl();
		/// Returns the thread's name, expressed as an operating system
		/// specific name value. Return empty string if thread is not running.
		/// For test used only.
	void setPriorityImpl(int prio);
	[[nodiscard]] int getPriorityImpl() const;
	void setOSPriorityImpl(int prio, int policy = 0);
	[[nodiscard]] int getOSPriorityImpl() const;
	[[nodiscard]] static int getMinOSPriorityImpl(int policy);
	[[nodiscard]] static int getMaxOSPriorityImpl(int policy);
	void setStackSizeImpl(int size);
	[[nodiscard]] int getStackSizeImpl() const;
	void startImpl(SharedPtr<Runnable> pTarget);
	void joinImpl();
	bool joinImpl(long milliseconds);
	[[nodiscard]] bool isRunningImpl() const;
	static void yieldImpl();
	[[nodiscard]] static ThreadImpl* currentImpl();
	[[nodiscard]] static TIDImpl currentTidImpl();
	[[nodiscard]] static long currentOsTidImpl();
	static void setCurrentNameImpl(const std::string& name);
	[[nodiscard]] static std::string getCurrentNameImpl();
	bool setAffinityImpl(int);
	[[nodiscard]] int getAffinityImpl() const;

protected:
#if defined(_DLL)
	[[nodiscard]] static DWORD WINAPI runnableEntry(LPVOID pThread);
#else
	[[nodiscard]] static unsigned int __stdcall runnableEntry(void* pThread);
#endif

	void createImpl(Entry ent, void* pData);
	void threadCleanup();

private:
	class CurrentThreadHolder
	{
	public:
		CurrentThreadHolder(): _slot(TlsAlloc())
		{
			if (_slot == TLS_OUT_OF_INDEXES)
				throw SystemException("cannot allocate thread context key");
		}
		~CurrentThreadHolder()
		{
			TlsFree(_slot);
		}
		[[nodiscard]] ThreadImpl* get() const
		{
			return reinterpret_cast<ThreadImpl*>(TlsGetValue(_slot));
		}
		void set(ThreadImpl* pThread)
		{
			TlsSetValue(_slot, pThread);
		}

	private:
		DWORD _slot;
	};

	SharedPtr<Runnable> _pRunnableTarget;
	HANDLE _thread = nullptr;
	DWORD _threadId = 0;
	int _prio = PRIO_NORMAL_IMPL;
	int _stackSize = POCO_THREAD_STACK_SIZE;
	std::string _name;

	static CurrentThreadHolder _currentThreadHolder;
};


//
// inlines
//
inline int ThreadImpl::getPriorityImpl() const
{
	return _prio;
}


inline int ThreadImpl::getOSPriorityImpl() const
{
	return _prio;
}


inline int ThreadImpl::getMinOSPriorityImpl(int /* policy */)
{
	return PRIO_LOWEST_IMPL;
}


inline int ThreadImpl::getMaxOSPriorityImpl(int /* policy */)
{
	return PRIO_HIGHEST_IMPL;
}


inline void ThreadImpl::yieldImpl()
{
	Sleep(0);
}


inline void ThreadImpl::setStackSizeImpl(int size)
{
	_stackSize = size;
}


inline int ThreadImpl::getStackSizeImpl() const
{
	return _stackSize;
}


inline ThreadImpl::TIDImpl ThreadImpl::tidImpl() const
{
	return _threadId;
}


} // namespace Poco


#endif // Foundation_Thread_WIN32_INCLUDED
