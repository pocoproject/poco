//
// MongoDBTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/DateTime.h"
#include "Poco/ObjectPool.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/PoolableConnectionFactory.h"
#include "Poco/MongoDB/Database.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/MongoDB/OpMsgCursor.h"
#include "Poco/MongoDB/ObjectId.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/Net/NetException.h"
#include "Poco/UUIDGenerator.h"
#include "MongoDBTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include <iostream>


using namespace Poco::MongoDB;
using namespace std::string_literals;


Poco::MongoDB::Connection::Ptr MongoDBTest::_mongo;
Poco::Int64 MongoDBTest::_wireVersion {0};


namespace
{
#if POCO_OS == POCO_OS_ANDROID
	const std::string AUTHENTICATION_HOST("10.0.2.2");
#else
	const std::string AUTHENTICATION_HOST("127.0.0.1");
#endif
	const std::string AUTHENTICATION_DB("pocoAuthenticationTest");
	const std::string USER_NAME("a,b=c@d");


	void removeUserAndDatabase(Connection& connection)
	{
		Database db(AUTHENTICATION_DB);
		OpMsgMessage response;

		Poco::SharedPtr<OpMsgMessage> pRequest = db.createOpMsgMessage(USER_NAME);
		pRequest->setCommandName("dropUser"s);
		connection.sendRequest(*pRequest, response);

		pRequest = db.createOpMsgMessage();
		pRequest->setCommandName(OpMsgMessage::CMD_DROP_DATABASE);
		connection.sendRequest(*pRequest, response);
	}


	[[nodiscard]] bool authenticateUser(const std::string& password, const std::string& method = std::string())
		/// Authenticates on a connection of its own.
	{
		Connection connection(AUTHENTICATION_HOST, 27017);
		Database db(AUTHENTICATION_DB);
		return method.empty()
			? db.authenticate(connection, USER_NAME, password)
			: db.authenticate(connection, USER_NAME, password, method);
	}
}


MongoDBTest::MongoDBTest(const std::string& name):
	CppUnit::TestCase("MongoDB")
{
}


MongoDBTest::~MongoDBTest() = default;


void MongoDBTest::setUp()
{
	// A connection that closed itself after an unreadable reply would otherwise
	// fail every later test.
	if (!_mongo.isNull() && !_mongo->isConnected())
	{
#if POCO_OS == POCO_OS_ANDROID
		const std::string host = "10.0.2.2";
#else
		const std::string host = "127.0.0.1";
#endif
		_mongo = new Poco::MongoDB::Connection(host, 27017);
	}
}


void MongoDBTest::tearDown()
{
}


void MongoDBTest::testBuildInfo()
{
	Poco::MongoDB::Database db("config");
	try
	{
		Poco::MongoDB::Document::Ptr doc = db.queryBuildInfo(*_mongo);
		std::cout << doc->toString(2);
	}
	catch(Poco::NotImplementedException& nie)
	{
		std::cout << nie.message() << std::endl;
	}
}

void MongoDBTest::testHello()
{
	Poco::MongoDB::Database db("config");
	try
	{
		Poco::MongoDB::Document::Ptr doc = db.queryServerHello(*_mongo);
		std::cout << doc->toString(2);
	}
	catch(Poco::NotImplementedException& nie)
	{
		std::cout << nie.message() << std::endl;
	}
}


void MongoDBTest::testObjectID()
{
	ObjectId oid("536aeebba081de6815000002");
	std::string str2 = oid.toString();
	assertTrue (str2 == "536aeebba081de6815000002");
}


void MongoDBTest::testConnectURI()
{
	Poco::MongoDB::Connection conn;
	Poco::MongoDB::Connection::SocketFactory sf;

#if POCO_OS == POCO_OS_ANDROID
		std::string host = "10.0.2.2";
#else
		std::string host = "127.0.0.1";
#endif

	conn.connect("mongodb://" + host, sf);
	conn.disconnect();

	try
	{
		conn.connect("http://" + host, sf);
		fail("invalid URI scheme - must throw");
	}
	catch (Poco::UnknownURISchemeException&)
	{
	}

	try
	{
		conn.connect("mongodb://" + host + "?ssl=true", sf);
		fail("SSL not supported, must throw");
	}
	catch (Poco::NotImplementedException&)
	{
	}

	conn.connect("mongodb://" + host + "/admin?ssl=false&connectTimeoutMS=10000&socketTimeoutMS=10000", sf);
	conn.disconnect();

	try
	{
		conn.connect("mongodb://" + host + "/admin?connectTimeoutMS=foo", sf);
		fail("invalid parameter - must throw");
	}
	catch (Poco::Exception&)
	{
	}

#ifdef MONGODB_TEST_AUTH
	conn.connect("mongodb://admin:admin@127.0.0.1/admin", sf);
	conn.disconnect();
#endif
}


void MongoDBTest::testAuthentication()
{
	const std::string password = "p%41:/?#[]@,=+ s"s;

	// An earlier run that was interrupted leaves its user.
	removeUserAndDatabase(*_mongo);
	try
	{
		Database db(AUTHENTICATION_DB);
		Poco::SharedPtr<OpMsgMessage> pRequest = db.createOpMsgMessage(USER_NAME);
		pRequest->setCommandName("createUser"s);
		pRequest->body().add("pwd"s, password);
		pRequest->body().addNewArray("roles"s);
		OpMsgMessage response;
		_mongo->sendRequest(*pRequest, response);
		assertTrue (response.responseOk());

		assertTrue (authenticateUser(password, Database::AUTH_SCRAM_SHA1));
		assertTrue (authenticateUser(password, Database::AUTH_SCRAM_SHA256));
		assertTrue (authenticateUser(password));
		assertFalse (authenticateUser("wrong"s, Database::AUTH_SCRAM_SHA1));
		assertFalse (authenticateUser("wrong"s, Database::AUTH_SCRAM_SHA256));
		assertFalse (authenticateUser("wrong"s));

		const std::string userInfo = "a%2Cb%3Dc%40d:p%2541%3A%2F%3F%23%5B%5D%40%2C%3D%2B%20s@"s;
		Connection::SocketFactory socketFactory;
		Connection connection("mongodb://"s + userInfo + AUTHENTICATION_HOST + "/"s + AUTHENTICATION_DB, socketFactory);
		assertTrue (connection.isConnected());
		connection.connect("mongodb://"s + userInfo + AUTHENTICATION_HOST + "/?authSource="s + AUTHENTICATION_DB, socketFactory);
		assertTrue (connection.isConnected());
	}
	catch (...)
	{
		removeUserAndDatabase(*_mongo);
		throw;
	}
	removeUserAndDatabase(*_mongo);
}


void MongoDBTest::testDBCount()
{
	// First insert some documents
	Database db("team");
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("players");
	request->setCommandName(OpMsgMessage::CMD_INSERT);

	Document::Ptr player = new Document();
	player->add("lastname"s, "TestPlayer"s);
	player->add("firstname"s, "Test"s);
	request->addDocument(*player);

	OpMsgMessage response;
	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());

	// Now test the count method
	Poco::Int64 count = db.count(*_mongo, "players");
	assertTrue (count >= 1);

	// Cleanup
	request = db.createOpMsgMessage("players");
	request->setCommandName(OpMsgMessage::CMD_DELETE);
	Document::Ptr del = new Document();
	del->add("limit"s, 0).addNewDocument("q").add("lastname"s, "TestPlayer"s);
	request->addDocument(*del);
	_mongo->sendRequest(*request, response);
}


CppUnit::Test* MongoDBTest::suite()
{
#if POCO_OS == POCO_OS_ANDROID
		std::string host = "10.0.2.2";
#else
		std::string host = "127.0.0.1";
#endif
	try
	{
		_wireVersion = 0;
		_mongo = new Poco::MongoDB::Connection(host, 27017);
		std::cout << "Connected to [" << host << ":27017]" << std::endl;

		Poco::MongoDB::Database db("config");
		Poco::MongoDB::Document::Ptr doc = db.queryServerHello(*_mongo);
		_wireVersion = doc->getInteger("maxWireVersion");
		std::cout << "MongoDB wire version: " << _wireVersion << std::endl;
	}
	catch (Poco::Net::ConnectionRefusedException& e)
	{
		std::cout << "Couldn't connect to " << e.message() << ". " << std::endl;
		return nullptr;
	}
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("MongoDBTest");

	CppUnit_addTest(pSuite, MongoDBTest, testObjectID);
	CppUnit_addTest(pSuite, MongoDBTest, testConnectURI);
	CppUnit_addTest(pSuite, MongoDBTest, testAuthentication);
	CppUnit_addTest(pSuite, MongoDBTest, testHello);
	CppUnit_addTest(pSuite, MongoDBTest, testBuildInfo);

	if (_wireVersion >= Poco::MongoDB::Database::VER_36)
	{
		// Database supports OP_MSG wire protocol
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdWriteRead);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdHello);

		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdInsert);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdFind);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdCount);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdConnectionPool);

		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdDelete);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdUnaknowledgedInsert);
		
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdCursor);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdCursorAggregate);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdKillCursor);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdCursorEmptyFirstBatch);

		// Replies larger than 16 MiB and requests larger than maxMessageSizeBytes
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdFindMaxSizeDocument);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdFindShowRecordId);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdAggregateOutputAbove16MB);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdCursorLargeBatch);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdInsertExceedsMaxMessageSize);

		// Raw BSON requests and replies read through views
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdRawInsert);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdRawFindCursor);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdRawAggregateOut);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdRawUnacknowledgedInsert);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdRawUnacknowledgedCreateIndexes);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdInsertDocumentSources);

		// Commands of a cursor after the first one
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdCursorStableAPI);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdCursorSession);
		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdCursorListCollections);

		CppUnit_addTest(pSuite, MongoDBTest, testDBCount);

		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdDropIndex);

		CppUnit_addTest(pSuite, MongoDBTest, testOpCmdDropDatabase);		
	}

	return pSuite;
}
