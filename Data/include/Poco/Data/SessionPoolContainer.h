//
// SessionPoolContainer.h
//
// Library: Data
// Package: SessionPooling
// Module:  SessionPoolContainer
//
// Definition of the SessionPoolContainer class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_SessionPoolContainer_INCLUDED
#define Data_SessionPoolContainer_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Data/Session.h"
#include "Poco/Data/SessionPool.h"
#include "Poco/String.h"
#include "Poco/Mutex.h"


namespace Poco::Data {


class Data_API SessionPoolContainer
	/// This class implements container of session pools.
{
public:
	SessionPoolContainer();
		/// Creates the SessionPoolContainer for sessions with the given session parameters.

	SessionPoolContainer(const SessionPoolContainer&) = delete;
	SessionPoolContainer& operator = (const SessionPoolContainer&) = delete;

	~SessionPoolContainer();
		/// Destroys the SessionPoolContainer.

	void add(SessionPool* pPool);
		/// Adds existing session pool to the container.
		/// Throws SessionPoolExistsException if pool already exists.

	Session add(const std::string& sessionKey,
		const std::string& connectionString,
		int minSessions = 1,
		int maxSessions = 32,
		int idleTime = 60);
		/// Adds a new session pool to the container and returns a Session from
		/// newly created pool. If pool already exists, request to add is silently
		/// ignored and session is returned from the existing pool.

	[[nodiscard]] bool has(const std::string& name) const;
		/// Returns true if the requested name exists, false otherwise.

	[[nodiscard]] bool isActive(const std::string& sessionKey,
		const std::string& connectionString = "") const;
		/// Returns true if the session is active (i.e. not shut down).
		/// If connectionString is empty string, sessionKey must be a
		/// fully qualified session name as registered with the pool
		/// container.

	[[nodiscard]] Session get(const std::string& name);
		/// Returns the requested Session.
		/// Throws NotFoundException if session is not found.

	[[nodiscard]] SessionPool& getPool(const std::string& name);
		/// Returns a SessionPool reference.
		/// Throws NotFoundException if session is not found.

	void remove(const std::string& name);
		/// Removes a SessionPool.

	[[nodiscard]] int count() const;
		/// Returns the number of session pols in the container.

	void shutdown();
		/// Shuts down all the held pools.

private:
	using SessionPoolMap = std::map<std::string, AutoPtr<SessionPool>, Poco::CILess>;

	SessionPoolMap  _sessionPools;
	mutable Poco::FastMutex _mutex;
};


inline bool SessionPoolContainer::has(const std::string& name) const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _sessionPools.find(name) != _sessionPools.end();
}


inline void SessionPoolContainer::remove(const std::string& name)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_sessionPools.erase(name);
}


inline int SessionPoolContainer::count() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return static_cast<int>(_sessionPools.size());
}


} // namespace Poco::Data


#endif // Data_SessionPoolContainer_INCLUDED
