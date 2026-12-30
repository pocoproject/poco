//
// SQLToMongo.cpp
//
// This sample demonstrates basic MongoDB operations using the Poco::MongoDB library
// with the OP_MSG wire protocol. Each function shows how to translate common SQL
// operations to MongoDB commands.
//
// The examples use a "players" collection to demonstrate:
// - INSERT operations (inserting documents)
// - SELECT operations (querying with filters, projections, sorting, limits)
// - UPDATE operations (modifying documents)
// - DELETE operations (removing documents)
// - Creating indexes
// - Distinct queries and aggregations
//
// The inserted documents and the aggregation are written as _bson literals, the other
// commands with the Document class. Both are current interfaces of the library.
//
// The program drops the collection "players" of the database "poco-samples" at the start.
//
// Copyright (c) 2013-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/Database.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/MongoDB/OpMsgCursor.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/BSON/Encode.h"
#include "Poco/Exception.h"
#include <iostream>
#include <string>
#include <tuple>
#include <vector>


using namespace Poco::BSON::Literals;


const std::string DATABASE = "poco-samples";
const std::string COLLECTION = "players";


// The server reports an error in the reply, and sendRequest() does not throw for it.
void checkReply(const Poco::MongoDB::OpMsgMessage& response)
{
	const Poco::BSON::DocumentView body = response.bodyView();
	if (!response.responseOk() || body.exists("writeErrors") || body.exists("writeConcernError"))
		throw Poco::RuntimeException("MongoDB command failed", response.body().toString());
}


// SQL: DROP TABLE IF EXISTS players
// MongoDB: db.players.drop()
//
// Removes the documents of an earlier run.
void dropCollection(Poco::MongoDB::Connection& connection)
{
	// Servers before MongoDB 7.0 report this error if the collection does not exist
	constexpr int NAMESPACE_NOT_FOUND = 26;

	Poco::MongoDB::Database db(DATABASE);
	Poco::SharedPtr<Poco::MongoDB::OpMsgMessage> request = db.createOpMsgMessage(COLLECTION);
	request->setCommandName(Poco::MongoDB::OpMsgMessage::CMD_DROP);

	Poco::MongoDB::OpMsgMessage response;
	connection.sendRequest(*request, response);
	if (!response.body().exists("code") || response.body().getInteger("code") != NAMESPACE_NOT_FOUND)
	{
		checkReply(response);
	}
	std::cout << "Dropped the collection " << COLLECTION << " of an earlier run, if there was one" << std::endl;
	std::cout << std::endl;
}


// SQL: INSERT INTO players VALUES ("Valdes", "Victor", 1982), ...
// MongoDB: db.players.insertMany([{...}, {...}])
//
// This sample demonstrates inserting multiple documents at once.
void sample1(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 1: INSERT multiple documents ***" << std::endl;

	Poco::MongoDB::Database db(DATABASE);
	Poco::SharedPtr<Poco::MongoDB::OpMsgMessage> request = db.createOpMsgMessage(COLLECTION);
	request->setCommandName(Poco::MongoDB::OpMsgMessage::CMD_INSERT);

	// Add one document for each player
	struct Player
	{
		const char* lastname;
		const char* firstname;
		int birthyear;
	};
	const std::vector<Player> players{
		{"Valdes", "Victor", 1982},
		{"Alves", "Daniel", 1983},
		{"Bartra", "Marc", 1991},
		{"Alba", "Jordi", 1989},
		{"Montoya", "Martin", 1991},
		{"Abidal", "Eric", 1979},
		{"Fontas", "Andreu", 1989},
		{"Messi", "Lionel", 1987},
		{"Puyol", "Carles", 1978},
		{"Piqu\xC3\xA9", "Gerard", 1987},
		{"Muniesa", "Marc", 1992},
		{"Fabr\xC3\xA9gas", "Cesc", 1987},
		{"Hernandez", "Xavi", 1980},
		{"Iniesta", "Andres", 1984},
		{"Alcantara", "Thiago", 1991},
		{"Dos Santos", "Jonathan", 1990},
		{"Mascherano", "Javier", 1984},
		{"Busquets", "Sergio", 1988},
		{"Adriano", "", 1984},
		{"Song", "Alex", 1987},
		{"Villa", "David", 1981},
		{"Sanchez", "Alexis", 1988},
		{"Pedro", "", 1987},
		{"Cuenca", "Isaac", 1991},
		{"Tello", "Cristian", 1991}
	};
	for (const Player& player: players)
	{
		request->addDocument(R"({"lastname": ?, "firstname": ?, "birthyear": ?})"_bson(
			player.lastname, player.firstname, player.birthyear));
	}

	std::cout << "Inserting " << request->documentCount() << " player documents..." << std::endl;

	Poco::MongoDB::OpMsgMessage response;
	connection.sendRequest(*request, response);
	checkReply(response);

	std::cout << "Successfully inserted " << request->documentCount() << " documents" << std::endl;
	std::cout << std::endl;
}


// SQL: SELECT lastname, birthyear FROM players
// MongoDB: db.players.find({}, {lastname: 1, birthyear: 1})
//
// This sample demonstrates projection (selecting specific fields).
void sample2(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 2: SELECT with projection (specific fields) ***" << std::endl;

	Poco::MongoDB::OpMsgCursor cursor(DATABASE, COLLECTION);
	cursor.query().setCommandName(Poco::MongoDB::OpMsgMessage::CMD_FIND);
	// Selecting fields is done by adding a projection document
	cursor.query().body().addNewDocument("projection")
		.add("lastname", 1)
		.add("birthyear", 1);

	do
	{
		const Poco::MongoDB::OpMsgMessage& response = cursor.next(connection);
		checkReply(response);

		for (const auto& doc : response.responseDocuments())
		{
			std::cout << doc->get<std::string>("lastname") << " (" << doc->get<int>("birthyear") << ')' << std::endl;
		}
	}
	while (cursor.cursorID() != 0);
	std::cout << std::endl;
}


// SQL: SELECT * FROM players
// MongoDB: db.players.find({})
//
// This sample demonstrates querying all fields from all documents.
void sample3(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 3: SELECT * (all fields) ***" << std::endl;

	Poco::MongoDB::OpMsgCursor cursor(DATABASE, COLLECTION);
	cursor.query().setCommandName(Poco::MongoDB::OpMsgMessage::CMD_FIND);

	do
	{
		const Poco::MongoDB::OpMsgMessage& response = cursor.next(connection);
		checkReply(response);

		for (const auto& doc : response.responseDocuments())
		{
			std::cout << doc->get<std::string>("lastname") << ' ' << doc->get<std::string>("firstname") << " (" << doc->get<int>("birthyear") << ')' << std::endl;
		}
	}
	while (cursor.cursorID() != 0);
	std::cout << std::endl;
}


// SQL: SELECT * FROM players WHERE birthyear = 1978
// MongoDB: db.players.find({birthyear: 1978})
//
// This sample demonstrates filtering with a WHERE clause (exact match).
void sample4(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 4: SELECT with WHERE clause (filter) ***" << std::endl;

	Poco::MongoDB::OpMsgCursor cursor(DATABASE, COLLECTION);
	cursor.query().setCommandName(Poco::MongoDB::OpMsgMessage::CMD_FIND);
	cursor.query().body().addNewDocument("filter").add("birthyear", 1978);

	do
	{
		const Poco::MongoDB::OpMsgMessage& response = cursor.next(connection);
		checkReply(response);

		for (const auto& doc : response.responseDocuments())
		{
			std::cout << doc->get<std::string>("lastname") << ' ' << doc->get<std::string>("firstname") << " (" << doc->get<int>("birthyear") << ')' << std::endl;
		}
	}
	while (cursor.cursorID() != 0);
	std::cout << std::endl;
}


// SQL: SELECT * FROM players WHERE birthyear = 1987 ORDER BY lastname
// MongoDB: db.players.find({birthyear: 1987}).sort({lastname: 1})
//
// This sample demonstrates sorting results with ORDER BY.
void sample5(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 5: SELECT with ORDER BY (sorting) ***" << std::endl;

	Poco::MongoDB::OpMsgCursor cursor(DATABASE, COLLECTION);
	cursor.query().setCommandName(Poco::MongoDB::OpMsgMessage::CMD_FIND);
	cursor.query().body().addNewDocument("filter").add("birthyear", 1987);
	cursor.query().body().addNewDocument("sort").add("lastname", 1);

	do
	{
		const Poco::MongoDB::OpMsgMessage& response = cursor.next(connection);
		checkReply(response);

		for (const auto& doc : response.responseDocuments())
		{
			std::cout << doc->get<std::string>("lastname") << ' ' << doc->get<std::string>("firstname") << " (" << doc->get<int>("birthyear") << ')' << std::endl;
		}
	}
	while (cursor.cursorID() != 0);
	std::cout << std::endl;
}


// SQL: SELECT * FROM players WHERE birthyear > 1969 AND birthyear <= 1980
// MongoDB: db.players.find({birthyear: {$gt: 1969, $lte: 1980}})
//
// This sample demonstrates range queries with comparison operators.
void sample6(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 6: SELECT with range query ($gt, $lte) ***" << std::endl;

	Poco::MongoDB::OpMsgCursor cursor(DATABASE, COLLECTION);
	cursor.query().setCommandName(Poco::MongoDB::OpMsgMessage::CMD_FIND);
	cursor.query().body().addNewDocument("filter")
		.addNewDocument("birthyear")
			.add("$gt", 1969)
			.add("$lte", 1980);

	do
	{
		const Poco::MongoDB::OpMsgMessage& response = cursor.next(connection);
		checkReply(response);

		for (const auto& doc : response.responseDocuments())
		{
			std::cout << doc->get<std::string>("lastname") << ' ' << doc->get<std::string>("firstname") << " (" << doc->get<int>("birthyear") << ')' << std::endl;
		}
	}
	while (cursor.cursorID() != 0);
	std::cout << std::endl;
}


// SQL: CREATE INDEX playername ON players(lastname)
// MongoDB: db.players.createIndex({lastname: 1})
//
// This sample demonstrates creating an index on a collection.
void sample7(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 7: CREATE INDEX ***" << std::endl;

	Poco::MongoDB::Database db(DATABASE);

	// Create index on lastname field (ascending: true)
	Poco::MongoDB::Database::IndexedFields indexedFields;
	indexedFields.push_back(std::make_tuple("lastname", true));  // true = ascending

	Poco::MongoDB::Document::Ptr resultDoc = db.createIndex(
		connection,
		COLLECTION,          // collection name
		indexedFields,       // fields to index
		"lastname_idx"       // index name
	);

	if (resultDoc->getInteger("ok") == 0)
	{
		throw Poco::RuntimeException("Cannot create the index", resultDoc->toString());
	}

	std::cout << "Index created: " << resultDoc->toString(2) << std::endl;
	std::cout << std::endl;
}


// SQL: SELECT * FROM players LIMIT 10 OFFSET 20
// MongoDB: db.players.find({}).skip(20).limit(10)
//
// This sample demonstrates pagination with LIMIT and SKIP.
void sample8(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 8: SELECT with LIMIT and SKIP (pagination) ***" << std::endl;

	Poco::MongoDB::OpMsgCursor cursor(DATABASE, COLLECTION);
	cursor.query().setCommandName(Poco::MongoDB::OpMsgMessage::CMD_FIND);
	cursor.query().body()
		.add("limit", 10)
		.add("skip", 20);

	do
	{
		const Poco::MongoDB::OpMsgMessage& response = cursor.next(connection);
		checkReply(response);

		for (const auto& doc : response.responseDocuments())
		{
			std::cout << doc->get<std::string>("lastname") << ' ' << doc->get<std::string>("firstname") << " (" << doc->get<int>("birthyear") << ')' << std::endl;
		}
	}
	while (cursor.cursorID() != 0);
	std::cout << std::endl;
}


// SQL: SELECT * FROM players LIMIT 1
// MongoDB: db.players.findOne({})
//
// This sample demonstrates fetching a single document.
void sample9(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 9: SELECT LIMIT 1 (single document) ***" << std::endl;

	Poco::MongoDB::Database db(DATABASE);
	Poco::SharedPtr<Poco::MongoDB::OpMsgMessage> request = db.createOpMsgMessage(COLLECTION);
	request->setCommandName(Poco::MongoDB::OpMsgMessage::CMD_FIND);
	request->body().add("limit", 1);

	Poco::MongoDB::OpMsgMessage response;
	connection.sendRequest(*request, response);
	checkReply(response);

	if (!response.responseDocuments().empty())
	{
		std::cout << "First document:" << std::endl;
		std::cout << response.responseDocuments()[0]->toString(2) << std::endl;
	}
	std::cout << std::endl;
}


// SQL: SELECT DISTINCT birthyear FROM players WHERE birthyear > 1980
// MongoDB: db.players.distinct("birthyear", {birthyear: {$gt: 1980}})
//
// This sample demonstrates the distinct command with a filter.
void sample10(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 10: SELECT DISTINCT with WHERE ***" << std::endl;

	Poco::MongoDB::Database db(DATABASE);
	Poco::SharedPtr<Poco::MongoDB::OpMsgMessage> request = db.createOpMsgMessage(COLLECTION);
	request->setCommandName(Poco::MongoDB::OpMsgMessage::CMD_DISTINCT);
	request->body()
		.add("key", "birthyear")
		.addNewDocument("query")
			.addNewDocument("birthyear")
				.add("$gt", 1980);

	Poco::MongoDB::OpMsgMessage response;
	connection.sendRequest(*request, response);
	checkReply(response);

	Poco::MongoDB::Array::Ptr values = response.body().get<Poco::MongoDB::Array::Ptr>("values");
	std::cout << "Distinct birthyears (> 1980): ";
	for (std::size_t i = 0; i < values->size(); ++i)
	{
		if (i > 0) std::cout << ", ";
		std::cout << values->get<int>(i);
	}
	std::cout << std::endl;
	std::cout << std::endl;
}


// SQL: SELECT COUNT(*) FROM players WHERE birthyear > 1980
// MongoDB: db.players.countDocuments({birthyear: {$gt: 1980}})
//
// This sample demonstrates an aggregation with the stages $match and $count.
void sample11(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 11: SELECT COUNT with WHERE ***" << std::endl;

	Poco::MongoDB::Database db(DATABASE);
	Poco::SharedPtr<Poco::MongoDB::OpMsgMessage> request = db.createOpMsgMessage(COLLECTION);
	request->setCommandName(Poco::MongoDB::OpMsgMessage::CMD_AGGREGATE);
	request->appendBody(R"({
		"pipeline": [{"$match": {"birthyear": {"$gt": ?}}}, {"$count": "players"}],
		"cursor": {}
	})"_bson(1980));

	Poco::MongoDB::OpMsgMessage response;
	connection.sendRequest(*request, response);
	checkReply(response);

	// The reply has no document if no document matches
	const Poco::MongoDB::Document::Vector& results = response.responseDocuments();
	const Poco::Int64 count = results.empty() ? 0 : results[0]->getInteger("players");
	std::cout << "Count of players born after 1980: " << count << std::endl;
	std::cout << std::endl;
}


// SQL: UPDATE players SET birthyear = birthyear + 1 WHERE firstname = 'Victor'
// MongoDB: db.players.updateMany({firstname: "Victor"}, {$inc: {birthyear: 1}})
//
// This sample demonstrates the update command with the $inc operator.
void sample12(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 12: UPDATE with increment operator ***" << std::endl;

	Poco::MongoDB::Database db(DATABASE);
	Poco::SharedPtr<Poco::MongoDB::OpMsgMessage> request = db.createOpMsgMessage(COLLECTION);
	request->setCommandName(Poco::MongoDB::OpMsgMessage::CMD_UPDATE);

	Poco::MongoDB::Document update;
	update.addNewDocument("q").add("firstname", "Victor");
	update.addNewDocument("u").addNewDocument("$inc").add("birthyear", 1);
	update.add("multi", true);  // true = update all matching
	request->addDocument(update);

	Poco::MongoDB::OpMsgMessage response;
	connection.sendRequest(*request, response);
	checkReply(response);

	std::cout << "Update response: " << response.body().toString(2) << std::endl;
	std::cout << std::endl;
}


// SQL: DELETE FROM players WHERE firstname = 'Victor'
// MongoDB: db.players.deleteMany({firstname: "Victor"})
//
// This sample demonstrates the delete command.
void sample13(Poco::MongoDB::Connection& connection)
{
	std::cout << "*** SAMPLE 13: DELETE ***" << std::endl;

	Poco::MongoDB::Database db(DATABASE);
	Poco::SharedPtr<Poco::MongoDB::OpMsgMessage> request = db.createOpMsgMessage(COLLECTION);
	request->setCommandName(Poco::MongoDB::OpMsgMessage::CMD_DELETE);

	Poco::MongoDB::Document del;
	del.addNewDocument("q").add("firstname", "Victor");
	del.add("limit", 0);  // 0 = delete all matching
	request->addDocument(del);

	Poco::MongoDB::OpMsgMessage response;
	connection.sendRequest(*request, response);
	checkReply(response);

	std::cout << "Delete response: " << response.body().toString(2) << std::endl;
	std::cout << std::endl;
}


int main(int argc, char** argv)
{
	try
	{
		// Connect to MongoDB server
		// For replica set connections, see the ReplicaSet samples
		Poco::MongoDB::Connection connection("localhost", 27017);

		std::cout << "==================================================" << std::endl;
		std::cout << "Poco::MongoDB SQL to MongoDB Examples" << std::endl;
		std::cout << "==================================================" << std::endl;
		std::cout << std::endl;
		std::cout << "This sample demonstrates how to translate SQL" << std::endl;
		std::cout << "operations to MongoDB using the OP_MSG protocol." << std::endl;
		std::cout << std::endl;
		std::cout << "Connected to: localhost:27017" << std::endl;
		std::cout << "Database: " << DATABASE << std::endl;
		std::cout << "Collection: " << COLLECTION << std::endl;
		std::cout << std::endl;

		dropCollection(connection);

		sample1(connection);   // INSERT multiple documents
		sample2(connection);   // SELECT with projection (specific fields)
		sample3(connection);   // SELECT * (all fields)
		sample4(connection);   // SELECT with WHERE clause (filter)
		sample5(connection);   // SELECT with ORDER BY (sorting)
		sample6(connection);   // SELECT with range query ($gt, $lte)
		sample7(connection);   // CREATE INDEX
		sample8(connection);   // SELECT with LIMIT and SKIP (pagination)
		sample9(connection);   // SELECT LIMIT 1 (single document)
		sample10(connection);  // SELECT DISTINCT with WHERE
		sample11(connection);  // SELECT COUNT with WHERE
		sample12(connection);  // UPDATE with increment operator
		sample13(connection);  // DELETE

		std::cout << std::endl;
		std::cout << "==================================================" << std::endl;
		std::cout << "All samples completed successfully!" << std::endl;
		std::cout << "==================================================" << std::endl;
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << "ERROR: " << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
