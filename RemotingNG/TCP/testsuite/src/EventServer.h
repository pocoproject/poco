//
// EventServer.h
//
// Definition of the EventServer class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef EventServer_INCLUDED
#define EventServer_INCLUDED


#include "Poco/RemotingNG/TCP/Listener.h"
#include "Poco/RemotingNG/TCP/ConnectionManager.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/ThreadPool.h"
#include <string>


class EventServer
	/// A server Listener on a port of the loopback address, with a
	/// ConnectionManager and a thread pool of its own, registered with
	/// the ORB together with a Tester that has events enabled.
	/// Everything is unregistered and shut down when it goes out of scope.
{
public:
	EventServer();
		/// Starts the Listener and registers it and the Tester.

	~EventServer();
		/// Unregisters the Tester and the Listener, shuts down the
		/// ConnectionManager and joins the threads of its pool.

	EventServer(const EventServer&) = delete;
	EventServer& operator = (const EventServer&) = delete;

	[[nodiscard]] const std::string& objectURI() const;
		/// Returns the URI of the Tester.

	[[nodiscard]] Poco::RemotingNG::TCP::Listener::Ptr listener() const;
		/// Returns the server Listener.

	[[nodiscard]] const std::string& listenerId() const;
		/// Returns the id of the Listener in the ORB.

	void stop();
		/// Stops the Listener and closes its socket, so that no
		/// connection to it can be made any more.

private:
	Poco::ThreadPool _pool;
	Poco::RemotingNG::TCP::ConnectionManager _manager;
	Poco::Net::ServerSocket _socket;
	Poco::RemotingNG::TCP::Listener::Ptr _pListener;
	std::string _listenerId;
	std::string _objectURI;
};


#endif // EventServer_INCLUDED
