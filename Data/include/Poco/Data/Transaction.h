//
// Transaction.h
//
// Library: Data
// Package: DataCore
// Module:  Transaction
//
// Definition of the Transaction class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//



#ifndef Data_Transaction_INCLUDED
#define Data_Transaction_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/Data/Session.h"
#include "Poco/Logger.h"


namespace Poco::Data {


class Data_API Transaction
	/// Transaction helps with transactions in domain logic.
	/// When a Transaction object is created, it first checks whether a
	/// transaction is in progress. If not, a new transaction is started.
	/// When the Transaction is destroyed, and commit() has been called,
	/// nothing is done; otherwise the transaction is rolled back.
	///
	/// If the session is in auto-commit mode when the Transaction is created,
	/// auto-commit is disabled for the duration of the transaction and restored
	/// when it ends (commit(), rollback() or destruction). This lets a
	/// Transaction be used directly on a default (auto-commit) session.
{
public:
	POCO_NODISCARD_CTOR explicit Transaction(Poco::Data::Session& session, Poco::Logger* pLogger = nullptr);
		/// Creates the Transaction and starts it, using the given database session and logger.

	POCO_NODISCARD_CTOR Transaction(Poco::Data::Session& session, bool start);
		/// Creates the Transaction, using the given database session.
		/// If start is true, transaction is started, otherwise begin() must be called
		/// to start the transaction.

	template <typename T>
	Transaction(Poco::Data::Session& rSession, T& t, Poco::Logger* pLogger = nullptr):
		_rSession(rSession),
		_pLogger(pLogger),
		_autoCommit(_rSession.hasFeature("autoCommit") ? _rSession.getFeature("autoCommit") : false)
		/// Creates the Transaction, using the given database session, transactor and logger.
		/// The transactor type must provide operator () overload taking non-const Session
		/// reference as an argument.
		///
		/// When transaction is created using this constructor, it is executed and
		/// committed automatically. If no error occurs, rollback is disabled and does
		/// not occur at destruction time. If an error occurs resulting in exception being
		/// thrown, the transaction is rolled back and exception propagated to calling code.
		/// The rollback is skipped on a session that is not connected, and an error in it is logged and never replaces the transactor's exception.
		/// On a connected session, auto-commit is switched back on if it was on, also when the transactor has ended the transaction itself.
		///
		/// Example usage:
		///
		/// struct Transactor
		/// {
		///		void operator () (Session& session) const
		///		{
		///			// do something ...
		///		}
		/// };
		///
		/// Transactor tr;
		/// Transaction tn(session, tr);
	{
		try { transact(t); }
		catch (...)
		{
			if (_pLogger != nullptr) _pLogger->error("Error executing transaction.");
			rollbackIfActive(true);
			throw;
		}
	}

	Transaction(const Transaction&) = delete;
	Transaction& operator = (const Transaction&) = delete;

	~Transaction();
		/// Destroys the Transaction.
		/// Rolls back the current database transaction if it has not been committed
		/// (by calling commit()), or rolled back (by calling rollback()).
		///
		/// If an exception is thrown during rollback, the exception is logged
		/// and no further action is taken.
		/// On a session that is not connected, nothing is rolled back: the transaction ended with the connection.

	void setIsolation(Poco::UInt32 ti);
		/// Sets the transaction isolation level.

	[[nodiscard]] Poco::UInt32 getIsolation();
		/// Returns the transaction isolation level.

	[[nodiscard]] bool hasIsolation(Poco::UInt32 ti);
		/// Returns true iff the transaction isolation level corresponding
		/// to the supplied bitmask is supported.

	[[nodiscard]] bool isIsolation(Poco::UInt32 ti);
		/// Returns true iff the transaction isolation level corresponds
		/// to the supplied bitmask.

	void execute(const std::string& sql, bool doCommit = true);
		/// Executes and, if doCommit is true, commits the transaction.
		/// Passing true value for commit disables rollback during destruction
		/// of this Transaction object.

	bool execute(const std::vector<std::string>& sql);
		/// Executes all the SQL statements supplied in the vector and, after the last
		/// one is successfully executed, commits the transaction and returns true.
		/// If an error occurs during execution, transaction is rolled back and false is returned.
		/// Passing true value for commit disables rollback during destruction
		/// of this Transaction object.

	bool execute(const std::vector<std::string>& sql, std::string* info);
		/// Executes all the SQL statements supplied in the vector and, after the last
		/// one is successfully executed, commits the transaction and returns true.
		/// If an error occurs during execution, transaction is rolled back false is returned
		/// and info pointer is assigned to a std::string containing the error message.
		/// Passing true value for commit disables rollback during destruction
		/// of this Transaction object.

	template <typename T>
	void transact(T& t)
		/// Executes the transactor and, unless transactor throws an exception,
		/// commits the transaction.
	{
		if (!isActive()) begin();
		t(_rSession);
		commit();
	}

	void commit();
		/// Commits the current transaction.

	void rollback();
		/// Rolls back the current transaction.

	[[nodiscard]] bool isActive();
		/// Returns false after the transaction has been committed or rolled back,
		/// true if the transaction is ongoing.

	void setLogger(Poco::Logger* pLogger);
		/// Sets the logger for this transaction.
		/// Transaction does not take the ownership of the pointer.

private:
	void begin();
		/// Starts a transaction on the session, disabling auto-commit first if it
		/// was enabled. Throws InvalidAccessException if a transaction is already
		/// in progress.

	void rollbackIfActive(bool restoreAutoCommit);
		/// Rolls back the transaction if it is in progress on a connected session,
		/// and then restores auto-commit if it was on; with restoreAutoCommit, also
		/// when no transaction is in progress. Logs errors instead of throwing them.

	Session _rSession;
	Logger* _pLogger = nullptr;
	bool _autoCommit = false;
		/// Auto-commit state captured at construction. Auto-commit is disabled for
		/// the duration of the transaction and restored to this value by commit(),
		/// rollback() and the destructor — only when it was originally enabled.
};


inline bool Transaction::isActive()
{
	return _rSession.isTransaction();
}


inline void Transaction::setIsolation(Poco::UInt32 ti)
{
	_rSession.setTransactionIsolation(ti);
}


inline Poco::UInt32 Transaction::getIsolation()
{
	return _rSession.getTransactionIsolation();
}


inline bool Transaction::hasIsolation(Poco::UInt32 ti)
{
	return _rSession.isTransactionIsolation(ti);
}


inline bool Transaction::isIsolation(Poco::UInt32 ti)
{
	return _rSession.isTransactionIsolation(ti);
}


inline void Transaction::setLogger(Poco::Logger* pLogger)
{
	_pLogger = pLogger;
}


} // namespace Poco::Data


#endif // Data_Transaction_INCLUDED
