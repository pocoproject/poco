//
// SQLFuzz.cpp
//
// Feeds an SQL script to a Poco::Data SQLite session and walks the
// resulting RecordSet so Statement, Extractor and Var conversion run
// on attacker-controlled SQL.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Data/SQLite/Connector.h"
#include "Poco/Data/SQLite/Utility.h"
#include "Poco/Data/DataException.h"
#include "Poco/Data/RecordSet.h"
#include "Poco/Data/Session.h"
#include "Poco/Data/Statement.h"
#include "Poco/Exception.h"
#include "Poco/String.h"
#include "sqlite3.h"
#include <cstddef>
#include <cstdint>
#include <ctime>
#include <string>


using namespace Poco::Data;
using Poco::Data::SQLite::Utility;


namespace
{

	constexpr std::size_t MAX_INPUT_BYTES = 4096;
	constexpr int PROGRESS_OPS_PER_CALLBACK = 10;
	constexpr unsigned PROGRESS_STEP_BUDGET = 2000;
	constexpr unsigned AUTHORIZER_CALL_BUDGET = 2000;
	constexpr int LIMIT_LENGTH = 1024;
	constexpr int LIMIT_VDBE_OP = 25000;
	constexpr int LIMIT_LIKE_PATTERN = 32;
	constexpr sqlite3_uint64 DISABLED_OPTIMIZATIONS = ~sqlite3_uint64{0};
	// Also bounds the expansion of nested views, which ALTER TABLE repeats
	// without calling the authorizer.
	constexpr sqlite3_int64 HARD_HEAP_LIMIT = 1000000;
	// 2000-01-01 12:00:00 UTC as a Julian day number, and the same
	// instant in the milliseconds that xCurrentTimeInt64 reports.
	constexpr double CONSTANT_TIME_JULIAN = 2451545.0;
	constexpr sqlite3_int64 CONSTANT_TIME_MS = 210866760000000LL + 946728000000LL;


	int constantCurrentTime(sqlite3_vfs*, double* pNow)
		/// Returns the constant time for xCurrentTime.
	{
		*pNow = CONSTANT_TIME_JULIAN;
		return 0;
	}


	int constantCurrentTimeInt64(sqlite3_vfs*, sqlite3_int64* pNow)
		/// Returns the constant time for xCurrentTimeInt64.
	{
		*pNow = CONSTANT_TIME_MS;
		return 0;
	}


	int constantLocaltime(const void* pTime, void* pTm)
		/// Converts the time like gmtime_r() does, so that the
		/// localtime and utc modifiers cannot read the time zone of
		/// the host.
	{
		const std::time_t clock = *static_cast<const std::time_t*>(pTime);
		if (gmtime_r(&clock, static_cast<std::tm*>(pTm)) == nullptr)
			return 1;
		return 0;
	}


	int onProgress(void* pBudget)
		/// Aborts the statement when the remaining step budget reaches zero.
	{
		auto* left = static_cast<unsigned*>(pBudget);
		if (*left == 0)
			return 1;
		--(*left);
		return 0;
	}


	int onAuthorize(void* pBudget, int, const char*, const char*, const char*, const char*)
		/// Limits how many statements and subqueries a script compiles,
		/// including trigger bodies, which are compiled again for each
		/// statement that fires them.  Denies the statement when the
		/// budget is used up.
	{
		auto* left = static_cast<unsigned*>(pBudget);
		if (*left == 0)
			return SQLITE_DENY;
		--(*left);
		return SQLITE_OK;
	}


	void boundSession(Session& session, unsigned& stepsLeft, unsigned& authorizerCallsLeft)
		/// Bounds the work on the session: ATTACH disabled, the size of
		/// strings, BLOBs and rows, the program size and the LIKE pattern
		/// length limited, and budgets for the progress handler and the
		/// authorizer.  Disables the optional query optimizations, because
		/// flattening copies the expressions of nested views and can make
		/// them very large.
	{
		Utility::setAttachedLimit(session, 0);

		sqlite3* pDB = Utility::dbHandle(session);
		sqlite3_limit(pDB, SQLITE_LIMIT_LENGTH, LIMIT_LENGTH);
		sqlite3_limit(pDB, SQLITE_LIMIT_VDBE_OP, LIMIT_VDBE_OP);
		sqlite3_limit(pDB, SQLITE_LIMIT_LIKE_PATTERN_LENGTH, LIMIT_LIKE_PATTERN);

		sqlite3_progress_handler(pDB, PROGRESS_OPS_PER_CALLBACK, onProgress, &stepsLeft);
		sqlite3_set_authorizer(pDB, onAuthorize, &authorizerCallsLeft);
		sqlite3_test_control(SQLITE_TESTCTRL_OPTIMIZATIONS, pDB, DISABLED_OPTIMIZATIONS);
	}


	void clearTempStoreDirectory(Session& session)
		/// Drops any temp_store_directory the script may have set.  Removes
		/// the authorizer first, because it denies the PRAGMA when its
		/// budget is used up.
	{
		sqlite3_set_authorizer(Utility::dbHandle(session), nullptr, nullptr);
		try
		{
			Statement pragma(session);
			pragma << "PRAGMA temp_store_directory=''";
			pragma.execute();
		}
		catch (const DataException&)
		{
		}
		catch (const Poco::SyntaxException&)
		{
		}
		catch (const Poco::NotFoundException&)
		{
		}
	}


	void readRecordSet(Statement& stmt)
		/// Walks every row and column; non-NULL values go through Var to string.
	{
		RecordSet rs(stmt);
		const std::size_t rows = rs.rowCount();
		const std::size_t cols = rs.columnCount();
		for (std::size_t row = 0; row < rows; ++row)
		{
			for (std::size_t col = 0; col < cols; ++col)
			{
				if (rs.isNull(col, row))
					continue;
				const std::string value = rs.value(col, row).convert<std::string>();
			}
		}
	}


	struct RegisterConnector
		/// One-time connector registration, run on the first input, on
		/// a clock and a local-time conversion that the input cannot
		/// change: the default VFS is wrapped by one that returns a
		/// constant time, so that date('now') and CURRENT_TIME cannot
		/// take another path a second later, and localtime conversions
		/// go through gmtime, so that the localtime and utc modifiers
		/// cannot read the time zone of the host.
	{
		RegisterConnector()
		{
			sqlite3_vfs* pDefaultVfs = sqlite3_vfs_find(nullptr);
			if (pDefaultVfs == nullptr)
				throw Poco::BugcheckException("SQLite reports no default VFS");
			static sqlite3_vfs constantTimeVfs = *pDefaultVfs;
			constantTimeVfs.zName = "pocofuzz";
			constantTimeVfs.xCurrentTime = constantCurrentTime;
			constantTimeVfs.xCurrentTimeInt64 = constantCurrentTimeInt64;
			sqlite3_vfs_register(&constantTimeVfs, 1);

			sqlite3_test_control(SQLITE_TESTCTRL_LOCALTIME_FAULT, 2,
				constantLocaltime);

			Poco::Data::SQLite::Connector::registerConnector();
		}
	};
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size == 0 || size > MAX_INPUT_BYTES)
		return 0;

	const std::string script(reinterpret_cast<const char*>(data), size);
	// SQLite lists the program of an EXPLAIN statement without running
	// it, so the progress handler is not called for those rows.
	if (Poco::toLower(script).find("explain") != std::string::npos)
		return 0;

	// Reset the random generator so that identical inputs take identical
	// paths through random(), randomblob() and the sqlite3 PRNG itself.
	sqlite3_test_control(SQLITE_TESTCTRL_PRNG_SEED, 1, nullptr);

	// The hard and soft heap limits are process-wide: a script can lower
	// them with PRAGMAs, which would make the session of the next input
	// fail to open or run with a limit of 1.  Restore both before the
	// session opens.
	sqlite3_hard_heap_limit64(HARD_HEAP_LIMIT);
	sqlite3_soft_heap_limit64(HARD_HEAP_LIMIT);

	static RegisterConnector registerConnector;

	unsigned stepsLeft = PROGRESS_STEP_BUDGET;
	unsigned authorizerCallsLeft = AUTHORIZER_CALL_BUDGET;
	Session session("sqlite", ":memory:");
	boundSession(session, stepsLeft, authorizerCallsLeft);

	try
	{
		Statement stmt(session);
		stmt << script;
		stmt.execute();
		readRecordSet(stmt);
	}
	catch (const DataException&)
	{
	}
	catch (const Poco::SyntaxException&)
	{
	}
	catch (const Poco::NotFoundException&)
	{
	}

	clearTempStoreDirectory(session);
	return 0;
}
