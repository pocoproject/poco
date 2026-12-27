//
// StatementExecutor.h
//
// Library: Data/PostgreSQL
// Package: PostgreSQL
// Module:  StatementExecutor
//
// Definition of the StatementExecutor class.
//
// Copyright (c) 2015, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SQL_PostgreSQL_StatementExecutor_INCLUDED
#define SQL_PostgreSQL_StatementExecutor_INCLUDED


#include "Poco/Data/PostgreSQL/PostgreSQLException.h"
#include "Poco/Data/PostgreSQL/PostgreSQLTypes.h"
#include "Poco/Data/PostgreSQL/SessionHandle.h"
#include "Poco/Data/MetaColumn.h"
#include <libpq-fe.h>
#include <string>
#include <vector>


namespace Poco::Data::PostgreSQL {


class StatementExecutor
	/// PostgreSQL statement executor.
{
public:
	enum State
	{
		STMT_INITED,
		STMT_COMPILED,
		STMT_EXECUTED
	};

	explicit StatementExecutor(SessionHandle& aSessionHandle, bool binaryExtraction);
		/// Creates the StatementExecutor.

	StatementExecutor(const StatementExecutor&) = delete;
	StatementExecutor& operator= (const StatementExecutor&) = delete;

	~StatementExecutor();
		/// Destroys the StatementExecutor.

	[[nodiscard]] State state() const;
		/// Returns the current state.

	void prepare(const std::string& aSQLStatement);
		/// Prepares the statement for execution.

	void bindParams(const InputParameterVector& anInputParameterVector);
		/// Binds the params - REQUIRED if the statement has input parameters/placeholders
		/// Pointer and list elements must stay valid for the lifetime of the StatementExecutor!
		/// Throws NotConnectedException if the connection that prepared the statement
		/// has been closed, even if the session has been opened again since.

	void execute();
		/// Executes the statement.
		/// Throws NotConnectedException if the connection that prepared the statement
		/// has been closed, even if the session has been opened again since.

	[[nodiscard]] bool fetch();
		/// Fetches the data for the current row

	[[nodiscard]] std::size_t getAffectedRowCount() const;
		/// get the count of rows affected by the statement

	[[nodiscard]] std::size_t columnsReturned() const;
		/// get the count of columns returned by the statement

	[[nodiscard]] const MetaColumn& metaColumn(std::size_t aPosition) const;
		/// Returns the reference to the specified metacolumn - 0 based

	[[nodiscard]] const OutputParameter& resultColumn(std::size_t aPosition) const;
		/// Returns the reference to the specified result - 0 based

	[[nodiscard]] operator PGresult* ();
		/// Cast operator to native result handle type.

	void checkValid() const;
		/// Throws NotConnectedException if the connection that prepared the
		/// statement has been closed or reset, even if the session has been
		/// opened again since: the server has freed the prepared statement.

private:
	void clearResults();

	[[nodiscard]] bool isValid() const;
		/// Returns true if the connection that prepared the statement is
		/// still open. Once it has been closed or reset, the server has
		/// freed the prepared statement, even if the session has been
		/// opened again since.

private:
	using ColVec = std::vector<MetaColumn>;
	using GenerationPtr = std::shared_ptr<const SessionHandle::Counter>;

	SessionHandle& _sessionHandle;
	GenerationPtr  _pGeneration;
	Poco::UInt32   _generation;
	bool           _binaryExtraction;
	State          _state = STMT_INITED;
	PGresult*      _pResultHandle = nullptr;
	std::string    _SQLStatement;
	std::string    _preparedStatementName;	// UUID based to allow multiple prepared statements per transaction.
	std::size_t    _countPlaceholdersInSQLStatement = 0;
	ColVec         _resultColumns;

	InputParameterVector  _inputParameterVector;
	OutputParameterVector _outputParameterVector;
	std::size_t           _currentRow = 0;		// current row of the result
	std::size_t           _affectedRowCount = 0;
};


//
// inlines
//


inline StatementExecutor::operator PGresult* ()
{
	return _pResultHandle;
}


inline bool StatementExecutor::isValid() const
{
	return *_pGeneration == _generation;
}


} // namespace Poco::Data::PostgreSQL


#endif // SQL_PostgreSQL_StatementExecutor_INCLUDED
