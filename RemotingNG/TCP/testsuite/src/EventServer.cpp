//
// EventServer.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "EventServer.h"
#include "Poco/RemotingNG/ORB.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/TCPServerParams.h"
#include "Tester.h"
#include "TesterServerHelper.h"


EventServer::EventServer():
	_pool("eventserver"),
	_manager(_pool),
	_socket(Poco::Net::SocketAddress("127.0.0.1", 0)),
	_pListener(new Poco::RemotingNG::TCP::Listener(_socket.address().toString(), _socket, new Poco::Net::TCPServerParams, _manager))
{
	_listenerId = Poco::RemotingNG::ORB::instance().registerListener(_pListener);
	try
	{
		_objectURI = TesterServerHelper::registerObject(new Tester, "TheTester", _listenerId);
		TesterServerHelper::enableEvents(_objectURI, "tcp");
	}
	catch (...)
	{
		// The ORB must not keep a Listener that refers to the members.
		Poco::RemotingNG::ORB::instance().unregisterListener(_listenerId, true);
		throw;
	}
}


EventServer::~EventServer()
{
	try
	{
		TesterServerHelper::unregisterObject(_objectURI);
		Poco::RemotingNG::ORB::instance().unregisterListener(_listenerId);
		_manager.shutdown();
		_pool.joinAll();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


const std::string& EventServer::objectURI() const
{
	return _objectURI;
}


Poco::RemotingNG::TCP::Listener::Ptr EventServer::listener() const
{
	return _pListener;
}


const std::string& EventServer::listenerId() const
{
	return _listenerId;
}


void EventServer::stop()
{
	_pListener->stop();
	_socket.close();
}
