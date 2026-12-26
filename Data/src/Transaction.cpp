//
// Transaction.cpp
//
// Library: Data
// Package: DataCore
// Module:  Transaction
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/Transaction.h"
#include "Poco/Exception.h"


namespace Poco::Data {


Transaction::Transaction(Poco::Data::Session& rSession, Poco::Logger* pLogger):
	_rSession(rSession),
	_pLogger(pLogger),
	_autoCommit(_rSession.hasFeature("autoCommit") ? _rSession.getFeature("autoCommit") : false)
{
	begin();
}


Transaction::Transaction(Poco::Data::Session& rSession, bool start):
	_rSession(rSession),
	_autoCommit(_rSession.hasFeature("autoCommit") ? _rSession.getFeature("autoCommit") : false)
{
	if (start) begin();
}


Transaction::~Transaction()
{
	rollbackIfActive(false);
}


void Transaction::rollbackIfActive(bool restoreAutoCommit)
{
	try
	{
		bool inTransaction = _rSession.isTransaction();
		if (!_rSession.isConnected())
		{
			// The transaction ended with the connection; there is nothing to roll back.
			if (inTransaction && _pLogger != nullptr)
				_pLogger->debug("Not rolling back transaction: session is not connected.");
			return;
		}
		if (inTransaction)
		{
			try
			{
				if (_pLogger != nullptr)
					_pLogger->debug("Rolling back transaction.");

				_rSession.rollback();
			}
			catch (Poco::Exception& exc)
			{
				if (_pLogger != nullptr)
					_pLogger->error("Error while rolling back database transaction: %s", exc.displayText());
			}
			catch (...)
			{
				if (_pLogger != nullptr)
					_pLogger->error("Error while rolling back database transaction.");
			}
		}

		// Restore auto-commit even if rollback() threw (the dtor documents restoring
		// it on destruction). Separate try/catch so a rollback error cannot skip it;
		// restore errors are swallowed/logged.
		if (_autoCommit && (inTransaction || restoreAutoCommit))
		{
			try
			{
				_rSession.setFeature("autoCommit", true);
			}
			catch (Poco::Exception& exc)
			{
				if (_pLogger != nullptr)
					_pLogger->error("Error while restoring auto-commit: %s", exc.displayText());
			}
			catch (...)
			{
				if (_pLogger != nullptr)
					_pLogger->error("Error while restoring auto-commit.");
			}
		}
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void Transaction::begin()
{
	if (!_rSession.isTransaction())
	{
		// On an auto-commit session SessionImpl::begin() throws, so turn auto-commit
		// off for the duration of the transaction; it is restored (only if it was on
		// to begin with) by commit(), rollback() and the destructor. Captured per
		// session in the ctor, so sessions already in manual-commit mode are untouched.
		if (_autoCommit)
			_rSession.setFeature("autoCommit", false);
		try
		{
			_rSession.begin();
		}
		catch (...)
		{
			// begin() failed (e.g. connection error): restore auto-commit so a pooled
			// session is not returned in manual-commit mode. The ctor is unwinding, so
			// the destructor will not run to restore it. Best-effort; ignore errors.
			if (_autoCommit)
			{
				try { _rSession.setFeature("autoCommit", true); }
				catch (...) {}
			}
			throw;
		}
	}
	else
		throw InvalidAccessException("Transaction in progress.");
}


void Transaction::execute(const std::string& sql, bool doCommit)
{
	if (!_rSession.isTransaction()) begin();
	_rSession << sql, Keywords::now;
	if (doCommit) commit();
}


bool Transaction::execute(const std::vector<std::string>& sql)
{
	return execute(sql, nullptr);
}

bool Transaction::execute(const std::vector<std::string>& sql, std::string* info)
{
	try
	{
		std::vector<std::string>::const_iterator it = sql.begin();
		std::vector<std::string>::const_iterator end = sql.end();
		for (; it != end; ++it)	execute(*it, it + 1 == end ? true : false);
		return true;
	}
	catch (Exception& ex)
	{
		if (_pLogger != nullptr) _pLogger->log(ex);
		if(info != nullptr) *info = ex.displayText();
	}

	rollback();
	return false;
}


void Transaction::commit()
{
	if (_pLogger != nullptr)
		_pLogger->debug("Committing transaction.");

	_rSession.commit();
	if (_autoCommit)
		_rSession.setFeature("autoCommit", true);
}


void Transaction::rollback()
{
	if (_pLogger != nullptr)
		_pLogger->debug("Rolling back transaction.");

	_rSession.rollback();
	if (_autoCommit)
		_rSession.setFeature("autoCommit", true);
}


} // namespace Poco::Data
