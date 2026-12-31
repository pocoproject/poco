//
// ODBCSQLServerTest.cpp
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ODBCSQLServerTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/String.h"
#include "Poco/Format.h"
#include "Poco/Any.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Tuple.h"
#include "Poco/DateTime.h"
#include "Poco/Data/RecordSet.h"
#include "Poco/UnicodeConverter.h"
#include "Poco/UTFString.h"
#include "Poco/Data/ODBC/Diagnostics.h"
#include "Poco/Data/ODBC/ODBCException.h"
#include "Poco/Data/ODBC/ODBCStatementImpl.h"
#include <iostream>
#include <string>
#include <vector>


using namespace std::string_literals;
using namespace Poco::Data::Keywords;
using Poco::Data::DataException;
using Poco::Data::Statement;
using Poco::Data::RecordSet;
using Poco::Data::CLOB;
using Poco::Data::ODBC::Utility;
using Poco::Data::ODBC::ConnectionException;
using Poco::Data::ODBC::StatementException;
using Poco::Data::ODBC::StatementDiagnostics;
using Poco::format;
using Poco::Tuple;
using Poco::Any;
using Poco::AnyCast;
using Poco::Dynamic::Var;
using Poco::DateTime;


// uncomment to force FreeTDS on Windows
//#define FORCE_FREE_TDS

// uncomment to use native SQL driver
//#define POCO_ODBC_USE_SQL_NATIVE

// FreeTDS version selection guide: http://www.freetds.org/userguide/choosingtdsprotocol.htm
// (see #define FREE_TDS_VERSION below)


#if !defined(FORCE_FREE_TDS)
	#ifdef POCO_ODBC_USE_SQL_NATIVE
		#define MS_SQL_SERVER_ODBC_DRIVER "SQL Server Native Client 10.0"
	#else
		#define MS_SQL_SERVER_ODBC_DRIVER "ODBC Driver 18 for SQL Server"
	#endif
	#pragma message ("Using " MS_SQL_SERVER_ODBC_DRIVER " driver")
#else
	#define MS_SQL_SERVER_ODBC_DRIVER "FreeTDS"
	#define FREE_TDS_VERSION "7.4"
	#pragma message ("Using " MS_SQL_SERVER_ODBC_DRIVER " driver, version " FREE_TDS_VERSION)
#endif

#if POCO_DATA_SQL_SERVER_BIG_STRINGS
	#pragma message ("MS SQLServer ODBC big string capability ENABLED")
#else
	#pragma message ("MS SQLServer ODBC big string capability DISABLED")
#endif

#define MS_SQL_SERVER_DSN "PocoDataSQLServerTest"
#define MS_SQL_SERVER_SERVER POCO_ODBC_TEST_DATABASE_SERVER
#define MS_SQL_SERVER_PORT "1433"
#define MS_SQL_SERVER_DB "model"
#define MS_SQL_SERVER_UID "sa"
#define MS_SQL_SERVER_PWD "Pocopoco1"


ODBCTest::SessionPtr ODBCSQLServerTest::_pSession;
ODBCTest::SessionPtr ODBCSQLServerTest::_pEncSession;
ODBCTest::ExecPtr    ODBCSQLServerTest::_pExecutor;
std::string          ODBCSQLServerTest::_driver = MS_SQL_SERVER_ODBC_DRIVER;
std::string          ODBCSQLServerTest::_dsn = MS_SQL_SERVER_DSN;
std::string          ODBCSQLServerTest::_uid = MS_SQL_SERVER_UID;
std::string          ODBCSQLServerTest::_pwd = MS_SQL_SERVER_PWD;
std::string          ODBCSQLServerTest::_db  = MS_SQL_SERVER_DB;

std::string ODBCSQLServerTest::_connectString = "DRIVER=" MS_SQL_SERVER_ODBC_DRIVER ";"
	"UID=" MS_SQL_SERVER_UID ";"
	"PWD=" MS_SQL_SERVER_PWD ";"
	"DATABASE=" MS_SQL_SERVER_DB ";"
	"SERVER=" MS_SQL_SERVER_SERVER ";"
	"PORT=" MS_SQL_SERVER_PORT ";"
	"TrustServerCertificate=yes;"
	"Encrypt=no"
#ifdef FREE_TDS_VERSION
	"TDS_Version=" FREE_TDS_VERSION ";"
#endif
	;


ODBCSQLServerTest::ODBCSQLServerTest(const std::string& name):
	ODBCTest(name, _pSession, _pExecutor, _dsn, _uid, _pwd, _connectString)
{
}


ODBCSQLServerTest::~ODBCSQLServerTest() = default;


void ODBCSQLServerTest::testBareboneODBC()
{
	std::string createString = "CREATE TABLE Test "
		"(First VARCHAR(30),"
		"Second VARCHAR(30),"
		"Third VARBINARY(30),"
		"Fourth INTEGER,"
		"Fifth FLOAT,"
		"Sixth DATETIME)";

	executor().bareboneODBCTest(dbConnString(), createString,
		SQLExecutor::PB_IMMEDIATE, SQLExecutor::DE_MANUAL, true, "CONVERT(VARBINARY(30),?)");
	executor().bareboneODBCTest(dbConnString(), createString,
		SQLExecutor::PB_IMMEDIATE, SQLExecutor::DE_BOUND, true, "CONVERT(VARBINARY(30),?)");
	executor().bareboneODBCTest(dbConnString(), createString,
		SQLExecutor::PB_AT_EXEC, SQLExecutor::DE_MANUAL, true, "CONVERT(VARBINARY(30),?)");
	executor().bareboneODBCTest(dbConnString(), createString,
		SQLExecutor::PB_AT_EXEC, SQLExecutor::DE_BOUND, true, "CONVERT(VARBINARY(30),?)");

	createString = "CREATE TABLE Test "
		"(First VARCHAR(30),"
		"Second INTEGER,"
		"Third FLOAT)";

	executor().bareboneODBCMultiResultTest(dbConnString(), createString, SQLExecutor::PB_IMMEDIATE, SQLExecutor::DE_MANUAL);
	executor().bareboneODBCMultiResultTest(dbConnString(), createString, SQLExecutor::PB_IMMEDIATE, SQLExecutor::DE_BOUND);
	executor().bareboneODBCMultiResultTest(dbConnString(), createString, SQLExecutor::PB_AT_EXEC, SQLExecutor::DE_MANUAL);
	executor().bareboneODBCMultiResultTest(dbConnString(), createString, SQLExecutor::PB_AT_EXEC, SQLExecutor::DE_BOUND);

	dropObject("PROCEDURE", "TestStoredProcedure");
	createString = "CREATE PROCEDURE TestStoredProcedure(@inParam VARCHAR(MAX), @outParam VARCHAR(MAX) OUTPUT) AS "
		"BEGIN "
		" DECLARE @retVal int;"
		" SET @outParam = @inParam; "
		" SET @retVal = @outParam;"
		" RETURN @retVal;"
		"END;";

	std::string execString = "{? = CALL TestStoredProcedure(?, ?)}";

	executor().bareboneODBCStoredFuncTest(dbConnString(), createString, execString, SQLExecutor::PB_IMMEDIATE, SQLExecutor::DE_MANUAL);
	executor().bareboneODBCStoredFuncTest(dbConnString(), createString, execString, SQLExecutor::PB_IMMEDIATE, SQLExecutor::DE_BOUND);
	// data at exec fails for the SNAC driver - for some reason, SQLParamData() never reports the return parameter
	// newer drivers work fine
	if (std::string(MS_SQL_SERVER_ODBC_DRIVER) != "SQL Server")
	{
		executor().bareboneODBCStoredFuncTest(dbConnString(), createString, execString, SQLExecutor::PB_AT_EXEC, SQLExecutor::DE_MANUAL);
		executor().bareboneODBCStoredFuncTest(dbConnString(), createString, execString, SQLExecutor::PB_AT_EXEC, SQLExecutor::DE_BOUND);
	}
	else
		std::cout << "Parameter at exec binding tests disabled for " << MS_SQL_SERVER_ODBC_DRIVER << std::endl;
}

void ODBCSQLServerTest::testTempTable()
{
	session() << "IF(OBJECT_ID('tempdb..#test') is not null) drop table #test;", now;

	std::string query("create table #test (s1 int,s2 int ,s3 int);");
	Statement stmt(session());
	stmt.executeDirect(query);
	session() << "insert into #test select 1,2,3;", now;

	using testParam = Poco::Tuple<int, int, int>;
	std::vector<testParam> testParams;
	session() << ("select * from #test;"), into(testParams), now;

	assertEquals(1, static_cast<long>(testParams.size()));

	assertEquals(1, testParams.front().get<0>());
	assertEquals(2, testParams.front().get<1>());
	assertEquals(3, testParams.front().get<2>());
}


void ODBCSQLServerTest::testBLOB()
{
	const std::size_t maxFldSize = 250000;
	session().setProperty("maxFieldSize", Poco::Any(maxFldSize-1));
	recreatePersonBLOBTable();

	try
	{
		executor().blob(maxFldSize, "CONVERT(VARBINARY(MAX),?)");
		failmsg(__func__);
	}
	catch (DataException&)
	{
		session().setProperty("maxFieldSize", Poco::Any(maxFldSize));
	}

	for (int i = 0; i < 8;)
	{
		recreatePersonBLOBTable();
		session().setFeature("autoBind", bindValue(i));
		session().setFeature("autoExtract", bindValue(i+1));
		executor().blob(maxFldSize, "CONVERT(VARBINARY(MAX),?)");
		i += 2;
	}

	recreatePersonBLOBTable();
	try
	{
		executor().blob(maxFldSize+1, "CONVERT(VARBINARY(MAX),?)");
		failmsg (__func__);
	}
	catch (DataException&) { }
}


void ODBCSQLServerTest::testBigString()
{
#if defined(POCO_DATA_ODBC_HAVE_SQL_SERVER_EXT) && POCO_DATA_SQL_SERVER_BIG_STRINGS
	const int limitSize = 8000, overLimitSize = 16002;
	std::string lastName(overLimitSize, 'l');
	std::string firstName(limitSize, 'f');
	std::string address("Address");
	int age = 42;

	for (int i = 0; i < 8;)
	{
		recreatePersonBigStringTable();
		session().setFeature("autoBind", bindValue(i));
		session().setFeature("autoExtract", bindValue(i + 1));
		session().setProperty("maxFieldSize", overLimitSize+1);
		try
		{
			session() << "DELETE FROM Person"s, now;
			session() << "INSERT INTO Person VALUES (?,?,?,?)"s,
				use(lastName), use(firstName), use(address), use(age), now;
			lastName.clear();
			firstName.clear();
			address.clear();
			age = 0;

			session() << "SELECT LastName /*VARCHAR(MAX)*/, FirstName /*VARCHAR(8000)*/, Address /*VARCHAR(30)*/, Age FROM Person"s,
				into(lastName), into(firstName), into(address), into(age), now;

			assertEqual(lastName, std::string(overLimitSize, 'l'));
			assertEqual(firstName, std::string(limitSize, 'f'));
			assertEqual(address, "Address"s);
			assertEqual(age, 42);
		}
		catch (DataException& ce)
		{
			std::cout << ce.displayText() << std::endl;
			failmsg (__func__);
		}
		i += 2;
	}
#else
	std::cout << "SQL Server extensions not enabled.";
#endif // POCO_DATA_ODBC_HAVE_SQL_SERVER_EXT && POCO_DATA_SQL_SERVER_BIG_STRINGS
}


void ODBCSQLServerTest::testBigStringVector()
{
#if defined(POCO_DATA_ODBC_HAVE_SQL_SERVER_EXT) && POCO_DATA_SQL_SERVER_BIG_STRINGS
	const int limitSize = 8000, overLimitSize = 16002, entries = 10;
	std::string lastName(overLimitSize, 'l');
	std::vector<std::string> lastNameVec(entries, lastName);
	std::string firstName(limitSize, 'f');
	std::vector<std::string> firstNameVec(entries, firstName);
	std::string address("Address");
	std::vector<std::string> addressVec(entries, address);
	int age = 42;
	std::vector<int> ageVec(10, age);

	for (int i = 0; i < 8;)
	{
		recreatePersonBigStringTable();
		session().setFeature("autoBind", bindValue(i));
		session().setFeature("autoExtract", bindValue(i + 1));
		session().setProperty("maxFieldSize", overLimitSize + 1);
		try
		{
			session() << "DELETE FROM Person"s, now;
			session() << "INSERT INTO Person VALUES (?,?,?,?)"s,
				use(lastNameVec), use(firstNameVec), use(addressVec), use(ageVec), now;
			lastNameVec.clear();
			firstNameVec.clear();
			addressVec.clear();
			ageVec.clear();

			assertEqual(lastNameVec.size(), 0);
			assertEqual(firstNameVec.size(), 0);
			assertEqual(addressVec.size(), 0);
			assertEqual(ageVec.size(), 0);

			session() << "SELECT LastName /*VARCHAR(MAX)*/, FirstName /*VARCHAR(8000)*/, Address /*VARCHAR(30)*/, Age FROM Person"s,
				into(lastNameVec), into(firstNameVec), into(addressVec), into(ageVec), now;

			assertEqual(lastNameVec.size(), entries);
			assertEqual(firstNameVec.size(), entries);
			assertEqual(addressVec.size(), entries);
			assertEqual(ageVec.size(), entries);

			for (int i = 0; i < entries; ++i)
			{
				assertEqual(lastNameVec[i], std::string(overLimitSize, 'l'));
				assertEqual(firstNameVec[i], std::string(limitSize, 'f'));
				assertEqual(addressVec[i], "Address"s);
				assertEqual(ageVec[i], 42);
			}
		}
		catch (DataException& ce)
		{
			std::cout << ce.displayText() << std::endl;
			failmsg(__func__);
		}
		i += 2;
	}
#else
	std::cout << "SQL Server extensions not enabled.";
#endif // POCO_DATA_ODBC_HAVE_SQL_SERVER_EXT && POCO_DATA_SQL_SERVER_BIG_STRINGS
}


void ODBCSQLServerTest::testBigBatch()
{
	const std::string query("INSERT INTO Person VALUES('L', 'N', 'A', %d);");
	std::string bigQuery;
	// TODO: see what exactly the limits are here
	int rows = 316, cnt = 0;
	for (int i = 0; i < rows; ++i)
	{
		bigQuery += Poco::format(query, i);
	}

	for (int i = 0; i < 8;)
	{
		recreatePersonBigStringTable();
		session().setFeature("autoBind", bindValue(i));
		session().setFeature("autoExtract", bindValue(i + 1));

		try
		{
			session() << bigQuery, now;
		}
		catch (DataException& ce)
		{
			std::cout << ce.displayText() << std::endl;
			failmsg(__func__);
		}

		try
		{
			session() << "SELECT COUNT(*) FROM Person", into(cnt), now;
			assertEqual(rows, cnt);
		}
		catch (DataException& ce)
		{
			std::cout << ce.displayText() << std::endl;
			failmsg(__func__);
		}

		i += 2;
	}
}


void ODBCSQLServerTest::testNull()
{
	// test for NOT NULL violation exception
	for (int i = 0; i < 8;)
	{
		recreateNullsTable("NOT NULL");
		session().setFeature("autoBind", bindValue(i));
		session().setFeature("autoExtract", bindValue(i+1));
		executor().notNulls({"23000"});
		i += 2;
	}

	// test for null insertion
	for (int i = 0; i < 8;)
	{
		recreateNullsTable();
		session().setFeature("autoBind", bindValue(i));
		session().setFeature("autoExtract", bindValue(i+1));
		executor().nulls();
		i += 2;
	}
}


void ODBCSQLServerTest::testNullBulk()
{
try
{
	if (_pSession == nullptr) fail ("Test not available.");

	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);

	recreatePersonBLOBTable();
	_pExecutor->nullBulk("CONVERT(VARBINARY(30),?)");

}
catch(Poco::Exception& ex)
{
	std::cout << ex.displayText() << std::endl;
}
}

void ODBCSQLServerTest::testUUIDsBulk()
{
	try
	{
		if (_pSession == nullptr) fail("Test not available.");

		_pSession->setFeature("autoBind", true);
		_pSession->setFeature("autoExtract", true);

		recreateUUIDsTable();
		int rows = 1000;
		std::vector<Poco::UUID> uuids(rows);
		for (auto& uuid: uuids)
		{
			uuid = Poco::UUIDGenerator::defaultGenerator().createRandom();
		}

		*_pSession << "INSERT INTO Strings VALUES (?)"s, use(uuids, bulk), Poco::Data::Keywords::now;
	}
	catch (Poco::Exception& ex)
	{
		std::cout << ex.displayText() << std::endl;
	}
}


void ODBCSQLServerTest::testUUIDToBinaryColumn()
{
	if (_pSession == nullptr) fail ("Test not available.");

	session().setFeature("autoBind", true);
	session().setFeature("autoExtract", true);
	recreatePersonBLOBTable();

	// the server converts the GUID as CAST does
	const Poco::UUID uuid("00112233-4455-6677-8899-aabbccddeeff");
	session() << "INSERT INTO Person (Image) VALUES (?)", bind(uuid), now;
	int count = 0;
	session() << "SELECT COUNT(*) FROM Person WHERE Image = CAST(CAST('" << uuid.toString()
		<< "' AS UNIQUEIDENTIFIER) AS VARBINARY(16))", into(count), now;
	assertEqual (1, count);
}


void ODBCSQLServerTest::testUUIDOutputParameter()
{
	if (_pSession == nullptr) fail ("Test not available.");

	session().setFeature("autoBind", true);
	session().setFeature("autoExtract", true);
	dropObject("PROCEDURE", "storedProcedure");
	session() << "CREATE PROCEDURE storedProcedure(@outParam UNIQUEIDENTIFIER OUTPUT) AS "
		"BEGIN "
		" SET @outParam = '00112233-4455-6677-8899-aabbccddeeff'; "
		"END;"
		, now;
	Poco::UUID uuid;
	session() << "{call storedProcedure(?)}", out(uuid), now;
	dropObject("PROCEDURE", "storedProcedure");
	assertEqual ("00112233-4455-6677-8899-aabbccddeeff", uuid.toString());
}


void ODBCSQLServerTest::testBulk()
{
	if (_pSession == nullptr) fail ("Test not available.");

	_pSession->setFeature("autoBind", true);
	_pSession->setFeature("autoExtract", true);

	recreateMiscTable();
	_pExecutor->doBulkWithBool<std::vector<int>,
		std::vector<std::string>,
		std::vector<CLOB>,
		std::vector<double>,
		std::vector<DateTime>,
		std::vector<bool>>(100, "CONVERT(VARBINARY(30),?)");

	recreateMiscTable();
	_pExecutor->doBulkWithBool<std::deque<int>,
		std::deque<std::string>,
		std::deque<CLOB>,
		std::deque<double>,
		std::deque<DateTime>,
		std::deque<bool>>(100, "CONVERT(VARBINARY(30),?)");

	recreateMiscTable();
	_pExecutor->doBulkWithBool<std::list<int>,
		std::list<std::string>,
		std::list<CLOB>,
		std::list<double>,
		std::list<DateTime>,
		std::list<bool>>(100, "CONVERT(VARBINARY(30),?)");
}


void ODBCSQLServerTest::testStoredProcedure()
{
	try
	{
		for (int k = 0; k < 8;)
		{
			session().setFeature("autoBind", bindValue(k));
			session().setFeature("autoExtract", bindValue(k + 1));

			dropObject("PROCEDURE", "storedProcedure");

			session() << "CREATE PROCEDURE storedProcedure(@outParam int OUTPUT) AS "
				"BEGIN "
				" SET @outParam = -1; "
				"END;"
			, now;

			int i = 0;
			session() << "{call storedProcedure(?)}", out(i), now;
			assertTrue (-1 == i);

			dropObject("PROCEDURE", "storedProcedure");
			session() << "CREATE PROCEDURE storedProcedure(@inParam int, @outParam int OUTPUT) AS "
				"BEGIN "
				" SET @outParam = @inParam*@inParam; "
				"END;"
			, now;

			i = 2;
			int j = 0;
			session() << "{call storedProcedure(?, ?)}", in(i), out(j), now;
			assertTrue (4 == j);

			dropObject("PROCEDURE", "storedProcedure");
			session() << "CREATE PROCEDURE storedProcedure(@ioParam int OUTPUT) AS "
				"BEGIN "
				" SET @ioParam = @ioParam*@ioParam; "
				"END;"
			, now;

			i = 2;
			session() << "{call storedProcedure(?)}", io(i), now;
			assertTrue (4 == i);
			dropObject("PROCEDURE", "storedProcedure");

			session() << "CREATE PROCEDURE storedProcedure(@ioParam DATETIME OUTPUT) AS "
				"BEGIN "
				" SET @ioParam = @ioParam + 1; "
				"END;" , now;

			DateTime dt(1965, 6, 18, 5, 35, 1);
			session() << "{call storedProcedure(?)}", io(dt), now;
			assertTrue (19 == dt.day());
			dropObject("PROCEDURE", "storedProcedure");

			session().setFeature("autoBind", true);
			session() << "CREATE PROCEDURE storedProcedure(@inParam VARCHAR(MAX), @outParam VARCHAR(MAX) OUTPUT) AS "
				"BEGIN "
				" SET @outParam = @inParam; "
				"END;"
				, now;

			std::string inParam = "123";
			std::string outParam(4, 0);
			session() << "{call storedProcedure(?, ?)}", in(inParam), out(outParam), now;
			assertTrue(outParam == inParam);

			k += 2;
		}
		dropObject("PROCEDURE", "storedProcedure");
	}
	catch (ConnectionException& ce) { std::cout << ce.toString() << std::endl; fail("testStoredProcedure()"); }
	catch (StatementException& se) { std::cout << se.toString() << std::endl; fail("testStoredProcedure()"); }
}


void ODBCSQLServerTest::testCursorStoredProcedure()
{
	try
	{
		for (int k = 0; k < 8;)
		{
			session().setFeature("autoBind", bindValue(k));
			session().setFeature("autoExtract", bindValue(k+1));

			recreatePersonTable();
			using Person = Tuple<std::string, std::string, std::string, int>;
			std::vector<Person> people;
			people.push_back(Person("Simpson", "Homer", "Springfield", 42));
			people.push_back(Person("Simpson", "Bart", "Springfield", 12));
			people.push_back(Person("Simpson", "Lisa", "Springfield", 10));
			session() << "INSERT INTO Person VALUES (?, ?, ?, ?)", use(people), now;

			dropObject("PROCEDURE", "storedCursorProcedure");
			session() << "CREATE PROCEDURE storedCursorProcedure(@ageLimit int) AS "
				"BEGIN "
				" SELECT * "
				" FROM Person "
				" WHERE Age < @ageLimit "
				" ORDER BY Age DESC; "
				"END;"
			, now;

			people.clear();
			int age = 13;

			session() << "{call storedCursorProcedure(?)}", in(age), into(people), now;

			assertTrue (2 == people.size());
			assertTrue (Person("Simpson", "Bart", "Springfield", 12) == people[0]);
			assertTrue (Person("Simpson", "Lisa", "Springfield", 10) == people[1]);

			Statement stmt = ((session() << "{call storedCursorProcedure(?)}", in(age), now));
			RecordSet rs(stmt);
			assertTrue (rs["LastName"] == "Simpson");
			assertTrue (rs["FirstName"] == "Bart");
			assertTrue (rs["Address"] == "Springfield");
			assertTrue (rs["Age"] == 12);

			dropObject("PROCEDURE", "storedCursorProcedure");

			// procedure that suppresses row counts and recordsets
			session() << "CREATE PROCEDURE storedCursorProcedure(@outStr varchar(64) OUTPUT) AS "
				"BEGIN "
				" SET NOCOUNT ON;"
				" DECLARE @PersonTable TABLE (LastName VARCHAR(30), FirstName VARCHAR(30), Address VARCHAR(30), Age INTEGER); "
				" INSERT INTO @PersonTable SELECT * FROM Person; "
				" UPDATE Person SET FirstName = 'Dart' WHERE FirstName = 'Bart';"
				" SELECT @outStr = FirstName FROM Person WHERE Age = 12;"
				" RETURN -1;"
				"END;"
				, now;

			std::string outStr(64, 0);
			int ret = 0;
			session() << "{? = call storedCursorProcedure(?)}", out(ret), out(outStr), now;
			assertTrue(ret == -1);
			assertTrue(outStr == "Dart");

			dropObject("PROCEDURE", "storedCursorProcedure");

			// procedure that suppresses row counts and recordsets
			session() << "CREATE PROCEDURE storedCursorProcedure(@name varchar(30)) AS "
				"BEGIN "
				" SET NOCOUNT ON;"
				" DECLARE @count int; "
				" SELECT @count = count(*) FROM Person WHERE FirstName = @name;"
				" RETURN @count;"
				"END;"
				, now;

			std::string name = "Dart";
			ret = 0;
			session() << "{? = call storedCursorProcedure(?)}", out(ret), in(name), now;
			assertTrue(ret == 1);

			dropObject("TABLE", "Person");

			k += 2;
		}
		dropObject("PROCEDURE", "storedCursorProcedure");
	}
	catch (ConnectionException& ce) { std::cout << ce.toString() << std::endl; fail("testCursorStoredProcedure()"); }
	catch (StatementException& se) { std::cout << se.toString() << std::endl; fail("testCursorStoredProcedure()"); }
}


void ODBCSQLServerTest::testStringOutputParameters()
{
	// A string output parameter gets a buffer with room for the value and its
	// terminator, also for an empty output string when the driver reports no
	// size for the parameter, as for VARCHAR(MAX). The value is copied back with
	// the length the driver returns, also if it contains a NUL character, a
	// value that does not fit is reported, and io() sends the value it is given.
	session().setFeature("autoBind", true);
	session().setFeature("autoExtract", true);

	// maxFieldSize and the procedure are restored on every exit
	struct Restore
	{
		ODBCSQLServerTest& test;
		const Poco::Any maxFieldSize;
		~Restore()
		{
			try
			{
				test.session().setProperty("maxFieldSize", maxFieldSize);
				test.dropObject("PROCEDURE", "storedProcedure");
			}
			catch (...)
			{
			}
		}
	} restore{*this, session().getProperty("maxFieldSize")};
	session().setProperty("maxFieldSize", Poco::Any(static_cast<std::size_t>(1024)));

	dropObject("PROCEDURE", "storedProcedure");
	session() << "CREATE PROCEDURE storedProcedure(@outParam VARCHAR(MAX) OUTPUT) AS "
		"BEGIN "
		" SET @outParam = 'abc'; "
		"END;"
		, now;
	std::string outParam;
	session() << "{call storedProcedure(?)}", out(outParam), now;
	assertEqual ("abc", outParam);
	dropObject("PROCEDURE", "storedProcedure");

	// a value as long as the declared size keeps its last character
	session() << "CREATE PROCEDURE storedProcedure(@outParam VARCHAR(8) OUTPUT) AS "
		"BEGIN "
		" SET @outParam = '12345678'; "
		"END;"
		, now;
	outParam.clear();
	session() << "{call storedProcedure(?)}", out(outParam), now;
	assertEqual ("12345678", outParam);
	dropObject("PROCEDURE", "storedProcedure");

	// a NUL character does not end the value
	session() << "CREATE PROCEDURE storedProcedure(@outParam VARCHAR(8) OUTPUT) AS "
		"BEGIN "
		" SET @outParam = 'ab' + CHAR(0) + 'cd'; "
		"END;"
		, now;
	outParam.clear();
	session() << "{call storedProcedure(?)}", out(outParam), now;
	assertEqual (std::string("ab\0cd", 5), outParam);
	dropObject("PROCEDURE", "storedProcedure");

	// NULL comes back as an empty string
	session() << "CREATE PROCEDURE storedProcedure(@outParam VARCHAR(8) OUTPUT) AS "
		"BEGIN "
		" SET @outParam = NULL; "
		"END;"
		, now;
	outParam = "stale";
	session() << "{call storedProcedure(?)}", out(outParam), now;
	assertTrue (outParam.empty());
	dropObject("PROCEDURE", "storedProcedure");

	session() << "CREATE PROCEDURE storedProcedure(@ioParam VARCHAR(32) OUTPUT) AS "
		"BEGIN "
		" SET @ioParam = @ioParam + 'x'; "
		"END;"
		, now;
	std::string ioParam = "abc";
	session() << "{call storedProcedure(?)}", io(ioParam), now;
	assertEqual ("abcx", ioParam);
	dropObject("PROCEDURE", "storedProcedure");

	// a value longer than the buffer is reported, not returned shortened;
	// an output string sized in advance holds it
	session() << "CREATE PROCEDURE storedProcedure(@outParam VARCHAR(MAX) OUTPUT) AS "
		"BEGIN "
		" SET @outParam = REPLICATE('x', 2000); "
		"END;"
		, now;
	outParam.clear();
	try
	{
		session() << "{call storedProcedure(?)}", out(outParam), now;
		fail ("truncated output parameter value returned");
	}
	catch (Poco::Data::LengthExceededException&)
	{
		// the part that fits into the buffer of the empty output string
		assertTrue (outParam.size() < 2000);
		assertEqual (std::string(outParam.size(), 'x'), outParam);
	}
	outParam.assign(2000, ' ');
	session() << "{call storedProcedure(?)}", out(outParam), now;
	assertEqual (std::string(2000, 'x'), outParam);
	dropObject("PROCEDURE", "storedProcedure");

	// UTF-16 strings are copied back, for out() and for io()
	session() << "CREATE PROCEDURE storedProcedure(@outParam NVARCHAR(MAX) OUTPUT) AS "
		"BEGIN "
		" SET @outParam = N'abc'; "
		"END;"
		, now;
	Poco::UTF16String utf16Param;
	session() << "{call storedProcedure(?)}", out(utf16Param), now;
	std::string text;
	Poco::UnicodeConverter::convert(utf16Param, text);
	assertEqual ("abc", text);
	dropObject("PROCEDURE", "storedProcedure");

	session() << "CREATE PROCEDURE storedProcedure(@ioParam NVARCHAR(10) OUTPUT) AS "
		"BEGIN "
		" SET @ioParam = @ioParam + N'x'; "
		"END;"
		, now;
	Poco::UnicodeConverter::convert(std::string("abcdefghi"), utf16Param);
	session() << "{call storedProcedure(?)}", io(utf16Param), now;
	Poco::UnicodeConverter::convert(utf16Param, text);
	assertEqual ("abcdefghix", text);
}


void ODBCSQLServerTest::testStoredProcedureAny()
{
	try
	{
		for (int k = 0; k < 8;)
		{
			session().setFeature("autoBind", bindValue(k));
			session().setFeature("autoExtract", bindValue(k+1));

			Any i = 2;
			Any j = 0;

			dropObject("PROCEDURE", "storedProcedure");
			session() << "CREATE PROCEDURE storedProcedure(@inParam int, @outParam int OUTPUT) AS "
				"BEGIN "
				"SET @outParam = @inParam*@inParam; "
				"END;"
			, now;

			session() << "{call storedProcedure(?, ?)}", in(i), out(j), now;
			assertTrue (4 == AnyCast<int>(j));

			dropObject("PROCEDURE", "storedProcedure");
			session() << "CREATE PROCEDURE storedProcedure(@ioParam int OUTPUT) AS "
				"BEGIN "
				"SET @ioParam = @ioParam*@ioParam; "
				"END;"
			, now;

			i = 2;
			session() << "{call storedProcedure(?)}", io(i), now;
			assertTrue (4 == AnyCast<int>(i));
			dropObject("PROCEDURE", "storedProcedure");

			k += 2;
		}
		dropObject("PROCEDURE", "storedProcedure");
	}
	catch (ConnectionException& ce) { std::cout << ce.toString() << std::endl; fail("testStoredProcedureAny()"); }
	catch (StatementException& se) { std::cout << se.toString() << std::endl; fail("testStoredProcedureAny()"); }
}


void ODBCSQLServerTest::testStoredProcedureDynamicVar()
{
	try
	{
		for (int k = 0; k < 8;)
		{
			session().setFeature("autoBind", bindValue(k));

			Var i = 2;
			Var j = 0;

			dropObject("PROCEDURE", "storedProcedure");
			session() << "CREATE PROCEDURE storedProcedure(@inParam int, @outParam int OUTPUT) AS "
				"BEGIN "
				"SET @outParam = @inParam*@inParam; "
				"END;"
			, now;

			session() << "{call storedProcedure(?, ?)}", in(i), out(j), now;
			assertTrue (4 == j);

			dropObject("PROCEDURE", "storedProcedure");
			session() << "CREATE PROCEDURE storedProcedure(@ioParam int OUTPUT) AS "
				"BEGIN "
				"SET @ioParam = @ioParam*@ioParam; "
				"END;"
			, now;

			i = 2;
			session() << "{call storedProcedure(?)}", io(i), now;
			assertTrue (4 == i);

			k += 2;
		}
		dropObject("PROCEDURE", "storedProcedure");
	}
	catch (ConnectionException& ce) { std::cout << ce.toString() << std::endl; fail("testStoredProcedureDynamicVar()"); }
	catch (StatementException& se) { std::cout << se.toString() << std::endl; fail("testStoredProcedureDynamicVar()"); }
}


void ODBCSQLServerTest::testStoredProcedureReturn()
{
	try
	{
		for (int k = 0; k < 8;)
		{
			session().setFeature("autoBind", bindValue(k));
			session().setFeature("autoExtract", bindValue(k+1));

			dropObject("PROCEDURE", "storedProcedureReturn");
			session() << "CREATE PROCEDURE storedProcedureReturn AS "
				"BEGIN "
				"DECLARE @retVal int;"
				"SET @retVal = -1;"
				"RETURN @retVal;"
				"END;"
			, now;

			int i = 0;
			session() << "{? = call storedProcedureReturn}", out(i), now;
			assertTrue (-1 == i);

			dropObject("PROCEDURE", "storedProcedureReturn");
			session() << "CREATE PROCEDURE storedProcedureReturn(@inParam int) AS "
				"BEGIN "
				"RETURN @inParam*@inParam;"
				"END;"
			, now;

			i = 2;
			int result = 0;
			session() << "{? = call storedProcedureReturn(?)}", out(result), in(i), now;
			assertTrue (4 == result);

			dropObject("PROCEDURE", "storedProcedureReturn");
			session() << "CREATE PROCEDURE storedProcedureReturn(@inParam int, @outParam int OUTPUT) AS "
				"BEGIN "
				"SET @outParam = @inParam*@inParam;"
				"RETURN @outParam;"
				"END"
			, now;

			i = 2;
			int j = 0;
			result = 0;
			session() << "{? = call storedProcedureReturn(?, ?)}", out(result), in(i), out(j), now;
			assertTrue (4 == j);
			assertTrue (j == result);

			dropObject("PROCEDURE", "storedProcedureReturn");
			session() << "CREATE PROCEDURE storedProcedureReturn(@param1 int OUTPUT,@param2 int OUTPUT) AS "
				"BEGIN "
				"DECLARE @temp int; "
				"SET @temp = @param1;"
				"SET @param1 = @param2;"
				"SET @param2 = @temp;"
				"RETURN @param1 + @param2; "
				"END"
			, now;

			i = 1;
			j = 2;
			result = 0;
			session() << "{? = call storedProcedureReturn(?, ?)}", out(result), io(i), io(j), now;
			assertTrue (1 == j);
			assertTrue (2 == i);
			assertTrue (3 == result);

			Tuple<int, int> params(1, 2);
			assertTrue (1 == params.get<0>());
			assertTrue (2 == params.get<1>());
			result = 0;
			session() << "{? = call storedProcedureReturn(?, ?)}", out(result), io(params), now;
			assertTrue (1 == params.get<1>());
			assertTrue (2 == params.get<0>());
			assertTrue (3 == result);

			k += 2;
		}
		dropObject("PROCEDURE", "storedProcedureReturn");
	}
	catch (ConnectionException& ce) { std::cout << ce.toString() << std::endl; fail("testStoredProcedureReturn()"); }
	catch (StatementException& se) { std::cout << se.toString() << std::endl; fail("testStoredProcedureReturn()"); }
}


void ODBCSQLServerTest::testStoredFunction()
{
	try
	{
		for (int k = 0; k < 8;)
		{
			session().setFeature("autoBind", bindValue(k));
			session().setFeature("autoExtract", bindValue(k + 1));

			dropObject("FUNCTION", "storedFunction");
			session() << "CREATE FUNCTION storedFunction() "
				" RETURNS int AS "
				"BEGIN "
				" DECLARE @retVal int;"
				" SET @retVal = -1;"
				" RETURN @retVal;"
				"END;"
				, now;

			int i = 0;
			session() << "{? = call dbo.storedFunction}", out(i), now;
			assertTrue(-1 == i);

			dropObject("FUNCTION", "storedFunction");
			session() << "CREATE FUNCTION storedFunction(@inParam int) "
				"RETURNS int AS "
				"BEGIN "
				"  RETURN @inParam*@inParam;"
				"END;"
				, now;

			i = 2;
			int result = 0;
			session() << "{? = call dbo.storedFunction(?)}", out(result), in(i), now;
			assertTrue(4 == result);
			result = 0;
			session() << "SELECT dbo.storedFunction(?)", into(result), in(i), now;
			assertTrue(4 == result);

			k += 2;
		}
		dropObject("FUNCTION", "storedFunction");
	}
	catch (ConnectionException& ce) { std::cout << ce.toString() << std::endl; fail("testStoredFunction()"); }
	catch (StatementException& se) { std::cout << se.toString() << std::endl; fail("testStoredFunction()"); }
}


void ODBCSQLServerTest::testSQLServerTime()
{
	Poco::Data::Time t;
	dropObject("TABLE", "TimeTestTable");
	session() << "CREATE TABLE TimeTestTable (t time)", now;
	session() << "INSERT INTO TimeTestTable (t) VALUES ('12:34:56')", now;
	session() << "SELECT t FROM TimeTestTable", into(t), now;
	std::ostringstream os;
	os << t.hour() << ':' << t.minute() << ':' << t.second();
	assertEqual(os.str(), "12:34:56"s);
}


void ODBCSQLServerTest::dropObject(const std::string& type, const std::string& name)
{
	try
	{
		session() << format("DROP %s %s", type, name), now;
	}
	catch (StatementException& ex)
	{
		const StatementDiagnostics::FieldVec& flds = ex.diagnostics().fields();
		for (const auto& field: flds)
		{
			if (3701 == field._nativeError) // (does not exist)
				return;
		}

		throw;
	}
}


void ODBCSQLServerTest::recreateNullableTable()
{
	dropObject("TABLE", "NullableTest");
	try { *_pSession << "CREATE TABLE NullableTest (EmptyString VARCHAR(30) NULL, EmptyInteger INTEGER NULL, EmptyFloat FLOAT NULL, EmptyDateTime DATETIME NULL, EmptyDate DATE NULL)", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreatePersonTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreatePersonTable()"); }
}


void ODBCSQLServerTest::recreateNullableStringTable()
{
	dropObject("TABLE", "NullableStringTest");
	try { *_pSession << "CREATE TABLE NullableStringTest (Id INTEGER, Address VARCHAR(30), Age INTEGER)", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; failmsg ("recreateNullableStringTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; failmsg ("recreateNullableStringTable()"); }
}


void ODBCSQLServerTest::recreatePersonTable()
{
	dropObject("TABLE", "Person");
	try { session() << "CREATE TABLE Person (LastName VARCHAR(30), FirstName VARCHAR(30), Address VARCHAR(30), Age INTEGER)", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreatePersonTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreatePersonTable()"); }
}


void ODBCSQLServerTest::recreatePersonBLOBTable()
{
	dropObject("TABLE", "Person");
	try { session() << "CREATE TABLE Person (LastName VARCHAR(30), FirstName VARCHAR(30), Address VARCHAR(30), Image VARBINARY(MAX))", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreatePersonBLOBTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreatePersonBLOBTable()"); }
}


void ODBCSQLServerTest::recreatePersonBigStringTable()
{
	dropObject("TABLE", "Person");
	try { session() << "CREATE TABLE Person (LastName VARCHAR(MAX), FirstName VARCHAR(8000), Address VARCHAR(30), Age INTEGER)", now; }
	catch (ConnectionException& ce) { std::cout << ce.toString() << std::endl; fail("recreatePersonBLOBTable()"); }
	catch (StatementException& se) { std::cout << se.toString() << std::endl; fail("recreatePersonBLOBTable()"); }
}


void ODBCSQLServerTest::recreatePersonDateTimeTable()
{
	dropObject("TABLE", "Person");
	try { session() << "CREATE TABLE Person (LastName VARCHAR(30), FirstName VARCHAR(30), Address VARCHAR(30), Born DATETIME)", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreatePersonDateTimeTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreatePersonDateTimeTable()"); }
}


void ODBCSQLServerTest::recreateIntsTable()
{
	dropObject("TABLE", "Strings");
	try { session() << "CREATE TABLE Strings (str INTEGER)", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateIntsTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateIntsTable()"); }
}


void ODBCSQLServerTest::recreateStringsTable()
{
	dropObject("TABLE", "Strings");
	try { session() << "CREATE TABLE Strings (str VARCHAR(30))", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateStringsTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateStringsTable()"); }
}


void ODBCSQLServerTest::recreateFloatsTable()
{
	dropObject("TABLE", "Strings");
	try { session() << "CREATE TABLE Strings (str FLOAT)", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateFloatsTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateFloatsTable()"); }
}


void ODBCSQLServerTest::recreateUUIDsTable()
{
	dropObject("TABLE", "Strings");
	try { session() << "CREATE TABLE Strings (str UNIQUEIDENTIFIER)", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateUUIDsTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateUUIDsTable()"); }
}


void ODBCSQLServerTest::recreateTuplesTable()
{
	dropObject("TABLE", "Tuples");
	try { session() << "CREATE TABLE Tuples "
		"(int0 INTEGER, int1 INTEGER, int2 INTEGER, int3 INTEGER, int4 INTEGER, int5 INTEGER, int6 INTEGER, "
		"int7 INTEGER, int8 INTEGER, int9 INTEGER, int10 INTEGER, int11 INTEGER, int12 INTEGER, int13 INTEGER,"
		"int14 INTEGER, int15 INTEGER, int16 INTEGER, int17 INTEGER, int18 INTEGER, int19 INTEGER)", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateTuplesTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateTuplesTable()"); }
}


void ODBCSQLServerTest::recreateVectorTable()
{
	dropObject("TABLE", "Vector");
	try { session() << "CREATE TABLE Vector (i0 INTEGER)", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateVectorTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateVectorTable()"); }
}


void ODBCSQLServerTest::recreateVectorsTable()
{
	dropObject("TABLE", "Vectors");
	try { session() << "CREATE TABLE Vectors (int0 INTEGER, flt0 FLOAT, str0 VARCHAR(30))", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateVectorsTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateVectorsTable()"); }
}


void ODBCSQLServerTest::recreateAnysTable()
{
	dropObject("TABLE", "Anys");
	try { session() << "CREATE TABLE Anys (int0 INTEGER, flt0 FLOAT, str0 VARCHAR(30))", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateAnysTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateAnysTable()"); }
}


void ODBCSQLServerTest::recreateNullsTable(const std::string& notNull)
{
	dropObject("TABLE", "NullTest");
	try { session() << format("CREATE TABLE NullTest (i INTEGER %s, r FLOAT %s, v VARCHAR(30) %s)",
		notNull,
		notNull,
		notNull), now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateNullsTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateNullsTable()"); }
}

void ODBCSQLServerTest::recreateBoolTable()
{
	dropObject("TABLE", "BoolTest");
	try { session() << "CREATE TABLE BoolTest (b BIT)", now; }
	catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateBoolTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateBoolTable()"); }
}


void ODBCSQLServerTest::recreateMiscTable()
{
	dropObject("TABLE", "MiscTest");
	try
	{
		session() << "CREATE TABLE MiscTest "
			"(First VARCHAR(30),"
			"Second VARBINARY(30),"
			"Third INTEGER,"
			"Fourth FLOAT,"
			"Fifth DATETIME,"
			"Sixth BIT)", now;
	} catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateMiscTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateMiscTable()"); }
}


void ODBCSQLServerTest::recreateLogTable()
{
	dropObject("TABLE", "T_POCO_LOG");
	dropObject("TABLE", "T_POCO_LOG_ARCHIVE");

	try
	{
		std::string sql = "CREATE TABLE %s "
			"(Source VARCHAR(256),"
			"Name VARCHAR(256),"
			"ProcessId INTEGER,"
			"Thread VARCHAR(256), "
			"ThreadId INTEGER,"
			"Priority INTEGER,"
			"Text VARCHAR(1024),"
			"DateTime DATETIME)";

		session() << sql, "T_POCO_LOG", now;
		session() << sql, "T_POCO_LOG_ARCHIVE", now;

	} catch(ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail ("recreateLogTable()"); }
	catch(StatementException& se){ std::cout << se.toString() << std::endl; fail ("recreateLogTable()"); }
}


void ODBCSQLServerTest::recreateUnicodeTable()
{
#if defined (POCO_ODBC_UNICODE)
	dropObject("TABLE", "UnicodeTable");
	try { session() << "CREATE TABLE UnicodeTable (str NVARCHAR(30))", now; }
	catch (ConnectionException& ce){ std::cout << ce.toString() << std::endl; fail("recreateUnicodeTable()"); }
	catch (StatementException& se){ std::cout << se.toString() << std::endl; fail("recreateUnicodeTable()"); }
#endif
}


void ODBCSQLServerTest::recreateEncodingTables()
{
#if defined (POCO_ODBC_UNICODE)
	dropObject("TABLE", "Latin1Table");
	try { session() << "CREATE TABLE Latin1Table (str NVARCHAR(30))", now; }
	catch (ConnectionException& ce) { std::cout << ce.toString() << std::endl; fail("recreateEncodingTables()"); }
	catch (StatementException& se) { std::cout << se.toString() << std::endl; fail("recreateEncodingTables()"); }
#endif
}


void ODBCSQLServerTest::testBoundUTF16StringBulk()
{
	session().setFeature("autoBind", true);
	session().setFeature("autoExtract", true);
	dropObject("TABLE", "BoundUTF16StringBulk");
	session() << "CREATE TABLE BoundUTF16StringBulk (Id INTEGER, Text NVARCHAR(10))", now;
	// a short value, NULL, and a value as long as the column
	const std::vector<std::string> texts = {"abcdef", "", "ghijklmnop"};
	for (std::size_t i = 0; i < texts.size(); ++i)
	{
		int id = static_cast<int>(i);
		if (texts[i].empty())
		{
			session() << "INSERT INTO BoundUTF16StringBulk VALUES (?, NULL)", use(id), now;
			continue;
		}
		Poco::UTF16String text;
		Poco::UnicodeConverter::convert(texts[i], text);
		session() << "INSERT INTO BoundUTF16StringBulk VALUES (?, ?)", use(id), use(text), now;
	}

	// The length indicator counts bytes, and a bulk row holds the whole column
	// plus the terminator: every value comes back unchanged and in its own row,
	// NULL as an empty string, both in a one-row and in a three-row batch.
	Poco::UTF16String stale;
	Poco::UnicodeConverter::convert(std::string("stale"), stale);
	for (Poco::UInt32 rows: {static_cast<Poco::UInt32>(1), static_cast<Poco::UInt32>(3)})
	{
		std::vector<Poco::UTF16String> output(rows, stale);
		session() << Poco::format("SELECT TOP %u Text FROM BoundUTF16StringBulk ORDER BY Id", rows), into(output, bulk(rows)), now;
		for (Poco::UInt32 row = 0; row < rows; ++row)
		{
			std::string text;
			Poco::UnicodeConverter::convert(output[row], text);
			assertTrue(text == texts[row]);
		}
	}
	dropObject("TABLE", "BoundUTF16StringBulk");
}


void ODBCSQLServerTest::testBulkStringLengths()
{
	// Every row of a bulk bound string is passed with its length: the driver
	// does not look for a terminator, which a value that fills its row does not
	// have, and a NUL character does not end a value. The size of an NVARCHAR(n)
	// parameter counts characters: UTF-16 values of n characters are accepted,
	// and the rows are n characters apart, also for an odd n.
	session().setFeature("autoBind", true);
	session().setFeature("autoExtract", true);
	dropObject("TABLE", "BulkStringLengths");
	session() << "CREATE TABLE BulkStringLengths (Id INTEGER, Txt VARCHAR(10), Even NVARCHAR(10), Odd NVARCHAR(5))", now;

	std::vector<std::string> txt = {std::string("ab\0cd", 5), "efghijklmn", "o"};
	const std::vector<std::string> even = {"abcdefghij", "klmno", "pqrstuvwxy"};
	const std::vector<std::string> odd = {"abcde", "fg", "hijkl"};
	std::vector<int> ids;
	std::vector<Poco::UTF16String> evenIn;
	std::vector<Poco::UTF16String> oddIn;
	for (std::size_t i = 0; i < even.size(); ++i)
	{
		ids.push_back(static_cast<int>(i));
		evenIn.push_back(Poco::UnicodeConverter::to<Poco::UTF16String>(even[i]));
		oddIn.push_back(Poco::UnicodeConverter::to<Poco::UTF16String>(odd[i]));
	}
	session() << "INSERT INTO BulkStringLengths VALUES (?, ?, ?, ?)",
		use(ids, bulk), use(txt, bulk), use(evenIn, bulk), use(oddIn, bulk), now;

	std::vector<int> txtLength;
	session() << "SELECT DATALENGTH(Txt) FROM BulkStringLengths ORDER BY Id", into(txtLength), now;
	assertEqual (txt.size(), txtLength.size());
	for (std::size_t i = 0; i < txt.size(); ++i)
		assertEqual (txt[i].size(), txtLength[i]);

	std::vector<Poco::UTF16String> evenOut;
	std::vector<Poco::UTF16String> oddOut;
	session() << "SELECT Even, Odd FROM BulkStringLengths ORDER BY Id", into(evenOut), into(oddOut), now;
	assertEqual (even.size(), evenOut.size());
	assertEqual (odd.size(), oddOut.size());
	for (std::size_t i = 0; i < even.size(); ++i)
	{
		std::string text;
		Poco::UnicodeConverter::convert(evenOut[i], text);
		assertEqual (even[i], text);
		Poco::UnicodeConverter::convert(oddOut[i], text);
		assertEqual (odd[i], text);
	}
	dropObject("TABLE", "BulkStringLengths");
}


CppUnit::Test* ODBCSQLServerTest::suite()
{
	if ((_pSession = init(_driver, _dsn, _uid, _pwd, _connectString, _db)) != nullptr)
	{
		std::cout << "*** Connected to [" << _driver << "] test database." << std::endl;
		std::string enc = "Latin1";
		if ((_pEncSession = init(_driver, _dsn, _uid, _pwd, _connectString, _db, enc)) != nullptr)
			std::cout << "*** Connected to [" << _driver << "] test database, encoding: [" << enc << "]." << std::endl;
		// ...

		_pExecutor = new SQLExecutor(_driver + " SQL Executor", _pSession.get(), _pEncSession.get());

		CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ODBCSQLServerTest");

		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBareboneODBC);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testConnection);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSession);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSessionPool);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testZeroRows);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSimpleAccess);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testComplexType);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSimpleAccessVector);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testComplexTypeVector);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSharedPtrComplexTypeVector);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testAutoPtrComplexTypeVector);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testInsertVector);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testInsertEmptyVector);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSimpleAccessList);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testComplexTypeList);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testInsertList);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testInsertEmptyList);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSimpleAccessDeque);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testComplexTypeDeque);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testInsertDeque);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testInsertEmptyDeque);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testAffectedRows);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testInsertSingleBulk);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testInsertSingleBulkVec);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testLimit);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testLimitOnce);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testLimitPrepare);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testLimitZero);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testPrepare);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBulk);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testNullBulk);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testUUIDsBulk);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testUUIDsBulkToText);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBulkPerformance);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSetSimple);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSetComplex);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSetComplexUnique);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testMultiSetSimple);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testMultiSetComplex);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testMapComplex);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testMapComplexUnique);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testMultiMapComplex);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSelectIntoSingle);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSelectIntoSingleStep);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSelectIntoSingleFail);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testLowerLimitOk);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testLowerLimitFail);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testCombinedLimits);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testCombinedIllegalLimits);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testRange);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testIllegalRange);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSingleSelect);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testEmptyDB);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBLOB);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBigString);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBigStringVector);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBigBatch);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBLOBContainer);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBLOBStmt);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBoundUTF16StringBulk);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBulkRowsetBackstop);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testCompileAgain);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testExecuteDirectBulkExtraction);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBulkBindingBackstops);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testParameterArraySize);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBulkFullWidthStrings);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBulkStringLengths);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testManualBLOB);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testManualUUIDLength);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testTranscodedBindingOwnership);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBindingOutlivesStatement);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBoundLongValue);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testBulkLongStrings);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testManualStringChunks);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testRecordSet);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testDateTime);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testFloat);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testDouble);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testUUID);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testUUIDFromText);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testUUIDToText);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testUUIDToBinaryColumn);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testUUIDOutputParameter);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testTuple);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testTupleVector);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testStoredProcedure);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testCursorStoredProcedure);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testStringOutputParameters);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testStoredProcedureAny);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testStoredProcedureDynamicVar);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testStoredProcedureReturn);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testStoredFunction);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testInternalExtraction);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testFilter);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testInternalBulkExtraction);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testInternalStorageType);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testNull);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testRowIterator);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testStdVectorBool);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testAsync);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testAny);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testDynamicAny);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testAnyDateTime);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testAnyUUID);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testAnyBulk);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testAnyBoundType);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testMultipleResults);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSQLChannel);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSQLLogger);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testAutoCommit);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSessionTransactionNoAutoCommit);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testTransaction);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testTransactionIsolation);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSessionTransaction);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testTransactor);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testNullable);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testStdOptional);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testStdTupleWithOptional);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testUnicode);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testEncoding);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testReconnect);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testClosedSession);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testExceptionCopy);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSQLGetInfo);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testNonASCIIText);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testRecordSetBeforeExecute);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testExecuteDirectAfterExecute);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testExecuteDirectAgain);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testExecuteDirectPaused);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testExecuteDirectThenExecute);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testExecuteDirectColumnBinding);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testExecuteDirectRemovedBinding);
		CppUnit_addTest(pSuite, ODBCSQLServerTest, testSQLServerTime);

		return pSuite;
	}

	return nullptr;
}
