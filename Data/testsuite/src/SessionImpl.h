//
// SessionImpl.h
//
// Definition of the SessionImpl class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_Test_SessionImpl_INCLUDED
#define Data_Test_SessionImpl_INCLUDED


#include "Poco/Data/AbstractSessionImpl.h"
#include "Poco/Data/StatementImpl.h"
#include "Poco/SharedPtr.h"
#include "Poco/Event.h"
#include "Binder.h"
#include <atomic>


namespace Poco::Data::Test {


class SessionImpl: public Poco::Data::AbstractSessionImpl<SessionImpl>
	/// A no-op implementation of SessionImpl for testing.
{
public:
	explicit SessionImpl(const std::string& init,
		std::size_t timeout = LOGIN_TIMEOUT_DEFAULT);
		/// Creates the SessionImpl. Opens a connection to the database.

	~SessionImpl() override;
		/// Destroys the SessionImpl.

	StatementImpl::Ptr createStatementImpl() override;
		/// Returns an test StatementImpl.

	void open(const std::string& connectionString = "") override;
		/// Opens the session.

	void close() override;
		/// Closes the session.

	void reset() override;
		/// Reset connection with dababase and clears session state, but without disconnecting

	bool isConnected() const override;
		/// Returns true if session is connected to the database,
		/// false otherwise.

	void setConnectionTimeout(std::size_t timeout) override;
		/// Sets the session connection timeout value.

	std::size_t getConnectionTimeout() const override;
		/// Returns the session connection timeout value.

	void begin() override;
		/// Starts a transaction.

	void commit() override;
		/// Commits and ends a transaction.

	void rollback() override;
		/// Aborts a transaction.

	bool canTransact() const override;
		/// Returns true if session has transaction capabilities.

	bool isTransaction() const override;
		/// Returns true iff a transaction is a transaction is in progress, false otherwise.

	void setTransactionIsolation(Poco::UInt32) override;
		/// Sets the transaction isolation level.

	Poco::UInt32 getTransactionIsolation() const override;
		/// Returns the transaction isolation level.

	bool hasTransactionIsolation(Poco::UInt32) const override;
		/// Returns true iff the transaction isolation level corresponding
		/// to the supplied bitmask is supported.

	bool isTransactionIsolation(Poco::UInt32) const override;
		/// Returns true iff the transaction isolation level corresponds
		/// to the supplied bitmask.

	const std::string& connectorName() const override;
		/// Returns the name of the connector.

	void setConnected(const std::string& name, bool value);
	bool getConnected(const std::string& name) const;
		/// Sets/gets the connected property.
		/// This is normally done by implementation
		/// when a database connection loss is detected.

	void setF(const std::string& name, bool value);
	bool getF(const std::string& name) const;
	void setThrowOnHasNext(const std::string& name, bool value);
	bool getThrowOnHasNext(const std::string& name) const;
	void setThrowOnBegin(const std::string& name, bool value);
	bool getThrowOnBegin(const std::string& name) const;
	void setThrowOnRollback(const std::string& name, bool value);
	bool getThrowOnRollback(const std::string& name) const;
	void setP(const std::string& name, const Poco::Any& value);
	Poco::Any getP(const std::string& name) const;

	static void holdNextRollback();
		/// Makes the next rollback() of a SessionImpl wait until releaseRollback() is called.

	[[nodiscard]] static bool waitUntilRollbackHeld(long milliseconds);
		/// Waits until the rollback held by holdNextRollback() waits.
		/// Returns false if it does not within the given time.

	static void releaseRollback();
		/// Lets the held rollback go on, and cancels a hold that no rollback has reached yet.

private:
	static std::atomic<bool> _holdRollback;
	static Poco::Event       _rollbackHeld;
	static Poco::Event       _rollbackReleased;

	bool         _f = false;
	bool         _throwOnHasNext = false;
	bool         _throwOnBegin = false;
	bool         _throwOnRollback = false;
	Poco::Any    _p;
	bool         _connected = true;
	bool         _inTransaction = false;
	std::string  _connectionString;
};


} // namespace Poco::Data::Test


#endif // Data_Test_SessionImpl_INCLUDED
