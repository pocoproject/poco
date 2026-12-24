//
// Statement.cpp
//
// Library: Data
// Package: DataCore
// Module:  Statement
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef POCO_DATA_NO_SQL_PARSER
#include "SQLParser.h"
#endif
#include "Poco/Data/Statement.h"
#include "Poco/Data/DataException.h"
#include "Poco/Data/Extraction.h"
#include "Poco/Data/Session.h"
#include "Poco/Data/Bulk.h"
#include "Poco/Any.h"
#include "Poco/Tuple.h"
#include "Poco/ActiveMethod.h"
#include <algorithm>
#include <atomic>
#include <utility>


namespace Poco::Data {


namespace {
	class ExecutionClaim
		/// Claims the execution of a StatementImpl for its lifetime, so that only one execution
		/// of the implementation runs at a time, also through copies of a Statement used in other
		/// threads. The state of the implementation cannot tell: an execution that the thread
		/// pool has not started yet leaves it unchanged, and a running execution sets it to done
		/// or paused before it ends.
	{
	public:
		ExecutionClaim() = delete;
		POCO_NODISCARD_CTOR explicit ExecutionClaim(std::atomic<bool>& executing);
			/// Claims the execution.
			/// Throws InvalidAccessException if another execution of the implementation runs.

		~ExecutionClaim();
			/// Ends the claim, unless release() has handed it over.

		ExecutionClaim(const ExecutionClaim&) = delete;
		ExecutionClaim& operator = (const ExecutionClaim&) = delete;
		ExecutionClaim(ExecutionClaim&&) = delete;
		ExecutionClaim& operator = (ExecutionClaim&&) = delete;

		void release() noexcept;
			/// Hands the claim over to an asynchronous execution, which ends it when it ends.

	private:
		std::atomic<bool>& _executing;
		bool               _claimed = true;
	};


	ExecutionClaim::ExecutionClaim(std::atomic<bool>& executing):
		_executing(executing)
	{
		if (_executing.exchange(true)) throw InvalidAccessException("Statement still executing.");
	}


	ExecutionClaim::~ExecutionClaim()
	{
		if (_claimed) _executing = false;
	}


	void ExecutionClaim::release() noexcept
	{
		_claimed = false;
	}


	class AsyncExecRunnable: public Poco::ActiveRunnableBase
		/// Runs an asynchronous execution of a StatementImpl. It holds the
		/// StatementImpl while the execution runs, so that a Statement destroyed
		/// in the meantime does not destroy it, and lets it go before it reports
		/// the result, so that the result never holds it.
	{
	public:
		AsyncExecRunnable() = delete;
		AsyncExecRunnable(StatementImpl::Ptr pImpl, std::atomic<bool>& executing, bool reset,
			const Statement::Result& result);
		~AsyncExecRunnable() override = default;
		AsyncExecRunnable(const AsyncExecRunnable&) = delete;
		AsyncExecRunnable& operator = (const AsyncExecRunnable&) = delete;
		AsyncExecRunnable(AsyncExecRunnable&&) = delete;
		AsyncExecRunnable& operator = (AsyncExecRunnable&&) = delete;

		void run() override;

	private:
		std::size_t execute();
			/// Executes the StatementImpl and ends the claim on its execution that the Statement
			/// has handed over (see ExecutionClaim), whether the execution returns or throws.
			/// The claim ends here because reporting the result in run() can throw as well.

		StatementImpl::Ptr _pImpl;
		std::atomic<bool>& _executing;
		bool               _reset;
		Statement::Result  _result;
	};


	AsyncExecRunnable::AsyncExecRunnable(StatementImpl::Ptr pImpl, std::atomic<bool>& executing, bool reset,
			const Statement::Result& result):
		_pImpl(std::move(pImpl)),
		_executing(executing),
		_reset(reset),
		_result(result)
	{
	}


	void AsyncExecRunnable::run()
	{
		ActiveRunnableBase::Ptr guard(this, false); // ensure automatic release when done
		try
		{
			// execute() comes first: new allocates before it evaluates its initializer,
			// so an allocation failure would skip execute() and never end the claim
			const std::size_t rows = execute();
			_result.data(new std::size_t(rows));
		}
		catch (Exception& e)
		{
			_result.error(e);
		}
		catch (std::exception& e)
		{
			_result.error(e.what());
		}
		catch (...)
		{
			_result.error("unknown exception");
		}
		// once wait() returns, only Statements hold the implementation
		_pImpl.reset();
		_result.notify();
	}


	std::size_t AsyncExecRunnable::execute()
	{
		try
		{
			const std::size_t rows = _pImpl->execute(_reset);
			_executing = false;
			return rows;
		}
		catch (...)
		{
			_executing = false;
			throw;
		}
	}


	bool hasExtractions(const AbstractExtractionVecVec& extractors)
		/// Returns true if an extraction is registered for any data set.
	{
		for (const auto& extractions: extractors)
		{
			if (!extractions.empty()) return true;
		}
		return false;
	}


	bool hasExtraction(const AbstractExtractionVecVec& extractors, bool bulk)
		/// Returns true if an extraction with isBulk() == bulk is registered for
		/// any data set. The bulk mode flags alone do not tell: a non-bulk binding
		/// resets them (StatementImpl::forbidBulk()).
	{
		for (const auto& extractions: extractors)
		{
			for (const auto& pExtraction: extractions)
			{
				if (pExtraction->isBulk() == bulk) return true;
			}
		}
		return false;
	}


	bool hasBinding(const AbstractBindingVec& bindings, bool bulk)
		/// Returns true if a binding with isBulk() == bulk is registered.
	{
		for (const auto& pBinding: bindings)
		{
			if (pBinding->isBulk() == bulk) return true;
		}
		return false;
	}
} // namespace


Statement::Statement(StatementImpl::Ptr pImpl):
#ifndef POCO_DATA_NO_SQL_PARSER
	_pParseResult(new Parser::SQLParserResult()),
#endif
	_pImpl(pImpl)
{
	poco_check_ptr (pImpl);
}


Statement::Statement(Session& session)
{
	reset(session);
}


Statement::Statement(const Statement& stmt):
	_pParseResult(stmt._pParseResult),
	_parseError(stmt._parseError),
	_pImpl(stmt._pImpl),
	_async(stmt._async),
	_pResult(stmt._pResult),
	_arguments(stmt._arguments),
	_pRowFormatter(stmt._pRowFormatter),
	_stmtString(stmt._stmtString)
{
}


Statement::Statement(Statement&& stmt) noexcept:
	_pParseResult(std::move(stmt._pParseResult)),
	_parseError(std::move(stmt._parseError)),
	_pImpl(std::move(stmt._pImpl)),
	_async(stmt._async),
	_pResult(std::move(stmt._pResult)),
	_arguments(std::move(stmt._arguments)),
	_pRowFormatter(std::move(stmt._pRowFormatter)),
	_stmtString(std::move(stmt._stmtString))
{
	stmt.clear();
}


Statement::~Statement() = default;


void Statement::clear() noexcept
{
	_pImpl.reset();
	_async = false;
	_pResult = nullptr;
	_arguments.clear();
	_pRowFormatter = nullptr;
	_stmtString.clear();
	_pParseResult = nullptr;
	_parseError.clear();
}


Statement& Statement::operator = (const Statement& stmt)
{
	Statement tmp(stmt);
	swap(tmp);
	return *this;
}


Statement& Statement::operator = (Statement&& stmt) noexcept
{
	if (&stmt == this) return *this;

	_pParseResult = std::move(stmt._pParseResult);
	_parseError = std::move(stmt._parseError);
	_pImpl = std::move(stmt._pImpl);
	_async = stmt._async;
	_pResult = std::move(stmt._pResult);
	_arguments = std::move(stmt._arguments);
	_pRowFormatter = std::move(stmt._pRowFormatter);
	_stmtString = std::move(stmt._stmtString);
	stmt.clear();

	return *this;
}

void Statement::swap(Statement& other) noexcept
{
	using std::swap;
	swap(_pParseResult, other._pParseResult);
	swap(_parseError, other._parseError);
	swap(_pImpl, other._pImpl);
	swap(_async, other._async);
	swap(_pResult, other._pResult);
	_arguments.swap(other._arguments);
	swap(_pRowFormatter, other._pRowFormatter);
	swap(_stmtString, other._stmtString);
}


Statement& Statement::reset(Session& session)
{
	Statement stmt(session.createStatementImpl());
	swap(stmt);
	return *this;
}


Statement& Statement::reset()
{
	Statement stmt(_pImpl->session().createStatementImpl());
	swap(stmt);
	return *this;
}

Optional<std::size_t> Statement::statementsCount() const
{
	Optional<std::size_t> ret;
#ifndef POCO_DATA_NO_SQL_PARSER
	if (isParsed())
		ret = _pParseResult->size();
#endif
	return ret;
}


Optional<bool> Statement::parse()
{
	Optional<bool> result;
#ifndef POCO_DATA_NO_SQL_PARSER
	_pParseResult->reset();
	_parseError.clear();
	if (_stmtString.empty()) static_cast<void>(toString());
	if (!_stmtString.empty())
	{
		Parser::SQLParser::parse(_stmtString, _pParseResult.get());
		result = _pParseResult->isValid();
		if (!result.value())
		{
			Poco::format(_parseError, "%s (line %d, pos %d)",
				std::string(_pParseResult->errorMsg()),
				_pParseResult->errorLine(),
				_pParseResult->errorColumn());
		}
	}
#endif
	return result;
}


#ifndef POCO_DATA_NO_SQL_PARSER

bool Statement::isParsed() const
{
	return _pImpl->session().shouldParse() && _pParseResult->isValid();
}


bool Statement::isType(unsigned int type) const
{
	const auto st = static_cast<Parser::StatementType>(type);
	std::size_t sz = _pParseResult->size();
	if (sz)
	{
		for (std::size_t i = 0; i < sz; ++i)
		{
			if (_pParseResult->getStatement(i)->type() != st)
				return false;
		}
		return true;
	}
	return false;
}


bool Statement::hasType(unsigned int type) const
{
	const auto st = static_cast<Parser::StatementType>(type);
	for (std::size_t i = 0; i < _pParseResult->size(); ++i)
	{
		if (_pParseResult->getStatement(i)->type() == st)
			return true;
	}
	return false;
}


#endif //  POCO_DATA_NO_SQL_PARSER


const std::string& Statement::parseError()
{
	return _parseError;
}


Optional<bool> Statement::isSelect() const
{
#ifndef POCO_DATA_NO_SQL_PARSER
	if (isParsed())
		return isType(Parser::StatementType::kStmtSelect);
	else return Optional<bool>();
#else
	return Optional<bool>();
#endif
}


Optional<bool> Statement::isInsert() const
{
#ifndef POCO_DATA_NO_SQL_PARSER
	if (isParsed())
		return isType(Parser::StatementType::kStmtInsert);
	else return Optional<bool>();
#else
	return Optional<bool>();
#endif
}


Optional<bool> Statement::isUpdate() const
{
#ifndef POCO_DATA_NO_SQL_PARSER
	if (isParsed())
		return isType(Parser::StatementType::kStmtUpdate);
	else return Optional<bool>();
#else
	return Optional<bool>();
#endif
}


Optional<bool> Statement::isDelete() const
{
#ifndef POCO_DATA_NO_SQL_PARSER
	if (isParsed())
		return isType(Parser::StatementType::kStmtDelete);
	else return Optional<bool>();
#else
	return Optional<bool>();
#endif
}


Optional<bool> Statement::hasSelect() const
{
#ifndef POCO_DATA_NO_SQL_PARSER
	if (isParsed())
		return hasType(Parser::StatementType::kStmtSelect);
	else return Optional<bool>();
#else
	return Optional<bool>();
#endif
}


Optional<bool> Statement::hasInsert() const
{
#ifndef POCO_DATA_NO_SQL_PARSER
	if (isParsed())
		return hasType(Parser::StatementType::kStmtInsert);
	else return Optional<bool>();
#else
	return Optional<bool>();
#endif
}


Optional<bool> Statement::hasUpdate() const
{
#ifndef POCO_DATA_NO_SQL_PARSER
	if (isParsed())
		return hasType(Parser::StatementType::kStmtUpdate);
	else return Optional<bool>();
#else
	return Optional<bool>();
#endif
}


Optional<bool> Statement::hasDelete() const
{
#ifndef POCO_DATA_NO_SQL_PARSER
	if (isParsed())
		return hasType(Parser::StatementType::kStmtDelete);
	else return Optional<bool>();
#else
	return Optional<bool>();
#endif
}


void Statement::formatQuery()
{
	if (_arguments.size())
	{
		_pImpl->formatSQL(_arguments);
		_arguments.clear();
	}
}


void Statement::checkBeginTransaction()
{
	SessionImpl& session = _pImpl->session();
	if (session.canAutoBegin() && !session.isTransaction() && !session.isAutocommit())
	{
		if (!session.isConnected()) return;
		if (session.shouldParse())
		{
			// only a statement that parsed as SELECT runs without a transaction;
			// one that does not parse may write
			auto result = parse();
			if (!(result.isSpecified() && result.value() && isSelect().value()))
				session.begin();
		} else
		{
			session.begin();
		}
	}
}


std::size_t Statement::execute(bool reset)
{
	Mutex::ScopedLock lock(_mutex);
	ExecutionClaim claim(_pImpl->_executing);
	bool isDone = done();
	if (initialized() || paused() || isDone)
	{
		formatQuery();
		checkBeginTransaction();

		if (!isAsync())
		{
			if (isDone) _pImpl->reset();
			return _pImpl->execute(reset);
		}
		else
		{
			doAsyncExec();
			claim.release();
			return 0;
		}
	}
	else throw InvalidAccessException("Statement still executing.");
}


void Statement::executeDirect(const std::string& query)
{
	Mutex::ScopedLock lock(_mutex);
	ExecutionClaim claim(_pImpl->_executing);
	bool isDone = done();
	bool isPaused = paused();
	if (initialized() || isPaused || isDone)
	{
		if (isAsync()) throw InvalidAccessException("Cannot be executed async.");

		formatQuery();
		// The query replaces the text of the statement, so the transaction is
		// decided on the query: parse() reads the text cached in _stmtString.
		_stmtString = query;
		try
		{
			checkBeginTransaction();
			// a paused execution is abandoned, like a finished one
			if (isDone || isPaused) _pImpl->reset();
			_pImpl->executeDirect(query);
		}
		catch (...)
		{
			// parse() reads the text of the statement again
			_stmtString.clear();
			throw;
		}
	}
	else throw InvalidAccessException("Statement still executing.");
}


const Statement::Result& Statement::executeAsync(bool reset)
{
	Mutex::ScopedLock lock(_mutex);
	ExecutionClaim claim(_pImpl->_executing);
	if (initialized() || paused() || done())
	{
		const Result& result = doAsyncExec(reset);
		claim.release();
		return result;
	}
	else
		throw InvalidAccessException("Statement still executing.");
}


const Statement::Result& Statement::doAsyncExec(bool reset)
{
	if (done()) _pImpl->reset();
	Result result(new ActiveResultHolder<std::size_t>());
	ResultPtr pResult(new Result(result));
	ActiveRunnableBase::Ptr pRunnable(new AsyncExecRunnable(_pImpl, _pImpl->_executing, reset, result));
	ActiveStarter<StatementImpl>::start(_pImpl.get(), pRunnable);
	// nothing below may throw: the started execution owns the claim
	_pResult = std::move(pResult);
	return *_pResult;
}


void Statement::setAsync(bool async)
{
	_async = async;
}


std::size_t Statement::wait(long milliseconds)
{
	if (_pResult == nullptr) return 0;
	bool success = true;
	if (WAIT_FOREVER != milliseconds)
		success = _pResult->tryWait(milliseconds);
	else
		_pResult->wait();

	if (_pResult->exception() != nullptr)
		_pResult->exception()->rethrow();
	else if (!success)
		throw TimeoutException("Statement timed out.");

	return _pResult->data();
}


const std::string& Statement::getStorage() const
{
	switch (storage())
	{
	case STORAGE_VECTOR:
		return StatementImpl::VECTOR;
	case STORAGE_LIST:
		return StatementImpl::LIST;
	case STORAGE_DEQUE:
		return StatementImpl::DEQUE;
	case STORAGE_UNKNOWN:
		return StatementImpl::UNKNOWN;
	}

	throw IllegalStateException("Invalid storage setting.");
}


Statement& Statement::operator , (Manipulator manip)
{
	manip(*this);
	return *this;
}


Statement& Statement::addBind(AbstractBinding::Ptr pBind)
{
	if (pBind->isBulk())
	{
		if (!_pImpl->isBulkSupported())
			throw InvalidAccessException("Bulk not supported by this session.");

		if(_pImpl->bulkBindingAllowed() && !hasBinding(_pImpl->_bindings, false))
			_pImpl->setBulkBinding();
		else
			throw InvalidAccessException("Bulk and non-bulk binding modes can not be mixed.");
	}
	else if (hasBinding(_pImpl->_bindings, true))
		throw InvalidAccessException("Bulk and non-bulk binding modes can not be mixed.");
	else _pImpl->forbidBulk();

	_pImpl->addBind(pBind);
	return *this;
}


Statement& Statement::addExtract(AbstractExtraction::Ptr pExtract)
{
	if (pExtract->isBulk())
	{
		if (!_pImpl->isBulkSupported())
			throw InvalidAccessException("Bulk not supported by this session.");

		if(_pImpl->bulkExtractionAllowed() && !hasExtraction(_pImpl->_extractors, false))
		{
			Bulk b(pExtract->getLimit());
			_pImpl->setBulkExtraction(b);
		}
		else
			throw InvalidAccessException("Bulk and non-bulk extraction modes can not be mixed.");
	}
	else if (hasExtraction(_pImpl->_extractors, true))
		throw InvalidAccessException("Bulk and non-bulk extraction modes can not be mixed.");
	else _pImpl->forbidBulk();

	_pImpl->addExtract(pExtract);
	return *this;
}


Statement& Statement::operator , (const Limit& extrLimit)
{
	if ((_pImpl->isBulkExtraction() || hasExtraction(_pImpl->_extractors, true)) &&
		_pImpl->extractionLimit() != extrLimit)
		throw InvalidArgumentException("Limit for bulk extraction already set.");

	_pImpl->setExtractionLimit(extrLimit);
	return *this;
}


Statement& Statement::operator , (const Range& extrRange)
{
	if (_pImpl->isBulkExtraction() || hasExtraction(_pImpl->_extractors, true))
		throw InvalidAccessException("Can not set range for bulk extraction.");

	_pImpl->setExtractionLimit(extrRange.lower());
	_pImpl->setExtractionLimit(extrRange.upper());
	return *this;
}


Statement& Statement::operator , (const Bulk& bulk)
{
	if (!_pImpl->isBulkSupported())
			throw InvalidAccessException("Bulk not supported by this session.");

	if (0 == _pImpl->extractions().size() &&
		0 == _pImpl->bindings().size() &&
		_pImpl->bulkExtractionAllowed() &&
		_pImpl->bulkBindingAllowed())
	{
		_pImpl->setBulkExtraction(bulk);
		_pImpl->setBulkBinding();
	}
	else
		throw InvalidAccessException("Can not set bulk operations.");

	return *this;
}


Statement& Statement::operator , (BulkFnType)
{
	if (hasExtractions(_pImpl->_extractors) || !_pImpl->_bindings.empty())
		throw InvalidAccessException("Can not set bulk operations.");

	const Limit& limit(_pImpl->extractionLimit());
	if (limit.isHardLimit() ||
		limit.isLowerLimit() ||
		Limit::LIMIT_UNLIMITED == limit.value())
	{
		throw InvalidAccessException("Bulk is only allowed with limited extraction,"
			"non-hard and zero-based limits.");
	}

	Bulk bulk(limit);
	_pImpl->setBulkExtraction(bulk);
	_pImpl->setBulkBinding();

	return *this;
}


Session Statement::session()
{
	Poco::AutoPtr<SessionImpl> ps(&impl()->session(), true);
	return Session(ps);
}


} // namespace Poco::Data
