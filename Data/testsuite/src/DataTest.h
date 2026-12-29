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
	void testRowFilterLifetime();
	void testRowFilterParent();
	void testRecordSetBulkExecutions();
	void testRowFormatterOfConstStatement();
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
