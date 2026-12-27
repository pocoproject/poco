//
// SocketReactor.cpp
//
// Library: Net
// Package: Reactor
// Module:  SocketReactor
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/SocketReactor.h"
#include "Poco/ErrorHandler.h"
#include "Poco/Thread.h"
#include "Poco/Stopwatch.h"
#include "Poco/Exception.h"


using Poco::Exception;
using Poco::ErrorHandler;


namespace Poco::Net {


//
// SocketReactor
//

SocketReactor::SocketReactor():
	_stop(false),
	_pReadableNotification(new ReadableNotification(this)),
	_pWritableNotification(new WritableNotification(this)),
	_pErrorNotification(new ErrorNotification(this)),
	_pTimeoutNotification(new TimeoutNotification(this)),
	_pShutdownNotification(new ShutdownNotification(this))
{
}


SocketReactor::SocketReactor(const Poco::Timespan& pollTimeout, int threadAffinity):
	_threadAffinity(threadAffinity),
	_stop(false),
	_pReadableNotification(new ReadableNotification(this)),
	_pWritableNotification(new WritableNotification(this)),
	_pErrorNotification(new ErrorNotification(this)),
	_pTimeoutNotification(new TimeoutNotification(this)),
	_pShutdownNotification(new ShutdownNotification(this))
{
	_params.pollTimeout = pollTimeout;
}

SocketReactor::SocketReactor(const Params& params, int threadAffinity):
	_params(params),
	_threadAffinity(threadAffinity),
	_stop(false),
	_pReadableNotification(new ReadableNotification(this)),
	_pWritableNotification(new WritableNotification(this)),
	_pErrorNotification(new ErrorNotification(this)),
	_pTimeoutNotification(new TimeoutNotification(this)),
	_pShutdownNotification(new ShutdownNotification(this))
{

}


SocketReactor::~SocketReactor()
{
	stop();
	// Destroyed here, while the members that a handler of an AsyncObserver can use still exist.
	EventHandlerMap handlers;
	{
		ScopedLock lock(_mutex);
		handlers.swap(_handlers);
	}
}


void SocketReactor::run()
{
	if (_threadAffinity >= 0)
	{
		Poco::Thread* pThread = Thread::current();
		if (pThread != nullptr) pThread->setAffinity(_threadAffinity);
	}
	Poco::Stopwatch sw;
	if (_params.throttle) sw.start();
	while (!_stop)
	{
		try
		{
			if (hasSocketHandlers())
			{
				// The sockets of a poll are held for its round only: one whose
				// handlers are removed while it is served is closed when the
				// round is over, not when a later poll returns.
				PollSet::SocketModeMap sm = _pollSet.poll(_params.pollTimeout);
				if (_stop) break;
				for (const auto& s : sm)
				{
					try
					{
						if (s.second & PollSet::POLL_READ)
						{
							dispatch(s.first, _pReadableNotification);
						}
						if (s.second & PollSet::POLL_WRITE)
						{
							dispatch(s.first, _pWritableNotification);
						}
						if (s.second & PollSet::POLL_ERROR)
						{
							dispatch(s.first, _pErrorNotification);
						}
					}
					catch (Exception& exc)
					{
						onError(s.first, exc.code(), exc.displayText());
						ErrorHandler::handle(exc);
					}
					catch (std::exception& exc)
					{
						onError(s.first, 0, exc.what());
						ErrorHandler::handle(exc);
					}
					catch (...)
					{
						onError(s.first, 0, "unknown exception");
						ErrorHandler::handle();
					}
				}
				if (0 == sm.size())
				{
					onTimeout();
					if (_params.throttle && _params.pollTimeout == 0)
					{
						if ((sw.elapsed()/1000) > _params.sleepLimit) sleep();
					}
				}
				else if (_params.throttle) sw.restart();
			}
			else sleep();
		}
		catch (Exception& exc)
		{
			onError(exc.code(), exc.displayText());
			ErrorHandler::handle(exc);
		}
		catch (std::exception& exc)
		{
			onError(0, exc.what());
			ErrorHandler::handle(exc);
		}
		catch (...)
		{
			onError(0, "unknown exception");
			ErrorHandler::handle();
		}
	}
	onShutdown();
}


void SocketReactor::sleep()
{
	if (_params.sleep < _params.sleepLimit) ++_params.sleep;
	_event.tryWait(_params.sleep);
}


void SocketReactor::start()
{
	_stop.exchange(false);
}


void SocketReactor::stop()
{
	if (_stop.exchange(true)) return;
	wakeUp();
}


void SocketReactor::wakeUp()
{
	_pollSet.wakeUp();
	_event.set();
}


bool SocketReactor::hasSocketHandlers()
{
	if (!_pollSet.empty())
	{
		ScopedLock lock(_mutex);
		for (auto& p: _handlers)
		{
			if (p.second->accepts(_pReadableNotification) ||
				p.second->accepts(_pWritableNotification) ||
				p.second->accepts(_pErrorNotification)) return true;
		}
	}

	return false;
}


void SocketReactor::addEventHandler(const Socket& socket, const Poco::AbstractObserver& observer)
{
	bool added = false;
	try
	{
		ScopedLock lock(_changeMutex);
		NotifierPtr pNotifier = getNotifier(socket);
		if (pNotifier == nullptr) pNotifier = new SocketNotifier(socket);
		if (!pNotifier->hasObserver(observer))
		{
			pNotifier->addObserver(this, observer);
			added = true;
		}
		{
			ScopedLock handlersLock(_mutex);
			_handlers[socket.impl()] = pNotifier;
		}

		int mode = 0;
		if (pNotifier->accepts(_pReadableNotification)) mode |= PollSet::POLL_READ;
		if (pNotifier->accepts(_pWritableNotification)) mode |= PollSet::POLL_WRITE;
		if (pNotifier->accepts(_pErrorNotification))    mode |= PollSet::POLL_ERROR;
		if (mode) _pollSet.add(socket, mode);
		// Ends the idle sleep. Not for an error handler alone: where PollSet uses
		// select(), a readable or writable handler added next waits for the poll timeout.
		if ((mode & (PollSet::POLL_READ | PollSet::POLL_WRITE)) != 0) _event.set();
	}
	catch (...)
	{
		if (added) removeEventHandler(socket, observer);
		throw;
	}
}


bool SocketReactor::hasEventHandler(const Socket& socket, const Poco::AbstractObserver& observer)
{
	NotifierPtr pNotifier = getNotifier(socket);
	if (pNotifier == nullptr) return false;
	if (pNotifier->hasObserver(observer)) return true;
	return false;
}


SocketReactor::NotifierPtr SocketReactor::getNotifier(const Socket& socket)
{
	if (socket.isNull()) return nullptr;
	const SocketImpl* pImpl = socket.impl();
	ScopedLock lock(_mutex);

	auto it = _handlers.find(pImpl);
	if (it != _handlers.end()) return it->second;

	return nullptr;
}


void SocketReactor::removeEventHandler(const Socket& socket, const Poco::AbstractObserver& observer)
{
	if (socket.isNull()) return;
	const SocketImpl* pImpl = socket.impl();
	NotifierPtr pNotifier = getNotifier(socket);
	// Without the lock: an observer can wait here for its handler, which may call the reactor.
	if (pNotifier == nullptr || !pNotifier->removeObserver(this, observer)) return;

	ScopedLock lock(_changeMutex);
	// Another thread may have removed the socket meanwhile, and added it again.
	if (getNotifier(socket) != pNotifier) return;
	if (!pNotifier->hasObservers())
	{
		{
			ScopedLock handlersLock(_mutex);
			_handlers.erase(pImpl);
		}
		_pollSet.remove(socket);
	}
	// A socket with observers for timeout and shutdown only may not be in the poll set.
	else if (_pollSet.has(socket) && pImpl->sockfd() != POCO_INVALID_SOCKET)
	{
		int mode = 0;
		if (pNotifier->accepts(_pReadableNotification)) mode |= PollSet::POLL_READ;
		if (pNotifier->accepts(_pWritableNotification)) mode |= PollSet::POLL_WRITE;
		if (pNotifier->accepts(_pErrorNotification))    mode |= PollSet::POLL_ERROR;
		_pollSet.update(socket, mode);
	}
}


void SocketReactor::remove(const Socket& socket)
{
	if (socket.isNull()) return;
	const SocketImpl* pImpl = socket.impl();

	// Get and remove the notifier under lock, but disable observers outside
	// the lock to avoid deadlock with handlers calling back into reactor
	NotifierPtr pNotifier;
	{
		ScopedLock lock(_changeMutex);

		// Remove from pollset first - prevents new events
		// epoll_ctl may fail if socket FD is already in bad state, but we must
		// still clean up handlers to prevent further dispatch attempts
		try { _pollSet.remove(socket); }
		catch (...) { }

		ScopedLock handlersLock(_mutex);
		auto it = _handlers.find(pImpl);
		if (it != _handlers.end())
		{
			pNotifier = it->second;
			_handlers.erase(it);
		}
	}
	if (pNotifier != nullptr)
		pNotifier->disableObservers();
}


void SocketReactor::onTimeout()
{
	dispatch(_pTimeoutNotification);
}


void SocketReactor::onShutdown()
{
	dispatch(_pShutdownNotification);
}


void SocketReactor::dispatch(const Socket& socket, SocketNotification* pNotification)
{
	// Socket was removed or closed, skip dispatch
	if (!_pollSet.has(socket) || socket.impl()->sockfd() == POCO_INVALID_SOCKET) return;

	NotifierPtr pNotifier = getNotifier(socket);
	if (pNotifier == nullptr) return;
	pNotifier->dispatch(pNotification);
}


void SocketReactor::dispatch(SocketNotification* pNotification)
{
	std::vector<NotifierPtr> delegates;
	{
		ScopedLock lock(_mutex);
		delegates.reserve(_handlers.size());
		for (auto& _handler : _handlers)
			delegates.push_back(_handler.second);
	}
	for (auto& delegate : delegates)
	{
		if (!_pollSet.has(delegate->socket())) continue;
		delegate->dispatch(pNotification);
	}
}


//
// ScopedSocketReactor
//

ScopedSocketReactor::ScopedSocketReactor():
	_pReactor(new SocketReactor)
{
	_thread.start(*_pReactor);
}


ScopedSocketReactor::ScopedSocketReactor(const SocketReactor::Params& params):
	_pReactor(new SocketReactor(params))
{
	_thread.start(*_pReactor);
}


ScopedSocketReactor::~ScopedSocketReactor()
{
	_pReactor->stop();
	_thread.join();
	delete _pReactor;
}


} // namespace Poco::Net
