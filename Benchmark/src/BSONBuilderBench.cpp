//
// BSONBuilderBench.cpp
//
// Benchmarks of BSON literals, in-place callables and extract() against hand-written Poco::BSON::Writer calls
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include <benchmark/benchmark.h>
#include "BSONBenchData.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Extract.h"
#include "Poco/BSON/Fields.h"
#include "Poco/BSON/Literal.h"
#include "Poco/BSON/Writer.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/BinaryReader.h"
#include "Poco/MemoryStream.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>


using BSONBench::setBytesProcessed;
using Poco::BSON::ArrayIndex;
using Poco::BSON::Binary;
using Poco::BSON::DocumentView;
using Poco::BSON::SubArray;
using Poco::BSON::SubDocument;
using Poco::BSON::Writer;
using Poco::BSON::writeDocument;
using Poco::BSON::except;
using Poco::BSON::extract;
using Poco::BSON::filtered;
using Poco::BSON::when;
using Poco::MongoDB::Array;
using Poco::MongoDB::Document;
using Poco::MongoDB::NullValue;
using namespace Poco::BSON::Literals;


namespace {


//
// The queries: MongoDB commands and documents that an application writes in code
//


struct FindBody
	// The body of a find command.
{
	[[nodiscard]] static std::string benchmarkName();

	Poco::UUID containerId = BSONBench::uuidAt(1);
	Poco::Int32 limit = 2000;
};


struct UpdateStatement
	// An update statement of an update command.
{
	[[nodiscard]] static std::string benchmarkName();

	Poco::UUID id = BSONBench::uuidAt(2);
	std::string name = BSONBench::stringAt(2, 24);
	Poco::Int64 size = 5000000123;
	std::string owner = BSONBench::stringAt(3, 16);
};


struct AggregatePipeline
	// An aggregate command that looks up the binary metadata of objects without valid copies.
{
	[[nodiscard]] static std::string benchmarkName();

	bool onlyMissingCopies = true;
		// The run-time condition of the pipeline stage that matches the copies.
};


struct InsertObject
	// A document of an insert command.
{
	[[nodiscard]] static std::string benchmarkName();

	Poco::UUID id = BSONBench::uuidAt(3);
	Poco::UUID containerId = BSONBench::uuidAt(1);
	Poco::Timestamp created = BSONBench::timestampAt(3);
	std::string name = BSONBench::stringAt(4, 24);
	Poco::Int64 size = 6000000456;
	Poco::Int32 partNumber = 7;
	std::string checksum = BSONBench::stringAt(5, 64);
	std::string owner = BSONBench::stringAt(6, 16);
	std::string group = BSONBench::stringAt(7, 16);
	std::string processingState = BSONBench::stringAt(8, 12);
	Poco::Int32 attempts = 0;
};


struct CommonTypes
	// A document of an insert command with a fixed shape, which holds the BSON types that every library writes.
{
	[[nodiscard]] static std::string benchmarkName();

	static constexpr std::size_t PAYLOAD_SIZE = 32;

	Poco::UUID id = BSONBench::uuidAt(4);
	std::string name = "sensor-17";
	bool active = true;
	Poco::Int32 count = 42;
	Poco::Int64 total = 5000000123;
	double ratio = 0.75;
	Poco::Int32 rack = 7;
	Poco::Int64 slot = 5000000124;
	std::array<unsigned char, PAYLOAD_SIZE> payload = {
		0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF,
		0x0F, 0x1E, 0x2D, 0x3C, 0x4B, 0x5A, 0x69, 0x78, 0x87, 0x96, 0xA5, 0xB4, 0xC3, 0xD2, 0xE1, 0xF0};
};


template <std::size_t COUNT>
struct DeleteIn
	// A delete statement for COUNT objects by their ids.
{
	DeleteIn();

	[[nodiscard]] static std::string benchmarkName();

	std::vector<Poco::UUID> ids;
};


std::string FindBody::benchmarkName()
{
	return "FindBody";
}


std::string UpdateStatement::benchmarkName()
{
	return "UpdateStatement";
}


std::string AggregatePipeline::benchmarkName()
{
	return "AggregatePipeline";
}


std::string InsertObject::benchmarkName()
{
	return "InsertObject";
}


std::string CommonTypes::benchmarkName()
{
	return "CommonTypes";
}


template <std::size_t COUNT>
DeleteIn<COUNT>::DeleteIn()
{
	ids.reserve(COUNT);
	for (std::size_t i = 0; i < COUNT; ++i)
		ids.push_back(BSONBench::uuidAt(static_cast<int>(i)));
}


template <std::size_t COUNT>
std::string DeleteIn<COUNT>::benchmarkName()
{
	return "DeleteIn" + std::to_string(COUNT);
}


//
// Every query is written in up to six ways, which produce the same bytes; the update statement
// also with a reused view (writeWithReusedView()):
//   buildDocument():          a Poco::MongoDB::Document, serialized with BSONBench::encode()
//   writeWithCalls():         the calls of Writer
//   writeWithLiteral():       writeDocument() of a literal into a Writer
//   writeWithConditions():    writeDocument() of a literal with when() placeholders, where the document has
//                             run-time conditions
//   writeWithSubArray():      writeDocument() of a literal with an in-place array, for the queries with a long array
//   writeWithCallable():      writeDocument() of an in-place callable, where the document has run-time conditions
//


// FindBody


Document::Ptr buildDocument(const FindBody& query)
{
	Document::Ptr pDocument = new Document();
	pDocument->add("find", "Object");
	pDocument->addNewDocument("filter").addNewDocument("internal.container_id").add("$gt", Binary::Ptr(new Binary(query.containerId)));
	pDocument->addNewDocument("projection")
		.add("consistency", 1).add("internal", 1).add("static", 1).add("rev", 1).add("domain", 1).add("processing", 1);
	pDocument->addNewDocument("sort").add("internal.container_id", 1);
	pDocument->add("limit", query.limit);
	pDocument->add("$db", "tenant");
	return pDocument;
}


void writeWithCalls(Writer& writer, const FindBody& query)
{
	const std::size_t start = writer.beginDocument();
	writer.appendString("find", "Object");
	const std::size_t filter = writer.beginDocument("filter");
	const std::size_t containerId = writer.beginDocument("internal.container_id");
	writer.appendUUID("$gt", query.containerId);
	writer.endDocument(containerId);
	writer.endDocument(filter);
	const std::size_t projection = writer.beginDocument("projection");
	writer.appendInt32("consistency", 1);
	writer.appendInt32("internal", 1);
	writer.appendInt32("static", 1);
	writer.appendInt32("rev", 1);
	writer.appendInt32("domain", 1);
	writer.appendInt32("processing", 1);
	writer.endDocument(projection);
	const std::size_t sort = writer.beginDocument("sort");
	writer.appendInt32("internal.container_id", 1);
	writer.endDocument(sort);
	writer.appendInt32("limit", query.limit);
	writer.appendString("$db", "tenant");
	writer.endDocument(start);
}


void writeWithLiteral(Writer& writer, const FindBody& query)
{
	writeDocument(writer, R"({"find": "Object", "filter": {"internal.container_id": {"$gt": ?}},
		"projection": {"consistency": 1, "internal": 1, "static": 1, "rev": 1, "domain": 1, "processing": 1},
		"sort": {"internal.container_id": 1}, "limit": ?, "$db": "tenant"})"_bson(query.containerId, query.limit));
}


void writeWithConditions(Writer& writer, const FindBody& query)
{
	writeDocument(writer, R"({"find": "Object", "filter": {"internal.container_id": {"$gt": ?}},
		"projection": {"consistency": 1, "internal": 1, "static": 1, "rev": 1, "domain": 1, "processing": 1},
		"sort": {"internal.container_id": 1}, "limit": ?, "$db": "tenant"})"_bson(query.containerId, when(query.limit > 0, query.limit)));
}


void writeWithCallable(Writer& writer, const FindBody& query)
{
	writeDocument(writer, [&query](SubDocument& command)
	{
		command.add("find", "Object")
			.add("filter", R"({"internal.container_id": {"$gt": ?}})"_bson(query.containerId))
			.add("projection", R"({"consistency": 1, "internal": 1, "static": 1, "rev": 1, "domain": 1, "processing": 1})"_bson)
			.add("sort", R"({"internal.container_id": 1})"_bson);
		if (query.limit > 0)
			command.add("limit", query.limit);
		command.add("$db", "tenant");
	});
}


// UpdateStatement


Document::Ptr buildDocument(const UpdateStatement& query)
{
	Document::Ptr pDocument = new Document();
	pDocument->addNewDocument("q").add("_id", Binary::Ptr(new Binary(query.id)));
	Document& set = pDocument->addNewDocument("u").addNewDocument("$set");
	set.add("static.name", query.name).add("static.size", query.size).add("domain.owner", query.owner);
	set.add("processing.state", "ready").add("rev", 5);
	pDocument->add("upsert", false);
	return pDocument;
}


void writeWithCalls(Writer& writer, const UpdateStatement& query)
{
	const std::size_t start = writer.beginDocument();
	const std::size_t q = writer.beginDocument("q");
	writer.appendUUID("_id", query.id);
	writer.endDocument(q);
	const std::size_t u = writer.beginDocument("u");
	const std::size_t set = writer.beginDocument("$set");
	writer.appendString("static.name", query.name);
	writer.appendInt64("static.size", query.size);
	writer.appendString("domain.owner", query.owner);
	writer.appendString("processing.state", "ready");
	writer.appendInt32("rev", 5);
	writer.endDocument(set);
	writer.endDocument(u);
	writer.appendBool("upsert", false);
	writer.endDocument(start);
}


void writeWithLiteral(Writer& writer, const UpdateStatement& query)
{
	writeDocument(writer, R"({"q": {"_id": ?},
		"u": {"$set": {"static.name": ?, "static.size": ?, "domain.owner": ?, "processing.state": "ready", "rev": 5}},
		"upsert": false})"_bson(query.id, query.name, query.size, query.owner));
}


void writeWithConditions(Writer& writer, const UpdateStatement& query)
{
	writeDocument(writer, R"({"q": {"_id": ?},
		"u": {"$set": {"static.name": ?, "static.size": ?, "domain.owner": ?, "processing.state": "ready", "rev": 5}},
		"upsert": false})"_bson(query.id, query.name, query.size, when(!query.owner.empty(), query.owner)));
}


void writeSet(SubDocument& set, const UpdateStatement& query)
{
	set.add("static.name", query.name).add("static.size", query.size);
	if (!query.owner.empty())
		set.add("domain.owner", query.owner);
	set.add("processing.state", "ready").add("rev", 5);
}


void writeWithCallable(Writer& writer, const UpdateStatement& query)
{
	writeDocument(writer, [&query](SubDocument& command)
	{
		command.add("q", R"({"_id": ?})"_bson(query.id))
			.add("u", R"({"$set": ?})"_bson([&query](SubDocument& set) { writeSet(set, query); }))
			.add("upsert", false);
	});
}


void writeWithReusedView(Writer& writer, const UpdateStatement& query, DocumentView set)
	// Writes the statement with set, the $set document written before.
{
	writeDocument(writer, [&query, set](SubDocument& command)
	{
		command.add("q", R"({"_id": ?})"_bson(query.id)).add("u", R"({"$set": ?})"_bson(set)).add("upsert", false);
	});
}


// AggregatePipeline


Document::Ptr buildDocument(const AggregatePipeline& query)
{
	const auto singleMember = [](const std::string& name, const auto& value)
	{
		Document::Ptr pDocument = new Document();
		pDocument->add(name, value);
		return pDocument;
	};

	Array::Ptr pStates = new Array();
	pStates->add("new");
	pStates->add("pending");
	pStates->add("failed");
	Document::Ptr pStateFilter = new Document();
	pStateFilter->add("internal.container_id", Binary::Ptr(new Binary(Poco::UUID::null())));
	pStateFilter->add("internal.state", singleMember("$in", pStates));

	Document::Ptr pLookup = new Document();
	pLookup->add("from", "BinaryMetadata").add("localField", "_id").add("foreignField", "_id").add("as", "binary_meta");

	Document::Ptr pDocument = new Document();
	pDocument->add("aggregate", "Object");
	Array& pipeline = pDocument->addNewArray("pipeline");
	pipeline.add(singleMember("$match", pStateFilter));
	pipeline.add(singleMember("$lookup", pLookup));
	if (query.onlyMissingCopies)
	{
		Array::Ptr pNoCopies = new Array();
		pNoCopies->add(singleMember("copies", singleMember("$exists", false)));
		pNoCopies->add(singleMember("copies", singleMember("$size", 0)));
		pNoCopies->add(singleMember("copies.count", 0));
		Array::Ptr pEither = new Array();
		pEither->add(singleMember("$or", pNoCopies));
		pEither->add(singleMember("copies.valid", false));
		pipeline.add(singleMember("$match", singleMember("$or", pEither)));
	}
	pDocument->addNewDocument("cursor");
	pDocument->add("$db", "tenant");
	return pDocument;
}


void writeWithCalls(Writer& writer, const AggregatePipeline&)
{
	const std::size_t start = writer.beginDocument();
	writer.appendString("aggregate", "Object");
	const std::size_t pipeline = writer.beginArray("pipeline");

	const std::size_t stateStage = writer.beginDocument("0");
	const std::size_t stateMatch = writer.beginDocument("$match");
	writer.appendUUID("internal.container_id", Poco::UUID::null());
	const std::size_t state = writer.beginDocument("internal.state");
	const std::size_t states = writer.beginArray("$in");
	writer.appendString("0", "new");
	writer.appendString("1", "pending");
	writer.appendString("2", "failed");
	writer.endDocument(states);
	writer.endDocument(state);
	writer.endDocument(stateMatch);
	writer.endDocument(stateStage);

	const std::size_t lookupStage = writer.beginDocument("1");
	const std::size_t lookup = writer.beginDocument("$lookup");
	writer.appendString("from", "BinaryMetadata");
	writer.appendString("localField", "_id");
	writer.appendString("foreignField", "_id");
	writer.appendString("as", "binary_meta");
	writer.endDocument(lookup);
	writer.endDocument(lookupStage);

	const std::size_t copiesStage = writer.beginDocument("2");
	const std::size_t copiesMatch = writer.beginDocument("$match");
	const std::size_t outerOr = writer.beginArray("$or");
	const std::size_t missing = writer.beginDocument("0");
	const std::size_t innerOr = writer.beginArray("$or");
	const std::size_t noCopies = writer.beginDocument("0");
	const std::size_t exists = writer.beginDocument("copies");
	writer.appendBool("$exists", false);
	writer.endDocument(exists);
	writer.endDocument(noCopies);
	const std::size_t emptyCopies = writer.beginDocument("1");
	const std::size_t size = writer.beginDocument("copies");
	writer.appendInt32("$size", 0);
	writer.endDocument(size);
	writer.endDocument(emptyCopies);
	const std::size_t zeroCount = writer.beginDocument("2");
	writer.appendInt32("copies.count", 0);
	writer.endDocument(zeroCount);
	writer.endDocument(innerOr);
	writer.endDocument(missing);
	const std::size_t invalid = writer.beginDocument("1");
	writer.appendBool("copies.valid", false);
	writer.endDocument(invalid);
	writer.endDocument(outerOr);
	writer.endDocument(copiesMatch);
	writer.endDocument(copiesStage);

	writer.endDocument(pipeline);
	const std::size_t cursor = writer.beginDocument("cursor");
	writer.endDocument(cursor);
	writer.appendString("$db", "tenant");
	writer.endDocument(start);
}


void writeWithLiteral(Writer& writer, const AggregatePipeline&)
{
	writeDocument(writer, R"({"aggregate": "Object", "pipeline": [
		{"$match": {"internal.container_id": {"$uuid": "00000000-0000-0000-0000-000000000000"},
			"internal.state": {"$in": ["new", "pending", "failed"]}}},
		{"$lookup": {"from": "BinaryMetadata", "localField": "_id", "foreignField": "_id", "as": "binary_meta"}},
		{"$match": {"$or": [{"$or": [{"copies": {"$exists": false}}, {"copies": {"$size": 0}}, {"copies.count": 0}]},
			{"copies.valid": false}]}}],
		"cursor": {}, "$db": "tenant"})"_bson);
}


void writeWithConditions(Writer& writer, const AggregatePipeline& query)
{
	writeDocument(writer, R"({"aggregate": "Object", "pipeline": [
		{"$match": {"internal.container_id": {"$uuid": "00000000-0000-0000-0000-000000000000"},
			"internal.state": {"$in": ["new", "pending", "failed"]}}},
		{"$lookup": {"from": "BinaryMetadata", "localField": "_id", "foreignField": "_id", "as": "binary_meta"}}, ?],
		"cursor": {}, "$db": "tenant"})"_bson(when(query.onlyMissingCopies,
		R"({"$match": {"$or": [{"$or": [{"copies": {"$exists": false}}, {"copies": {"$size": 0}}, {"copies.count": 0}]},
			{"copies.valid": false}]}})"_bson)));
}


void writeWithCallable(Writer& writer, const AggregatePipeline& query)
{
	writeDocument(writer, [&query](SubDocument& command)
	{
		command.add("aggregate", "Object").add("pipeline", [&query](SubArray& pipeline)
		{
			pipeline.add(R"({"$match": {"internal.container_id": {"$uuid": "00000000-0000-0000-0000-000000000000"},
				"internal.state": {"$in": ["new", "pending", "failed"]}}})"_bson,
				R"({"$lookup": {"from": "BinaryMetadata", "localField": "_id", "foreignField": "_id", "as": "binary_meta"}})"_bson);
			if (query.onlyMissingCopies)
			{
				pipeline.add(R"({"$match": {"$or": [{"$or": [{"copies": {"$exists": false}}, {"copies": {"$size": 0}}, {"copies.count": 0}]},
					{"copies.valid": false}]}})"_bson);
			}
		});
		command.add("cursor", R"({})"_bson).add("$db", "tenant");
	});
}


// InsertObject


Document::Ptr buildDocument(const InsertObject& query)
{
	Document::Ptr pDocument = new Document();
	pDocument->add("_id", Binary::Ptr(new Binary(query.id)));
	pDocument->add("rev", 0);
	pDocument->addNewDocument("internal")
		.add("container_id", Binary::Ptr(new Binary(query.containerId))).add("state", "new").add("created", query.created);
	pDocument->addNewDocument("static")
		.add("name", query.name).add("size", query.size).add("part_number", query.partNumber).add("created", query.created);
	pDocument->addNewDocument("consistency").add("checksum", query.checksum).add("verified", true);
	pDocument->addNewDocument("domain").add("owner", query.owner).add("group", query.group);
	pDocument->addNewDocument("processing").add("state", query.processingState).add("attempts", query.attempts);
	return pDocument;
}


void writeWithCalls(Writer& writer, const InsertObject& query)
{
	const std::size_t start = writer.beginDocument();
	writer.appendUUID("_id", query.id);
	writer.appendInt32("rev", 0);
	const std::size_t internal = writer.beginDocument("internal");
	writer.appendUUID("container_id", query.containerId);
	writer.appendString("state", "new");
	writer.appendDateTime("created", query.created);
	writer.endDocument(internal);
	const std::size_t staticPart = writer.beginDocument("static");
	writer.appendString("name", query.name);
	writer.appendInt64("size", query.size);
	writer.appendInt32("part_number", query.partNumber);
	writer.appendDateTime("created", query.created);
	writer.endDocument(staticPart);
	const std::size_t consistency = writer.beginDocument("consistency");
	writer.appendString("checksum", query.checksum);
	writer.appendBool("verified", true);
	writer.endDocument(consistency);
	const std::size_t domain = writer.beginDocument("domain");
	writer.appendString("owner", query.owner);
	writer.appendString("group", query.group);
	writer.endDocument(domain);
	const std::size_t processing = writer.beginDocument("processing");
	writer.appendString("state", query.processingState);
	writer.appendInt32("attempts", query.attempts);
	writer.endDocument(processing);
	writer.endDocument(start);
}


void writeWithLiteral(Writer& writer, const InsertObject& query)
{
	writeDocument(writer, R"({"_id": ?, "rev": 0, "internal": {"container_id": ?, "state": "new", "created": ?},
		"static": {"name": ?, "size": ?, "part_number": ?, "created": ?}, "consistency": {"checksum": ?, "verified": true},
		"domain": {"owner": ?, "group": ?}, "processing": {"state": ?, "attempts": ?}})"_bson(query.id, query.containerId,
		query.created, query.name, query.size, query.partNumber, query.created, query.checksum, query.owner, query.group,
		query.processingState, query.attempts));
}


void writeWithConditions(Writer& writer, const InsertObject& query)
{
	writeDocument(writer, R"({"_id": ?, "rev": 0, "internal": {"container_id": ?, "state": "new", "created": ?},
		"static": {"name": ?, "size": ?, "part_number": ?, "created": ?}, "consistency": {"checksum": ?, "verified": true},
		"domain": ?, "processing": {"state": ?, "attempts": ?}})"_bson(query.id, query.containerId, query.created, query.name,
		query.size, query.partNumber, query.created, query.checksum,
		when(!query.owner.empty(), R"({"owner": ?, "group": ?})"_bson(query.owner, query.group)), query.processingState,
		query.attempts));
}


void writeWithCallable(Writer& writer, const InsertObject& query)
{
	writeDocument(writer, [&query](SubDocument& command)
	{
		command.add("_id", query.id)
			.add("rev", 0)
			.add("internal", R"({"container_id": ?, "state": "new", "created": ?})"_bson(query.containerId, query.created))
			.add("static", R"({"name": ?, "size": ?, "part_number": ?, "created": ?})"_bson(query.name, query.size, query.partNumber, query.created))
			.add("consistency", R"({"checksum": ?, "verified": true})"_bson(query.checksum));
		if (!query.owner.empty())
			command.add("domain", R"({"owner": ?, "group": ?})"_bson(query.owner, query.group));
		command.add("processing", R"({"state": ?, "attempts": ?})"_bson(query.processingState, query.attempts));
	});
}


// CommonTypes


Document::Ptr buildDocument(const CommonTypes& query)
{
	Document::Ptr pDocument = new Document();
	pDocument->add("_id", Binary::Ptr(new Binary(query.id)));
	pDocument->add("name", query.name);
	pDocument->add("active", query.active);
	pDocument->add("count", query.count);
	pDocument->add("total", query.total);
	pDocument->add("ratio", query.ratio);
	pDocument->add("note", NullValue());
	Array& tags = pDocument->addNewArray("tags");
	tags.add("alpha");
	tags.add("beta");
	tags.add("gamma");
	tags.add("delta");
	Array& readings = pDocument->addNewArray("readings");
	readings.add(1.5);
	readings.add(2.25);
	readings.add(3.125);
	readings.add(4.0);
	readings.add(5.5);
	Document& location = pDocument->addNewDocument("location");
	location.add("site", "north").add("rack", query.rack).add("slot", query.slot);
	location.addNewDocument("position").add("x", 1.25).add("y", -3.5).add("z", 0.5);
	Array& owners = pDocument->addNewArray("owners");
	const auto addOwner = [&owners](const std::string& name, Poco::Int32 level)
	{
		Document::Ptr pOwner = new Document();
		pOwner->add("name", name).add("level", level);
		owners.add(pOwner);
	};
	addOwner("ops", 3);
	addOwner("dev", 2);
	addOwner("qa", 1);
	pDocument->add("payload", Binary::Ptr(new Binary(query.payload.data(), static_cast<Poco::Int32>(query.payload.size()), Binary::SUBTYPE_GENERIC)));
	pDocument->addNewDocument("flags").add("archived", false).add("locked", true);
	return pDocument;
}


void writeWithCalls(Writer& writer, const CommonTypes& query)
{
	const std::size_t start = writer.beginDocument();
	writer.appendUUID("_id", query.id);
	writer.appendString("name", query.name);
	writer.appendBool("active", query.active);
	writer.appendInt32("count", query.count);
	writer.appendInt64("total", query.total);
	writer.appendDouble("ratio", query.ratio);
	writer.appendNull("note");
	const std::size_t tags = writer.beginArray("tags");
	writer.appendString("0", "alpha");
	writer.appendString("1", "beta");
	writer.appendString("2", "gamma");
	writer.appendString("3", "delta");
	writer.endDocument(tags);
	const std::size_t readings = writer.beginArray("readings");
	writer.appendDouble("0", 1.5);
	writer.appendDouble("1", 2.25);
	writer.appendDouble("2", 3.125);
	writer.appendDouble("3", 4.0);
	writer.appendDouble("4", 5.5);
	writer.endDocument(readings);
	const std::size_t location = writer.beginDocument("location");
	writer.appendString("site", "north");
	writer.appendInt32("rack", query.rack);
	writer.appendInt64("slot", query.slot);
	const std::size_t position = writer.beginDocument("position");
	writer.appendDouble("x", 1.25);
	writer.appendDouble("y", -3.5);
	writer.appendDouble("z", 0.5);
	writer.endDocument(position);
	writer.endDocument(location);
	const std::size_t owners = writer.beginArray("owners");
	const std::size_t ops = writer.beginDocument("0");
	writer.appendString("name", "ops");
	writer.appendInt32("level", 3);
	writer.endDocument(ops);
	const std::size_t dev = writer.beginDocument("1");
	writer.appendString("name", "dev");
	writer.appendInt32("level", 2);
	writer.endDocument(dev);
	const std::size_t qa = writer.beginDocument("2");
	writer.appendString("name", "qa");
	writer.appendInt32("level", 1);
	writer.endDocument(qa);
	writer.endDocument(owners);
	writer.appendBinary("payload", query.payload, Binary::SUBTYPE_GENERIC);
	const std::size_t flags = writer.beginDocument("flags");
	writer.appendBool("archived", false);
	writer.appendBool("locked", true);
	writer.endDocument(flags);
	writer.endDocument(start);
}


void writeWithLiteral(Writer& writer, const CommonTypes& query)
{
	writeDocument(writer, R"({"_id": ?, "name": ?, "active": ?, "count": ?, "total": ?, "ratio": ?, "note": null,
		"tags": ["alpha", "beta", "gamma", "delta"], "readings": [1.5, 2.25, 3.125, 4.0, 5.5],
		"location": {"site": "north", "rack": ?, "slot": ?, "position": {"x": 1.25, "y": -3.5, "z": 0.5}},
		"owners": [{"name": "ops", "level": 3}, {"name": "dev", "level": 2}, {"name": "qa", "level": 1}],
		"payload": ?, "flags": {"archived": false, "locked": true}})"_bson(query.id, query.name, query.active, query.count,
		query.total, query.ratio, query.rack, query.slot, query.payload));
}


void writeWithConditions(Writer& writer, const CommonTypes& query)
{
	writeDocument(writer, R"({"_id": ?, "name": ?, "active": ?, "count": ?, "total": ?, "ratio": ?, "note": null,
		"tags": ["alpha", "beta", "gamma", "delta"], "readings": [1.5, 2.25, 3.125, 4.0, 5.5],
		"location": {"site": "north", "rack": ?, "slot": ?, "position": {"x": 1.25, "y": -3.5, "z": 0.5}},
		"owners": [{"name": "ops", "level": 3}, {"name": "dev", "level": 2}, {"name": "qa", "level": 1}],
		"payload": ?, "flags": {"archived": false, "locked": true}})"_bson(query.id, when(!query.name.empty(), query.name),
		query.active, query.count, query.total, query.ratio, query.rack, query.slot, query.payload));
}


void writeWithCallable(Writer& writer, const CommonTypes& query)
{
	writeDocument(writer, [&query](SubDocument& command)
	{
		command.add("_id", query.id);
		if (!query.name.empty())
			command.add("name", query.name);
		command.add("active", query.active)
			.add("count", query.count)
			.add("total", query.total)
			.add("ratio", query.ratio)
			.add("note", nullptr)
			.add("tags", R"(["alpha", "beta", "gamma", "delta"])"_bson)
			.add("readings", R"([1.5, 2.25, 3.125, 4.0, 5.5])"_bson)
			.add("location", R"({"site": "north", "rack": ?, "slot": ?, "position": {"x": 1.25, "y": -3.5, "z": 0.5}})"_bson(query.rack, query.slot))
			.add("owners", R"([{"name": "ops", "level": 3}, {"name": "dev", "level": 2}, {"name": "qa", "level": 1}])"_bson)
			.add("payload", query.payload)
			.add("flags", R"({"archived": false, "locked": true})"_bson);
	});
}


// DeleteIn


template <std::size_t COUNT>
Document::Ptr buildDocument(const DeleteIn<COUNT>& query)
{
	Document::Ptr pDocument = new Document();
	Array& in = pDocument->addNewDocument("q").addNewDocument("_id").addNewArray("$in");
	for (const Poco::UUID& element: query.ids)
		in.add(Binary::Ptr(new Binary(element)));
	pDocument->add("limit", 0);
	return pDocument;
}


template <std::size_t COUNT>
void writeWithCalls(Writer& writer, const DeleteIn<COUNT>& query)
{
	const std::size_t start = writer.beginDocument();
	const std::size_t q = writer.beginDocument("q");
	const std::size_t id = writer.beginDocument("_id");
	const std::size_t in = writer.beginArray("$in");
	ArrayIndex index;
	for (const Poco::UUID& element: query.ids)
	{
		writer.appendUUID(index.elementName(), element);
		index.next();
	}
	writer.endDocument(in);
	writer.endDocument(id);
	writer.endDocument(q);
	writer.appendInt32("limit", 0);
	writer.endDocument(start);
}


template <std::size_t COUNT>
void writeWithLiteral(Writer& writer, const DeleteIn<COUNT>& query)
{
	writeDocument(writer, R"({"q": {"_id": {"$in": ?}}, "limit": 0})"_bson(query.ids));
}


template <std::size_t COUNT>
void writeWithSubArray(Writer& writer, const DeleteIn<COUNT>& query)
{
	writeDocument(writer, R"({"q": {"_id": {"$in": ?}}, "limit": 0})"_bson([&query](SubArray& in) { in.extend(query.ids); }));
}


template <typename Query>
concept HasCallable = requires (Writer& writer, const Query& query) { writeWithCallable(writer, query); };

template <typename Query>
concept HasConditions = requires (Writer& writer, const Query& query) { writeWithConditions(writer, query); };

template <typename Query>
concept HasSubArray = requires (Writer& writer, const Query& query) { writeWithSubArray(writer, query); };


//
// Write benchmarks
//


template <typename Query>
[[nodiscard]] std::string writerBytes(const Query& query)
	// Returns the bytes of the Writer calls, which every other way of writing the query must produce.
{
	Writer writer;
	writeWithCalls(writer, query);
	return std::string(writer.bytes().data(), writer.bytes().size());
}


template <typename Query, typename Write>
void timeWrites(benchmark::State& state, const Query& query, Write&& write)
	// Checks that write() produces the bytes of the Writer calls, then times it.
{
	const std::string expected = writerBytes(query);
	{
		const auto result = write();
		if (!std::ranges::equal(result, expected))
		{
			state.SkipWithError("the bytes differ from those of the Writer calls");
			return;
		}
	}
	for (auto _ : state)
	{
		auto result = write();
		benchmark::DoNotOptimize(result);
	}
	setBytesProcessed(state, expected.size());
}


template <typename Query>
void writerBenchmark(benchmark::State& state)
{
	const Query query;
	Writer writer;
	timeWrites(state, query, [&query, &writer]
	{
		writer.clear();
		writeWithCalls(writer, query);
		return writer.bytes();
	});
}


template <typename Query>
void documentBenchmark(benchmark::State& state)
{
	const Query query;
	timeWrites(state, query, [&query] { return BSONBench::encode(*buildDocument(query)); });
}


template <typename Query>
void literalBenchmark(benchmark::State& state)
{
	const Query query;
	Writer writer;
	timeWrites(state, query, [&query, &writer]
	{
		writer.clear();
		writeWithLiteral(writer, query);
		return writer.bytes();
	});
}


template <typename Query>
void conditionsBenchmark(benchmark::State& state)
{
	const Query query;
	Writer writer;
	timeWrites(state, query, [&query, &writer]
	{
		writer.clear();
		writeWithConditions(writer, query);
		return writer.bytes();
	});
}


template <typename Query>
void subArrayBenchmark(benchmark::State& state)
{
	const Query query;
	Writer writer;
	timeWrites(state, query, [&query, &writer]
	{
		writer.clear();
		writeWithSubArray(writer, query);
		return writer.bytes();
	});
}


template <typename Query>
void callableBenchmark(benchmark::State& state)
{
	const Query query;
	Writer writer;
	timeWrites(state, query, [&query, &writer]
	{
		writer.clear();
		writeWithCallable(writer, query);
		return writer.bytes();
	});
}


void reusedViewBenchmark(benchmark::State& state)
{
	const UpdateStatement query;
	Writer setWriter;
	writeDocument(setWriter, [&query](SubDocument& set) { writeSet(set, query); });
	const DocumentView set(setWriter.bytes());
	Writer writer;
	timeWrites(state, query, [&query, set, &writer]
	{
		writer.clear();
		writeWithReusedView(writer, query, set);
		return writer.bytes();
	});
}


void filteredBenchmark(benchmark::State& state)
	// Writes a document of nested sub-documents and arrays without its member "x".
{
	constexpr int MEMBER_COUNT = 20;
	constexpr int ITEM_COUNT = 4;
	const auto writeMembers = [](SubDocument& members)
	{
		for (int i = 0; i < MEMBER_COUNT; ++i)
		{
			members.add("m" + std::to_string(i), [i](SubDocument& member)
			{
				member.add("id", i).add("items", [](SubArray& items)
				{
					for (int j = 0; j < ITEM_COUNT; ++j)
						items.add(R"({"name": ?, "value": ?})"_bson(BSONBench::stringAt(j, 16), j));
				});
			});
		}
	};
	Writer sourceWriter;
	writeDocument(sourceWriter, [&writeMembers](SubDocument& members)
	{
		writeMembers(members);
		members.add("x", 1);
	});
	const DocumentView source(sourceWriter.bytes());
	Writer expectedWriter;
	writeDocument(expectedWriter, writeMembers);
	const std::string expected(expectedWriter.bytes().data(), expectedWriter.bytes().size());

	Writer writer;
	writeDocument(writer, filtered(source, except("x")));
	if (!std::ranges::equal(writer.bytes(), expected))
	{
		state.SkipWithError("the bytes differ from those of the document without the member");
		return;
	}
	for (auto _ : state)
	{
		writer.clear();
		writeDocument(writer, filtered(source, except("x")));
		auto result = writer.bytes();
		benchmark::DoNotOptimize(result);
	}
	setBytesProcessed(state, expected.size());
}


template <typename Query>
void registerQuery()
{
	using Function = void (*)(benchmark::State&);
	const auto add = [](const std::string& way, Function function)
	{
		benchmark::RegisterBenchmark(("BSONBuilder_" + way + "_" + Query::benchmarkName()).c_str(), function)->Unit(benchmark::kMicrosecond);
	};
	add("Document", documentBenchmark<Query>);
	add("Writer", writerBenchmark<Query>);
	add("Literal", literalBenchmark<Query>);
	if constexpr (HasConditions<Query>)
		add("LiteralConditions", conditionsBenchmark<Query>);
	if constexpr (HasSubArray<Query>)
		add("LiteralSubArray", subArrayBenchmark<Query>);
	if constexpr (HasCallable<Query>)
		add("Callable", callableBenchmark<Query>);
}


//
// Read benchmarks
//


struct StaticSummary
	// The values of the static part of InsertObject that the read benchmarks read.
{
	std::string name;
	Poco::Int64 size = 0;
	Poco::Timestamp created;

	[[nodiscard]] bool operator == (const StaticSummary& other) const = default;
};


struct ChecksumSummary
	// The value of the consistency part of InsertObject that the read benchmarks read.
{
	std::string checksum;

	[[nodiscard]] bool operator == (const ChecksumSummary& other) const = default;
};


struct OwnerSummary
	// The value of the domain part of InsertObject that the read benchmarks read.
{
	std::string owner;

	[[nodiscard]] bool operator == (const OwnerSummary& other) const = default;
};


struct AttemptsSummary
	// The value of the processing part of InsertObject that the read benchmarks read.
{
	Poco::Int32 attempts = 0;

	[[nodiscard]] bool operator == (const AttemptsSummary& other) const = default;
};


struct InsertSummary
	// The values of InsertObject that the read benchmarks read, by sub-document.
{
	StaticSummary staticPart;
	ChecksumSummary consistency;
	OwnerSummary domain;
	AttemptsSummary processing;

	[[nodiscard]] bool operator == (const InsertSummary& other) const = default;
};


} // namespace


template <>
struct Poco::BSON::Fields<StaticSummary>
{
	static constexpr auto value = fields(field("name", &StaticSummary::name), field("size", &StaticSummary::size),
		field("created", &StaticSummary::created));
};


template <>
struct Poco::BSON::Fields<ChecksumSummary>
{
	static constexpr auto value = fields(field("checksum", &ChecksumSummary::checksum));
};


template <>
struct Poco::BSON::Fields<OwnerSummary>
{
	static constexpr auto value = fields(field("owner", &OwnerSummary::owner));
};


template <>
struct Poco::BSON::Fields<AttemptsSummary>
{
	static constexpr auto value = fields(field("attempts", &AttemptsSummary::attempts));
};


template <>
struct Poco::BSON::Fields<InsertSummary>
{
	static constexpr auto value = fields(field("static", &InsertSummary::staticPart), field("consistency", &InsertSummary::consistency),
		field("domain", &InsertSummary::domain), field("processing", &InsertSummary::processing));
};


namespace {


template <typename Read>
void timeReads(benchmark::State& state, Read&& read)
	// Checks that read(bytes, summary) reads the values of the InsertObject query from its bytes, then times it.
{
	const InsertObject query;
	const std::string bytes = writerBytes(query);
	const InsertSummary expected{{query.name, query.size, query.created}, {query.checksum}, {query.owner}, {query.attempts}};
	InsertSummary summary;
	read(bytes, summary);
	if (summary != expected)
	{
		state.SkipWithError("the values read differ from those of the query");
		return;
	}
	for (auto _ : state)
	{
		read(bytes, summary);
		benchmark::DoNotOptimize(summary);
	}
	setBytesProcessed(state, bytes.size());
}


void documentGetBenchmark(benchmark::State& state)
{
	timeReads(state, [](const std::string& bytes, InsertSummary& summary)
	{
		Document document;
		Poco::MemoryInputStream istr(bytes.data(), bytes.size());
		Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
		document.read(reader);
		const Document& staticPart = *document.get<Document::Ptr>("static");
		summary.staticPart.name = staticPart.get<std::string>("name");
		summary.staticPart.size = staticPart.get<Poco::Int64>("size");
		summary.staticPart.created = staticPart.get<Poco::Timestamp>("created");
		summary.consistency.checksum = document.get<Document::Ptr>("consistency")->get<std::string>("checksum");
		summary.domain.owner = document.get<Document::Ptr>("domain")->get<std::string>("owner");
		summary.processing.attempts = document.get<Document::Ptr>("processing")->get<Poco::Int32>("attempts");
	});
}


void findBenchmark(benchmark::State& state)
{
	timeReads(state, [](const std::string& bytes, InsertSummary& summary)
	{
		const DocumentView view(bytes.data(), bytes.size());
		const DocumentView staticPart = view.get<DocumentView>("static");
		summary.staticPart.name = staticPart.get<std::string_view>("name");
		summary.staticPart.size = staticPart.get<Poco::Int64>("size");
		summary.staticPart.created = staticPart.get<Poco::Timestamp>("created");
		summary.consistency.checksum = view.get<DocumentView>("consistency").get<std::string_view>("checksum");
		summary.domain.owner = view.get<DocumentView>("domain").get<std::string_view>("owner");
		summary.processing.attempts = view.get<DocumentView>("processing").get<Poco::Int32>("attempts");
	});
}


void extractBenchmark(benchmark::State& state)
{
	timeReads(state, [](const std::string& bytes, InsertSummary& summary)
	{
		extract(DocumentView(bytes.data(), bytes.size()), R"({
			"static": {"name": ?, "size": ?, "created": ?},
			"consistency": {"checksum": ?},
			"domain": {"owner": ?},
			"processing": {"attempts": ?}
		})"_bson(summary.staticPart.name, summary.staticPart.size, summary.staticPart.created, summary.consistency.checksum,
			summary.domain.owner, summary.processing.attempts));
	});
}


void fieldsBenchmark(benchmark::State& state)
{
	timeReads(state, [](const std::string& bytes, InsertSummary& summary)
	{
		extract(DocumentView(bytes.data(), bytes.size()), summary);
	});
}


bool registerBuilderBenchmarks()
{
	registerQuery<FindBody>();
	registerQuery<UpdateStatement>();
	benchmark::RegisterBenchmark("BSONBuilder_ReusedView_UpdateStatement", reusedViewBenchmark)->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONBuilder_Filtered_ExceptNested", filteredBenchmark)->Unit(benchmark::kMicrosecond);
	registerQuery<AggregatePipeline>();
	registerQuery<InsertObject>();
	registerQuery<CommonTypes>();
	registerQuery<DeleteIn<10>>();
	registerQuery<DeleteIn<100>>();
	registerQuery<DeleteIn<10000>>();
	benchmark::RegisterBenchmark("BSONBuilderRead_Document_InsertObject", documentGetBenchmark)->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONBuilderRead_Find_InsertObject", findBenchmark)->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONBuilderRead_Extract_InsertObject", extractBenchmark)->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONBuilderRead_Fields_InsertObject", fieldsBenchmark)->Unit(benchmark::kMicrosecond);
	return true;
}


[[maybe_unused]] const bool BSON_BUILDER_BENCHMARKS_REGISTERED = registerBuilderBenchmarks();


} // namespace
