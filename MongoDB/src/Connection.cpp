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
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include "Poco/NumberParser.h"
#include "Poco/URI.h"

using namespace std::string_literals;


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
	Poco::URI theURI(uri);
	if (theURI.getScheme() != "mongodb") throw Poco::UnknownURISchemeException(uri);

	const std::string& userInfo = theURI.getUserInfo();
	const std::string& host = theURI.getHost();
	Poco::UInt16 port = theURI.getPort();
	if (port == 0) port = 27017;

	std::string databaseName = theURI.getPath();
	if (!databaseName.empty() && databaseName[0] == '/') databaseName.erase(0, 1);
	if (databaseName.empty()) databaseName = "admin";

	bool ssl = false;
	Poco::Timespan connectTimeout;
	Poco::Timespan socketTimeout;
	std::string authMechanism = Database::AUTH_SCRAM_SHA256;

	Poco::URI::QueryParameters params = theURI.getQueryParameters();
	for (Poco::URI::QueryParameters::const_iterator it = params.begin(); it != params.end(); ++it)
	{
		if (it->first == "ssl"s || it->first == "tls"s)
		{
			ssl = (it->second == "true"s);
		}
		else if (it->first == "connectTimeoutMS"s)
		{
			connectTimeout = static_cast<Poco::Timespan::TimeDiff>(1000)*Poco::NumberParser::parse(it->second);
		}
		else if (it->first == "socketTimeoutMS"s)
		{
			socketTimeout = static_cast<Poco::Timespan::TimeDiff>(1000)*Poco::NumberParser::parse(it->second);
		}
		else if (it->first == "authMechanism"s)
		{
			authMechanism = it->second;
		}
	}

	connect(socketFactory.createSocket(host, port, connectTimeout, ssl));

	if (socketTimeout > 0)
	{
		_socket.setSendTimeout(socketTimeout);
		_socket.setReceiveTimeout(socketTimeout);
	}

	if (!userInfo.empty())
	{
		std::string username;
		std::string password;
		std::string::size_type pos = userInfo.find(':');
		if (pos != std::string::npos)
		{
			username.assign(userInfo, 0, pos++);
			password.assign(userInfo, pos, userInfo.size() - pos);
		}
		else username = userInfo;

		Database database(databaseName);
		if (!database.authenticate(*this, username, password, authMechanism))
			throw Poco::NoPermissionException(Poco::format("Access to MongoDB database %s denied for user %s", databaseName, username));
	}
}


void Connection::disconnect()
{
	_socket.close();
}


void Connection::writeRequest(OpMsgMessage& request)
{
	// Other exceptions are thrown before anything is written.
	try
	{
		request.send(_socket);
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
