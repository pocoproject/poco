//
// MongoDBTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/DateTime.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/MongoDB/OpMsgCursor.h"
#include "Poco/MongoDB/Database.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/PoolableConnectionFactory.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/DynamicValue.h"
#include "Poco/BSON/Literal.h"
#include "Poco/BSON/Writer.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Net/NetException.h"
#include "Poco/UUIDGenerator.h"
#include "MongoDBTest.h"
#include "TestDocuments.h"

#include <array>
#include <iostream>
#include <span>
#include <sstream>
#include <tuple>


using namespace Poco::MongoDB;
using namespace Poco::BSON::Literals;
using namespace std::string_literals;
using Poco::BSON::ArrayIndex;
using Poco::BSON::DocumentView;
using Poco::BSON::Writer;


void MongoDBTest::testOpCmdHello()
{
	Database db("config");
	Poco::SharedPtr<OpMsgMessage> helloRequest = db.createOpMsgMessage();
	helloRequest->setCommandName(OpMsgMessage::CMD_HELLO);

	try
	{
		OpMsgMessage response;
		_mongo->sendRequest(*helloRequest, response);
		assertTrue(response.responseOk());
	}
	catch(Poco::NotImplementedException& nie)
	{
		std::cout << nie.message() << std::endl;
	}
}


void MongoDBTest::testOpCmdWriteRead()
{
	// Writes request to a stream and then reads it back
	// Tests send and read of a message with multiple sections without
	// the server.
	// NOTE: MongoDB 6.0 does not send responses with segments of type 1.

	Database db("abc");
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("col");
	request->setCommandName(OpMsgMessage::CMD_INSERT);

	Document::Ptr doc = new Document();
	doc->add("name"s, "John").add("number", -2);
	request->addDocument(*doc);

	doc = new Document();
	doc->add("name"s, "Franz").add("number", -2.8);
	request->addDocument(*doc);

	try
	{
		OpMsgMessage response;

		std::stringstream ss;
		request->send(ss);

		ss.seekg(0, std::ios_base::beg);
		response.read(ss);

		for (const auto& doc: response.responseDocuments())
		{
			std::cout << doc->toString(2);
		}
	}
	catch(Poco::NotImplementedException& nie)
	{
		std::cout << nie.message() << std::endl;
	}
}


void MongoDBTest::testOpCmdInsert()
{
	Document::Ptr player = new Document();
	player->add("lastname"s, "Braem"s);
	player->add("firstname"s, "Franky"s);

	Poco::DateTime birthdate;
	birthdate.assign(1969, 3, 9);
	player->add("birthdate"s, birthdate.timestamp());

	player->add("start"s, 1993);
	player->add("active"s, false);

	Poco::DateTime now;
	player->add("lastupdated"s, now.timestamp());

	player->add("unknown"s, NullValue());

	Database db("team");
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("players");
	request->setCommandName(OpMsgMessage::CMD_INSERT);
	request->addDocument(*player);

	try
	{
		OpMsgMessage response;
		_mongo->sendRequest(*request, response);
		
		assertTrue(response.responseOk());
	}
	catch(Poco::NotImplementedException& nie)
	{
		std::cout << nie.message() << std::endl;
	}
}

void MongoDBTest::testOpCmdFind()
{
	Database db("team");
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("players");
	request->setCommandName(OpMsgMessage::CMD_FIND);

	request->body().add("limit"s, 1).addNewDocument("filter").add("lastname"s, "Braem"s);

	OpMsgMessage response;
	_mongo->sendRequest(*request, response);

	assertTrue(response.responseOk());

	if ( response.responseDocuments().size() > 0 )
	{
		Document::Ptr doc = response.responseDocuments()[0];

		try
		{
			const auto& lastname = doc->get<std::string>("lastname");
			assertEquals ("Braem", lastname);
			const auto& firstname = doc->get<std::string>("firstname");
			assertEquals ("Franky", firstname);
			const auto& birthDateTimestamp = doc->get<Poco::Timestamp>("birthdate");
			Poco::DateTime birthDate(birthDateTimestamp);
			assertTrue (birthDate.year() == 1969 && birthDate.month() == 3 && birthDate.day() == 9);
			doc->get<Poco::Timestamp>("lastupdated");
			assertTrue (doc->isType<NullValue>("unknown"));
			bool active = doc->get<bool>("active");
			assertEquals (false, active);

			std::string id = doc->get("_id")->toString();
		}
		catch(Poco::NotFoundException& nfe)
		{
			fail(nfe.message() + " not found.");
		}
	}
	else
	{
		fail("No document returned");
	}
}


void MongoDBTest::testOpCmdUnaknowledgedInsert()
{
	Document::Ptr player = new Document();
	player->add("lastname"s, "Braem"s);
	player->add("firstname"s, "Franky"s);

	Poco::DateTime birthdate;
	birthdate.assign(1969, 3, 9);
	player->add("birthdate"s, birthdate.timestamp());

	player->add("start"s, 1993);
	player->add("active"s, false);

	Poco::DateTime now;
	player->add("lastupdated"s, now.timestamp());

	player->add("unknown"s, NullValue());

	Database db("team");
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("players");
	request->setCommandName(OpMsgMessage::CMD_INSERT);
	request->setAcknowledgedRequest(false);
	request->addDocument(*player);

	try
	{
		_mongo->sendRequest(*request);
	}
	catch(Poco::NotImplementedException& nie)
	{
		std::cout << nie.message() << std::endl;
	}
}


void MongoDBTest::testOpCmdCursor()
{
	Database db("team");

	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("numbers");
	OpMsgMessage response;

	request->setCommandName(OpMsgMessage::CMD_DROP);
	_mongo->sendRequest(*request, response);

	request->setCommandName(OpMsgMessage::CMD_INSERT);
	for(int i = 0; i < 10000; ++i)
	{
		Document::Ptr doc = new Document();
		doc->add("number"s, i);
		request->addDocument(*doc);
	}
	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());

	OpMsgCursor cursor("team", "numbers");
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	cursor.setBatchSize(1000);

	int n = 0;
	auto cresponse = cursor.next(*_mongo);
	while(cursor.isActive())
	{
		n += static_cast<int>(cresponse.responseDocuments().size());
		cresponse = cursor.next(*_mongo);
	}
	assertEquals (10000, n);
	assertFalse(cursor.isActive());

	request->setCommandName(OpMsgMessage::CMD_DROP);
	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());
}


void MongoDBTest::testOpCmdCursorAggregate()
{
	Database db("team");

	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("numbers");
	OpMsgMessage response;

	request->setCommandName(OpMsgMessage::CMD_DROP);
	_mongo->sendRequest(*request, response);

	request->setCommandName(OpMsgMessage::CMD_INSERT);
	for(int i = 0; i < 10000; ++i)
	{
		Document::Ptr doc = new Document();
		doc->add("number"s, i);
		request->addDocument(*doc);
	}
	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());

	Poco::SharedPtr<OpMsgCursor> cursor = db.createOpMsgCursor("numbers");
	cursor->query().setCommandName(OpMsgMessage::CMD_AGGREGATE);
	cursor->setBatchSize(1000);

	// Empty pipeline: get all documents
	cursor->query().body().addNewArray("pipeline");

	int n = 0;
	auto cresponse = cursor->next(*_mongo);
	while(cursor->isActive())
	{
		int batchDocSize = cresponse.responseDocuments().size();
		if (cursor->cursorID() != 0)
			assertEquals (1000, batchDocSize);

		n += batchDocSize;
		cresponse = cursor->next(*_mongo);
	}
	assertEquals (10000, n);
	assertFalse(cursor->isActive());

	request->setCommandName(OpMsgMessage::CMD_DROP);
	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());
}


void MongoDBTest::testOpCmdKillCursor()
{
	Database db("team");

	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("numbers");
	OpMsgMessage response;

	request->setCommandName(OpMsgMessage::CMD_DROP);
	_mongo->sendRequest(*request, response);

	request->setCommandName(OpMsgMessage::CMD_INSERT);
	for(int i = 0; i < 10000; ++i)
	{
		Document::Ptr doc = new Document();
		doc->add("number"s, i);
		request->addDocument(*doc);
	}
	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());

	OpMsgCursor cursor("team", "numbers");
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	cursor.setBatchSize(1000);

	int n = 0;
	auto cresponse = cursor.next(*_mongo);
	while(cursor.isActive())
	{
		n += static_cast<int>(cresponse.responseDocuments().size());
		cursor.kill(*_mongo);
		assertFalse(cursor.isActive());
		cresponse = cursor.next(*_mongo);
	}
	assertEquals (1000, n);

	request->setCommandName(OpMsgMessage::CMD_DROP);

	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());

}

void MongoDBTest::testOpCmdCount()
{
	Database db("team");
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("players");
	request->setCommandName(OpMsgMessage::CMD_COUNT);

	OpMsgMessage response;
	_mongo->sendRequest(*request, response);

	assertTrue(response.responseOk());
	const auto& doc = response.body();
	assertEquals (1, doc.getInteger("n"));
}


void MongoDBTest::testOpCmdCursorEmptyFirstBatch()
{
	Database db("team");

	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("numbers");
	OpMsgMessage response;

	request->setCommandName(OpMsgMessage::CMD_DROP);
	_mongo->sendRequest(*request, response);

	request->setCommandName(OpMsgMessage::CMD_INSERT);
	for(int i = 0; i < 10000; ++i)
	{
		Document::Ptr doc = new Document();
		doc->add("number"s, i);
		request->addDocument(*doc);
	}
	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());

	Poco::SharedPtr<OpMsgCursor> cursor = db.createOpMsgCursor("numbers");
	cursor->query().setCommandName(OpMsgMessage::CMD_AGGREGATE);
	cursor->setEmptyFirstBatch(true);
	cursor->setBatchSize(0); // Will be ignored, default is used

	// Empty pipeline: get all documents
	cursor->query().body().addNewArray("pipeline");

	auto cresponse = cursor->next(*_mongo);
	assertEquals (0, cresponse.responseDocuments().size()); // First batch is empty

	int n = 0;
	while(true)
	{
		n += static_cast<int>(cresponse.responseDocuments().size());
		if ( cursor->cursorID() == 0 )
			break;
		cresponse = cursor->next(*_mongo);
	}
	assertEquals (10000, n);

	request->setCommandName(OpMsgMessage::CMD_DROP);
	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());
}


void MongoDBTest::testOpCmdDelete()
{
	Database db("team");
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("players");
	request->setCommandName(OpMsgMessage::CMD_DELETE);

	Document::Ptr del = new Document();
	del->add("limit"s, 0).addNewDocument("q").add("lastname"s, "Braem"s);
	request->addDocument(*del);

	OpMsgMessage response;
	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());
}

void MongoDBTest::testOpCmdConnectionPool()
{
#if POCO_OS == POCO_OS_ANDROID
		std::string host = "10.0.2.2";
#else
		std::string host = "127.0.0.1";
#endif

	Poco::Net::SocketAddress sa(host, 27017);
	Poco::PoolableObjectFactory<Connection, Connection::Ptr> factory(sa);
	Poco::ObjectPool<Connection, Connection::Ptr> pool(factory, 10, 15);

	PooledConnection pooledConnection(pool);

	Database db("team");
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("players");
	request->setCommandName(OpMsgMessage::CMD_COUNT);

	OpMsgMessage response;

	static_cast<Connection::Ptr>(pooledConnection)->sendRequest(*request, response);
	assertTrue(response.responseOk());

	const auto& doc = response.body();
	assertEquals (1, doc.getInteger("n"));
}


namespace
{
	const std::string largeRepliesDb {"largeReplies"s};

	void dropDatabase(Connection& connection, const std::string& name)
	{
		Database db(name);
		Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage();
		request->setCommandName(OpMsgMessage::CMD_DROP_DATABASE);
		OpMsgMessage response;
		connection.sendRequest(*request, response);
	}

	void dropLargeRepliesDatabase(Connection& connection)
	{
		dropDatabase(connection, largeRepliesDb);
	}

	void insertDocuments(Connection& connection, const std::string& collection, const Document::Vector& documents)
	{
		dropLargeRepliesDatabase(connection);
		Database db(largeRepliesDb);
		Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage(collection);
		request->setCommandName(OpMsgMessage::CMD_INSERT);
		for (const Document::Ptr& document: documents)
			request->addDocument(*document);
		OpMsgMessage response;
		connection.sendRequest(*request, response);
		if (!response.responseOk() || response.body().exists("writeErrors"s))
			throw Poco::RuntimeException("insert failed: " + response.body().toString());
	}
}


void MongoDBTest::testOpCmdFindMaxSizeDocument()
{
	// The reply body of a find that returns a 16 MiB document is larger than 16 MiB.
	insertDocuments(*_mongo, "large"s, {sizedDocument(1, BSON_MAX_DOCUMENT_SIZE)});

	Database db(largeRepliesDb);
	Poco::SharedPtr<OpMsgMessage> find = db.createOpMsgMessage("large"s);
	find->setCommandName(OpMsgMessage::CMD_FIND);
	find->body().addNewDocument("filter"s).add("_id"s, 1);
	OpMsgMessage response;
	_mongo->sendRequest(*find, response);
	assertTrue(response.responseOk());
	assertEquals (1, response.responseDocuments().size());
	assertEquals (BSON_MAX_DOCUMENT_SIZE - 22, response.responseDocuments()[0]->get<Binary::Ptr>("p"s)->buffer().size());
	assertFalse(Database(largeRepliesDb).queryServerHello(*_mongo).isNull());

	dropLargeRepliesDatabase(*_mongo);
}


void MongoDBTest::testOpCmdFindShowRecordId()
{
	// showRecordId adds $recordId to the stored document, so the returned document exceeds 16 MiB.
	insertDocuments(*_mongo, "large"s, {sizedDocument(1, BSON_MAX_DOCUMENT_SIZE)});

	Database db(largeRepliesDb);
	Poco::SharedPtr<OpMsgMessage> find = db.createOpMsgMessage("large"s);
	find->setCommandName(OpMsgMessage::CMD_FIND);
	find->body().addNewDocument("filter"s).add("_id"s, 1);
	find->body().add("showRecordId"s, true);
	OpMsgMessage response;
	_mongo->sendRequest(*find, response);
	assertTrue(response.responseOk());
	assertEquals (1, response.responseDocuments().size());
	assertTrue(response.responseDocuments()[0]->exists("$recordId"s));

	dropLargeRepliesDatabase(*_mongo);
}


void MongoDBTest::testOpCmdAggregateOutputAbove16MB()
{
	// Aggregation can return documents of up to 16 MiB + 16 KiB.
	insertDocuments(*_mongo, "large"s, {sizedDocument(1, BSON_MAX_DOCUMENT_SIZE)});

	Database db(largeRepliesDb);
	Poco::SharedPtr<OpMsgMessage> aggregate = db.createOpMsgMessage("large"s);
	aggregate->setCommandName(OpMsgMessage::CMD_AGGREGATE);
	Array& pipeline = aggregate->body().addNewArray("pipeline"s);
	pipeline.addNewDocument("0"s).addNewDocument("$match"s).add("_id"s, 1);
	pipeline.addNewDocument("1"s).addNewDocument("$addFields"s).add("padding"s, std::string(1024, 'x'));
	aggregate->body().addNewDocument("cursor"s);
	OpMsgMessage response;
	_mongo->sendRequest(*aggregate, response);
	assertTrue(response.responseOk());
	assertEquals (1, response.responseDocuments().size());
	assertEquals (1024, response.responseDocuments()[0]->get<std::string>("padding"s).size());

	dropLargeRepliesDatabase(*_mongo);
}


void MongoDBTest::testOpCmdCursorLargeBatch()
{
	// The server fills a batch while the reply buffer stays within 16 MiB and then appends
	// the cursor id and namespace, so a getMore with both documents has a body above 16 MiB.
	// They leave 16 bytes to the limit of MongoDB 6.0 to 9.0; a server that counts more
	// overhead returns them in two batches.
	const std::string collection(100, 'c');
	insertDocuments(*_mongo, collection, {sizedDocument(0, 22), sizedDocument(1, 16777118)});

	Database db(largeRepliesDb);
	Poco::SharedPtr<OpMsgCursor> cursor = db.createOpMsgCursor(collection);
	cursor->query().setCommandName(OpMsgMessage::CMD_FIND);
	cursor->query().body().addNewDocument("sort"s).add("_id"s, 1);
	cursor->setEmptyFirstBatch(true);

	assertEquals (0, cursor->next(*_mongo).responseDocuments().size());
	std::size_t documents = 0;
	int batches = 0;
	do
	{
		const OpMsgMessage& batch = cursor->next(*_mongo);
		assertTrue(batch.responseOk());
		documents += batch.responseDocuments().size();
		++batches;
	}
	while (cursor->cursorID() != 0);
	assertEquals (2, documents);
	if (batches > 1)
		warnmsg("The server returned the documents in " + std::to_string(batches) + " batches: no reply above 16 MiB was read.");

	dropLargeRepliesDatabase(*_mongo);
}


void MongoDBTest::testOpCmdInsertExceedsMaxMessageSize()
{
	// The server closes the connection on a message larger than maxMessageSizeBytes,
	// so such a request is rejected before it is sent.
	Database db(largeRepliesDb);
	Poco::SharedPtr<OpMsgMessage> insert = db.createOpMsgMessage("large"s);
	insert->setCommandName(OpMsgMessage::CMD_INSERT);
	for (Poco::Int32 i = 0; i < 3; ++i)
		insert->addDocument(*sizedDocument(i, 16000000));

	OpMsgMessage response;
	try
	{
		_mongo->sendRequest(*insert, response);
		fail("request larger than MAX_MESSAGE_SIZE_BYTES sent");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
	assertFalse(Database(largeRepliesDb).queryServerHello(*_mongo).isNull());
}


void MongoDBTest::testOpCmdDropDatabase()
{
	Database db("team");
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage();
	request->setCommandName(OpMsgMessage::CMD_DROP_DATABASE);

	OpMsgMessage response;
	_mongo->sendRequest(*request, response);

	std::cout << request->body().toString(2) << std::endl;
	std::cout << response.body().toString(2) << std::endl;

	assertTrue(response.responseOk());
}


void MongoDBTest::testOpCmdDropIndex()
{
	Database db("team");

	// Start from a clean collection.
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("players");
	OpMsgMessage response;
	request->setCommandName(OpMsgMessage::CMD_DROP);
	_mongo->sendRequest(*request, response); // Ignore result: the collection may not exist yet.

	// Insert one document so the collection exists.
	request = db.createOpMsgMessage("players");
	request->setCommandName(OpMsgMessage::CMD_INSERT);
	Document::Ptr player = new Document();
	player->add("lastname"s, "Braem"s).add("firstname"s, "Franky"s);
	request->addDocument(*player);
	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());

	Database::IndexedFields lastnameField;
	lastnameField.push_back(std::make_tuple("lastname", true));
	Database::IndexedFields firstnameField;
	firstnameField.push_back(std::make_tuple("firstname", true));

	// 1. Drop by name.
	Document::Ptr result = db.createIndex(*_mongo, "players", lastnameField, "lastname_1");
	assertTrue(result->getInteger("ok") == 1);
	result = db.dropIndex(*_mongo, "players", "lastname_1");
	assertTrue(result->getInteger("ok") == 1);

	// 2. Drop by key specification, of an index created with an explicit version.
	result = db.createIndex(*_mongo, "players", firstnameField, "firstname_1", 0, 0, 2);
	assertTrue(result->getInteger("ok") == 1);
	result = db.dropIndex(*_mongo, "players", firstnameField);
	assertTrue(result->getInteger("ok") == 1);

	// 3. Drop all indexes: create two, then drop them at once.
	db.createIndex(*_mongo, "players", lastnameField, "lastname_1");
	db.createIndex(*_mongo, "players", firstnameField, "firstname_1");
	result = db.dropAllIndexes(*_mongo, "players");
	assertTrue(result->getInteger("ok") == 1);

	// Only the _id index remains.
	Poco::SharedPtr<OpMsgCursor> cursor = db.createOpMsgCursor("players");
	cursor->query().setCommandName(OpMsgMessage::CMD_LIST_INDEXES);
	auto listResponse = cursor->next(*_mongo);
	int indexCount = 0;
	while (true)
	{
		indexCount += static_cast<int>(listResponse.responseDocuments().size());
		if (cursor->cursorID() == 0) break;
		listResponse = cursor->next(*_mongo);
	}
	assertEquals (1, indexCount);

	// Cleanup.
	request = db.createOpMsgMessage("players");
	request->setCommandName(OpMsgMessage::CMD_DROP);
	_mongo->sendRequest(*request, response);
}


namespace {


const std::string RAW_DOCUMENTS_DB {"rawDocuments"s};
constexpr Poco::Int32 NUMBER_COUNT = 1000;


void addNumbers(OpMsgMessage& request, Poco::Int32 count)
	// Adds the documents {_id: i, number: i} for i from 0 below count, built with a Writer.
{
	Writer document;
	for (Poco::Int32 i = 0; i < count; ++i)
	{
		document.clear();
		const std::size_t start = document.beginDocument();
		document.appendInt32("_id", i);
		document.appendInt32("number", i);
		document.endDocument(start);
		request.addDocument(DocumentView(document.bytes()));
	}
}


[[nodiscard]] Poco::Int32 insertNumbers(Connection& connection, const std::string& collection, Poco::Int32 count)
	// Inserts the documents of addNumbers() into a new collection and returns n of the reply.
{
	dropDatabase(connection, RAW_DOCUMENTS_DB);
	Database db(RAW_DOCUMENTS_DB);
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage(collection);
	request->setCommandName(OpMsgMessage::CMD_INSERT);
	addNumbers(*request, count);
	OpMsgMessage response;
	connection.sendRequest(*request, response);
	if (!response.responseOk() || response.bodyView().exists("writeErrors"))
		throw Poco::RuntimeException("insert failed: " + response.body().toString());
	return response.bodyView().get<Poco::Int32>("n");
}


[[nodiscard]] std::size_t findCount(Connection& connection, const std::string& collection)
	// Returns the number of documents of the first batch of a find of all documents of collection.
{
	Database db(RAW_DOCUMENTS_DB);
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage(collection);
	request->setCommandName(OpMsgMessage::CMD_FIND);
	OpMsgMessage response;
	connection.sendRequest(*request, response);
	if (!response.responseOk())
		throw Poco::RuntimeException("find failed: " + response.body().toString());
	return response.documentViews().size();
}


[[nodiscard]] int readCursor(Connection& connection, OpMsgCursor& cursor)
	// Reads cursor to its end and returns the number of documents of all batches.
{
	int count = 0;
	do
	{
		const OpMsgMessage& batch = cursor.next(connection);
		if (!batch.responseOk())
			throw Poco::RuntimeException("reading the cursor failed: " + batch.body().toString());
		count += static_cast<int>(batch.documentViews().size());
	}
	while (cursor.cursorID() != 0);
	return count;
}


} // namespace


void MongoDBTest::testOpCmdRawInsert()
{
	assertEquals (NUMBER_COUNT, insertNumbers(*_mongo, "numbers"s, NUMBER_COUNT));
	assertEquals (NUMBER_COUNT, Database(RAW_DOCUMENTS_DB).count(*_mongo, "numbers"s));

	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);
}


void MongoDBTest::testOpCmdRawFindCursor()
{
	constexpr Poco::Int32 BATCH_SIZE = 100;
	assertEquals (NUMBER_COUNT, insertNumbers(*_mongo, "numbers"s, NUMBER_COUNT));

	OpMsgCursor cursor(RAW_DOCUMENTS_DB, "numbers"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	cursor.setBatchSize(BATCH_SIZE);
	Writer& body = cursor.query().bodyWriter();
	const std::size_t sort = body.beginDocument("sort");
	body.appendInt32("_id", 1);
	body.endDocument(sort);

	Poco::Int32 next = 0;
	int batches = 0;
	do
	{
		const OpMsgMessage& batch = cursor.next(*_mongo);
		assertTrue (batch.responseOk());
		for (const DocumentView& document: batch.documentViews())
		{
			assertEquals (next, document.get<Poco::Int32>("_id"));
			++next;
		}
		++batches;
	}
	while (cursor.cursorID() != 0);
	assertEquals (NUMBER_COUNT, next);
	assertTrue (batches >= NUMBER_COUNT / BATCH_SIZE);

	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);
}


void MongoDBTest::testOpCmdCursorStableAPI()
{
	assertEquals (5, insertNumbers(*_mongo, "numbers"s, 5));

	OpMsgCursor cursor(RAW_DOCUMENTS_DB, "numbers"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	cursor.query().body().add("apiVersion"s, "1"s);
	cursor.setBatchSize(2);
	assertEquals (5, readCursor(*_mongo, cursor));

	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);
}


void MongoDBTest::testOpCmdCursorSession()
{
	assertEquals (5, insertNumbers(*_mongo, "numbers"s, 5));

	OpMsgCursor cursor(RAW_DOCUMENTS_DB, "numbers"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	cursor.query().body().addNewDocument("lsid"s).add("id"s,
		Binary::Ptr(new Binary(Poco::UUIDGenerator::defaultGenerator().createRandom())));
	cursor.setBatchSize(2);
	assertEquals (5, readCursor(*_mongo, cursor));

	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);
}


void MongoDBTest::testOpCmdCursorListCollections()
{
	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);
	Database db(RAW_DOCUMENTS_DB);
	for (const std::string& collection: {"first"s, "second"s, "third"s})
	{
		Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage(collection);
		request->setCommandName(OpMsgMessage::CMD_CREATE);
		OpMsgMessage response;
		_mongo->sendRequest(*request, response);
		assertTrue (response.responseOk());
	}

	// The command names no collection; its cursor belongs to a namespace of the server.
	OpMsgCursor cursor(RAW_DOCUMENTS_DB, ""s);
	cursor.query().setCommandName(OpMsgMessage::CMD_LIST_COLLECTIONS);
	cursor.query().body().addNewDocument("cursor"s).add("batchSize"s, 1);
	cursor.setBatchSize(1);
	assertEquals (3, readCursor(*_mongo, cursor));

	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);
}


void MongoDBTest::testOpCmdRawAggregateOut()
{
	assertEquals (NUMBER_COUNT, insertNumbers(*_mongo, "numbers"s, NUMBER_COUNT));

	Writer elements;
	const std::size_t start = elements.beginDocument();
	const std::size_t pipeline = elements.beginArray("pipeline");
	ArrayIndex index;
	const std::size_t matchStage = elements.beginDocument(index.name());
	const std::size_t match = elements.beginDocument("$match");
	const std::size_t number = elements.beginDocument("number");
	elements.appendInt32("$lt", NUMBER_COUNT / 2);
	elements.endDocument(number);
	elements.endDocument(match);
	elements.endDocument(matchStage);
	index.next();
	const std::size_t outStage = elements.beginDocument(index.name());
	elements.appendString("$out", "selected");
	elements.endDocument(outStage);
	elements.endDocument(pipeline);
	const std::size_t cursor = elements.beginDocument("cursor");
	elements.endDocument(cursor);
	elements.endDocument(start);

	Database db(RAW_DOCUMENTS_DB);
	Poco::SharedPtr<OpMsgMessage> aggregate = db.createOpMsgMessage("numbers"s);
	aggregate->setCommandName(OpMsgMessage::CMD_AGGREGATE);
	aggregate->appendBody(DocumentView(elements.bytes()));
	OpMsgMessage response;
	_mongo->sendRequest(*aggregate, response);
	assertTrue (response.responseOk());
	assertTrue (response.documentViews().empty());

	assertEquals (NUMBER_COUNT / 2, db.count(*_mongo, "selected"s));

	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);
}


void MongoDBTest::testOpCmdRawUnacknowledgedInsert()
{
	// Fewer documents than the first batch of a find holds by default.
	constexpr Poco::Int32 INSERT_COUNT = 10;
	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);

	Database db(RAW_DOCUMENTS_DB);
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("numbers"s);
	request->setCommandName(OpMsgMessage::CMD_INSERT);
	request->setAcknowledgedRequest(false);
	addNumbers(*request, INSERT_COUNT);
	_mongo->sendRequest(*request);

	// The server executes the requests of a connection in order, so the find sees the insert.
	assertEquals (INSERT_COUNT, findCount(*_mongo, "numbers"s));

	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);
}


void MongoDBTest::testOpCmdRawUnacknowledgedCreateIndexes()
{
	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);

	Database db(RAW_DOCUMENTS_DB);
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("numbers"s);
	request->setCommandName(OpMsgMessage::CMD_CREATE_INDEXES);
	request->setAcknowledgedRequest(false);
	Document::Ptr index = new Document;
	index->addNewDocument("key"s).add("value"s, 1);
	index->add("name"s, "value_1"s);
	request->body().addNewArray("indexes"s).add(index);
	_mongo->sendRequest(*request);

	// The reply is that of listIndexes: createIndexes sends none.
	request->setCommandName(OpMsgMessage::CMD_LIST_INDEXES);
	OpMsgMessage response;
	_mongo->sendRequest(*request, response);
	assertTrue(response.responseOk());
	assertEquals (2, response.documentViews().size());

	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);
}


void MongoDBTest::testOpCmdInsertDocumentSources()
{
	Poco::DynamicStruct sorted;
	sorted["name"] = "washer"s;
	sorted["_id"] = 3;
	Poco::OrderedDynamicStruct ordered;
	ordered["name"] = "screw"s;
	ordered["_id"] = 4;
	const std::string pinBytes = serialize(partDocument(5, "pin"s));

	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);
	Database db(RAW_DOCUMENTS_DB);
	Poco::SharedPtr<OpMsgMessage> insert = db.createOpMsgMessage("parts"s);
	insert->setCommandName(OpMsgMessage::CMD_INSERT);
	insert->addDocument(R"({"_id": 1, "name": ?})"_bson("bolt"));
	insert->addDocument(Part{2, "nut"s});
	insert->addDocument(sorted);
	insert->addDocument(ordered);
	insert->addDocument(view(pinBytes));
	insert->addDocument(partDocument(6, "rivet"s));
	insert->addDocuments(serialize(partDocument(7, "clip"s)) + serialize(partDocument(8, "spring"s)));
	OpMsgMessage response;
	_mongo->sendRequest(*insert, response);
	assertTrue(response.responseOk());
	assertFalse(response.bodyView().exists("writeErrors"));
	assertEquals (8, response.bodyView().get<Poco::Int32>("n"));

	Poco::SharedPtr<OpMsgMessage> find = db.createOpMsgMessage("parts"s);
	find->setCommandName(OpMsgMessage::CMD_FIND);
	find->appendBody(R"({"sort": {"_id": 1}})"_bson);
	_mongo->sendRequest(*find, response);
	assertTrue(response.responseOk());
	const std::array names {"bolt"s, "nut"s, "washer"s, "screw"s, "pin"s, "rivet"s, "clip"s, "spring"s};
	const std::span<const DocumentView> found = response.documentViews();
	assertEquals (names.size(), found.size());
	for (std::size_t i = 0; i < names.size(); ++i)
	{
		assertEquals (static_cast<Poco::Int32>(i + 1), found[i].get<Poco::Int32>("_id"));
		assertEquals (names[i], found[i].get<std::string>("name"));
	}

	dropDatabase(*_mongo, RAW_DOCUMENTS_DB);
}
