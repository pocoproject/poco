//
// UtilityTest.h
//
// Definition of the UtilityTest class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef UtilityTest_INCLUDED
#define UtilityTest_INCLUDED


#include "Poco/Data/SQLite/SQLite.h"
#include "CppUnit/TestCase.h"


class UtilityTest: public CppUnit::TestCase
{
public:
	explicit UtilityTest(const std::string& name);
	~UtilityTest() override;

	void testRenderValue();
	void testBoundSQLQuestion();
	void testBoundSQLDatetimeKeywordNames();
	void testBoundSQLQuoteDoubling();
	void testBoundSQLPlaceholderInLiteral();
	void testBoundSQLQuestionTooFew();
	void testBoundSQLQuestionTooMany();
	void testBoundSQLDollar();
	void testBoundSQLDollarRepetition();
	void testBoundSQLDollarGap();
	void testBoundSQLDollarOutOfRange();
	void testBoundSQLDollarZero();
	void testBoundSQLMixedStyles();
	void testBoundSQLNamed();
	void testExecuteSQLSuccess();
	void testExecuteSQLConstraintFailure();
	void testExecuteSQLMalformed();
	void testExecuteSQLNullContext();
	void testExecuteSQLNullCallback();
	void testExecuteSQLNoBindings();
	void testToJSONSuccess();
	void testToJSONFailure();
	void testToJSONNoContext();
	void testToJSONEscapes();
	void testBoundSQLVectorScalar();
	void testBoundSQLVectorMaxRows3();
	void testBoundSQLCustomTypeHandler();
	void testBoundSQLFromStatementScalar();
	void testBoundSQLFromStatementVector();
	void testBoundSQLFromStatementVectorBulk();
	void testBoundSQLFromStatementCustomTypeHandler();
	void testBoundSQLFromStatementPreservesExecute();
	void testBoundSQLUnreadableAfterPlaceholders();
	void testBoundSQLUnreadableBeforePlaceholders();
	void testBoundSQLHashComment();
	void testBoundSQLUnreadableBulk();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();
};


#endif // UtilityTest_INCLUDED
