//
// ReplicaSetPoolableConnectionFactory.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  ReplicaSetPoolableConnectionFactory
//
// Definition of the ReplicaSetPoolableConnectionFactory class.
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_ReplicaSetPoolableConnectionFactory_INCLUDED
#define MongoDB_ReplicaSetPoolableConnectionFactory_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/ReplicaSetConnection.h"
#include "Poco/MongoDB/ReplicaSet.h"
#include "Poco/MongoDB/ReadPreference.h"
#include "Poco/ObjectPool.h"
#include "Poco/Timespan.h"


namespace Poco {


template<>
class PoolableObjectFactory<MongoDB::ReplicaSetConnection, MongoDB::ReplicaSetConnection::Ptr>
	/// PoolableObjectFactory specialization for ReplicaSetConnection.
	///
	/// New connections are created from the given ReplicaSet with the
	/// specified ReadPreference.
	///
	/// By default, timeouts are inherited from the ReplicaSet's configuration
	/// (ReplicaSet::Config::connectTimeoutSeconds, socketTimeoutSeconds).
	/// The timeout-aware constructor creates connections with per-connection
	/// timeouts that override the ReplicaSet's configured values.
	///
	/// See the page "MongoDB Replica Sets" of the user guide for examples.
	///
	/// IMPORTANT:
	/// The ReplicaSet instance must outlive the PoolableObjectFactory and the ObjectPool.
	/// Using a SharedPtr for the ReplicaSet is recommended.
{
public:
	PoolableObjectFactory(MongoDB::ReplicaSet& replicaSet, const MongoDB::ReadPreference& readPref):
		_replicaSet(replicaSet),
		_readPreference(readPref)
	{
	}

	PoolableObjectFactory(MongoDB::ReplicaSet& replicaSet, const MongoDB::ReadPreference& readPref,
			Poco::Timespan connectTimeout, Poco::Timespan socketTimeout = 0):
		_replicaSet(replicaSet),
		_readPreference(readPref),
		_connectTimeout(connectTimeout),
		_socketTimeout(socketTimeout),
		_hasTimeouts(true)
	{
	}

	[[nodiscard]] MongoDB::ReplicaSetConnection::Ptr createObject()
	{
		if (_hasTimeouts)
			return new MongoDB::ReplicaSetConnection(_replicaSet, _readPreference, _connectTimeout, _socketTimeout);
		else
			return new MongoDB::ReplicaSetConnection(_replicaSet, _readPreference);
	}

	bool validateObject(MongoDB::ReplicaSetConnection::Ptr pObject)
	{
		// Check if the connection is still valid and matches the read preference.
		// This ensures that if a server changes role (e.g., primary becomes secondary),
		// the cached connection is invalidated and a new one is created.
		return !pObject.isNull() && pObject->isConnected() && pObject->matchesReadPreference();
	}

	void activateObject(MongoDB::ReplicaSetConnection::Ptr pObject)
	{
		if (!pObject->isConnected())
		{
			try {
				pObject->reconnect();
			}
			catch (const Poco::Exception& e)
			{
				// Ignore connect error. c->isConnected() can be used to determine if the connection is valid.
			}
		}
	}

	void deactivateObject(MongoDB::ReplicaSetConnection::Ptr pObject)
	{
		// No action needed - keep connection alive for reuse
	}

	void destroyObject(MongoDB::ReplicaSetConnection::Ptr pObject)
	{
		// Connection is destroyed automatically when Ptr goes out of scope
	}

private:
	MongoDB::ReplicaSet& _replicaSet;
	MongoDB::ReadPreference _readPreference;
	Poco::Timespan _connectTimeout;
	Poco::Timespan _socketTimeout;
	bool _hasTimeouts = false;
};


namespace MongoDB {


class MongoDB_API PooledReplicaSetConnection
	/// Helper class for borrowing and returning a ReplicaSetConnection
	/// automatically from a pool.
	///
	/// This class uses RAII to automatically return the connection to the
	/// pool when it goes out of scope.
	///
	/// Note: The connection pool must outlive the PooledReplicaSetConnection instance.
{
public:
	explicit PooledReplicaSetConnection(Poco::ObjectPool<ReplicaSetConnection, ReplicaSetConnection::Ptr>& pool):
		_pool(&pool)
	{
		_connection = _pool->borrowObject();
	}

	virtual ~PooledReplicaSetConnection()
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

	ReplicaSetConnection::Ptr operator->()
		/// Returns the pointer to the connection. Access to a member
		/// through a null pointer throws a NullPointerException.
	{
		return _connection;
	}

	ReplicaSetConnection& operator*()
		/// Returns the connection.
		///
		/// Throws a NullPointerException if isNull() is true.
	{
		return *_connection;
	}

	[[nodiscard]] explicit operator ReplicaSetConnection::Ptr ()
		/// Returns the pointer to the connection, which is null if isNull() is true.
	{
		return _connection;
	}

	// Disable copy to prevent unwanted release of resources
	PooledReplicaSetConnection(const PooledReplicaSetConnection&) = delete;
	PooledReplicaSetConnection& operator=(const PooledReplicaSetConnection&) = delete;

	// Enable move semantics
	PooledReplicaSetConnection(PooledReplicaSetConnection&& other) noexcept;
	PooledReplicaSetConnection& operator=(PooledReplicaSetConnection&& other) noexcept;

private:
	Poco::ObjectPool<ReplicaSetConnection, ReplicaSetConnection::Ptr>* _pool;
	ReplicaSetConnection::Ptr _connection;
};


} } // namespace Poco::MongoDB


#endif // MongoDB_ReplicaSetPoolableConnectionFactory_INCLUDED
