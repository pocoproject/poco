//
// SesssionHandle.h
//
// Library: Data/PostgreSQL
// Package: PostgreSQL
// Module:  SessionHandle
//
// Definition of the SessionHandle class.
//
// Copyright (c) 2015, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SQL_PostgreSQL_SessionHandle_INCLUDED
#define SQL_PostgreSQL_SessionHandle_INCLUDED


#include "Poco/Data/PostgreSQL/PostgreSQL.h"
#include "Poco/Mutex.h"
#include "Poco/Types.h"
#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <libpq-fe.h>


namespace Poco::Data::PostgreSQL {


class SessionParameters
	/// PostgreSQL session parameters
{
public:
	enum class HowToDisplay
	{
		HTD_ASIS,   // as is
		HTD_HIDE,   // do not display (e.g. passwords)
		HID_DEBUG   // debug use only
	};

	using enum HowToDisplay;

	SessionParameters(const std::string& aKeyword,
		const std::string& anEnvironmentVariable,
		const std::string& aCompiledDefault,
		const std::string& aCurrentValue,
		const std::string& aDisplayLabel,
		const std::string& aHowToDisplay,
		int aDisplaySize);

	~SessionParameters();

	[[nodiscard]] std::string keyword() const;
	[[nodiscard]] std::string enviromentVariable() const;
	[[nodiscard]] std::string compiledDefault() const;
	[[nodiscard]] std::string currentValue() const;
	[[nodiscard]] std::string displayLabel() const;
	[[nodiscard]] HowToDisplay howToDisplay() const;
	[[nodiscard]] int displaySize() const;

private:
	std::string _keyword;                  // The keyword of the option
	std::string _environmentVariable;      // Fallback environment variable name
	std::string _compiledDefault;          // Fallback compiled in default value
	std::string _currentValue;             // Option's current value, or NULL
	std::string _displayLabel;             // Label for field in a connect dialog
	HowToDisplay _howToDisplay = HTD_ASIS; // Indicates how to display this field
	int _displaySize;                      // Field size in characters for connect dialog
};


using SessionParametersMap = std::map<std::string, SessionParameters>;


class PostgreSQL_API SessionHandle
	/// PostgreSQL connection(session) handle
{
public:
	using Counter = std::atomic<Poco::UInt32>;
		/// The type of the counter that generation() returns.

	explicit SessionHandle();
		/// Creates session handle

	SessionHandle(const SessionHandle&) = delete;
	SessionHandle& operator= (const SessionHandle&) = delete;

	~SessionHandle();
		/// Destroy handle, close connection

	void connect(const std::string& aConnectionString);
		/// Connect to server

	void connect(const char* aConnectionString);

	void connect(const char* aHost, const char* aUser, const char* aPassword, const char* aDatabase, unsigned short aPort, unsigned int aConnectionTimeout);

	[[nodiscard]] bool isConnected() const;
		/// is a connection established?

	void disconnect();
		/// Close connection

	bool reset();
		/// reset the connection

	[[nodiscard]] std::string lastError() const;
		/// last error on the connection

	void startTransaction();
		/// Start transaction

	[[nodiscard]] bool isTransaction() const;
		/// Returns true iff a transaction is a transaction is in progress, false otherwise.
		/// Returns false once the connection is lost, because the server ends the transaction then.

	void commit();
		/// Commit transaction

	void rollback();
		/// Rollback trabsaction
		/// Sends nothing to the server when no transaction block is open there.

	[[nodiscard]] bool isAutoCommit() const;
		/// is the connection in auto commit mode?

	void autoCommit(bool val);
		/// is the connection in auto commit mode?

	[[nodiscard]] bool isAsynchronousCommit() const;
		/// is the connection in Asynchronous commit mode?

	void setAsynchronousCommit(bool aShouldAsynchronousCommit = true);
		/// is the connection in Asynchronous commit mode?

	void cancel();
		/// Attempts to cancel in-process statements
		/// Throws StatementException if the cancel request cannot be sent.

	void setTransactionIsolation(Poco::UInt32 aTI);
		/// Sets the transaction isolation level.

	[[nodiscard]] Poco::UInt32 transactionIsolation() const;
		/// Returns the transaction isolation level.

	[[nodiscard]] static bool hasTransactionIsolation(Poco::UInt32 aTI);
		/// Returns true iff the transaction isolation level corresponding
		/// to the supplied bitmask is supported.

	void deallocatePreparedStatement(const std::string& aPreparedStatementToDeAllocate);
		/// deallocates a previously prepared statement

	[[nodiscard]] std::shared_ptr<const Counter> generation() const;
		/// Returns the number of times a connection of the handle has been
		/// closed or reset. The server frees the prepared statements of a
		/// connection with it, so a statement prepared before the number
		/// changed must not be executed or deallocated.

	[[nodiscard]] int serverVersion() const;
		/// remote server version

	[[nodiscard]] int serverProcessID() const;
		/// the process ID of the remotee server process

	[[nodiscard]] int protocoVersion() const;
		/// the protocol version between the client and the server

	[[nodiscard]] std::string clientEncoding() const;
		/// returns the client encoding

	[[nodiscard]] std::string parameterStatus(const std::string& param) const;
		/// Returns the value configured on the server for the given parameter.

	[[nodiscard]] int libpqVersion() const;
		/// returns the version of libpq

	[[nodiscard]] static SessionParametersMap connectionDefaultParameters();
		/// returns the default parameters used on a connection

	[[nodiscard]] SessionParametersMap connectionParameters() const;
		/// returns the parameters used on the connection

	[[nodiscard]] std::string connectionString() const;
		/// returns the string used to connect

	[[nodiscard]] operator PGconn* ();
		/// Get the PostgreSQL connection pointer

	[[nodiscard]] Poco::FastMutex& mutex();
		/// Get the sessionHandle mutex to protect the connection pointer

private:
	[[nodiscard]] static SessionParametersMap setConnectionInfoParameters(PQconninfoOption* aConnectionInfoOptionsPtr);

	void deallocateStoredPreparedStatements();

	void deallocatePreparedStatementNoLock(const std::string& aPreparedStatementToDeAllocate);
	[[nodiscard]] bool isConnectedNoLock() const;
	[[nodiscard]] std::string lastErrorNoLock() const;

private:
	mutable Poco::FastMutex   _sessionMutex;
	PGconn*                   _pConnection = nullptr;
	std::string               _connectionString;
	bool                      _inTransaction = false;
	bool                      _isAsynchronousCommit = false;
	Poco::UInt32              _tranactionIsolationLevel;
	std::vector <std::string> _preparedStatementsToBeDeallocated;
	std::shared_ptr<Counter>  _pGeneration;

//	static const std::string POSTGRESQL_READ_UNCOMMITTED;  // NOT SUPPORTED
	static const std::string POSTGRESQL_READ_COMMITTED;
	static const std::string POSTGRESQL_REPEATABLE_READ;
	static const std::string POSTGRESQL_SERIALIZABLE;
};


//
// inlines
//


inline SessionParameters::SessionParameters(const std::string& aKeyword,
	const std::string& anEnvironmentVariable,
	const std::string& aCompiledDefault,
	const std::string& aCurrentValue,
	const std::string& aDisplayLabel,
	const std::string& aHowToDisplay,
	int aDisplaySize):_keyword(aKeyword),
		_environmentVariable(anEnvironmentVariable),
		_compiledDefault(aCompiledDefault),
		_currentValue(aCurrentValue),
		_displayLabel(aDisplayLabel),
		_displaySize(aDisplaySize)
{
	if (aHowToDisplay == "*")
	{
		_howToDisplay = HTD_HIDE;
	}

	if (aHowToDisplay == "D")
	{
		_howToDisplay = HID_DEBUG;
	}
}


inline SessionParameters::~SessionParameters() = default;


inline std::string SessionParameters::keyword() const
{
	return _keyword;
}


inline std::string SessionParameters::enviromentVariable() const
{
	return _environmentVariable;
}


inline std::string SessionParameters::compiledDefault() const
{
	return _compiledDefault;
}


inline std::string SessionParameters::currentValue() const
{
	return _currentValue;
}


inline std::string SessionParameters::displayLabel() const
{
	return _displayLabel;
}


inline SessionParameters::HowToDisplay SessionParameters::howToDisplay() const
{
	return _howToDisplay;
}

inline int SessionParameters::displaySize() const
{
	return _displaySize;
}


inline SessionHandle::operator PGconn * ()
{
	return _pConnection;
}


inline Poco::FastMutex& SessionHandle::mutex()
{
	return _sessionMutex;
}


inline std::string SessionHandle::connectionString() const
{
	return _connectionString;
}


inline std::shared_ptr<const SessionHandle::Counter> SessionHandle::generation() const
{
	return _pGeneration;
}


inline bool SessionHandle::isTransaction() const
{
	Poco::FastMutex::ScopedLock mutexLocker(_sessionMutex);

	return _inTransaction && isConnectedNoLock();
}


inline bool SessionHandle::isAsynchronousCommit() const
{
	return _isAsynchronousCommit;
}


} // namespace Poco::Data::PostgreSQL


#endif // SQL_PostgreSQL_SessionHandle_INCLUDED
