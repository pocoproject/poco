//
// ODBCTest.cpp
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ODBCTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/String.h"
#include "Poco/Format.h"
#include "Poco/Any.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Tuple.h"
#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/Data/LOB.h"
#include "Poco/Data/StatementImpl.h"
#include "Poco/Data/ODBC/ConnectionHandle.h"
#include "Poco/Data/ODBC/Connector.h"
#include "Poco/Data/ODBC/EnvironmentHandle.h"
#include "Poco/Data/ODBC/Utility.h"
#include "Poco/Data/ODBC/Diagnostics.h"
#include "Poco/Data/ODBC/ODBCException.h"
#include "Poco/Data/ODBC/ODBCStatementImpl.h"
#include "Poco/Data/ODBC/Preparator.h"
#include "Poco/Data/ODBC/Extractor.h"
#include "Poco/Data/ODBC/SessionImpl.h"
#if defined(POCO_ODBC_UNICODE_UNIXODBC)
#include "Poco/Data/ODBC/Unicode_UNIXODBC.h"
#elif defined(POCO_ODBC_UNICODE_WINDOWS)
#include "Poco/Data/ODBC/Unicode_WIN32.h"
#endif
#include "Poco/Data/DataException.h"
#include "Poco/Data/Date.h"
#include "Poco/Data/Time.h"
#include "Poco/Data/RecordSet.h"
#include "Poco/Data/Utility.h"
#include "Poco/Nullable.h"
#include "Poco/UnicodeConverter.h"
#include "Poco/UTFString.h"
#include <sqltypes.h>
#include <algorithm>
#include <concepts>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iostream>
#include <limits>
#include <list>
#include <memory>
#include <string>
#include <typeinfo>
#include <vector>


using namespace Poco::Data::Keywords;
using Poco::Data::Session;
using Poco::Data::ConnectionFailedException;
using Poco::Data::CLOB;
using Poco::Data::ODBC::Utility;
using Poco::Data::ODBC::ODBCException;
using Poco::Data::ODBC::ConnectionException;
using Poco::Data::ODBC::StatementException;
using Poco::Data::ODBC::StatementDiagnostics;
using Poco::format;
using Poco::Tuple;
using Poco::Any;
using Poco::AnyCast;
using Poco::Dynamic::Var;
using Poco::DateTime;
using Poco::NotFoundException;


namespace {


template <typename T>
concept HasSizeOf = requires (const T& value) { Utility::sizeOf<T>(); Utility::sizeOf(value); };
	/// True if both forms of Utility::sizeOf() take a T.


static_assert(HasSizeOf<Poco::Data::Date> && HasSizeOf<Poco::Data::Time> && HasSizeOf<DateTime> && HasSizeOf<Poco::UUID>);
static_assert(!HasSizeOf<int>);

static_assert(!std::convertible_to<Poco::Data::ODBC::ConnectionHandle, bool>);
static_assert(std::constructible_from<bool, Poco::Data::ODBC::ConnectionHandle&>);
static_assert(std::constructible_from<bool, const Poco::Data::ODBC::ConnectionHandle&>);
static_assert(!std::constructible_from<bool, const Poco::Data::ODBC::EnvironmentHandle&>);
static_assert(!std::constructible_from<bool, const Poco::Data::ODBC::StatementHandle&>);

static_assert(!std::constructible_from<SQLHDBC, Poco::Data::ODBC::ConnectionHandle&>);
static_assert(!std::constructible_from<SQLHDBC, const Poco::Data::ODBC::ConnectionHandle&>);
static_assert(!std::constructible_from<SQLHENV, Poco::Data::ODBC::EnvironmentHandle&>);
static_assert(!std::constructible_from<SQLHENV, const Poco::Data::ODBC::EnvironmentHandle&>);
static_assert(!std::constructible_from<SQLHSTMT, Poco::Data::ODBC::StatementHandle&>);
static_assert(!std::constructible_from<SQLHSTMT, const Poco::Data::ODBC::StatementHandle&>);


} // namespace


ODBCTest::Drivers ODBCTest::_drivers;


ODBCTest::ODBCTest(const std::string& name,
	SessionPtr pSession,
	ExecPtr pExecutor,
	std::string& rDSN,
	std::string& rUID,
	std::string& rPwd,
	std::string& rConnectString):
	CppUnit::TestCase(name),
	_pSession(pSession),
	_pExecutor(pExecutor),
	_rDSN(rDSN),
	_rUID(rUID),
	_rPwd(rPwd),
	_rConnectString(rConnectString)
{
	_pSession->setFeature("autoCommit", true);
}


ODBCTest::~ODBCTest() = default;


void ODBCTest::testConnection()
{
	try
	{
		// postgres fails here because of  setTimeout() not supported
		// so we catch and loudly ignore the exception
		_pExecutor->connection(_rConnectString);
	}
	catch(const std::exception& e)
	{
		std::cerr << e.what() << '\n';
	}
}


void ODBCTest::testSession()
{
	_pExecutor->session(_rConnectString, 5);
}


void ODBCTest::testSessionPool()
{
	_pExecutor->sessionPool(_rConnectString, 1, 4, 3, 5);
}


void ODBCTest::testClosedSession()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	recreatePersonTable();
	_pExecutor->closedSession(_rConnectString, 5);
}


void ODBCTest::testExceptionCopy()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	_pExecutor->exceptionCopy();
}


void ODBCTest::testSQLGetInfo()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// Utility::sqlGetInfo() reads the value into a buffer of 1024 bytes, or
	// of the given size. Its results are compared with the values read
	// through a buffer large enough for them. The length reported for a value
	// that does not fit into the buffer, and in Unicode builds for a value of
	// more characters than half the buffer size, exceeds the buffer; such a
	// value must be returned as far as it is in the buffer. A DBMS name of
	// more than 3 bytes read into 4 bytes is such a value with every driver,
	// and so is the SQL_KEYWORDS list of some drivers read into 1024 bytes.
	auto* pImpl = dynamic_cast<Poco::Data::ODBC::SessionImpl*>(session().impl());
	assertNotNullPtr (pImpl);
	const Poco::Data::ODBC::ConnectionHandle& dbc = pImpl->dbc();

	const auto info = [&dbc](SQLUSMALLINT type)
	{
		std::vector<SQLCHAR> buffer(8192, 0);
		SQLSMALLINT length = 0;
		if (Utility::isError(Poco::Data::ODBC::SQLGetInfo(dbc.handle(), type,
			buffer.data(), static_cast<SQLSMALLINT>(buffer.size()), &length)))
		{
			return std::string("unknown");
		}
		const char* pValue = reinterpret_cast<const char*>(buffer.data());
		return std::string(pValue, std::find(pValue, pValue + buffer.size(), '\0'));
	};

	assertEqual (info(SQL_DBMS_NAME), Utility::dbmsName(dbc));
	assertEqual (info(SQL_DBMS_VER), Utility::dbmsVersion(dbc));
	assertEqual (info(SQL_DRIVER_NAME), Utility::driverName(dbc));
	assertEqual (info(SQL_DRIVER_VER), Utility::driverVersion(dbc));
	assertEqual (info(SQL_DRIVER_ODBC_VER), Utility::driverODBCVersion(dbc));
	assertEqual (Utility::dbmsName(dbc), session().dbmsName());

	const std::string dbms = info(SQL_DBMS_NAME);
	const std::string prefix = Utility::sqlGetInfo(dbc, SQL_DBMS_NAME, 4);
	if (dbms.size() < 4)
		assertEqual (dbms, prefix);
	else
	{
		// the 3 bytes before the terminator, or a full buffer
		assertTrue (prefix.size() >= 3 && prefix.size() <= 4);
		assertTrue (dbms.starts_with(prefix));
	}

	const std::string keywords = info(SQL_KEYWORDS);
	const std::string value = Utility::sqlGetInfo(dbc, SQL_KEYWORDS);
	if (keywords.size() < 1024)
		assertEqual (keywords, value);
	else
	{
		// the 1023 bytes before the terminator, or a full buffer
		assertTrue (value.size() >= 1023 && value.size() <= 1024);
		assertTrue (keywords.starts_with(value));
	}

	// a buffer larger than an SQLSMALLINT can describe in UTF-16 bytes
	assertEqual (dbms, Utility::sqlGetInfo(dbc, SQL_DBMS_NAME, 20000));

	try
	{
		static_cast<void>(Utility::sqlGetInfo(dbc, SQL_DBMS_NAME, 0));
		fail ("sqlGetInfo() accepted a buffer size of 0");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
}


void ODBCTest::testNonASCIIText()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

#if defined(POCO_ODBC_UNICODE_UNIXODBC) || defined(POCO_ODBC_UNICODE_WINDOWS)
	{
		// A driver may report more than it wrote (the Oracle driver reports the
		// length of a diagnostic message in bytes); the value ends at its
		// terminator, and what follows in the buffer, here unpaired surrogates,
		// is not converted.
		const SQLWCHAR text[] = {'a', 'b', 'c', 0, 0xD800, 0xD800, 0xD800, 0xD800};
		Poco::Buffer<SQLWCHAR> wide(text, std::size(text));
		char narrow[16];
		std::memset(narrow, 'X', sizeof(narrow));
		Poco::Data::ODBC::makeUTF8(wide, static_cast<SQLINTEGER>(wide.sizeBytes()), narrow, static_cast<SQLINTEGER>(sizeof(narrow)));
		assertEqual (std::string("abc"), std::string(narrow));
	}
#endif

	// Every Euro sign takes three bytes in UTF-8 and one UTF-16 code unit;
	// in Unicode builds the lengths given to the wide-character API count
	// the code units of the converted text, not the bytes of the UTF-8 text.
	std::string euros;
	for (int i = 0; i < 8; ++i) euros.append("\xE2\x82\xAC");

	recreatePersonTable();
	const std::string sql("DELETE FROM Person WHERE LastName = '" + euros + "'");
	Poco::Data::Statement stmt(session());
	stmt.executeDirect(sql);

	auto* pImpl = dynamic_cast<Poco::Data::ODBC::SessionImpl*>(session().impl());
	assertNotNullPtr (pImpl);
	// The SQLite ODBC driver (0.99991) writes a terminator into the input, at
	// the position of the output buffer length, so the input is a writable
	// copy as long as the output buffer. (In Unicode builds the wrapper gives
	// the driver its own converted copy.)
	std::vector<SQLCHAR> nativeSql(1024, 0);
	std::vector<SQLCHAR> sqlIn(nativeSql.size(), 0);
	std::copy(sql.begin(), sql.end(), sqlIn.begin());
	SQLINTEGER nativeLength = 0;
	assertTrue (!Utility::isError(Poco::Data::ODBC::SQLNativeSql(pImpl->dbc().handle(),
		sqlIn.data(), static_cast<SQLINTEGER>(sql.size()),
		nativeSql.data(), static_cast<SQLINTEGER>(nativeSql.size() - 1), &nativeLength)));
	const std::string native(reinterpret_cast<const char*>(nativeSql.data()));
	assertTrue (native.find("Person") != std::string::npos);

#if defined(POCO_ODBC_UNICODE)
	// A negative length other than SQL_NTS is not a length.
	try
	{
		static_cast<void>(Poco::Data::ODBC::SQLNativeSql(pImpl->dbc().handle(),
			sqlIn.data(), -5,
			nativeSql.data(), static_cast<SQLINTEGER>(nativeSql.size() - 1), &nativeLength));
		fail ("SQLNativeSql() accepted a negative length");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}

	// A terminated connection string longer than an SQLSMALLINT can count.
	{
		std::string connect("DSN=");
		connect.append(40000, 'x');
		std::vector<SQLCHAR> connectIn(connect.begin(), connect.end());
		connectIn.push_back(0);
		const Poco::Data::ODBC::ConnectionHandle dbc;
		assertTrue (Utility::isError(Poco::Data::ODBC::SQLDriverConnect(dbc.handle(), nullptr,
			connectIn.data(), SQL_NTS, nullptr, 0, nullptr, SQL_DRIVER_NOPROMPT)));
	}
#endif

	// the statement's own native SQL, which is also part of its error messages
	auto pStmtImpl = std::make_shared<Poco::Data::ODBC::ODBCStatementImpl>(*pImpl);
	pStmtImpl->add(sql);
	const std::string stmtNative = pStmtImpl->nativeSQL();
	assertTrue (stmtNative.find("Person") != std::string::npos);

	// A value that does not fit is converted from UTF-16 into the buffer and
	// truncated before its terminator. Through the ANSI API, unixODBC can
	// leave a truncated value without a terminator and write one after it
	// (see Utility::sqlGetInfo()).
	std::vector<SQLCHAR> dbmsName(5, 'X');
	SQLSMALLINT dbmsNameLength = 0;
	assertTrue (!Utility::isError(Poco::Data::ODBC::SQLGetInfo(pImpl->dbc().handle(), SQL_DBMS_NAME,
		dbmsName.data(), 4, &dbmsNameLength)));
#if defined(POCO_ODBC_UNICODE)
	assertTrue (dbmsName[3] == 0);
	assertTrue (dbmsName[4] == 'X');
#endif

#if defined(POCO_ODBC_UNICODE)
	// A message of the driver that does not fit into the buffer; for a driver
	// without wide-character functions, unixODBC converts as many characters
	// as the buffer has bytes. (Through the ANSI API, unixODBC 2.3.12 reads
	// past its own buffer when it truncates the message of a driver with
	// wide-character functions.)
	SQLHSTMT hstmt = SQL_NULL_HSTMT;
	assertTrue (SQL_SUCCEEDED(SQLAllocHandle(SQL_HANDLE_STMT, pImpl->dbc().handle(), &hstmt)));
	std::string badSql("SELECT * FROM PocoNoSuchTable");
	const SQLRETURN execRc = Poco::Data::ODBC::SQLExecDirect(hstmt,
		reinterpret_cast<SQLCHAR*>(badSql.data()), static_cast<SQLINTEGER>(badSql.size()));
	std::vector<SQLCHAR> message(16, 'X');
	SQLSMALLINT messageLength = 0;
	const SQLRETURN diagRc = Poco::Data::ODBC::SQLGetDiagField(SQL_HANDLE_STMT, hstmt, 1,
		SQL_DIAG_MESSAGE_TEXT, message.data(), static_cast<SQLSMALLINT>(message.size()), &messageLength);
	static_cast<void>(SQLFreeHandle(SQL_HANDLE_STMT, hstmt));
	assertTrue (Utility::isError(execRc));
	assertTrue (!Utility::isError(diagRc));
	assertTrue (message[0] != 0);
	assertTrue (message.back() == 0);
#endif

	// the connection string is passed without its terminator, and the
	// completed connection string comes back in the output buffer
	{
		Poco::Data::ODBC::ConnectionHandle connection;
		const SQLHDBC hdbc = connection.handle();
		std::vector<SQLCHAR> connectOut(1024, 0);
		SQLSMALLINT connectOutLength = 0;
		const SQLRETURN rc = Poco::Data::ODBC::SQLDriverConnect(hdbc, nullptr,
			reinterpret_cast<SQLCHAR*>(const_cast<char*>(dbConnString().c_str())), SQL_NTS,
			connectOut.data(), static_cast<SQLSMALLINT>(connectOut.size()), &connectOutLength,
			SQL_DRIVER_NOPROMPT);
		if (!Utility::isError(rc)) static_cast<void>(SQLDisconnect(hdbc));
		assertTrue (!Utility::isError(rc));
		assertTrue (connectOutLength > 0);
		assertTrue (connectOut[0] != 0);
	}

	// The data source name has 14 characters in 34 bytes. A name longer than
	// SQL_MAX_DSN_LENGTH (32) is rejected with SQLSTATE HY090: the ANSI API
	// counts bytes, the wide-character API characters, which leaves a valid
	// name of a data source that does not exist (IM002).
	{
		const std::string dsn("POCO" + euros + "\xE2\x82\xAC\xE2\x82\xAC");
		const std::string empty;
		Poco::Data::ODBC::ConnectionHandle connection;
		const SQLHDBC hdbc = connection.handle();
		assertTrue (Utility::isError(Poco::Data::ODBC::SQLConnect(hdbc,
			reinterpret_cast<SQLCHAR*>(const_cast<char*>(dsn.data())), static_cast<SQLSMALLINT>(dsn.size()),
			reinterpret_cast<SQLCHAR*>(const_cast<char*>(empty.c_str())), 0,
			reinterpret_cast<SQLCHAR*>(const_cast<char*>(empty.c_str())), 0)));
		const Poco::Data::ODBC::ConnectionError error(hdbc);
		assertTrue (error.diagnostics().count() > 0);
		const std::string state = error.diagnostics().sqlState(0);
#if defined(POCO_ODBC_UNICODE)
		assertEqual ("IM002", state);
#else
		// iODBC reports a name that is too long as invalid (IM010)
		assertTrue (state == "HY090" || state == "IM010");
#endif

		// unixODBC rejects the browse request: with IM012 for this DSN, which is
		// longer than 32 bytes, and with IM002 for an unknown shorter one; the
		// call is made for the sanitizers (see lsan.suppress for IM012)
		const std::string browse("DSN=" + dsn);
		std::vector<SQLCHAR> browseOut(1024, 0);
		SQLSMALLINT browseOutLength = 0;
		assertTrue (Utility::isError(Poco::Data::ODBC::SQLBrowseConnect(hdbc,
			reinterpret_cast<SQLCHAR*>(const_cast<char*>(browse.data())), static_cast<SQLSMALLINT>(browse.size()),
			browseOut.data(), static_cast<SQLSMALLINT>(browseOut.size()), &browseOutLength)));
	}
}


void ODBCTest::testZeroRows()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	std::string tableName("Person");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->zeroRows();
		i += 2;
	}
}


void ODBCTest::testSimpleAccess()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	std::string tableName("Person");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->simpleAccess();
		i += 2;
	}
}


void ODBCTest::testComplexType()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->complexType();
		i += 2;
	}
}


void ODBCTest::testComplexTypeTuple()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTupleTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->complexTypeTuple();
		i += 2;
	}
}


void ODBCTest::testSimpleAccessVector()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->simpleAccessVector();
		i += 2;
	}
}


void ODBCTest::testComplexTypeVector()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->complexTypeVector();
		i += 2;
	}
}


void ODBCTest::testSharedPtrComplexTypeVector()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->sharedPtrComplexTypeVector();
		i += 2;
	}
}


void ODBCTest::testAutoPtrComplexTypeVector()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->autoPtrComplexTypeVector();
		i += 2;
	}
}


void ODBCTest::testInsertVector()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateStringsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->insertVector();
		i += 2;
	}
}


void ODBCTest::testInsertEmptyVector()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateStringsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->insertEmptyVector();
		i += 2;
	}
}


void ODBCTest::testSimpleAccessList()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->simpleAccessList();
		i += 2;
	}
}


void ODBCTest::testComplexTypeList()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->complexTypeList();
		i += 2;
	}
}


void ODBCTest::testInsertList()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateStringsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->insertList();
		i += 2;
	}
}


void ODBCTest::testInsertEmptyList()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateStringsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->insertEmptyList();
		i += 2;
	}
}


void ODBCTest::testSimpleAccessDeque()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->simpleAccessDeque();
		i += 2;
	}
}


void ODBCTest::testComplexTypeDeque()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->complexTypeDeque();
		i += 2;
	}
}


void ODBCTest::testInsertDeque()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateStringsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->insertDeque();
		i += 2;
	}
}


void ODBCTest::testInsertEmptyDeque()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateStringsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->insertEmptyDeque();
		i += 2;
	}
}


void ODBCTest::testAffectedRows()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateStringsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->affectedRows();
		i += 2;
	}
}


void ODBCTest::testInsertSingleBulk()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateIntsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->insertSingleBulk();
		i += 2;
	}
}


void ODBCTest::testInsertSingleBulkVec()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateIntsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->insertSingleBulkVec();
		i += 2;
	}
}


void ODBCTest::testLimit()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateIntsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->limits();
		i += 2;
	}
}


void ODBCTest::testLimitZero()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateIntsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->limitZero();
		i += 2;
	}
}


void ODBCTest::testLimitOnce()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	recreateIntsTable();
	_pExecutor->limitOnce();

}


void ODBCTest::testLimitPrepare()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateIntsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->limitPrepare();
		i += 2;
	}
}



void ODBCTest::testPrepare()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateIntsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->prepare();
		i += 2;
	}
}


void ODBCTest::testNullBulk()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);

	recreatePersonBLOBTable();
	_pExecutor->nullBulk();
}


void ODBCTest::testBulk()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);

	recreateMiscTable();
	_pExecutor->doBulk<std::vector<int>,
		std::vector<std::string>,
		std::vector<CLOB>,
		std::vector<double>,
		std::vector<DateTime>>(100);

	recreateMiscTable();
	_pExecutor->doBulk<std::deque<int>,
		std::deque<std::string>,
		std::deque<CLOB>,
		std::deque<double>,
		std::deque<DateTime>>(100);

	recreateMiscTable();
	_pExecutor->doBulk<std::list<int>,
		std::list<std::string>,
		std::list<CLOB>,
		std::list<double>,
		std::list<DateTime>>(100);
}


void ODBCTest::testBulkPerformance()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);

	recreateMiscTable();
	_pExecutor->doBulkPerformance(1000);
}


void ODBCTest::testSetSimple()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->setSimple();
		i += 2;
	}
}


void ODBCTest::testSetComplex()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->setComplex();
		i += 2;
	}
}


void ODBCTest::testSetComplexUnique()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->setComplexUnique();
		i += 2;
	}
}

void ODBCTest::testMultiSetSimple()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->multiSetSimple();
		i += 2;
	}
}


void ODBCTest::testMultiSetComplex()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->multiSetComplex();
		i += 2;
	}
}


void ODBCTest::testMapComplex()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->mapComplex();
		i += 2;
	}
}


void ODBCTest::testMapComplexUnique()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->mapComplexUnique();
		i += 2;
	}
}


void ODBCTest::testMultiMapComplex()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->multiMapComplex();
		i += 2;
	}
}


void ODBCTest::testSelectIntoSingle()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->selectIntoSingle();
		i += 2;
	}
}


void ODBCTest::testSelectIntoSingleStep()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->selectIntoSingleStep();
		i += 2;
	}
}


void ODBCTest::testSelectIntoSingleFail()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->selectIntoSingleFail();
		i += 2;
	}
}


void ODBCTest::testLowerLimitOk()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->lowerLimitOk();
		i += 2;
	}
}


void ODBCTest::testSingleSelect()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->singleSelect();
		i += 2;
	}
}


void ODBCTest::testLowerLimitFail()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->lowerLimitFail();
		i += 2;
	}
}


void ODBCTest::testCombinedLimits()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->combinedLimits();
		i += 2;
	}
}



void ODBCTest::testRange()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->ranges();
		i += 2;
	}
}


void ODBCTest::testCombinedIllegalLimits()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->combinedIllegalLimits();
		i += 2;
	}
}



void ODBCTest::testIllegalRange()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->illegalRange();
		i += 2;
	}
}


void ODBCTest::testEmptyDB()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->emptyDB();
		i += 2;
	}
}


void ODBCTest::testBLOB()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonBLOBTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->blob();
		i += 2;
	}
}


void ODBCTest::testBLOBContainer()
{
	for (int i = 0; i < 8;)
	{
		session().setFeature("autoBind", bindValue(i));
		session().setFeature("autoExtract", bindValue(i+1));
		recreatePersonBLOBTable();
		_pExecutor->blobContainer<std::vector<std::string>, std::vector<CLOB> >(10);
		recreatePersonBLOBTable();
		_pExecutor->blobContainer<std::deque<std::string>, std::deque<CLOB> >(10);
		recreatePersonBLOBTable();
		_pExecutor->blobContainer<std::list<std::string>, std::list<CLOB> >(10);
		i += 2;
	}
}


void ODBCTest::testBulkRowsetBackstop()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// Statement rejects mixing bulk and non-bulk extractions. This adds the
	// non-bulk extraction directly to the implementation, to check the backstop
	// in ODBCStatementImpl::doPrepare(), where the rowset size is set. The table
	// has a single row, so even without the backstop nothing is written past
	// the one-row buffer.
	class MixedStatement: public Poco::Data::Statement
	{
	public:
		explicit MixedStatement(Poco::Data::Session& session): Poco::Data::Statement(session)
		{
		}

		void addUnchecked(Poco::Data::AbstractExtraction::Ptr pExtraction)
		{
			impl()->addExtract(pExtraction);
		}
	};

	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);
	dropObject("TABLE", "BulkRowsetBackstop");
	session() << "CREATE TABLE BulkRowsetBackstop (Id INTEGER, Payload VARCHAR(30))", now;
	session() << "INSERT INTO BulkRowsetBackstop VALUES (1, 'a')", now;

	std::vector<int> ids;
	std::string payload;
	MixedStatement stmt(session());
	stmt << "SELECT Id, Payload FROM BulkRowsetBackstop", into(ids, bulk(4));
	stmt.addUnchecked(into(payload));
	try
	{
		stmt.execute();
		fail ("bulk and non-bulk extractions executed together");
	}
	catch (Poco::InvalidAccessException&)
	{
	}
	dropObject("TABLE", "BulkRowsetBackstop");
}


void ODBCTest::testBulkBindingBackstops()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// The row count shows how many parameter sets the driver processed: it
	// reads SQL_ATTR_PARAMSET_SIZE values from every bound parameter buffer.
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);
	dropObject("TABLE", "BulkBindingBackstops");
	session() << "CREATE TABLE BulkBindingBackstops (A INTEGER, B INTEGER)", now;
	int count = 0;

	// re-executed with grown containers: Binder::reset() runs once per bulk
	// binding, and the arrays are bound again at their new size
	std::vector<int> a(2, 1);
	std::vector<int> b(2, 1);
	{
		Poco::Data::Statement insert = (session() << "INSERT INTO BulkBindingBackstops VALUES (?, ?)", use(a, bulk), use(b, bulk));
		insert.execute();
		a.assign(4, 2);
		b.assign(4, 2);
		insert.execute();
	}
	session() << "SELECT COUNT(*) FROM BulkBindingBackstops", into(count), now;
	assertEqual (6, count);

	// shrunk after the statement was built: the sizes are compared when the
	// containers are bound, not when use() ran
	{
		Poco::Data::Statement insert = (session() << "INSERT INTO BulkBindingBackstops VALUES (?, ?)", use(a, bulk), use(b, bulk));
		b.resize(2);
		try
		{
			insert.execute();
			fail ("bulk bindings of different sizes executed together");
		}
		catch (Poco::InvalidArgumentException&)
		{
		}
	}
	session() << "SELECT COUNT(*) FROM BulkBindingBackstops", into(count), now;
	assertEqual (6, count);

	// scalars bound after the bulk bindings were removed are one parameter
	// set, whatever the earlier array size
	b.assign(4, 3);
	{
		Poco::Data::Statement insert = (session() << "INSERT INTO BulkBindingBackstops VALUES (?, ?)", use(a, bulk), use(b, bulk));
		insert.execute();
		insert.removeBind("");
		int x = 4;
		insert.addBind(use(x));
		insert.addBind(use(x));
		insert.execute();
	}
	session() << "SELECT COUNT(*) FROM BulkBindingBackstops", into(count), now;
	assertEqual (11, count);

	// bulk bindings replaced after an execution: no binding that is left holds
	// the Binder, so it must not keep the earlier parameter-set size for the
	// smaller containers. boundSQL() leaves the new bindings with its own
	// binder until the statement is compiled again.
	a.assign(16, 4);
	b.assign(16, 4);
	{
		std::vector<int> c(2, 5);
		std::vector<int> d(2, 5);
		Poco::Data::Statement insert = (session() << "INSERT INTO BulkBindingBackstops VALUES (?, ?)", use(a, bulk), use(b, bulk));
		insert.execute();
		insert.removeBind("");
		insert.addBind(use(c, bulk));
		insert.addBind(use(d, bulk));
		static_cast<void>(Poco::Data::Utility::boundSQL(insert));
		insert.execute();
	}
	session() << "SELECT COUNT(*) FROM BulkBindingBackstops", into(count), now;
	assertEqual (29, count);

	// the same without boundSQL()
	{
		std::vector<int> c(2, 6);
		std::vector<int> d(2, 6);
		Poco::Data::Statement insert = (session() << "INSERT INTO BulkBindingBackstops VALUES (?, ?)", use(a, bulk), use(b, bulk));
		insert.execute();
		insert.removeBind("");
		insert.addBind(use(c, bulk));
		insert.addBind(use(d, bulk));
		insert.execute();
	}
	session() << "SELECT COUNT(*) FROM BulkBindingBackstops", into(count), now;
	assertEqual (47, count);

	// fewer parameters bound again than the statement has markers: the driver
	// must not keep the earlier parameter buffers, so the execution fails
	{
		std::vector<int> c(2, 7);
		Poco::Data::Statement insert = (session() << "INSERT INTO BulkBindingBackstops VALUES (?, ?)", use(a, bulk), use(b, bulk));
		insert.execute();
		insert.removeBind("");
		insert.addBind(use(c, bulk));
		try
		{
			insert.execute();
			fail ("executed with a parameter marker that was not bound again");
		}
		catch (Poco::Data::DataException&)
		{
		}
	}
	session() << "SELECT COUNT(*) FROM BulkBindingBackstops", into(count), now;
	assertEqual (63, count);

	// the same for scalars, after removing one named binding
	{
		int x = 8;
		int y = 8;
		Poco::Data::Statement insert = (session() << "INSERT INTO BulkBindingBackstops VALUES (?, ?)", use(x, "x"), use(y, "y"));
		insert.execute();
		insert.removeBind("y");
		try
		{
			insert.execute();
			fail ("executed with a parameter marker that was not bound again");
		}
		catch (Poco::Data::DataException&)
		{
		}
	}
	session() << "SELECT COUNT(*) FROM BulkBindingBackstops", into(count), now;
	assertEqual (64, count);

	// bindings that are not bulk bindings bind one parameter array per row for
	// a vector of vectors: the arrays of a row must have the same size
	{
		std::vector<std::vector<int>> x(1, std::vector<int>(4, 9));
		std::vector<std::vector<int>> y(1, std::vector<int>(2, 9));
		Poco::Data::Statement insert = (session() << "INSERT INTO BulkBindingBackstops VALUES (?, ?)", use(x), use(y));
		try
		{
			insert.execute();
			fail ("parameter arrays of different sizes executed together");
		}
		catch (Poco::InvalidArgumentException&)
		{
		}
	}
	session() << "SELECT COUNT(*) FROM BulkBindingBackstops", into(count), now;
	assertEqual (64, count);

	// and every row is executed with the size of its own arrays
	{
		std::vector<std::vector<int>> x(2, std::vector<int>(3, 10));
		std::vector<std::vector<int>> y(2, std::vector<int>(3, 10));
		Poco::Data::Statement insert = (session() << "INSERT INTO BulkBindingBackstops VALUES (?, ?)", use(x), use(y));
		insert.execute();
	}
	session() << "SELECT COUNT(*) FROM BulkBindingBackstops", into(count), now;
	assertEqual (70, count);
	dropObject("TABLE", "BulkBindingBackstops");
}


void ODBCTest::testParameterArraySize()
{
	// The Binder allocates bulk parameter buffers with Utility::allocArray():
	// rows times row length is checked before it is computed, so it can not wrap
	// around, and a failed allocation throws instead of leaving a null buffer
	// for the rows to be copied to.
	const std::size_t maxSize = std::numeric_limits<std::size_t>::max();

	assertEqual (static_cast<std::size_t>(24), Utility::arraySize(3, 4, 2));
	assertEqual (static_cast<std::size_t>(0), Utility::arraySize(0, 4, 2));
	assertEqual (static_cast<std::size_t>(0), Utility::arraySize(3, 0, 2));
	assertEqual (static_cast<std::size_t>(0), Utility::arraySize(3, 4, 0));
	assertEqual (maxSize, Utility::arraySize(maxSize, 1, 1));
	assertEqual (maxSize - 1, Utility::arraySize(maxSize / 2, 2, 1));
	assertEqual (maxSize - 1, Utility::arraySize(1, maxSize / 2, 2));

	try
	{
		static_cast<void>(Utility::arraySize(maxSize / 2 + 1, 2, 1));
		fail ("array size wrapped around");
	}
	catch (Poco::Data::LengthExceededException&)
	{
	}

	try
	{
		static_cast<void>(Utility::arraySize(2, maxSize / 2 + 1, 1));
		fail ("array size wrapped around");
	}
	catch (Poco::Data::LengthExceededException&)
	{
	}

	// rows times row length fits, the size in bytes does not
	try
	{
		static_cast<void>(Utility::arraySize(maxSize / 4 + 1, 2, 2));
		fail ("array size wrapped around");
	}
	catch (Poco::Data::LengthExceededException&)
	{
	}

	// a size that needs more than 32 bits
	if constexpr (sizeof(std::size_t) > 4)
	{
		assertEqual (static_cast<std::size_t>(65536) * 65537, Utility::arraySize(65536, 65537, 1));
	}
	else
	{
		try
		{
			static_cast<void>(Utility::arraySize(65536, 65537, 1));
			fail ("array size wrapped around");
		}
		catch (Poco::Data::LengthExceededException&)
		{
		}
	}

	// rejected before anything is allocated
	try
	{
		std::free(Utility::allocArray(maxSize / 2 + 1, 2, 1));
		fail ("array size wrapped around");
	}
	catch (Poco::Data::LengthExceededException&)
	{
	}

	// an empty array gets one element, whatever calloc() returns for a zero size
	void* pEmpty = Utility::allocArray(0, 0, 2);
	assertTrue (nullptr != pEmpty);
	std::free(pEmpty);

	unsigned char* pArray = static_cast<unsigned char*>(Utility::allocArray(3, 4, 2));
	assertTrue (nullptr != pArray);
	for (std::size_t i = 0; i < 24; ++i)
		assertTrue (0 == pArray[i]);
	std::free(pArray);
}


void ODBCTest::testBulkFullWidthStrings()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// Bulk bound strings that fill their element of the parameter array, in the
	// first and in the last row: no terminator follows them. Every row is passed
	// with its length, so no value runs on into the next row or past the end of
	// the array.
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);
	dropObject("TABLE", "BulkFullWidthStrings");
	session() << "CREATE TABLE BulkFullWidthStrings (Id INTEGER, Code CHAR(3), Txt VARCHAR(20))", now;

	std::vector<int> ids = {0, 1, 2};
	// as long as the column: the element length, if the driver reports the column size
	std::vector<std::string> codes = {"USD", "EUR", "JPY"};
	// as long as maxFieldSize: the element length, if the driver reports a larger size
	std::vector<std::string> texts = {"12345678", "abc", "ABCDEFGH"};
	const Poco::Any maxFieldSize = session().getProperty("maxFieldSize");
	session().setProperty("maxFieldSize", Poco::Any(static_cast<std::size_t>(8)));
	try
	{
		session() << "INSERT INTO BulkFullWidthStrings VALUES (?, ?, ?)",
			use(ids, bulk), use(codes, bulk), use(texts, bulk), now;
	}
	catch (...)
	{
		session().setProperty("maxFieldSize", maxFieldSize);
		throw;
	}
	// the columns of the query are bound with room for the terminator
	session().setProperty("maxFieldSize", maxFieldSize);

	std::vector<std::string> codesOut;
	std::vector<std::string> textsOut;
	session() << "SELECT Code, Txt FROM BulkFullWidthStrings ORDER BY Id", into(codesOut), into(textsOut), now;
	assertTrue (codesOut == codes);
	assertTrue (textsOut == texts);
	dropObject("TABLE", "BulkFullWidthStrings");
}


void ODBCTest::testBLOBStmt()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonBLOBTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->blobStmt();
		i += 2;
	}
}


void ODBCTest::testManualBLOB()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// Manual extraction reads BLOB values in chunks with SQLGetData(), as CLOB
	// values. The values are longer than the BLOB object (19 bytes) and than
	// a chunk of 1024 bytes (2000 bytes); the first checks use the default
	// maxFieldSize of 1024 bytes.
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", false);
	recreatePersonBLOBTable();
	std::vector<unsigned char> bytes(2000);
	for (std::size_t i = 0; i < bytes.size(); ++i)
		bytes[i] = static_cast<unsigned char>(i % 251);
	Poco::Data::BLOB small(&bytes[0], 19);
	Poco::Data::BLOB large(bytes);
	session() << "INSERT INTO Person VALUES ('a', 'small', 'x', ?)", use(small), now;
	session() << "INSERT INTO Person VALUES ('b', 'large', 'x', ?)", use(large), now;
	session() << "INSERT INTO Person (LastName, FirstName, Address) VALUES ('c', 'null', 'x')", now;

	const Poco::Any maxFieldSize = session().getProperty("maxFieldSize");
	try
	{
		session().setProperty("maxFieldSize", Poco::Any(static_cast<std::size_t>(1024)));
		Poco::Data::BLOB blob;
		session() << "SELECT Image FROM Person WHERE LastName = 'a'", into(blob), now;
		assertTrue (blob == small);

		Poco::Nullable<Poco::Data::BLOB> nullable;
		session() << "SELECT Image FROM Person WHERE LastName = 'a'", into(nullable), now;
		assertFalse (nullable.isNull());
		assertTrue (nullable.value() == small);
		session() << "SELECT Image FROM Person WHERE LastName = 'c'", into(nullable), now;
		assertTrue (nullable.isNull());

		Any any;
		session() << "SELECT Image FROM Person WHERE LastName = 'a'", into(any), now;
		assertTrue (AnyCast<Poco::Data::BLOB>(any) == small);
		Var var;
		session() << "SELECT Image FROM Person WHERE LastName = 'a'", into(var), now;
		assertTrue (var.extract<Poco::Data::BLOB>() == small);

		try
		{
			session() << "SELECT Image FROM Person WHERE LastName = 'b'", into(blob), now;
			fail ("BLOB longer than maxFieldSize extracted");
		}
		catch (Poco::Data::DataException& ex)
		{
			assertTrue (ex.message().find("exceeds maximum value") != std::string::npos);
		}

		session().setProperty("maxFieldSize", Poco::Any(static_cast<std::size_t>(4096)));
		session() << "SELECT Image FROM Person WHERE LastName = 'b'", into(blob), now;
		assertTrue (blob == large);

		Poco::Data::RecordSet rs(session(), "SELECT LastName, Image FROM Person ORDER BY LastName");
		assertTrue (3 == rs.rowCount());
		assertTrue (rs.value<Poco::Data::BLOB>(1, 0) == small);
		assertTrue (rs.value<Poco::Data::BLOB>(1, 1) == large);
		assertTrue (rs.isNull(1, 2));
	}
	catch (...)
	{
		session().setProperty("maxFieldSize", maxFieldSize);
		throw;
	}
	session().setProperty("maxFieldSize", maxFieldSize);
}


void ODBCTest::testTranscodedBindingOwnership()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// A database encoding other than UTF-8 makes the binder transcode std::string
	// input into copies it owns. It frees only these, not the buffers of the
	// UTF-16 string and the BLOB, which belong to the caller; the statement runs
	// twice with the same bindings.
	recreatePersonBLOBTable();
	Poco::Data::Session s(Poco::Data::ODBC::Connector::KEY, dbConnString());
	s.setProperty("dbEncoding", std::string("ISO-8859-1"));

	std::string lastName("LN");
	Poco::UTF16String firstName;
	Poco::UnicodeConverter::convert(std::string("FN"), firstName);
	std::string address("ADDR");
	const unsigned char bytes[] = { 1, 2, 3, 4, 5 };
	Poco::Data::BLOB image(bytes, sizeof(bytes));
	{
		Poco::Data::Statement insert = (s << "INSERT INTO Person VALUES (?, ?, ?, ?)",
			use(lastName), use(firstName), use(address), use(image));
		insert.execute();
		insert.execute();
	}

	int count = 0;
	s << "SELECT COUNT(*) FROM Person WHERE LastName = 'LN'", into(count), now;
	assertEqual (2, count);

	std::vector<std::string> firstNames;
	std::vector<Poco::Data::BLOB> images;
	s << "SELECT FirstName, Image FROM Person WHERE LastName = 'LN'", into(firstNames), into(images), now;
	assertEqual (2, static_cast<int>(firstNames.size()));
	assertEqual (std::string("FN"), firstNames[0]);
	assertEqual (std::string("FN"), firstNames[1]);
	assertTrue (images[0] == image);
	assertTrue (images[1] == image);
}


void ODBCTest::testBindingOutlivesStatement()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// A binding shares ownership of the Binder, which refers to the handle of
	// its statement. The statement detaches the Binder before it destroys the
	// handle, so a binding reset after the statement is gone does not use it.
	recreatePersonTable();
	std::string lastName("Simpson");
	Poco::Data::AbstractBindingVec bindings;
	{
		Poco::Data::Statement stmt(session());
		stmt << "INSERT INTO Person (LastName, FirstName, Address, Age) VALUES (?, 'Bart', 'Springfield', 12)",
			use(lastName);
		stmt.execute();
		bindings = stmt.bindings();
	}
	assertEqual (static_cast<std::size_t>(1), bindings.size());
	bindings[0]->reset();
	bindings.clear();

	int count = 0;
	session() << "SELECT COUNT(*) FROM Person WHERE LastName = 'Simpson'", into(count), now;
	assertEqual (1, count);
}


void ODBCTest::testBoundLongValue()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// Bound extraction reads a string into a buffer of at most maxFieldSize
	// bytes; a longer value throws, scalar and in bulk, instead of being cut.
	dropObject("TABLE", "BoundLongValue");
	session() << "CREATE TABLE BoundLongValue (Id INTEGER, Str VARCHAR(2000))", now;
	session() << format("INSERT INTO BoundLongValue VALUES (1, '%s')", std::string(1500, 'x')), now;

	const Poco::Any maxFieldSize = session().getProperty("maxFieldSize");
	const bool autoBind = _pSession->getFeature("autoBind");
	const bool autoExtract = _pSession->getFeature("autoExtract");
	try
	{
		_pSession->setFeature("autoBind", true);
		_pSession->setFeature("autoExtract", true);
		session().setProperty("maxFieldSize", Poco::Any(static_cast<std::size_t>(1024)));
		const std::string query("SELECT Str FROM BoundLongValue");

		std::string str;
		try
		{
			session() << query, into(str), now;
			fail ("a string longer than maxFieldSize was extracted");
		}
		catch (Poco::Data::DataException&) { }

		Poco::UTF16String utf16;
		try
		{
			session() << query, into(utf16), now;
			fail ("a UTF-16 string longer than maxFieldSize was extracted");
		}
		catch (Poco::Data::DataException&) { }

		std::vector<std::string> strings;
		try
		{
			session() << query, into(strings, bulk(1)), now;
			fail ("a string longer than maxFieldSize was extracted in bulk");
		}
		catch (Poco::Data::DataException&) { }

		// the value fits again
		session().setProperty("maxFieldSize", Poco::Any(static_cast<std::size_t>(4096)));
		session() << query, into(str), now;
		assertEqual (std::string(1500, 'x'), str);
	}
	catch (...)
	{
		session().setProperty("maxFieldSize", maxFieldSize);
		_pSession->setFeature("autoBind", autoBind);
		_pSession->setFeature("autoExtract", autoExtract);
		throw;
	}
	session().setProperty("maxFieldSize", maxFieldSize);
	_pSession->setFeature("autoBind", autoBind);
	_pSession->setFeature("autoExtract", autoExtract);
	dropObject("TABLE", "BoundLongValue");
}


void ODBCTest::testBoundFullColumn()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// The size of a character column is a number of characters. A value that fills
	// the column is extracted, also if its characters take several bytes (UTF-8)
	// or two code units (UTF-16).
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);
	dropObject("TABLE", "BoundFullColumn");
	session() << "CREATE TABLE BoundFullColumn (Id INTEGER, Str VARCHAR(10))", now;

	// characters of 1, 2, 3 and 4 bytes
	std::vector<std::string> expected;
	for (const std::string character: {"a", "\xC3\xA4", "\xE2\x82\xAC", "\xF0\x9F\x98\x80"})
	{
		std::string value;
		for (int i = 0; i < 10; ++i) value.append(character);
		session() << format("INSERT INTO BoundFullColumn VALUES (%z, '%s')", expected.size(), value), now;
		expected.push_back(value);
	}

	for (std::size_t id = 0; id < expected.size(); ++id)
	{
		const std::string query = format("SELECT Str FROM BoundFullColumn WHERE Id = %z", id);

		std::string str;
		session() << query, into(str), now;
		assertEqual (expected[id], str);

		Poco::UTF16String utf16;
		session() << query, into(utf16), now;
		Poco::UnicodeConverter::convert(utf16, str);
		assertEqual (expected[id], str);

		CLOB clob;
		session() << query, into(clob), now;
		assertEqual (expected[id], std::string(clob.begin(), clob.end()));
	}

	const std::string query("SELECT Str FROM BoundFullColumn ORDER BY Id");
	std::vector<std::string> strings;
	session() << query, into(strings, bulk(static_cast<Poco::UInt32>(expected.size()))), now;
	assertTrue (strings == expected);

	const Poco::Data::RecordSet rs(session(), query);
	assertEqual (expected.size(), rs.rowCount());
	for (std::size_t row = 0; row < expected.size(); ++row)
		assertEqual (expected[row], rs.value(0, row).convert<std::string>());

	dropObject("TABLE", "BoundFullColumn");
}


void ODBCTest::testBulkLongStrings()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// The rows of a bulk string parameter are as long as the size the driver
	// describes for the parameter, or, if it describes none, as the longest
	// value, limited by maxFieldSize.
	dropObject("TABLE", "BulkLongStrings");
	session() << "CREATE TABLE BulkLongStrings (Id INTEGER, Str VARCHAR(4000))", now;

	const Poco::Any maxFieldSize = session().getProperty("maxFieldSize");
	try
	{
		session().setProperty("maxFieldSize", Poco::Any(static_cast<std::size_t>(4096)));
		std::vector<int> ids = {1, 2, 3};
		std::vector<std::string> strings = {std::string(3000, 'a'), std::string(10, 'b'), std::string(1500, 'c')};
		session() << "INSERT INTO BulkLongStrings VALUES (?, ?)", use(ids, bulk), use(strings, bulk), now;

		std::vector<Poco::UTF16String> utf16;
		for (const auto& str: strings)
		{
			Poco::UTF16String u;
			Poco::UnicodeConverter::convert(str, u);
			utf16.push_back(u);
		}
		std::vector<int> utf16Ids = {4, 5, 6};
		session() << "INSERT INTO BulkLongStrings VALUES (?, ?)", use(utf16Ids, bulk), use(utf16, bulk), now;

		for (int id = 1; id <= 6; ++id)
		{
			std::string str;
			session() << "SELECT Str FROM BulkLongStrings WHERE Id = ?", use(id), into(str), now;
			assertEqual (strings[static_cast<std::size_t>((id - 1) % 3)], str);
		}
	}
	catch (...)
	{
		session().setProperty("maxFieldSize", maxFieldSize);
		throw;
	}
	session().setProperty("maxFieldSize", maxFieldSize);
	dropObject("TABLE", "BulkLongStrings");
}


void ODBCTest::testManualUUIDLength()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// Manual and bound extraction read a UUID as 16 bytes; a value of another
	// length is not a UUID.
	recreatePersonBLOBTable();
	std::vector<unsigned char> bytes(20);
	for (std::size_t i = 0; i < bytes.size(); ++i)
		bytes[i] = static_cast<unsigned char>(i + 1);
	Poco::Data::BLOB shortValue(&bytes[0], 8);
	Poco::Data::BLOB exactValue(&bytes[0], 16);
	Poco::Data::BLOB longValue(bytes);
	session() << "INSERT INTO Person VALUES ('a', 'short', 'x', ?)", use(shortValue), now;
	session() << "INSERT INTO Person VALUES ('b', 'exact', 'x', ?)", use(exactValue), now;
	session() << "INSERT INTO Person VALUES ('c', 'long', 'x', ?)", use(longValue), now;

	const bool autoBind = _pSession->getFeature("autoBind");
	const bool autoExtract = _pSession->getFeature("autoExtract");
	try
	{
		_pSession->setFeature("autoBind", true);
		for (bool bound: {false, true})
		{
			_pSession->setFeature("autoExtract", bound);

			Poco::UUID uuid;
			session() << "SELECT Image FROM Person WHERE LastName = 'b'", into(uuid), now;
			Poco::UUID expected;
			expected.copyFrom(reinterpret_cast<const char*>(&bytes[0]));
			assertTrue (uuid == expected);

			for (const char* lastName: {"a", "c"})
			{
				try
				{
					session() << "SELECT Image FROM Person WHERE LastName = ?", bind(std::string(lastName)), into(uuid), now;
					fail ("a value that is not 16 bytes long was extracted as UUID");
				}
				catch (Poco::Data::DataException& ex)
				{
					// a bound value longer than the buffer of 16 bytes does not fit into it
					assertTrue (ex.message().find("a UUID has 16") != std::string::npos ||
						(bound && std::string(lastName) == "c"));
				}
			}
		}
	}
	catch (...)
	{
		_pSession->setFeature("autoBind", autoBind);
		_pSession->setFeature("autoExtract", autoExtract);
		throw;
	}
	_pSession->setFeature("autoBind", autoBind);
	_pSession->setFeature("autoExtract", autoExtract);
}


template <typename S>
void ODBCTest::checkManualString(const std::string& query, std::size_t length, std::size_t maxFieldSize)
{
	S str;
	if (length * sizeof(typename S::value_type) <= maxFieldSize)
	{
		session() << query, into(str), now;
		assertTrue (str == S(length, 'x'));
	}
	else
	{
		try
		{
			session() << query, into(str), now;
			fail ("string longer than maxFieldSize extracted");
		}
		catch (Poco::Data::DataException& ex)
		{
			assertTrue (ex.message().find("exceeds maximum value") != std::string::npos);
		}
	}
}


void ODBCTest::testManualStringChunks()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// Manual extraction reads strings in chunks with SQLGetData() into a
	// buffer of 1024 bytes, which holds 1023 characters or 511 UTF-16 code
	// units and the terminator. The lengths are around one and two chunks;
	// a value of 1024 bytes fits into the default maxFieldSize of 1024 bytes.
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", false);
	dropObject("TABLE", "ManualStringChunks");
	session() << "CREATE TABLE ManualStringChunks (Id INTEGER, Str VARCHAR(4000))", now;
	const std::size_t lengths[] = {511, 512, 513, 1023, 1024, 1025, 2047};
	for (std::size_t length: lengths)
	{
		session() << format("INSERT INTO ManualStringChunks VALUES (%z, '%s')", length, std::string(length, 'x')), now;
	}

	const Poco::Any maxFieldSize = session().getProperty("maxFieldSize");
	try
	{
		for (std::size_t fieldSize: {static_cast<std::size_t>(1024), static_cast<std::size_t>(4096)})
		{
			session().setProperty("maxFieldSize", Poco::Any(fieldSize));
			for (std::size_t length: lengths)
			{
				const std::string query = format("SELECT Str FROM ManualStringChunks WHERE Id = %z", length);
				checkManualString<std::string>(query, length, fieldSize);
				checkManualString<Poco::UTF16String>(query, length, fieldSize);
			}
		}
	}
	catch (...)
	{
		session().setProperty("maxFieldSize", maxFieldSize);
		throw;
	}
	session().setProperty("maxFieldSize", maxFieldSize);
	dropObject("TABLE", "ManualStringChunks");
}


void ODBCTest::testRecordSet()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonDateTimeTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->recordSet();
		i += 2;
	}
}


void ODBCTest::testRecordSetBeforeExecute()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	recreatePersonTable();
	_pExecutor->recordSetBeforeExecute();
}


void ODBCTest::testExecuteDirectAfterExecute()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));

		session() << "INSERT INTO Person VALUES ('Simpson', 'Bart', 'Springfield', 12)", now;

		int count = 0;
		Poco::Data::Statement stmt(session());
		stmt << "SELECT COUNT(*) FROM Person", into(count);
		stmt.execute();
		assertEqual (1, count);

		// the finished execution of the prepared statement left its cursor open
		stmt.executeDirect("DELETE FROM Person");

		session() << "SELECT COUNT(*) FROM Person", into(count), now;
		assertEqual (0, count);

		i += 2;
	}
}


void ODBCTest::testExecuteDirectAgain()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));

		session() << "INSERT INTO Person VALUES ('Simpson', 'Bart', 'Springfield', 12)", now;

		// a direct execution ends the statement, so it accepts the next one
		int count = 0;
		Poco::Data::Statement stmt(session());
		stmt << "SELECT COUNT(*) FROM Person", into(count);
		stmt.execute();
		assertEqual (1, count);
		for (int n = 0; n < 2; ++n)
		{
			stmt.executeDirect("UPDATE Person SET Age = Age + 1");
			assertTrue (stmt.done());
		}
		int age = 0;
		session() << "SELECT Age FROM Person", into(age), now;
		assertEqual (14, age);

		// the second query closes the cursor that the first one left open
		Poco::Data::Statement direct(session());
		for (int n = 0; n < 2; ++n)
		{
			direct.executeDirect("SELECT LastName FROM Person");
			assertTrue (direct.done());
		}

		i += 2;
	}
}


void ODBCTest::testExecuteDirectPaused()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));

		session() << "INSERT INTO Person VALUES ('Simpson', 'Bart', 'Springfield', 12)", now;
		session() << "INSERT INTO Person VALUES ('Simpson', 'Lisa', 'Springfield', 8)", now;

		std::vector<std::string> names;
		Poco::Data::Statement stmt(session());
		stmt << "SELECT FirstName FROM Person ORDER BY FirstName", into(names), limit(1);
		stmt.execute();
		assertTrue (stmt.paused());
		assertEqual (1, names.size());

		// the query abandons the paused execution and closes its cursor
		stmt.executeDirect("UPDATE Person SET Age = Age + 1");
		assertTrue (stmt.done());

		std::vector<int> ages;
		session() << "SELECT Age FROM Person ORDER BY FirstName", into(ages), now;
		assertEqual (2, ages.size());
		assertEqual (13, ages[0]);
		assertEqual (9, ages[1]);

		i += 2;
	}
}


void ODBCTest::testExecuteDirectThenExecute()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));

		session() << "INSERT INTO Person VALUES ('Simpson', 'Bart', 'Springfield', 12)", now;
		session() << "INSERT INTO Person VALUES ('Simpson', 'Lisa', 'Springfield', 8)", now;

		// execute() prepares the query of the direct execution
		{
			Poco::Data::Statement stmt(session());
			stmt.executeDirect("SELECT FirstName, Age FROM Person ORDER BY FirstName");
			stmt.execute();
			Poco::Data::RecordSet rs(stmt);
			assertEqual (2, rs.columnCount());
			assertEqual (2, rs.rowCount());
			assertEqual (std::string("Bart"), rs.value(0, 0).convert<std::string>());
			assertEqual (8, rs.value(1, 1).convert<int>());
		}

		// the extractions created for the previous text are created again
		// for the columns of the query
		{
			Poco::Data::Statement stmt(session());
			stmt << "SELECT COUNT(*) FROM Person";
			stmt.execute();
			stmt.executeDirect("SELECT FirstName, Age FROM Person ORDER BY FirstName");
			stmt.execute();
			Poco::Data::RecordSet rs(stmt);
			assertEqual (2, rs.columnCount());
			assertEqual (0, Poco::icompare(rs.columnName(0), "FirstName"));
			assertEqual (0, Poco::icompare(rs.columnName(1), "Age"));
			assertEqual (2, rs.rowCount());
			assertEqual (std::string("Lisa"), rs.value(0, 1).convert<std::string>());
			assertEqual (12, rs.value(1, 0).convert<int>());

			// a query without columns keeps no column metadata of the earlier
			// text, as for a statement that never returned columns
			stmt.executeDirect("UPDATE Person SET Age = Age");
			stmt.execute();
			Poco::Data::RecordSet updated(stmt);
			assertEqual (0, updated.columnCount());
			try { static_cast<void>(updated.columnName(0)); fail ("must fail"); }
			catch (Poco::IllegalStateException&) { }
		}

		// the extraction of the statement receives the column of the query
		{
			std::vector<std::string> names;
			Poco::Data::Statement stmt(session());
			stmt << "SELECT LastName FROM Person ORDER BY FirstName", into(names);
			stmt.execute();
			assertEqual (2, names.size());
			assertEqual (std::string("Simpson"), names[0]);
			stmt.executeDirect("SELECT FirstName FROM Person ORDER BY FirstName");
			names.clear();
			stmt.execute();
			assertEqual (2, names.size());
			assertEqual (std::string("Bart"), names[0]);
			assertEqual (std::string("Lisa"), names[1]);
		}

		i += 2;
	}
}


void ODBCTest::testCompileAgain()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	class LimitStatement: public Poco::Data::Statement
	{
	public:
		explicit LimitStatement(Poco::Data::Session& session): Poco::Data::Statement(session)
		{
		}

		void setLimit(const Poco::Data::Limit& extrLimit)
		{
			impl()->setExtractionLimit(extrLimit);
		}
	};

	recreatePersonTable();
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);

	session() << "INSERT INTO Person VALUES ('Simpson', 'Bart', 'Springfield', 12)", now;
	session() << "INSERT INTO Person VALUES ('Simpson', 'Lisa', 'Springfield', 8)", now;

	std::vector<std::string> names;
	LimitStatement stmt(session());
	stmt << "SELECT FirstName FROM Person ORDER BY FirstName", into(names, bulk(4));
	// a bulk extraction without a limit fails in doPrepare(), after the
	// preparator of the compilation was created
	stmt.setLimit(Poco::Data::Limit(Poco::Data::Limit::LIMIT_UNLIMITED));
	try
	{
		stmt.execute();
		fail ("a bulk extraction without a limit was executed");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}

	// the compilation runs again, with the preparator it creates
	stmt.setLimit(Poco::Data::Limit(4));
	stmt.execute();
	// a bulk extraction sizes the container to the bulk size
	assertEqual (4, names.size());
	assertEqual (std::string("Bart"), names[0]);
	assertEqual (std::string("Lisa"), names[1]);
}


void ODBCTest::testExecuteDirectColumnBinding()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// The first preparation binds the column to a buffer of its preparator. The
	// preparation after executeDirect() extracts with SQLGetData() and binds no
	// column, so the fetch must not write into the buffer of the discarded one.
	// Without a sanitizer that buffer may still look valid; ASan reports the write.
	recreatePersonTable();
	const bool autoBind = _pSession->getFeature("autoBind");
	const bool autoExtract = _pSession->getFeature("autoExtract");
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);

	session() << "INSERT INTO Person VALUES ('Simpson', 'Bart', 'Springfield', 12)", now;
	session() << "INSERT INTO Person VALUES ('Simpson', 'Lisa', 'Springfield', 8)", now;

	std::vector<std::string> names;
	Poco::Data::Statement stmt(session());
	stmt << "SELECT FirstName FROM Person ORDER BY FirstName", into(names);
	stmt.execute();
	assertEqual (2, names.size());
	stmt.executeDirect("SELECT LastName FROM Person ORDER BY FirstName");

	_pSession->setFeature("autoExtract", false);
	names.clear();
	try
	{
		stmt.execute();
	}
	catch (...)
	{
		_pSession->setFeature("autoBind", autoBind);
		_pSession->setFeature("autoExtract", autoExtract);
		throw;
	}
	_pSession->setFeature("autoBind", autoBind);
	_pSession->setFeature("autoExtract", autoExtract);
	assertEqual (2, names.size());
	assertEqual (std::string("Simpson"), names[0]);
	assertEqual (std::string("Simpson"), names[1]);
}


void ODBCTest::testExecuteDirectBulkExtraction()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// The bulk extractions that the statement created itself are created
	// again, in bulk, for the columns of the query of executeDirect().
	recreatePersonTable();
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);

	session() << "INSERT INTO Person VALUES ('Simpson', 'Bart', 'Springfield', 12)", now;
	session() << "INSERT INTO Person VALUES ('Simpson', 'Lisa', 'Springfield', 8)", now;

	Poco::Data::Statement stmt(session());
	stmt << "SELECT Age FROM Person ORDER BY FirstName", bulk(2);
	stmt.execute();
	stmt.executeDirect("SELECT FirstName, Age FROM Person ORDER BY FirstName");
	stmt.execute();
	Poco::Data::RecordSet rs(stmt);
	assertEqual (2, rs.columnCount());
	assertEqual (2, rs.rowCount());
	assertEqual (std::string("Lisa"), rs.value(0, 1).convert<std::string>());
	assertEqual (12, rs.value(1, 0).convert<int>());
}


void ODBCTest::testExecuteDirectRemovedBinding()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// A binding removed from the statement keeps the Binder of the first
	// compilation. The compilation after executeDirect() creates another
	// Binder, and the earlier one must not use the handle of the statement
	// either once the statement is gone. Without a sanitizer the freed handle
	// may still look valid; ASan reports the read.
	recreatePersonTable();
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);

	std::string lastName("Simpson");
	Poco::Data::AbstractBindingVec bindings;
	{
		Poco::Data::Statement stmt(session());
		stmt << "INSERT INTO Person (LastName, FirstName, Address, Age) VALUES (?, 'Bart', 'Springfield', 12)",
			use(lastName, "lastName");
		stmt.execute();
		bindings = stmt.bindings();
		stmt.removeBind("lastName");
		stmt.executeDirect("DELETE FROM Person WHERE Age = 99");
		stmt.execute();
	}
	assertEqual (static_cast<std::size_t>(1), bindings.size());
	bindings[0]->reset();
	bindings.clear();

	int count = 0;
	session() << "SELECT COUNT(*) FROM Person", into(count), now;
	assertEqual (1, count);
}


void ODBCTest::testDateTime()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonDateTimeTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->dateTime();
		i += 2;
	}
}


void ODBCTest::testDate()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonDateTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->date();
		i += 2;
	}
}


void ODBCTest::testTime()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTimeTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->time();
		i += 2;
	}
}


void ODBCTest::testFloat()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateFloatsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->floats();
		i += 2;
	}
}


void ODBCTest::testDouble()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateFloatsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->doubles();
		i += 2;
	}
}


void ODBCTest::testUUID()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateUUIDsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->uuids();
		i += 2;
	}
}


void ODBCTest::testUUIDFromText()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	const std::string text = "00112233-4455-6677-8899-aabbccddeeff";
	const Poco::UUID expected(text);
	recreateUUIDsTable();
	session() << "INSERT INTO Strings VALUES ('" << text << "')", now;

	_pSession->setFeature("autoBind", true);
	for (bool bound: {false, true})
	{
		_pSession->setFeature("autoExtract", bound);

		Poco::UUID uuid;
		session() << "SELECT str FROM Strings", into(uuid), now;
		assertEqual (expected.toString(), uuid.toString());

		Poco::Nullable<Poco::UUID> nullable;
		session() << "SELECT str FROM Strings", into(nullable), now;
		assertEqual (expected.toString(), nullable.value().toString());

		Any any;
		session() << "SELECT str FROM Strings", into(any), now;
		assertEqual (expected.toString(), AnyCast<Poco::UUID>(any).toString());
	}
}


void ODBCTest::testUUIDToText()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	const Poco::UUID uuid("00112233-4455-6677-8899-aabbccddeeff");
	recreateUUIDsTable();
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);

	session() << "INSERT INTO Strings VALUES (?)", bind(uuid), now;
	std::string text;
	session() << "SELECT CAST(str AS VARCHAR(36)) FROM Strings", into(text), now;
	assertEqual (uuid.toString(), Poco::toLower(text));

	// a bound value finds the row that the server stored from the text
	recreateUUIDsTable();
	session() << "INSERT INTO Strings VALUES ('" << uuid.toString() << "')", now;
	int count = 0;
	session() << "SELECT COUNT(*) FROM Strings WHERE str = ?", into(count), bind(uuid), now;
	assertEqual (1, count);
}


void ODBCTest::testUUIDsBulkToText()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);
	recreateUUIDsTable();

	std::vector<Poco::UUID> uuids =
	{
		Poco::UUID("00112233-4455-6677-8899-aabbccddeeff"),
		Poco::UUID("49cf6461-9b62-4163-9659-5472ef73153d")
	};
	session() << "INSERT INTO Strings VALUES (?)", use(uuids, bulk), now;

	std::vector<std::string> texts;
	session() << "SELECT CAST(str AS VARCHAR(36)) AS txt FROM Strings ORDER BY txt", into(texts), now;
	assertEqual (uuids.size(), texts.size());
	for (std::size_t i = 0; i < uuids.size(); ++i)
		assertEqual (uuids[i].toString(), Poco::toLower(texts[i]));
}


void ODBCTest::testUUIDInBinaryColumn()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// a binary column holds the UUID in network byte order
	const Poco::UUID uuid("00112233-4455-6677-8899-aabbccddeeff");
	std::vector<char> expected(16);
	uuid.copyTo(expected.data());

	recreatePersonBLOBTable();
	_pSession->setFeature("autoBind", true);
	session() << "INSERT INTO Person VALUES ('a', 'b', 'c', ?)", bind(uuid), now;
	for (bool bound: {false, true})
	{
		_pSession->setFeature("autoExtract", bound);

		Poco::Data::BLOB blob;
		session() << "SELECT Image FROM Person", into(blob), now;
		assertTrue (blob == Poco::Data::BLOB(reinterpret_cast<const unsigned char*>(expected.data()), expected.size()));

		Poco::UUID result;
		session() << "SELECT Image FROM Person", into(result), now;
		assertEqual (uuid.toString(), result.toString());
	}
}


void ODBCTest::testTuple()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateTuplesTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->tuples();
		i += 2;
	}
}


void ODBCTest::testTupleVector()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateTuplesTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->tupleVector();
		i += 2;
	}
}


void ODBCTest::testInternalExtraction()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateVectorsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->internalExtraction();
		i += 2;
	}
}


void ODBCTest::testFilter()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateVectorsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->filter();
		i += 2;
	}
}


void ODBCTest::testInternalBulkExtraction()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	recreatePersonTable();
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);
#ifdef POCO_ODBC_UNICODE
	_pExecutor->internalBulkExtractionUTF16();
#else
	_pExecutor->internalBulkExtraction();
#endif
}


void ODBCTest::testInternalStorageType()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateVectorsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->internalStorageType();
		i += 2;
	}
}


void ODBCTest::testNull()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// test for NOT NULL violation exception
	for (int i = 0; i < 8;)
	{
		recreateNullsTable("NOT NULL");
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->notNulls();
		i += 2;
	}

	// test for null insertion
	for (int i = 0; i < 8;)
	{
		recreateNullsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->nulls();
		i += 2;
	}
}


void ODBCTest::testRowIterator()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateVectorsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->rowIterator();
		i += 2;
	}
}


void ODBCTest::testStdVectorBool()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateBoolTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->stdVectorBool();
		i += 2;
	}
}


void ODBCTest::testAsync()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateIntsTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->asynchronous(2000);
		i += 2;
	}
}


void ODBCTest::testAny()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateAnysTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->any();

		i += 2;
	}
}


void ODBCTest::testDynamicAny()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateAnysTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->dynamicAny();

		i += 2;
	}
}


namespace
{
	DateTime toDateTime(const Any& any)
		// Returns the value of a DATE or TIMESTAMP column extracted into any.
		// Drivers can describe DATE columns as timestamps.
	{
		if (any.type() == typeid(Poco::Data::Date))
		{
			const Poco::Data::Date& date = Poco::RefAnyCast<Poco::Data::Date>(any);
			return DateTime(date.year(), date.month(), date.day());
		}
		return AnyCast<DateTime>(any);
	}
}


void ODBCTest::testAnyDateTime()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// Bound extraction into Poco::Any and Poco::Dynamic::Var binds DATE and
	// TIMESTAMP columns as the ODBC structures the extraction of
	// Poco::Data::Date and Poco::DateTime reads. Containers that are not
	// bulk-extracted are extracted row by row in the same way.
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);
	recreateNullableTable();
	DateTime dateTime(2001, 2, 3, 4, 5, 6);
	Poco::Data::Date date(2001, 2, 3);
	session() << "INSERT INTO NullableTest (EmptyInteger, EmptyDateTime, EmptyDate) VALUES (1, ?, ?)",
		use(dateTime), use(date), now;
	session() << "INSERT INTO NullableTest (EmptyInteger) VALUES (2)", now;

	Any anyDateTime;
	Any anyDate;
	session() << "SELECT EmptyDateTime, EmptyDate FROM NullableTest WHERE EmptyInteger = 1",
		into(anyDateTime), into(anyDate), now;
	assertTrue (toDateTime(anyDateTime) == dateTime);
	assertTrue (Poco::Data::Date(toDateTime(anyDate)) == date);

	Var varDateTime;
	Var varDate;
	session() << "SELECT EmptyDateTime, EmptyDate FROM NullableTest WHERE EmptyInteger = 1",
		into(varDateTime), into(varDate), now;
	assertTrue (varDateTime.convert<DateTime>() == dateTime);
	assertTrue (Poco::Data::Date(varDate.convert<DateTime>()) == date);

	Poco::Nullable<Any> nullableAny;
	Poco::Nullable<Var> nullableVar;
	session() << "SELECT EmptyDateTime, EmptyDate FROM NullableTest WHERE EmptyInteger = 1",
		into(nullableAny), into(nullableVar), now;
	assertFalse (nullableAny.isNull());
	assertTrue (toDateTime(nullableAny.value()) == dateTime);
	assertFalse (nullableVar.isNull());
	assertTrue (Poco::Data::Date(nullableVar.value().convert<DateTime>()) == date);
	session() << "SELECT EmptyDateTime, EmptyDate FROM NullableTest WHERE EmptyInteger = 2",
		into(nullableAny), into(nullableVar), now;
	assertTrue (nullableAny.isNull());
	assertTrue (nullableVar.isNull());

	std::vector<Any> anyDateTimes;
	std::vector<Var> varDates;
	session() << "SELECT EmptyDateTime, EmptyDate FROM NullableTest ORDER BY EmptyInteger",
		into(anyDateTimes), into(varDates), now;
	assertTrue (2 == anyDateTimes.size());
	assertTrue (toDateTime(anyDateTimes[0]) == dateTime);
	assertTrue (anyDateTimes[1].empty());
	assertTrue (2 == varDates.size());
	assertTrue (Poco::Data::Date(varDates[0].convert<DateTime>()) == date);
	assertTrue (varDates[1].isEmpty());
}


void ODBCTest::testAnyTime()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// TIME columns are bound as the ODBC structure the extraction of
	// Poco::Data::Time reads.
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);
	recreatePersonTimeTable();
	Poco::Data::Time timeOfDay(4, 5, 6);
	session() << "INSERT INTO Person VALUES ('a', 'b', 'c', ?)", use(timeOfDay), now;
	session() << "INSERT INTO Person (LastName) VALUES ('n')", now;

	Any any;
	Var var;
	session() << "SELECT BornTime, BornTime FROM Person WHERE LastName = 'a'", into(any), into(var), now;
	assertTrue (AnyCast<Poco::Data::Time>(any) == timeOfDay);
	assertTrue (var.extract<Poco::Data::Time>() == timeOfDay);

	Poco::Nullable<Any> nullableAny;
	Poco::Nullable<Var> nullableVar;
	session() << "SELECT BornTime, BornTime FROM Person WHERE LastName = 'n'", into(nullableAny), into(nullableVar), now;
	assertTrue (nullableAny.isNull());
	assertTrue (nullableVar.isNull());
}


void ODBCTest::testAnyUUID()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// GUID columns are bound as the SQLGUID the extraction of Poco::UUID
	// reads.
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);
	recreateUUIDsTable();
	Poco::UUID uuid("49cf6461-9b62-4163-9659-5472ef73153d");
	session() << "INSERT INTO Strings VALUES (?)", use(uuid), now;
	session() << "INSERT INTO Strings VALUES (NULL)", now;

	Any any;
	Var var;
	session() << "SELECT str, str FROM Strings WHERE str IS NOT NULL", into(any), into(var), now;
	assertTrue (AnyCast<Poco::UUID>(any) == uuid);
	assertTrue (var.extract<Poco::UUID>() == uuid);

	Poco::Nullable<Any> nullableAny;
	Poco::Nullable<Var> nullableVar;
	session() << "SELECT str, str FROM Strings WHERE str IS NULL", into(nullableAny), into(nullableVar), now;
	assertTrue (nullableAny.isNull());
	assertTrue (nullableVar.isNull());
}


template <typename C>
void ODBCTest::checkBulkAnyRejected(const std::string& query)
{
	C values;
	try
	{
		session() << query, into(values, bulk(2)), now;
		fail ("bulk extraction into a container of Poco::Any or Poco::Dynamic::Var executed");
	}
	catch (Poco::NotImplementedException&)
	{
	}
}


void ODBCTest::testAnyBulk()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// Bulk extraction into containers of Poco::Any and Poco::Dynamic::Var is
	// not supported. The statement is rejected before any column is bound.
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);
	recreateNullableTable();
	session() << "INSERT INTO NullableTest (EmptyInteger) VALUES (1)", now;
	session() << "INSERT INTO NullableTest (EmptyInteger) VALUES (2)", now;
	const std::string query("SELECT EmptyInteger FROM NullableTest");
	checkBulkAnyRejected<std::vector<Any>>(query);
	checkBulkAnyRejected<std::deque<Any>>(query);
	checkBulkAnyRejected<std::list<Any>>(query);
	checkBulkAnyRejected<std::vector<Var>>(query);
	checkBulkAnyRejected<std::deque<Var>>(query);
	checkBulkAnyRejected<std::list<Var>>(query);
}


void ODBCTest::testAnyBoundType()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	// Bound extraction into Poco::Any and Poco::Dynamic::Var reads the buffer as
	// the type the Preparator bound it for, which the driver described before
	// the execution. A driver can describe a column differently after the
	// fetch; the SQLite driver does so for COUNT(*). Here the Extractor
	// describes the column of a second statement, an integer, while the buffer
	// was bound for the character column of the first one.
	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);
	recreateNullableTable();
	session() << "INSERT INTO NullableTest (EmptyString, EmptyInteger) VALUES ('abc', 7)", now;

	auto* pImpl = dynamic_cast<Poco::Data::ODBC::SessionImpl*>(session().impl());
	assertNotNullPtr (pImpl);
	const Poco::Data::ODBC::StatementHandle stringStmt(pImpl->dbc());
	const Poco::Data::ODBC::StatementHandle integerStmt(pImpl->dbc());

	Poco::Data::ODBC::Preparator::Ptr pPreparator =
		new Poco::Data::ODBC::Preparator(stringStmt, "SELECT EmptyString FROM NullableTest", 1024);
	assertTrue (1 == pPreparator->columns());
	pPreparator->prepare(0, Var());
	assertFalse (Utility::isError(SQLExecute(stringStmt.handle())));
	assertFalse (Utility::isError(SQLFetch(stringStmt.handle())));
	// closes the cursor; the fetched value stays in the bound buffer
	assertFalse (Utility::isError(SQLFreeStmt(stringStmt.handle(), SQL_CLOSE)));

	Poco::Data::ODBC::Preparator integerPreparator(integerStmt, "SELECT EmptyInteger FROM NullableTest", 1024);
	Poco::Data::ODBC::Extractor extractor(integerStmt, pPreparator);

	Var var;
	assertTrue (extractor.extract(0, var));
	assertTrue (var.convert<std::string>() == "abc");
	Any any;
	assertTrue (extractor.extract(0, any));
	// drivers can describe character columns as wide character columns
	std::string str;
	if (any.type() == typeid(Poco::UTF16String))
		Poco::UnicodeConverter::convert(AnyCast<Poco::UTF16String>(any), str);
	else
		str = AnyCast<std::string>(any);
	assertTrue (str == "abc");

	// typed extraction checks the type of the bound buffer
	Poco::Int32 integer = 0;
	try
	{
		extractor.extract(0, integer);
		fail ("Int32 extracted from a character buffer");
	}
	catch (Poco::BadCastException&)
	{
	}
	Poco::Data::Date date;
	try
	{
		extractor.extract(0, date);
		fail ("Date extracted from a character buffer");
	}
	catch (Poco::BadCastException&)
	{
	}
	Poco::Data::Time timeOfDay;
	try
	{
		extractor.extract(0, timeOfDay);
		fail ("Time extracted from a character buffer");
	}
	catch (Poco::BadCastException&)
	{
	}
	DateTime dateTime;
	try
	{
		extractor.extract(0, dateTime);
		fail ("DateTime extracted from a character buffer");
	}
	catch (Poco::BadCastException&)
	{
	}
}


void ODBCTest::testMultipleResults()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->multipleResults();

		i += 2;
	}
}


void ODBCTest::testSQLChannel()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateLogTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->sqlChannel(_rConnectString);

		i += 2;
	}
}


void ODBCTest::testSQLLogger()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateLogTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->sqlLogger(_rConnectString);

		i += 2;
	}
}


void ODBCTest::testAutoCommit()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->autoCommit(_rConnectString);
		i += 2;
	}
}


void ODBCTest::testTransactionIsolation()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->transactionIsolation();
		i += 2;
	}
}


void ODBCTest::testSessionTransaction()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->sessionTransaction(_rConnectString);
		i += 2;
	}
}


void ODBCTest::testSessionTransactionNoAutoCommit()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->sessionTransactionNoAutoCommit(_rConnectString);
		i += 2;
	}
}


void ODBCTest::testTransaction()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->transaction(_rConnectString, _readUncommitted);
		i += 2;
	}
}


void ODBCTest::testTransactor()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->transactor();
		i += 2;
	}
}


void ODBCTest::testNullable()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateNullableTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->nullable();
		i += 2;
	}
}


void ODBCTest::testStdOptional()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateNullableStringTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->stdOptional();
		i += 2;
	}
}


void ODBCTest::testStdTupleWithOptional()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateNullableStringTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->stdTupleWithOptional();
		i += 2;
	}
}


void ODBCTest::testUnicode()
{
#if defined (POCO_ODBC_UNICODE)
	if (_pSession == nullptr) failmsg("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateUnicodeTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i + 1));
		_pExecutor->unicode(_rConnectString);
		i += 2;
	}
#else
	std::cout << "Not an UNICODE build, skipping." << std::endl;
#endif
}


void ODBCTest::testEncoding()
{
#if defined (POCO_ODBC_UNICODE)
	if (_pSession == nullptr) failmsg("Test not available.");

	for (int i = 0; i < 8;)
	{
		recreateEncodingTables();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i + 1));
		_pExecutor->encoding(_rConnectString);
		i += 2;
	}
#else
	std::cout << "Not an UNICODE build, skipping." << std::endl;
#endif
}


void ODBCTest::testReconnect()
{
	if (_pSession == nullptr) failmsg ("Test not available.");

	std::string tableName("Person");

	for (int i = 0; i < 8;)
	{
		recreatePersonTable();
		_pSession->setFeature("autoBind", bindValue(i));
		_pSession->setFeature("autoExtract", bindValue(i+1));
		_pExecutor->reconnect();
		i += 2;
	}
}


bool ODBCTest::canConnect(const std::string& driver,
	std::string& dsn,
	std::string& uid,
	std::string& pwd,
	std::string& dbConnString,
	const std::string& db,
	bool quiet)
{
	Utility::DriverMap::iterator itDrv = _drivers.begin();
	for (; itDrv != _drivers.end(); ++itDrv)
	{
		if (((itDrv->first).find(driver) != std::string::npos))
		{
			std::cout << "Driver found: " << itDrv->first
				<< " (" << itDrv->second << ')' << std::endl;
			break;
		}
	}

	if (_drivers.end() == itDrv)
	{
		dsn = "";
		uid = "";
		pwd = "";
		dbConnString = "";
		if (!quiet)
			std::cout << driver << " driver NOT found, tests not available." << std::endl;
		return false;
	}

	Utility::DSNMap dataSources;
	static_cast<void>(Utility::dataSources(dataSources));
	if (dataSources.size() > 0)
	{
		std::cout << dataSources.size() << " DSNs found, enumerating ..." << std::endl;
		for (const auto& [sourceName, sourceDriver]: dataSources)
		{
			if (sourceName == dsn && sourceDriver == driver)
			{
				std::cout << "DSN found: " << sourceName
					<< " (" << sourceDriver << ')' << std::endl;

				dbConnString = format("DSN=%s;UID=%s;PWD=%s;", dsn, uid, pwd);
				if (!db.empty())
					format(dbConnString, "DATABASE=%s;", db);

				return true;
			}
		}
	}
	else
		std::cout << "No DSNs found, will attempt DSN-less connection ..." << std::endl;

	dsn = "";
	return true;
}


void ODBCTest::setUp()
{
}


void ODBCTest::tearDown()
{
}


ODBCTest::SessionPtr ODBCTest::init(const std::string& driver,
	std::string& dsn,
	std::string& uid,
	std::string& pwd,
	std::string& dbConnString,
	const std::string& db,
	const std::string& dbEncoding,
	bool quiet)
{
	static_cast<void>(Utility::drivers(_drivers));
	if (!canConnect(driver, dsn, uid, pwd, dbConnString, db, quiet)) return nullptr;

	try
	{
		std::cout << "Connecting to [" << dbConnString << ']' << std::endl;
		SessionPtr ptr = new Session(Poco::Data::ODBC::Connector::KEY, dbConnString, 5);
		if (!dbEncoding.empty())
			ptr->setProperty("dbEncoding", dbEncoding);
		return ptr;
	}catch (ConnectionFailedException& ex)
	{
		std::cout << ex.displayText() << std::endl;
		return nullptr;
	}
}
