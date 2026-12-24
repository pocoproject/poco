//
// Thread_VX.h
//
// Library: Foundation
// Package: Threading
// Module:  Thread
//
// Definition of the ThreadImpl class for VxWorks tasks.
//
// Copyright (c) 2004-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_Thread_VX_INCLUDED
#define Foundation_Thread_VX_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/Runnable.h"
#include "Poco/Event.h"
#include "Poco/RefCountedObject.h"
#include "Poco/AutoPtr.h"
#include <taskLib.h>
#include <taskVarLib.h>


namespace Poco {


class Foundation_API ThreadImpl
{
public:
	using TIDImpl = int;
	using Callable = void (*)(void*);

	enum Priority
	{
		PRIO_LOWEST_IMPL,
		PRIO_LOW_IMPL,
		PRIO_NORMAL_IMPL,
		PRIO_HIGH_IMPL,
		PRIO_HIGHEST_IMPL
	};

	enum Policy
	{
		POLICY_DEFAULT_IMPL = 0
	};

	enum
	{
		DEFAULT_THREAD_STACK_SIZE = 65536
	};

	struct CallbackData: public RefCountedObject
	{
		CallbackData(): callback(nullptr), pData(nullptr)
		{
		}

		Callable  callback;
		void*     pData;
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
	void startImpl(Runnable& target);
	void startImpl(Callable target, void* pData = nullptr);

	void joinImpl();
	bool joinImpl(long milliseconds);
	[[nodiscard]] bool isRunningImpl() const;
	static void yieldImpl();
	[[nodiscard]] static ThreadImpl* currentImpl();
	[[nodiscard]] static TIDImpl currentTidImpl();
	[[nodiscard]] static long currentOsTidImpl();
	bool setAffinityImpl(int coreID);
	[[nodiscard]] int getAffinityImpl() const;

protected:
	static void runnableEntry(void* pThread, int, int, int, int, int, int, int, int, int);
	static void callableEntry(void* pThread, int, int, int, int, int, int, int, int, int);
	[[nodiscard]] static int mapPrio(int prio);
	[[nodiscard]] static int reverseMapPrio(int osPrio);

	struct ThreadData: public RefCountedObject
	{
		ThreadData():
			pRunnableTarget(nullptr),
			pCallbackTarget(nullptr),
			task(0),
			prio(PRIO_NORMAL_IMPL),
			osPrio(127),
			done(false),
			stackSize(POCO_THREAD_STACK_SIZE)
		{
		}

		Runnable* pRunnableTarget;
		AutoPtr<CallbackData> pCallbackTarget;
		int               task;
		int               prio;
		int               osPrio;
		Event             done;
		int               stackSize;
		std::string       name;
	};

private:
	AutoPtr<ThreadData> _pData;
	static ThreadImpl* _pCurrent;
};


//
// inlines
//
inline int ThreadImpl::getPriorityImpl() const
{
	return _pData->prio;
}


inline int ThreadImpl::getOSPriorityImpl() const
{
	return _pData->osPrio;
}


inline bool ThreadImpl::isRunningImpl() const
{
	return _pData->pRunnableTarget != nullptr ||
		(_pData->pCallbackTarget.get() != nullptr && _pData->pCallbackTarget->callback != nullptr);
}


inline void ThreadImpl::yieldImpl()
{
	taskDelay(0);
}


inline int ThreadImpl::getStackSizeImpl() const
{
	return _pData->stackSize;
}


inline ThreadImpl::TIDImpl ThreadImpl::tidImpl() const
{
	return _pData->task;
}


inline bool ThreadImpl::setAffinityImpl(int)
{
	return false;
}


inline int ThreadImpl::getAffinityImpl() const
{
	return -1;
}


} // namespace Poco


#endif // Foundation_Thread_VX_INCLUDED
