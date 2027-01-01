//
// SQLiteTest.h
//
// Definition of the SQLiteTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SQLiteTest_INCLUDED
#define SQLiteTest_INCLUDED


#include "Poco/Data/SQLite/SQLite.h"
#include "CppUnit/TestCase.h"


namespace Poco::Data {

class Session;

} // namespace Poco::Data


class SQLiteTest: public CppUnit::TestCase
{
public:
	explicit SQLiteTest(const std::string& name);
	~SQLiteTest() override;

	void testBind();
	void testBinding();
	void testZeroRows();
	void testSimpleAccess();
	void testInMemory();
	void testNullCharPointer();
	void testInsertCharPointer();
	void testInsertCharPointer2();
	void testComplexType();
	void testSimpleAccessVector();
	void testComplexTypeVector();
	void testSharedPtrComplexTypeVector();
	void testInsertVector();
	void testInsertEmptyVector();
	void testAffectedRows();
	void testInsertSingleBulk();
	void testInsertSingleBulkVec();

	void testLimit();
	void testLimitOnce();
	void testLimitPrepare();
	void testLimitZero();
	void testPrepare();

	void testSetSimple();
	void testSetComplex();
	void testSetComplexUnique();
	void testMultiSetSimple();
	void testMultiSetComplex();
	void testMapComplex();
	void testMapComplexUnique();
	void testMultiMapComplex();
	void testSelectIntoSingle();
	void testSelectIntoSingleStep();
	void testSelectIntoSingleFail();
	void testLowerLimitOk();
	void testLowerLimitFail();
	void testCombinedLimits();
	void testCombinedIllegalLimits();
	void testRange();
	void testIllegalRange();
	void testSingleSelect();
	void testEmptyDB();
	void testNonexistingDB();

	void testCLOB();
	void testBLOB();

	void testTuple1();
	void testTupleVector1();
	void testTuple2();
	void testTupleVector2();
	void testTuple3();
	void testTupleVector3();
	void testTuple4();
	void testTupleVector4();
	void testTuple5();
	void testTupleVector5();
	void testTuple6();
	void testTupleVector6();
	void testTuple7();
	void testTupleVector7();
	void testTuple8();
	void testTupleVector8();
	void testTuple9();
	void testTupleVector9();
	void testTuple10();
	void testTupleVector10();
	void testStdTuple();

	void testDateTime();
	void testDateTimeVariants();

	void testUUID();

	void testInternalExtraction();
	void testPrimaryKeyConstraint();
	void testOptional();
	void testNullable();
	void testNullableVector();
	void testNulls();
	void testIntoWithoutRows();
	void testRowIterator();
	void testRowIteratorLimit();
	void testRowIteratorFilter();
	void testRowIteratorFilterManyRows();
	void testRowFilterConditions();
	void testRowFilterChildren();
	void testRowFilterDateAndUUID();
	void testRowFilterCopiedRecordSet();
	void testRecordSetMoveWithoutRows();
	void testRowIteratorSwap();
	void testAsync();

	void testAny();
	void testDynamicAny();
	void testPair();

	void testSQLChannel();
	void testSQLLogger();
	void testArchiveByAgeNothingToArchive();

	void testExternalBindingAndExtraction();
	void testBindingCount();
	void testMultipleResults();

	void testReconnect();
	void testClosedSession();
	void testSessionHandle();
	void testRecordSetCopyFilter();
	void testRecordSetCopyWithoutRows();
	void testRecordSetConstOutput();
	void testRecordSetNamesWithoutRows();
	void testRecordSetFormatterOfCopy();
	void testRecordSetToJSON();
	void testRecordSetFilterOwnRows();
	void testRecordSetFilterNull();
	void testRecordSetFilterComparandOfOtherKind();
	void testRecordSetValueComparisonConverts();
	void testRecordSetValueFiltered();
	void testOpenConnected();
	void testReconnectTimeout();
	void testStatementAfterReconnect();
	void testPausedStatementAfterReconnect();
	void testCloseRollsBack();
	void testColumnTypeNullStatement();
	void testFileToMemoryError();
	void testPooledConnectionTimeout();
	void testConnectionTimeoutOverflow();
	void testIncrementalVacuum();

	void testThreadModes();

	void testUpdateCallback();
	void testCommitCallback();
	void testRollbackCallback();
	void testNotifier();
	void testNotifierClose();
	void testNotifierReconnect();
	void testNotifierMovedSession();
	void testNotifierRegistry();
	void testNotifierPooledSession();
	void testNotifierCallbackException();
	void testNotifierEnabledAfterClose();
	void testNotifierFromHandler();
	void testNotifierRegisteredConnection();

	void testSessionTransactionReadCommitted();
	void testSessionTransactionReadUncommitted();
	void testSessionTransactionSerializable();
	void testSessionTransactionRepeatableRead();
	void testTransaction();
	void testSQLBeginTransaction();
	void testSQLSavepointTransaction();
	void testTransactor();

	void testFTS();
	void testVec();

	void testIllegalFilePath();
	void testTransactionTypeProperty();

	void testRecordsetCopyMove();
	void testAddBindingReuse();
	void testRecordSetColumnPosition();
	void testScriptResultMetadata();
	void testScriptDataSetMetadata();
	void testTrailingComment();
	void testSelectAffectedRowCount();

	void setUp() override;
	void tearDown() override;

	static void sqliteUpdateCallbackFn(void*, int, const char*, const char*, long long);
	static int sqliteCommitCallbackFn(void*);
	static void sqliteRollbackCallbackFn(void*);

	void onInsert(const void* pSender);
	void onUpdate(const void* pSender);
	void onDelete(const void* pSender);
	void onCommit(const void* pSender);
	void onRollback(const void* pSender);

	static CppUnit::Test* suite();

private:
	void setTransactionIsolation(Poco::Data::Session& session, Poco::UInt32 ti);

	static int _insertCounter;
	static int _updateCounter;
	static int _deleteCounter;

	int _commitCounter;
	int _rollbackCounter;
};


#endif // SQLiteTest_INCLUDED
