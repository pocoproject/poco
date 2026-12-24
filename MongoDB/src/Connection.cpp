//
// Connection.cpp
//
// Library: MongoDB
// Package: MongoDB
// Module:  Connection
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/Database.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "ConnectionString.h"
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include <utility>


namespace Poco::MongoDB {


namespace
{
	void setNoDelay(Poco::Net::StreamSocket& socket, const Poco::Net::SocketAddress& address)
	{
#if defined(POCO_HAS_UNIX_SOCKET)
		if (address.family() != Poco::Net::SocketAddress::UNIX_LOCAL)
#endif
			socket.setNoDelay(true);
	}
}


Connection::SocketFactory::SocketFactory() = default;


Connection::SocketFactory::~SocketFactory() = default;


Poco::Net::StreamSocket Connection::SocketFactory::createSocket(const std::string& host, int port, Poco::Timespan connectTimeout, bool secure)
{
	if (!secure)
	{
		Poco::Net::SocketAddress addr(host, port);
		Poco::Net::StreamSocket socket;
		if (connectTimeout > 0)
			socket.connect(addr, connectTimeout);
		else
			socket.connect(addr);
		setNoDelay(socket, addr);
		return socket;
	}
	else throw Poco::NotImplementedException("Default SocketFactory implementation does not support SecureStreamSocket");
}


Connection::Connection() = default;


Connection::Connection(const std::string& hostAndPort):
	_address(hostAndPort),
	_socket()
{
	connect();
}


Connection::Connection(const std::string& uri, SocketFactory& socketFactory):
	_address(),
	_socket()
{
	connect(uri, socketFactory);
}


Connection::Connection(const std::string& host, int port):
	_address(host, port),
	_socket()
{
	connect();
}


Connection::Connection(const Poco::Net::SocketAddress& addrs):
	_address(addrs),
	_socket()
{
	connect();
}


Connection::Connection(const Poco::Net::StreamSocket& socket):
	_address(socket.peerAddress()),
	_socket(socket)
{
}


Connection::~Connection()
{
	try
	{
		disconnect();
	}
	catch (...)
	{
	}
}


void Connection::connect()
{
	_socket.connect(_address);
	setNoDelay(_socket, _address);
}


void Connection::connect(const std::string& hostAndPort)
{
	_address = Poco::Net::SocketAddress(hostAndPort);
	connect();
}


void Connection::connect(const std::string& host, int port)
{
	_address = Poco::Net::SocketAddress(host, port);
	connect();
}


void Connection::connect(const Poco::Net::SocketAddress& addrs)
{
	_address = addrs;
	connect();
}


void Connection::connect(const Poco::Net::SocketAddress& addrs, const Poco::Timespan& connectTimeout, const Poco::Timespan& socketTimeout)
{
	_address = addrs;
	if (connectTimeout > 0)
		_socket.connect(_address, connectTimeout);
	else
		_socket.connect(_address);
	setNoDelay(_socket, _address);

	if (socketTimeout > 0)
	{
		_socket.setSendTimeout(socketTimeout);
		_socket.setReceiveTimeout(socketTimeout);
	}
}


void Connection::connect(const Poco::Net::StreamSocket& socket)
{
	_address = socket.peerAddress();
	_socket = socket;
}


void Connection::connect(const std::string& uri, SocketFactory& socketFactory)
{
	const Impl::ConnectionString parsed = Impl::parseConnectionString(uri);
	if (parsed.hosts.size() != 1)
		throw Poco::InvalidArgumentException("Connection::connect() needs a MongoDB URI with one host");
	Impl::checkCredentials(parsed.username, parsed.password, parsed.authMechanism);

	const Impl::ConnectionString::Host& host = parsed.hosts.front();
	const Poco::Timespan connectTimeout(parsed.connectTimeoutMS.value_or(0)*Poco::Timespan::MILLISECONDS);
	connect(socketFactory.createSocket(host.name, host.port, connectTimeout, parsed.tls.value_or(false)));

	const Poco::Timespan socketTimeout(parsed.socketTimeoutMS.value_or(0)*Poco::Timespan::MILLISECONDS);
	if (socketTimeout > 0)
	{
		_socket.setSendTimeout(socketTimeout);
		_socket.setReceiveTimeout(socketTimeout);
	}

	if (!parsed.username.empty())
	{
		try
		{
			authenticate(parsed.authSource.empty() ? parsed.database : parsed.authSource, parsed.username, parsed.password, parsed.authMechanism);
		}
		catch (...)
		{
			disconnect();
			throw;
		}
	}
}


void Connection::authenticate(const std::string& database, const std::string& username, const std::string& password, const std::string& mechanism)
{
	const std::string authDatabase = database.empty() ? "admin" : database;
	if (!Database(authDatabase).authenticate(*this, username, password, mechanism))
		throw Poco::NoPermissionException(Poco::format("Access to MongoDB database %s denied for user %s", authDatabase, username));
}


void Connection::disconnect()
{
	_socket.close();
}


void Connection::setReadPreferenceElement(std::vector<char> element)
{
	_readPreferenceElement = std::move(element);
}


void Connection::writeRequest(OpMsgMessage& request)
{
	// Other exceptions are thrown before anything is written.
	try
	{
		request.send(_socket, _readPreferenceElement);
	}
	catch (const Poco::IOException&)
	{
		disconnect();
		throw;
	}
	catch (const Poco::TimeoutException& e)
	{
		disconnect();
		throw Poco::IOException("Failed to send the MongoDB request", e);
	}
}


void Connection::sendRequest(OpMsgMessage& request, OpMsgMessage& response)
{
	// Cleared first, so that a request that cannot be sent leaves no previous response.
	response.clear();

	if ((request.flags() & OpMsgMessage::MSG_MORE_TO_COME) != 0)
		throw Poco::InvalidArgumentException("MongoDB command \"" + request.commandName() + "\" is a one-way request and gets no reply");

	writeRequest(request);

	readResponse(response);
}


void Connection::sendRequest(OpMsgMessage& request)
{
	request.setAcknowledgedRequest(false);
	// The server would reply, and the reply would be read as the reply to the next request.
	if ((request.flags() & OpMsgMessage::MSG_MORE_TO_COME) == 0)
		throw Poco::InvalidArgumentException("MongoDB command \"" + request.commandName() + "\" cannot be sent without a reply");
	writeRequest(request);
}


void Connection::readResponse(OpMsgMessage& response)
{
	try
	{
		response.read(_socket);
	}
	catch (const Poco::NotImplementedException&)
	{
		// Thrown while parsing a fully received response: the socket is still in sync.
		throw;
	}
	catch (const Poco::TimeoutException& e)
	{
		disconnect();
		throw Poco::IOException("Failed to receive the MongoDB response", e);
	}
	catch (...)
	{
		// The rest of the response, or a response arriving after a timeout, would
		// be read as the response to the next request.
		disconnect();
		throw;
	}
}



} // namespace Poco::MongoDB
