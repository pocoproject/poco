//
// SesssionHandle.cpp
//
// Library: Data/MySQL
// Package: MySQL
// Module:  SessionHandle
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/MySQL/SessionHandle.h"
#include "Poco/Data/DataException.h"
#ifdef POCO_OS_FAMILY_UNIX
#include <pthread.h>
#endif


#if LIBMYSQL_VERSION_ID >= 80000
using my_bool = bool; // Workaround to make library work with MySQL client 8.0 as well as earlier versions
#endif


#define POCO_MYSQL_VERSION_NUMBER ((NDB_VERSION_MAJOR<<16) | (NDB_VERSION_MINOR<<8) | (NDB_VERSION_BUILD&0xFF))


namespace Poco::Data::MySQL {


#ifdef POCO_OS_FAMILY_UNIX
class ThreadCleanupHelper
{
public:
	ThreadCleanupHelper()
	{
		if (pthread_key_create(&_key, &ThreadCleanupHelper::cleanup) != 0)
			throw Poco::SystemException("cannot create TLS key for mysql cleanup");
	}

	void init()
	{
		if (pthread_setspecific(_key, reinterpret_cast<void*>(1)))
			throw Poco::SystemException("cannot set TLS key for mysql cleanup");
	}

	static ThreadCleanupHelper& instance()
	{
		static ThreadCleanupHelper tch;
		return tch;
	}

	static void cleanup(void* data)
	{
		mysql_thread_end();
	}

private:
	pthread_key_t _key;
};


#endif


SessionHandle::SessionHandle(MYSQL* mysql): _pGeneration(std::make_shared<Counter>(0))
{
	init(mysql);
#ifdef POCO_OS_FAMILY_UNIX
	ThreadCleanupHelper::instance().init();
#endif
}


void SessionHandle::init(MYSQL* mysql)
{
	if (_pHandle == nullptr)
	{
		_pHandle = mysql_init(mysql);
		if (_pHandle == nullptr)
			throw ConnectionException("mysql_init error");
	}
}


SessionHandle::~SessionHandle()
{
	close();
}


void SessionHandle::options(mysql_option opt)
{
	poco_check_ptr (_pHandle);
	if (mysql_options(_pHandle, opt, nullptr) != 0)
		throw ConnectionException("mysql_options error", _pHandle);
}


void SessionHandle::options(mysql_option opt, bool b)
{
	poco_check_ptr (_pHandle);
	my_bool tmp = b;
	if (mysql_options(_pHandle, opt, &tmp) != 0)
		throw ConnectionException("mysql_options error", _pHandle);
}


void SessionHandle::options(mysql_option opt, const char* c)
{
	poco_check_ptr (_pHandle);
	if (mysql_options(_pHandle, opt, c) != 0)
		throw ConnectionException("mysql_options error", _pHandle);
}


void SessionHandle::options(mysql_option opt, unsigned int i)
{
	poco_check_ptr (_pHandle);
#if (POCO_MYSQL_VERSION_NUMBER < 0x050108)
	const char* tmp = reinterpret_cast<const char*>(&i);
#else
	const void* tmp = static_cast<const void*>(&i);
#endif
	if (mysql_options(_pHandle, opt, tmp) != 0)
		throw ConnectionException("mysql_options error", _pHandle);
}


void SessionHandle::connect(const char* host, const char* user, const char* password, const char* db, unsigned int port)
{
	poco_check_ptr (_pHandle);
	if (mysql_real_connect(_pHandle, host, user, password, db, port, nullptr, 0) == nullptr)
	{
		// free the handle, so that nothing reads the state a failed connect leaves in it
		ConnectionFailedException exc(mysql_error(_pHandle));
		close();
		throw exc;
	}
}


void SessionHandle::close()
{
	if (_pHandle != nullptr)
	{
		// mysql_close() detaches the statements of the connection
		++*_pGeneration;
		mysql_close(_pHandle);
		_pHandle = nullptr;
	}
}


void SessionHandle::startTransaction()
{
	poco_check_ptr (_pHandle);
	int rc = mysql_query(_pHandle, "BEGIN");
	if (rc != 0)
	{
		// retry if connection lost
		int err = mysql_errno(_pHandle);
		if (err == 2006 /* CR_SERVER_GONE_ERROR */ || err == 2013 /* CR_SERVER_LOST */)
		{
			rc = mysql_query(_pHandle, "BEGIN");
		}
	}
	if (rc != 0) throw TransactionException("Start transaction failed.", _pHandle);
}


void SessionHandle::commit()
{
	poco_check_ptr (_pHandle);
	if (mysql_commit(_pHandle) != 0)
		throw TransactionException("Commit failed.", _pHandle);
}


void SessionHandle::rollback()
{
	poco_check_ptr (_pHandle);
	if (mysql_rollback(_pHandle) != 0)
		throw TransactionException("Rollback failed.", _pHandle);
}


void SessionHandle::autoCommit(bool val)
{
	poco_check_ptr (_pHandle);
	if (mysql_autocommit(_pHandle, val) != 0)
		throw TransactionException("Setting autocommit mode failed.", _pHandle);
}


void SessionHandle::reset()
{
	poco_check_ptr (_pHandle);
#if ((defined (MYSQL_VERSION_ID)) && (MYSQL_VERSION_ID >= 50700)) || ((defined (MARIADB_PACKAGE_VERSION_ID)) && (MARIADB_PACKAGE_VERSION_ID >= 30000))
	if (mysql_reset_connection(_pHandle) != 0)
#else
	if (mysql_refresh(_pHandle, REFRESH_TABLES | REFRESH_STATUS | REFRESH_THREADS | REFRESH_READ_LOCK) != 0)
#endif
		throw TransactionException("Reset connection failed.", _pHandle);

	// mysql_reset_connection() sets the character set of the session to the
	// server's default, while the client library keeps the one of the connection.
	if (mysql_set_character_set(_pHandle, mysql_character_set_name(_pHandle)) != 0)
		throw TransactionException("Setting the character set after the reset failed.", _pHandle);
}


bool SessionHandle::ping()
{
	poco_check_ptr (_pHandle);
	int rc = mysql_ping(_pHandle);
	return rc == 0;
}


} // namespace Poco::Data::MySQL
