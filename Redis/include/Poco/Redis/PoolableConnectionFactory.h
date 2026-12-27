//
// PoolableConnectionFactory.h
//
// Library: Redis
// Package: Redis
// Module:  PoolableConnectionFactory
//
// Definition of the PoolableConnectionFactory class.
//
// Copyright (c) 2015, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Redis_PoolableConnectionFactory_INCLUDED
#define Redis_PoolableConnectionFactory_INCLUDED


#include "Poco/Redis/Client.h"
#include "Poco/ObjectPool.h"
#include "Poco/Version.h"


namespace Poco {


template<>
class PoolableObjectFactory<Redis::Client, Redis::Client::Ptr>
	/// PoolableObjectFactory specialisation for Client. New connections
	/// are created with the given address.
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

	[[nodiscard]] Redis::Client::Ptr createObject()
	{
		return new Redis::Client(_address);
	}

	[[nodiscard]] bool validateObject(Redis::Client::Ptr pObject)
	{
		return pObject->isConnected();
	}

	void activateObject(Redis::Client::Ptr pObject)
	{
	}

	void deactivateObject(Redis::Client::Ptr pObject)
	{
	}

	void destroyObject(Redis::Client::Ptr pObject)
	{
	}

private:
	Net::SocketAddress _address;
};


namespace Redis {


class PooledConnection
	/// Helper class for borrowing and returning a connection automatically from a pool.
{
public:
	explicit PooledConnection(ObjectPool<Client, Client::Ptr>& pool, long timeoutMilliseconds = 0) : _pool(pool)
	{
#if POCO_VERSION >= 0x01080000
		_client = _pool.borrowObject(timeoutMilliseconds);
#else
		_client = _pool.borrowObject();
#endif
	}

	PooledConnection(const PooledConnection&) = delete;
	PooledConnection& operator = (const PooledConnection&) = delete;

	PooledConnection(PooledConnection&& other) noexcept = default;
		/// Takes over the client; other no longer has one.

	PooledConnection& operator = (PooledConnection&&) = delete;

	virtual ~PooledConnection()
	{
		try
		{
			if (_client != nullptr)
				_pool.returnObject(_client);
		}
		catch (...)
		{
			poco_unexpected();
		}
	}

	[[nodiscard]] bool isNull() const
		/// Returns true if the pool had no client to lend
		/// or the client was moved to another object.
	{
		return _client.isNull();
	}

	Client::Ptr operator -> ()
		/// Returns the pointer to the client. Access to a member
		/// through a null pointer throws a NullPointerException.
	{
		return _client;
	}

	Client& operator * ()
		/// Returns the client.
		///
		/// Throws a NullPointerException if isNull() is true.
	{
		return *_client;
	}

	[[nodiscard]] explicit operator Client::Ptr ()
		/// Returns the pointer to the client, which is null if isNull() is true.
	{
		return _client;
	}

private:
	ObjectPool<Client, Client::Ptr>& _pool;
	Client::Ptr _client;
};


} } // namespace Poco::Redis


#endif // Redis_PoolableConnectionFactory_INCLUDED
