//
// ThreadLocal.cpp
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


#include "Poco/ThreadLocal.h"
#include "Poco/Thread.h"


namespace Poco {


TLSAbstractSlot::TLSAbstractSlot() = default;


TLSAbstractSlot::~TLSAbstractSlot() = default;


ThreadLocalStorage::ThreadLocalStorage() = default;


ThreadLocalStorage::~ThreadLocalStorage()
{
	for (auto& p: _map)
	{
		delete p.second;
	}
}


TLSAbstractSlot*& ThreadLocalStorage::get(const void* key)
{
	TLSMap::iterator it = _map.find(key);
	if (it == _map.end())
		return _map.insert(TLSMap::value_type(key, nullptr)).first->second;
	else
		return it->second;
}


ThreadLocalStorage& ThreadLocalStorage::current()
{
	Thread* pThread = Thread::current();
	if (pThread != nullptr)
	{
		return pThread->tls();
	}
	else
	{
		static ThreadLocalStorage tls;
		return tls;
	}
}


void ThreadLocalStorage::clear()
{
	Thread* pThread = Thread::current();
	if (pThread != nullptr)
		pThread->clearTLS();
}


} // namespace Poco
