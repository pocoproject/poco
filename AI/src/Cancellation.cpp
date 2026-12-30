//
// Cancellation.cpp
//
// Library: AI
// Package: Core
// Module:  Cancellation
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/Cancellation.h"
#include "Poco/Bugcheck.h"
#include <utility>


namespace Poco::AI {


Cancellation::Request::Request(Cancellation& cancellation, std::function<void()> abort):
	_cancellation(cancellation)
{
	Poco::FastMutex::ScopedLock lock(_cancellation._mutex);
	_id = ++_cancellation._nextId;
	auto it = _cancellation._aborts.emplace(_id, std::move(abort)).first;
	if (_cancellation._cancelled && it->second != nullptr)
	{
		try
		{
			it->second();
		}
		catch (...)
		{
			// The destructor does not run when the constructor throws.
			_cancellation._aborts.erase(it);
			throw;
		}
	}
}


Cancellation::Request::~Request()
{
	try
	{
		Poco::FastMutex::ScopedLock lock(_cancellation._mutex);
		_cancellation._aborts.erase(_id);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


Cancellation::Cancellation() = default;


Cancellation::~Cancellation() = default;


void Cancellation::cancel()
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_cancelled = true;
	for (const auto& entry: _aborts)
	{
		if (entry.second == nullptr) continue;
		try
		{
			entry.second();
		}
		catch (...)
		{
		}
	}
}


} // namespace Poco::AI
