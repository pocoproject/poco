//
// BSONTest.cpp
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "BSONTest.h"
#include "TestDocuments.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/Database.h"
#include "Poco/MongoDB/Decimal128.h"
#include "Poco/MongoDB/MaxKey.h"
#include "Poco/MongoDB/MinKey.h"
#include "Poco/MongoDB/ObjectId.h"
#include "Poco/MongoDB/OpMsgCursor.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/MongoDB/PoolableConnectionFactory.h"
#include "Poco/MongoDB/ReadPreference.h"
#include "Poco/MongoDB/RegularExpression.h"
#include "Poco/MongoDB/ServerDescription.h"
#include "Poco/MongoDB/JavaScriptCode.h"
#include "Poco/BSON/Decode.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Encode.h"
#include "Poco/BSON/Writer.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/BinaryReader.h"
#include "Poco/BinaryWriter.h"
#include "Poco/Buffer.h"
#include "Poco/Exception.h"
#include "Poco/DateTime.h"
#include "Poco/HexBinaryEncoder.h"
#include "Poco/Timespan.h"
#include "Poco/UTF8Encoding.h"
#include "Poco/UUID.h"
#include "Poco/UUIDGenerator.h"
#include <array>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string_view>
#include <iostream>
#include <type_traits>
#include <typeinfo>
#include <utility>
#include <vector>


using namespace Poco::MongoDB;
using namespace Poco::BSON::Literals;
using namespace std::string_literals;


static_assert(std::is_nothrow_move_constructible_v<OpMsgMessage> && std::is_nothrow_move_assignable_v<OpMsgMessage>);
static_assert(std::is_nothrow_move_constructible_v<Array> && std::is_nothrow_move_assignable_v<Array>);


namespace
{
	std::string int64LE(Poco::Int64 value)
	{
		std::ostringstream os;
		Poco::BinaryWriter writer(os, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		writer << value;
		writer.flush();
		return os.str();
	}

	[[nodiscard]] std::string hex(const Binary& binary)
	{
		std::ostringstream os;
		Poco::HexBinaryEncoder encoder(os);
		encoder << binary.toRawString();
		encoder.close();
		return os.str();
	}

	const Poco::UUID TEST_UUID("00112233-4455-6677-8899-aabbccddeeff");
}


BSONTest::BSONTest(const std::string& name):
	CppUnit::TestCase("BSON")
{
}


BSONTest::~BSONTest() = default;


void BSONTest::setUp()
{
}


void BSONTest::tearDown()
{
}


void BSONTest::testDocumentAddGet()
{
	Document::Ptr doc = new Document();

	// Test adding and getting various types
	doc->add("string"s, "test"s);
	doc->add("int32"s, static_cast<Poco::Int32>(42));
	doc->add("int64"s, static_cast<Poco::Int64>(9876543210LL));
	doc->add("double"s, 3.14159);
	doc->add("bool"s, true);

	assertEqual(doc->get<std::string>("string"), "test");
	assertEqual(doc->get<Poco::Int32>("int32"), 42);
	assertEqual(doc->get<Poco::Int64>("int64"), 9876543210LL);
	assertEqual(doc->get<double>("double"), 3.14159);
	assertEqual(doc->get<bool>("bool"), true);

	// Test get with default value
	assertEqual(doc->get<std::string>("nonexistent", "default"), "default");
	assertEqual(doc->get<Poco::Int32>("nonexistent", 99), 99);
}


void BSONTest::testDocumentExists()
{
	Document::Ptr doc = new Document();
	doc->add("field1"s, "value1"s);
	doc->add("field2"s, 123);

	assertTrue(doc->exists("field1"));
	assertTrue(doc->exists("field2"));
	assertFalse(doc->exists("field3"));
	assertFalse(doc->exists(""));
}


void BSONTest::testDocumentRemove()
{
	Document::Ptr doc = new Document();
	doc->add("field1"s, "value1"s);
	doc->add("field2"s, "value2"s);
	doc->add("field3"s, "value3"s);

	assertEqual(doc->size(), 3);
	assertTrue(doc->exists("field2"));

	assertTrue(doc->remove("field2"s));
	assertEqual(doc->size(), 2);
	assertFalse(doc->exists("field2"));

	// Try to remove non-existent field
	assertFalse(doc->remove("field2"s));
	assertFalse(doc->remove("nonexistent"s));

	// Remaining fields should still exist
	assertTrue(doc->exists("field1"));
	assertTrue(doc->exists("field3"));
}


void BSONTest::testDocumentClear()
{
	Document::Ptr doc = new Document();
	doc->add("field1"s, "value1"s);
	doc->add("field2"s, 123);
	doc->add("field3"s, true);

	assertEqual(doc->size(), 3);
	assertFalse(doc->empty());

	doc->clear();

	assertEqual(doc->size(), 0);
	assertTrue(doc->empty());
	assertFalse(doc->exists("field1"));
	assertFalse(doc->exists("field2"));
	assertFalse(doc->exists("field3"));
}


void BSONTest::testDocumentSize()
{
	Document::Ptr doc = new Document();
	assertEqual(doc->size(), 0);

	doc->add("field1"s, "value1"s);
	assertEqual(doc->size(), 1);

	doc->add("field2"s, 123);
	assertEqual(doc->size(), 2);

	doc->add("field3"s, true);
	assertEqual(doc->size(), 3);

	doc->remove("field2"s);
	assertEqual(doc->size(), 2);

	doc->clear();
	assertEqual(doc->size(), 0);
}


void BSONTest::testDocumentElementNames()
{
	Document::Ptr doc = new Document();
	doc->add("field1"s, "value1"s);
	doc->add("field2"s, 123);
	doc->add("field3"s, true);

	std::vector<std::string> names;
	doc->elementNames(names);

	assertEqual(names.size(), 3);
	assertTrue(std::find(names.begin(), names.end(), "field1") != names.end());
	assertTrue(std::find(names.begin(), names.end(), "field2") != names.end());
	assertTrue(std::find(names.begin(), names.end(), "field3") != names.end());
}


void BSONTest::testNestedDocuments()
{
	Document::Ptr doc = new Document();
	doc->add("name"s, "John"s);

	// Create nested document
	Document::Ptr address = new Document();
	address->add("street"s, "Main St"s);
	address->add("number"s, static_cast<Poco::Int32>(123));
	address->add("city"s, "New York"s);

	doc->add("address"s, address);

	// Verify nested document
	assertTrue(doc->exists("address"));
	Document::Ptr retrievedAddress = doc->get<Document::Ptr>("address");
	assertFalse(retrievedAddress.isNull());
	assertEqual(retrievedAddress->get<std::string>("street"), "Main St");
	assertEqual(retrievedAddress->get<Poco::Int32>("number"), 123);
	assertEqual(retrievedAddress->get<std::string>("city"), "New York");

	// Test addNewDocument
	Document& contact = doc->addNewDocument("contact");
	contact.add("email"s, "john@example.com"s);
	contact.add("phone"s, "+1234567890"s);

	assertTrue(doc->exists("contact"));
	Document::Ptr retrievedContact = doc->get<Document::Ptr>("contact");
	assertEqual(retrievedContact->get<std::string>("email"), "john@example.com");
	assertEqual(retrievedContact->get<std::string>("phone"), "+1234567890");
}


void BSONTest::testDuplicateDocumentMembers()
{
	Document::Ptr doc = new Document();

	// Add duplicate field names
	doc->add("field"s, "first"s);
	doc->add("field"s, "second"s);
	doc->add("field"s, 123);
	doc->add("field"s, "third"s);

	// The last value should be returned when getting by name
	// (due to hash map overwriting)
	assertEqual("third", doc->get<std::string>("field"));

	// Size should be 1 since duplicates are prevented
	assertEqual(1, doc->size());

	// exists should return true
	assertTrue(doc->exists("field"));

	// Removing should remove from both map and vector
	assertTrue(doc->remove("field"s));

	// After removal, exists should return false
	assertFalse(doc->exists("field"));

	// Size should be 0 (the only element was removed)
	assertEqual(0, doc->size());
}


void BSONTest::testDocumentAddElementMerge()
{
	// Copy every element from a source Document into a destination via
	// elementNames() + get() + addElement().
	Document::Ptr base = new Document();
	base->add("name"s, "idx_age"s);
	base->add("unique"s, true);

	Document::Ptr filter = new Document();
	filter->add("age"s, static_cast<Poco::Int32>(18));

	Document::Ptr extras = new Document();
	extras->add("partialFilterExpression"s, filter);
	extras->add("hidden"s, true);

	std::vector<std::string> names;
	extras->elementNames(names);
	for (const auto& name: names)
	{
		Element::Ptr element = extras->get(name);
		assertFalse(element.isNull());
		base->addElement(element);
	}

	assertEqual(static_cast<std::size_t>(4), base->size());
	assertTrue(base->exists("name"));
	assertTrue(base->exists("unique"));
	assertTrue(base->exists("partialFilterExpression"));
	assertTrue(base->exists("hidden"));

	Document::Ptr partial = base->get<Document::Ptr>("partialFilterExpression");
	assertFalse(partial.isNull());
	assertEqual(static_cast<Poco::Int32>(18), partial->get<Poco::Int32>("age"));
	assertEqual(true, base->get<bool>("hidden"));
}


void BSONTest::testLargeDocumentAddElement()
{
	// Large enough for addElement() to look names up in the index.
	constexpr int count = 1000;
	Array::Ptr array = new Array();
	for (int i = 0; i < count; ++i)
		array->add(i);
	assertEqual(static_cast<std::size_t>(count), array->size());
	for (int i = 0; i < count; ++i)
		assertEqual(i, array->get<Poco::Int32>(i));

	// Replacing an element keeps its position.
	array->add("500"s, -1);
	std::vector<std::string> names;
	array->elementNames(names);
	assertEqual(static_cast<std::size_t>(count), names.size());
	assertEqual("500"s, names[500]);
	assertEqual(-1, array->get<Poco::Int32>(500));

	// A name that was removed is appended again.
	assertTrue(array->remove("10"s));
	array->add("10"s, 10);
	names.clear();
	array->elementNames(names);
	assertEqual(static_cast<std::size_t>(count), names.size());
	assertEqual("10"s, names.back());
	assertEqual(10, array->get<Poco::Int32>(10));

	// Elements read from a stream are found when adding to the document.
	std::istringstream stream(serialize(*array));
	Document restored;
	Poco::BinaryReader reader(stream, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	restored.read(reader);
	restored.add("999"s, 1);
	restored.add("new"s, 2);
	assertEqual(static_cast<std::size_t>(count + 1), restored.size());
	assertEqual(1, restored.get<Poco::Int32>("999"s));
	assertEqual(2, restored.get<Poco::Int32>("new"s));
}


void BSONTest::testArray()
{
	Array::Ptr arr = new Array();

	arr->add("First"s);

	Poco::DateTime birthdate;
	birthdate.assign(1969, 3, 9);
	arr->add(birthdate.timestamp());

	arr->add(static_cast<Poco::Int32>(1993));
	arr->add(false);

	// Document-style interface
	arr->add("4", "12.4E");

	assertEqual(arr->size(), 5);
	assertTrue(arr->exists("0"));
	assertTrue(arr->exists("1"));
	assertTrue(arr->exists("2"));
	assertTrue(arr->exists("3"));
	assertTrue(arr->exists("4"));
	assertFalse(arr->exists("5"));

	assertEqual(arr->get<std::string>(0), "First");
	assertEqual(arr->get<Poco::Timestamp>(1).raw(), birthdate.timestamp().raw());
	assertEqual(arr->get<Poco::Int32>(2), 1993);
	assertEqual(arr->get<bool>(3), false);
	assertEqual(arr->get<std::string>(4), "12.4E");

	// Document-style interface
	assertEqual(arr->get<Poco::Int32>("2"), 1993);
	assertEqual(arr->get<std::string>("4"), "12.4E");
}


void BSONTest::testArrayIndexAccess()
{
	Array::Ptr arr = new Array();

	arr->add("zero"s);
	arr->add("one"s);
	arr->add("two"s);

	assertEqual(arr->size(), 3);
	assertEqual(arr->get<std::string>(0), "zero");
	assertEqual(arr->get<std::string>(1), "one");
	assertEqual(arr->get<std::string>(2), "two");

	// Test with default value
	assertEqual(arr->get<std::string>(3, "default"), "default");
	assertEqual(arr->get<std::string>(10, "default"), "default");

	// Test isType
	assertTrue(arr->isType<std::string>(0));
	assertTrue(arr->isType<std::string>(1));
	assertFalse(arr->isType<Poco::Int32>(0));
}


void BSONTest::testArrayGetInteger()
{
	Array::Ptr arr = new Array();
	arr->add(static_cast<Poco::Int32>(32));
	arr->add(static_cast<Poco::Int64>(64));
	arr->add(128.0);
	arr->add("text"s);

	assertEqual(arr->getInteger(0), 32);
	assertEqual(arr->getInteger(1), 64);
	assertEqual(arr->getInteger(2), 128);
	assertEqual(arr->getInteger("1"s), 64);

	try
	{
		static_cast<void>(arr->getInteger(4));
		fail("getInteger() must throw for a missing element");
	}
	catch (const Poco::NotFoundException&)
	{
	}

	try
	{
		static_cast<void>(arr->getInteger(3));
		fail("getInteger() must throw for an element that is not a number");
	}
	catch (const Poco::BadCastException&)
	{
	}
}


void BSONTest::testArrayNested()
{
	Document::Ptr doc = new Document();

	// Create nested array using addNewArray
	Array& tags = doc->addNewArray("tags");
	tags.add("mongodb"s);
	tags.add("database"s);
	tags.add("nosql"s);

	assertTrue(doc->exists("tags"));
	Array::Ptr retrievedTags = doc->get<Array::Ptr>("tags");
	assertFalse(retrievedTags.isNull());
	assertEqual(retrievedTags->size(), 3);
	assertEqual(retrievedTags->get<std::string>(0), "mongodb");
	assertEqual(retrievedTags->get<std::string>(1), "database");
	assertEqual(retrievedTags->get<std::string>(2), "nosql");

	// Create array with mixed types
	Array::Ptr mixed = new Array();
	mixed->add("string"s);
	mixed->add(static_cast<Poco::Int32>(42));
	mixed->add(3.14);
	mixed->add(true);

	doc->add("mixed", mixed);

	Array::Ptr retrievedMixed = doc->get<Array::Ptr>("mixed");
	assertEqual(retrievedMixed->size(), 4);
	assertEqual(retrievedMixed->get<std::string>(0), "string");
	assertEqual(retrievedMixed->get<Poco::Int32>(1), 42);
	assertEqual(retrievedMixed->get<double>(2), 3.14);
	assertEqual(retrievedMixed->get<bool>(3), true);
}


void BSONTest::testDouble()
{
	Document::Ptr doc = new Document();

	doc->add("pi", 3.14159265359);
	doc->add("e", 2.71828182846);
	doc->add("zero", 0.0);
	doc->add("negative", -123.456);
	doc->add("large", 1.7976931348623157e+308);
	doc->add("small", 2.2250738585072014e-308);

	assertEqual(doc->get<double>("pi"), 3.14159265359);
	assertEqual(doc->get<double>("e"), 2.71828182846);
	assertEqual(doc->get<double>("zero"), 0.0);
	assertEqual(doc->get<double>("negative"), -123.456);
	assertEqual(doc->get<double>("large"), 1.7976931348623157e+308);
	assertEqual(doc->get<double>("small"), 2.2250738585072014e-308);

	assertTrue(doc->isType<double>("pi"));
	assertFalse(doc->isType<Poco::Int32>("pi"));
}


void BSONTest::testString()
{
	Document::Ptr doc = new Document();

	doc->add("empty", ""s);
	doc->add("simple", "hello"s);
	doc->add("withSpaces", "hello world"s);
	doc->add("withSpecial", "!@#$%^&*()"s);
	doc->add("withNewline", "line1\nline2"s);
	doc->add("withTab", "col1\tcol2"s);
	doc->add("unicode", "Hello \xE4\xB8\x96\xE7\x95\x8C"s);

	// Using const char* overload
	doc->add("literal", "test");

	assertEqual(doc->get<std::string>("empty"), "");
	assertEqual(doc->get<std::string>("simple"), "hello");
	assertEqual(doc->get<std::string>("withSpaces"), "hello world");
	assertEqual(doc->get<std::string>("withSpecial"), "!@#$%^&*()");
	assertEqual(doc->get<std::string>("withNewline"), "line1\nline2");
	assertEqual(doc->get<std::string>("withTab"), "col1\tcol2");
	assertEqual(doc->get<std::string>("unicode"), "Hello \xE4\xB8\x96\xE7\x95\x8C");
	assertEqual(doc->get<std::string>("literal"), "test");

	assertTrue(doc->isType<std::string>("simple"));
}


void BSONTest::testBool()
{
	Document::Ptr doc = new Document();

	doc->add("true", true);
	doc->add("false", false);

	assertEqual(doc->get<bool>("true"), true);
	assertEqual(doc->get<bool>("false"), false);

	assertTrue(doc->isType<bool>("true"));
	assertTrue(doc->isType<bool>("false"));
	assertFalse(doc->isType<Poco::Int32>("true"));
}


void BSONTest::testInt32()
{
	Document::Ptr doc = new Document();

	doc->add("zero", static_cast<Poco::Int32>(0));
	doc->add("positive", static_cast<Poco::Int32>(12345));
	doc->add("negative", static_cast<Poco::Int32>(-12345));
	doc->add("max", std::numeric_limits<Poco::Int32>::max());
	doc->add("min", std::numeric_limits<Poco::Int32>::min());

	assertEqual(doc->get<Poco::Int32>("zero"), 0);
	assertEqual(doc->get<Poco::Int32>("positive"), 12345);
	assertEqual(doc->get<Poco::Int32>("negative"), -12345);
	assertEqual(doc->get<Poco::Int32>("max"), std::numeric_limits<Poco::Int32>::max());
	assertEqual(doc->get<Poco::Int32>("min"), std::numeric_limits<Poco::Int32>::min());

	assertTrue(doc->isType<Poco::Int32>("zero"));
	assertFalse(doc->isType<Poco::Int64>("zero"));
	assertFalse(doc->isType<double>("zero"));
}


void BSONTest::testInt64()
{
	Document::Ptr doc = new Document();

	doc->add("zero", static_cast<Poco::Int64>(0));
	doc->add("positive", static_cast<Poco::Int64>(9876543210LL));
	doc->add("negative", static_cast<Poco::Int64>(-9876543210LL));
	doc->add("max", std::numeric_limits<Poco::Int64>::max());
	doc->add("min", std::numeric_limits<Poco::Int64>::min());

	assertEqual(doc->get<Poco::Int64>("zero"), 0);
	assertEqual(doc->get<Poco::Int64>("positive"), 9876543210LL);
	assertEqual(doc->get<Poco::Int64>("negative"), -9876543210LL);
	assertEqual(doc->get<Poco::Int64>("max"), std::numeric_limits<Poco::Int64>::max());
	assertEqual(doc->get<Poco::Int64>("min"), std::numeric_limits<Poco::Int64>::min());

	assertTrue(doc->isType<Poco::Int64>("zero"));
	assertFalse(doc->isType<Poco::Int32>("zero"));

	// Test getInteger - should handle Int32, Int64, and double
	doc->add("int32val", static_cast<Poco::Int32>(42));
	doc->add("int64val", static_cast<Poco::Int64>(9876543210LL));
	doc->add("doubleval", 123.0);

	assertEqual(doc->getInteger("int32val"), 42);
	assertEqual(doc->getInteger("int64val"), 9876543210LL);
	assertEqual(doc->getInteger("doubleval"), 123);
}


void BSONTest::testGetIntegerDoubleRange()
{
	Document doc;
	doc.add("truncated", 2.9);
	doc.add("lowest", -9223372036854775808.0);
	doc.add("huge", 1e300);
	doc.add("twoTo63", 9223372036854775808.0);
	doc.add("infinity", std::numeric_limits<double>::infinity());
	doc.add("nan", std::numeric_limits<double>::quiet_NaN());

	assertEqual(2, doc.getInteger("truncated"));
	assertEqual(std::numeric_limits<Poco::Int64>::min(), doc.getInteger("lowest"));
	for (const std::string& name: {"huge"s, "twoTo63"s, "infinity"s, "nan"s})
	{
		try
		{
			static_cast<void>(doc.getInteger(name));
			fail("getInteger() must reject the double " + name);
		}
		catch (Poco::RangeException&)
		{
		}
	}

	OpMsgMessage doubleReply;
	doubleReply.body().add("ok", 1.0);
	assertTrue(doubleReply.responseOk());
	OpMsgMessage failedReply;
	failedReply.body().add("ok", 0.0);
	assertFalse(failedReply.responseOk());
	OpMsgMessage int32Reply;
	int32Reply.body().add("ok", Poco::Int32{1});
	assertTrue(int32Reply.responseOk());
	OpMsgMessage int64Reply;
	int64Reply.body().add("ok", Poco::Int64{1});
	assertTrue(int64Reply.responseOk());
}


void BSONTest::testTimestamp()
{
	Document::Ptr doc = new Document();

	Poco::Timestamp now;
	Poco::DateTime dt;
	dt.assign(2023, 6, 15, 10, 30, 45);
	Poco::Timestamp specificTime = dt.timestamp();

	doc->add("now", now);
	doc->add("specific", specificTime);

	Poco::Timestamp retrievedNow = doc->get<Poco::Timestamp>("now");
	Poco::Timestamp retrievedSpecific = doc->get<Poco::Timestamp>("specific");

	assertEqual(retrievedNow.epochMicroseconds(), now.epochMicroseconds());
	assertEqual(retrievedSpecific.epochMicroseconds(), specificTime.epochMicroseconds());

	assertTrue(doc->isType<Poco::Timestamp>("now"));
	assertFalse(doc->isType<Poco::Int64>("now"));
}


void BSONTest::testNull()
{
	Document::Ptr doc = new Document();

	doc->add("nullField", NullValue());

	assertTrue(doc->exists("nullField"));
	assertTrue(doc->isType<NullValue>("nullField"));
	assertFalse(doc->isType<std::string>("nullField"));
	assertFalse(doc->isType<Poco::Int32>("nullField"));
}


void BSONTest::testBSONTimestamp()
{
	Document::Ptr doc = new Document();

	BSONTimestamp ts1;
	ts1.ts = Poco::Timestamp();
	ts1.inc = 1;

	BSONTimestamp ts2;
	Poco::DateTime dt;
	dt.assign(2023, 6, 15, 10, 30, 45);
	ts2.ts = dt.timestamp();
	ts2.inc = 42;

	doc->add("ts1", ts1);
	doc->add("ts2", ts2);

	BSONTimestamp retrieved1 = doc->get<BSONTimestamp>("ts1");
	BSONTimestamp retrieved2 = doc->get<BSONTimestamp>("ts2");

	assertEqual(retrieved1.ts.epochMicroseconds(), ts1.ts.epochMicroseconds());
	assertEqual(retrieved1.inc, 1);
	assertEqual(retrieved2.ts.epochMicroseconds(), ts2.ts.epochMicroseconds());
	assertEqual(retrieved2.inc, 42);

	assertTrue(doc->isType<BSONTimestamp>("ts1"));
}


void BSONTest::testBSONTimestampSerializeDocument()
{
	const struct
	{
		Poco::UInt32 seconds;
		Poco::UInt32 increment;
	} values[] = {
		{0, 0},
		{1700000000, 42},
		// Above INT32_MAX seconds; the increment must not change the seconds.
		{4000000000u, 0xFFFFFFFFu},
	};
	for (const auto& value: values)
	{
		BSONTimestamp timestamp;
		timestamp.ts = Poco::Timestamp(static_cast<Poco::Timestamp::TimeVal>(value.seconds) * Poco::Timestamp::resolution());
		timestamp.inc = value.increment;

		Document::Ptr doc = new Document();
		doc->add("ts"s, timestamp);
		const std::string bytes = serialize(*doc);

		// The value follows the document size, the type and "ts\0":
		// the increment, then the seconds, each a little-endian uint32.
		std::istringstream wire(bytes.substr(8, 8));
		Poco::BinaryReader wireReader(wire, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
		Poco::UInt32 wireIncrement = 0;
		Poco::UInt32 wireSeconds = 0;
		wireReader >> wireIncrement >> wireSeconds;
		assertEqual(static_cast<Poco::UInt32>(value.increment), wireIncrement);
		assertEqual(value.seconds, wireSeconds);

		std::istringstream stream(bytes);
		Document::Ptr restored = new Document();
		Poco::BinaryReader reader(stream, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
		restored->read(reader);
		const BSONTimestamp& result = restored->get<BSONTimestamp>("ts"s);
		assertEqual(timestamp.ts.epochMicroseconds(), result.ts.epochMicroseconds());
		assertEqual(value.increment, result.inc);
	}

	// Times before 1970 or after 2106 do not fit the unsigned 32-bit seconds.
	const Poco::Timestamp::TimeVal outOfRange[] = {
		-Poco::Timestamp::resolution(),
		(static_cast<Poco::Timestamp::TimeVal>(0xFFFFFFFF) + 1) * Poco::Timestamp::resolution()
	};
	for (const auto time: outOfRange)
	{
		BSONTimestamp timestamp;
		timestamp.ts = Poco::Timestamp(time);
		timestamp.inc = 1;
		Document doc;
		doc.add("ts"s, timestamp);
		try
		{
			static_cast<void>(serialize(doc));
			failmsg("expected RangeException for " + std::to_string(time));
		}
		catch (const Poco::RangeException&)
		{
		}
	}
}


void BSONTest::testBinaryGeneric()
{
	Document::Ptr doc = new Document();

	// Test Binary(const std::string&, unsigned char) constructor
	std::string data = "Hello, Binary World!";
	Binary::Ptr bin = new Binary(data, Binary::SUBTYPE_GENERIC);

	doc->add("binary", bin);

	assertTrue(doc->exists("binary"));
	Binary::Ptr retrieved = doc->get<Binary::Ptr>("binary");
	assertFalse(retrieved.isNull());
	assertEqual(static_cast<int>(retrieved->subtype()), static_cast<int>(Binary::SUBTYPE_GENERIC));
	assertEqual(retrieved->toRawString(), data);

	// Verify toString produces quoted Base64 (valid JSON value)
	assertEqual(retrieved->toString(), R"("SGVsbG8sIEJpbmFyeSBXb3JsZCE=")");

	// Test Binary(const char*, unsigned char) constructor with string literal
	Binary::Ptr strLitBin = new Binary("String Literal", Binary::SUBTYPE_GENERIC);
	doc->add("strLitBinary", strLitBin);
	Binary::Ptr retrievedStrLit = doc->get<Binary::Ptr>("strLitBinary");
	assertEqual("String Literal", retrievedStrLit->toRawString());

	// Test Binary(const void*, Int32, unsigned char) constructor with raw data including nulls
	const char* rawData = "Raw\0Data\0Test";
	Binary::Ptr rawBin = new Binary(rawData, 13, Binary::SUBTYPE_GENERIC);
	doc->add("rawBinary", rawBin);

	Binary::Ptr retrievedRaw = doc->get<Binary::Ptr>("rawBinary");
	assertEqual(13, retrievedRaw->buffer().size());
	assertEqual(static_cast<int>(retrievedRaw->subtype()), static_cast<int>(Binary::SUBTYPE_GENERIC));
}


void BSONTest::testBinaryUUID()
{
	Document::Ptr doc = new Document();

	// Create UUID
	Poco::UUIDGenerator generator;
	Poco::UUID uuid = generator.create();
	Binary::Ptr uuidBinary = new Binary(uuid);

	doc->add("uuid", uuidBinary);

	assertTrue(doc->exists("uuid"));
	Binary::Ptr retrieved = doc->get<Binary::Ptr>("uuid");
	assertFalse(retrieved.isNull());
	assertEqual(static_cast<int>(retrieved->subtype()), static_cast<int>(Binary::SUBTYPE_UUID));

	Poco::UUID retrievedUuid = retrieved->uuid();
	assertTrue(uuid == retrievedUuid);

	// Verify toString produces quoted UUID (valid JSON value)
	std::string uuidStr = retrieved->toString();
	assertTrue(uuidStr.front() == '"');
	assertTrue(uuidStr.back() == '"');
	assertTrue(uuidStr.find("UUID(") != std::string::npos);

	// Test with a known UUID
	Poco::UUID knownUuid("550e8400-e29b-41d4-a716-446655440000");
	Binary::Ptr knownBin = new Binary(knownUuid);
	assertEqual(knownBin->toString(), R"--("UUID(550e8400-e29b-41d4-a716-446655440000)")--");

	// Verify document toString with UUID is valid JSON
	Document::Ptr uuidDoc = new Document();
	uuidDoc->add("id"s, knownBin);
	assertEqual(uuidDoc->toString(), R"--({"id":"UUID(550e8400-e29b-41d4-a716-446655440000)"})--");

}


void BSONTest::testBinarySubtypes()
{
	Document::Ptr doc = new Document();

	std::string data = "test data";

	// Test different subtypes
	Binary::Ptr generic = new Binary(data, Binary::SUBTYPE_GENERIC);
	Binary::Ptr function = new Binary(data, Binary::SUBTYPE_FUNCTION);
	Binary::Ptr md5 = new Binary(data, Binary::SUBTYPE_MD5);
	Binary::Ptr encrypted = new Binary(data, Binary::SUBTYPE_ENCRYPTED);
	Binary::Ptr userDefined = new Binary(data, Binary::SUBTYPE_USER_DEFINED);

	doc->add("generic", generic);
	doc->add("function", function);
	doc->add("md5", md5);
	doc->add("encrypted", encrypted);
	doc->add("userDefined", userDefined);

	assertEqual(static_cast<int>(doc->get<Binary::Ptr>("generic")->subtype()), static_cast<int>(Binary::SUBTYPE_GENERIC));
	assertEqual(static_cast<int>(doc->get<Binary::Ptr>("function")->subtype()), static_cast<int>(Binary::SUBTYPE_FUNCTION));
	assertEqual(static_cast<int>(doc->get<Binary::Ptr>("md5")->subtype()), static_cast<int>(Binary::SUBTYPE_MD5));
	assertEqual(static_cast<int>(doc->get<Binary::Ptr>("encrypted")->subtype()), static_cast<int>(Binary::SUBTYPE_ENCRYPTED));
	assertEqual(static_cast<int>(doc->get<Binary::Ptr>("userDefined")->subtype()), static_cast<int>(Binary::SUBTYPE_USER_DEFINED));
}


void BSONTest::testBinaryUUIDRepresentations()
{
	const struct
	{
		Binary::UUIDRepresentation representation;
		unsigned char subtype;
		std::string bytes;
	} cases[] = {
		{Binary::UUIDRepresentation::STANDARD, Binary::SUBTYPE_UUID, "00112233445566778899aabbccddeeff"s},
		{Binary::UUIDRepresentation::PYTHON_LEGACY, Binary::SUBTYPE_UUID_OLD, "00112233445566778899aabbccddeeff"s},
		{Binary::UUIDRepresentation::JAVA_LEGACY, Binary::SUBTYPE_UUID_OLD, "7766554433221100ffeeddccbbaa9988"s},
		{Binary::UUIDRepresentation::CSHARP_LEGACY, Binary::SUBTYPE_UUID_OLD, "33221100554477668899aabbccddeeff"s}
	};
	for (const auto& c: cases)
	{
		const Binary binary(TEST_UUID, c.representation);
		assertEqual(static_cast<int>(c.subtype), static_cast<int>(binary.subtype()));
		assertEqual(c.bytes, hex(binary));
		assertTrue(binary.uuid(c.representation) == TEST_UUID);
	}
	assertTrue(Binary(TEST_UUID).uuid() == TEST_UUID);
}


void BSONTest::testBinaryUUIDRepresentationMismatch()
{
	const auto rejected = [](const Binary& binary, Binary::UUIDRepresentation representation)
		/// Returns true if binary.uuid(representation) throws BadCastException.
	{
		try
		{
			static_cast<void>(binary.uuid(representation));
			return false;
		}
		catch (Poco::BadCastException&)
		{
			return true;
		}
	};

	const Binary standard(TEST_UUID);
	assertTrue(rejected(standard, Binary::UUIDRepresentation::PYTHON_LEGACY));
	assertTrue(rejected(standard, Binary::UUIDRepresentation::JAVA_LEGACY));
	assertTrue(rejected(standard, Binary::UUIDRepresentation::CSHARP_LEGACY));

	const Binary legacy(TEST_UUID, Binary::UUIDRepresentation::JAVA_LEGACY);
	assertTrue(rejected(legacy, Binary::UUIDRepresentation::STANDARD));
	try
	{
		static_cast<void>(legacy.uuid());
		fail("uuid() accepted subtype 0x03");
	}
	catch (Poco::BadCastException&)
	{
	}

	const Binary shortLegacy("0123456789"s, Binary::SUBTYPE_UUID_OLD);
	assertTrue(rejected(shortLegacy, Binary::UUIDRepresentation::PYTHON_LEGACY));
}


void BSONTest::testBinaryUUIDLegacySerializeDocument()
{
	Document doc;
	doc.add("java"s, Binary::Ptr(new Binary(TEST_UUID, Binary::UUIDRepresentation::JAVA_LEGACY)));
	doc.add("csharp"s, Binary::Ptr(new Binary(TEST_UUID, Binary::UUIDRepresentation::CSHARP_LEGACY)));

	std::istringstream istr(serialize(doc));
	Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document copy;
	copy.read(reader);

	const Binary::Ptr java = copy.get<Binary::Ptr>("java"s);
	assertEqual(static_cast<int>(Binary::SUBTYPE_UUID_OLD), static_cast<int>(java->subtype()));
	assertEqual("7766554433221100ffeeddccbbaa9988"s, hex(*java));
	assertTrue(java->uuid(Binary::UUIDRepresentation::JAVA_LEGACY) == TEST_UUID);

	const Binary::Ptr csharp = copy.get<Binary::Ptr>("csharp"s);
	assertEqual(static_cast<int>(Binary::SUBTYPE_UUID_OLD), static_cast<int>(csharp->subtype()));
	assertEqual("33221100554477668899aabbccddeeff"s, hex(*csharp));
	assertTrue(csharp->uuid(Binary::UUIDRepresentation::CSHARP_LEGACY) == TEST_UUID);
}


void BSONTest::testObjectID()
{
	ObjectId oid("536aeebba081de6815000002");
	std::string str2 = oid.toString();
	assertTrue(str2 == "536aeebba081de6815000002");

	// Test in document
	Document::Ptr doc = new Document();
	ObjectId::Ptr oidPtr = new ObjectId("507f1f77bcf86cd799439011");
	doc->add("_id", oidPtr);

	assertTrue(doc->exists("_id"));
	ObjectId::Ptr retrieved = doc->get<ObjectId::Ptr>("_id");
	assertFalse(retrieved.isNull());
	assertEqual(retrieved->toString(), "507f1f77bcf86cd799439011");

	// Verify document toString quotes the ObjectId (valid JSON value)
	assertEqual(doc->toString(), R"({"_id":"507f1f77bcf86cd799439011"})");
}


void BSONTest::testObjectIDTimestamp()
{
	// Create ObjectId with known timestamp
	ObjectId oid("536aeebba081de6815000002");

	Poco::Timestamp ts = oid.timestamp();

	// Verify timestamp is extracted correctly
	// The first 4 bytes of 536aeebb represent the timestamp
	assertTrue(ts.epochTime() > 0);

	// Verify timestamp is reasonable (should be in the past)
	Poco::Timestamp now;
	assertTrue(ts < now);
}


void BSONTest::testRegularExpression()
{
	Document::Ptr doc = new Document();

	RegularExpression::Ptr regex1 = new RegularExpression("^test.*", "i");
	RegularExpression::Ptr regex2 = new RegularExpression("[a-z]+", "");

	doc->add("regex1", regex1);
	doc->add("regex2", regex2);

	assertTrue(doc->exists("regex1"));
	assertTrue(doc->exists("regex2"));

	RegularExpression::Ptr retrieved1 = doc->get<RegularExpression::Ptr>("regex1");
	RegularExpression::Ptr retrieved2 = doc->get<RegularExpression::Ptr>("regex2");

	assertFalse(retrieved1.isNull());
	assertFalse(retrieved2.isNull());

	assertEqual(retrieved1->getPattern(), "^test.*");
	assertEqual(retrieved1->getOptions(), "i");
	assertEqual(retrieved2->getPattern(), "[a-z]+");
	assertEqual(retrieved2->getOptions(), "");

	// Test setPattern and setOptions
	RegularExpression::Ptr regex3 = new RegularExpression();
	regex3->setPattern("\\d+");
	regex3->setOptions("g");

	assertEqual(regex3->getPattern(), "\\d+");
	assertEqual(regex3->getOptions(), "g");

	// Verify document toString quotes the regex (valid JSON value)
	Document::Ptr regexDoc = new Document();
	regexDoc->add("re"s, regex1);
	assertEqual(regexDoc->toString(), R"({"re":"/^test.*/i"})");
}


void BSONTest::testJavaScriptCode()
{
	Document::Ptr doc = new Document();

	JavaScriptCode::Ptr js1 = new JavaScriptCode();
	js1->setCode("function() { return 42; }");

	JavaScriptCode::Ptr js2 = new JavaScriptCode();
	js2->setCode("var x = 10; var y = 20; return x + y;");

	doc->add("js1", js1);
	doc->add("js2", js2);

	assertTrue(doc->exists("js1"));
	assertTrue(doc->exists("js2"));

	JavaScriptCode::Ptr retrieved1 = doc->get<JavaScriptCode::Ptr>("js1");
	JavaScriptCode::Ptr retrieved2 = doc->get<JavaScriptCode::Ptr>("js2");

	assertFalse(retrieved1.isNull());
	assertFalse(retrieved2.isNull());

	assertEqual(retrieved1->getCode(), "function() { return 42; }");
	assertEqual(retrieved2->getCode(), "var x = 10; var y = 20; return x + y;");

	// Verify document toString quotes the JavaScript code (valid JSON value)
	Document::Ptr jsDoc = new Document();
	jsDoc->add("code"s, js1);
	assertEqual(jsDoc->toString(), R"({"code":"function() { return 42; }"})");
}


void BSONTest::testDecimal128Specials()
{
	Decimal128 zero;
	assertFalse(zero.isNaN());
	assertFalse(zero.isInfinite());
	assertFalse(zero.isNegative());
	assertEqual(std::string("0"), zero.toString());

	Decimal128 negZero = Decimal128::negativeZero();
	assertTrue(negZero.isNegative());
	assertEqual(std::string("-0"), negZero.toString());

	Decimal128 nan = Decimal128::nan();
	assertTrue(nan.isNaN());
	assertEqual(std::string("NaN"), nan.toString());

	Decimal128 posInf = Decimal128::positiveInfinity();
	assertTrue(posInf.isInfinite());
	assertFalse(posInf.isNegative());
	assertEqual(std::string("Infinity"), posInf.toString());

	Decimal128 negInf = Decimal128::negativeInfinity();
	assertTrue(negInf.isInfinite());
	assertTrue(negInf.isNegative());
	assertEqual(std::string("-Infinity"), negInf.toString());
}


void BSONTest::testDecimal128FromString()
{
	struct Case
	{
		const char* in;
		const char* out;
	};
	const Case cases[] = {
		{"0",         "0"},
		{"-0",        "-0"},
		{"1",         "1"},
		{"-1",        "-1"},
		{"123",       "123"},
		{"-456",      "-456"},
		{"1.5",       "1.5"},
		{"-1.5",      "-1.5"},
		{"0.1",       "0.1"},
		{"0.0001",    "0.0001"},
		{"1E+5",      "1E+5"},
		{"1.234E+10", "1.234E+10"},
		{"-1E-3",     "-0.001"},
		// Trailing zeros are part of the canonical (coefficient, exponent)
		// pair per the BSON Decimal128 spec and must round-trip.
		{"100",       "100"},
		{"1.10",      "1.10"},
		{"0.10",      "0.10"},
		{"NaN",       "NaN"},
		{"Infinity",  "Infinity"},
		{"-Infinity", "-Infinity"},
		{"inf",       "Infinity"},
		{"-inf",      "-Infinity"}
	};

	for (const Case& c: cases)
	{
		Decimal128 v = Decimal128::fromString(c.in);
		assertEqual(std::string(c.out), v.toString());
	}

	const char* syntaxErrors[] = {
		"not a number",
		"1E",        // exponent indicator with no digits
		"1E+",       // exponent sign with no digits
		"1e-",
		"1.2.3"      // multiple decimal points
	};
	for (const char* bad: syntaxErrors)
	{
		try
		{
			Decimal128::fromString(bad);
			failmsg(std::string("expected SyntaxException for '") + bad + "'");
		}
		catch (const Poco::SyntaxException&) {}
	}

	const char* rangeErrors[] = {
		"12345678901234567890123456789012345",  // 35 digits, > 34 max
		"1E10000"                                // above the largest finite value
	};
	for (const char* bad: rangeErrors)
	{
		try
		{
			Decimal128::fromString(bad);
			failmsg(std::string("expected RangeException for '") + bad + "'");
		}
		catch (const Poco::RangeException&) {}
	}
}


void BSONTest::testDecimal128RoundTrip()
{
	// Round-trip via toString -> fromString -> toString.
	Decimal128 a = Decimal128::fromString("3.14159265358979323846");
	Decimal128 b = Decimal128::fromString(a.toString());
	assertTrue(a == b);
	assertEqual(a.toString(), b.toString());

	// Raw construction round-trips the bits.
	Decimal128 raw(0x0102030405060708ULL, 0x3040000000000000ULL);
	Decimal128 raw2(raw.low(), raw.high());
	assertTrue(raw == raw2);
}


void BSONTest::testDecimal128SerializeDocument()
{
	// Serialize a Document containing a Decimal128 to BSON, then read it
	// back and verify the value survives the round trip.
	Document::Ptr doc = new Document();
	Decimal128::Ptr value = new Decimal128(Decimal128::fromString("3.14159265358979"));
	doc->add("pi"s, value);

	std::stringstream stream;
	Poco::BinaryWriter writer(stream, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	doc->write(writer);
	writer.flush();

	Document::Ptr restored = new Document();
	Poco::BinaryReader reader(stream, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	restored->read(reader);

	assertTrue(restored->exists("pi"));
	Decimal128::Ptr round = restored->get<Decimal128::Ptr>("pi");
	assertFalse(round.isNull());
	assertEqual(value->toString(), round->toString());
	assertTrue(*value == *round);
}


void BSONTest::testMinKeyMaxKeySerializeDocument()
{
	Document::Ptr doc = new Document();
	doc->add("min"s, MinKey{});
	doc->add("max"s, MaxKey{});

	std::stringstream stream;
	Poco::BinaryWriter writer(stream, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	doc->write(writer);
	writer.flush();

	Document::Ptr restored = new Document();
	Poco::BinaryReader reader(stream, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	restored->read(reader);

	assertTrue(restored->exists("min"));
	assertTrue(restored->exists("max"));
	assertTrue(restored->isType<MinKey>("min"));
	assertTrue(restored->isType<MaxKey>("max"));
}


void BSONTest::testAuthMechanismConstants()
{
	// Lock wire strings; these are part of the public API.
	assertEqual(std::string("SCRAM-SHA-1"), Database::AUTH_SCRAM_SHA1);
	assertEqual(std::string("SCRAM-SHA-256"), Database::AUTH_SCRAM_SHA256);
}


void BSONTest::testAuthSCRAM256RejectsNonAscii()
{
	// Non-ASCII password must throw NotImplementedException before any
	// network I/O (SASLprep is not implemented).
	Poco::MongoDB::Database db("test");
	Poco::MongoDB::Connection conn;
	const std::string nonAsciiPassword = "p\xC3\xA9ncil"; // "pencil" with e-acute

	try
	{
		static_cast<void>(db.authenticate(conn, "alice", nonAsciiPassword,
			Poco::MongoDB::Database::AUTH_SCRAM_SHA256));
		failmsg("expected NotImplementedException on non-ASCII password");
	}
	catch (const Poco::NotImplementedException&)
	{
	}
}


namespace
{
	class RecordingSocketFactory: public Poco::MongoDB::Connection::SocketFactory
	{
	public:
		bool secureRequested = false;
		bool called = false;

		Poco::Net::StreamSocket createSocket(const std::string& /*host*/,
			int /*port*/, Poco::Timespan /*connectTimeout*/, bool secure) override
		{
			called = true;
			secureRequested = secure;
			// We don't actually want to open a socket; throw to abort the
			// connect() call after the URI options have been parsed.
			throw Poco::NotImplementedException("Test factory does not connect");
		}
	};
}


void BSONTest::testConnectionURITlsAlias()
{
	// "tls=" and "ssl=" must flip the same internal secure flag.
	auto check = [this](const std::string& uri, bool expectSecure)
	{
		Poco::MongoDB::Connection conn;
		RecordingSocketFactory factory;
		try { conn.connect(uri, factory); }
		catch (const Poco::NotImplementedException&) {}
		assertTrue(factory.called);
		assertEqual(expectSecure, factory.secureRequested);
	};

	check("mongodb://localhost:27017/admin?tls=true", true);
	check("mongodb://localhost:27017/admin?ssl=true", true);
	check("mongodb://localhost:27017/admin",          false);
}


void BSONTest::testDocumentSerialization()
{
	Document::Ptr doc = new Document();
	doc->add("name"s, "John Doe"s);
	doc->add("age", static_cast<Poco::Int32>(30));
	doc->add("salary", 50000.50);
	doc->add("active", true);

	// Serialize to stream
	std::stringstream ss;
	Poco::BinaryWriter writer(ss, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	doc->write(writer);

	// Verify data was written
	assertTrue(ss.str().length() > 0);

	// Deserialize from stream
	ss.seekg(0, std::ios::beg);
	Poco::BinaryReader reader(ss, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document::Ptr doc2 = new Document();
	doc2->read(reader);

	// Verify deserialized document
	assertEqual(doc2->get<std::string>("name"), "John Doe");
	assertEqual(doc2->get<Poco::Int32>("age"), 30);
	assertEqual(doc2->get<double>("salary"), 50000.50);
	assertEqual(doc2->get<bool>("active"), true);
}


void BSONTest::testDocumentDeserialization()
{
	// Create and serialize a document
	Document::Ptr original = new Document();
	original->add("string"s, "test"s);
	original->add("int32"s, static_cast<Poco::Int32>(42));
	original->add("int64"s, static_cast<Poco::Int64>(9876543210LL));
	original->add("double"s, 3.14);
	original->add("bool"s, false);
	original->add("null", NullValue());

	Poco::Timestamp ts;
	original->add("timestamp", ts);

	std::stringstream ss;
	Poco::BinaryWriter writer(ss, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	original->write(writer);

	// Deserialize
	ss.seekg(0, std::ios::beg);
	Poco::BinaryReader reader(ss, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document::Ptr restored = new Document();
	restored->read(reader);

	// Verify all fields
	assertEqual(restored->size(), original->size());
	assertEqual(restored->get<std::string>("string"), "test");
	assertEqual(restored->get<Poco::Int32>("int32"), 42);
	assertEqual(restored->get<Poco::Int64>("int64"), 9876543210LL);
	assertEqual(restored->get<double>("double"), 3.14);
	assertEqual(restored->get<bool>("bool"), false);
	assertTrue(restored->isType<NullValue>("null"));
	// MongoDB timestamps have millisecond precision, not microsecond
	assertEqual(restored->get<Poco::Timestamp>("timestamp").epochTime(), ts.epochTime());
}


void BSONTest::testArraySerialization()
{
	Array::Ptr arr = new Array();
	arr->add("first"s);
	arr->add(static_cast<Poco::Int32>(42));
	arr->add(3.14);
	arr->add(true);

	// Serialize
	std::stringstream ss;
	Poco::BinaryWriter writer(ss, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	arr->write(writer);

	// Deserialize
	ss.seekg(0, std::ios::beg);
	Poco::BinaryReader reader(ss, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Array::Ptr restored = new Array();
	restored->read(reader);

	// Verify
	assertEqual(restored->size(), 4);
	assertEqual(restored->get<std::string>(0), "first");
	assertEqual(restored->get<Poco::Int32>(1), 42);
	assertEqual(restored->get<double>(2), 3.14);
	assertEqual(restored->get<bool>(3), true);
}


void BSONTest::testComplexDocumentSerialization()
{
	// Create complex nested structure
	Document::Ptr doc = new Document();
	doc->add("name"s, "Test Document"s);
	doc->add("version", static_cast<Poco::Int32>(1));

	// Add nested document
	Document::Ptr nested = new Document();
	nested->add("field1"s, "value1"s);
	nested->add("field2"s, static_cast<Poco::Int32>(100));
	doc->add("nested", nested);

	// Add array
	Array::Ptr arr = new Array();
	arr->add("item1"s);
	arr->add("item2"s);
	arr->add("item3"s);
	doc->add("items", arr);

	// Add binary
	Binary::Ptr bin = new Binary("binary data", Binary::SUBTYPE_GENERIC);
	doc->add("binary", bin);

	// Add ObjectId
	ObjectId::Ptr oid = new ObjectId("507f1f77bcf86cd799439011");
	doc->add("_id", oid);

	// Serialize
	std::stringstream ss;
	Poco::BinaryWriter writer(ss, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	doc->write(writer);

	// Deserialize
	ss.seekg(0, std::ios::beg);
	Poco::BinaryReader reader(ss, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document::Ptr restored = new Document();
	restored->read(reader);

	// Verify root fields
	assertEqual("Test Document", restored->get<std::string>("name"));
	assertEqual(1, restored->get<Poco::Int32>("version"));

	// Verify nested document
	Document::Ptr restoredNested = restored->get<Document::Ptr>("nested");
	assertFalse(restoredNested.isNull());
	assertEqual("value1", restoredNested->get<std::string>("field1"));
	assertEqual(100, restoredNested->get<Poco::Int32>("field2"));

	// Verify array
	Array::Ptr restoredArr = restored->get<Array::Ptr>("items");
	assertFalse(restoredArr.isNull());
	assertEqual(3, restoredArr->size());
	assertEqual("item1", restoredArr->get<std::string>(0));
	assertEqual("item2", restoredArr->get<std::string>(1));
	assertEqual("item3", restoredArr->get<std::string>(2));

	// Verify binary
	Binary::Ptr restoredBin = restored->get<Binary::Ptr>("binary");
	assertFalse(restoredBin.isNull());
	assertEqual("binary data", restoredBin->toRawString());

	// Verify ObjectId
	ObjectId::Ptr restoredOid = restored->get<ObjectId::Ptr>("_id");
	assertFalse(restoredOid.isNull());
	assertEqual(restoredOid->toString(), "507f1f77bcf86cd799439011");
}


void BSONTest::testDocumentSameBytesAsWriter()
{
	static constexpr std::array<unsigned char, 3> DATA = {1, 2, 3};
	const Poco::UUID uuid("550e8400-e29b-41d4-a716-446655440000");
	const ObjectId objectId("507f1f77bcf86cd799439011");
	const Poco::Timestamp dateTime(1700000000123456);
	const BSONTimestamp timestamp{Poco::Timestamp::fromEpochTime(1700000000), 7};
	const Decimal128 decimal = Decimal128::fromString("1.5");

	Document document;
	document.add("double"s, 1.5);
	document.add("string"s, "abc"s);
	document.addNewDocument("doc"s).add("i"s, Poco::Int32{1});
	Array::Ptr array = new Array();
	array->add("x"s);
	array->add(true);
	document.add("arr"s, array);
	document.add("bin"s, Binary::Ptr(new Binary(DATA.data(), static_cast<Poco::Int32>(DATA.size()), Binary::SUBTYPE_GENERIC)));
	document.add("uuid"s, Binary::Ptr(new Binary(uuid)));
	document.add("oid"s, ObjectId::Ptr(new ObjectId(objectId)));
	document.add("bool"s, true);
	document.add("date"s, dateTime);
	document.add("null"s, NullValue());
	document.add("regex"s, RegularExpression::Ptr(new RegularExpression("^a.*"s, "i"s)));
	JavaScriptCode::Ptr code = new JavaScriptCode();
	code->setCode("x = 1"s);
	document.add("js"s, code);
	document.add("int32"s, Poco::Int32{-7});
	document.add("ts"s, timestamp);
	document.add("int64"s, Poco::Int64{1} << 40);
	document.add("dec"s, Decimal128::Ptr(new Decimal128(decimal)));
	document.add("max"s, MaxKey{});
	document.add("min"s, MinKey{});

	Poco::BSON::Writer writer;
	const std::size_t start = writer.beginDocument();
	writer.appendDouble("double", 1.5);
	writer.appendString("string", "abc");
	const std::size_t inner = writer.beginDocument("doc");
	writer.appendInt32("i", 1);
	writer.endDocument(inner);
	const std::size_t arrayStart = writer.beginArray("arr");
	writer.appendString("0", "x");
	writer.appendBool("1", true);
	writer.endDocument(arrayStart);
	writer.appendBinary("bin", DATA, Binary::SUBTYPE_GENERIC);
	writer.appendUUID("uuid", uuid);
	writer.appendObjectId("oid", objectId);
	writer.appendBool("bool", true);
	writer.appendDateTime("date", dateTime);
	writer.appendNull("null");
	writer.appendRegularExpression("regex", "^a.*", "i");
	writer.appendJavaScriptCode("js", "x = 1");
	writer.appendInt32("int32", -7);
	writer.appendTimestamp("ts", timestamp);
	writer.appendInt64("int64", Poco::Int64{1} << 40);
	writer.appendDecimal128("dec", decimal);
	writer.appendMaxKey("max");
	writer.appendMinKey("min");
	writer.endDocument(start);

	const std::string expected(writer.bytes().data(), writer.bytes().size());
	assertEqual(serialize(document), expected);

	// Appended after the bytes already in the writer, as a section of a message is.
	Poco::BSON::Writer appended;
	appended.appendByte('\x01');
	document.write(appended);
	assertEqual("\x01"s + expected, std::string(appended.bytes().data(), appended.bytes().size()));
}


void BSONTest::testSimpleDocumentToString()
{
	Document::Ptr doc = new Document();
	doc->add("name"s, "John"s);
	doc->add("age"s, static_cast<Poco::Int32>(30));
	doc->add("active"s, true);

	std::string str = doc->toString();
	assertEqual(str, R"({"name":"John","age":30,"active":true})");

	// Test with indentation
	std::string strIndented = doc->toString(2);
	std::string expected = R"({
  "name" : "John",
  "age" : 30,
  "active" : true
})";
	assertEqual(strIndented, expected);
}


void BSONTest::testNestedDocumentToString()
{
	Document::Ptr doc = new Document();
	doc->add("name"s, "Parent"s);

	Document::Ptr child = new Document();
	child->add("name"s, "Child"s);
	child->add("value"s, static_cast<Poco::Int32>(42));

	doc->add("child"s, child);

	std::string str = doc->toString();
	assertEqual(str, R"({"name":"Parent","child":{"name":"Child","value":42}})");

	// Test with indentation
	std::string strIndented = doc->toString(2);
	std::string expected = R"({
  "name" : "Parent",
  "child" : {
    "name" : "Child",
    "value" : 42
  }
})";
	assertEqual(strIndented, expected);
}


void BSONTest::testDocumentWithArrayToString()
{
	Document::Ptr doc = new Document();
	doc->add("title"s, "Shopping List"s);

	Array::Ptr items = new Array();
	items->add("apples"s);
	items->add("oranges"s);
	items->add("bananas"s);

	doc->add("items"s, items);

	std::string str = doc->toString();
	assertEqual(str, R"({"title":"Shopping List","items":["apples","oranges","bananas"]})");

	// Test with indentation
	std::string strIndented = doc->toString(2);
	std::string expected = R"({
  "title" : "Shopping List",
  "items" : [
    "apples",
    "oranges",
    "bananas"
  ]
})";
	assertEqual(strIndented, expected);
}


void BSONTest::testComplexDocumentToString()
{
	Document::Ptr doc = new Document();
	doc->add("name"s, "Complex Document"s);
	doc->add("version"s, static_cast<Poco::Int32>(1));
	doc->add("enabled"s, true);
	doc->add("score"s, 98.5);

	// Add nested document
	Document::Ptr metadata = new Document();
	metadata->add("author"s, "Test User"s);
	metadata->add("created"s, static_cast<Poco::Int64>(1234567890LL));
	doc->add("metadata"s, metadata);

	// Add array
	Array::Ptr tags = new Array();
	tags->add("test"s);
	tags->add("sample"s);
	tags->add("bson"s);
	doc->add("tags"s, tags);

	// Add nested array in nested document
	Document::Ptr config = new Document();
	Array::Ptr options = new Array();
	options->add("option1"s);
	options->add("option2"s);
	config->add("options"s, options);
	doc->add("config"s, config);

	std::string str = doc->toString();
	assertEqual(str, R"({"name":"Complex Document","version":1,"enabled":true,"score":98.5,"metadata":{"author":"Test User","created":1234567890},"tags":["test","sample","bson"],"config":{"options":["option1","option2"]}})");

	// Test with indentation
	std::string strIndented = doc->toString(2);
	std::string expected = R"({
  "name" : "Complex Document",
  "version" : 1,
  "enabled" : true,
  "score" : 98.5,
  "metadata" : {
    "author" : "Test User",
    "created" : 1234567890
  },
  "tags" : [
    "test",
    "sample",
    "bson"
  ],
  "config" : {
    "options" : [
      "option1",
      "option2"
    ]
  }
})";
	assertEqual(strIndented, expected);
}


void BSONTest::testToStringIndentation()
{
	Document::Ptr doc = new Document();
	doc->add("field1"s, "value1"s);

	Document::Ptr nested1 = new Document();
	nested1->add("field2"s, "value2"s);

	Document::Ptr nested2 = new Document();
	nested2->add("field3"s, "value3"s);
	nested1->add("nested"s, nested2);

	doc->add("nested"s, nested1);

	// Test with no indentation
	std::string str0 = doc->toString(0);
	assertEqual(str0, R"({"field1":"value1","nested":{"field2":"value2","nested":{"field3":"value3"}}})");

	// Test with 2-space indentation
	std::string str2 = doc->toString(2);
	std::string expected2 = R"({
  "field1" : "value1",
  "nested" : {
    "field2" : "value2",
    "nested" : {
      "field3" : "value3"
    }
  }
})";
	assertEqual(str2, expected2);

	// Test with 4-space indentation
	std::string str4 = doc->toString(4);
	std::string expected4 = R"({
    "field1" : "value1",
    "nested" : {
      "field2" : "value2",
      "nested" : {
        "field3" : "value3"
      }
    }
  })";
	assertEqual(str4, expected4);
}


void BSONTest::testArrayToString()
{
	Array::Ptr arr = new Array();
	arr->add("first"s);
	arr->add(static_cast<Poco::Int32>(42));
	arr->add(3.14);
	arr->add(true);
	arr->add(false);

	std::string str = arr->toString();
	assertEqual(str, R"(["first",42,3.14,true,false])");

	// Test with indentation
	std::string strIndented = arr->toString(2);
	std::string expected = R"([
  "first",
  42,
  3.14,
  true,
  false
])";
	assertEqual(strIndented, expected);

	// Test with nested array
	Array::Ptr outer = new Array();
	outer->add("outer"s);

	Array::Ptr inner = new Array();
	inner->add("inner1"s);
	inner->add("inner2"s);

	outer->add(inner);

	std::string strNested = outer->toString();
	assertEqual(strNested, R"(["outer",["inner1","inner2"]])");

	// Test nested array with indentation
	std::string strNestedIndented = outer->toString(2);
	std::string expectedNested = R"([
  "outer",
  [
    "inner1",
    "inner2"
  ]
])";
	assertEqual(strNestedIndented, expectedNested);
}


void BSONTest::testToStringEscapesNames()
{
	const std::string name = "a\"b\\c\n"s;
	Document document;
	document.add(name, 1);
	document.addNewDocument("nested"s).add(name, 2);

	assertEqual(R"({"a\"b\\c\n":1,"nested":{"a\"b\\c\n":2}})"s, document.toString());
	assertEqual(R"({
  "a\"b\\c\n" : 1,
  "nested" : {
    "a\"b\\c\n" : 2
  }
})"s, document.toString(2));

	// Every position of a name of 20 bytes.
	const std::vector<std::pair<char, std::string>> escapes {
		{ '"', R"(\")"s }, { '\\', R"(\\)"s }, { '\x01', R"(\u0001)"s }, { '\x1F', R"(\u001F)"s }
	};
	const std::string plainName(20, 'n');
	for (std::size_t position = 0; position < plainName.size(); ++position)
	{
		for (const auto& [character, escaped]: escapes)
		{
			std::string escapedName = plainName;
			escapedName[position] = character;
			Document positions;
			positions.add(escapedName, 1);
			assertEqual("{\""s + plainName.substr(0, position) + escaped + plainName.substr(position + 1) + "\":1}"s,
				positions.toString());
		}
	}

	// DEL and the bytes of a UTF-8 sequence are not escaped.
	const std::string unescapedName = "n\x7F\xC3\xA9 in a name of 26 bytes"s;
	Document unescaped;
	unescaped.add(unescapedName, 1);
	assertEqual("{\""s + unescapedName + "\":1}"s, unescaped.toString());
}


void BSONTest::testToStringNonFiniteDouble()
{
	constexpr double QUIET_NAN = std::numeric_limits<double>::quiet_NaN();
	constexpr double POSITIVE_INFINITY = std::numeric_limits<double>::infinity();

	Document document;
	document.add("a"s, QUIET_NAN);
	document.add("b"s, POSITIVE_INFINITY);
	document.add("c"s, -POSITIVE_INFINITY);
	document.add("d"s, 1.5);
	assertEqual(R"({"a":{"$numberDouble": "NaN"},"b":{"$numberDouble": "Infinity"},"c":{"$numberDouble": "-Infinity"},"d":1.5})"s,
		document.toString());

	Array array;
	array.add(QUIET_NAN);
	array.add(POSITIVE_INFINITY);
	array.add(-POSITIVE_INFINITY);
	assertEqual(R"([{"$numberDouble": "NaN"},{"$numberDouble": "Infinity"},{"$numberDouble": "-Infinity"}])"s, array.toString());
}


void BSONTest::testToStringEscapesNullCharacter()
{
	const std::string text("a\0b", 3);
	JavaScriptCode::Ptr code = new JavaScriptCode();
	code->setCode(text);

	Document document;
	document.add("s"s, text);
	document.add("js"s, code);
	assertEqual(R"({"s":"a\u0000b","js":"a\u0000b"})"s, document.toString());
}


void BSONTest::testGetNonExistent()
{
	Document::Ptr doc = new Document();
	doc->add("existing", "value"s);

	// Test get throws NotFoundException
	try
	{
		doc->get<std::string>("nonexistent");
		fail("Should have thrown NotFoundException");
	}
	catch (Poco::NotFoundException&)
	{
		// Expected
	}

	// Test get with default doesn't throw
	std::string value = doc->get<std::string>("nonexistent", "default");
	assertEqual(value, "default");

	// Test getInteger throws NotFoundException
	try
	{
		static_cast<void>(doc->getInteger("nonexistent"));
		fail("Should have thrown NotFoundException");
	}
	catch (Poco::NotFoundException&)
	{
		// Expected
	}
}


void BSONTest::testBadCast()
{
	Document::Ptr doc = new Document();
	doc->add("string"s, "not a number"s);
	doc->add("number"s, static_cast<Poco::Int32>(42));

	// Try to get string as number
	try
	{
		doc->get<Poco::Int32>("string");
		fail("Should have thrown BadCastException");
	}
	catch (Poco::BadCastException&)
	{
		// Expected
	}

	// Try to get number as string
	try
	{
		doc->get<std::string>("number");
		fail("Should have thrown BadCastException");
	}
	catch (Poco::BadCastException&)
	{
		// Expected
	}

	// Test get with default doesn't throw on type mismatch
	Poco::Int32 num = doc->get<Poco::Int32>("string", 999);
	assertEqual(num, 999);
}


void BSONTest::testInvalidObjectID()
{
	// Test invalid hex string (wrong length)
	try
	{
		ObjectId oid("invalid");
		fail("Should have thrown exception for invalid ObjectId");
	}
	catch (Poco::Exception&)
	{
		// Expected
	}

	// Test invalid hex string (correct length but invalid chars)
	try
	{
		ObjectId oid("zzzzzzzzzzzzzzzzzzzzzzzz");
		fail("Should have thrown exception for invalid ObjectId");
	}
	catch (Poco::Exception&)
	{
		// Expected
	}

	// Test valid ObjectId
	ObjectId validOid("507f1f77bcf86cd799439011");
	assertEqual(validOid.toString(), "507f1f77bcf86cd799439011");
}


void BSONTest::testEmptyDocument()
{
	Document::Ptr doc = new Document();

	assertTrue(doc->empty());
	assertEqual(doc->size(), 0);

	// Test serialization of empty document
	std::stringstream ss;
	Poco::BinaryWriter writer(ss, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	doc->write(writer);

	// Deserialize
	ss.seekg(0, std::ios::beg);
	Poco::BinaryReader reader(ss, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document::Ptr restored = new Document();
	restored->read(reader);

	assertTrue(restored->empty());
	assertEqual(restored->size(), 0);
}


namespace
{
	[[nodiscard]] std::string overlongStringDocument()
		/// Returns a document whose string s states a length that reaches past the document.
	{
		return bsonDocument(element('\x02', "s"s, int32LE(100) + "ab"s + std::string(1, '\0')));
	}

	std::string sequenceSection(const std::string& identifier, const std::string& documents)
	{
		return std::string(1, '\1') + int32LE(static_cast<Poco::Int32>(4 + identifier.size() + 1 + documents.size())) +
			identifier + std::string(1, '\0') + documents;
	}

	void readFromString(OpMsgMessage& message, const std::string& bytes)
	{
		std::istringstream istr(bytes);
		message.read(istr);
	}

	template <typename E>
	std::string readFailure(const std::string& message)
		/// Returns an empty string if reading the message throws exactly E,
		/// otherwise a description of what happened.
	{
		OpMsgMessage response;
		try
		{
			readFromString(response, message);
		}
		catch (const Poco::Exception& e)
		{
			if (typeid(e) == typeid(E))
				return std::string();
			return std::string("unexpected ") + e.name() + ": " + e.displayText();
		}
		return "accepted"s;
	}

	[[nodiscard]] std::string sendToString(OpMsgMessage& message)
	{
		std::ostringstream ostr;
		message.send(ostr);
		return ostr.str();
	}

	[[nodiscard]] bool sendRejected(OpMsgMessage& message)
		/// Returns true if sending message throws InvalidArgumentException without output.
	{
		std::ostringstream ostr;
		try
		{
			message.send(ostr);
		}
		catch (Poco::InvalidArgumentException&)
		{
			return ostr.str().empty();
		}
		return false;
	}

	template <typename E, typename F>
	[[nodiscard]] bool rejectedUnchanged(OpMsgMessage& message, F add)
		/// Returns true if add(message) throws E and leaves the documents and the bytes that
		/// message sends unchanged.
	{
		const std::size_t count = message.documentCount();
		const std::string before = sendToString(message);
		try
		{
			add(message);
		}
		catch (E&)
		{
			return message.documentCount() == count && sendToString(message) == before;
		}
		return false;
	}

	[[nodiscard]] Document idDocument(Poco::Int32 id)
		/// Returns the document {_id: id}.
	{
		Document document;
		document.add("_id"s, id);
		return document;
	}

	// A test whose peer does not answer fails instead of waiting forever.
	const Poco::Timespan SOCKET_TIMEOUT(5, 0);

	[[nodiscard]] std::string markerReply(const std::string& marker)
		/// Returns a reply whose body is {ok: 1.0, marker: marker}.
	{
		Document body;
		body.add("ok"s, 1.0);
		body.add("marker"s, marker);
		return opMsg(bodySection(serialize(body)));
	}

	[[nodiscard]] std::string batchReply(const std::string& batchName, const std::string& sequence)
		/// Returns a reply with the document sequence sequence and a cursor whose batch
		/// holds {b: 2}, a number and {c: 3}.
	{
		Document b;
		b.add("b"s, 2);
		Document c;
		c.add("c"s, 3);
		Document body;
		Document& cursor = body.addNewDocument("cursor"s);
		Array& batch = cursor.addNewArray(batchName);
		batch.add(Document::Ptr(new Document(b)));
		batch.add(5);
		batch.add(Document::Ptr(new Document(c)));
		cursor.add("id"s, static_cast<Poco::Int64>(0));
		cursor.add("ns"s, "db.c"s);
		body.add("ok"s, 1.0);
		const std::string sections = sequence.empty() ? bodySection(serialize(body)) :
			sequenceSection("documents"s, sequence) + bodySection(serialize(body));
		return opMsg(sections);
	}
}


void BSONTest::testOpMsgReadBodyAbove16MB()
{
	// The largest two-document getMore batch the server builds (16,777,156 bytes of
	// documents) with a namespace of 255 bytes: the reply body is 16,777,484 bytes.
	Document body;
	Document& cursor = body.addNewDocument("cursor"s);
	Array& batch = cursor.addNewArray("nextBatch"s);
	batch.add(sizedDocument(0, 22));
	batch.add(sizedDocument(1, 16777156 - 22));
	cursor.add("id"s, static_cast<Poco::Int64>(0));
	cursor.add("ns"s, std::string(255, 'n'));
	body.add("ok"s, 1.0);
	const std::string bodyBytes = serialize(body);
	assertEqual(16777484, static_cast<int>(bodyBytes.size()));

	OpMsgMessage response;
	std::istringstream istr(opMsg(bodySection(bodyBytes)));
	response.read(istr);
	assertTrue(response.responseOk());
	assertEqual(2, static_cast<int>(response.responseDocuments().size()));
	assertEqual(16777156 - 44, static_cast<int>(response.responseDocuments()[1]->get<Binary::Ptr>("p"s)->buffer().size()));
}


void BSONTest::testOpMsgReadDocumentAbove16MB()
{
	// Oplog entries and documents stored with allowDocumentsGreaterThanMaxUserSize reach
	// 16 MiB + 16 KiB; a standalone MongoDB 8.2 with that parameter stores and returns
	// documents of 20 MiB.
	for (const Poco::Int32 size: {16793600, 20 * 1024 * 1024})
	{
		Document body;
		Document& cursor = body.addNewDocument("cursor"s);
		cursor.addNewArray("firstBatch"s).add(sizedDocument(1, size));
		cursor.add("id"s, static_cast<Poco::Int64>(0));
		cursor.add("ns"s, "db.c"s);
		body.add("ok"s, 1.0);

		OpMsgMessage response;
		std::istringstream istr(opMsg(bodySection(serialize(body))));
		response.read(istr);
		assertEqual(1, static_cast<int>(response.responseDocuments().size()));
		assertEqual(size - 22, static_cast<int>(response.responseDocuments()[0]->get<Binary::Ptr>("p"s)->buffer().size()));
	}

	Document body;
	body.add("s"s, std::string(32 * 1024 * 1024, 'x'));
	body.add("ok"s, 1.0);
	OpMsgMessage response;
	std::istringstream istr(opMsg(bodySection(serialize(body))));
	response.read(istr);
	assertEqual(32 * 1024 * 1024, static_cast<int>(response.body().get<std::string>("s"s).size()));
}


void BSONTest::testOpMsgReadSectionOrderAndChecksum()
{
	Document one;
	one.add("a"s, 1);
	const std::string doc = serialize(one);
	Document ok;
	ok.add("ok"s, 1.0);
	const std::string body = bodySection(serialize(ok));

	// A document sequence may precede the body.
	OpMsgMessage response;
	std::istringstream istr(opMsg(sequenceSection("documents"s, doc + doc) + body));
	response.read(istr);
	assertTrue(response.responseOk());
	assertEqual(2, static_cast<int>(response.responseDocuments().size()));

	// The checksum follows the sections and is not parsed as one.
	OpMsgMessage withChecksum;
	std::istringstream istr2(opMsg(body + int32LE(0x12345678), OpMsgMessage::MSG_CHECKSUM_PRESENT));
	withChecksum.read(istr2);
	assertTrue(withChecksum.responseOk());
}


void BSONTest::testDocumentReadLargeStandalone()
{
	std::istringstream istr(serialize(*sizedDocument(1, 20 * 1024 * 1024)));
	Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document copy;
	copy.read(reader);
	assertEqual(20 * 1024 * 1024 - 22, static_cast<int>(copy.get<Binary::Ptr>("p"s)->buffer().size()));

	std::istringstream tooLarge(int32LE(MAX_MESSAGE_SIZE_BYTES + 1) + std::string(1, '\0'));
	Poco::BinaryReader tooLargeReader(tooLarge, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document rejected;
	try
	{
		rejected.read(tooLargeReader);
		fail("document larger than MAX_MESSAGE_SIZE_BYTES accepted");
	}
	catch (Poco::DataFormatException&)
	{
	}
}


void BSONTest::testOpMsgReadRejectsMalformedLengths()
{
	using Poco::DataFormatException;
	const std::string none;
	const std::string nul(1, '\0');
	const std::string int32Element = element('\x10', "i"s, int32LE(1));
	auto reply = [](const std::string& document) { return opMsg(bodySection(document)); };

	// Document size below the minimum, beyond the message, beyond the parent document
	assertEqual(none, readFailure<DataFormatException>(reply(int32LE(4) + nul)));
	assertEqual(none, readFailure<DataFormatException>(reply(int32LE(100) + int32Element + nul)));
	assertEqual(none, readFailure<DataFormatException>(reply(bsonDocument(element('\x03', "d"s, int32LE(50) + nul)))));
	// Terminator before the declared size, or missing at it
	assertEqual(none, readFailure<DataFormatException>(reply(int32LE(13) + int32Element + nul + nul)));
	assertEqual(none, readFailure<DataFormatException>(reply(int32LE(12) + int32Element + "X"s)));
	// String of length 0, beyond its document, of 2 GiB, without terminating null character
	assertEqual(none, readFailure<DataFormatException>(reply(bsonDocument(element('\x02', "s"s, int32LE(0) + nul)))));
	assertEqual(none, readFailure<DataFormatException>(reply(overlongStringDocument())));
	assertEqual(none, readFailure<DataFormatException>(reply(bsonDocument(element('\x02', "s"s, int32LE(0x7FFFFFFF) + "ab"s + nul)))));
	assertEqual(none, readFailure<DataFormatException>(reply(bsonDocument(element('\x02', "s"s, int32LE(3) + "abc"s)))));
	// Binary of negative length or beyond its document
	assertEqual(none, readFailure<DataFormatException>(reply(bsonDocument(element('\x05', "b"s, int32LE(-1) + nul)))));
	assertEqual(none, readFailure<DataFormatException>(reply(bsonDocument(element('\x05', "b"s, int32LE(100) + nul + "xy"s)))));
	// Element name and regular expression without terminating null character
	assertEqual(none, readFailure<DataFormatException>(reply(bsonDocument("\x10" "abc"s))));
	assertEqual(none, readFailure<DataFormatException>(reply(bsonDocument(element('\x0B', "r"s, "pattern"s)))));
	// Value shorter than its type
	assertEqual(none, readFailure<DataFormatException>(reply(bsonDocument(element('\x12', "l"s, int32LE(1))))));
}


void BSONTest::testOpMsgReadRejectsBadFraming()
{
	// Only what would make parsing read past the message or allocate without bound is
	// rejected; replies are otherwise expected to be valid.
	using Poco::DataFormatException;
	const std::string none;
	const std::string nul(1, '\0');
	Document ok;
	ok.add("ok"s, 1.0);
	const std::string doc = serialize(ok);
	const std::string body = bodySection(doc);

	// Message length below the header and the flags, negative, above MAX_MESSAGE_SIZE_BYTES
	assertEqual(none, readFailure<DataFormatException>(opMsgWithLength(19, int32LE(0) + body)));
	assertEqual(none, readFailure<DataFormatException>(opMsgWithLength(-1, int32LE(0) + body)));
	assertEqual(none, readFailure<DataFormatException>(opMsgWithLength(MAX_MESSAGE_SIZE_BYTES + 1, int32LE(0) + body)));
	// Stream ends before the declared length
	assertEqual(none, readFailure<Poco::IOException>(opMsgWithLength(100, int32LE(0) + body)));
	// Unknown section kind, whose size cannot be known
	assertEqual(none, readFailure<DataFormatException>(opMsg(body + std::string(1, '\x02') + doc)));
	// Document sequence too small, beyond the message, not filled by its documents,
	// with an unterminated identifier
	assertEqual(none, readFailure<DataFormatException>(opMsg(body + std::string(1, '\x01') + int32LE(4))));
	assertEqual(none, readFailure<DataFormatException>(opMsg(body + std::string(1, '\x01') + int32LE(1000) + "documents"s + nul + doc)));
	assertEqual(none, readFailure<DataFormatException>(opMsg(body + sequenceSection("documents"s, doc + "xyz"s))));
	assertEqual(none, readFailure<DataFormatException>(opMsg(body + std::string(1, '\x01') + int32LE(8) + "docu"s)));
	// The body, or the last document of a sequence, reaching into the checksum
	assertEqual(none, readFailure<DataFormatException>(opMsg(body, OpMsgMessage::MSG_CHECKSUM_PRESENT)));
	assertEqual(none, readFailure<DataFormatException>(opMsg(body + sequenceSection("documents"s, doc), OpMsgMessage::MSG_CHECKSUM_PRESENT)));
	// An opcode other than OP_MSG
	assertEqual(none, readFailure<DataFormatException>(opMsg(body, 0, 2012)));
	// No section at all, and a document sequence without a body section
	assertEqual(none, readFailure<DataFormatException>(opMsg(""s)));
	assertEqual(none, readFailure<DataFormatException>(opMsg(sequenceSection("documents"s, doc))));
	// More than one body section
	assertEqual(none, readFailure<DataFormatException>(opMsg(body + body)));
	// A document sequence kind byte followed by too few bytes for its size
	assertEqual(none, readFailure<DataFormatException>(opMsg(body + "\x01"s)));
	assertEqual(none, readFailure<DataFormatException>(opMsg(body + "\x01"s + "a"s)));
	assertEqual(none, readFailure<DataFormatException>(opMsg(body + "\x01"s + "ab"s)));
	// An identifier that is terminated outside its own section
	assertEqual(none, readFailure<DataFormatException>(opMsg("\x01"s + int32LE(13) + "documents"s + nul + body)));
}


void BSONTest::testOpMsgReadClearsMessage()
{
	// A reused message must never hold parts of two responses.
	Document one;
	one.add("a"s, 1);
	Document ok;
	ok.add("ok"s, 1.0);

	OpMsgMessage response;
	response.body().add("stale"s, 2);
	response.addDocument(one);

	std::istringstream istr(opMsg(bodySection(serialize(ok)) + sequenceSection("documents"s, serialize(one))));
	response.read(istr);

	assertEqual(static_cast<std::size_t>(1), response.body().size());
	assertTrue(response.responseOk());
	assertFalse(response.body().exists("stale"s));
	assertEqual(static_cast<std::size_t>(0), response.documentCount());
	assertEqual(static_cast<std::size_t>(1), response.responseDocuments().size());
	assertEqual(1, response.responseDocuments()[0]->get<Poco::Int32>("a"s));
}


void BSONTest::testDocumentReadStandaloneBounds()
{
	// Every length is checked against the bytes left in its document, not against the
	// stream, which here continues with zeros: without the checks each document would
	// be read to the end of a longer one and accepted.
	const std::string zeros(64, '\0');
	const std::string int32Element = element('\x10', "i"s, int32LE(1));
	std::vector<std::string> documents = {
		// String, binary and int64 reaching past the document
		bsonDocument(element('\x02', "s"s, int32LE(20) + "ab"s + std::string(1, '\0'))),
		bsonDocument(element('\x05', "b"s, int32LE(20) + std::string(1, '\0') + "xy"s)),
		bsonDocument(element('\x12', "l"s, int32LE(1))),
		// Name without its null character inside the document
		bsonDocument("\x10" "abc"s),
		// Declared size below the minimum, or negative
		int32LE(0) + "\0"s,
		int32LE(4) + "\0"s,
		int32LE(-1000) + "\0"s,
		// String length reaching past a document that ends right after it
		int32LE(14) + "\x02"s + "s\0"s + int32LE(3),
		// Null value whose name is not terminated inside the document
		bsonDocument("\x0A" "abc"s)
	};
	// Nested document and array of 19 bytes in a parent that holds only their first
	// element; the parent's terminator position holds the type of their second element.
	for (const char type: {'\x03', '\x04'})
	{
		documents.push_back(int32LE(19) + std::string(1, type) + "d"s + std::string(1, '\0') + int32LE(19) + int32Element + "\x10"s +
			"j"s + std::string(1, '\0') + int32LE(2) + std::string(1, '\0'));
	}
	for (const auto& data: documents)
	{
		std::istringstream istr(data + zeros);
		Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
		Document doc;
		try
		{
			doc.read(reader);
			fail("document read past its end: " + doc.toString());
		}
		catch (Poco::DataFormatException&)
		{
		}
	}

	// Stream ending inside a string that fits its document
	std::istringstream truncated(int32LE(15) + "\x02"s + "s\0"s + int32LE(3));
	Poco::BinaryReader truncatedReader(truncated, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document doc;
	try
	{
		doc.read(truncatedReader);
		fail("truncated document accepted");
	}
	catch (Poco::DataFormatException&)
	{
	}
}


void BSONTest::testDocumentReadFailureKeepsIndexConsistent()
{
	// The name index is invalidated before the elements are read, so that a read
	// that throws does not leave the index describing a different element list.
	Document d;
	d.add("a"s, 1);
	static_cast<void>(d.getInteger("a"s));

	std::istringstream istr(bsonDocument(element('\x10', "b"s, int32LE(2)) + element('\x20', "c"s, ""s)));
	Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	try
	{
		d.read(reader);
		fail("element of an unsupported type accepted");
	}
	catch (Poco::NotImplementedException&)
	{
	}

	assertTrue(d.exists("b"s) == !d.get("b"s).isNull());
	assertTrue(d.exists("c"s) == !d.get("c"s).isNull());
}


void BSONTest::testDocumentRemoveDuplicateName()
{
	// A document read from a stream may hold a name twice: remove() takes the
	// first occurrence and get() then finds the second.
	std::istringstream istr(bsonDocument(element('\x10', "a"s, int32LE(1)) + element('\x10', "a"s, int32LE(2))));
	Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document d;
	d.read(reader);
	assertEqual(static_cast<std::size_t>(2), d.size());
	assertEqual(1, d.get<Poco::Int32>("a"s));

	assertTrue(d.remove("a"s));
	assertTrue(d.exists("a"s));
	assertEqual(2, d.get<Poco::Int32>("a"s));

	assertTrue(d.remove("a"s));
	assertFalse(d.exists("a"s));
	assertTrue(d.get("a"s).isNull());
	assertFalse(d.remove("a"s));
}


void BSONTest::testDocumentReadDepth()
{
	// Nesting is limited, so that a document cannot exhaust the stack: the level
	// below the deepest allowed one cannot be made.
	for (const char type: {'\x03', '\x04'})
	{
		std::string atLimit = bsonDocument(""s);
		for (int i = 0; i < 512; ++i)
			atLimit = bsonDocument(element(type, "d"s, atLimit));
		std::istringstream istr(atLimit);
		Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
		Document doc;
		doc.read(reader);
		Document::Ptr level = new Document(doc);
		for (int i = 0; i < 512; ++i)
			level = type == '\x03' ? level->get<Document::Ptr>("d"s) : Document::Ptr(level->get<Array::Ptr>("d"s));
		assertTrue(level->empty());

		const std::string tooDeepBytes = bsonDocument(element(type, "d"s, atLimit));
		std::istringstream tooDeep(tooDeepBytes);
		Poco::BinaryReader tooDeepReader(tooDeep, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
		Document rejected;
		rejected.read(tooDeepReader);
		// Levels that are never made are written back unchanged.
		assertTrue(serialize(rejected) == tooDeepBytes);
		level = new Document(rejected);
		try
		{
			for (int i = 0; i < 513; ++i)
				level = type == '\x03' ? level->get<Document::Ptr>("d"s) : Document::Ptr(level->get<Array::Ptr>("d"s));
			fail("document nested 513 levels deep accepted");
		}
		catch (Poco::DataFormatException&)
		{
		}
	}
}


void BSONTest::testDocumentReadWithTextEncoding()
{
	// A reader and a writer with a text encoding read and write the same bytes as without one.
	Document doc;
	doc.add("i"s, 1);
	doc.add("j"s, 2);
	Poco::UTF8Encoding encoding;

	std::istringstream istr(serialize(doc));
	Poco::BinaryReader reader(istr, encoding, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document copy;
	copy.read(reader);
	assertEqual(2, copy.get<Poco::Int32>("j"s));

	std::ostringstream ostr;
	Poco::BinaryWriter writer(ostr, encoding, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	doc.write(writer);
	assertEqual(serialize(doc), ostr.str());
}


void BSONTest::testDateTimeOutsideTimestampRange()
{
	// A BSON datetime holds milliseconds; values outside the range Poco::DateTime
	// accepts are clamped, so that formatting the parsed document cannot fail.
	const Poco::Timestamp::TimeVal minTime = Poco::DateTime(-4713, 1, 1).timestamp().epochMicroseconds();
	const Poco::Timestamp::TimeVal maxTime = Poco::DateTime(9999, 12, 31, 23, 59, 59, 999, 999).timestamp().epochMicroseconds();
	const struct
	{
		Poco::Int64 milliseconds;
		Poco::Timestamp::TimeVal microseconds;
	} values[] = {
		{std::numeric_limits<Poco::Int64>::max(), maxTime},
		{std::numeric_limits<Poco::Int64>::min(), minTime},
		{Poco::Timestamp::TIMEVAL_MAX / 1000, maxTime},
		{-1500, -1500000},
		{1700000000123, 1700000000123000},
	};
	for (const auto& value: values)
	{
		std::istringstream istr(bsonDocument(element('\x09', "t"s, int64LE(value.milliseconds))));
		Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
		Document doc;
		doc.read(reader);
		assertEqual(value.microseconds, doc.get<Poco::Timestamp>("t"s).epochMicroseconds());
		// Formatting must work for every value, including the clamped extremes.
		assertFalse(doc.toString().empty());
	}

	std::istringstream high(bsonDocument(element('\x09', "t"s, int64LE(std::numeric_limits<Poco::Int64>::max()))));
	Poco::BinaryReader highReader(high, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document highDoc;
	highDoc.read(highReader);
	assertEqual(9999, Poco::DateTime(highDoc.get<Poco::Timestamp>("t"s)).year());

	std::istringstream low(bsonDocument(element('\x09', "t"s, int64LE(std::numeric_limits<Poco::Int64>::min()))));
	Poco::BinaryReader lowReader(low, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document lowDoc;
	lowDoc.read(lowReader);
	assertEqual(-4713, Poco::DateTime(lowDoc.get<Poco::Timestamp>("t"s)).year());
}


void BSONTest::testRegularExpressionAndJavaScriptRoundTrip()
{
	Document doc;
	doc.add("r"s, RegularExpression::Ptr(new RegularExpression("^a.*z$"s, "im"s)));
	JavaScriptCode::Ptr code = new JavaScriptCode();
	code->setCode("function() { return 1; }"s);
	doc.add("c"s, code);

	std::istringstream istr(serialize(doc));
	Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document copy;
	copy.read(reader);
	assertEqual("^a.*z$"s, copy.get<RegularExpression::Ptr>("r"s)->getPattern());
	assertEqual("im"s, copy.get<RegularExpression::Ptr>("r"s)->getOptions());
	assertEqual("function() { return 1; }"s, copy.get<JavaScriptCode::Ptr>("c"s)->getCode());
}


void BSONTest::testDocumentWriteRejectsInvalidStructure()
{
	auto rejected = [](const Document& doc)
		/// Returns true if writing doc throws InvalidArgumentException without output.
	{
		std::ostringstream ostr;
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		try
		{
			doc.write(writer);
		}
		catch (Poco::InvalidArgumentException&)
		{
			return ostr.str().empty();
		}
		return false;
	};

	// A null character would end a name early and the rest would be read as the value.
	Document name;
	name.add("a\0b"s, 1);
	assertTrue(rejected(name));
	Document regex;
	regex.add("r"s, RegularExpression::Ptr(new RegularExpression("a\0b"s, ""s)));
	assertTrue(rejected(regex));
	// An element that should hold a document holds none.
	Document empty;
	empty.add("d"s, Document::Ptr());
	assertTrue(rejected(empty));
	// Nesting deeper than a document can be read; documents and arrays count alike.
	Document deep;
	Document* pCurrent = &deep;
	for (int i = 0; i < Poco::BSON::MAX_DEPTH; ++i)
		pCurrent = i % 2 == 0 ? &pCurrent->addNewDocument("d"s) : &pCurrent->addNewArray("0"s);
	pCurrent->add("x"s, 1);
	std::istringstream deepStream(serialize(deep));
	Poco::BinaryReader deepReader(deepStream, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document deepCopy;
	deepCopy.read(deepReader);
	Document::Ptr pLevel = new Document(deepCopy);
	for (int i = 0; i < Poco::BSON::MAX_DEPTH; ++i)
		pLevel = i % 2 == 0 ? pLevel->get<Document::Ptr>("d"s) : Document::Ptr(pLevel->get<Array::Ptr>("0"s));
	assertEqual(1, pLevel->get<Poco::Int32>("x"s));
	pCurrent->addNewDocument("d"s);
	assertTrue(rejected(deep));

	// A string value may contain null characters: its length is written first.
	Document string;
	string.add("s"s, "a\0b"s);
	std::istringstream istr(serialize(string));
	Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document copy;
	copy.read(reader);
	assertEqual("a\0b"s, copy.get<std::string>("s"s));
}


void BSONTest::testDocumentWriteFailureKeepsWriter()
{
	// Each document fails after some of its elements, nested ones included, were appended.
	Document name;
	name.add("a"s, 1);
	name.addNewDocument("d"s).add("b"s, 2).add("c\0d"s, 3);
	Document noDocument;
	noDocument.add("a"s, 1);
	noDocument.addNewArray("arr"s).add(Document::Ptr());
	Document deep;
	deep.add("a"s, 1);
	Document* current = &deep;
	for (int i = 0; i < 513; ++i)
		current = &current->addNewDocument("d"s);

	Poco::BSON::Writer writer;
	Document first;
	first.add("x"s, 1);
	first.write(writer);
	const std::string before(writer.bytes().data(), writer.bytes().size());
	for (const Document* pDocument: {&name, &noDocument, &deep})
	{
		try
		{
			pDocument->write(writer);
			fail("invalid document written");
		}
		catch (Poco::InvalidArgumentException&)
		{
		}
		assertEqual(before, std::string(writer.bytes().data(), writer.bytes().size()));
	}
}


void BSONTest::testBinaryOldSubtypeWrite()
{
	// The buffer of the old binary subtype holds the inner length field before the data.
	const std::string buffer = int32LE(3) + "abc"s;
	Document doc;
	doc.add("b"s, Binary::Ptr(new Binary(buffer, Binary::SUBTYPE_BINARY_OLD)));
	const std::string bytes = serialize(doc);
	assertEqual(bsonDocument(element('\x05', "b"s, int32LE(7) + "\x02"s + buffer)), bytes);

	std::istringstream istr(bytes);
	Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document copy;
	copy.read(reader);
	const Binary::Ptr binary = copy.get<Binary::Ptr>("b"s);
	assertEqual(static_cast<int>(Binary::SUBTYPE_BINARY_OLD), static_cast<int>(binary->subtype()));
	assertEqual(buffer, binary->toRawString());

	// An inner length that disagrees with the data would be written as invalid BSON.
	for (const std::string& mismatch: {int32LE(2) + "abc"s, int32LE(4) + "abc"s, "\x03\x00"s})
	{
		Document invalid;
		invalid.add("b"s, Binary::Ptr(new Binary(mismatch, Binary::SUBTYPE_BINARY_OLD)));
		try
		{
			static_cast<void>(serialize(invalid));
			fail("old binary subtype with a wrong inner length written");
		}
		catch (Poco::InvalidArgumentException&)
		{
		}
	}
}


void BSONTest::testRegularExpressionOptionsWrittenSorted()
{
	// BSON requires the options of a regular expression in alphabetical order.
	Document doc;
	doc.add("r"s, RegularExpression::Ptr(new RegularExpression("^a"s, "xmi"s)));
	assertEqual(bsonDocument(element('\x0B', "r"s, "^a\0imx\0"s)), serialize(doc));
}


void BSONTest::testConnectionClosedAfterUnreadableReply()
{
	// The rest of a reply that cannot be read may still arrive, so the connection is
	// closed, and a pool does not hand it out again.
	Document ok;
	ok.add("ok"s, 1.0);
	const std::string replies[] = {
		// Stream ends before the declared length
		opMsgWithLength(100, int32LE(0)),
		// Unknown section kind
		opMsg(bodySection(serialize(ok)) + "\x02"s)
	};
	for (const auto& reply: replies)
	{
		Poco::Net::ServerSocket server(Poco::Net::SocketAddress("127.0.0.1"s, 0));
		Connection::Ptr connection = new Connection("127.0.0.1"s, server.address().port());
		Poco::Net::StreamSocket peer = server.acceptConnection();
		peer.sendBytes(reply.data(), static_cast<int>(reply.size()));
		peer.shutdownSend();

		Database db("db"s);
		Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage();
		request->setCommandName(OpMsgMessage::CMD_PING);
		OpMsgMessage response;
		assertTrue(connection->isConnected());
		try
		{
			connection->sendRequest(*request, response);
			fail("unreadable reply accepted");
		}
		catch (Poco::Exception&)
		{
		}
		assertFalse(connection->isConnected());

		Poco::PoolableObjectFactory<Connection, Connection::Ptr> factory(server.address().toString());
		assertFalse(factory.validateObject(connection));
	}
}


void BSONTest::testConnectionKeptAfterUnsupportedType()
{
	// A complete reply that holds an element Poco cannot represent leaves the socket
	// in sync, so the connection stays usable.
	const std::string reply = opMsg(bodySection(bsonDocument(
		element('\x0E', "s"s, int32LE(2) + "a\0"s) + element('\x10', "ok"s, int32LE(1)))));

	Poco::Net::ServerSocket server(Poco::Net::SocketAddress("127.0.0.1"s, 0));
	Connection::Ptr connection = new Connection("127.0.0.1"s, server.address().port());
	Poco::Net::StreamSocket peer = server.acceptConnection();
	peer.sendBytes(reply.data(), static_cast<int>(reply.size()));

	Database db("db"s);
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage();
	request->setCommandName(OpMsgMessage::CMD_PING);
	OpMsgMessage response;
	try
	{
		connection->sendRequest(*request, response);
		fail("unsupported element type accepted");
	}
	catch (Poco::NotImplementedException&)
	{
	}
	assertTrue(connection->isConnected());
}


void BSONTest::testSendAfterDisconnectThrows()
{
	Poco::Net::ServerSocket server(Poco::Net::SocketAddress("127.0.0.1"s, 0));
	Connection::Ptr connection = new Connection("127.0.0.1"s, server.address().port());
	Poco::Net::StreamSocket peer = server.acceptConnection();

	Database db("db"s);
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage();
	request->setCommandName(OpMsgMessage::CMD_PING);
	Poco::SharedPtr<OpMsgMessage> insert = db.createOpMsgMessage("c"s);
	insert->setCommandName(OpMsgMessage::CMD_INSERT);

	connection->disconnect();
	try
	{
		connection->sendRequest(*insert);
		fail("one-way request sent over a closed connection");
	}
	catch (Poco::IOException&)
	{
	}

	OpMsgMessage response;
	try
	{
		connection->sendRequest(*request, response);
		fail("request sent over a closed connection");
	}
	catch (Poco::IOException&)
	{
	}
}


void BSONTest::testResponseClearedBeforeSend()
{
	// The response is cleared before the request is sent, so that a request that
	// cannot be sent does not leave the previous response in place.
	Document ok;
	ok.add("ok"s, 1.0);
	ok.add("marker"s, "first"s);
	const std::string reply = opMsg(bodySection(serialize(ok)));

	Poco::Net::ServerSocket server(Poco::Net::SocketAddress("127.0.0.1"s, 0));
	Connection::Ptr connection = new Connection("127.0.0.1"s, server.address().port());
	Poco::Net::StreamSocket peer = server.acceptConnection();
	peer.sendBytes(reply.data(), static_cast<int>(reply.size()));

	Database db("db"s);
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage("c"s);
	request->setCommandName(OpMsgMessage::CMD_PING);
	OpMsgMessage response;
	connection->sendRequest(*request, response);
	assertEqual("first"s, response.body().get<std::string>("marker"s));

	OpMsgMessage checksum("db"s, "c"s, OpMsgMessage::MSG_CHECKSUM_PRESENT);
	checksum.setCommandName(OpMsgMessage::CMD_PING);
	try
	{
		connection->sendRequest(checksum, response);
		fail("message with a checksum sent");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
	assertEqual(static_cast<std::size_t>(0), response.body().size());
	assertTrue(response.responseDocuments().empty());
}


void BSONTest::testOpMsgSendReadRoundTrip()
{
	// What send() writes must be what read() accepts, body and document sequence.
	OpMsgMessage request("db"s, "c"s);
	request.setCommandName(OpMsgMessage::CMD_INSERT);
	Document::Ptr first = new Document();
	first->add("_id"s, 1);
	Document::Ptr second = new Document();
	second->add("_id"s, 2);
	request.addDocument(*first);
	request.addDocument(*second);

	std::ostringstream ostr;
	request.send(ostr);

	OpMsgMessage response;
	std::istringstream istr(ostr.str());
	response.read(istr);
	assertEqual("c"s, response.body().get<std::string>("insert"s));
	assertEqual("db"s, response.body().get<std::string>("$db"s));
	assertEqual(static_cast<std::size_t>(2), response.responseDocuments().size());
	assertEqual(1, response.responseDocuments()[0]->get<Poco::Int32>("_id"s));
	assertEqual(2, response.responseDocuments()[1]->get<Poco::Int32>("_id"s));

	// A message that carries only a body
	OpMsgMessage ping("db"s, "c"s);
	ping.setCommandName(OpMsgMessage::CMD_PING);
	std::ostringstream pingStream;
	ping.send(pingStream);

	OpMsgMessage pingResponse;
	std::istringstream pingIstr(pingStream.str());
	pingResponse.read(pingIstr);
	assertEqual("c"s, pingResponse.body().get<std::string>("ping"s));
	assertEqual("db"s, pingResponse.body().get<std::string>("$db"s));
	assertTrue(pingResponse.responseDocuments().empty());
}


void BSONTest::testOpMsgSendRejectsChecksumFlag()
{
	// The checksum is not computed, so a message that announces one is not sent.
	OpMsgMessage request("db"s, "c"s, OpMsgMessage::MSG_CHECKSUM_PRESENT);
	request.setCommandName(OpMsgMessage::CMD_PING);

	std::ostringstream ostr;
	try
	{
		request.send(ostr);
		fail("message with MSG_CHECKSUM_PRESENT sent");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
	assertTrue(ostr.str().empty());
}


void BSONTest::testLargeDocumentRemoveAndAdd()
{
	// Large enough for remove() and addElement() to work through the name index.
	constexpr int count = 300;
	constexpr int changes = 50;
	Document doc;
	for (int i = 0; i < count; ++i)
		doc.add("n"s + std::to_string(i), i);
	assertFalse(doc.get("n0"s).isNull());

	for (int i = 0; i < changes; ++i)
	{
		assertTrue(doc.remove("n"s + std::to_string(i)));
		doc.add("x"s + std::to_string(i), i);
	}

	for (int i = 0; i < changes; ++i)
	{
		assertTrue(doc.get("n"s + std::to_string(i)).isNull());
		assertEqual(i, doc.get<Poco::Int32>("x"s + std::to_string(i)));
	}
	for (int i = changes; i < count; ++i)
		assertEqual(i, doc.get<Poco::Int32>("n"s + std::to_string(i)));
	assertEqual(static_cast<std::size_t>(count), doc.size());
}


void BSONTest::testOpMsgRawRequestSameBytes()
{
	const Document first = idDocument(1);
	const Document second = idDocument(2);
	const std::string firstBytes = serialize(first);
	const std::string secondBytes = serialize(second);

	OpMsgMessage expected("db"s, "c"s);
	expected.setCommandName(OpMsgMessage::CMD_INSERT);
	expected.body().add("ordered"s, false);
	expected.body().add("comment"s, "raw"s);
	expected.addDocument(first);
	expected.addDocument(second);
	const std::string expectedBytes = sendToString(expected);

	Poco::BSON::Writer elements;
	const std::size_t start = elements.beginDocument();
	elements.appendBool("ordered", false);
	elements.appendString("comment", "raw");
	elements.endDocument(start);
	OpMsgMessage appended("db"s, "c"s);
	appended.setCommandName(OpMsgMessage::CMD_INSERT);
	appended.appendBody(Poco::BSON::DocumentView(elements.bytes()));
	appended.addDocument(view(firstBytes));
	appended.addDocument(view(secondBytes));
	assertTrue(expectedBytes == sendToString(appended));

	OpMsgMessage written("db"s, "c"s);
	written.setCommandName(OpMsgMessage::CMD_INSERT);
	written.bodyWriter().appendBool("ordered", false);
	written.bodyWriter().appendString("comment", "raw");
	written.addDocument(view(firstBytes));
	written.addDocument(view(secondBytes));
	assertTrue(expectedBytes == sendToString(written));

	// The elements of body() precede the raw elements; the documents follow in the order of the calls.
	OpMsgMessage mixed("db"s, "c"s);
	mixed.setCommandName(OpMsgMessage::CMD_INSERT);
	mixed.addDocument(first);
	mixed.bodyWriter().appendString("comment", "raw");
	mixed.body().add("ordered"s, false);
	mixed.addDocument(view(secondBytes));
	assertTrue(expectedBytes == sendToString(mixed));
}


void BSONTest::testOpMsgSetCommandNameClearsRawBody()
{
	const Document one = idDocument(1);
	const std::string oneBytes = serialize(one);

	OpMsgMessage request("db"s, "c"s);
	request.setCommandName(OpMsgMessage::CMD_INSERT);
	request.bodyWriter().appendInt32("raw", 1);
	request.addDocument(one);
	request.addDocument(view(oneBytes));
	request.setCommandName(OpMsgMessage::CMD_INSERT);
	assertEqual(static_cast<std::size_t>(2), request.documentCount());

	OpMsgMessage received;
	readFromString(received, sendToString(request));
	assertTrue(received.bodyView().exists("insert"));
	assertFalse(received.bodyView().exists("raw"));
	assertEqual(static_cast<std::size_t>(2), received.documentViews().size());
}


void BSONTest::testOpMsgSetCommandNameClearsSequenceOfOtherCommand()
{
	const Document one = idDocument(1);
	const std::string oneBytes = serialize(one);

	for (const std::string& command: { OpMsgMessage::CMD_DROP, OpMsgMessage::CMD_CREATE_INDEXES })
	{
		OpMsgMessage request("db"s, "c"s);
		request.setCommandName(OpMsgMessage::CMD_INSERT);
		request.addDocument(one);
		request.addDocument(view(oneBytes));
		request.setCommandName(command);
		assertEqual(static_cast<std::size_t>(0), request.documentCount());

		OpMsgMessage received;
		readFromString(received, sendToString(request));
		assertTrue(received.bodyView().exists(command));
		assertTrue(received.documentViews().empty());
	}
}


void BSONTest::testOpMsgCursorGetMoreWithoutRawBody()
{
	Document first;
	Document& firstCursor = first.addNewDocument("cursor"s);
	firstCursor.addNewArray("firstBatch"s).add(Document::Ptr(new Document(idDocument(1))));
	firstCursor.add("id"s, static_cast<Poco::Int64>(7));
	firstCursor.add("ns"s, "db.c"s);
	first.add("ok"s, 1.0);
	Document last;
	Document& lastCursor = last.addNewDocument("cursor"s);
	lastCursor.addNewArray("nextBatch"s);
	lastCursor.add("id"s, static_cast<Poco::Int64>(0));
	lastCursor.add("ns"s, "db.c"s);
	last.add("ok"s, 1.0);
	const std::string replies = opMsg(bodySection(serialize(first))) + opMsg(bodySection(serialize(last)));

	Poco::Net::ServerSocket server(Poco::Net::SocketAddress("127.0.0.1"s, 0));
	Connection connection;
	connection.connect(server.address(), SOCKET_TIMEOUT, SOCKET_TIMEOUT);
	Poco::Net::StreamSocket peer = server.acceptConnection();
	peer.setReceiveTimeout(SOCKET_TIMEOUT);
	peer.sendBytes(replies.data(), static_cast<int>(replies.size()));

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	cursor.query().bodyWriter().appendInt32("raw", 1);
	assertEqual(static_cast<std::size_t>(1), cursor.next(connection).documentViews().size());
	assertEqual(static_cast<Poco::Int64>(7), cursor.cursorID());
	assertTrue(cursor.next(connection).documentViews().empty());

	OpMsgMessage find;
	find.read(peer);
	assertTrue(find.bodyView().exists("find"));
	assertTrue(find.bodyView().exists("raw"));
	OpMsgMessage getMore;
	getMore.read(peer);
	assertEqual(static_cast<Poco::Int64>(7), getMore.bodyView().get<Poco::Int64>("getMore"));
	assertFalse(getMore.bodyView().exists("raw"));
}


void BSONTest::testOpMsgClearResetsEverything()
{
	const Document one = idDocument(1);
	const std::string oneBytes = serialize(one);

	OpMsgMessage request("db"s, "c"s);
	request.setCommandName(OpMsgMessage::CMD_INSERT);
	request.setAcknowledgedRequest(false);
	request.bodyWriter().appendInt32("raw", 1);
	request.addDocument(one);
	request.addDocument(view(oneBytes));
	assertFalse(sendToString(request).empty());

	request.clear();
	assertTrue(request.commandName().empty());
	assertTrue(request.acknowledgedRequest());
	assertEqual(static_cast<Poco::UInt32>(OpMsgMessage::MSG_FLAGS_DEFAULT), request.flags());
	assertTrue(request.body().empty());
	assertEqual(static_cast<std::size_t>(0), request.documentCount());
	assertTrue(request.bodyView().empty());
	assertEqual(static_cast<std::size_t>(0), request.bodyWriter().size());

	// Cleared after a one-way send, the request is sent acknowledged.
	request.setCommandName(OpMsgMessage::CMD_INSERT);
	request.addDocument(view(oneBytes));
	OpMsgMessage received;
	readFromString(received, sendToString(request));
	assertEqual(static_cast<Poco::UInt32>(0), received.flags() & OpMsgMessage::MSG_MORE_TO_COME);
	assertFalse(received.bodyView().exists("writeConcern"));
	assertFalse(received.bodyView().exists("raw"));
	assertEqual(static_cast<std::size_t>(1), received.documentViews().size());
}


void BSONTest::testOpMsgAddDocumentRejectsOversized()
{
	// A write command statement may exceed maxBsonObjectSize by 16 KiB; the server
	// rejects a larger document in a document sequence.
	const Document::Ptr largest = sizedDocument(0, BSON_MAX_DOCUMENT_SIZE + 16 * 1024);
	const Document::Ptr tooLarge = sizedDocument(1, BSON_MAX_DOCUMENT_SIZE + 16 * 1024 + 1);
	const std::string largestBytes = serialize(*largest);
	const std::string tooLargeBytes = serialize(*tooLarge);

	OpMsgMessage request("db"s, "c"s);
	request.setCommandName(OpMsgMessage::CMD_INSERT);
	request.addDocument(view(largestBytes));
	request.addDocument(*largest);
	assertTrue(rejectedUnchanged<Poco::InvalidArgumentException>(request, [&](OpMsgMessage& message) { message.addDocument(view(tooLargeBytes)); }));
	assertTrue(rejectedUnchanged<Poco::InvalidArgumentException>(request, [&](OpMsgMessage& message) { message.addDocument(*tooLarge); }));

	OpMsgMessage received;
	readFromString(received, sendToString(request));
	assertEqual(static_cast<std::size_t>(2), received.documentViews().size());
	assertEqual(0, received.documentViews()[0].get<Poco::Int32>("_id"));
	assertEqual(0, received.documentViews()[1].get<Poco::Int32>("_id"));
}


void BSONTest::testOpMsgSendRejectsOversizedRawMessage()
{
	const auto fill = [](OpMsgMessage& request, Poco::Int32 extra)
		// Adds documents that make the message MAX_MESSAGE_SIZE_BYTES + extra bytes long.
	{
		request.setCommandName(OpMsgMessage::CMD_INSERT);
		// Header, flags, body section and the header of the "documents" sequence
		const auto overhead = static_cast<Poco::Int32>(16 + 4 + 1 + serialize(request.body()).size() + 1 + 4 + 10);
		const Poco::Int32 documents = MAX_MESSAGE_SIZE_BYTES - overhead;
		request.addDocument(view(serialize(*sizedDocument(0, documents / 3))));
		request.addDocument(view(serialize(*sizedDocument(1, documents / 3))));
		request.addDocument(view(serialize(*sizedDocument(2, documents - 2 * (documents / 3) + extra))));
	};

	OpMsgMessage largest("db"s, "c"s);
	fill(largest, 0);
	assertEqual(MAX_MESSAGE_SIZE_BYTES, static_cast<int>(sendToString(largest).size()));

	OpMsgMessage tooLarge("db"s, "c"s);
	fill(tooLarge, 1);
	assertTrue(sendRejected(tooLarge));
}


void BSONTest::testOpMsgSendRejectsSequenceWithoutIdentifier()
{
	const Document one = idDocument(1);
	const std::string oneBytes = serialize(one);

	for (const std::string& command: { OpMsgMessage::CMD_FIND, OpMsgMessage::CMD_CREATE_INDEXES })
	{
		OpMsgMessage raw("db"s, "c"s);
		raw.setCommandName(command);
		raw.addDocument(view(oneBytes));
		assertTrue(sendRejected(raw));

		OpMsgMessage built("db"s, "c"s);
		built.setCommandName(command);
		built.addDocument(one);
		assertTrue(sendRejected(built));
	}
}


void BSONTest::testOpMsgSendChecksUnacknowledgedWriteConcern()
{
	const Document one = idDocument(1);
	const std::string oneBytes = serialize(one);

	OpMsgMessage oneWay("db"s, "c"s);
	oneWay.setCommandName(OpMsgMessage::CMD_INSERT);
	oneWay.setAcknowledgedRequest(false);
	oneWay.addDocument(view(oneBytes));
	OpMsgMessage received;
	readFromString(received, sendToString(oneWay));
	assertEqual(static_cast<Poco::UInt32>(OpMsgMessage::MSG_MORE_TO_COME), received.flags() & OpMsgMessage::MSG_MORE_TO_COME);
	assertEqual(0, received.bodyView().get<Poco::BSON::DocumentView>("writeConcern").get<Poco::Int32>("w"));

	// createIndexes takes no document sequence, but can be sent one-way.
	oneWay.setCommandName(OpMsgMessage::CMD_CREATE_INDEXES);
	oneWay.setAcknowledgedRequest(false);
	readFromString(received, sendToString(oneWay));
	assertEqual(static_cast<Poco::UInt32>(OpMsgMessage::MSG_MORE_TO_COME), received.flags() & OpMsgMessage::MSG_MORE_TO_COME);
	assertEqual(0, received.bodyView().get<Poco::BSON::DocumentView>("writeConcern").get<Poco::Int32>("w"));
	assertTrue(received.documentViews().empty());

	// A raw writeConcern beside the one that setAcknowledgedRequest(false) adds
	OpMsgMessage duplicate("db"s, "c"s);
	duplicate.setCommandName(OpMsgMessage::CMD_INSERT);
	const std::size_t start = duplicate.bodyWriter().beginDocument("writeConcern");
	duplicate.bodyWriter().appendInt32("w", 1);
	duplicate.bodyWriter().endDocument(start);
	duplicate.setAcknowledgedRequest(false);
	duplicate.addDocument(view(oneBytes));
	assertTrue(sendRejected(duplicate));
}


void BSONTest::testOpMsgSetCommandNameResetsAcknowledgement()
{
	const Document one = idDocument(1);
	const std::string oneBytes = serialize(one);

	// A request reused after a one-way insert, for a write command and for a command without one
	for (const std::string& command: { OpMsgMessage::CMD_INSERT, OpMsgMessage::CMD_FIND })
	{
		OpMsgMessage request("db"s, "c"s);
		request.setCommandName(OpMsgMessage::CMD_INSERT);
		request.setAcknowledgedRequest(false);
		request.addDocument(view(oneBytes));
		assertFalse(sendToString(request).empty());

		request.setCommandName(command);
		assertTrue(request.acknowledgedRequest());
		OpMsgMessage received;
		readFromString(received, sendToString(request));
		assertEqual(static_cast<Poco::UInt32>(0), received.flags() & OpMsgMessage::MSG_MORE_TO_COME);
		assertFalse(received.bodyView().exists("writeConcern"));
	}
}


void BSONTest::testOpMsgReplyViews()
{
	Document a;
	a.add("a"s, 1);
	const std::string reply = batchReply("firstBatch"s, serialize(a));

	OpMsgMessage response;
	readFromString(response, reply);
	assertTrue(response.responseOk());
	assertTrue(response.bodyView().exists("cursor"));
	// The body is the last section.
	const auto received = response.receivedBytes();
	assertTrue(received != nullptr);
	assertTrue(response.bodyView().data() + response.bodyView().size() == received->begin() + received->size());
	const std::span<const Poco::BSON::DocumentView> views = response.documentViews();
	assertEqual(static_cast<std::size_t>(3), views.size());
	assertEqual(1, views[0].get<Poco::Int32>("a"));
	assertEqual(2, views[1].get<Poco::Int32>("b"));
	assertEqual(3, views[2].get<Poco::Int32>("c"));

	// responseDocuments() lists the same documents; those of the batch are separate objects
	// from the batch elements of body(), with the same bytes.
	assertEqual(views.size(), response.responseDocuments().size());
	for (std::size_t i = 0; i < views.size(); ++i)
		assertTrue(serialize(*response.responseDocuments()[i]) == std::string(views[i].data(), views[i].size()));
	const auto cursor = response.body().get<Document::Ptr>("cursor"s);
	assertFalse(cursor.isNull());
	const auto batch = cursor->get<Array::Ptr>("firstBatch"s);
	assertFalse(batch.isNull());
	assertTrue(response.responseDocuments()[1] != batch->get<Document::Ptr>(0));
	assertTrue(serialize(*response.responseDocuments()[1]) == serialize(*batch->get<Document::Ptr>(0)));

	OpMsgMessage next;
	readFromString(next, batchReply("nextBatch"s, ""s));
	assertEqual(static_cast<std::size_t>(2), next.documentViews().size());
	assertEqual(3, next.documentViews()[1].get<Poco::Int32>("c"));
	assertEqual(static_cast<std::size_t>(2), next.responseDocuments().size());
}


void BSONTest::testOpMsgReplyViewsIgnoreOtherCursorTypes()
{
	// A cursor that is not a document
	Document notDocument;
	notDocument.add("cursor"s, 5);
	notDocument.add("ok"s, 1.0);
	OpMsgMessage response;
	readFromString(response, opMsg(bodySection(serialize(notDocument))));
	assertTrue(response.documentViews().empty());
	assertTrue(response.responseDocuments().empty());

	// A firstBatch that is not an array; the nextBatch is taken instead.
	Document b;
	b.add("b"s, 2);
	Document body;
	Document& cursor = body.addNewDocument("cursor"s);
	cursor.addNewDocument("firstBatch"s).add("0"s, Document::Ptr(new Document(b)));
	cursor.addNewArray("nextBatch"s).add(Document::Ptr(new Document(b)));
	body.add("ok"s, 1.0);
	readFromString(response, opMsg(bodySection(serialize(body))));
	assertEqual(static_cast<std::size_t>(1), response.documentViews().size());
	assertEqual(static_cast<std::size_t>(1), response.responseDocuments().size());
}


void BSONTest::testOpMsgBodyViewOfSentRequest()
{
	OpMsgMessage request("db"s, "c"s);
	request.setCommandName(OpMsgMessage::CMD_PING);
	assertTrue(request.bodyView().empty());

	const std::string sent = sendToString(request);
	const std::string body = serialize(request.body());
	assertTrue(request.bodyView() == view(body));
	assertTrue(sent.compare(16 + 4 + 1, body.size(), body) == 0);

	// A change appears after the next send.
	request.body().add("x"s, 1);
	assertFalse(request.bodyView().exists("x"));
	assertFalse(sendToString(request).empty());
	assertTrue(request.bodyView().exists("x"));
}


void BSONTest::testOpMsgReadTruncatedReply()
{
	Document a;
	a.add("a"s, 1);
	const std::string reply = batchReply("firstBatch"s, serialize(a));
	for (std::size_t length = 0; length < reply.size(); ++length)
	{
		// The stream ends before the declared length.
		const std::string prefix = reply.substr(0, length);
		assertTrue(readFailure<Poco::IOException>(prefix).empty());

		// The declared length is that of the prefix; the body is the last section, so no prefix holds it.
		if (length >= 16)
		{
			const std::string shortened = int32LE(static_cast<Poco::Int32>(length)) + prefix.substr(4);
			assertTrue(readFailure<Poco::DataFormatException>(shortened).empty());
		}
	}
}


void BSONTest::testOpMsgReadDefersNestedElementChecks()
{
	const std::string malformed = overlongStringDocument();

	// At the top level, read() rejects it.
	assertTrue(readFailure<Poco::DataFormatException>(opMsg(bodySection(malformed))).empty());

	// In a nested document, read() accepts it; it is rejected where it is read.
	OpMsgMessage response;
	readFromString(response, opMsg(bodySection(bsonDocument(element('\x03', "d"s, malformed) + element('\x10', "ok"s, int32LE(1))))));
	assertTrue(response.responseOk());
	assertEqual(1, response.body().get<Poco::Int32>("ok"s));
	for (int i = 0; i < 2; ++i)
	{
		try
		{
			response.body().get<Document::Ptr>("d"s);
			fail("malformed nested element decoded");
		}
		catch (Poco::DataFormatException&)
		{
		}
	}
	try
	{
		assertFalse(response.bodyView().get<Poco::BSON::DocumentView>("d").find("s").has_value());
		fail("malformed nested element read through the view");
	}
	catch (Poco::DataFormatException&)
	{
	}
}


void BSONTest::testOpMsgMutateReceivedMessage()
{
	const std::string reply = markerReply("received"s);

	OpMsgMessage response;
	readFromString(response, reply);
	response.setCommandName(OpMsgMessage::CMD_PING);
	assertTrue(response.body().exists("ping"s));
	assertFalse(response.body().exists("marker"s));

	// A received message that is sent again carries the received body.
	OpMsgMessage forwarded;
	readFromString(forwarded, reply);
	OpMsgMessage received;
	readFromString(received, sendToString(forwarded));
	assertEqual("received"s, received.bodyView().get<std::string>("marker"));
	assertTrue(received.bodyView() == forwarded.bodyView());

	// The documents of a received sequence are not part of a request made from the message.
	Document one;
	one.add("a"s, 1);
	Document ok;
	ok.add("ok"s, 1.0);
	OpMsgMessage insert;
	readFromString(insert, opMsg(sequenceSection("documents"s, serialize(one)) + bodySection(serialize(ok))));
	assertEqual(static_cast<std::size_t>(1), insert.responseDocuments().size());
	assertEqual(static_cast<std::size_t>(0), insert.documentCount());
	insert.setCommandName(OpMsgMessage::CMD_INSERT);
	assertTrue(insert.responseDocuments().empty());
	assertEqual(static_cast<std::size_t>(0), insert.documentCount());
	OpMsgMessage sent;
	readFromString(sent, sendToString(insert));
	assertTrue(sent.documentViews().empty());
	assertTrue(sent.bodyView().find(OpMsgMessage::CMD_INSERT).has_value());
}


void BSONTest::testOpMsgCopySharesReceivedBytes()
{
	OpMsgMessage original;
	readFromString(original, markerReply("first"s));
	OpMsgMessage copy(original);
	assertTrue(copy.bodyView().data() == original.bodyView().data());
	const std::string_view marker = copy.bodyView().get<std::string_view>("marker");

	original.clear();
	assertTrue(marker == "first");
	readFromString(original, markerReply("other"s));
	assertEqual("other"s, original.bodyView().get<std::string>("marker"));
	assertTrue(marker == "first");
	assertEqual("first"s, copy.bodyView().get<std::string>("marker"));
	assertEqual("first"s, copy.body().get<std::string>("marker"s));

	OpMsgMessage assigned;
	assigned = copy;
	assertTrue(assigned.bodyView().data() == copy.bodyView().data());
	readFromString(copy, markerReply("other"s));
	assertEqual("first"s, assigned.bodyView().get<std::string>("marker"));
	assertTrue(marker == "first");
}


void BSONTest::testOpMsgCopySendsSameBytes()
{
	const Document one = idDocument(1);
	const std::string oneBytes = serialize(one);

	OpMsgMessage request("db"s, "c"s);
	request.setCommandName(OpMsgMessage::CMD_INSERT);
	request.bodyWriter().appendInt32("raw", 1);
	request.addDocument(one);
	request.addDocument(view(oneBytes));
	OpMsgMessage unsent(request);
	const std::string sent = sendToString(request);
	assertTrue(sent == sendToString(unsent));

	// The sent bytes are copied.
	OpMsgMessage copy(request);
	assertEqual(static_cast<std::size_t>(2), copy.documentCount());
	assertTrue(copy.bodyView() == request.bodyView());
	assertTrue(copy.bodyView().data() != request.bodyView().data());
	assertTrue(sent == sendToString(copy));

	OpMsgMessage assigned;
	assigned = request;
	assertEqual(static_cast<std::size_t>(2), assigned.documentCount());
	assertTrue(sent == sendToString(assigned));
}


namespace
{
	[[nodiscard]] OpMsgMessage moveMessage(OpMsgMessage& source, bool assign)
		/// Returns the message that source is moved into, by construction or by assignment
		/// to a message that made its own Documents.
	{
		if (!assign)
			return OpMsgMessage(std::move(source));
		OpMsgMessage target("other"s, "names"s);
		readFromString(target, batchReply("nextBatch"s, serialize(idDocument(9))));
		static_cast<void>(target.responseDocuments());
		target = std::move(source);
		return target;
	}

	[[nodiscard]] bool isCleared(const OpMsgMessage& message)
	{
		return message.databaseName().empty() && message.collectionName().empty() && message.commandName().empty() &&
			message.flags() == OpMsgMessage::MSG_FLAGS_DEFAULT && message.acknowledgedRequest() && message.bodyView().empty() &&
			message.documentViews().empty() && message.receivedBytes() == nullptr && message.body().empty() && message.responseDocuments().empty() &&
			message.documentCount() == 0;
	}
}


void BSONTest::testOpMsgMoveRequest()
{
	const std::string oneBytes = serialize(idDocument(1));
	OpMsgMessage expected("db"s, "c"s);
	expected.setCommandName(OpMsgMessage::CMD_INSERT);
	expected.bodyWriter().appendInt32("raw", 1);
	expected.addDocument(idDocument(2));
	expected.addDocument(view(oneBytes));
	expected.setAcknowledgedRequest(false);
	const OpMsgMessage unsent(expected);
	const std::string sent = sendToString(expected);

	for (const bool assign: {false, true})
	{
		OpMsgMessage source(unsent);
		OpMsgMessage target = moveMessage(source, assign);
		assertTrue(isCleared(source));
		assertEqual("db"s, target.databaseName());
		assertEqual("c"s, target.collectionName());
		assertEqual(OpMsgMessage::CMD_INSERT, target.commandName());
		assertFalse(target.acknowledgedRequest());
		assertEqual(static_cast<std::size_t>(2), target.documentCount());
		assertTrue(sent == sendToString(target));

		// The bytes sent are moved as well.
		OpMsgMessage moved = moveMessage(target, assign);
		assertTrue(moved.bodyView() == expected.bodyView());
		assertTrue(isCleared(target));

		// The source sends again.
		source.setCommandName(OpMsgMessage::CMD_PING);
		OpMsgMessage received;
		readFromString(received, sendToString(source));
		assertEqual(1, received.bodyView().get<Poco::Int32>("ping"));
		assertTrue(received.documentViews().empty());
	}
}


void BSONTest::testOpMsgMoveReceived()
{
	const std::string reply = batchReply("firstBatch"s, serialize(*sizedDocument(1, 200000)));
	const std::string small = markerReply("small"s);
	for (const bool assign: {false, true})
	{
		OpMsgMessage source;
		readFromString(source, reply);
		const Poco::BSON::DocumentView bodyView = source.bodyView();
		const std::span<const Poco::BSON::DocumentView> documentViews = source.documentViews();
		OpMsgMessage target = moveMessage(source, assign);
		assertTrue(isCleared(source));
		assertTrue(target.bodyView().data() == bodyView.data());
		assertTrue(target.documentViews().data() == documentViews.data());
		assertEqual(static_cast<std::size_t>(3), documentViews.size());
		assertEqual(1, documentViews[0].get<Poco::Int32>("_id"));
		assertEqual(3, documentViews[2].get<Poco::Int32>("c"));

		// The bytes are not shared by the move: the next reply is received into them.
		const char* pBody = bodyView.data();
		readFromString(target, reply);
		assertTrue(target.bodyView().data() == pBody);
		readFromString(target, small);
		assertEqual("small"s, target.bodyView().get<std::string>("marker"));

		// The Documents are made after the move.
		readFromString(source, reply);
		OpMsgMessage decoded = moveMessage(source, assign);
		assertEqual("db.c"s, decoded.body().get<Document::Ptr>("cursor"s)->get<std::string>("ns"s));
		assertEqual(static_cast<std::size_t>(3), decoded.responseDocuments().size());
		for (std::size_t i = 0; i < decoded.responseDocuments().size(); ++i)
			assertTrue(view(serialize(*decoded.responseDocuments()[i])) == decoded.documentViews()[i]);

		readFromString(source, small);
		assertEqual("small"s, source.bodyView().get<std::string>("marker"));

		// Bytes that are held stay unchanged.
		readFromString(source, reply);
		const std::shared_ptr<const Poco::Buffer<char>> held = source.receivedBytes();
		OpMsgMessage holder = moveMessage(source, assign);
		assertTrue(holder.receivedBytes() == held);
		readFromString(holder, small);
		assertTrue(std::string(held->begin(), held->size()) == reply);

		// The target alone holds the bytes that were not handed out before.
		readFromString(source, reply);
		OpMsgMessage last = moveMessage(source, assign);
		const std::shared_ptr<const Poco::Buffer<char>> bytes = last.receivedBytes();
		assertTrue(std::string(bytes->begin(), bytes->size()) == reply);
		assertEqual(2L, bytes.use_count());
	}
}


void BSONTest::testOpMsgMoveKeepsDocuments()
{
	const std::string reply = batchReply("firstBatch"s, serialize(idDocument(1)));
	for (const bool assign: {false, true})
	{
		OpMsgMessage source;
		readFromString(source, reply);
		const Document::Ptr cursor = source.body().get<Document::Ptr>("cursor"s);
		const Document::Ptr first = source.responseDocuments()[0];
		source.body().add("added"s, 5);
		OpMsgMessage target = moveMessage(source, assign);
		assertTrue(isCleared(source));
		assertTrue(target.body().get<Document::Ptr>("cursor"s) == cursor);
		assertEqual(5, target.body().get<Poco::Int32>("added"s));
		assertEqual(static_cast<std::size_t>(3), target.responseDocuments().size());
		assertTrue(target.responseDocuments()[0] == first);

		// The documents hold the bytes, also after the next reply.
		readFromString(target, markerReply(std::string(500, 'x')));
		assertEqual(1, first->get<Poco::Int32>("_id"s));
		assertEqual("db.c"s, cursor->get<std::string>("ns"s));
	}
}


void BSONTest::testOpMsgSelfAssignment()
{
	const std::string reply = markerReply(std::string(200000, 'x'));
	const auto assignTo = [](OpMsgMessage& target, OpMsgMessage& source, bool move)
	{
		if (move)
			target = std::move(source);
		else
			target = source;
	};
	for (const bool move: {false, true})
	{
		OpMsgMessage response("db"s, "c"s);
		readFromString(response, reply);
		const char* pBody = response.bodyView().data();
		assignTo(response, response, move);
		assertEqual("db"s, response.databaseName());
		assertTrue(response.bodyView().data() == pBody);
		assertEqual(static_cast<std::size_t>(200000), response.bodyView().get<std::string>("marker").size());
		// The bytes are not shared: the next, much smaller reply is received into them.
		readFromString(response, markerReply("small"s));
		assertTrue(response.bodyView().data() == pBody);

		OpMsgMessage request("db"s, "c"s);
		request.setCommandName(OpMsgMessage::CMD_FIND);
		request.body().add("comment"s, std::string(1000, 'x'));
		const std::string sent = sendToString(request);
		const char* pSent = request.bodyView().data();
		assignTo(request, request, move);
		assertTrue(request.bodyView().data() == pSent);
		assertTrue(sent == sendToString(request));
	}
}


void BSONTest::testOpMsgReceivedBytesOutliveMessage()
{
	const std::string first = markerReply("first"s);
	OpMsgMessage response;
	readFromString(response, first);
	const std::shared_ptr<const Poco::Buffer<char>> held = response.receivedBytes();
	assertTrue(held != nullptr);
	assertTrue(std::string(held->begin(), held->size()) == first);
	const Poco::BSON::DocumentView kept = response.bodyView();

	// read() and clear() do not write the bytes that are held.
	readFromString(response, markerReply("other"s));
	assertEqual("first"s, kept.get<std::string>("marker"));
	assertEqual("other"s, response.bodyView().get<std::string>("marker"));
	const std::shared_ptr<const Poco::Buffer<char>> heldOther = response.receivedBytes();
	assertTrue(heldOther != nullptr);
	assertTrue(heldOther->begin() != held->begin());
	const std::string other(heldOther->begin(), heldOther->size());
	response.clear();
	readFromString(response, first);
	assertTrue(std::string(heldOther->begin(), heldOther->size()) == other);
	assertTrue(std::string(held->begin(), held->size()) == first);

	std::shared_ptr<const Poco::Buffer<char>> outlived;
	std::optional<Poco::BSON::DocumentView> outlivedView;
	{
		OpMsgMessage temporary;
		readFromString(temporary, first);
		outlived = temporary.receivedBytes();
		outlivedView = temporary.bodyView();
	}
	assertTrue(outlivedView.has_value());
	assertEqual("first"s, outlivedView->get<std::string>("marker"));
}


void BSONTest::testOpMsgReadReusesUnsharedBuffer()
{
	const std::string one = markerReply("one"s);
	const std::string two = markerReply("two"s);

	OpMsgMessage response;
	readFromString(response, one);
	const char* pFirst = response.bodyView().data();
	readFromString(response, two);
	assertTrue(response.bodyView().data() == pFirst);

	// Once handed out, the bytes are replaced at the next read(), which is then reused.
	{
		const std::shared_ptr<const Poco::Buffer<char>> held = response.receivedBytes();
		assertTrue(held != nullptr);
	}
	readFromString(response, one);
	const char* pNew = response.bodyView().data();
	readFromString(response, two);
	assertTrue(response.bodyView().data() == pNew);
	assertEqual("two"s, response.bodyView().get<std::string>("marker"));
}


void BSONTest::testOpMsgReceivedBytesNullWithoutMessage()
{
	const std::string reply = markerReply("one"s);

	OpMsgMessage response;
	assertTrue(response.receivedBytes() == nullptr);
	readFromString(response, reply);
	assertTrue(response.receivedBytes() != nullptr);
	response.clear();
	assertTrue(response.receivedBytes() == nullptr);

	readFromString(response, reply);
	assertFalse(sendToString(response).empty());
	assertTrue(response.receivedBytes() == nullptr);

	readFromString(response, batchReply("firstBatch"s, ""s));
	assertFalse(response.documentViews().empty());
	try
	{
		readFromString(response, reply.substr(0, reply.size() - 1));
		fail("truncated reply accepted");
	}
	catch (Poco::IOException&)
	{
	}
	assertTrue(response.receivedBytes() == nullptr);
	assertTrue(response.documentViews().empty());
	assertTrue(response.bodyView().empty());

	// A reply whose body is malformed after a document sequence leaves no views.
	try
	{
		readFromString(response, opMsg(sequenceSection("documents"s, serialize(idDocument(1))) + bodySection(overlongStringDocument())));
		fail("malformed reply accepted");
	}
	catch (Poco::DataFormatException&)
	{
	}
	assertTrue(response.receivedBytes() == nullptr);
	assertTrue(response.documentViews().empty());
}


void BSONTest::testOpMsgSocketReadStopsAtMessageEnd()
{
	Poco::Net::ServerSocket server(Poco::Net::SocketAddress("127.0.0.1"s, 0));
	Poco::Net::StreamSocket client(server.address());
	client.setReceiveTimeout(SOCKET_TIMEOUT);
	Poco::Net::StreamSocket peer = server.acceptConnection();
	peer.setReceiveTimeout(SOCKET_TIMEOUT);

	OpMsgMessage ping("db"s, "c"s);
	ping.setCommandName(OpMsgMessage::CMD_PING);
	ping.send(client);
	OpMsgMessage insert("db"s, "c"s);
	insert.setCommandName(OpMsgMessage::CMD_INSERT);
	insert.addDocument(idDocument(1));
	insert.send(client);

	OpMsgMessage received;
	received.read(peer);
	assertTrue(received.bodyView() == ping.bodyView());
	assertTrue(received.documentViews().empty());
	received.read(peer);
	assertTrue(received.bodyView() == insert.bodyView());
	assertEqual(static_cast<std::size_t>(1), received.documentViews().size());

	// The peer closes the connection before the message is complete.
	const std::string reply = markerReply("one"s);
	peer.sendBytes(reply.data(), static_cast<int>(reply.size() - 1));
	peer.shutdownSend();
	try
	{
		received.read(client);
		fail("truncated reply accepted");
	}
	catch (Poco::IOException&)
	{
	}
}


void BSONTest::testConnectionRejectsOneWayCommand()
{
	// A command that is not a write command would be answered, and the answer read as
	// the reply to the next request.
	Poco::Net::ServerSocket server(Poco::Net::SocketAddress("127.0.0.1"s, 0));
	Connection::Ptr connection = new Connection();
	connection->connect(server.address(), SOCKET_TIMEOUT, SOCKET_TIMEOUT);
	Poco::Net::StreamSocket peer = server.acceptConnection();
	peer.setReceiveTimeout(SOCKET_TIMEOUT);
	const std::string reply = markerReply("pong"s);
	peer.sendBytes(reply.data(), static_cast<int>(reply.size()));

	Database db("db"s);
	Poco::SharedPtr<OpMsgMessage> request = db.createOpMsgMessage();
	request->setCommandName(OpMsgMessage::CMD_PING);
	try
	{
		connection->sendRequest(*request);
		fail("one-way ping sent");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
	assertTrue(connection->isConnected());

	OpMsgMessage response;
	connection->sendRequest(*request, response);
	assertEqual("pong"s, response.bodyView().get<std::string>("marker"));
	OpMsgMessage received;
	received.read(peer);
	assertEqual(static_cast<Poco::UInt32>(0), received.flags() & OpMsgMessage::MSG_MORE_TO_COME);
}


void BSONTest::testConnectionSendsOneWayRequestWithMoreToCome()
{
	// A request created with MSG_MORE_TO_COME gets no reply, also for a command that is not a write command.
	Poco::Net::ServerSocket server(Poco::Net::SocketAddress("127.0.0.1"s, 0));
	Connection connection;
	connection.connect(server.address(), SOCKET_TIMEOUT, SOCKET_TIMEOUT);
	Poco::Net::StreamSocket peer = server.acceptConnection();
	peer.setReceiveTimeout(SOCKET_TIMEOUT);
	const std::string reply = markerReply("pong"s);
	peer.sendBytes(reply.data(), static_cast<int>(reply.size()));

	OpMsgMessage oneWay("db"s, "c"s, OpMsgMessage::MSG_MORE_TO_COME);
	oneWay.setCommandName(OpMsgMessage::CMD_PING);
	connection.sendRequest(oneWay);
	assertTrue(connection.isConnected());

	OpMsgMessage request("db"s, "c"s);
	request.setCommandName(OpMsgMessage::CMD_PING);
	OpMsgMessage response;
	connection.sendRequest(request, response);
	assertEqual("pong"s, response.bodyView().get<std::string>("marker"));

	OpMsgMessage received;
	received.read(peer);
	assertEqual(static_cast<Poco::UInt32>(OpMsgMessage::MSG_MORE_TO_COME), received.flags() & OpMsgMessage::MSG_MORE_TO_COME);
	assertTrue(received.bodyView().exists("ping"));
	received.read(peer);
	assertEqual(static_cast<Poco::UInt32>(0), received.flags() & OpMsgMessage::MSG_MORE_TO_COME);
}


void BSONTest::testConnectionRejectsOneWayRequestWithResponse()
{
	Poco::Net::ServerSocket server(Poco::Net::SocketAddress("127.0.0.1"s, 0));
	Connection connection;
	connection.connect(server.address(), SOCKET_TIMEOUT, SOCKET_TIMEOUT);
	Poco::Net::StreamSocket peer = server.acceptConnection();
	peer.setReceiveTimeout(SOCKET_TIMEOUT);

	OpMsgMessage insert("db"s, "c"s);
	insert.setCommandName(OpMsgMessage::CMD_INSERT);
	insert.addDocument(idDocument(1));
	connection.sendRequest(insert);

	OpMsgMessage ping("db"s, "c"s, OpMsgMessage::MSG_MORE_TO_COME);
	ping.setCommandName(OpMsgMessage::CMD_PING);

	OpMsgMessage response;
	for (OpMsgMessage* pRequest: {&insert, &ping})
	{
		readFromString(response, markerReply("previous"s));
		try
		{
			connection.sendRequest(*pRequest, response);
			fail("a one-way request waits for a reply");
		}
		catch (Poco::InvalidArgumentException& e)
		{
			assertMessageEqual("MongoDB command \"" + pRequest->commandName() + "\" is a one-way request and gets no reply", e.message());
		}
		std::vector<std::string> names;
		pRequest->body().elementNames(names);
		assertFalse(names.empty());
		assertEqual(pRequest->commandName(), names.front());
		assertTrue(connection.isConnected());
		assertTrue(response.bodyView().empty());
		assertEqual(static_cast<Poco::UInt32>(OpMsgMessage::MSG_MORE_TO_COME), pRequest->flags());
	}

	const std::string reply = markerReply("inserted"s);
	peer.sendBytes(reply.data(), static_cast<int>(reply.size()));
	insert.setAcknowledgedRequest(true);
	connection.sendRequest(insert, response);
	assertEqual("inserted"s, response.bodyView().get<std::string>("marker"));

	// The peer received the first and the last request, and nothing of the rejected ones.
	OpMsgMessage received;
	received.read(peer);
	assertEqual(static_cast<Poco::UInt32>(OpMsgMessage::MSG_MORE_TO_COME), received.flags());
	received.read(peer);
	assertEqual(static_cast<Poco::UInt32>(0), received.flags());
	assertTrue(received.bodyView().exists("insert"));
}


namespace
{
	[[nodiscard]] std::string emptyBatchReply(const std::string& batchName, Poco::Int64 cursorId)
		/// Returns a reply with an empty batch of the cursor cursorId on db.c.
	{
		Document body;
		Document& cursor = body.addNewDocument("cursor"s);
		cursor.addNewArray(batchName);
		cursor.add("id"s, cursorId);
		cursor.add("ns"s, "db.c"s);
		body.add("ok"s, 1.0);
		return opMsg(bodySection(serialize(body)));
	}


	[[nodiscard]] std::string cursorKilledReply(Poco::Int64 cursorId)
		/// Returns the reply to killCursors that lists cursorId as killed.
	{
		Document body;
		body.addNewArray("cursorsKilled"s).add(cursorId);
		body.add("ok"s, 1.0);
		return opMsg(bodySection(serialize(body)));
	}


	void setFindWithUnreadableElement(OpMsgMessage& query)
		/// Sets find with apiVersion, an element of the type symbol, which the library
		/// does not support, and apiStrict.
	{
		const std::string comment = "\x0E" "comment\0"s + int32LE(2) + "x\0"s;
		query.setCommandName(OpMsgMessage::CMD_FIND);
		query.bodyWriter().appendString("apiVersion", "1");
		query.bodyWriter().appendRaw(comment);
		query.bodyWriter().appendBool("apiStrict", true);
	}


	[[nodiscard]] bool receivesUnreadableElement(Poco::Net::StreamSocket& peer)
		/// Reads one message; returns true if it has an element of a type that the
		/// library does not support.
	{
		OpMsgMessage message;
		try
		{
			message.read(peer);
		}
		catch (Poco::NotImplementedException&)
		{
			return true;
		}
		return false;
	}
}


void BSONTest::testCursorRepeatsElementsBeforeUnreadableElement()
{
	Poco::Net::ServerSocket server(Poco::Net::SocketAddress("127.0.0.1"s, 0));
	Connection connection;
	connection.connect(server.address(), SOCKET_TIMEOUT, SOCKET_TIMEOUT);
	Poco::Net::StreamSocket peer = server.acceptConnection();
	peer.setReceiveTimeout(SOCKET_TIMEOUT);

	constexpr Poco::Int64 CURSOR_ID = 42;
	const std::string replies = emptyBatchReply("firstBatch"s, CURSOR_ID) +
		emptyBatchReply("nextBatch"s, CURSOR_ID) + cursorKilledReply(CURSOR_ID);
	peer.sendBytes(replies.data(), static_cast<int>(replies.size()));

	OpMsgCursor cursor("db"s, "c"s);
	setFindWithUnreadableElement(cursor.query());
	assertTrue(cursor.next(connection).responseOk());
	assertTrue(cursor.next(connection).responseOk());
	assertEqual(CURSOR_ID, cursor.cursorID());
	cursor.kill(connection);

	assertTrue(receivesUnreadableElement(peer));
	OpMsgMessage received;
	received.read(peer);
	assertEqual(CURSOR_ID, received.bodyView().get<Poco::Int64>("getMore"));
	assertEqual("1"s, received.bodyView().get<std::string>("apiVersion"));
	assertFalse(received.bodyView().exists("apiStrict"));
	received.read(peer);
	assertEqual("c"s, received.bodyView().get<std::string>("killCursors"));
	assertEqual("1"s, received.bodyView().get<std::string>("apiVersion"));

	// kill() after the first batch reads the body of find.
	{
		const std::string killReplies = emptyBatchReply("firstBatch"s, CURSOR_ID) + cursorKilledReply(CURSOR_ID);
		peer.sendBytes(killReplies.data(), static_cast<int>(killReplies.size()));

		OpMsgCursor killedCursor("db"s, "c"s);
		setFindWithUnreadableElement(killedCursor.query());
		assertTrue(killedCursor.next(connection).responseOk());
		assertEqual(CURSOR_ID, killedCursor.cursorID());
		killedCursor.kill(connection);

		assertTrue(receivesUnreadableElement(peer));
		received.read(peer);
		assertEqual("c"s, received.bodyView().get<std::string>("killCursors"));
		assertEqual("1"s, received.bodyView().get<std::string>("apiVersion"));
		assertFalse(received.bodyView().exists("apiStrict"));
	}
}


namespace
{
	[[nodiscard]] Document documentFromBytes(const std::string& bytes)
		/// Returns the document that Document::read() reads from bytes.
	{
		std::istringstream istr(bytes);
		Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
		Document document;
		document.read(reader);
		return document;
	}

	[[nodiscard]] Document allTypesDocument()
		/// Returns a document with an element of every type.
	{
		Document document;
		document.add("d"s, 1.5);
		document.add("s"s, "text"s);
		document.addNewDocument("doc"s).add("x"s, 1);
		Array& array = document.addNewArray("arr"s);
		array.add(1);
		array.add("two"s);
		document.add("bin"s, Binary::Ptr(new Binary("abc"s, Binary::SUBTYPE_USER_DEFINED)));
		document.add("old"s, Binary::Ptr(new Binary(int32LE(4) + "wxyz"s, Binary::SUBTYPE_BINARY_OLD)));
		document.add("oid"s, ObjectId::Ptr(new ObjectId("0123456789abcdef01234567"s)));
		document.add("b"s, true);
		document.add("t"s, Poco::Timestamp(1700000000123000));
		document.add("n"s, NullValue());
		document.add("re"s, RegularExpression::Ptr(new RegularExpression("^a"s, "i"s)));
		JavaScriptCode::Ptr code = new JavaScriptCode();
		code->setCode("return 1;"s);
		document.add("js"s, code);
		document.add("i"s, -7);
		document.add("ts"s, BSONTimestamp{Poco::Timestamp(1700000000000000), 3});
		document.add("l"s, static_cast<Poco::Int64>(1) << 40);
		document.add("dec"s, Decimal128::Ptr(new Decimal128(1, 0x3040000000000000)));
		document.add("min"s, MinKey{});
		document.add("max"s, MaxKey{});
		document.add("nan"s, std::numeric_limits<double>::quiet_NaN());
		document.add("big"s, 1e300);
		return document;
	}

	[[nodiscard]] std::string nestedBytes(char type, int levels)
		/// Returns an empty document nested in levels documents or arrays named d.
	{
		std::string bytes = bsonDocument(""s);
		for (int i = 0; i < levels; ++i)
			bytes = bsonDocument(element(type, "d"s, bytes));
		return bytes;
	}
}


void BSONTest::testDocumentReadWriteSameBytes()
{
	// Every element type is written back as it was read.
	const std::string bytes = serialize(allTypesDocument());
	assertTrue(serialize(documentFromBytes(bytes)) == bytes);
	Document built = documentFromBytes(bytes);
	assertFalse(built.get("d"s).isNull());
	assertTrue(serialize(built) == bytes);

	// Levels that are not made are written byte for byte: written from Element objects,
	// the options would be sorted and the boolean written as 1.
	const std::string nested = bsonDocument(element('\x0B', "re"s, "^a\0xmi\0"s) + element('\x08', "b"s, "\x02"s));
	const std::string outer = bsonDocument(element('\x03', "inner"s, nested) + element('\x10', "i"s, int32LE(1)));
	Document document = documentFromBytes(outer);
	assertTrue(serialize(document) == outer);
	document.add("j"s, 2);
	assertTrue(serialize(document).starts_with(int32LE(static_cast<Poco::Int32>(outer.size() + 7)) + element('\x03', "inner"s, nested)));
}


void BSONTest::testDocumentReadAccessorsMatchBuilt()
{
	// A document reads the same values from its bytes as from its Element objects.
	const Document source = allTypesDocument();
	const std::string bytes = serialize(source);
	const Document encoded = documentFromBytes(bytes);
	Document built = documentFromBytes(bytes);
	assertFalse(built.get("d"s).isNull());

	for (const Document* pDocument: {&encoded, static_cast<const Document*>(&built)})
	{
		const Document& document = *pDocument;
		assertEqual(source.size(), document.size());
		std::vector<std::string> names;
		document.elementNames(names);
		std::vector<std::string> sourceNames;
		source.elementNames(sourceNames);
		assertTrue(names == sourceNames);
		assertTrue(document.exists("s"s));
		assertFalse(document.exists("missing"s));
		assertEqual(source.toString(), document.toString());
		assertEqual(source.toString(2), document.toString(2));

		assertEqual(1.5, document.get<double>("d"s));
		assertEqual("text"s, document.get<std::string>("s"s));
		assertTrue(document.get<bool>("b"s));
		assertEqual(-7, document.get<Poco::Int32>("i"s));
		assertEqual(static_cast<Poco::Int64>(1) << 40, document.get<Poco::Int64>("l"s));
		assertTrue(document.get<Poco::Timestamp>("t"s) == Poco::Timestamp(1700000000123000));
		const BSONTimestamp timestamp = document.get<BSONTimestamp>("ts"s);
		assertTrue(timestamp.ts == Poco::Timestamp(1700000000000000));
		assertEqual(3u, timestamp.inc);
		assertTrue(document.get<NullValue>("n"s) == NullValue(0));
		assertTrue(document.isType<MinKey>("min"s));
		assertTrue(document.isType<MaxKey>("max"s));
		document.get<MinKey>("min"s);
		document.get<MaxKey>("max"s);
		assertTrue(document.isType<Document::Ptr>("doc"s));
		assertFalse(document.isType<Poco::Int32>("s"s));
		assertFalse(document.isType<Poco::Int32>("missing"s));

		assertEqual("def"s, document.get<std::string>("i"s, "def"s));
		assertEqual(5, document.get<Poco::Int32>("missing"s, 5));
		assertEqual("text"s, document.get<std::string>("s"s, "def"s));
		assertTrue(document.get<Document::Ptr>("s"s, nullptr).isNull());
		try
		{
			document.get<Poco::Int32>("s"s);
			fail("string read as Int32");
		}
		catch (Poco::BadCastException&)
		{
		}
		try
		{
			document.get<NullValue>("i"s);
			fail("Int32 read as null");
		}
		catch (Poco::BadCastException&)
		{
		}
		try
		{
			document.get<Poco::Timestamp>("ts"s);
			fail("BSON timestamp read as a date");
		}
		catch (Poco::BadCastException&)
		{
		}
		try
		{
			document.get<Poco::Int32>("missing"s);
			fail("missing element read");
		}
		catch (Poco::NotFoundException&)
		{
		}

		assertEqual(static_cast<Poco::Int64>(1), document.getInteger("d"s));
		assertEqual(static_cast<Poco::Int64>(-7), document.getInteger("i"s));
		assertEqual(static_cast<Poco::Int64>(1) << 40, document.getInteger("l"s));
		for (const std::string& name: {"nan"s, "big"s})
		{
			try
			{
				static_cast<void>(document.getInteger(name));
				fail("double outside the range of Int64 read as an integer");
			}
			catch (Poco::RangeException&)
			{
			}
		}
		try
		{
			static_cast<void>(document.getInteger("s"s));
			fail("string read as an integer");
		}
		catch (Poco::BadCastException&)
		{
		}

		assertEqual(1, document.get<Document::Ptr>("doc"s)->get<Poco::Int32>("x"s));
		assertEqual("two"s, document.get<Array::Ptr>("arr"s)->get<std::string>(1));
		assertEqual("abc"s, document.get<Binary::Ptr>("bin"s)->toRawString());
		assertEqual(int32LE(4) + "wxyz"s, document.get<Binary::Ptr>("old"s)->toRawString());
		assertEqual("0123456789abcdef01234567"s, document.get<ObjectId::Ptr>("oid"s)->toString());
		assertEqual("i"s, document.get<RegularExpression::Ptr>("re"s)->getOptions());
		assertEqual("return 1;"s, document.get<JavaScriptCode::Ptr>("js"s)->getCode());
		assertEqual(static_cast<Poco::UInt64>(1), document.get<Decimal128::Ptr>("dec"s)->low());
	}

	// The first of equal names, by a scan and through the name index of a larger document.
	const Document duplicate = documentFromBytes(bsonDocument(element('\x10', "a"s, int32LE(1)) + element('\x10', "a"s, int32LE(2))));
	assertEqual(1, duplicate.get<Poco::Int32>("a"s));
	std::string elements;
	for (int i = 0; i < 40; ++i)
		elements += element('\x10', "f" + std::to_string(i), int32LE(i));
	elements += element('\x10', "f7"s, int32LE(100));
	const std::string largeBytes = bsonDocument(elements);
	const Document large = documentFromBytes(largeBytes);
	Document largeBuilt = documentFromBytes(largeBytes);
	assertFalse(largeBuilt.get("f0"s).isNull());
	for (const Document* pDocument: {&large, static_cast<const Document*>(&largeBuilt)})
	{
		assertTrue(pDocument->exists("f39"s));
		for (int i = 0; i < 40; ++i)
			assertEqual(i, pDocument->get<Poco::Int32>("f" + std::to_string(i)));
		assertTrue(pDocument->exists("f39"s));
		assertFalse(pDocument->exists("g"s));
		assertEqual(static_cast<Poco::Int64>(7), pDocument->getInteger("f7"s));
		assertEqual(static_cast<std::size_t>(41), pDocument->size());
	}

	// Built after the lookups made the name index: the elements keep their order and the duplicate.
	Document indexedBuilt = documentFromBytes(largeBytes);
	for (int i = 0; i < 40; ++i)
		assertEqual(i, indexedBuilt.get<Poco::Int32>("f" + std::to_string(i)));
	indexedBuilt.add("g"s, 1);
	assertTrue(serialize(indexedBuilt) == bsonDocument(elements + element('\x10', "g"s, int32LE(1))));
}


void BSONTest::testDocumentReadChangeThroughPointer()
{
	// Changes through the objects a document hands out are part of the document.
	Document source;
	Document& inner = source.addNewDocument("doc"s);
	inner.addNewDocument("deeper"s).add("z"s, 0);
	source.addNewArray("arr"s).add(1);
	source.add("bin"s, Binary::Ptr(new Binary("abc"s, Binary::SUBTYPE_USER_DEFINED)));
	const std::string bytes = serialize(source);

	Document document = documentFromBytes(bytes);
	document.get<Document::Ptr>("doc"s)->get<Document::Ptr>("deeper"s)->add("added"s, 2);
	assertEqual(2, documentFromBytes(serialize(document)).get<Document::Ptr>("doc"s)->get<Document::Ptr>("deeper"s)->get<Poco::Int32>("added"s));

	Document array = documentFromBytes(bytes);
	array.get<Array::Ptr>("arr"s)->add(3);
	assertEqual(3, documentFromBytes(serialize(array)).get<Array::Ptr>("arr"s)->get<Poco::Int32>(1));

	Document binary = documentFromBytes(bytes);
	binary.get<Binary::Ptr>("bin"s)->buffer()[0] = 'z';
	assertEqual("zbc"s, documentFromBytes(serialize(binary)).get<Binary::Ptr>("bin"s)->toRawString());

	Document generic = documentFromBytes(bytes);
	Document::Ptr fromElement = static_cast<const ConcreteElement<Document::Ptr>&>(*generic.get("doc"s)).value();
	fromElement->add("added"s, 4);
	assertEqual(4, documentFromBytes(serialize(generic)).get<Document::Ptr>("doc"s)->get<Poco::Int32>("added"s));
}


void BSONTest::testArrayReadPositions()
{
	// An array read from BSON finds the element named by the position, as a built one.
	const std::string bytes = bsonDocument(
		element('\x04', "canonical"s, bsonDocument(element('\x10', "0"s, int32LE(10)) + element('\x10', "1"s, int32LE(11)) + element('\x10', "2"s, int32LE(12)))) +
		element('\x04', "gap"s, bsonDocument(element('\x10', "0"s, int32LE(50)) + element('\x10', "5"s, int32LE(51)))) +
		element('\x04', "duplicate"s, bsonDocument(element('\x10', "1"s, int32LE(60)) + element('\x10', "1"s, int32LE(61)))));
	const Document document = documentFromBytes(bytes);
	for (const std::string& name: {"canonical"s, "gap"s, "duplicate"s})
	{
		const Array::Ptr encoded = document.get<Array::Ptr>(name);
		Array::Ptr built = new Array(*encoded);
		built->reserve(built->size());
		assertEqual(encoded->toString(), built->toString());
	}
	for (const bool build: {false, true})
	{
		const Document read = documentFromBytes(bytes);
		const auto array = [&read, build](const std::string& name)
		{
			Array::Ptr result = read.get<Array::Ptr>(name);
			// reserve() makes the Element objects.
			if (build)
				result->reserve(result->size());
			return result;
		};
		const Array::Ptr canonical = array("canonical"s);
		assertEqual(10, canonical->get<Poco::Int32>(0));
		assertEqual(12, canonical->get<Poco::Int32>(2));
		assertEqual(static_cast<Poco::Int64>(11), canonical->getInteger(1));
		assertTrue(canonical->isType<Poco::Int32>(1));
		assertEqual(-1, canonical->get<Poco::Int32>(3, -1));
		assertEqual("x"s, canonical->get<std::string>(0, "x"s));

		const Array::Ptr gap = array("gap"s);
		try
		{
			gap->get<Poco::Int32>(1);
			fail("element 1 found in an array whose second element is named 5");
		}
		catch (Poco::NotFoundException&)
		{
		}
		assertEqual(51, gap->get<Poco::Int32>(5));
		assertEqual(static_cast<Poco::Int64>(51), gap->getInteger(5));
		assertFalse(gap->isType<Poco::Int32>(1));

		const Array::Ptr duplicate = array("duplicate"s);
		assertEqual(60, duplicate->get<Poco::Int32>(1));
	}
}


void BSONTest::testDocumentReadWriteDepth()
{
	// A document read from BSON is checked for its depth where it is written deeper than it was read.
	const Document::Ptr deep = new Document(documentFromBytes(nestedBytes('\x03', 511)));
	Document underOne;
	underOne.add("deep"s, deep);
	assertFalse(serialize(underOne).empty());

	Document underTwo;
	underTwo.addNewDocument("x"s).add("deep"s, deep);
	Poco::BSON::Writer writer;
	try
	{
		underTwo.write(writer);
		fail("document nested 513 levels deep written");
	}
	catch (Poco::InvalidArgumentException&)
	{
	}
	assertEqual(static_cast<std::size_t>(0), writer.size());

	// Malformed nested bytes found by the depth check
	const Document::Ptr malformed = new Document(documentFromBytes(bsonDocument(element('\x03', "d"s, overlongStringDocument()))));
	Document outer;
	outer.add("m"s, malformed);
	try
	{
		static_cast<void>(serialize(outer));
		fail("malformed nested document written");
	}
	catch (Poco::DataFormatException&)
	{
	}
}


void BSONTest::testDocumentOwnBytes()
{
	Document body;
	body.addNewDocument("tags"s).add("dc"s, "east"s);
	Document& big = body.addNewDocument("big"s);
	for (int i = 0; i < 40; ++i)
		big.add("f" + std::to_string(i), i);
	body.add("ok"s, 1.0);
	OpMsgMessage response;
	readFromString(response, opMsg(bodySection(serialize(body))));
	std::shared_ptr<const Poco::Buffer<char>> received = response.receivedBytes();
	const long unheld = received.use_count();

	Document::Ptr kept = response.body().get<Document::Ptr>("big"s);
	assertEqual(30, kept->get<Poco::Int32>("f30"s));
	const long held = received.use_count();
	assertTrue(held > unheld);
	kept->ownBytes();
	assertEqual(held - 1, received.use_count());

	// A built document gives the documents in it their own bytes. The body keeps the bytes
	// it was read from until its own ownBytes().
	Document copy(response.body());
	assertFalse(copy.get("ok"s).isNull());
	copy.ownBytes();
	assertEqual(unheld + 1, received.use_count());
	response.body().ownBytes();
	assertEqual(unheld, received.use_count());

	// The kept documents and their name index are read after the reply is released.
	response.clear();
	received.reset();
	assertEqual(30, kept->get<Poco::Int32>("f30"s));
	assertTrue(kept->exists("f39"s));
	assertEqual(static_cast<Poco::Int64>(39), kept->getInteger("f39"s));
	assertEqual("east"s, copy.get<Document::Ptr>("tags"s)->get<std::string>("dc"s));
}


void BSONTest::testOpMsgKeptDocumentsSurviveNextRead()
{
	// The documents of a reply keep their bytes when the message receives the next reply,
	// of the same size or larger.
	for (const std::string& next: {batchReply("firstBatch"s, serialize(idDocument(8))), markerReply(std::string(1000, 'x'))})
	{
		OpMsgMessage response;
		readFromString(response, batchReply("firstBatch"s, serialize(idDocument(9))));
		const Document::Ptr sequence = response.responseDocuments()[0];
		const Document::Ptr batch = response.responseDocuments()[1];
		const Document::Ptr cursor = response.body().get<Document::Ptr>("cursor"s);
		readFromString(response, next);
		assertEqual(9, sequence->get<Poco::Int32>("_id"s));
		assertEqual(2, batch->get<Poco::Int32>("b"s));
		assertEqual("db.c"s, cursor->get<std::string>("ns"s));
		assertEqual(static_cast<Poco::Int64>(0), cursor->get<Poco::Int64>("id"s));
	}
}


void BSONTest::testDocumentReadCorruptNestedDocument()
{
	// A malformed nested document is found when its level is made, not by read().
	const std::string bytes = bsonDocument(element('\x03', "d"s, overlongStringDocument()) + element('\x10', "ok"s, int32LE(1)));
	Document document = documentFromBytes(bytes);
	assertEqual(1, document.get<Poco::Int32>("ok"s));
	assertEqual(static_cast<Poco::Int64>(1), document.getInteger("ok"s));
	assertTrue(document.isType<Document::Ptr>("d"s));
	for (int i = 0; i < 2; ++i)
	{
		try
		{
			document.get<Document::Ptr>("d"s);
			fail("malformed nested document made");
		}
		catch (Poco::DataFormatException&)
		{
		}
	}
	try
	{
		static_cast<void>(document.toString());
		fail("malformed nested document shown");
	}
	catch (Poco::DataFormatException&)
	{
	}
	// Unchanged and still read from its bytes.
	assertEqual(static_cast<std::size_t>(2), document.size());
	assertEqual(1, document.get<Poco::Int32>("ok"s));
	assertTrue(serialize(document) == bytes);
}


void BSONTest::testDocumentReadCopiesIndependent()
{
	Document source;
	source.addNewDocument("doc"s).add("x"s, 1);
	source.add("i"s, 2);
	const Document document = documentFromBytes(serialize(source));

	// A copy of a document read from BSON makes its own levels.
	Document copy(document);
	Document assigned;
	assigned = document;
	assertEqual(2, copy.get<Poco::Int32>("i"s));
	copy.get<Document::Ptr>("doc"s)->add("y"s, 3);
	assertFalse(document.get<Document::Ptr>("doc"s)->exists("y"s));

	assertEqual(1, assigned.get<Document::Ptr>("doc"s)->get<Poco::Int32>("x"s));
	assigned.get<Document::Ptr>("doc"s)->add("z"s, 4);
	assertFalse(document.get<Document::Ptr>("doc"s)->exists("z"s));
	assertFalse(copy.get<Document::Ptr>("doc"s)->exists("z"s));
}


void BSONTest::testDocumentCopyAfterChange()
{
	// A copy of a document that a change built from its bytes is equal to it and isolated from it.
	Document source;
	source.addNewDocument("doc"s).add("x"s, 1);
	source.add("i"s, 2);
	Document document = documentFromBytes(serialize(source));
	document.add("j"s, 3);
	Document copy(document);
	assertEqual(static_cast<std::size_t>(3), copy.size());
	assertTrue(serialize(copy) == serialize(document));

	copy.add("k"s, 4);
	assertTrue(document.remove("i"s));
	assertFalse(document.exists("k"s));
	assertEqual(static_cast<std::size_t>(2), document.size());
	assertEqual(static_cast<std::size_t>(4), copy.size());
	assertEqual(2, copy.get<Poco::Int32>("i"s));
	copy.clear();
	assertEqual(1, document.get<Document::Ptr>("doc"s)->get<Poco::Int32>("x"s));
	assertEqual(3, document.get<Poco::Int32>("j"s));

	// A document whose level is made keeps its bytes; the copy has the changed nested document.
	const Document made = documentFromBytes(serialize(source));
	assertFalse(made.get("doc"s).isNull());
	made.get<Document::Ptr>("doc"s)->add("y"s, 5);
	const Document copyOfMade(made);
	assertTrue(serialize(copyOfMade) == serialize(made));
	assertEqual(5, copyOfMade.get<Document::Ptr>("doc"s)->get<Poco::Int32>("y"s));
}


void BSONTest::testDocumentReadAppends()
{
	// read() into a document with elements appends, also elements of names it has.
	const std::string bytes = bsonDocument(element('\x10', "a"s, int32LE(2)) + element('\x10', "b"s, int32LE(3)));
	Document built;
	built.add("a"s, 1);
	Document encoded = documentFromBytes(bsonDocument(element('\x10', "a"s, int32LE(1))));
	for (Document* pDocument: {&built, &encoded})
	{
		std::istringstream istr(bytes);
		Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
		assertEqual(static_cast<Poco::Int32>(bytes.size()), pDocument->read(reader, static_cast<Poco::Int32>(bytes.size())));
		assertEqual(static_cast<std::size_t>(3), pDocument->size());
		assertEqual(1, pDocument->get<Poco::Int32>("a"s));
		assertEqual(3, pDocument->get<Poco::Int32>("b"s));
		assertTrue(serialize(*pDocument) == bsonDocument(element('\x10', "a"s, int32LE(1)) + element('\x10', "a"s, int32LE(2)) + element('\x10', "b"s, int32LE(3))));
	}
}


void BSONTest::testOpMsgDocumentsHoldReceivedBytes()
{
	// The documents of a reply read from the received bytes instead of copies, whether
	// body() or responseDocuments() makes them.
	for (const bool bodyFirst: {true, false})
	{
		OpMsgMessage response;
		readFromString(response, batchReply("firstBatch"s, serialize(idDocument(1))));
		const std::shared_ptr<const Poco::Buffer<char>> received = response.receivedBytes();
		const long before = received.use_count();
		if (bodyFirst)
			assertEqual("db.c"s, response.body().get<Document::Ptr>("cursor"s)->get<std::string>("ns"s));
		else
			assertEqual(static_cast<std::size_t>(3), response.responseDocuments().size());
		assertTrue(received.use_count() > before);
	}
}


void BSONTest::testDocumentMoveLeavesEmpty()
{
	// The source of a move is an empty built document, whether it was built or read from BSON.
	Document built;
	built.add("a"s, 1);
	const std::string bytes = serialize(built);
	for (const bool encoded: {false, true})
	{
		Document constructed = encoded ? documentFromBytes(bytes) : built;
		Document target(std::move(constructed));
		Document assigned = encoded ? documentFromBytes(bytes) : built;
		Document other;
		other = std::move(assigned);
		for (Document* pSource: {&constructed, &assigned})
		{
			assertEqual(static_cast<std::size_t>(0), pSource->size());
			assertFalse(pSource->exists("a"s));
			assertEqual("{}"s, pSource->toString());
			pSource->add("b"s, 2);
			assertEqual(2, pSource->get<Poco::Int32>("b"s));
			assertTrue(serialize(*pSource) == bsonDocument(element('\x10', "b"s, int32LE(2))));
		}
		assertEqual(1, target.get<Poco::Int32>("a"s));
		assertEqual(1, other.get<Poco::Int32>("a"s));
	}
}


void BSONTest::testArrayMoveLeavesEmpty()
{
	Document source;
	source.addNewArray("arr"s).add(1).add("1"s, 2);
	Document document = documentFromBytes(serialize(source));
	const std::string bytes = serialize(*source.get<Array::Ptr>("arr"s));
	for (Document* pDocument: {&source, &document})
	{
		Array constructed(*pDocument->get<Array::Ptr>("arr"s));
		Array target(std::move(constructed));
		Array assigned(*pDocument->get<Array::Ptr>("arr"s));
		Array other;
		other.add("replaced"s);
		other = std::move(assigned);
		for (Array* pSource: {&constructed, &assigned})
		{
			assertTrue(pSource->empty());
			pSource->add(7);
			assertEqual(7, pSource->get<Poco::Int32>(0));
		}
		for (const Array* pTarget: {&target, &other})
		{
			assertEqual(2, pTarget->get<Poco::Int32>(1));
			assertTrue(serialize(*pTarget) == bytes);
		}
	}
}


void BSONTest::testTagsDoNotHoldReply()
{
	// Tags kept from a reply do not keep the bytes of the reply in memory.
	Document body;
	body.add("isWritablePrimary"s, true);
	body.add("setName"s, "rs"s);
	body.addNewDocument("tags"s).add("dc"s, "east"s);
	body.add("ok"s, 1.0);
	ServerDescription description;
	std::optional<ReadPreference> preference;
	std::weak_ptr<const Poco::Buffer<char>> received;
	{
		OpMsgMessage response;
		readFromString(response, opMsg(bodySection(serialize(body))));
		received = response.receivedBytes();
		static_cast<void>(description.updateFromHelloResponse(response.body(), 100));
		preference.emplace(ReadPreference::Nearest, *response.body().get<Document::Ptr>("tags"s));
		assertFalse(received.expired());
	}
	assertTrue(received.expired());
	assertEqual("east"s, description.tags().get<std::string>("dc"s));
	assertEqual("east"s, preference->tags().get<std::string>("dc"s));
}


namespace
{
	[[nodiscard]] bool pointsInto(std::string_view view, const Poco::Buffer<char>& bytes)
		/// Returns true if view lies within bytes.
	{
		const std::less_equal<const char*> notAfter;
		return notAfter(bytes.begin(), view.data()) && notAfter(view.data() + view.size(), bytes.begin() + bytes.size());
	}

	[[nodiscard]] const std::string& storedString(const Element::Ptr& element)
		/// Returns the value of a string element.
	{
		return static_cast<const ConcreteElement<std::string>&>(*element).value();
	}
}


void BSONTest::testDocumentGetStringView()
{
	// Longer than the buffer of a short std::string, so that a copy is made on the heap.
	const std::string text = "a string that does not fit into a short std::string"s;
	const std::string_view def = "default";
	Document built;
	built.add("s"s, text);
	built.add("i"s, 7);
	Array& builtArray = built.addNewArray("arr"s);
	builtArray.add(text);
	builtArray.add(8);

	const auto checkStringView = [this, &text, def](const auto& document, const auto& stringKey, const auto& int32Key, const auto& missingKey)
	{
		assertTrue(document.template get<std::string_view>(stringKey) == text);
		assertTrue(document.template get<std::string_view>(stringKey, def) == text);
		assertTrue(document.template get<std::string_view>(missingKey, def).data() == def.data());
		assertTrue(document.template get<std::string_view>(int32Key, def).data() == def.data());
		assertTrue(document.template isType<std::string_view>(stringKey));
		assertFalse(document.template isType<std::string_view>(int32Key));
		assertFalse(document.template isType<std::string_view>(missingKey));
		try
		{
			document.template get<std::string_view>(missingKey);
			fail("missing element read");
		}
		catch (Poco::NotFoundException&)
		{
		}
		try
		{
			document.template get<std::string_view>(int32Key);
			fail("Int32 read as a string");
		}
		catch (Poco::BadCastException&)
		{
		}
	};

	// A built document: the view refers to the string of the element.
	checkStringView(built, "s"s, "i"s, "missing"s);
	checkStringView(builtArray, std::size_t{0}, std::size_t{1}, std::size_t{2});
	assertTrue(built.get<std::string_view>("s"s).data() == storedString(built.get("s"s)).data());
	assertTrue(builtArray.get<std::string_view>(0).data() == storedString(builtArray.get(0)).data());

	// A document read from BSON: the view refers to the received bytes until ownBytes().
	OpMsgMessage response;
	readFromString(response, opMsg(bodySection(serialize(built))));
	const std::shared_ptr<const Poco::Buffer<char>> received = response.receivedBytes();
	Document& body = response.body();
	checkStringView(body, "s"s, "i"s, "missing"s);
	assertTrue(pointsInto(body.get<std::string_view>("s"s), *received));
	// Through a copy, so that body is still read from the bytes when ownBytes() copies them.
	Array::Ptr pArray = Document(body).get<Array::Ptr>("arr"s);
	checkStringView(*pArray, std::size_t{0}, std::size_t{1}, std::size_t{2});
	assertTrue(pointsInto(pArray->get<std::string_view>(0), *received));
	body.ownBytes();
	pArray->ownBytes();
	for (const std::string_view owned: {body.get<std::string_view>("s"s), pArray->get<std::string_view>(0)})
	{
		assertTrue(owned == text);
		assertFalse(pointsInto(owned, *received));
	}

	// Making the Element objects keeps the bytes that a view taken before refers to. No
	// nested document holds them.
	Document flat;
	flat.add("s"s, text);
	Document document = documentFromBytes(serialize(flat));
	const std::string_view kept = document.get<std::string_view>("s"s);
	assertFalse(document.get("s"s).isNull());
	assertTrue(kept == text);

	// So does remove() without an element of that name.
	std::weak_ptr<const Poco::Buffer<char>> bytes;
	Document last;
	{
		OpMsgMessage flatResponse;
		readFromString(flatResponse, opMsg(bodySection(serialize(flat))));
		bytes = flatResponse.receivedBytes();
		last = flatResponse.body();
	}
	assertFalse(last.remove("missing"s));
	assertFalse(bytes.expired());
	assertTrue(last.remove("s"s));
	assertTrue(bytes.expired());
}


void BSONTest::testDocumentReadHandedOutChangeKept()
{
	// A change through an object that a document read from BSON handed out without making its
	// level stays part of the document, whatever is done with the document next.
	const auto sourceDocument = [](bool changed)
	{
		Document document;
		Document& deeper = document.addNewDocument("doc"s).addNewDocument("deeper"s);
		deeper.add("z"s, 0);
		Array& array = document.addNewArray("arr"s);
		array.add(1);
		if (changed)
		{
			deeper.add("added"s, 3);
			array.add(4);
		}
		document.add("bin"s, Binary::Ptr(new Binary(changed ? "zbc"s : "abc"s, Binary::SUBTYPE_USER_DEFINED)));
		document.add("i"s, 1);
		return document;
	};
	const std::string bytes = serialize(sourceDocument(false));

	const std::vector<std::function<std::string(Document&)>> nextSteps = {
		[](Document& document) { return serialize(document); },
		[](Document& document) { return serialize(Document(document)); },
		[](Document& document) { Document assigned; assigned = document; return serialize(assigned); },
		[](Document& document) { Document swapped; std::swap(swapped, document); return serialize(swapped); },
		[](Document& document) { static_cast<void>(document.get("i"s)); return serialize(document); },
		[](Document& document) { document.add("j"s, 2); return serialize(document); },
		[](Document& document) { document.remove("i"s); return serialize(document); },
		[](Document& document) { document.ownBytes(); return serialize(document); }
	};
	for (const auto& next: nextSteps)
	{
		Document document = documentFromBytes(bytes);
		document.get<Document::Ptr>("doc"s)->get<Document::Ptr>("deeper"s)->add("added"s, 3);
		document.get<Array::Ptr>("arr"s)->add(4);
		document.get<Binary::Ptr>("bin"s)->buffer()[0] = 'z';
		Document expected = sourceDocument(true);
		assertTrue(next(document) == next(expected));
	}
}


void BSONTest::testDocumentReadHandOutBesideMalformedSibling()
{
	// A nested document is handed out although a sibling is malformed. The calls that make the
	// level throw and leave the document unchanged.
	const std::string bytes = bsonDocument(element('\x03', "good"s, bsonDocument(element('\x10', "x"s, int32LE(1)))) +
		element('\x03', "bad"s, overlongStringDocument()));
	Document document = documentFromBytes(bytes);
	const Document::Ptr good = document.get<Document::Ptr>("good"s);
	assertEqual(1, good->get<Poco::Int32>("x"s));
	const std::vector<std::function<void()>> levelCalls = {
		[&document]() { static_cast<void>(document.get("x"s)); },
		[&document]() { static_cast<void>(document.toString()); },
		[&document]() { static_cast<void>(serialize(document)); },
		[&document]() { document.add("y"s, 2); }
	};
	for (const auto& call: levelCalls)
	{
		try
		{
			call();
			fail("level with a malformed nested document made");
		}
		catch (Poco::DataFormatException&)
		{
		}
		assertEqual(static_cast<std::size_t>(2), document.size());
		assertTrue(document.get<Document::Ptr>("good"s) == good);
	}
}


void BSONTest::testDocumentReadHandsOutSameObject()
{
	// A document read from BSON hands out one object per element, also after its level is made.
	Document source;
	source.addNewDocument("doc"s).add("x"s, 1);
	source.add("bin"s, Binary::Ptr(new Binary("abc"s, Binary::SUBTYPE_USER_DEFINED)));
	source.add("i"s, 7);
	Array& sourceArray = source.addNewArray("arr"s);
	sourceArray.add(Document::Ptr(new Document()));
	sourceArray.add(Array::Ptr(new Array()));
	sourceArray.add(Binary::Ptr(new Binary("def"s, Binary::SUBTYPE_USER_DEFINED)));
	const std::string bytes = serialize(source);

	for (const bool build: {false, true})
	{
		const Document document = documentFromBytes(bytes);
		const Document::Ptr doc = document.get<Document::Ptr>("doc"s);
		const Array::Ptr array = document.get<Array::Ptr>("arr"s);
		const Binary::Ptr binary = document.get<Binary::Ptr>("bin"s, nullptr);
		const Document::Ptr item = array->get<Document::Ptr>(0);
		const Array::Ptr itemArray = array->get<Array::Ptr>(1, nullptr);
		const Binary::Ptr itemBinary = array->get<Binary::Ptr>(2);
		assertTrue(document.exists("doc"s));
		assertTrue(document.isType<Document::Ptr>("doc"s));
		assertFalse(document.isType<Array::Ptr>("doc"s));
		assertTrue(document.isType<Binary::Ptr>("bin"s));
		assertTrue(array->isType<Array::Ptr>(1));
		assertEqual(static_cast<std::size_t>(4), document.size());
		if (build)
		{
			assertFalse(document.get("i"s).isNull());
			assertFalse(array->get(0).isNull());
		}

		assertTrue(document.get<Document::Ptr>("doc"s) == doc);
		assertTrue(document.get<Document::Ptr>("doc"s, nullptr) == doc);
		assertTrue(document.get<Array::Ptr>("arr"s, nullptr) == array);
		assertTrue(document.get<Binary::Ptr>("bin"s) == binary);
		assertTrue(array->get<Document::Ptr>(0, nullptr) == item);
		assertTrue(array->get<Array::Ptr>(1) == itemArray);
		assertTrue(array->get<Binary::Ptr>(2, nullptr) == itemBinary);
		assertEqual(1, doc->get<Poco::Int32>("x"s));
		assertEqual("abc"s, binary->toRawString());
		assertEqual("def"s, itemBinary->toRawString());

		// The default for a missing element and for one of another type.
		assertTrue(document.get<Document::Ptr>("missing"s, nullptr).isNull());
		assertTrue(document.get<Document::Ptr>("arr"s, nullptr).isNull());
		assertTrue(document.get<Binary::Ptr>("i"s, nullptr).isNull());
		assertTrue(array->get<Document::Ptr>(3, nullptr).isNull());
		assertTrue(array->get<Array::Ptr>(0, nullptr).isNull());
		assertTrue(document.exists("doc"s));
		assertTrue(document.isType<Document::Ptr>("doc"s));
	}
}


void BSONTest::testDocumentReadHandOutReverseOrder()
{
	// The documents of an array read from BSON, handed out from the last to the first, are
	// the same objects before and after so many are taken out of order that the level is made.
	constexpr Poco::Int32 count = 100;
	const auto sourceDocument = [](bool changed)
	{
		Document document;
		Array& array = document.addNewArray("arr"s);
		for (Poco::Int32 i = 0; i < count; ++i)
		{
			Document::Ptr item(new Document());
			item->add("v"s, i);
			if (changed && (i == 0 || i == count - 1))
				item->add("changed"s, true);
			array.add(item);
		}
		return document;
	};
	const Document document = documentFromBytes(serialize(sourceDocument(false)));
	const Array::Ptr array = document.get<Array::Ptr>("arr"s);
	std::vector<Document::Ptr> items(count);
	for (std::size_t pos = count; pos-- > 0;)
	{
		items[pos] = array->get<Document::Ptr>(pos);
		assertEqual(static_cast<Poco::Int32>(pos), items[pos]->get<Poco::Int32>("v"s));
		if (pos == count - 1)
			items[pos]->add("changed"s, true);
	}
	items[0]->add("changed"s, true);
	for (std::size_t pos = 0; pos < count; ++pos)
		assertTrue(array->get<Document::Ptr>(pos) == items[pos]);
	assertTrue(serialize(document) == serialize(sourceDocument(true)));
}


void BSONTest::testDocumentGetDuplicateNameFirst()
{
	// A level made from BSON may hold a name twice: get() returns the first element, whether
	// it scans a small level or looks the name up in the index of a large one.
	for (const int count: {3, 200})
	{
		std::string elements = element('\x10', "a"s, int32LE(1));
		for (int i = 0; i < count - 2; ++i)
			elements += element('\x10', "f" + std::to_string(i), int32LE(i));
		elements += element('\x10', "a"s, int32LE(2));
		const Document document = documentFromBytes(bsonDocument(elements));
		const Element::Ptr found = document.get("a"s);
		assertFalse(found.isNull());
		assertEqual(1, static_cast<const ConcreteElement<Poco::Int32>&>(*found).value());
		assertEqual(1, document.get<Poco::Int32>("a"s));
		assertEqual(static_cast<std::size_t>(count), document.size());
	}
}


void BSONTest::testDocumentStringViewKeptAfterHandOut()
{
	// A string view read from the bytes stays valid when the document hands out an object and
	// then makes its level. The binary does not keep the bytes.
	const std::string text = "a string that does not fit into a short std::string"s;
	Document source;
	source.add("s"s, text);
	source.add("bin"s, Binary::Ptr(new Binary("abc"s, Binary::SUBTYPE_USER_DEFINED)));
	const Document document = documentFromBytes(serialize(source));
	const std::string_view view = document.get<std::string_view>("s"s);
	const Binary::Ptr binary = document.get<Binary::Ptr>("bin"s);
	assertTrue(view == text);
	assertFalse(document.get("s"s).isNull());
	assertTrue(document.get<Binary::Ptr>("bin"s) == binary);
	assertTrue(view == text);
}


void BSONTest::testDocumentOwnBytesHandedOut()
{
	// ownBytes() of a document read from BSON gives the documents it handed out their own bytes.
	Document body;
	body.addNewDocument("doc"s).addNewArray("arr"s).add(1);
	body.add("ok"s, 1.0);
	std::weak_ptr<const Poco::Buffer<char>> received;
	Document kept;
	Document::Ptr doc;
	Array::Ptr array;
	{
		OpMsgMessage response;
		readFromString(response, opMsg(bodySection(serialize(body))));
		received = response.receivedBytes();
		kept = response.body();
		doc = kept.get<Document::Ptr>("doc"s);
		array = doc->get<Array::Ptr>("arr"s);
		kept.ownBytes();
	}
	assertTrue(received.expired());
	assertTrue(kept.get<Document::Ptr>("doc"s) == doc);
	assertEqual(1, array->get<Poco::Int32>(0));
	assertTrue(serialize(kept) == serialize(body));
}


void BSONTest::testDocumentOwnBytesSharedWithHandedOut()
{
	// The documents that a document handed out read from its new bytes instead of copies of their own.
	Document body;
	body.add("before"s, std::string(100, 'b'));
	Document& reply = body.addNewDocument("reply"s);
	reply.add("s"s, "outer"s);
	Document& level1 = reply.addNewDocument("level1"s);
	level1.add("s"s, "middle"s);
	level1.addNewArray("level2"s).add("first"s).add("1"s, "inner"s);
	const std::string bytes = serialize(reply);

	std::weak_ptr<const Poco::Buffer<char>> received;
	Document::Ptr outer;
	Document::Ptr middle;
	Array::Ptr inner;
	std::ptrdiff_t toMiddle = 0;
	std::ptrdiff_t toInner = 0;
	{
		OpMsgMessage response;
		readFromString(response, opMsg(bodySection(serialize(body))));
		received = response.receivedBytes();
		outer = response.body().get<Document::Ptr>("reply"s);
		middle = outer->get<Document::Ptr>("level1"s);
		inner = middle->get<Array::Ptr>("level2"s);
		const std::string_view text = outer->get<std::string_view>("s"s);
		toMiddle = middle->get<std::string_view>("s"s).data() - text.data();
		toInner = inner->get<std::string_view>(1).data() - text.data();
		outer->ownBytes();
	}
	assertTrue(received.expired());
	const std::string_view text = outer->get<std::string_view>("s"s);
	assertEqual("outer"s, std::string(text));
	assertEqual("middle"s, middle->get<std::string>("s"s));
	assertEqual("inner"s, inner->get<std::string>(1));
	assertTrue(middle->get<std::string_view>("s"s).data() == text.data() + toMiddle);
	assertTrue(inner->get<std::string_view>(1).data() == text.data() + toInner);
	assertTrue(outer->get<Document::Ptr>("level1"s) == middle);
	assertTrue(serialize(*outer) == bytes);

	// They keep the bytes when the outer document is gone.
	outer = nullptr;
	assertEqual("inner"s, inner->get<std::string>(1));

	// A document that two documents handed out moves to the new bytes once.
	Document source;
	Document& first = source.addNewDocument("first"s);
	first.add("s"s, "first"s);
	first.addNewDocument("nested"s).add("s"s, "nested"s);
	source.addNewDocument("second"s).add("s"s, "second"s);
	Document parent = documentFromBytes(serialize(source));
	const Document::Ptr one = parent.get<Document::Ptr>("first"s);
	const Document::Ptr nested = one->get<Document::Ptr>("nested"s);
	Document::Ptr two = parent.get<Document::Ptr>("second"s);
	*two = *one;
	assertTrue(two->get<Document::Ptr>("nested"s) == nested);
	const std::ptrdiff_t toNested = nested->get<std::string_view>("s"s).data() - one->get<std::string_view>("s"s).data();
	parent.ownBytes();
	assertTrue(nested->get<std::string_view>("s"s).data() == one->get<std::string_view>("s"s).data() + toNested);
	assertEqual("nested"s, two->get<Document::Ptr>("nested"s)->get<std::string>("s"s));
}


void BSONTest::testDocumentOwnBytesOfReplacedDocument()
{
	// A document handed out may read from other bytes, or from another part of the same bytes,
	// when ownBytes() is called; its values stay the same.
	Document source;
	source.addNewDocument("previous"s).add("s"s, "previous"s);
	source.addNewDocument("holder"s).addNewDocument("doc"s).addNewDocument("deeper"s).add("s"s, "deeper"s);
	source.addNewDocument("next"s).add("s"s, std::string(100, 'n'));
	Document other;
	other.addNewDocument("previous"s).add("s"s, "PREVIOUS"s);
	other.addNewDocument("holder"s).addNewDocument("doc"s).addNewDocument("deeper"s).add("s"s, "DEEPER"s);
	OpMsgMessage otherResponse;
	readFromString(otherResponse, opMsg(bodySection(serialize(other))));

	const std::vector<std::function<void(const Document&, Document&)>> changes = {
		[](const Document&, Document& doc) { doc.ownBytes(); },
		[](const Document& all, Document& doc) { doc = *all.get<Document::Ptr>("previous"s); },
		[](const Document& all, Document& doc) { doc = *all.get<Document::Ptr>("next"s); },
		[&otherResponse](const Document&, Document& doc)
		{
			// At the same offset of another buffer.
			doc = *otherResponse.body().get<Document::Ptr>("holder"s)->get<Document::Ptr>("doc"s);
		},
		[](const Document&, Document& doc) { doc.add("changed"s, 1); }
	};
	for (const auto& change: changes)
	{
		std::weak_ptr<const Poco::Buffer<char>> received;
		Document::Ptr holder;
		Document::Ptr doc;
		Document::Ptr deeper;
		std::string expected;
		{
			OpMsgMessage response;
			readFromString(response, opMsg(bodySection(serialize(source))));
			received = response.receivedBytes();
			holder = response.body().get<Document::Ptr>("holder"s);
			doc = holder->get<Document::Ptr>("doc"s);
			deeper = doc->get<Document::Ptr>("deeper"s);
			change(response.body(), *doc);
			expected = serialize(*doc);
			holder->ownBytes();
		}
		assertTrue(serialize(*doc) == expected);
		assertTrue(holder->get<Document::Ptr>("doc"s) == doc);
		assertEqual("deeper"s, deeper->get<std::string>("s"s));
		// Only a document that is no longer in holder keeps the bytes received.
		deeper = nullptr;
		assertTrue(received.expired());
	}

	// The holder is the only owner of its bytes, and the document in it reads from a reply.
	Document holder = documentFromBytes(serialize(*source.get<Document::Ptr>("holder"s)));
	Document::Ptr doc = holder.get<Document::Ptr>("doc"s);
	std::weak_ptr<const Poco::Buffer<char>> received;
	{
		OpMsgMessage response;
		readFromString(response, opMsg(bodySection(serialize(other))));
		received = response.receivedBytes();
		*doc = *response.body().get<Document::Ptr>("holder"s)->get<Document::Ptr>("doc"s);
	}
	assertFalse(received.expired());
	holder.ownBytes();
	assertTrue(received.expired());
	assertEqual("DEEPER"s, doc->get<Document::Ptr>("deeper"s)->get<std::string>("s"s));
}


void BSONTest::testDynamicDocuments()
{
	// The examples of the MongoDB guide, section Dynamic Documents.
	Poco::OrderedDynamicStruct order;
	order["customer"] = "Carla";
	order["status"] = "open";
	order["quantity"] = 5;

	OpMsgMessage insert("shop", "orders");
	insert.setCommandName(OpMsgMessage::CMD_INSERT);
	insert.addDocument(order);
	insert.addDocument(R"({"_id": ?, ?, "source": "web"})"_bson(7, order));
	assertEqual(static_cast<std::size_t>(2), insert.documentCount());
	OpMsgMessage expected("shop", "orders");
	expected.setCommandName(OpMsgMessage::CMD_INSERT);
	expected.addDocument(R"({"customer": "Carla", "status": "open", "quantity": 5})"_bson);
	expected.addDocument(R"({"_id": 7, "customer": "Carla", "status": "open", "quantity": 5, "source": "web"})"_bson);
	assertTrue(sendToString(expected) == sendToString(insert));

	// The reply of a find, with the _id that the server adds first.
	Poco::BSON::Writer body;
	Poco::BSON::writeDocument(body, R"({"cursor": {"firstBatch": [{"_id": ?, ?}], "id": ?, "ns": "shop.orders"}, "ok": 1.0})"_bson(
		ObjectId("507f1f77bcf86cd799439011"), order, Poco::Int64{0}));
	OpMsgMessage batch;
	readFromString(batch, opMsg(bodySection(std::string(body.bytes().data(), body.bytes().size()))));
	assertEqual(1, static_cast<int>(batch.documentViews().size()));

	for (const Poco::BSON::DocumentView& document: batch.documentViews())
	{
		Poco::OrderedDynamicStruct decoded;
		Poco::BSON::decode(document, decoded);
		const ObjectId id = decoded["_id"].extract<ObjectId>();
		assertEqual("507f1f77bcf86cd799439011"s, id.toString());
		assertEqual(R"({ "_id": { "$oid": "507f1f77bcf86cd799439011" }, "customer": "Carla", "status": "open", "quantity": 5 })"s,
			decoded.toString());
	}
}


void BSONTest::testOpMsgAddDocumentSources()
{
	Poco::DynamicStruct sorted;
	sorted["name"] = "washer"s;
	sorted["_id"] = 3;
	Poco::OrderedDynamicStruct ordered;
	ordered["name"] = "screw"s;
	ordered["_id"] = 4;
	const std::string viewed = serialize(idDocument(5));

	OpMsgMessage insert("db"s, "c"s);
	insert.setCommandName(OpMsgMessage::CMD_INSERT);
	insert.addDocument(R"({"_id": 1, "name": ?})"_bson("bolt"));
	insert.addDocument(Part{2, "nut"s});
	insert.addDocument(sorted);
	insert.addDocument(ordered);
	insert.addDocument(view(viewed));
	insert.addDocument(idDocument(6));
	assertEqual(static_cast<std::size_t>(6), insert.documentCount());

	// A DynamicStruct writes its members in the order of their names, an OrderedDynamicStruct
	// in the order in which they were added.
	Document screw;
	screw.add("name"s, "screw"s).add("_id"s, 4);
	const std::string sequence = serialize(partDocument(1, "bolt"s)) + serialize(partDocument(2, "nut"s)) +
		serialize(partDocument(3, "washer"s)) + serialize(screw) + viewed + serialize(idDocument(6));
	assertTrue(sendToString(insert).ends_with(sequenceSection("documents"s, sequence)));
}


void BSONTest::testOpMsgAddDocumentRejectsInvalidView()
{
	// A view is checked completely, its nesting included, before it is added.
	const std::string deepest = nestedBytes('\x03', Poco::BSON::MAX_DEPTH);
	const std::string tooDeep = nestedBytes('\x03', Poco::BSON::MAX_DEPTH + 1);
	const std::string badElement = overlongStringDocument();

	OpMsgMessage insert("db"s, "c"s);
	insert.setCommandName(OpMsgMessage::CMD_INSERT);
	insert.addDocument(view(deepest));
	assertTrue(rejectedUnchanged<Poco::DataFormatException>(insert, [&](OpMsgMessage& message) { message.addDocument(view(badElement)); }));
	assertTrue(rejectedUnchanged<Poco::DataFormatException>(insert, [&](OpMsgMessage& message) { message.addDocument(view(tooDeep)); }));
	// Document::write() rejects a name with a null character.
	Document badName;
	badName.add("a\0b"s, 1);
	assertTrue(rejectedUnchanged<Poco::InvalidArgumentException>(insert, [&](OpMsgMessage& message) { message.addDocument(badName); }));
	// A callable that throws after it wrote a member leaves no partial document.
	assertTrue(rejectedUnchanged<Poco::RuntimeException>(insert, [&](OpMsgMessage& message)
	{
		message.addDocument([](Poco::BSON::SubDocument& document)
		{
			document.add("written", 1);
			throw Poco::RuntimeException("callable failed");
		});
	}));
}


void BSONTest::testOpMsgAddDocuments()
{
	const std::string one = serialize(idDocument(1));
	const std::string two = serialize(idDocument(2));
	const std::string three = serialize(idDocument(3));

	OpMsgMessage insert("db"s, "c"s);
	insert.setCommandName(OpMsgMessage::CMD_INSERT);
	insert.addDocuments({});
	assertEqual(static_cast<std::size_t>(0), insert.documentCount());
	insert.addDocuments(one);
	assertEqual(static_cast<std::size_t>(1), insert.documentCount());
	insert.addDocuments(one + two + three);
	assertEqual(static_cast<std::size_t>(4), insert.documentCount());
	assertTrue(sendToString(insert).ends_with(sequenceSection("documents"s, one + one + two + three)));
}


void BSONTest::testOpMsgAddDocumentsRejectsInvalidBytes()
{
	// All or none: the valid document before the one that fails is not added either.
	const std::string valid = serialize(idDocument(2));
	const std::array malformed {
		int32LE(100) + std::string(1, '\0'),
		int32LE(5) + "x"s,
		overlongStringDocument(),
		nestedBytes('\x03', Poco::BSON::MAX_DEPTH + 1),
		std::string(1, '\0'),
		std::string(4, '\0')
	};
	const std::string tooLarge = serialize(*sizedDocument(3, BSON_MAX_DOCUMENT_SIZE + 16 * 1024 + 1));

	OpMsgMessage insert("db"s, "c"s);
	insert.setCommandName(OpMsgMessage::CMD_INSERT);
	insert.addDocument(idDocument(1));
	for (const std::string& bytes: malformed)
		assertTrue(rejectedUnchanged<Poco::DataFormatException>(insert, [&](OpMsgMessage& message) { message.addDocuments(valid + bytes); }));
	assertTrue(rejectedUnchanged<Poco::InvalidArgumentException>(insert, [&](OpMsgMessage& message) { message.addDocuments(valid + tooLarge); }));
	// An element of the deprecated type undefined (0x06).
	const std::string undefinedElement = int32LE(8) + "\x06"s + "a"s + std::string(2, '\0');
	assertTrue(rejectedUnchanged<Poco::NotImplementedException>(insert, [&](OpMsgMessage& message) { message.addDocuments(valid + undefinedElement); }));
}


void BSONTest::testOpMsgAppendBodySources()
{
	OpMsgMessage expected("db"s, "c"s);
	expected.setCommandName(OpMsgMessage::CMD_FIND);
	expected.body().add("limit"s, 1);
	expected.body().addNewDocument("filter"s).add("name"s, "bolt"s);
	expected.body().add("_id"s, 2).add("name"s, "nut"s).add("comment"s, "parts"s);

	// The members follow the elements of body() in the order of the calls.
	Document comment;
	comment.add("comment"s, "parts"s);
	const std::string commentBytes = serialize(comment);
	OpMsgMessage find("db"s, "c"s);
	find.setCommandName(OpMsgMessage::CMD_FIND);
	find.appendBody(R"({"filter": {"name": ?}})"_bson("bolt"));
	find.appendBody(Part{2, "nut"s});
	find.appendBody(view(commentBytes));
	find.body().add("limit"s, 1);
	assertTrue(sendToString(expected) == sendToString(find));

	// A view is checked completely, its nesting included.
	const std::string tooDeep = nestedBytes('\x03', Poco::BSON::MAX_DEPTH + 1);
	assertTrue(rejectedUnchanged<Poco::DataFormatException>(find, [&](OpMsgMessage& message) { message.appendBody(view(tooDeep)); }));
}


CppUnit::Test* BSONTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("BSONTest");

	// Document tests
	CppUnit_addTest(pSuite, BSONTest, testDocumentAddGet);
	CppUnit_addTest(pSuite, BSONTest, testDocumentExists);
	CppUnit_addTest(pSuite, BSONTest, testDocumentRemove);
	CppUnit_addTest(pSuite, BSONTest, testDocumentClear);
	CppUnit_addTest(pSuite, BSONTest, testDocumentSize);
	CppUnit_addTest(pSuite, BSONTest, testDocumentElementNames);
	CppUnit_addTest(pSuite, BSONTest, testNestedDocuments);
	CppUnit_addTest(pSuite, BSONTest, testDuplicateDocumentMembers);
	CppUnit_addTest(pSuite, BSONTest, testDocumentAddElementMerge);
	CppUnit_addTest(pSuite, BSONTest, testLargeDocumentAddElement);

	// Array tests
	CppUnit_addTest(pSuite, BSONTest, testArray);
	CppUnit_addTest(pSuite, BSONTest, testArrayIndexAccess);
	CppUnit_addTest(pSuite, BSONTest, testArrayGetInteger);
	CppUnit_addTest(pSuite, BSONTest, testArrayNested);

	// Type tests
	CppUnit_addTest(pSuite, BSONTest, testDouble);
	CppUnit_addTest(pSuite, BSONTest, testString);
	CppUnit_addTest(pSuite, BSONTest, testBool);
	CppUnit_addTest(pSuite, BSONTest, testInt32);
	CppUnit_addTest(pSuite, BSONTest, testInt64);
	CppUnit_addTest(pSuite, BSONTest, testGetIntegerDoubleRange);
	CppUnit_addTest(pSuite, BSONTest, testTimestamp);
	CppUnit_addTest(pSuite, BSONTest, testNull);
	CppUnit_addTest(pSuite, BSONTest, testBSONTimestamp);
	CppUnit_addTest(pSuite, BSONTest, testBSONTimestampSerializeDocument);

	// Binary tests
	CppUnit_addTest(pSuite, BSONTest, testBinaryGeneric);
	CppUnit_addTest(pSuite, BSONTest, testBinaryUUID);
	CppUnit_addTest(pSuite, BSONTest, testBinarySubtypes);
	CppUnit_addTest(pSuite, BSONTest, testBinaryUUIDRepresentations);
	CppUnit_addTest(pSuite, BSONTest, testBinaryUUIDRepresentationMismatch);
	CppUnit_addTest(pSuite, BSONTest, testBinaryUUIDLegacySerializeDocument);

	// ObjectId tests
	CppUnit_addTest(pSuite, BSONTest, testObjectID);
	CppUnit_addTest(pSuite, BSONTest, testObjectIDTimestamp);

	// RegularExpression tests
	CppUnit_addTest(pSuite, BSONTest, testRegularExpression);

	// JavaScriptCode tests
	CppUnit_addTest(pSuite, BSONTest, testJavaScriptCode);

	CppUnit_addTest(pSuite, BSONTest, testDecimal128Specials);
	CppUnit_addTest(pSuite, BSONTest, testDecimal128FromString);
	CppUnit_addTest(pSuite, BSONTest, testDecimal128RoundTrip);
	CppUnit_addTest(pSuite, BSONTest, testDecimal128SerializeDocument);
	CppUnit_addTest(pSuite, BSONTest, testMinKeyMaxKeySerializeDocument);

	CppUnit_addTest(pSuite, BSONTest, testAuthMechanismConstants);
	CppUnit_addTest(pSuite, BSONTest, testAuthSCRAM256RejectsNonAscii);

	CppUnit_addTest(pSuite, BSONTest, testConnectionURITlsAlias);

	// Serialization/Deserialization tests
	CppUnit_addTest(pSuite, BSONTest, testDocumentSerialization);
	CppUnit_addTest(pSuite, BSONTest, testDocumentDeserialization);
	CppUnit_addTest(pSuite, BSONTest, testArraySerialization);
	CppUnit_addTest(pSuite, BSONTest, testComplexDocumentSerialization);
	CppUnit_addTest(pSuite, BSONTest, testDocumentSameBytesAsWriter);

	// toString tests
	CppUnit_addTest(pSuite, BSONTest, testSimpleDocumentToString);
	CppUnit_addTest(pSuite, BSONTest, testNestedDocumentToString);
	CppUnit_addTest(pSuite, BSONTest, testDocumentWithArrayToString);
	CppUnit_addTest(pSuite, BSONTest, testComplexDocumentToString);
	CppUnit_addTest(pSuite, BSONTest, testToStringIndentation);
	CppUnit_addTest(pSuite, BSONTest, testArrayToString);
	CppUnit_addTest(pSuite, BSONTest, testToStringEscapesNames);
	CppUnit_addTest(pSuite, BSONTest, testToStringNonFiniteDouble);
	CppUnit_addTest(pSuite, BSONTest, testToStringEscapesNullCharacter);

	// Failure/Error tests
	CppUnit_addTest(pSuite, BSONTest, testGetNonExistent);
	CppUnit_addTest(pSuite, BSONTest, testBadCast);
	CppUnit_addTest(pSuite, BSONTest, testInvalidObjectID);
	CppUnit_addTest(pSuite, BSONTest, testEmptyDocument);

	// Large and malformed server replies
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReadBodyAbove16MB);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReadDocumentAbove16MB);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReadSectionOrderAndChecksum);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadLargeStandalone);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReadRejectsMalformedLengths);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReadRejectsBadFraming);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReadClearsMessage);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadStandaloneBounds);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadFailureKeepsIndexConsistent);
	CppUnit_addTest(pSuite, BSONTest, testDocumentRemoveDuplicateName);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadDepth);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadWithTextEncoding);
	CppUnit_addTest(pSuite, BSONTest, testDateTimeOutsideTimestampRange);
	CppUnit_addTest(pSuite, BSONTest, testRegularExpressionAndJavaScriptRoundTrip);

	CppUnit_addTest(pSuite, BSONTest, testDocumentWriteRejectsInvalidStructure);
	CppUnit_addTest(pSuite, BSONTest, testDocumentWriteFailureKeepsWriter);
	CppUnit_addTest(pSuite, BSONTest, testBinaryOldSubtypeWrite);
	CppUnit_addTest(pSuite, BSONTest, testRegularExpressionOptionsWrittenSorted);
	CppUnit_addTest(pSuite, BSONTest, testConnectionClosedAfterUnreadableReply);
	CppUnit_addTest(pSuite, BSONTest, testConnectionKeptAfterUnsupportedType);
	CppUnit_addTest(pSuite, BSONTest, testSendAfterDisconnectThrows);
	CppUnit_addTest(pSuite, BSONTest, testResponseClearedBeforeSend);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgSendReadRoundTrip);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgSendRejectsChecksumFlag);
	CppUnit_addTest(pSuite, BSONTest, testLargeDocumentRemoveAndAdd);

	// Raw requests and reply views
	CppUnit_addTest(pSuite, BSONTest, testOpMsgRawRequestSameBytes);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgSetCommandNameClearsRawBody);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgSetCommandNameClearsSequenceOfOtherCommand);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgCursorGetMoreWithoutRawBody);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgClearResetsEverything);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgAddDocumentRejectsOversized);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgSendRejectsOversizedRawMessage);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgSendRejectsSequenceWithoutIdentifier);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgSendChecksUnacknowledgedWriteConcern);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgSetCommandNameResetsAcknowledgement);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReplyViews);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReplyViewsIgnoreOtherCursorTypes);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgBodyViewOfSentRequest);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReadTruncatedReply);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReadDefersNestedElementChecks);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgMutateReceivedMessage);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgCopySharesReceivedBytes);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgCopySendsSameBytes);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgMoveRequest);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgMoveReceived);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgMoveKeepsDocuments);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgSelfAssignment);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReceivedBytesOutliveMessage);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReadReusesUnsharedBuffer);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgReceivedBytesNullWithoutMessage);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgSocketReadStopsAtMessageEnd);
	CppUnit_addTest(pSuite, BSONTest, testConnectionRejectsOneWayCommand);
	CppUnit_addTest(pSuite, BSONTest, testConnectionSendsOneWayRequestWithMoreToCome);
	CppUnit_addTest(pSuite, BSONTest, testConnectionRejectsOneWayRequestWithResponse);
	CppUnit_addTest(pSuite, BSONTest, testCursorRepeatsElementsBeforeUnreadableElement);

	CppUnit_addTest(pSuite, BSONTest, testDocumentReadWriteSameBytes);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadAccessorsMatchBuilt);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadChangeThroughPointer);
	CppUnit_addTest(pSuite, BSONTest, testArrayReadPositions);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadWriteDepth);
	CppUnit_addTest(pSuite, BSONTest, testDocumentOwnBytes);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgKeptDocumentsSurviveNextRead);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadCorruptNestedDocument);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadCopiesIndependent);
	CppUnit_addTest(pSuite, BSONTest, testDocumentCopyAfterChange);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadAppends);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgDocumentsHoldReceivedBytes);
	CppUnit_addTest(pSuite, BSONTest, testDocumentMoveLeavesEmpty);
	CppUnit_addTest(pSuite, BSONTest, testArrayMoveLeavesEmpty);
	CppUnit_addTest(pSuite, BSONTest, testTagsDoNotHoldReply);
	CppUnit_addTest(pSuite, BSONTest, testDocumentGetStringView);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadHandedOutChangeKept);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadHandOutBesideMalformedSibling);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadHandsOutSameObject);
	CppUnit_addTest(pSuite, BSONTest, testDocumentReadHandOutReverseOrder);
	CppUnit_addTest(pSuite, BSONTest, testDocumentGetDuplicateNameFirst);
	CppUnit_addTest(pSuite, BSONTest, testDocumentStringViewKeptAfterHandOut);
	CppUnit_addTest(pSuite, BSONTest, testDocumentOwnBytesHandedOut);
	CppUnit_addTest(pSuite, BSONTest, testDocumentOwnBytesSharedWithHandedOut);
	CppUnit_addTest(pSuite, BSONTest, testDocumentOwnBytesOfReplacedDocument);
	CppUnit_addTest(pSuite, BSONTest, testDynamicDocuments);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgAddDocumentSources);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgAddDocumentRejectsInvalidView);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgAddDocuments);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgAddDocumentsRejectsInvalidBytes);
	CppUnit_addTest(pSuite, BSONTest, testOpMsgAppendBodySources);

	return pSuite;
}
