//
// ParallelSocketReactor.h
//
// Library: Net
// Package: Reactor
// Module:  ParallelSocketReactor
//
// Definition of the ParallelSocketReactor class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_ParallelSocketReactor_INCLUDED
#define Net_ParallelSocketReactor_INCLUDED


#include "Poco/Net/SocketReactor.h"
#include "Poco/Net/SocketNotification.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/NObserver.h"
#include "Poco/Thread.h"
#include "Poco/SharedPtr.h"
#include <concepts>


using Poco::Net::Socket;
using Poco::Net::SocketReactor;
using Poco::Net::ReadableNotification;
using Poco::Net::ShutdownNotification;
using Poco::Net::ServerSocket;
using Poco::Net::StreamSocket;
using Poco::NObserver;
using Poco::AutoPtr;
using Poco::Thread;


namespace Poco::Net {


template <std::derived_from<SocketReactor> SR>
class ParallelSocketReactor: public SR
{
public:
	using Ptr = Poco::SharedPtr<ParallelSocketReactor>;

	explicit ParallelSocketReactor(const std::string& threadName = "")
	{
		_thread.startFunc([this]() { ParallelSocketReactor::run(); });
		if (!threadName.empty())
			_thread.setName(threadName);
	}

	explicit ParallelSocketReactor(const Poco::Timespan& timeout, const std::string& threadName = ""):
		SR(timeout)
	{
		_thread.startFunc([this]() { ParallelSocketReactor::run(); });
		if (!threadName.empty())
			_thread.setName(threadName);
	}

	~ParallelSocketReactor() override
	{
		try
		{
			this->stop();
			_thread.join();
		}
		catch (...)
		{
			poco_unexpected();
		}
	}

	void run() override final
		/// Runs the SocketReactor. It is final because the thread,
		/// which the constructor starts, would not call an override.
	{
		SR::run();
	}

protected:
	void onIdle()
	{
		SR::onIdle();
		Poco::Thread::yield();
	}

private:
	Poco::Thread _thread;
};


} // namespace Poco::Net


#endif // Net_ParallelSocketReactor_INCLUDED
