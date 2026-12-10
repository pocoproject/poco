//
// Thread_POSIX.cpp
//
// Library: Foundation
// Package: Threading
// Module:  Thread
//
// Copyright (c) 2004-2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Thread_POSIX.h"
#include "Poco/Thread.h"
#include "Poco/Exception.h"
#include "Poco/Error.h"
#include "Poco/ErrorHandler.h"
#include "Poco/Format.h"
#include "Poco/Error.h"
#include <signal.h>
#include <limits.h>


#if POCO_OS == POCO_OS_FREE_BSD
#    include <sys/thr.h>
#    include <pthread_np.h>
#    include <osreldate.h>
#endif
#if POCO_OS == POCO_OS_OPEN_BSD
#    include <pthread_np.h>
#endif


#if defined(__sun) && defined(__SVR4)
#	if !defined(__EXTENSIONS__)
#		define __EXTENSIONS__
#	endif
#endif
#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_ANDROID || POCO_OS == POCO_OS_MAC_OS_X || POCO_OS == POCO_OS_QNX
#	include <time.h>
#endif

#if POCO_OS == POCO_OS_QNX
#	include <sys/neutrino.h>
#endif

#ifndef POCO_NO_THREADNAME
	#if POCO_OS == POCO_OS_LINUX || POCO_OS == POCO_OS_ANDROID
	#	include <sys/prctl.h>
	#endif
#endif

#if POCO_OS == POCO_OS_LINUX
	#ifndef _GNU_SOURCE
		#define _GNU_SOURCE         /* See feature_test_macros(7) */
	#endif
	#include <unistd.h>
	#include <sys/syscall.h>   /* For SYS_xxx definitions */
#endif


//
// Emscripten provides the scheduling functions only to a program built
// with -pthread. A program built without it cannot start a thread.
//
#if defined(POCO_EMSCRIPTEN) && !defined(__EMSCRIPTEN_PTHREADS__)
	#define POCO_NO_THREAD_SCHEDULING 1
	#include <errno.h>
#endif


//
// Block SIGPIPE in main thread.
//
#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_VXWORKS)
namespace
{
	class SignalBlocker
	{
	public:
		SignalBlocker()
		{
			sigset_t sset;
			sigemptyset(&sset);
			sigaddset(&sset, SIGPIPE);
			pthread_sigmask(SIG_BLOCK, &sset, nullptr);
		}
		~SignalBlocker()
		{
		}
	};

	static SignalBlocker signalBlocker;
}
#endif


namespace
{
#if defined(POCO_NO_THREAD_SCHEDULING)
	[[nodiscard]] int setSchedulingParameters(pthread_t, int, const sched_param&)
	{
		return ENOTSUP;
	}
#else
	[[nodiscard]] int setSchedulingParameters(pthread_t thread, int policy, const sched_param& par)
	{
		return ::pthread_setschedparam(thread, policy, &par);
	}
#endif
}


namespace Poco {


ThreadImpl::CurrentThreadHolder ThreadImpl::_currentThreadHolder;


ThreadImpl::ThreadImpl():
	_pData(new ThreadData)
{
}


ThreadImpl::~ThreadImpl()
{
	if (_pData->started && !_pData->joined)
	{
		pthread_detach(_pData->thread);
	}
}


void ThreadImpl::setNameImpl(const std::string& threadName)
{
	std::string realName = threadName;
#if (POCO_OS == POCO_OS_MAC_OS_X)
	if (threadName.size() > POCO_MAX_THREAD_NAME_LEN)
	{
		int half = (POCO_MAX_THREAD_NAME_LEN - 1) / 2;
#else
	if (threadName.size() > static_cast<std::size_t>(std::min(POCO_MAX_THREAD_NAME_LEN, 15)))
	{
		std::size_t half = static_cast<std::size_t>(std::min(POCO_MAX_THREAD_NAME_LEN, 15) - 1) / 2;
#endif
		std::string truncName(threadName, 0, half);
		truncName.append("~");
		truncName.append(threadName, threadName.size() - half);
		realName = truncName;
	}

	ScopedLock<FastMutex> lock(_pData->mutex);
	if (realName != _pData->name)
	{
		_pData->name = realName;
	}
}


std::string ThreadImpl::getNameImpl() const
{
	ScopedLock<FastMutex> lock(_pData->mutex);
	return _pData->name;
}


#ifndef POCO_NO_THREADNAME
std::string ThreadImpl::getOSThreadNameImpl()
{
	return isRunningImpl() ? getCurrentNameImpl() : "";
}
#endif


void ThreadImpl::setPriorityImpl(int prio)
{
	if (prio != _pData->prio)
	{
		if (isRunningImpl())
		{
			struct sched_param par{};
			par.sched_priority = mapPrio(prio, SCHED_OTHER);
			int errorCode;
			if ((errorCode = setSchedulingParameters(_pData->thread, SCHED_OTHER, par)))
				throw SystemException(Poco::format("cannot set thread priority (%s)",
					Error::getMessage(errorCode)));
		}
		_pData->prio = prio;
		_pData->policy = SCHED_OTHER;
	}
}


void ThreadImpl::setOSPriorityImpl(int prio, int policy)
{
	if (prio != _pData->osPrio || policy != _pData->policy)
	{
		if (_pData->pRunnableTarget)
		{
			struct sched_param par;
			par.sched_priority = prio;
			int errorCode;
			if ((errorCode = setSchedulingParameters(_pData->thread, policy, par)))
				throw SystemException(Poco::format("cannot set thread priority (%s)",
					Error::getMessage(errorCode)));
		}
		_pData->prio   = reverseMapPrio(prio, policy);
		_pData->osPrio = prio;
		_pData->policy = policy;
	}
}


int ThreadImpl::getMinOSPriorityImpl(int policy)
{
#if defined(POCO_THREAD_PRIORITY_MIN)
	return POCO_THREAD_PRIORITY_MIN;
#elif defined(__digital__)
	return PRI_OTHER_MIN;
#elif defined(POCO_NO_THREAD_SCHEDULING)
	return 0;
#else
	return sched_get_priority_min(policy);
#endif
}


int ThreadImpl::getMaxOSPriorityImpl(int policy)
{
#if defined(POCO_THREAD_PRIORITY_MAX)
	return POCO_THREAD_PRIORITY_MAX;
#elif defined(__digital__)
	return PRI_OTHER_MAX;
#elif defined(POCO_NO_THREAD_SCHEDULING)
	return 0;
#else
	return sched_get_priority_max(policy);
#endif
}


void ThreadImpl::setStackSizeImpl(int size)
{
#ifndef PTHREAD_STACK_MIN
	_pData->stackSize = 0;
#else
	if (size != 0)
	{
#if defined(POCO_OS_FAMILY_BSD)
		// we must round up to a multiple of the memory page size
		constexpr int STACK_PAGE_SIZE = 4096;
		size = ((size + STACK_PAGE_SIZE - 1)/STACK_PAGE_SIZE)*STACK_PAGE_SIZE;
#endif
		if (size < PTHREAD_STACK_MIN)
			size = PTHREAD_STACK_MIN;
	}
	_pData->stackSize = size;
#endif
}


void ThreadImpl::setSignalMaskImpl(uint32_t sigMask)
{
	sigset_t sset;
	sigemptyset(&sset);

	for (std::size_t sig = 0; sig < sizeof(uint32_t) * 8; ++sig)
	{
		if ((sigMask & (1 << sig)) != 0)
			sigaddset(&sset, sig);
	}

	pthread_sigmask(SIG_BLOCK, &sset, nullptr);
}


void ThreadImpl::startImpl(SharedPtr<Runnable> pTarget)
{
	{
		FastMutex::ScopedLock l(_pData->mutex);
		if (_pData->pRunnableTarget)
			throw SystemException("thread already running");
	}

	// Before the thread is created: mapPrio() throws for a value that is not a priority.
	const int policy = _pData->policy;
	const bool applyPriority = (policy != SCHED_OTHER) || (_pData->prio != PRIO_NORMAL_IMPL);
	struct sched_param par{};
	par.sched_priority = _pData->osPrio;
	if (applyPriority && policy == SCHED_OTHER) par.sched_priority = mapPrio(_pData->prio, SCHED_OTHER);

	pthread_attr_t attributes;
	pthread_attr_init(&attributes);

	if (_pData->stackSize != 0)
	{
		int errorCode;
		if ((errorCode = pthread_attr_setstacksize(&attributes, _pData->stackSize)))
		{
			pthread_attr_destroy(&attributes);
			throw SystemException(Poco::format("cannot set thread stack size: (%s)",
				Error::getMessage(errorCode)));
		}
	}

	int priorityError = 0;
	{
		FastMutex::ScopedLock l(_pData->mutex);
		_pData->pRunnableTarget = pTarget;
		_pData->done.reset();
		int errorCode;
		// A failed pthread_create() may write to its first argument, which still
		// identifies an earlier thread that join() has to reap.
		pthread_t thread{};
		if ((errorCode = pthread_create(&thread, &attributes, runnableEntry, this)))
		{
			_pData->pRunnableTarget = nullptr;
			// join() must not wait for a thread that was not created.
			_pData->done.set();
			pthread_attr_destroy(&attributes);
			throw SystemException(Poco::format("cannot start thread (%s)",
				Error::getMessage(errorCode)));
		}
		_pData->thread = thread;
		if (applyPriority)
		{
			// The new thread waits for this mutex and returns at once if it finds no target.
			priorityError = setSchedulingParameters(_pData->thread, policy, par);
			if (priorityError != 0) _pData->pRunnableTarget = nullptr;
		}
	}
	_pData->started = true;
	_pData->joined = false;
	pthread_attr_destroy(&attributes);

	if (priorityError != 0)
	{
		joinImpl();
		throw SystemException(Poco::format("cannot set thread priority (%s)",
			Error::getMessage(priorityError)));
	}
}


void ThreadImpl::joinImpl()
{
	if (!_pData->started) return;
	_pData->done.wait();
	if (!_pData->joined)
	{
		int errorCode;
		if ((errorCode = pthread_join(_pData->thread, nullptr)))
		{
			throw SystemException(Poco::format("cannot join thread (%s)",
				Error::getMessage(errorCode)));
		}
		_pData->joined = true;
	}
}


bool ThreadImpl::joinImpl(long milliseconds)
{
	if (_pData->joined) return true;
	if (_pData->started && _pData->done.tryWait(milliseconds))
	{
		int errorCode;
		if ((errorCode = pthread_join(_pData->thread, nullptr)))
			throw SystemException(Poco::format("cannot join thread (%s)",
				Error::getMessage(errorCode)));
		_pData->joined = true;
		return true;
	}
	else if (_pData->started) return false;
	else return true;
}


ThreadImpl* ThreadImpl::currentImpl()
{
	return _currentThreadHolder.get();
}


ThreadImpl::TIDImpl ThreadImpl::currentTidImpl()
{
	return pthread_self();
}


long ThreadImpl::currentOsTidImpl()
{
	long id = 0;
#if (POCO_OS == POCO_OS_LINUX) && !defined(POCO_EMSCRIPTEN)
	id = ::syscall(SYS_gettid);
#elif POCO_OS == POCO_OS_MAC_OS_X
	id = ::pthread_mach_thread_np(::pthread_self());
#elif POCO_OS == POCO_OS_FREE_BSD
	if (0 != thr_self(&id)) id = 0;
#endif
	return id;
}


#ifndef POCO_NO_THREADNAME

namespace
{
	std::string truncateName(const std::string& name, std::size_t maxLen = POCO_MAX_THREAD_NAME_LEN)
	{
		if (name.size() > maxLen)
			return name.substr(0, maxLen).append("~");
		return name;
	}
}


void ThreadImpl::setCurrentNameImpl(const std::string& threadName)
{
#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_VXWORKS)
	#if (POCO_OS == POCO_OS_FREE_BSD || POCO_OS == POCO_OS_GNU_HURD)
		pthread_setname_np(pthread_self(), truncateName(threadName).c_str());
	#elif (POCO_OS == POCO_OS_NET_BSD)
		// NetBSD takes a printf format and its argument.
		std::string name = truncateName(threadName);
		pthread_setname_np(pthread_self(), "%s", name.data());
	#elif (POCO_OS == POCO_OS_OPEN_BSD)
		pthread_set_name_np(pthread_self(), truncateName(threadName).c_str());
	#elif (POCO_OS == POCO_OS_MAC_OS_X)
		#ifdef __MAC_OS_X_VERSION_MIN_REQUIRED
			#if __MAC_OS_X_VERSION_MIN_REQUIRED >= 1060
				pthread_setname_np(truncateName(threadName).c_str());
			#endif
		#endif
	#elif (POCO_OS == POCO_OS_QNX)
		pthread_setname_np(pthread_self(), truncateName(threadName, _NTO_THREAD_NAME_MAX).c_str());
	#else
		prctl(PR_SET_NAME, truncateName(threadName).c_str());
	#endif
#endif
}


std::string ThreadImpl::getCurrentNameImpl()
{
#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_VXWORKS)
	constexpr std::size_t nameSize =
	#if (POCO_OS == POCO_OS_QNX)
		_NTO_THREAD_NAME_MAX;
	#else
		POCO_MAX_THREAD_NAME_LEN;
	#endif
	char name[nameSize + 1]{'\0'};
	#if (POCO_OS == POCO_OS_FREE_BSD || POCO_OS == POCO_OS_NET_BSD || POCO_OS == POCO_OS_GNU_HURD)
		pthread_getname_np(pthread_self(), name, nameSize + 1);
	#elif (POCO_OS == POCO_OS_OPEN_BSD)
		pthread_get_name_np(pthread_self(), name, nameSize + 1);
	#elif (POCO_OS == POCO_OS_MAC_OS_X)
		#ifdef __MAC_OS_X_VERSION_MIN_REQUIRED
			#if __MAC_OS_X_VERSION_MIN_REQUIRED >= 1060
				pthread_getname_np(pthread_self(), name, nameSize + 1);
			#endif
		#endif
	#elif (POCO_OS == POCO_OS_QNX)
		pthread_getname_np(pthread_self(), name, nameSize);
	#else
		prctl(PR_GET_NAME, name);
	#endif
	return name;
#else
	return std::string();
#endif
}

#endif // POCO_NO_THREADNAME


void* ThreadImpl::runnableEntry(void* pThread)
{
	_currentThreadHolder.set(reinterpret_cast<ThreadImpl*>(pThread));

#if defined(POCO_OS_FAMILY_UNIX)
	sigset_t sset;
	sigemptyset(&sset);
	sigaddset(&sset, SIGQUIT);
	sigaddset(&sset, SIGTERM);
	sigaddset(&sset, SIGPIPE);
	pthread_sigmask(SIG_BLOCK, &sset, nullptr);
#endif

	ThreadImpl* pThreadImpl = reinterpret_cast<ThreadImpl*>(pThread);
#ifndef POCO_NO_THREADNAME
	setCurrentNameImpl(reinterpret_cast<Thread*>(pThread)->getName());
#endif
	AutoPtr<ThreadData> pData = pThreadImpl->_pData;

	{
		// startImpl() holds the mutex until it has applied the priority,
		// and removes the target if that failed.
		FastMutex::ScopedLock lock(pData->mutex);
		if (pData->pRunnableTarget.isNull())
		{
			pData->done.set();
			return nullptr;
		}
#ifndef POCO_NO_THREADNAME
		setCurrentNameImpl(pData->name);
#endif
	}

	try
	{
		pData->pRunnableTarget->run();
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

	FastMutex::ScopedLock l(pData->mutex);
	pData->pRunnableTarget = nullptr;
	pData->done.set();
	return nullptr;
}


int ThreadImpl::mapPrio(int prio, int policy)
{
	int pmin = getMinOSPriorityImpl(policy);
	int pmax = getMaxOSPriorityImpl(policy);

	switch (prio)
	{
	case PRIO_LOWEST_IMPL:
		return pmin;
	case PRIO_LOW_IMPL:
		return pmin + (pmax - pmin)/4;
	case PRIO_NORMAL_IMPL:
		return pmin + (pmax - pmin)/2;
	case PRIO_HIGH_IMPL:
		return pmin + 3*(pmax - pmin)/4;
	case PRIO_HIGHEST_IMPL:
		return pmax;
	default:
		poco_bugcheck_msg("invalid thread priority");
	}
	return -1; // just to satisfy compiler - we'll never get here anyway
}


int ThreadImpl::reverseMapPrio(int prio, int policy)
{
	if (policy == SCHED_OTHER)
	{
		int pmin = getMinOSPriorityImpl(policy);
		int pmax = getMaxOSPriorityImpl(policy);
		int normal = pmin + (pmax - pmin)/2;
		if (prio == pmax)
			return PRIO_HIGHEST_IMPL;
		if (prio > normal)
			return PRIO_HIGH_IMPL;
		else if (prio == normal)
			return PRIO_NORMAL_IMPL;
		else if (prio > pmin)
			return PRIO_LOW_IMPL;
		else
			return PRIO_LOWEST_IMPL;
	}
	else return PRIO_HIGHEST_IMPL;
}


bool ThreadImpl::setAffinityImpl(int coreID)
{
#if (POCO_OS == POCO_OS_LINUX) && !defined(POCO_EMSCRIPTEN)
	int numCores = sysconf(_SC_NPROCESSORS_ONLN);
	if (coreID < 0 || coreID >= numCores)
		return false;

	cpu_set_t cpuset;
	CPU_ZERO(&cpuset);
	CPU_SET(coreID, &cpuset);

	return 0 == pthread_setaffinity_np(_pData->thread, sizeof(cpu_set_t), &cpuset);
#else
	return false;
#endif
}


int ThreadImpl::getAffinityImpl() const
{
#if (POCO_OS == POCO_OS_LINUX) && !defined(POCO_EMSCRIPTEN)
	cpu_set_t cpuset;
	CPU_ZERO(&cpuset);
	if (0 == pthread_getaffinity_np(_pData->thread, sizeof(cpu_set_t), &cpuset))
	{
		for (int i = 0; i < CPU_SETSIZE; ++i)
		{
			if (CPU_ISSET(i, &cpuset)) return i;
		}
	}
#endif
	return -1;
}


} // namespace Poco
