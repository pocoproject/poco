//
// SessionImpl.h
//
// Library: Data/SQLite
// Package: SQLite
// Module:  SessionImpl
//
// Definition of the SessionImpl class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_SQLite_SessionImpl_INCLUDED
#define Data_SQLite_SessionImpl_INCLUDED


#include "Poco/Data/SQLite/SQLite.h"
#include "Poco/Data/SQLite/Utility.h"
#include "Poco/Data/SQLite/Connector.h"
#include "Poco/Data/SQLite/Binder.h"
#include "Poco/Data/AbstractSessionImpl.h"
#include "Poco/SharedPtr.h"
#include "Poco/Mutex.h"
#include "Poco/Condition.h"


extern "C"
{
	struct sqlite3;
}


namespace Poco::Data::SQLite {


class SQLite_API SessionImpl: public Poco::Data::AbstractSessionImpl<SessionImpl>
	/// Implements SessionImpl interface.
{
public:
	explicit SessionImpl(const std::string& fileName,
		std::size_t loginTimeout = LOGIN_TIMEOUT_DEFAULT);
		/// Creates the SessionImpl. Opens a connection to the database.
		/// Throws RangeException if the login timeout in milliseconds does not fit into an int.

	~SessionImpl() override;
		/// Destroys the SessionImpl.

	[[nodiscard]] Poco::SharedPtr<Poco::Data::StatementImpl> createStatementImpl() override;
		/// Returns an SQLite StatementImpl.

	void open(const std::string& connect = "") override;
		/// Opens a connection to the Database.
		///
		/// An in-memory system database (sys), with a single table (dual)
		/// containing single field (dummy) is attached to the database.
		/// The in-memory system database is used to force change count
		/// to be reset to zero on every new query (or batch of queries)
		/// execution. Without this functionality, select statements
		/// executions that do not return any rows return the count of
		/// changes effected by the most recent insert, update or delete.
		/// In-memory system database can be queried and updated but can not
		/// be dropped. It may be used for other purposes
		/// in the future.
		///
		/// Throws InvalidAccessException if the session is already connected.

	void close() override;
		/// Closes the session.
		/// Disables the callbacks registered with the connection first (see
		/// Utility::registerUpdateHandler()), then rolls back a transaction in
		/// progress without notifying it. The transaction is rolled back before
		/// close() returns, also while statements compiled on the connection
		/// still exist.
		///
		/// Waits until no isAutoCommit() of another thread uses the connection.
		///
		/// A statement paused by a limit is not continued on a connection opened
		/// later: its next execution throws NotConnectedException, and the one
		/// after that runs the query again from the start. Until it is executed
		/// again on an open session, reset or destroyed, such a statement keeps
		/// the read lock of the closed connection, which can make writes of other
		/// connections, also of the session opened again, fail with
		/// DBLockedException.

	void reset() override;
		/// Disables the callbacks registered with the connection, so that a
		/// pooled session goes back to its pool without them.

	[[nodiscard]] bool isConnected() const override;
		/// Returns true if connected, false otherwise.

	void setConnectionTimeout(std::size_t timeout) override;
		/// Sets the session connection timeout value.
		/// Timeout value is in seconds.
		/// The connections opened later by open() or reconnect() get it too.
		/// Throws RangeException if the timeout in milliseconds does not fit into an int.
		/// Throws NullPointerException if the session is not connected.

	[[nodiscard]] std::size_t getConnectionTimeout() const override;
		/// Returns the session connection timeout value.
		/// Timeout value is in seconds.

	void begin() override;
		/// Starts a transaction.

	void commit() override;
		/// Commits and ends a transaction.

	void rollback() override;
		/// Aborts a transaction.

	[[nodiscard]] bool canTransact() const override;
		/// Returns true if session has transaction capabilities.

	[[nodiscard]] bool canAutoBegin() const override;
		/// Returns false. SQLite disables autocommit when a transaction is
		/// already open, including one started with SQL BEGIN or SAVEPOINT.

	[[nodiscard]] bool isTransaction() const override;
		/// Returns true iff a transaction is a transaction is in progress, false otherwise.
		/// Returns false once the session is closed.

	void setTransactionIsolation(Poco::UInt32 ti) override;
		/// Sets the transaction isolation level.
		/// Warning! In order to use TRANSACTION_READ_UNCOMMITTED isolation level, it is important
		/// to keep in mind that enableSharedCache() and setThreadMode() affect connection lock behavior.
		/// Eg. TRANSACTION_READ_UNCOMMITTED with enableSharedCache() and setThreadMode(THREAD_MODE_MULTI)
		/// in a multiple thread, shared connection and custom code for table-lock exceptions scenario,
		/// multiple connections on the same thread with TRANSACTION_READ_UNCOMMITTED will throw
		/// "database locked" exception.

	[[nodiscard]] Poco::UInt32 getTransactionIsolation() const override;
		/// Returns the transaction isolation level.

	[[nodiscard]] bool hasTransactionIsolation(Poco::UInt32 ti) const override;
		/// Returns true iff the transaction isolation level corresponding
		/// to the supplied bitmask is supported.

	[[nodiscard]] bool isTransactionIsolation(Poco::UInt32 ti) const override;
		/// Returns true iff the transaction isolation level corresponds
		/// to the supplied bitmask.

	void autoCommit(const std::string&, bool val);
		/// Sets autocommit property for the session.

	[[nodiscard]] bool isAutoCommit(const std::string& name="") const;
		/// Returns autocommit property value.
		/// Returns true if the session is not connected: without a connection,
		/// no transaction can be open.
		///
		/// Does not lock the session mutex, which close(), begin() and the other
		/// functions that change the connection hold while they wait for SQLite to
		/// lock it, so a callback that SQLite calls with the connection locked (see
		/// Utility::registerUpdateHandler()) can call it.

	void setTransactionType(TransactionType transactionType);
		/// Sets begin transaction type for the session.

	[[nodiscard]] TransactionType getTransactionType() const;
		/// Returns begin transaction type.

	[[nodiscard]] const std::string& connectorName() const override;
		/// Returns the name of the connector.

	[[nodiscard]] Poco::Any getHandle(const std::string& name = "") const;
		/// Returns the native handle of the current connection, the "handle"
		/// property. Like isAutoCommit(), does not lock the session mutex, so a
		/// callback that SQLite calls with the connection locked can call it, also
		/// through Utility::dbHandle().

protected:
	void setConnectionTimeout(const std::string& prop, const Poco::Any& value);
		/// Sets the "connectionTimeout" property, the timeout in seconds, given as
		/// an int, the type getConnectionTimeout(prop) returns, or as a std::size_t.

	[[nodiscard]] Poco::Any getConnectionTimeout(const std::string& prop) const;
		/// Returns the "connectionTimeout" property, the timeout in seconds, as an int.

	void setTransactionType(const std::string &prop, const Poco::Any& value);
	[[nodiscard]] Poco::Any getTransactionType(const std::string& prop) const;

private:
	void setName();

	[[nodiscard]] static int busyTimeout(std::size_t timeout);
		/// Returns the timeout in seconds as the SQLite busy timeout in milliseconds.
		/// Throws RangeException if it does not fit into an int.

	[[nodiscard]] sqlite3* handle() const;
		/// Returns the handle of the current connection, or nullptr
		/// if the session is not connected.

	std::string _connector;
	sqlite3*    _pDB = nullptr;
	bool        _connected = false;
	bool        _isTransaction = false;
	TransactionType _transactionType = TransactionType::DEFERRED;
	int         _timeout;
	mutable
	Poco::Mutex _mutex;
	mutable Poco::FastMutex _handleMutex;
		/// Guards _pDB, the "handle" property and _handleUsers for handle(), getHandle()
		/// and isAutoCommit(); open() and close() change _pDB and the property under both
		/// mutexes. No SQLite function is called with it held.
	mutable int _handleUsers = 0;
		/// The isAutoCommit() calls that use the connection without a lock; close()
		/// waits on _handleReleased until there are none before it closes the connection.
	mutable Poco::Condition _handleReleased;
	static const std::string DEFERRED_BEGIN_TRANSACTION;
	static const std::string EXCLUSIVE_BEGIN_TRANSACTION;
	static const std::string IMMEDIATE_BEGIN_TRANSACTION;
	static const std::string COMMIT_TRANSACTION;
	static const std::string ABORT_TRANSACTION;
	static const std::string SQLITE_READ_UNCOMMITTED;
	static const std::string SQLITE_READ_COMMITTED;
	Poco::UInt32 _transactionIsolationLevel = Session::TRANSACTION_READ_COMMITTED;

	friend class SQLiteStatementImpl;
};


//
// inlines
//
inline bool SessionImpl::canTransact() const
{
	return true;
}


inline bool SessionImpl::canAutoBegin() const
{
	return false;
}


inline bool SessionImpl::isTransaction() const
{
	return _isTransaction;
}


inline const std::string& SessionImpl::connectorName() const
{
	return _connector;
}


inline std::size_t SessionImpl::getConnectionTimeout() const
{
	return static_cast<std::size_t>(_timeout/1000);
}

inline TransactionType SessionImpl::getTransactionType() const
{
	return _transactionType;
}

} // namespace Poco::Data::SQLite


#endif // Data_SQLite_SessionImpl_INCLUDED
