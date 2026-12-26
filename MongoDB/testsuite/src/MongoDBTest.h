//
// MongoDBTest.h
//
// Definition of the MongoDBTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDBTest_INCLUDED
#define MongoDBTest_INCLUDED


#include "Poco/MongoDB/Connection.h"
#include "CppUnit/TestCase.h"


class MongoDBTest: public CppUnit::TestCase
{
public:
	explicit MongoDBTest(const std::string& name);

	~MongoDBTest() override;
	
	void setUp() override;
	void tearDown() override;

	void testObjectID();
	void testBuildInfo();
	void testHello();
	void testConnectURI();
	void testAuthentication();

	// OP_MSG wire protocol
	void testOpCmdHello();
	void testOpCmdWriteRead();
	void testOpCmdInsert();
	void testOpCmdFind();
	void testOpCmdCursor();
	void testOpCmdCursorAggregate();
	void testOpCmdCursorEmptyFirstBatch();
	void testOpCmdKillCursor();
	void testOpCmdCount();
	void testOpCmdDelete();
	void testOpCmdUnaknowledgedInsert();
	void testOpCmdConnectionPool();
	void testOpCmdFindMaxSizeDocument();
	void testOpCmdFindShowRecordId();
	void testOpCmdAggregateOutputAbove16MB();
	void testOpCmdCursorLargeBatch();
	void testOpCmdInsertExceedsMaxMessageSize();
	void testOpCmdDropDatabase();
	void testOpCmdDropIndex();
	void testOpCmdRawInsert();
	void testOpCmdRawFindCursor();
	void testOpCmdCursorStableAPI();
	void testOpCmdCursorSession();
	void testOpCmdCursorListCollections();
	void testOpCmdRawAggregateOut();
	void testOpCmdRawUnacknowledgedInsert();
	void testOpCmdRawUnacknowledgedCreateIndexes();
	void testOpCmdInsertDocumentSources();
	void testDBCount();

	static CppUnit::Test* suite();

private:
	static Poco::MongoDB::Connection::Ptr	_mongo;
	static Poco::Int64						_wireVersion;
};


#endif // MongoDBTest_INCLUDED
