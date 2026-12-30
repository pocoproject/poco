//
// PoolableConnectionFactory.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  PoolableConnectionFactory
//
// Definition of the PoolableConnectionFactory class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_PoolableConnectionFactory_INCLUDED
#define MongoDB_PoolableConnectionFactory_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/ObjectPool.h"
#include "Poco/Timespan.h"


namespace Poco {


template<>
class PoolableObjectFactory<MongoDB::Connection, MongoDB::Connection::Ptr>
	/// PoolableObjectFactory specialisation for Connection. New connections
	/// are created with the given address or URI.
	///
	/// If a Connection::SocketFactory is given, it must live for the entire
	/// lifetime of the PoolableObjectFactory.
	///
	/// It is strongly recommended to use one of the timeout-aware constructors
	/// to avoid indefinite hangs when the server is unreachable.
{
public:
	explicit PoolableObjectFactory(Net::SocketAddress& address):
		_address(address)
	{
	}

	explicit PoolableObjectFactory(const std::string& address):
		_address(address)
	{
	}

	PoolableObjectFactory(Net::SocketAddress& address, Poco::Timespan connectTimeout, Poco::Timespan socketTimeout = 0):
		_address(address),
		_connectTimeout(connectTimeout),
		_socketTimeout(socketTimeout)
	{
	}

	PoolableObjectFactory(const std::string& address, Poco::Timespan connectTimeout, Poco::Timespan socketTimeout = 0):
		_address(address),
		_connectTimeout(connectTimeout),
		_socketTimeout(socketTimeout)
	{
	}

	PoolableObjectFactory(const std::string& uri, MongoDB::Connection::SocketFactory& socketFactory):
		_uri(uri),
		_pSocketFactory(&socketFactory)
	{
	}

	[[nodiscard]] MongoDB::Connection::Ptr createObject()
	{
		if (_pSocketFactory != nullptr)
		{
			return new MongoDB::Connection(_uri, *_pSocketFactory);
		}
		else
		{
			MongoDB::Connection::Ptr conn = new MongoDB::Connection();
			conn->connect(_address, _connectTimeout, _socketTimeout);
			return conn;
		}
	}

	bool validateObject(MongoDB::Connection::Ptr pObject)
	{
		// A connection whose response could not be read has been closed.
		return pObject->isConnected();
	}

	void activateObject(MongoDB::Connection::Ptr pObject)
	{
	}

	void deactivateObject(MongoDB::Connection::Ptr pObject)
	{
	}

	void destroyObject(MongoDB::Connection::Ptr pObject)
	{
	}

private:
	Net::SocketAddress _address;
	std::string _uri;
	MongoDB::Connection::SocketFactory* _pSocketFactory = nullptr;
	Poco::Timespan _connectTimeout;
	Poco::Timespan _socketTimeout;
};


namespace MongoDB {


class MongoDB_API PooledConnection
	/// Helper class for borrowing and returning a connection automatically from a pool.
	/// Note that the connection pool is not expected to be deleted during the lifetime
	/// of an instance of PooledConnection.
{
public:
	explicit PooledConnection(Poco::ObjectPool<Connection, Connection::Ptr>& pool) : _pool(&pool)
	{
		_connection = _pool->borrowObject();
	}

	virtual ~PooledConnection()
	{
		try
		{
			if (_connection != nullptr)
			{
				_pool->returnObject(_connection);
			}
		}
		catch (...)
		{
			poco_unexpected();
		}
	}

	[[nodiscard]] bool isNull() const
		/// Returns true if the pool had no connection to lend
		/// or the connection was moved to another object.
	{
		return _connection.isNull();
	}

	Connection::Ptr operator -> ()
		/// Returns the pointer to the connection. Access to a member
		/// through a null pointer throws a NullPointerException.
	{
		return _connection;
	}

	Connection& operator * ()
		/// Returns the connection.
		///
		/// Throws a NullPointerException if isNull() is true.
	{
		return *_connection;
	}

	[[nodiscard]] explicit operator Connection::Ptr ()
		/// Returns the pointer to the connection, which is null if isNull() is true.
	{
		return _connection;
	}

	// Disable copy to prevent unwanted release of resources: C++11 way
	PooledConnection(const PooledConnection&) = delete;
	PooledConnection& operator=(const PooledConnection&) = delete;

	// Enable move semantics
	PooledConnection(PooledConnection&& other) noexcept;
	PooledConnection& operator=(PooledConnection&&) noexcept;

private:
	Poco::ObjectPool<Connection, Connection::Ptr>* _pool;
	Connection::Ptr _connection;
};


} } // namespace Poco::MongoDB


#endif // MongoDB_PoolableConnectionFactory_INCLUDED
