//
// SQLParserTest.h
//
// Definition of the SQLParserTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef SQLParserTest_INCLUDED
#define SQLParserTest_INCLUDED

#include "Poco/Config.h"

#ifndef POCO_DATA_NO_SQL_PARSER

#include "Poco/Data/Data.h"
#include "CppUnit/TestCase.h"


class SQLParserTest: public CppUnit::TestCase
{
public:
	explicit SQLParserTest(const std::string& name);
	~SQLParserTest() override;

	void testSQLParser();
	void testInvalidSQL();
	void testTopWithParentheses();
	void testTopWithOffset();
	void testOffsetFetchNext();
	void testBracketedIdentifiers();
	void testThreePartTableName();
	void testThreePartColumnName();
	void testArrayLiteralNotShadowedByBracketIdentifier();
	void testDialectStatements();
	void testSetOperationPrecedence();
	void testIntervalTypes();
	void testDatetimeLiterals();
	void testDatetimeKeywordsAsNames();
	void testCarriageReturn();
	void testODBCCallParameters();
	void testResetClearsParameters();
	void testNamedParameter();
	void testAlterDropColumnIfExists();
	void testDropDiscrimination();
	void testDeleteShape();
	void testCreateIndexOnQualifiedTable();
	void testParseErrorReleasesClauses();
	void testComments();
	void testTokenize();
	void testPerThreadStringBuffer();
	void testUnreadableInput();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
};


#endif //  POCO_DATA_NO_SQL_PARSER


#endif // SQLParserTest_INCLUDED
