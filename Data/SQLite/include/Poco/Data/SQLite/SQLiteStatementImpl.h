//
// SQLiteStatementImpl.h
//
// Library: Data/SQLite
// Package: SQLite
// Module:  SQLiteStatementImpl
//
// Definition of the SQLiteStatementImpl class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Data_SQLite_SQLiteStatementImpl_INCLUDED
#define Data_SQLite_SQLiteStatementImpl_INCLUDED


#include "Poco/Data/SQLite/SQLite.h"
#include "Poco/Data/SQLite/Binder.h"
#include "Poco/Data/SQLite/Extractor.h"
#include "Poco/Data/StatementImpl.h"
#include "Poco/Data/MetaColumn.h"
#include "Poco/SharedPtr.h"


extern "C"
{
	struct sqlite3;
	struct sqlite3_stmt;
}


namespace Poco::Data::SQLite {


class SQLite_API SQLiteStatementImpl: public Poco::Data::StatementImpl
	/// Implements statement functionality needed for SQLite
{
public:
	SQLiteStatementImpl(Poco::Data::SessionImpl& rSession, sqlite3* pDB);
		/// Creates the SQLiteStatementImpl.

	~SQLiteStatementImpl() override;
		/// Destroys the SQLiteStatementImpl.

protected:
	[[nodiscard]] std::size_t columnsReturned() const override;
		/// Returns number of columns returned by query.

	[[nodiscard]] int affectedRowCount() const override;
		/// Returns the number of affected rows.
		/// Used to find out the number of rows affected by insert, delete or update.
		/// For a query, it is the number of rows extracted by the last statement of a script.
		/// All changes are counted, even if they are later undone by a ROLLBACK or ABORT.
		/// Changes associated with creating and dropping tables are not counted.

	[[nodiscard]] const MetaColumn& metaColumn(std::size_t pos) const override;
		/// Returns column meta data.

	[[nodiscard]] bool hasNext() override;
		/// Returns true if a call to next() will return data.
		/// Throws NotConnectedException if the statement was paused by a limit
		/// and the session has closed its connection since, even if the session
		/// has been opened again.

	[[nodiscard]] std::size_t next() override;
		/// Retrieves the next row from the resultset and returns 1.
		/// Will throw, if the resultset is empty.

	[[nodiscard]] bool canBind() const override;
		/// Returns true if a valid statement is set and we can bind.

	[[nodiscard]] bool canCompile() const override;
		/// Returns true if statement can compile.

	void compileImpl() override;
		/// Compiles the statement, doesn't bind yet.
		/// Returns true if the statement was successfully compiled.
		/// The way SQLite handles batches of statmeents is by compiling
		/// one at a time and returning a pointer to the next one.
		/// The remainder of the statement is kept in a string
		/// buffer pointed to by _pLeftover member.

	void bindImpl() override;
		/// Binds parameters

	void resetImpl() override;
		/// Resets connector-specific state before re-execution.

	[[nodiscard]] AbstractExtraction::ExtractorPtr extractor() override;
		/// Returns the concrete extractor used by the statement.

	[[nodiscard]] AbstractBinding::BinderPtr binder() override;
		/// Returns the concrete binder used by the statement.

private:
	void clear();
		/// Removes the _pStmt

	using BinderPtr        = Poco::SharedPtr<Binder>;
	using ExtractorPtr     = Poco::SharedPtr<Extractor>;
	using Bindings         = Poco::Data::AbstractBindingVec;
	using Extractions      = Poco::Data::AbstractExtractionVec;
	using MetaColumnVec    = std::vector<Poco::Data::MetaColumn>;
	using MetaColumnVecVec = std::vector<MetaColumnVec>;
	using StrPtr           = Poco::SharedPtr<std::string>;
	using BindIt           = Bindings::iterator;

	sqlite3*         _pDB;
	sqlite3_stmt*    _pStmt = nullptr;
	bool             _stepCalled = false;
	int              _nextResponse = 0;
	BinderPtr        _pBinder;
	ExtractorPtr     _pExtractor;
	MetaColumnVecVec _columns;
	int              _affectedRowCount = POCO_SQLITE_INV_ROW_CNT;
	StrPtr           _pLeftover;
	BindIt           _bindBegin;
	bool             _canBind = false;
	bool             _isExtracted = false;
	bool             _canCompile = true;

	static constexpr int POCO_SQLITE_INV_ROW_CNT = -1;
};


//
// inlines
//
inline AbstractExtraction::ExtractorPtr SQLiteStatementImpl::extractor()
{
	return _pExtractor;
}


inline AbstractBinding::BinderPtr SQLiteStatementImpl::binder()
{
	return _pBinder;
}


inline bool SQLiteStatementImpl::canBind() const
{
	return _canBind;
}


inline bool SQLiteStatementImpl::canCompile() const
{
	return _canCompile;
}


} // namespace Poco::Data::SQLite


#endif // Data_SQLite_SQLiteStatementImpl_INCLUDED
