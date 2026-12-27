//
// DynamicValueTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "DynamicValueTest.h"
#include "TestDocuments.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/DynamicValue.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/Literal.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/BSON/Validator.h"
#include "Poco/BSON/Value.h"
#include "Poco/BSON/Writer.h"
#include "Poco/DateTime.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Exception.h"
#include "Poco/LocalDateTime.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UTFString.h"
#include "Poco/UUID.h"
#include <array>
#include <compare>
#include <concepts>
#include <cstddef>
#include <deque>
#include <limits>
#include <list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <typeinfo>
#include <utility>
#include <vector>


using Poco::DynamicStruct;
using Poco::OrderedDynamicStruct;
using Poco::BSON::ArrayIndex;
using Poco::BSON::Binary;
using Poco::BSON::BSONTimestamp;
using Poco::BSON::Decimal128;
using Poco::BSON::ElementType;
using Poco::BSON::ElementView;
using Poco::BSON::IsArrayElement;
using Poco::BSON::IsDocumentSource;
using Poco::BSON::JavaScriptCode;
using Poco::BSON::MAX_DEPTH;
using Poco::BSON::MaxKey;
using Poco::BSON::MinKey;
using Poco::BSON::ObjectId;
using Poco::BSON::RegularExpression;
using Poco::BSON::SubArray;
using Poco::BSON::SubDocument;
using Poco::BSON::Writer;
using Poco::BSON::decode;
using Poco::BSON::validate;
using Poco::BSON::writeDocument;
using Poco::Dynamic::Var;
using namespace Poco::BSON::Literals;
using namespace std::string_literals;


namespace {


// The structs are document sources and array elements, written by the builder's range rules.
static_assert(IsDocumentSource<const DynamicStruct&>);
static_assert(IsDocumentSource<const OrderedDynamicStruct&>);
static_assert(IsArrayElement<const std::vector<Var>&>);
static_assert(IsArrayElement<const Var&>);


constexpr std::array<unsigned char, 3> BINARY_DATA = {1, 2, 3};


struct Opaque
	// An application type, which a Var holds and BSON does not write.
{
	int value = 0;
};


template <typename L, typename R>
concept ComparesEqual = requires (const L& left, const R& right) { left == right; };
	// left == right compiles.


template <typename L, typename R>
concept ComparesUnequal = requires (const L& left, const R& right) { left != right; };
	// left != right compiles.


template <typename T>
[[nodiscard]] std::string documentWith(const T& value)
	// Returns the bytes of {"a": value}.
{
	return documentOf(R"({"a": ?})"_bson(value));
}


template <typename T>
[[nodiscard]] bool writesAsNative(const T& value)
	// Returns true if {"a": Var(value)} has the bytes of {"a": value}.
{
	return documentWith(Var(value)) == documentWith(value);
}


[[nodiscard]] ElementType typeOfA(const std::string& bytes)
	// Returns the type of the element "a" of the document in bytes.
{
	return viewOf(bytes).find("a").value().type();
}


template <typename S>
[[nodiscard]] std::string reencoded(const std::string& bytes)
	// Returns the bytes that writeDocument() writes for the document in bytes decoded into an S.
{
	S target;
	decode(viewOf(bytes), target);
	return documentOf(target);
}


template <typename T, typename S>
[[nodiscard]] const T* heldValue(const S& decoded, const std::string& name)
	// Returns the value of the member name if it holds a T, otherwise nullptr.
{
	return decoded[name].template extractIf<T>();
}


[[nodiscard]] DynamicStruct nestedStruct(int depth)
	// Returns {"n": {"n": ... {"v": 1}}} with depth nested structs.
{
	DynamicStruct inner;
	inner["v"] = 1;
	for (int level = 0; level < depth; ++level)
	{
		DynamicStruct outer;
		outer["n"] = std::move(inner);
		inner = std::move(outer);
	}
	return inner;
}


[[nodiscard]] std::string sortedByName(const std::string& bytes)
	// Returns the document in bytes with its elements in the order of their names.
{
	std::map<std::string_view, ElementView> elements;
	viewOf(bytes).forEach([&elements](const ElementView& element) { elements.emplace(element.name(), element); });
	return document([&elements](Writer& writer)
	{
		for (const auto& [name, element]: elements)
			writer.appendElement(name, element);
	});
}


[[nodiscard]] std::string plainDocument()
	// Returns a document with an element of every type that appendEveryType() appends.
{
	return document([](Writer& writer) { appendEveryType(writer, nullptr); });
}


[[nodiscard]] std::string everyTypeDocument(const std::string& inner)
	// Returns a document with an element of every type that appendEveryType() appends, the
	// document inner as "doc", an array of every type as "arr", and an empty document and array.
{
	return document([&inner](Writer& writer)
	{
		appendEveryType(writer, nullptr);
		writer.appendDocument("doc", viewOf(inner));
		const std::size_t start = writer.beginArray("arr");
		ArrayIndex index;
		appendEveryType(writer, &index);
		writer.endDocument(start);
		writer.endDocument(writer.beginDocument("empty"));
		writer.endDocument(writer.beginArray("none"));
	});
}


[[nodiscard]] std::string dateTimeDocument(Poco::Int64 milliseconds)
	// Returns the bytes of {"d": DATE_TIME of milliseconds since the Unix epoch}.
{
	std::string bytes = "\x10\0\0\0" "\x09" "d\0" "\0\0\0\0\0\0\0\0" "\0"s;
	Poco::BSON::Impl::storeLittleEndian(bytes.data() + 7, milliseconds);
	return bytes;
}


} // namespace


DynamicValueTest::DynamicValueTest(const std::string& name): CppUnit::TestCase(name)
{
}


DynamicValueTest::~DynamicValueTest() = default;


void DynamicValueTest::setUp()
{
}


void DynamicValueTest::tearDown()
{
}


void DynamicValueTest::testEmptyVarWritesNull()
{
	assertEqual(documentWith(nullptr), documentWith(Var()));
	assertTrue(typeOfA(documentWith(Var())) == ElementType::NULL_VALUE);
}


void DynamicValueTest::testIntegersWriteByWidth()
{
	assertTrue(writesAsNative(static_cast<signed char>(-5)));
	assertTrue(writesAsNative(static_cast<unsigned char>(200)));
	assertTrue(writesAsNative(static_cast<short>(-300)));
	assertTrue(writesAsNative(static_cast<unsigned short>(60000)));
	assertTrue(writesAsNative(-70000));
	assertTrue(writesAsNative(4000000000U));
	assertTrue(writesAsNative(-5L));
	assertTrue(writesAsNative(5UL));
	assertTrue(writesAsNative(-5LL));
	assertTrue(writesAsNative(static_cast<unsigned long long>(std::numeric_limits<Poco::Int64>::max())));

	assertTrue(typeOfA(documentWith(Var(static_cast<unsigned short>(1)))) == ElementType::INT32);
	assertTrue(typeOfA(documentWith(Var(1))) == ElementType::INT32);
	assertTrue(typeOfA(documentWith(Var(1U))) == ElementType::INT64);
	assertTrue(typeOfA(documentWith(Var(1LL))) == ElementType::INT64);

	assertTrue(throws<Poco::RangeException>([]
	{
		Writer writer;
		writeDocument(writer, R"({"a": ?})"_bson(Var(std::numeric_limits<unsigned long long>::max())));
	}));
}


void DynamicValueTest::testScalarsWriteAsNative()
{
	assertTrue(writesAsNative(true));
	assertTrue(writesAsNative(1.5));
	assertTrue(writesAsNative(2.5F));
	assertTrue(writesAsNative("abc"s));
	assertTrue(writesAsNative(Poco::Timestamp(1700000000123456)));
	assertTrue(writesAsNative(Poco::DateTime(Poco::Timestamp(1700000000123456))));
	assertTrue(writesAsNative(Poco::UUID("550e8400-e29b-41d4-a716-446655440000")));

	assertTrue(typeOfA(documentWith(Var(2.5F))) == ElementType::DOUBLE);
	assertEqual(documentWith(Poco::Timestamp(1700000000123000)), documentWith(Var(Poco::Timestamp(1700000000123456))));
	assertEqual(documentWith(Poco::Timestamp(1700000000123000)), documentWith(Var(Poco::DateTime(Poco::Timestamp(1700000000123456)))));
}


void DynamicValueTest::testValueClassesWriteAsNative()
{
	JavaScriptCode code;
	code.setCode("x = 1");
	assertTrue(writesAsNative(ObjectId("507f1f77bcf86cd799439011")));
	assertTrue(writesAsNative(Binary("\x01\x02\x03"s, Binary::SUBTYPE_GENERIC)));
	assertTrue(writesAsNative(Binary("\x01\x02\x03"s, Binary::SUBTYPE_BINARY_OLD)));
	assertTrue(writesAsNative(Decimal128::fromString("1.5")));
	assertTrue(writesAsNative(BSONTimestamp{Poco::Timestamp::fromEpochTime(1700000000), 7}));
	assertTrue(writesAsNative(RegularExpression("^a", "i")));
	assertTrue(writesAsNative(code));
	assertTrue(writesAsNative(MinKey{}));
	assertTrue(writesAsNative(MaxKey{}));
}


void DynamicValueTest::testComparisonWithValueClass()
{
	// A BSON value class is no operand of the operators of Var: a comparison with one is
	// ambiguous or compares two Vars, and two values of one class compare by their text.
	static_assert(!ComparesEqual<Var, ObjectId> && !ComparesEqual<ObjectId, Var>);
	static_assert(!ComparesUnequal<Var, ObjectId> && !ComparesUnequal<ObjectId, Var>);
	static_assert(!ComparesEqual<Decimal128, Var> && !ComparesUnequal<Decimal128, Var>);
	static_assert(std::same_as<decltype(std::declval<const Var&>() <=> std::declval<const ObjectId&>()), std::weak_ordering>);
	static_assert(std::same_as<decltype(std::declval<const Var&>() <=> std::declval<const Decimal128&>()), std::weak_ordering>);

	const Var id(ObjectId("507f1f77bcf86cd799439011"));
	const Var other(ObjectId("507f1f77bcf86cd799439012"));
	assertTrue(id == Var(ObjectId("507f1f77bcf86cd799439011")));
	assertTrue(id != other);
	assertTrue(id < other);
	assertTrue(id < ObjectId("507f1f77bcf86cd799439012"));
	assertEqual(2, static_cast<int>(std::set<Var>{other, id, Var(ObjectId("507f1f77bcf86cd799439011"))}.size()));
	assertTrue(id != Var("507f1f77bcf86cd799439011"s));
	assertFalse(id == "507f1f77bcf86cd799439011");

	const Decimal128 one = Decimal128::fromString("1");
	const Var decimal(one);
	assertTrue(decimal == Var(one));
	assertFalse(decimal < one);
	assertFalse(decimal == Var(1));
}


void DynamicValueTest::testValueClassesConvertToExtendedJSON()
{
	const auto check = [this](const std::string& expected, const Var& value)
	{
		assertEqual(expected, value.convert<std::string>());
		assertEqual(expected, value.toString());
		assertEqual(expected, Var::toString(value));
	};

	check(R"({ "$oid": "507f1f77bcf86cd799439011" })", Var(ObjectId("507f1f77bcf86cd799439011")));

	check(R"({ "$numberDecimal": "1.5" })", Var(Decimal128::fromString("1.5")));
	check(R"({ "$numberDecimal": "NaN" })", Var(Decimal128::nan()));
	check(R"({ "$numberDecimal": "-Infinity" })", Var(Decimal128::negativeInfinity()));
	check(R"({ "$numberDecimal": "1.000000000000000000000000000000000E+6144" })", Var(Decimal128::fromString("1E+6144")));

	// More than 54 bytes, which a Base64 encoder with line breaks would split.
	check(R"({ "$binary": { "base64": "YWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFhYWFh", "subType": "00" } })",
		Var(Binary(std::string(60, 'a'), Binary::SUBTYPE_GENERIC)));
	check(R"({ "$binary": { "base64": "AQID", "subType": "02" } })", Var(Binary("\x01\x02\x03"s, Binary::SUBTYPE_BINARY_OLD)));
	check(R"({ "$binary": { "base64": "AQID", "subType": "80" } })", Var(Binary("\x01\x02\x03"s, Binary::SUBTYPE_USER_DEFINED)));
	check(R"({ "$binary": { "base64": "YWFhYWFhYWFhYWFhYWFh", "subType": "04" } })", Var(Binary(std::string(15, 'a'), Binary::SUBTYPE_UUID)));
	check(R"({ "$binary": { "base64": "VQ6EAOKbQdSnFkRmVUQAAA==", "subType": "04" } })",
		Var(Binary(Poco::UUID("550e8400-e29b-41d4-a716-446655440000"))));

	check(R"({ "$timestamp": { "t": 1700000000, "i": 7 } })", Var(BSONTimestamp{Poco::Timestamp::fromEpochTime(1700000000), 7}));
	check(R"({ "$timestamp": { "t": 1700000000, "i": 0 } })", Var(BSONTimestamp{Poco::Timestamp(1700000000999999), 0}));
	const Var early(BSONTimestamp{Poco::Timestamp(-1), 0});
	assertTrue(throws<Poco::RangeException>([&early] { return early.convert<std::string>(); }));

	check(R"({ "$regularExpression": { "pattern": "a\"b\\c\u0001", "options": "ix" } })",
		Var(RegularExpression("a\"b\\c\x01"s, "xi"s)));

	JavaScriptCode code;
	code.setCode("x = \"a\\b\"\n");
	check(R"({ "$code": "x = \"a\\b\"\n" })", Var(code));

	check(R"({ "$minKey": 1 })", Var(MinKey{}));
	check(R"({ "$maxKey": 1 })", Var(MaxKey{}));
}


void DynamicValueTest::testValueClassStorage()
{
	JavaScriptCode code;
	code.setCode("x = 1");
	// Binary and JavaScriptCode can throw when moved, so a Var keeps them on the heap.
	assertFalse(Var(Binary("\x01\x02\x03"s, Binary::SUBTYPE_GENERIC)).isLocal());
	assertFalse(Var(code).isLocal());
#ifdef POCO_NO_SOO
	assertFalse(Var(ObjectId("507f1f77bcf86cd799439011")).isLocal());
#else
	assertTrue(Var(ObjectId("507f1f77bcf86cd799439011")).isLocal());
	assertTrue(Var(Decimal128::fromString("1.5")).isLocal());
	assertTrue(Var(BSONTimestamp{Poco::Timestamp::fromEpochTime(1700000000), 7}).isLocal());
	assertTrue(Var(MinKey{}).isLocal());
	assertTrue(Var(MaxKey{}).isLocal());
#endif
}


void DynamicValueTest::testStructsWriteAsDocuments()
{
	DynamicStruct sorted;
	sorted["b"] = 1;
	sorted["a"] = "x"s;
	assertEqual(documentOf(R"({"a": "x", "b": 1})"_bson), documentOf(sorted));
	assertEqual(documentOf(R"({"a": {"a": "x", "b": 1}})"_bson), documentWith(Var(sorted)));

	OrderedDynamicStruct ordered;
	ordered["b"] = 1;
	ordered["a"] = "x"s;
	ordered["s"] = sorted;
	assertEqual(documentOf(R"({"b": 1, "a": "x", "s": {"a": "x", "b": 1}})"_bson), documentOf(ordered));
	assertEqual(documentOf(R"({"a": {"b": 1, "a": "x", "s": {"a": "x", "b": 1}}})"_bson), documentWith(Var(ordered)));
	assertEqual(documentOf(R"({"a": {}})"_bson), documentWith(Var(DynamicStruct())));
}


void DynamicValueTest::testSequencesWriteAsArrays()
{
	const std::vector<Var> vector{Var(1), Var("x"s), Var(true)};
	const std::deque<Var> deque(vector.begin(), vector.end());
	const std::list<Var> list(vector.begin(), vector.end());
	const std::string expected = documentOf(R"({"a": [1, "x", true]})"_bson);
	assertEqual(expected, documentWith(Var(vector)));
	assertEqual(expected, documentWith(Var(deque)));
	assertEqual(expected, documentWith(Var(list)));
	assertEqual(expected, documentWith(vector));
	assertEqual(documentOf(R"({"a": [[1, "x", true], null, []]})"_bson), documentWith(Var(std::vector<Var>{Var(vector), Var(), Var(std::list<Var>())})));
}


void DynamicValueTest::testUnwrittenTypesThrow()
{
	const auto message = [](const Var& value)
	{
		return thrownMessage<Poco::BadCastException>([&value]
		{
			Writer writer;
			writeDocument(writer, R"({"a": ?})"_bson(value));
		});
	};
	const auto expected = [](const std::type_info& type) { return "BSON cannot write a Var holding " + Poco::demangle(type.name()); };

	assertEqual("BSON cannot write a Var holding char"s, message(Var('c')));
	assertEqual(expected(typeid(long double)), message(Var(1.5L)));
	assertEqual(expected(typeid(Poco::LocalDateTime)), message(Var(Poco::LocalDateTime(2026, 1, 2))));
	assertEqual(expected(typeid(Poco::UTF16String)), message(Var(Poco::UTF16String())));
	assertEqual(expected(typeid(Poco::Dynamic::Struct<int>)), message(Var(Poco::Dynamic::Struct<int>())));
	assertEqual(expected(typeid(std::vector<int>)), message(Var(std::vector<int>{1})));
	assertEqual(expected(typeid(Opaque)), message(Var(Opaque())));
}


void DynamicValueTest::testMemberOrder()
{
	OrderedDynamicStruct ordered;
	DynamicStruct sorted;
	for (const std::string_view name: {"z", "a", "m"})
	{
		ordered[std::string(name)] = std::string(name);
		sorted[std::string(name)] = std::string(name);
	}
	assertEqual(documentOf(R"({"z": "z", "a": "a", "m": "m"})"_bson), documentOf(ordered));
	assertEqual(documentOf(R"({"a": "a", "m": "m", "z": "z"})"_bson), documentOf(sorted));
}


void DynamicValueTest::testVarsInBuilderEntryPoints()
{
	DynamicStruct filter;
	filter["status"] = "open"s;
	filter["count"] = 2;
	const std::string expected = documentOf(R"({"x": 1, "count": 2, "status": "open", "f": {"count": 2, "status": "open"}, "v": 5})"_bson);

	assertEqual(expected, documentOf([&filter](SubDocument& members) { members.add("x", 1).extend(filter).add("f", filter).add("v", Var(5)); }));
	assertEqual(expected, documentOf(R"({"x": 1, ?, "f": ?, "v": ?})"_bson(filter, filter, Var(5))));
	assertEqual(expected, documentOf(R"({"x": 1, ?, "f": ?, "v": ?})"_bson(filter, Var(filter), Var(5))));
	assertEqual(documentOf(R"({"a": [5, {"count": 2, "status": "open"}]})"_bson),
		documentOf([&filter](SubDocument& members) { members.add("a", [&filter](SubArray& elements) { elements.add(Var(5), filter); }); }));
}


void DynamicValueTest::testNestingDepth()
{
	const DynamicStruct exact = nestedStruct(MAX_DEPTH);
	const std::string bytes = documentOf(exact);
	validate(viewOf(bytes));
	assertEqual(bytes, reencoded<DynamicStruct>(bytes));
	assertEqual(bytes, reencoded<OrderedDynamicStruct>(bytes));

	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	const DynamicStruct deeper = nestedStruct(MAX_DEPTH + 1);
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, deeper); }));
	// Not a temporary: MSVC destroys the temporaries of a throwing expression on the stack of the throw.
	const Var held(exact);
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, R"({"a": ?})"_bson(held)); }));
	assertEqual(before, written(writer.bytes()));

	const std::string arrays = nested(MAX_DEPTH, ElementType::ARRAY);
	assertEqual(arrays, reencoded<DynamicStruct>(arrays));
	assertEqual(arrays, reencoded<OrderedDynamicStruct>(arrays));

	DynamicStruct sortedTarget;
	OrderedDynamicStruct orderedTarget;
	assertTrue(throws<Poco::DataFormatException>([&] { decode(viewOf(nested(MAX_DEPTH + 1, ElementType::DOCUMENT)), sortedTarget); }));
	assertTrue(throws<Poco::DataFormatException>([&] { decode(viewOf(nested(MAX_DEPTH + 1, ElementType::ARRAY)), orderedTarget); }));
	assertTrue(sortedTarget.empty() && orderedTarget.empty());
}


void DynamicValueTest::testWriterUnchangedAfterException()
{
	DynamicStruct inner;
	inner["x"] = 2;
	inner["y"] = Var('c');
	OrderedDynamicStruct unwritten;
	unwritten["ok"] = 1;
	unwritten["sub"] = inner;
	OrderedDynamicStruct outOfRange;
	outOfRange["ok"] = 1;
	outOfRange["list"] = std::vector<Var>{Var(1), Var(std::numeric_limits<unsigned long long>::max())};

	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	assertTrue(throws<Poco::BadCastException>([&] { writeDocument(writer, unwritten); }));
	assertTrue(throws<Poco::BadCastException>([&] { writeDocument(writer, R"({"q": [1, ?]})"_bson(Var(unwritten))); }));
	assertTrue(throws<Poco::RangeException>([&] { writeDocument(writer, outOfRange); }));
	assertEqual(before, written(writer.bytes()));
}


void DynamicValueTest::testDecodeTypes()
{
	const std::string plain = plainDocument();
	const std::string everyType = everyTypeDocument(plain);
	const Poco::Timestamp latest(Poco::Timestamp::TIMEVAL_MAX);
	const std::string special = document([&latest](Writer& writer)
	{
		writer.appendBinary("old", BINARY_DATA, Binary::SUBTYPE_BINARY_OLD);
		writer.appendBinary("short", BINARY_DATA, Binary::SUBTYPE_UUID);
		writer.appendDateTime("late", latest);
	});

	const auto check = [&]<typename S>(S target)
	{
		decode(viewOf(everyType), target);
		decode(viewOf(special), target);
		const S& decoded = target;

		const double* pDouble = heldValue<double>(decoded, "double");
		assertTrue(pDouble != nullptr && *pDouble == 1.5);
		const std::string* pString = heldValue<std::string>(decoded, "string");
		assertTrue(pString != nullptr && *pString == "abc");
		const Binary* pBinary = heldValue<Binary>(decoded, "bin");
		assertTrue(pBinary != nullptr && pBinary->subtype() == Binary::SUBTYPE_GENERIC && pBinary->toRawString() == "\x01\x02\x03"s);
		const Poco::UUID* pUUID = heldValue<Poco::UUID>(decoded, "uuid");
		assertTrue(pUUID != nullptr && *pUUID == Poco::UUID("550e8400-e29b-41d4-a716-446655440000"));
		const ObjectId* pId = heldValue<ObjectId>(decoded, "oid");
		assertTrue(pId != nullptr && pId->toString() == "507f1f77bcf86cd799439011");
		const bool* pBool = heldValue<bool>(decoded, "bool");
		assertTrue(pBool != nullptr && *pBool);
		const Poco::Timestamp* pDate = heldValue<Poco::Timestamp>(decoded, "date");
		assertTrue(pDate != nullptr && *pDate == Poco::Timestamp(1700000000123000));
		assertTrue(decoded["null"].isEmpty());
		const RegularExpression* pRegex = heldValue<RegularExpression>(decoded, "regex");
		assertTrue(pRegex != nullptr && pRegex->getPattern() == "^a.*" && pRegex->getOptions() == "i");
		const JavaScriptCode* pCode = heldValue<JavaScriptCode>(decoded, "js");
		assertTrue(pCode != nullptr && pCode->getCode() == "x = 1");
		const Poco::Int32* pInt32 = heldValue<Poco::Int32>(decoded, "int32");
		assertTrue(pInt32 != nullptr && *pInt32 == -7);
		const BSONTimestamp* pTimestamp = heldValue<BSONTimestamp>(decoded, "ts");
		assertTrue(pTimestamp != nullptr && pTimestamp->ts == Poco::Timestamp::fromEpochTime(1700000000) && pTimestamp->inc == 7);
		const Poco::Int64* pInt64 = heldValue<Poco::Int64>(decoded, "int64");
		assertTrue(pInt64 != nullptr && *pInt64 == Poco::Int64{1} << 40);
		const Decimal128* pDecimal = heldValue<Decimal128>(decoded, "dec");
		assertTrue(pDecimal != nullptr && *pDecimal == Decimal128::fromString("1.5"));
		assertTrue(heldValue<MaxKey>(decoded, "max") != nullptr);
		assertTrue(heldValue<MinKey>(decoded, "min") != nullptr);

		const S* pDocument = heldValue<S>(decoded, "doc");
		assertTrue(pDocument != nullptr && pDocument->size() == 16);
		const std::vector<Var>* pArray = heldValue<std::vector<Var>>(decoded, "arr");
		assertTrue(pArray != nullptr && pArray->size() == 16);
		const Poco::Int32* pElement = (*pArray)[10].extractIf<Poco::Int32>();
		assertTrue(pElement != nullptr && *pElement == -7);
		const S* pEmpty = heldValue<S>(decoded, "empty");
		assertTrue(pEmpty != nullptr && pEmpty->empty());
		const std::vector<Var>* pNone = heldValue<std::vector<Var>>(decoded, "none");
		assertTrue(pNone != nullptr && pNone->empty());

		const Binary* pOld = heldValue<Binary>(decoded, "old");
		assertTrue(pOld != nullptr && pOld->subtype() == Binary::SUBTYPE_BINARY_OLD && pOld->toRawString() == "\x01\x02\x03"s);
		const Binary* pShort = heldValue<Binary>(decoded, "short");
		assertTrue(pShort != nullptr && pShort->subtype() == Binary::SUBTYPE_UUID && pShort->toRawString() == "\x01\x02\x03"s);
		const Poco::Timestamp* pLate = heldValue<Poco::Timestamp>(decoded, "late");
		assertTrue(pLate != nullptr && *pLate == Poco::Timestamp(253402300799999000));
		assertTrue(*pLate < latest);
	};
	check(DynamicStruct());
	check(OrderedDynamicStruct());
}


void DynamicValueTest::testDecodeDuplicateNames()
{
	const std::string bytes = document([](Writer& writer)
	{
		writer.appendInt32("b", 1);
		writer.appendInt32("a", 2);
		writer.appendInt32("b", 3);
	});
	assertEqual(documentOf(R"({"b": 3, "a": 2})"_bson), reencoded<OrderedDynamicStruct>(bytes));
	assertEqual(documentOf(R"({"a": 2, "b": 3})"_bson), reencoded<DynamicStruct>(bytes));
}


void DynamicValueTest::testDecodeKeepsExistingMembers()
{
	const std::string bytes = documentOf(R"({"b": 1, "a": 2})"_bson);

	OrderedDynamicStruct ordered;
	ordered["a"] = "old"s;
	ordered["x"] = "keep"s;
	decode(viewOf(bytes), ordered);
	assertEqual(documentOf(R"({"a": 2, "x": "keep", "b": 1})"_bson), documentOf(ordered));

	DynamicStruct sorted;
	sorted["a"] = "old"s;
	sorted["x"] = "keep"s;
	decode(viewOf(bytes), sorted);
	assertEqual(documentOf(R"({"a": 2, "b": 1, "x": "keep"})"_bson), documentOf(sorted));
}


void DynamicValueTest::testTargetAfterDecodeFailure()
{
	std::string bytes = document([](Writer& writer)
	{
		writer.appendInt32("a", 1);
		const std::size_t start = writer.beginDocument("b");
		writer.appendInt32("c", 2);
		writer.appendString("d", "xyz");
		writer.endDocument(start);
	});
	// The length of the string "d" exceeds the document "b".
	const std::string marker = "\x02" "d\0"s;
	const std::size_t at = bytes.find(marker);
	assertTrue(at != std::string::npos);
	bytes[at + marker.size()] = '\x10';

	OrderedDynamicStruct ordered;
	ordered["b"] = "previous"s;
	assertTrue(throws<Poco::DataFormatException>([&] { decode(viewOf(bytes), ordered); }));
	assertEqual(documentOf(R"({"b": "previous", "a": 1})"_bson), documentOf(ordered));

	DynamicStruct sorted;
	assertTrue(throws<Poco::DataFormatException>([&] { decode(viewOf(bytes), sorted); }));
	assertEqual(documentOf(R"({"a": 1})"_bson), documentOf(sorted));
}


void DynamicValueTest::testCanonicalRoundTrip()
{
	const std::string plain = plainDocument();

	const std::string ordered = everyTypeDocument(plain);
	assertEqual(ordered, reencoded<OrderedDynamicStruct>(ordered));

	const std::string sorted = sortedByName(everyTypeDocument(sortedByName(plain)));
	assertEqual(sorted, reencoded<DynamicStruct>(sorted));
}


void DynamicValueTest::testNonCanonicalInputIdempotent()
{
	std::string bytes = document([](Writer& writer)
	{
		writer.appendInt32("z", 1);
		writer.appendBool("t", true);
		writer.appendInt32("z", 2);
		const std::size_t start = writer.beginArray("arr");
		writer.appendInt32("x", 1);
		writer.appendInt32("y", 2);
		writer.endDocument(start);
		writer.appendBinary("old", BINARY_DATA, Binary::SUBTYPE_BINARY_OLD);
	});
	// A BOOLEAN byte other than 0 and 1.
	const std::string marker = "\x08" "t\0"s;
	const std::size_t at = bytes.find(marker);
	assertTrue(at != std::string::npos);
	bytes[at + marker.size()] = '\x02';
	const std::string normalized = document([](Writer& writer)
	{
		writer.appendInt32("z", 2);
		writer.appendBool("t", true);
		const std::size_t start = writer.beginArray("arr");
		writer.appendInt32("0", 1);
		writer.appendInt32("1", 2);
		writer.endDocument(start);
		writer.appendBinary("old", BINARY_DATA, Binary::SUBTYPE_BINARY_OLD);
	});

	const std::string ordered = reencoded<OrderedDynamicStruct>(bytes);
	assertEqual(normalized, ordered);
	assertEqual(ordered, reencoded<OrderedDynamicStruct>(ordered));

	const std::string sorted = reencoded<DynamicStruct>(bytes);
	assertEqual(sortedByName(normalized), sorted);
	assertEqual(sorted, reencoded<DynamicStruct>(sorted));
}


void DynamicValueTest::testDecodedDocumentToString()
{
	JavaScriptCode code;
	code.setCode("x = 1");
	// The members in the order of their names, which both structs keep.
	const std::string bytes = documentOf(R"({"binary": ?, "bool": true, "code": ?, "decimal": ?, "double": 2.5, "int": -7,
		"max": ?, "min": ?, "null": null, "oid": ?, "regex": ?, "string": "a\"b", "timestamp": ?})"_bson(
		Binary("\x01\x02\x03"s, Binary::SUBTYPE_USER_DEFINED), code, Decimal128::fromString("1.5"), MaxKey{}, MinKey{},
		ObjectId("507f1f77bcf86cd799439011"), RegularExpression("^a", "i"), BSONTimestamp{Poco::Timestamp::fromEpochTime(1700000000), 7}));
	const std::string expected = R"({ "binary": { "$binary": { "base64": "AQID", "subType": "80" } }, "bool": true, )"
		R"("code": { "$code": "x = 1" }, "decimal": { "$numberDecimal": "1.5" }, "double": 2.5, "int": -7, "max": { "$maxKey": 1 }, )"
		R"("min": { "$minKey": 1 }, "null": null, "oid": { "$oid": "507f1f77bcf86cd799439011" }, )"
		R"("regex": { "$regularExpression": { "pattern": "^a", "options": "i" } }, "string": "a\"b", )"
		R"("timestamp": { "$timestamp": { "t": 1700000000, "i": 7 } } })";

	DynamicStruct sorted;
	decode(viewOf(bytes), sorted);
	assertEqual(expected, sorted.toString());
	OrderedDynamicStruct ordered;
	decode(viewOf(bytes), ordered);
	assertEqual(expected, ordered.toString());

	// The text read as a literal: the same document.
	assertEqual(bytes, documentOf(R"({ "binary": { "$binary": { "base64": "AQID", "subType": "80" } }, "bool": true, )"
		R"("code": { "$code": "x = 1" }, "decimal": { "$numberDecimal": "1.5" }, "double": 2.5, "int": -7, "max": { "$maxKey": 1 }, )"
		R"("min": { "$minKey": 1 }, "null": null, "oid": { "$oid": "507f1f77bcf86cd799439011" }, )"
		R"("regex": { "$regularExpression": { "pattern": "^a", "options": "i" } }, "string": "a\"b", )"
		R"("timestamp": { "$timestamp": { "t": 1700000000, "i": 7 } } })"_bson));
}


void DynamicValueTest::testDecodeClampsDateTimeToVarRange()
{
	// The range in which a Var converts a Timestamp to a string: the years 0 to 9999.
	const Poco::Timestamp earliest(-62167219200000000);
	const Poco::Timestamp latest(253402300799999000);
	const auto check = [&]<typename S>(S target, Poco::Int64 milliseconds, const Poco::Timestamp& clamped, const std::string& expected)
	{
		decode(viewOf(dateTimeDocument(milliseconds)), target);
		const Poco::Timestamp* pDate = heldValue<Poco::Timestamp>(target, "d");
		assertTrue(pDate != nullptr && *pDate == clamped);
		assertEqual(expected, target.toString());
	};
	const std::string first = R"({ "d": "0000-01-01T00:00:00Z" })";
	const std::string last = R"({ "d": "9999-12-31T23:59:59.999000Z" })";
	for (const auto& [milliseconds, clamped, expected]: {
		std::tuple(std::numeric_limits<Poco::Int64>::min(), earliest, first),
		std::tuple(Poco::Int64{-62167219200001}, earliest, first),
		std::tuple(Poco::Int64{-62167219200000}, earliest, first),
		std::tuple(Poco::Int64{253402300800000}, latest, last),
		std::tuple(std::numeric_limits<Poco::Int64>::max(), latest, last)})
	{
		check(DynamicStruct(), milliseconds, clamped, expected);
		check(OrderedDynamicStruct(), milliseconds, clamped, expected);
	}
}


CppUnit::Test* DynamicValueTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("DynamicValueTest");

	CppUnit_addTest(pSuite, DynamicValueTest, testEmptyVarWritesNull);
	CppUnit_addTest(pSuite, DynamicValueTest, testIntegersWriteByWidth);
	CppUnit_addTest(pSuite, DynamicValueTest, testScalarsWriteAsNative);
	CppUnit_addTest(pSuite, DynamicValueTest, testValueClassesWriteAsNative);
	CppUnit_addTest(pSuite, DynamicValueTest, testComparisonWithValueClass);
	CppUnit_addTest(pSuite, DynamicValueTest, testValueClassesConvertToExtendedJSON);
	CppUnit_addTest(pSuite, DynamicValueTest, testValueClassStorage);
	CppUnit_addTest(pSuite, DynamicValueTest, testStructsWriteAsDocuments);
	CppUnit_addTest(pSuite, DynamicValueTest, testSequencesWriteAsArrays);
	CppUnit_addTest(pSuite, DynamicValueTest, testUnwrittenTypesThrow);
	CppUnit_addTest(pSuite, DynamicValueTest, testMemberOrder);
	CppUnit_addTest(pSuite, DynamicValueTest, testVarsInBuilderEntryPoints);
	CppUnit_addTest(pSuite, DynamicValueTest, testNestingDepth);
	CppUnit_addTest(pSuite, DynamicValueTest, testWriterUnchangedAfterException);
	CppUnit_addTest(pSuite, DynamicValueTest, testDecodeTypes);
	CppUnit_addTest(pSuite, DynamicValueTest, testDecodeDuplicateNames);
	CppUnit_addTest(pSuite, DynamicValueTest, testDecodeKeepsExistingMembers);
	CppUnit_addTest(pSuite, DynamicValueTest, testTargetAfterDecodeFailure);
	CppUnit_addTest(pSuite, DynamicValueTest, testCanonicalRoundTrip);
	CppUnit_addTest(pSuite, DynamicValueTest, testNonCanonicalInputIdempotent);
	CppUnit_addTest(pSuite, DynamicValueTest, testDecodedDocumentToString);
	CppUnit_addTest(pSuite, DynamicValueTest, testDecodeClampsDateTimeToVarRange);

	return pSuite;
}
