//
// ODBCTest.h
//
// Definition of the ODBCTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ODBCTest_INCLUDED
#define ODBCTest_INCLUDED


#include "Poco/Data/ODBC/ODBC.h"
#include "CppUnit/TestCase.h"
#include "Poco/Data/Session.h"
#include "Poco/Data/ODBC/Utility.h"
#include "Poco/SharedPtr.h"
#include "Poco/Exception.h"
#include "Poco/UUID.h"
#include "Poco/UUIDGenerator.h"
#include "SQLExecutor.h"


#define POCO_ODBC_TEST_DATABASE_SERVER "127.0.0.1"


class ODBCTest: public CppUnit::TestCase
{
public:
	using SessionPtr = Poco::SharedPtr<Poco::Data::Session>;
	using ExecPtr = Poco::SharedPtr<SQLExecutor>;

	ODBCTest(const std::string& name,
		SessionPtr pSession,
		ExecPtr    pExecutor,
		std::string& rDSN,
		std::string& rUID,
		std::string& rPwd,
		std::string& rConnectString);

	~ODBCTest() override;

	void setUp() override;
	void tearDown() override;

	virtual void testBareboneODBC() = 0;

	virtual void testConnection();
	virtual void testSession();
	virtual void testSessionPool();
	virtual void testClosedSession();
	virtual void testExceptionCopy();
	virtual void testSQLGetInfo();
	virtual void testNonASCIIText();

	virtual void testZeroRows();
	virtual void testSimpleAccess();
	virtual void testComplexType();
	virtual void testComplexTypeTuple();

	virtual void testSimpleAccessVector();
	virtual void testComplexTypeVector();
	virtual void testSharedPtrComplexTypeVector();
	virtual void testAutoPtrComplexTypeVector();
	virtual void testInsertVector();
	virtual void testInsertEmptyVector();

	virtual void testSimpleAccessList();
	virtual void testComplexTypeList();
	virtual void testInsertList();
	virtual void testInsertEmptyList();

	virtual void testSimpleAccessDeque();
	virtual void testComplexTypeDeque();
	virtual void testInsertDeque();
	virtual void testInsertEmptyDeque();

	virtual void testAffectedRows();

	virtual void testInsertSingleBulk();
	virtual void testInsertSingleBulkVec();

	virtual void testLimit();
	virtual void testLimitOnce();
	virtual void testLimitPrepare();
	virtual void testLimitZero();
	virtual void testPrepare();
	virtual void testNullBulk();
	virtual void testBulk();
	virtual void testBulkPerformance();

	virtual void testSetSimple();
	virtual void testSetComplex();
	virtual void testSetComplexUnique();
	virtual void testMultiSetSimple();
	virtual void testMultiSetComplex();
	virtual void testMapComplex();
	virtual void testMapComplexUnique();
	virtual void testMultiMapComplex();
	virtual void testSelectIntoSingle();
	virtual void testSelectIntoSingleStep();
	virtual void testSelectIntoSingleFail();
	virtual void testLowerLimitOk();
	virtual void testLowerLimitFail();
	virtual void testCombinedLimits();
	virtual void testCombinedIllegalLimits();
	virtual void testRange();
	virtual void testIllegalRange();
	virtual void testSingleSelect();
	virtual void testEmptyDB();
	virtual void testTempTable();

	virtual void testBLOB();
	virtual void testBLOBContainer();
	virtual void testBLOBStmt();
	virtual void testBulkRowsetBackstop();
	virtual void testBulkBindingBackstops();
	virtual void testParameterArraySize();
	virtual void testBulkFullWidthStrings();
	virtual void testManualBLOB();
	virtual void testManualUUIDLength();
	virtual void testTranscodedBindingOwnership();
	virtual void testBindingOutlivesStatement();
	virtual void testBoundLongValue();
	virtual void testBoundFullColumn();
	virtual void testBulkLongStrings();
	virtual void testManualStringChunks();

	virtual void testRecordSet();
	virtual void testRecordSetBeforeExecute();
	virtual void testExecuteDirectAfterExecute();
	virtual void testExecuteDirectAgain();
	virtual void testExecuteDirectPaused();
	virtual void testExecuteDirectThenExecute();
	virtual void testCompileAgain();
	virtual void testExecuteDirectColumnBinding();
	virtual void testExecuteDirectBulkExtraction();
	virtual void testExecuteDirectRemovedBinding();

	virtual void testDateTime();
	virtual void testDate();
	virtual void testTime();

	virtual void testFloat();
	virtual void testDouble();

	virtual void testUUID();
	virtual void testUUIDFromText();
	virtual void testUUIDToText();
	virtual void testUUIDsBulkToText();
	virtual void testUUIDInBinaryColumn();

	virtual void testTuple();
	virtual void testTupleVector();

	virtual void testInternalExtraction();
	virtual void testFilter();
	virtual void testInternalBulkExtraction();
	virtual void testInternalStorageType();

	virtual void testStoredProcedure();
	virtual void testStoredProcedureAny();
	virtual void testStoredProcedureDynamicVar();

	virtual void testStoredFunction();
	virtual void testStoredFunctionAny();
	virtual void testStoredFunctionDynamicAny();

	virtual void testNull();
	virtual void testRowIterator();
	virtual void testStdVectorBool();

	virtual void testAsync();

	virtual void testAny();
	virtual void testDynamicAny();
	virtual void testAnyDateTime();
	virtual void testAnyTime();
	virtual void testAnyUUID();
	virtual void testAnyBulk();
	virtual void testAnyBoundType();

	virtual void testMultipleResults();

	virtual void testSQLChannel();
	virtual void testSQLLogger();

	virtual void testAutoCommit();
	virtual void testTransactionIsolation();
	virtual void testSessionTransaction();
	virtual void testSessionTransactionNoAutoCommit();
	virtual void testTransaction();
	virtual void testTransactor();
	virtual void testNullable();
	virtual void testStdOptional();
	virtual void testStdTupleWithOptional();

	virtual void testUnicode();
	virtual void testEncoding();

	virtual void testReconnect();

protected:
	using Drivers = Poco::Data::ODBC::Utility::DriverMap;

	virtual void dropObject(const std::string& type, const std::string& name);
	virtual void recreateNullableTable();
	virtual void recreateNullableStringTable();
	virtual void recreatePersonTable();
	virtual void recreatePersonTupleTable();
	virtual void recreatePersonBLOBTable();
	virtual void recreatePersonDateTimeTable();
	virtual void recreatePersonDateTable();
	virtual void recreatePersonTimeTable();
	virtual void recreateStringsTable();
	virtual void recreateIntsTable();
	virtual void recreateFloatsTable();
	virtual void recreateUUIDsTable();
	virtual void recreateTuplesTable();
	virtual void recreateVectorsTable();
	virtual void recreateAnysTable();
	virtual void recreateNullsTable(const std::string& notNull="");
	virtual void recreateBoolTable();
	virtual void recreateMiscTable();
	virtual void recreateLogTable();
	virtual void recreateUnicodeTable();
	virtual void recreateEncodingTables();

	static SessionPtr init(const std::string& driver,
		std::string& dsn,
		std::string& uid,
		std::string& pwd,
		std::string& dbConnString,
		const std::string& db = "",
		const std::string& dbEncoding = "",
		bool quiet = false);

	static bool canConnect(const std::string& driver,
		std::string& dsn,
		std::string& uid,
		std::string& pwd,
		std::string& dbConnString,
		const std::string& db = "",
		bool quiet = false);

	bool bindValue(int i);

	Poco::Data::Session& session();
	SQLExecutor& executor();

	void setReadUncommitted(bool val);

	const std::string& dsn();
	const std::string& uid();
	const std::string& pwd();
	const std::string& dbConnString();

private:
	template <typename C>
	void checkBulkAnyRejected(const std::string& query);
		/// Executes query with a bulk extraction into a container C of
		/// Poco::Any or Poco::Dynamic::Var; expects NotImplementedException.

	template <typename S>
	void checkManualString(const std::string& query, std::size_t length, std::size_t maxFieldSize);
		/// Extracts the single value of query, a string of length 'x'
		/// characters, into a string S. Expects the value if its size in
		/// bytes fits into maxFieldSize, the DataException for exceeding
		/// maxFieldSize otherwise.

	static Drivers    _drivers;
	static constexpr bool _bindValues[8] = {true, true, true, false, false, true, false, false};
	SessionPtr        _pSession;
	ExecPtr           _pExecutor;
	std::string&      _rDSN;
	std::string&      _rUID;
	std::string&      _rPwd;
	std::string&      _rConnectString;
	bool              _readUncommitted = true;
};


//
// inlines
//

inline void ODBCTest::testTempTable()
{
	throw Poco::NotImplementedException("ODBCTest::testTempTable()");
}

inline void ODBCTest::testStoredProcedure()
{
	throw Poco::NotImplementedException("ODBCTest::testStoredProcedure()");
}


inline void ODBCTest::testStoredProcedureAny()
{
	throw Poco::NotImplementedException("ODBCTest::testStoredProcedureAny()");
}


inline void ODBCTest::testStoredProcedureDynamicVar()
{
	throw Poco::NotImplementedException("ODBCTest::testStoredProcedureDynamicVar()");
}


inline void ODBCTest::testStoredFunction()
{
	throw Poco::NotImplementedException("ODBCTest::testStoredFunction()");
}


inline void ODBCTest::testStoredFunctionAny()
{
	throw Poco::NotImplementedException("ODBCTest::testStoredFunctionAny()");
}


inline void ODBCTest::testStoredFunctionDynamicAny()
{
	throw Poco::NotImplementedException("ODBCTest::testStoredFunctionDynamicAny()");
}


inline void ODBCTest::dropObject(const std::string& type, const std::string& name)
{
	throw Poco::NotImplementedException("ODBCTest::dropObject()");
}


inline void ODBCTest::recreateNullableTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateNullableTable()");
}


inline void ODBCTest::recreateNullableStringTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateNullableStringTable()");
}


inline void ODBCTest::recreatePersonTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreatePersonTable()");
}


inline void ODBCTest::recreatePersonTupleTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreatePersonTupleTable()");
}


inline void ODBCTest::recreatePersonBLOBTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreatePersonBLOBTable()");
}


inline void ODBCTest::recreatePersonDateTimeTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreatePersonDateTimeTable()");
}


inline void ODBCTest::recreatePersonDateTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreatePersonDateTable()");
}


inline void ODBCTest::recreatePersonTimeTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreatePersonTimeTable()");
}


inline void ODBCTest::recreateStringsTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateStringsTable()");
}


inline void ODBCTest::recreateIntsTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateIntsTable()");
}


inline void ODBCTest::recreateFloatsTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateFloatsTable()");
}


inline void ODBCTest::recreateUUIDsTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateUUIDsTable()");
}


inline void ODBCTest::recreateTuplesTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateTuplesTable()");
}


inline void ODBCTest::recreateVectorsTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateVectorsTable()");
}


inline void ODBCTest::recreateAnysTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateAnysTable()");
}


inline void ODBCTest::recreateNullsTable(const std::string&)
{
	throw Poco::NotImplementedException("ODBCTest::recreateNullsTable()");
}


inline void ODBCTest::recreateBoolTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateBoolTable()");
}


inline void ODBCTest::recreateMiscTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateMiscTable()");
}


inline void ODBCTest::recreateLogTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateLogTable()");
}


inline void ODBCTest::recreateUnicodeTable()
{
	throw Poco::NotImplementedException("ODBCTest::recreateUnicodeTable()");
}


inline void ODBCTest::recreateEncodingTables()
{
	throw Poco::NotImplementedException("ODBCTest::recreateUnicodeTables()");
}


inline bool ODBCTest::bindValue(int i)
{
	poco_assert (i < 8);
	return _bindValues[i];
}


inline Poco::Data::Session& ODBCTest::session()
{
	poco_check_ptr (_pSession);
	return *_pSession;
}


inline SQLExecutor& ODBCTest::executor()
{
	poco_check_ptr (_pExecutor);
	return *_pExecutor;
}


inline const std::string& ODBCTest::dsn()
{
	return _rDSN;
}


inline const std::string& ODBCTest::uid()
{
	return _rUID;
}


inline const std::string& ODBCTest::pwd()
{
	return _rPwd;
}


inline const std::string& ODBCTest::dbConnString()
{
	return _rConnectString;
}


inline void ODBCTest::setReadUncommitted(bool val)
{
	_readUncommitted = val;
}


#endif // ODBCTest_INCLUDED
