//
// DataTest.h
//
// Definition of the DataTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef DataTest_INCLUDED
#define DataTest_INCLUDED


#include "Poco/Data/Data.h"
#include "Poco/BinaryReader.h"
#include "Poco/BinaryWriter.h"
#include "Poco/Data/Row.h"
#include "CppUnit/TestCase.h"


// The test replaces operator new, which a DLL does not use, and of which these sanitizers have their own.
#if !defined(POCO_OS_FAMILY_WINDOWS) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
#define POCO_TEST_FAILED_ALLOCATION
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(memory_sanitizer) || __has_feature(thread_sanitizer)
#undef POCO_TEST_FAILED_ALLOCATION
#endif
#endif
#endif


class DataTest: public CppUnit::TestCase
{
public:
	explicit DataTest(const std::string& name);
	~DataTest() override;

	void testSession();
	void testStatementFormatting();
	void testStatementMoveAssignment();
	void testStatementSwap();
	void testStatementMovedFrom();
	void testFeatures();
	void testProperties();
	void testLOB();
	void testCLOB();
	void testCLOBStreams();
	void testLOBVarMove();
	void testLOBFromString();
	void testColumnVector();
	void testColumnVectorBool();
	void testColumnDeque();
	void testColumnList();
	void testRow();
	void testRowSort();
	void testRowSortNumbersByValue();
	void testRowSortNumericStrings();
	void testRowSortStringColumn();
	void testSimpleRowFormatter();
	void testSimpleRowFormatterSwap();
	void testJSONRowFormatter();
	void testJSONRowFormatterValidJSON();
	void testJSONRowFormatterNames();
	void testLOBToJSON();
	void testDateAndTime();
	void testDateTimeConversions();
	void testExternalBindingAndExtraction();
	void testTranscode();
	void testSQLParse();
	void testTransactionUnparsedStatement();
	void testSQLChannel();
	void testSQLChannelAsyncNotSupported();
	void testNullableExtract();
	void testTransactionAutoCommit();
	void testExecuteDirectNotImplemented();
	void testExecuteDirectState();
	void testExecuteDirectTransaction();
	void testSessionNotConnected();
	void testSessionNullImpl();
	void testSessionMoveClose();
	void testRecordSetMovedFrom();
	void testRecordSetCopyMovedFrom();
	void testRecordSetMoveFilter();
	void testRecordSetSwap();
	void testRowFilterLifetime();
	void testRowFilterParent();
#if defined(POCO_TEST_DEPRECATED)
	void testRowFilterDeprecated();
#endif
	void testRecordSetBulkExecutions();
	void testRowFormatterOfConstStatement();
#if defined(POCO_TEST_FAILED_ALLOCATION)
	void testBLOBToJSONWithoutMemory();
#endif
	void testNotConnectedMessage();
	void testTransactionNotConnected();
	void testTransactorFailure();
	void testStatementAsyncKeepsImpl();
	void testSQLChannelUnreachable();
	void testArchiveStrategyReopen();
	void testStatementAsyncError();
	void testStatementWaitErrorType();
	void testStatementExecuteWhileExecuting();
	void testStatementExecuteWhileExecutingSync();
	void testStatementExecuteWhileExecutingAsyncStatement();
	void testStatementSetAsyncMovedFrom();
	void testTransactionNotConnectedLog();
	void testTransactorFailureLog();
	void testSQLChannelReconnectNotDelayed();
	void testSQLChannelWaitStopped();
	void testSQLChannelBackOff();
	void testSQLChannelArchiveNotConnected();
	void testSQLChannelDrainFallback();
	void testSQLChannelDrainRejected();
	void testSQLChannelReplacedWhileItLogs();
	void testArchiveStrategyOpenReleasesStatements();
	void testBulkModeMixing();
	void testBulkBindingReset();
	void testBindingRejectsConst();
	void testLimitConversions();
	void testVarExtractByTypeId();
	void testDateAndTimeAsJSON();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	void testRowStrictWeak(const Poco::Data::Row& row1,
		const Poco::Data::Row& row2,
		const Poco::Data::Row& row3);
		/// Strict weak ordering requirement for sorted containers
		/// as described in Josuttis "The Standard C++ Library"
		/// chapter 6.5. pg. 176.
		/// For this to pass, the following condition must be satisfied:
		/// row1 < row2 < row3

	void writeToCLOB(Poco::BinaryWriter& writer);
	void readFromCLOB(Poco::BinaryReader& reader);
};


#endif // DataTest_INCLUDED
