//
// BuilderCompatibilityTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "BuilderCompatibilityTest.h"
#include "TestDocuments.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Extract.h"
#include "Poco/BSON/Fields.h"
#include "Poco/BSON/Literal.h"
#include "Poco/BSON/Value.h"
#include "Poco/BSON/Writer.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Decimal128.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/JavaScriptCode.h"
#include "Poco/MongoDB/MaxKey.h"
#include "Poco/MongoDB/MinKey.h"
#include "Poco/MongoDB/ObjectId.h"
#include "Poco/MongoDB/RegularExpression.h"
#include "Poco/DateTime.h"
#include "Poco/Format.h"
#include "Poco/HexBinaryEncoder.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <array>
#include <chrono>
#include <cstddef>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>


using namespace Poco::BSON::Literals;
using namespace Poco::MongoDB;
using namespace std::string_literals;
using Poco::BSON::ArrayView;
using Poco::BSON::DocumentView;
using Poco::BSON::SubArray;
using Poco::BSON::SubDocument;
using Poco::BSON::writeDocument;
using Poco::BSON::arrayOf;
using Poco::BSON::except;
using Poco::BSON::extract;
using Poco::BSON::filtered;
using Poco::BSON::when;


namespace
{
	struct Owner
	{
		std::string name;
		Poco::Int32 level = 0;

		[[nodiscard]] bool operator == (const Owner& other) const = default;
	};


	struct Coordinate
	{
		Poco::Int32 x = 0;
		Poco::Int32 y = 0;
	};


	struct Record
	{
		Poco::UUID id;
		std::string name;
		Poco::Int64 size = 0;
		Poco::Int32 partNumber = 0;
		Poco::Timestamp created;
		bool active = false;
		std::optional<std::string> note;
		std::vector<Owner> owners;
	};


	[[nodiscard]] std::string hex(std::span<const char> bytes)
	{
		std::ostringstream os;
		Poco::HexBinaryEncoder encoder(os);
		encoder.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		encoder.close();
		return os.str();
	}

	[[nodiscard]] std::string hex(const Document& document)
	{
		const std::string bytes = serialize(document);
		return hex(std::span<const char>(bytes));
	}

	template <typename L>
		requires Poco::BSON::IsDocumentLiteral<L&&>
	[[nodiscard]] std::string bytesOf(L&& literal)
	{
		Poco::BSON::Writer writer;
		writeDocument(writer, std::forward<L>(literal));
		const std::span<const char> bytes = writer.bytes();
		return std::string(bytes.begin(), bytes.end());
	}

	template <typename L>
		requires Poco::BSON::IsDocumentLiteral<L&&>
	[[nodiscard]] std::string hex(L&& literal)
	{
		const std::string bytes = bytesOf(std::forward<L>(literal));
		return hex(std::span<const char>(bytes));
	}

	[[nodiscard]] Poco::UUID uuidAt(Poco::UInt32 index)
	{
		return Poco::UUID(Poco::format("%08x-1234-4abc-8def-010203040506"s, index));
	}

	[[nodiscard]] Binary::Ptr binaryOf(const Poco::UUID& uuid)
	{
		return new Binary(uuid);
	}

	[[nodiscard]] Binary::Ptr binaryOf(const std::string& data, unsigned char subtype)
	{
		return new Binary(data, subtype);
	}

	template <typename T>
	[[nodiscard]] Document::Ptr singleMember(const std::string& name, const T& value)
	{
		Document::Ptr pDocument = new Document();
		pDocument->add(name, value);
		return pDocument;
	}

	[[nodiscard]] Document::Ptr ownerDocument(const Owner& owner)
	{
		Document::Ptr pDocument = new Document();
		pDocument->add("name", owner.name).add("level", owner.level);
		return pDocument;
	}

	void addOwners(Array& array, const std::vector<Owner>& owners)
	{
		for (const Owner& owner: owners)
			array.add(ownerDocument(owner));
	}

	void addMembers(Document& document, const Record& record)
	{
		document.add("id", binaryOf(record.id));
		document.add("name", record.name);
		document.add("size", record.size);
		document.add("part_number", record.partNumber);
		document.add("created", record.created);
		document.add("active", record.active);
		if (record.note.has_value())
			document.add("note", record.note.value());
		addOwners(document.addNewArray("owners"), record.owners);
	}

	template <typename P>
	[[nodiscard]] auto batchPipeline(P project, bool byTimestamp)
	{
		return R"([
			{"$group": {"_id": null, "batch": {"$min": "$_id.batch"}}},
			{"$lookup": {"from": "Locations", "localField": "batch",
				"foreignField": "_id.batch", "as": "locations"}},
			{"$unwind": {"path": "$locations"}},
			?,
			{"$project": ?}
		])"_bson(
			when(byTimestamp, R"({"$sort": {"locations.timestamp": 1}})"_bson),
			std::move(project));
	}

	[[nodiscard]] auto batchStages(DocumentView project, bool byTimestamp)
	{
		return [project, byTimestamp](SubArray& pipeline)
		{
			pipeline.add(
				R"({"$group": {"_id": null, "batch": {"$min": "$_id.batch"}}})"_bson,
				R"({"$lookup": {"from": "Locations", "localField": "batch",
					"foreignField": "_id.batch", "as": "locations"}})"_bson,
				R"({"$unwind": {"path": "$locations"}})"_bson);
			if (byTimestamp)
				pipeline.add(R"({"$sort": {"locations.timestamp": 1}})"_bson);
			pipeline.add(R"({"$project": ?})"_bson(project));
		};
	}

	void addBatchStages(SubArray& pipeline, const DocumentView& project, bool byTimestamp)
	{
		pipeline.add(
			R"({"$group": {"_id": null, "batch": {"$min": "$_id.batch"}}})"_bson,
			R"({"$lookup": {"from": "Locations", "localField": "batch",
				"foreignField": "_id.batch", "as": "locations"}})"_bson,
			R"({"$unwind": {"path": "$locations"}})"_bson);
		if (byTimestamp)
			pipeline.add(R"({"$sort": {"locations.timestamp": 1}})"_bson);
		pipeline.add(R"({"$project": ?})"_bson(project));
	}
}


template <>
struct Poco::BSON::Fields<Owner>
{
	static constexpr auto value = fields(field("name", &Owner::name), field("level", &Owner::level));
};


template <>
struct Poco::BSON::Converter<Coordinate>
{
	[[nodiscard]] static auto convert(const Coordinate& coordinate)
	{
		return R"({"x": ?, "y": ?})"_bson(coordinate.x, coordinate.y);
	}
};


template <>
struct Poco::BSON::Fields<Record>
{
	static constexpr auto value = fields(field("id", &Record::id), field("name", &Record::name), field("size", &Record::size),
		field("part_number", &Record::partNumber), field("created", &Record::created), field("active", &Record::active),
		field("note", &Record::note), field("owners", &Record::owners));
};


BuilderCompatibilityTest::BuilderCompatibilityTest(const std::string& name): CppUnit::TestCase(name)
{
}


BuilderCompatibilityTest::~BuilderCompatibilityTest() = default;


void BuilderCompatibilityTest::setUp()
{
}


void BuilderCompatibilityTest::tearDown()
{
}


void BuilderCompatibilityTest::testFindBodySameBytesAsDocument()
{
	const Poco::UUID containerId = uuidAt(1);
	constexpr Poco::Int32 limit = 2000;

	Document expected;
	expected.add("find", "Object");
	expected.addNewDocument("filter").addNewDocument("internal.container_id").add("$gt", binaryOf(containerId));
	expected.addNewDocument("projection")
		.add("consistency", 1).add("internal", 1).add("static", 1).add("rev", 1).add("domain", 1).add("processing", 1);
	expected.addNewDocument("sort").add("internal.container_id", 1);
	expected.add("limit", limit);
	expected.add("$db", "tenant");

	const auto built = R"({"find": "Object", "filter": {"internal.container_id": {"$gt": ?}},
		"projection": {"consistency": 1, "internal": 1, "static": 1, "rev": 1, "domain": 1, "processing": 1},
		"sort": {"internal.container_id": 1}, "limit": ?, "$db": "tenant"})"_bson(containerId, limit);

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testUpdateStatementSameBytesAsDocument()
{
	const Poco::UUID id = uuidAt(2);
	const std::string name = "object-name-0002";
	constexpr Poco::Int64 size = 5000000123;
	const std::string owner = "owner-0003";

	Document expected;
	expected.addNewDocument("q").add("_id", binaryOf(id));
	expected.addNewDocument("u").addNewDocument("$set")
		.add("static.name", name).add("static.size", size).add("domain.owner", owner).add("processing.state", "ready").add("rev", 5);
	expected.add("upsert", false);

	const auto built = R"({"q": {"_id": ?},
		"u": {"$set": {"static.name": ?, "static.size": ?, "domain.owner": ?, "processing.state": "ready", "rev": 5}},
		"upsert": false})"_bson(id, name, size, owner);

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testAggregatePipelineSameBytesAsDocument()
{
	for (const bool onlyMissingCopies: {true, false})
	{
		Array::Ptr pStates = new Array();
		pStates->add("new");
		pStates->add("pending");
		pStates->add("failed");
		Document::Ptr pStateFilter = new Document();
		pStateFilter->add("internal.container_id", binaryOf(Poco::UUID::null()));
		pStateFilter->add("internal.state", singleMember("$in", pStates));

		Document::Ptr pLookup = new Document();
		pLookup->add("from", "BinaryMetadata").add("localField", "_id").add("foreignField", "_id").add("as", "binary_meta");

		Document expected;
		expected.add("aggregate", "Object");
		Array& pipeline = expected.addNewArray("pipeline");
		pipeline.add(singleMember("$match", pStateFilter));
		pipeline.add(singleMember("$lookup", pLookup));
		if (onlyMissingCopies)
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
		expected.addNewDocument("cursor");
		expected.add("$db", "tenant");

		const auto missingCopies = R"({"$match": {"$or": [
			{"$or": [{"copies": {"$exists": false}}, {"copies": {"$size": 0}}, {"copies.count": 0}]}, {"copies.valid": false}]}})"_bson;
		const auto built = R"({"aggregate": "Object", "pipeline": [
			{"$match": {"internal.container_id": ?, "internal.state": {"$in": ["new", "pending", "failed"]}}},
			{"$lookup": {"from": "BinaryMetadata", "localField": "_id", "foreignField": "_id", "as": "binary_meta"}}, ?],
			"cursor": {}, "$db": "tenant"})"_bson(Poco::UUID::null(), when(onlyMissingCopies, missingCopies));

		assertEqual(hex(expected), hex(built));
	}
}


void BuilderCompatibilityTest::testPipelinePieces()
{
	Poco::BSON::Writer projectWriter;
	writeDocument(projectWriter, R"({"batch": 1, "locations": 1})"_bson);
	const DocumentView project(projectWriter.bytes());

	for (const bool byTimestamp: {false, true})
	{
		Document::Ptr pGroup = new Document();
		pGroup->add("_id", NullValue()).add("batch", singleMember("$min", "$_id.batch"s));
		Document::Ptr pLookup = new Document();
		pLookup->add("from", "Locations").add("localField", "batch").add("foreignField", "_id.batch").add("as", "locations");
		Document::Ptr pProject = new Document();
		pProject->add("batch", 1).add("locations", 1);

		Document expected;
		expected.add("aggregate", "Batches");
		Array& pipeline = expected.addNewArray("pipeline");
		pipeline.add(singleMember("$group", pGroup));
		pipeline.add(singleMember("$lookup", pLookup));
		pipeline.add(singleMember("$unwind", singleMember("path", "$locations"s)));
		if (byTimestamp)
			pipeline.add(singleMember("$sort", singleMember("locations.timestamp", 1)));
		pipeline.add(singleMember("$project", pProject));
		expected.addNewDocument("cursor");

		const auto command = R"({"aggregate": "Batches", "pipeline": ?, "cursor": {}})"_bson;
		assertEqual(hex(expected), hex(command(batchPipeline(project, byTimestamp))));
		assertEqual(hex(expected), hex(command(batchStages(project, byTimestamp))));
		assertEqual(hex(expected), hex(command([&](SubArray& stages) { addBatchStages(stages, project, byTimestamp); })));
	}
}


void BuilderCompatibilityTest::testInsertObjectSameBytesAsDocument()
{
	const Poco::UUID id = uuidAt(3);
	const Poco::UUID containerId = uuidAt(1);
	const Poco::Timestamp created(1700000000123000);
	const std::string name = "object-name-0004";
	constexpr Poco::Int64 size = 6000000456;
	constexpr Poco::Int32 partNumber = 7;
	const std::string checksum = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
	const std::string owner = "owner-0006";
	const std::string group = "group-0007";
	const std::string processingState = "pending";
	constexpr Poco::Int32 attempts = 0;

	Document expected;
	expected.add("_id", binaryOf(id));
	expected.add("rev", 0);
	expected.addNewDocument("internal").add("container_id", binaryOf(containerId)).add("state", "new").add("created", created);
	expected.addNewDocument("static").add("name", name).add("size", size).add("part_number", partNumber).add("created", created);
	expected.addNewDocument("consistency").add("checksum", checksum).add("verified", true);
	expected.addNewDocument("domain").add("owner", owner).add("group", group);
	expected.addNewDocument("processing").add("state", processingState).add("attempts", attempts);

	const auto built = R"({"_id": ?, "rev": 0, "internal": {"container_id": ?, "state": "new", "created": ?},
		"static": {"name": ?, "size": ?, "part_number": ?, "created": ?}, "consistency": {"checksum": ?, "verified": true},
		"domain": {"owner": ?, "group": ?}, "processing": {"state": ?, "attempts": ?}})"_bson(
		id, containerId, created, name, size, partNumber, created, checksum, owner, group, processingState, attempts);

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testCommonTypesSameBytesAsDocument()
{
	const Poco::UUID id = uuidAt(4);
	const std::string name = "sensor-17";
	constexpr Poco::Int32 rack = 7;
	constexpr Poco::Int64 slot = 5000000124;
	constexpr std::array<unsigned char, 32> payload = {
		0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF,
		0x0F, 0x1E, 0x2D, 0x3C, 0x4B, 0x5A, 0x69, 0x78, 0x87, 0x96, 0xA5, 0xB4, 0xC3, 0xD2, 0xE1, 0xF0};
	const std::vector<Owner> owners = {{"ops", 3}, {"dev", 2}, {"qa", 1}};

	Document expected;
	expected.add("_id", binaryOf(id));
	expected.add("name", name);
	expected.add("active", true);
	expected.add("count", 42);
	expected.add("total", Poco::Int64{5000000123});
	expected.add("ratio", 0.75);
	expected.add("note", NullValue());
	Array& tags = expected.addNewArray("tags");
	tags.add("alpha");
	tags.add("beta");
	tags.add("gamma");
	tags.add("delta");
	Array& readings = expected.addNewArray("readings");
	readings.add(1.5);
	readings.add(2.25);
	readings.add(3.125);
	readings.add(4.0);
	readings.add(5.5);
	Document& location = expected.addNewDocument("location");
	location.add("site", "north").add("rack", rack).add("slot", slot);
	location.addNewDocument("position").add("x", 1.25).add("y", -3.5).add("z", 0.5);
	addOwners(expected.addNewArray("owners"), owners);
	expected.add("payload", Binary::Ptr(new Binary(payload.data(), static_cast<Poco::Int32>(payload.size()), Binary::SUBTYPE_GENERIC)));
	expected.addNewDocument("flags").add("archived", false).add("locked", true);

	const auto built = R"({"_id": ?, "name": ?, "active": true, "count": 42, "total": 5000000123, "ratio": 0.75, "note": null,
		"tags": ["alpha", "beta", "gamma", "delta"], "readings": [1.5, 2.25, 3.125, 4.0, 5.5],
		"location": {"site": "north", "rack": ?, "slot": ?, "position": {"x": 1.25, "y": -3.5, "z": 0.5}},
		"owners": ?, "payload": ?, "flags": {"archived": false, "locked": true}})"_bson(id, name, rack, slot,
		arrayOf(owners, [](const Owner& owner) { return R"({"name": ?, "level": ?})"_bson(owner.name, owner.level); }), payload);

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testDeleteInThreeIdsSameBytesAsDocument()
{
	checkDeleteIn(3);
}


void BuilderCompatibilityTest::testDeleteInThousandIdsSameBytesAsDocument()
{
	checkDeleteIn(1000);
}


void BuilderCompatibilityTest::testDeleteInThousandAndOneIdsSameBytesAsDocument()
{
	checkDeleteIn(1001);
}


void BuilderCompatibilityTest::testEveryValueTypeSameBytesAsDocument()
{
	const Poco::UUID uuid = uuidAt(5);
	const ObjectId objectId("507f1f77bcf86cd799439011");
	const Poco::Timestamp dateTime(1700000000123456);
	const Poco::Timestamp beforeEpoch(-1234567);
	constexpr std::chrono::sys_time<std::chrono::milliseconds> timePoint{std::chrono::milliseconds(1700000000123)};
	const Poco::BSON::BSONTimestamp bsonTimestamp{Poco::Timestamp::fromEpochTime(1700000000), 7};
	const Decimal128 decimal = Decimal128::fromString("1.5");
	const std::vector<unsigned char> bytes = {1, 2, 3};
	const Binary generic("abc"s, Binary::SUBTYPE_GENERIC);
	const Binary function("fn"s, Binary::SUBTYPE_FUNCTION);
	const Binary oldBinary("old"s, Binary::SUBTYPE_BINARY_OLD);
	const Binary md5("0123456789abcdef"s, Binary::SUBTYPE_MD5);
	const Binary userDefined("user"s, Binary::SUBTYPE_USER_DEFINED);
	const Binary legacyUuid(uuid, Binary::UUIDRepresentation::JAVA_LEGACY);
	JavaScriptCode code;
	code.setCode("x = 1");
	const RegularExpression regex("^a.*"s, "xi"s);

	Document expected;
	expected.add("double", 1.5);
	expected.add("string", "abc"s);
	expected.add("empty", ""s);
	expected.addNewDocument("doc").add("i", 1);
	Array::Ptr pArray = new Array();
	pArray->add("x");
	pArray->add(true);
	expected.add("arr", pArray);
	expected.add("generic", Binary::Ptr(new Binary(generic)));
	expected.add("function", Binary::Ptr(new Binary(function)));
	// Poco::BSON::Writer writes the inner length of the old binary subtype; the Document writes the buffer as it is.
	expected.add("oldBinary", Binary::Ptr(new Binary("\x03\x00\x00\x00old"s, Binary::SUBTYPE_BINARY_OLD)));
	expected.add("md5", Binary::Ptr(new Binary(md5)));
	expected.add("userDefined", Binary::Ptr(new Binary(userDefined)));
	expected.add("legacyUuid", Binary::Ptr(new Binary(legacyUuid)));
	expected.add("bytes", Binary::Ptr(new Binary("\x01\x02\x03"s, Binary::SUBTYPE_GENERIC)));
	expected.add("uuid", binaryOf(uuid));
	expected.add("oid", ObjectId::Ptr(new ObjectId(objectId)));
	expected.add("bool", true);
	expected.add("timestamp", dateTime);
	expected.add("dateTime", dateTime);
	expected.add("timePoint", Poco::Timestamp(1700000000123000));
	expected.add("beforeEpoch", beforeEpoch);
	expected.add("null", NullValue());
	// Poco::BSON::Writer writes the regex options sorted; the Document writes them as given.
	expected.add("regex", RegularExpression::Ptr(new RegularExpression("^a.*"s, "ix"s)));
	JavaScriptCode::Ptr pCode = new JavaScriptCode();
	pCode->setCode("x = 1");
	expected.add("js", pCode);
	expected.add("int32", Poco::Int32{-7});
	expected.add("bsonTimestamp", bsonTimestamp);
	expected.add("int64", Poco::Int64{1} << 40);
	expected.add("decimal", Decimal128::Ptr(new Decimal128(decimal)));
	expected.add("max", MaxKey{});
	expected.add("min", MinKey{});

	const auto built = R"({"double": 1.5, "string": "abc", "empty": "", "doc": {"i": 1}, "arr": ["x", true], "generic": ?,
		"function": ?, "oldBinary": ?, "md5": ?, "userDefined": ?, "legacyUuid": ?, "bytes": ?, "uuid": ?, "oid": ?, "bool": true,
		"timestamp": ?, "dateTime": ?, "timePoint": ?, "beforeEpoch": ?, "null": null, "regex": ?, "js": ?, "int32": -7,
		"bsonTimestamp": ?, "int64": ?, "decimal": ?, "max": {"$maxKey": 1}, "min": {"$minKey": 1}})"_bson(generic, function,
		oldBinary, md5, userDefined, legacyUuid, bytes, uuid, objectId, dateTime, Poco::DateTime(dateTime), timePoint, beforeEpoch,
		regex, code, bsonTimestamp, Poco::Int64{1} << 40, decimal);

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testWriteDocumentSameBytesAsDocument()
{
	Document expected;
	expected.add("find", "Object");
	expected.addNewDocument("filter").addNewDocument("a").add("$gt", 1);
	expected.add("limit", 2000);

	Poco::BSON::Writer writer;
	const std::size_t size = writeDocument(writer, R"({"find": "Object", "filter": {"a": {"$gt": 1}}, "limit": 2000})"_bson);

	assertEqual(hex(expected), hex(writer.bytes()));
	assertEqual(writer.bytes().size(), size);
}


void BuilderCompatibilityTest::testFieldsSameBytesAsDocument()
{
	const Record plain{uuidAt(7), "plain", 5000000123, 3, Poco::Timestamp(1700000000123000), true, std::nullopt, {{"ops", 3}, {"dev", 2}}};
	Record annotated = plain;
	annotated.note = "kept";
	annotated.owners.clear();

	Document expected;
	addMembers(expected.addNewDocument("plain"), plain);
	addMembers(expected.addNewDocument("annotated"), annotated);
	assertEqual(hex(expected), hex(R"({"plain": ?, "annotated": ?})"_bson(plain, annotated)));

	Document members;
	addMembers(members, annotated);
	assertEqual(hex(members), hex(R"({?})"_bson(annotated)));
}


void BuilderCompatibilityTest::testExtractReadsDocumentBytes()
{
	const Poco::UUID id = uuidAt(8);
	const Poco::Timestamp created(1700000000123000);
	const std::vector<Owner> owners = {{"ops", 3}, {"dev", 2}};

	Document document;
	document.add("name", "sensor"s);
	document.add("count", 42);
	document.add("total", Poco::Int64{5000000123});
	document.add("ratio", 0.75);
	document.add("active", true);
	document.add("id", binaryOf(id));
	document.add("created", created);
	Document& details = document.addNewDocument("static");
	details.add("size", Poco::Int64{6000000456}).add("label", "x");
	details.addNewDocument("inner").add("deep", 4);
	Array& tags = document.addNewArray("tags");
	tags.add("alpha");
	tags.add("beta");
	Array& values = document.addNewArray("values");
	values.add(10);
	values.add(20);
	values.add(30);
	addOwners(document.addNewArray("owners"), owners);

	const std::string bytes = serialize(document);
	const DocumentView view{std::span<const char>(bytes)};

	std::string name;
	Poco::Int32 count = 0;
	Poco::Int64 total = 0;
	double ratio = 0;
	bool active = false;
	Poco::UUID readId;
	Poco::Timestamp readCreated;
	Poco::Int64 size = 0;
	std::string label;
	Poco::Int32 deep = 0;
	std::vector<std::string> tagValues;
	std::vector<Poco::Int32> intValues;
	std::vector<Owner> readOwners;
	extract(view, R"({
		"name": ?, "count": ?, "total": ?, "ratio": ?, "active": ?, "id": ?, "created": ?,
		"static": {"size": ?, "label": ?, "inner": {"deep": ?}},
		"tags": ?, "values": ?, "owners": ?
	})"_bson(name, count, total, ratio, active, readId, readCreated, size, label, deep, tagValues, intValues, readOwners));

	assertEqual("sensor"s, name);
	assertEqual(42, count);
	assertEqual(Poco::Int64{5000000123}, total);
	assertEqual(0.75, ratio);
	assertTrue(active);
	assertTrue(id == readId);
	assertTrue(created == readCreated);
	assertEqual(Poco::Int64{6000000456}, size);
	assertEqual("x"s, label);
	assertEqual(4, deep);
	assertTrue(tagValues == std::vector<std::string>({"alpha", "beta"}));
	assertTrue(intValues == std::vector<Poco::Int32>({10, 20, 30}));
	assertTrue(readOwners == owners);
}


void BuilderCompatibilityTest::testPlainValuesSameBytesAsDocument()
{
	Document expected;
	expected.add("string", "abc"s);
	expected.add("empty", ""s);
	expected.add("true", true);
	expected.add("false", false);
	expected.add("null", NullValue());
	expected.add("int", 42);
	expected.add("long", Poco::Int64{5000000123});
	expected.add("double", 0.75);
	expected.addNewDocument("emptyDocument");
	expected.addNewArray("emptyArray");
	Document& nested = expected.addNewDocument("nested");
	nested.add("a", 1).addNewDocument("b").add("c", "deep"s);
	Array& array = expected.addNewArray("array");
	array.add(1);
	array.add("two"s);
	array.add(3.5);
	array.add(NullValue());
	array.add(singleMember("k", 4));
	Array::Ptr pInner = new Array();
	pInner->add(5);
	pInner->add(true);
	array.add(pInner);
	expected.add("name with spaces", 1);
	expected.add("a.b", 2);
	expected.add("$dollar", 3);

	const auto built = R"({"string": "abc", "empty": "", "true": true, "false": false, "null": null, "int": 42,
		"long": 5000000123, "double": 0.75, "emptyDocument": {}, "emptyArray": [],
		"nested": {"a": 1, "b": {"c": "deep"}}, "array": [1, "two", 3.5, null, {"k": 4}, [5, true]],
		"name with spaces": 1, "a.b": 2, "$dollar": 3})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testStringEscapesSameBytesAsDocument()
{
	Document expected;
	expected.add("quotes", "say \"hi\" \\ / \b\f\n\r\t"s);
	expected.add("twoByte", "\xc3\xa9"s);
	expected.add("threeByte", "\xe2\x82\xac"s);
	expected.add("pair", "\xf0\x9f\x98\x80"s);
	expected.add("rawUtf8", "caf\xc3\xa9"s);
	expected.add("nullCharacter", "a\0b"s);
	expected.add("escapedSlash", "a/b"s);
	expected.add("\xc3\xa9", 1);

	const auto built = R"({"quotes": "say \"hi\" \\ \/ \b\f\n\r\t", "twoByte": "\u00e9", "threeByte": "\u20ac",
		"pair": "\ud83d\ude00", "rawUtf8": "caf\u00e9", "nullCharacter": "a\u0000b", "escapedSlash": "a\/b", "\u00e9": 1})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testIntegersAndDoublesSameBytesAsDocument()
{
	Document expected;
	expected.add("zero", 0);
	expected.add("negativeZero", 0);
	expected.add("int32Max", std::numeric_limits<Poco::Int32>::max());
	expected.add("int32Min", std::numeric_limits<Poco::Int32>::min());
	expected.add("int64AboveInt32", Poco::Int64{2147483648});
	expected.add("int64BelowInt32", Poco::Int64{-2147483649});
	expected.add("int64Max", std::numeric_limits<Poco::Int64>::max());
	expected.add("int64Min", std::numeric_limits<Poco::Int64>::min());
	expected.add("one", 1.0);
	expected.add("thousand", 1000.0);
	expected.add("negativeZeroDouble", -0.0);
	expected.add("tenth", 0.1);
	expected.add("fraction", 123456789.125);
	expected.add("exponent", -2.5e-3);
	expected.add("largest", std::numeric_limits<double>::max());
	expected.add("smallest", std::numeric_limits<double>::denorm_min());
	expected.add("roundsUp", 9007199254740993.0);

	const auto built = R"({"zero": 0, "negativeZero": -0, "int32Max": 2147483647, "int32Min": -2147483648,
		"int64AboveInt32": 2147483648, "int64BelowInt32": -2147483649, "int64Max": 9223372036854775807,
		"int64Min": -9223372036854775808, "one": 1.0, "thousand": 1e3, "negativeZeroDouble": -0.0, "tenth": 0.1,
		"fraction": 123456789.125, "exponent": -2.5E-3, "largest": 1.7976931348623157e308, "smallest": 5e-324,
		"roundsUp": 9007199254740993.0})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testObjectIdWrapperSameBytesAsDocument()
{
	Document expected;
	expected.add("lower", ObjectId::Ptr(new ObjectId("507f1f77bcf86cd799439011")));
	expected.add("upper", ObjectId::Ptr(new ObjectId("507F1F77BCF86CD799439011")));
	expected.add("zeros", ObjectId::Ptr(new ObjectId("000000000000000000000000")));

	const auto built = R"({"lower": {"$oid": "507f1f77bcf86cd799439011"}, "upper": {"$oid": "507F1F77BCF86CD799439011"},
		"zeros": {"$oid": "000000000000000000000000"}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testDateWrapperSameBytesAsDocument()
{
	const Poco::Timestamp dateTime(1700000000123000);

	Document expected;
	expected.add("iso", dateTime);
	expected.add("offset", dateTime);
	expected.add("noFraction", Poco::Timestamp(1700000000000000));
	expected.add("oneDigit", Poco::Timestamp(1700000000500000));
	expected.add("twoDigits", Poco::Timestamp(1700000000120000));
	expected.add("beforeEpoch", Poco::Timestamp(-1000000));
	expected.add("epoch", Poco::Timestamp(0));
	expected.add("numberLong", dateTime);
	expected.add("numberLongNegative", Poco::Timestamp(-1234000));
	expected.add("numberLongZero", Poco::Timestamp(0));

	const auto built = R"({"iso": {"$date": "2023-11-14T22:13:20.123Z"}, "offset": {"$date": "2023-11-15T00:13:20.123+02:00"},
		"noFraction": {"$date": "2023-11-14T22:13:20Z"}, "oneDigit": {"$date": "2023-11-14T22:13:20.5Z"},
		"twoDigits": {"$date": "2023-11-14T22:13:20.12Z"}, "beforeEpoch": {"$date": "1969-12-31T23:59:59Z"},
		"epoch": {"$date": "1970-01-01T00:00:00.000Z"}, "numberLong": {"$date": {"$numberLong": "1700000000123"}},
		"numberLongNegative": {"$date": {"$numberLong": "-1234"}}, "numberLongZero": {"$date": {"$numberLong": "0"}}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testNumberIntAndNumberLongWrappersSameBytesAsDocument()
{
	Document expected;
	expected.add("intZero", 0);
	expected.add("intNegative", -1);
	expected.add("intMax", std::numeric_limits<Poco::Int32>::max());
	expected.add("intMin", std::numeric_limits<Poco::Int32>::min());
	expected.add("longZero", Poco::Int64{0});
	expected.add("longSmall", Poco::Int64{-5});
	expected.add("longAboveInt32", Poco::Int64{2147483648});
	expected.add("longMax", std::numeric_limits<Poco::Int64>::max());
	expected.add("longMin", std::numeric_limits<Poco::Int64>::min());

	const auto built = R"({"intZero": {"$numberInt": "0"}, "intNegative": {"$numberInt": "-1"},
		"intMax": {"$numberInt": "2147483647"}, "intMin": {"$numberInt": "-2147483648"},
		"longZero": {"$numberLong": "0"}, "longSmall": {"$numberLong": "-5"}, "longAboveInt32": {"$numberLong": "2147483648"},
		"longMax": {"$numberLong": "9223372036854775807"}, "longMin": {"$numberLong": "-9223372036854775808"}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testNumberDoubleWrapperSameBytesAsDocument()
{
	Document expected;
	expected.add("fraction", 1.5);
	expected.add("whole", 100.0);
	expected.add("negativeZero", -0.0);
	expected.add("exponent", 1.25e-7);
	expected.add("largest", std::numeric_limits<double>::max());
	expected.add("smallest", std::numeric_limits<double>::denorm_min());
	expected.add("infinity", std::numeric_limits<double>::infinity());
	expected.add("negativeInfinity", -std::numeric_limits<double>::infinity());
	expected.add("nan", std::numeric_limits<double>::quiet_NaN());

	const auto built = R"({"fraction": {"$numberDouble": "1.5"}, "whole": {"$numberDouble": "100"},
		"negativeZero": {"$numberDouble": "-0.0"}, "exponent": {"$numberDouble": "1.25e-7"},
		"largest": {"$numberDouble": "1.7976931348623157e308"}, "smallest": {"$numberDouble": "5e-324"},
		"infinity": {"$numberDouble": "Infinity"}, "negativeInfinity": {"$numberDouble": "-Infinity"},
		"nan": {"$numberDouble": "NaN"}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testNumberDecimalWrapperSameBytesAsDocument()
{
	const std::vector<std::pair<std::string, std::string>> values = {
		{"fraction", "1.5"}, {"negativeZero", "-0"}, {"small", "0.000001234"}, {"exponent", "1E+3"}, {"integer", "12345678901234567890"},
		{"largest", "9.999999999999999999999999999999999E+6144"}, {"infinity", "Infinity"}, {"negativeInfinity", "-Infinity"}, {"nan", "NaN"}};

	Document expected;
	for (const auto& [name, text]: values)
		expected.add(name, Decimal128::Ptr(new Decimal128(Decimal128::fromString(text))));

	const auto built = R"({"fraction": {"$numberDecimal": "1.5"}, "negativeZero": {"$numberDecimal": "-0"},
		"small": {"$numberDecimal": "0.000001234"}, "exponent": {"$numberDecimal": "1E+3"},
		"integer": {"$numberDecimal": "12345678901234567890"},
		"largest": {"$numberDecimal": "9.999999999999999999999999999999999E+6144"},
		"infinity": {"$numberDecimal": "Infinity"}, "negativeInfinity": {"$numberDecimal": "-Infinity"},
		"nan": {"$numberDecimal": "NaN"}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testBinaryWrapperSameBytesAsDocument()
{
	Document expected;
	expected.add("generic", binaryOf("abc"s, Binary::SUBTYPE_GENERIC));
	expected.add("empty", binaryOf(""s, Binary::SUBTYPE_GENERIC));
	expected.add("function", binaryOf("fn"s, Binary::SUBTYPE_FUNCTION));
	// Poco::BSON::Writer writes the inner length of the old binary subtype; the Document writes the buffer as it is.
	expected.add("oldBinary", binaryOf("\x03\x00\x00\x00old"s, Binary::SUBTYPE_BINARY_OLD));
	expected.add("legacyUuid", binaryOf("0123456789abcdef"s, Binary::SUBTYPE_UUID_OLD));
	expected.add("uuid", binaryOf("0123456789abcdef"s, Binary::SUBTYPE_UUID));
	expected.add("md5", binaryOf("0123456789abcdef"s, Binary::SUBTYPE_MD5));
	expected.add("userDefined", binaryOf("user"s, Binary::SUBTYPE_USER_DEFINED));
	expected.add("padded", binaryOf("a"s, Binary::SUBTYPE_GENERIC));
	expected.add("paddedTwice", binaryOf("ab"s, 0x10));

	const auto built = R"({"generic": {"$binary": {"base64": "YWJj", "subType": "00"}},
		"empty": {"$binary": {"base64": "", "subType": "0"}},
		"function": {"$binary": {"base64": "Zm4=", "subType": "01"}},
		"oldBinary": {"$binary": {"base64": "b2xk", "subType": "02"}},
		"legacyUuid": {"$binary": {"base64": "MDEyMzQ1Njc4OWFiY2RlZg==", "subType": "03"}},
		"uuid": {"$binary": {"base64": "MDEyMzQ1Njc4OWFiY2RlZg==", "subType": "04"}},
		"md5": {"$binary": {"base64": "MDEyMzQ1Njc4OWFiY2RlZg==", "subType": "05"}},
		"userDefined": {"$binary": {"base64": "dXNlcg==", "subType": "80"}},
		"padded": {"$binary": {"base64": "YQ==", "subType": "00"}},
		"paddedTwice": {"$binary": {"base64": "YWI=", "subType": "10"}}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testUuidWrapperSameBytesAsDocument()
{
	const Poco::UUID uuid("6ba7b810-9dad-11d1-80b4-00c04fd430c8");

	Document expected;
	expected.add("uuid", binaryOf(uuid));
	expected.add("null", binaryOf(Poco::UUID::null()));

	const auto built = R"({"uuid": {"$uuid": "6ba7b810-9dad-11d1-80b4-00c04fd430c8"},
		"null": {"$uuid": "00000000-0000-0000-0000-000000000000"}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testRegularExpressionWrapperSameBytesAsDocument()
{
	Document expected;
	expected.add("sorted", RegularExpression::Ptr(new RegularExpression("^a.*"s, "ix"s)));
	expected.add("noOptions", RegularExpression::Ptr(new RegularExpression("abc"s, ""s)));
	expected.add("allOptions", RegularExpression::Ptr(new RegularExpression("a"s, "ilmsux"s)));
	expected.add("escapes", RegularExpression::Ptr(new RegularExpression("\\d+\\.\\d*"s, "i"s)));
	expected.add("empty", RegularExpression::Ptr(new RegularExpression(""s, ""s)));

	const auto built = R"({"sorted": {"$regularExpression": {"pattern": "^a.*", "options": "xi"}},
		"noOptions": {"$regularExpression": {"pattern": "abc", "options": ""}},
		"allOptions": {"$regularExpression": {"pattern": "a", "options": "xusmli"}},
		"escapes": {"$regularExpression": {"pattern": "\\d+\\.\\d*", "options": "i"}},
		"empty": {"$regularExpression": {"pattern": "", "options": ""}}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testTimestampWrapperSameBytesAsDocument()
{
	Document expected;
	expected.add("typical", BSONTimestamp{Poco::Timestamp::fromEpochTime(1700000000), 7});
	expected.add("zero", BSONTimestamp{Poco::Timestamp::fromEpochTime(0), 0});
	expected.add("largest", BSONTimestamp{Poco::Timestamp::fromEpochTime(4294967295), 4294967295});

	const auto built = R"({"typical": {"$timestamp": {"t": 1700000000, "i": 7}}, "zero": {"$timestamp": {"t": 0, "i": 0}},
		"largest": {"$timestamp": {"t": 4294967295, "i": 4294967295}}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testMinKeyAndMaxKeyWrappersSameBytesAsDocument()
{
	Document expected;
	expected.add("min", MinKey{});
	expected.add("max", MaxKey{});

	const auto built = R"({"min": {"$minKey": 1}, "max": {"$maxKey": 1}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testCodeWrapperSameBytesAsDocument()
{
	JavaScriptCode::Ptr pFunction = new JavaScriptCode();
	pFunction->setCode("function() { return 1; }");
	JavaScriptCode::Ptr pEmpty = new JavaScriptCode();
	pEmpty->setCode("");

	Document expected;
	expected.add("function", pFunction);
	expected.add("empty", pEmpty);

	const auto built = R"({"function": {"$code": "function() { return 1; }"}, "empty": {"$code": ""}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testWrappersInArraysAndNestedDocumentsSameBytesAsDocument()
{
	Document expected;
	Array& array = expected.addNewArray("array");
	array.add(ObjectId::Ptr(new ObjectId("507f1f77bcf86cd799439011")));
	array.add(1);
	array.add(Poco::Timestamp(1700000000123000));
	array.add(Poco::Int64{2});
	array.add(std::numeric_limits<double>::infinity());
	array.add(binaryOf("abc"s, Binary::SUBTYPE_GENERIC));
	array.add(MinKey{});
	Document& nested = expected.addNewDocument("nested");
	nested.add("date", Poco::Timestamp(1700000000123000));
	nested.addNewDocument("inner").add("regex", RegularExpression::Ptr(new RegularExpression("a"s, "i"s)));
	Array::Ptr pNested = new Array();
	pNested->add(BSONTimestamp{Poco::Timestamp::fromEpochTime(1700000000), 7});
	nested.add("array", pNested);

	const auto built = R"({"array": [{"$oid": "507f1f77bcf86cd799439011"}, {"$numberInt": "1"},
		{"$date": "2023-11-14T22:13:20.123Z"}, {"$numberLong": "2"}, {"$numberDouble": "Infinity"},
		{"$binary": {"base64": "YWJj", "subType": "00"}}, {"$minKey": 1}],
		"nested": {"date": {"$date": {"$numberLong": "1700000000123"}},
		"inner": {"regex": {"$regularExpression": {"pattern": "a", "options": "i"}}},
		"array": [{"$timestamp": {"t": 1700000000, "i": 7}}]}})"_bson;

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testWrapperLookalikesSameBytesAsDocument()
{
	Document expected;
	expected.addNewDocument("composed").add("$oid", "507f1f77bcf86cd799439011"s);
	Document& reference = expected.addNewDocument("reference");
	reference.add("$ref", "c"s).add("$id", 1).add("$db", "d"s);
	expected.addNewDocument("regex").add("$regex", "a"s).add("$options", "i"s);
	expected.addNewDocument("query").addNewArray("$in").add(1);
	expected.add("$date", "not a date"s);

	const auto built = R"({"composed": ?, "reference": {"$ref": "c", "$id": 1, "$db": "d"},
		"regex": {"$regex": "a", "$options": "i"}, "query": {"$in": [1]}, ?})"_bson(
		R"({"$oid": "507f1f77bcf86cd799439011"})"_bson, R"({"$date": "not a date"})"_bson);

	assertEqual(hex(expected), hex(built));

	Document topLevel;
	topLevel.add("$oid", "507f1f77bcf86cd799439011"s);
	assertEqual(hex(topLevel), hex(R"({"$oid": "507f1f77bcf86cd799439011"})"_bson));
}


void BuilderCompatibilityTest::testScalarPlaceholdersSameBytesAsDocument()
{
	const std::string text = "text";
	const std::string_view view = "view";
	const char* pChars = "chars";
	const char array[] = "array";
	const std::vector<std::byte> byteVector = {std::byte{1}, std::byte{2}};
	const std::array<unsigned char, 3> byteArray = {3, 4, 5};
	const std::span<const unsigned char> byteSpan(byteArray);
	const Poco::Timestamp dateTime(1700000000123000);

	Document expected;
	expected.add("int16", Poco::Int32{-3});
	expected.add("uint16", Poco::Int32{65535});
	expected.add("uint32", Poco::Int64{4000000000});
	expected.add("uint64", Poco::Int64{5000000000});
	expected.add("int64", Poco::Int64{-5000000000});
	expected.add("float", 0.5);
	expected.add("double", -2.25);
	expected.add("infinity", std::numeric_limits<double>::infinity());
	expected.add("true", true);
	expected.add("false", false);
	expected.add("string", text);
	expected.add("view", "view"s);
	expected.add("chars", "chars"s);
	expected.add("array", "array"s);
	expected.add("empty", ""s);
	expected.add("null", NullValue());
	expected.add("byteVector", binaryOf("\x01\x02"s, Binary::SUBTYPE_GENERIC));
	expected.add("byteArray", binaryOf("\x03\x04\x05"s, Binary::SUBTYPE_GENERIC));
	expected.add("byteSpan", binaryOf("\x03\x04\x05"s, Binary::SUBTYPE_GENERIC));
	expected.add("dateTime", dateTime);
	expected.add("min", MinKey{});
	expected.add("max", MaxKey{});

	const auto built = R"({"int16": ?, "uint16": ?, "uint32": ?, "uint64": ?, "int64": ?, "float": ?, "double": ?, "infinity": ?,
		"true": ?, "false": ?, "string": ?, "view": ?, "chars": ?, "array": ?, "empty": ?, "null": ?, "byteVector": ?,
		"byteArray": ?, "byteSpan": ?, "dateTime": ?, "min": ?, "max": ?})"_bson(Poco::Int16{-3}, Poco::UInt16{65535},
		Poco::UInt32{4000000000}, Poco::UInt64{5000000000}, Poco::Int64{-5000000000}, 0.5f, -2.25,
		std::numeric_limits<double>::infinity(), true, false, text, view, pChars, array, std::string_view(), nullptr, byteVector,
		byteArray, byteSpan, dateTime, MinKey{}, MaxKey{});

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testContainerPlaceholdersSameBytesAsDocument()
{
	const std::string member = bytesOf(R"({"m": 1})"_bson);
	const DocumentView memberView{std::span<const char>(member)};
	const std::string holder = bytesOf(R"({"a": [1, "two"]})"_bson);
	const ArrayView elements = DocumentView{std::span<const char>(holder)}.get<ArrayView>("a");
	const std::vector<int> numbers{1, 2};
	const std::map<std::string, int> map{{"k", 3}};
	const std::vector<Owner> owners{{"ops", 3}, {"dev", 2}};
	const std::variant<int, std::string> number = 5;
	const std::variant<int, std::string> text = "x"s;
	const std::optional<int> present = 6;
	const std::optional<int> absent;

	Document expected;
	expected.addNewDocument("documentView").add("m", 1);
	Array& arrayView = expected.addNewArray("arrayView");
	arrayView.add(1);
	arrayView.add("two"s);
	Array& range = expected.addNewArray("range");
	range.add(1);
	range.add(2);
	expected.addNewDocument("pairRange").add("k", 3);
	Array& names = expected.addNewArray("names");
	names.add("ops"s);
	names.add("dev"s);
	addOwners(expected.addNewArray("owners"), owners);
	expected.add("number", 5);
	expected.add("text", "x"s);
	expected.add("present", 6);
	expected.add("when", 7);
	expected.add("element", 1);
	expected.addNewDocument("literal").add("x", 8);
	Array& literalArray = expected.addNewArray("literalArray");
	literalArray.add(9);
	literalArray.add("b"s);
	expected.addNewDocument("callable").add("y", 10);
	Array& arrayCallable = expected.addNewArray("arrayCallable");
	arrayCallable.add(11);
	arrayCallable.add(12);
	expected.addNewDocument("converted").add("x", 13).add("y", 14);
	Array& literals = expected.addNewArray("literals");
	literals.add(singleMember("id", 1));
	literals.add(singleMember("id", 2));

	const std::vector<int> ids{1, 2};
	const auto built = R"({"documentView": ?, "arrayView": ?, "range": ?,
		"pairRange": ?, "names": ?, "owners": ?, "number": ?, "text": ?, "absent": ?, "present": ?, "omitted": ?, "when": ?,
		"element": ?, "literal": ?, "literalArray": ?, "callable": ?, "arrayCallable": ?, "converted": ?, "literals": ?})"_bson(
		memberView, elements, numbers, map, arrayOf(owners, &Owner::name), owners, number, text,
		absent, present, when(false, 99), when(true, 7), memberView.find("m").value(), R"({"x": ?})"_bson(8),
		R"([?, "b"])"_bson(9), [](SubDocument& document) { document.add("y", 10); },
		[](SubArray& array) { array.add(11, 12); }, Coordinate{13, 14},
		arrayOf(ids, [](const int& id) { return R"({"id": ?})"_bson(id); }));

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::testMemberPlaceholdersSameBytesAsDocument()
{
	const auto source = [](SubDocument& document) { document.add("s", 1); };
	const std::string viewed = bytesOf(R"({"v": 2})"_bson);
	const std::string filteredSource = bytesOf(R"({"keep": 3, "x": 4})"_bson);
	const std::string conditional = bytesOf(R"({"w": 13})"_bson);
	const std::string presentSource = bytesOf(R"({"o": 7})"_bson);
	const std::map<std::string, int> map{{"m", 5}};
	const Owner owner{"ops", 6};
	const std::optional<DocumentView> present = DocumentView{std::span<const char>(presentSource)};
	const std::optional<DocumentView> absent;

	Document expected;
	expected.add("a", 0);
	expected.add("s", 1);
	expected.add("v", 2);
	expected.add("keep", 3);
	expected.add("m", 5);
	expected.add("name", "ops"s);
	expected.add("level", 6);
	expected.add("l", 8);
	expected.add("c", 9);
	expected.add("o", 7);
	expected.add("p", 10);
	expected.add("w", 13);
	expected.addNewDocument("q").add("in", 11);
	expected.add("z", 12);

	const auto built = R"({"a": 0, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "q": {?}, "z": 12})"_bson(source,
		DocumentView{std::span<const char>(viewed)}, filtered(DocumentView{std::span<const char>(filteredSource)}, except("x")), map, owner,
		R"({"l": ?})"_bson(8), R"({"c": 9})"_bson, absent, present, when(false, source), std::pair<std::string, int>("p", 10),
		when(true, DocumentView{std::span<const char>(conditional)}),
		[](SubDocument& document) { document.add("in", 11); });

	assertEqual(hex(expected), hex(built));
}


void BuilderCompatibilityTest::checkDeleteIn(std::size_t count)
{
	std::vector<Poco::UUID> ids;
	ids.reserve(count);
	for (std::size_t i = 0; i < count; ++i)
		ids.push_back(uuidAt(static_cast<Poco::UInt32>(i)));

	Document expected;
	Array& in = expected.addNewDocument("q").addNewDocument("_id").addNewArray("$in");
	for (const Poco::UUID& id: ids)
		in.add(binaryOf(id));
	expected.add("limit", 0);

	const auto fromRange = R"({"q": {"_id": {"$in": ?}}, "limit": 0})"_bson(ids);
	const auto fromCallable = R"({"q": {"_id": {"$in": ?}}, "limit": 0})"_bson(
		[&](SubArray& items) { for (const Poco::UUID& id: ids) items.add(id); });

	const std::string expectedHex = hex(expected);
	assertEqual(expectedHex, hex(fromRange));
	assertEqual(expectedHex, hex(fromCallable));
}


CppUnit::Test* BuilderCompatibilityTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("BuilderCompatibilityTest");

	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testFindBodySameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testUpdateStatementSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testAggregatePipelineSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testPipelinePieces);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testInsertObjectSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testCommonTypesSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testDeleteInThreeIdsSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testDeleteInThousandIdsSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testDeleteInThousandAndOneIdsSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testEveryValueTypeSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testWriteDocumentSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testFieldsSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testExtractReadsDocumentBytes);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testPlainValuesSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testStringEscapesSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testIntegersAndDoublesSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testObjectIdWrapperSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testDateWrapperSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testNumberIntAndNumberLongWrappersSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testNumberDoubleWrapperSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testNumberDecimalWrapperSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testBinaryWrapperSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testUuidWrapperSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testRegularExpressionWrapperSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testTimestampWrapperSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testMinKeyAndMaxKeyWrappersSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testCodeWrapperSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testWrappersInArraysAndNestedDocumentsSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testWrapperLookalikesSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testScalarPlaceholdersSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testContainerPlaceholdersSameBytesAsDocument);
	CppUnit_addTest(pSuite, BuilderCompatibilityTest, testMemberPlaceholdersSameBytesAsDocument);

	return pSuite;
}
