//
// LiteralTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "LiteralTest.h"
#include "TestDocuments.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Fields.h"
#include "Poco/BSON/FixedString.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/Literal.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/BSON/Validator.h"
#include "Poco/BSON/Value.h"
#include "Poco/BSON/Writer.h"
#include "Poco/Exception.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <array>
#include <cstddef>
#include <initializer_list>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>


using Poco::BSON::ArrayIndex;
using Poco::BSON::ArrayView;
using Poco::BSON::BSONTimestamp;
using Poco::BSON::Binary;
using Poco::BSON::Decimal128;
using Poco::BSON::ElementType;
using Poco::BSON::ElementView;
using Poco::BSON::JavaScriptCode;
using Poco::BSON::MAX_DEPTH;
using Poco::BSON::MaxKey;
using Poco::BSON::MinKey;
using Poco::BSON::ObjectId;
using Poco::BSON::RegularExpression;
using Poco::BSON::SubArray;
using Poco::BSON::SubDocument;
using Poco::BSON::Writer;
using Poco::BSON::writeDocument;
using Poco::BSON::arrayOf;
using Poco::BSON::except;
using Poco::BSON::filtered;
using Poco::BSON::validate;
using Poco::BSON::when;
using Poco::BSON::Impl::FixedString;
using Poco::BSON::Impl::fixedValueSize;
using namespace Poco::BSON::Literals;
using namespace std::string_literals;


namespace {


struct Item
{
	int id;
	std::string name;
};


struct Point
	// A value whose Converter<Point> returns a literal bound to its members.
{
	int x;
	int y;
};


struct Faulty
	// A value whose Converter<Faulty> throws.
{
};


} // namespace


template <>
struct Poco::BSON::Fields<Item>
{
	static constexpr auto value = fields(field("id", &Item::id), field("name", &Item::name));
};


template <>
struct Poco::BSON::Converter<Point>
{
	[[nodiscard]] static auto convert(const Point& point)
	{
		return R"({"x": ?, "y": ?})"_bson(point.x, point.y);
	}
};


template <>
struct Poco::BSON::Converter<Faulty>
{
	[[nodiscard]] static int convert(const Faulty&)
	{
		throw Poco::IOException("converter");
	}
};


namespace {


template <typename L>
[[nodiscard]] std::string literalBytes(L&& literal)
	// Returns the bytes that writeDocument() writes for literal.
{
	Writer writer;
	writeDocument(writer, std::forward<L>(literal));
	return written(writer.bytes());
}


constexpr std::size_t LONG_ARRAY_SIZE = 302;


struct LongArrayText
	// The text [e, 1, 1, ...] of LONG_ARRAY_SIZE elements; the first element e is 1 or a placeholder.
{
	char chars[3 * LONG_ARRAY_SIZE + 1] = {};
};


[[nodiscard]] consteval LongArrayText longArrayText(char first)
{
	LongArrayText text;
	std::size_t length = 0;
	text.chars[length++] = '[';
	for (std::size_t position = 0; position < LONG_ARRAY_SIZE; ++position)
	{
		if (position > 0)
		{
			text.chars[length++] = ',';
			text.chars[length++] = ' ';
		}
		text.chars[length++] = position == 0 ? first : '1';
	}
	text.chars[length++] = ']';
	return text;
}


constexpr LongArrayText LONG_ARRAY_TEXT = longArrayText('1');
constexpr LongArrayText LONG_RENUMBERED_ARRAY_TEXT = longArrayText('?');
constexpr FixedString LONG_ARRAY(LONG_ARRAY_TEXT.chars);
constexpr FixedString LONG_RENUMBERED_ARRAY(LONG_RENUMBERED_ARRAY_TEXT.chars);


} // namespace


LiteralTest::LiteralTest(const std::string& name): CppUnit::TestCase(name)
{
}


LiteralTest::~LiteralTest() = default;


void LiteralTest::setUp()
{
}


void LiteralTest::tearDown()
{
}


void LiteralTest::testConstantLiterals()
{
	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("i", 1);
		writer.appendString("s", "text");
		std::size_t nested = writer.beginArray("a");
		writer.appendBool("0", true);
		writer.appendNull("1");
		const std::size_t inner = writer.beginDocument("2");
		writer.appendDouble("d", 1.5);
		writer.endDocument(inner);
		writer.endDocument(nested);
		nested = writer.beginDocument("e");
		writer.endDocument(nested);
		writer.appendObjectId("o", ObjectId("0123456789abcdef01234567"));
		writer.appendMinKey("min");
	});
	constexpr auto LITERAL = R"({"i": 1, "s": "text", "a": [true, null, {"d": 1.5}], "e": {},
		"o": {"$oid": "0123456789abcdef01234567"}, "min": {"$minKey": 1}})"_bson;
	assertEqual(expected, literalBytes(LITERAL));
	static_assert(std::is_same_v<decltype(LITERAL()), std::remove_const_t<decltype(LITERAL)>>);
	assertEqual(expected, literalBytes(LITERAL()));
	assertEqual(expected, literalBytes(u8R"({"i": 1, "s": "text", "a": [true, null, {"d": 1.5}], "e": {},
		"o": {"$oid": "0123456789abcdef01234567"}, "min": {"$minKey": 1}})"_bson));
	assertEqual(document([](Writer&) {}), literalBytes(R"({})"_bson));
	validate(viewOf(literalBytes(LITERAL)));
}


void LiteralTest::testScalarPlaceholders()
{
	const Poco::Timestamp timestamp(1700000000123000);
	const Poco::UUID uuid("6ba7b810-9dad-11d1-80b4-00c04fd430c8");
	const ObjectId objectId("0123456789abcdef01234567");
	const Binary binary("abc"s, Binary::SUBTYPE_USER_DEFINED);
	const Decimal128 decimal(1, 2);
	const RegularExpression regex("^a", "mi");
	JavaScriptCode code;
	code.setCode("f()");
	const BSONTimestamp bsonTimestamp{Poco::Timestamp(1700000000LL * Poco::Timestamp::resolution()), 7};
	const std::string text = "text";
	const std::vector<unsigned char> bytes{1, 2, 3};

	const std::string actual = literalBytes(R"({"b": ?, "i": ?, "l": ?, "u": ?, "d": ?, "s": ?, "v": ?, "c": ?, "t": ?,
		"id": ?, "n": ?, "o": ?, "bin": ?, "bytes": ?, "dec": ?, "re": ?, "js": ?, "ts": ?, "min": ?, "max": ?})"_bson(
		true, -7, static_cast<Poco::Int64>(1) << 40, static_cast<Poco::UInt64>(7), 2.5, text, std::string_view("view"), "chars", timestamp, uuid, nullptr,
		objectId, binary, bytes, decimal, regex, code, bsonTimestamp, MinKey(), MaxKey()));

	const std::string expected = document([&](Writer& writer)
	{
		writer.appendBool("b", true);
		writer.appendInt32("i", -7);
		writer.appendInt64("l", static_cast<Poco::Int64>(1) << 40);
		writer.appendInt64("u", 7);
		writer.appendDouble("d", 2.5);
		writer.appendString("s", "text");
		writer.appendString("v", "view");
		writer.appendString("c", "chars");
		writer.appendDateTime("t", timestamp);
		writer.appendUUID("id", uuid);
		writer.appendNull("n");
		writer.appendObjectId("o", objectId);
		writer.appendBinary("bin", std::span<const unsigned char>(binary.buffer().begin(), binary.buffer().size()), Binary::SUBTYPE_USER_DEFINED);
		writer.appendBinary("bytes", bytes, Binary::SUBTYPE_GENERIC);
		writer.appendDecimal128("dec", decimal);
		writer.appendRegularExpression("re", "^a", "im");
		writer.appendJavaScriptCode("js", "f()");
		writer.appendTimestamp("ts", bsonTimestamp);
		writer.appendMinKey("min");
		writer.appendMaxKey("max");
	});
	assertEqual(expected, actual);

	const std::string inArray = literalBytes(R"({"a": [?, ?, 3, ?]})"_bson(1, text, uuid));
	const std::string expectedArray = document([&](Writer& writer)
	{
		const std::size_t array = writer.beginArray("a");
		writer.appendInt32("0", 1);
		writer.appendString("1", "text");
		writer.appendInt32("2", 3);
		writer.appendUUID("3", uuid);
		writer.endDocument(array);
	});
	assertEqual(expectedArray, inArray);

	const unsigned char byteArray[3] = {1, 2, 3};
	const std::byte stdByteArray[2] = {std::byte{4}, std::byte{5}};
	const std::string expectedBytes = document([](Writer& writer)
	{
		writer.appendBinary("u", std::array<unsigned char, 3>{1, 2, 3}, Binary::SUBTYPE_GENERIC);
		writer.appendBinary("b", std::array<unsigned char, 2>{4, 5}, Binary::SUBTYPE_GENERIC);
	});
	assertEqual(expectedBytes, literalBytes(R"({"u": ?, "b": ?})"_bson(byteArray, stdByteArray)));
}


void LiteralTest::testPlaceholdersWithoutFixedType()
{
	const std::variant<int, std::string> number = 5;
	const std::variant<int, std::string> text = "x"s;
	const std::string source = documentOf(R"({"e": 1.5})"_bson);
	const ElementView element = viewOf(source).find("e").value();

	const std::string actual = literalBytes(R"({"n": ?, "t": ?, "e": ?, "a": [?, ?], "z": 0})"_bson(number, text, element, text, element));
	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("n", 5);
		writer.appendString("t", "x");
		writer.appendDouble("e", 1.5);
		const std::size_t array = writer.beginArray("a");
		writer.appendString("0", "x");
		writer.appendDouble("1", 1.5);
		writer.endDocument(array);
		writer.appendInt32("z", 0);
	});
	assertEqual(expected, actual);
}


void LiteralTest::testContainerPlaceholders()
{
	const std::string member = documentOf(R"({"m": 1})"_bson);
	const std::string holder = documentOf(R"({"a": [1, "two"]})"_bson);
	const std::vector<int> numbers{1, 2};
	const std::list<std::string> words{"a"};
	const std::map<std::string, int> map{{"k", 3}};
	const std::vector<Item> items{{1, "one"}, {2, "two"}};

	const std::string actual = literalBytes(R"({"dv": ?, "av": ?, "n": ?, "w": ?, "m": ?, "f": ?, "ids": ?,
		"sd": ?, "sa": ?, "p": ?, "t": ?})"_bson(viewOf(member), viewOf(holder).get<ArrayView>("a"), numbers, words, map, items[0],
		arrayOf(items, &Item::id), [](SubDocument& document) { document.add("x", 1); }, [](SubArray& array) { array.add(1, 2); },
		Point{3, 4}, numbers | std::views::transform([](int number) { return number * 10; })));

	const std::string expected = document([](Writer& writer)
	{
		std::size_t nested = writer.beginDocument("dv");
		writer.appendInt32("m", 1);
		writer.endDocument(nested);
		nested = writer.beginArray("av");
		writer.appendInt32("0", 1);
		writer.appendString("1", "two");
		writer.endDocument(nested);
		nested = writer.beginArray("n");
		writer.appendInt32("0", 1);
		writer.appendInt32("1", 2);
		writer.endDocument(nested);
		nested = writer.beginArray("w");
		writer.appendString("0", "a");
		writer.endDocument(nested);
		nested = writer.beginDocument("m");
		writer.appendInt32("k", 3);
		writer.endDocument(nested);
		nested = writer.beginDocument("f");
		writer.appendInt32("id", 1);
		writer.appendString("name", "one");
		writer.endDocument(nested);
		nested = writer.beginArray("ids");
		writer.appendInt32("0", 1);
		writer.appendInt32("1", 2);
		writer.endDocument(nested);
		nested = writer.beginDocument("sd");
		writer.appendInt32("x", 1);
		writer.endDocument(nested);
		nested = writer.beginArray("sa");
		writer.appendInt32("0", 1);
		writer.appendInt32("1", 2);
		writer.endDocument(nested);
		nested = writer.beginDocument("p");
		writer.appendInt32("x", 3);
		writer.appendInt32("y", 4);
		writer.endDocument(nested);
		nested = writer.beginArray("t");
		writer.appendInt32("0", 10);
		writer.appendInt32("1", 20);
		writer.endDocument(nested);
	});
	assertEqual(expected, actual);
}


void LiteralTest::testLiteralsAsValues()
{
	const int value = 7;
	const std::vector<int> ids{1, 2};
	std::vector<decltype(R"({"id": ?})"_bson(0))> literals;
	literals.push_back(R"({"id": ?})"_bson(1));
	literals.push_back(R"({"id": ?})"_bson(2));

	const std::string actual = literalBytes(R"({"d": ?, "b": ?, "a": ?, "ba": ?, "r": ?, "o": ?})"_bson(R"({"x": 1})"_bson,
		R"({"v": ?, "w": {"z": ?}})"_bson(value, value), R"([1, "x"])"_bson, R"([?, 2])"_bson(value), literals,
		arrayOf(ids, [](const int& id) { return R"({"id": ?})"_bson(id); })));

	const std::string expected = document([](Writer& writer)
	{
		std::size_t nested = writer.beginDocument("d");
		writer.appendInt32("x", 1);
		writer.endDocument(nested);
		nested = writer.beginDocument("b");
		writer.appendInt32("v", 7);
		const std::size_t inner = writer.beginDocument("w");
		writer.appendInt32("z", 7);
		writer.endDocument(inner);
		writer.endDocument(nested);
		nested = writer.beginArray("a");
		writer.appendInt32("0", 1);
		writer.appendString("1", "x");
		writer.endDocument(nested);
		nested = writer.beginArray("ba");
		writer.appendInt32("0", 7);
		writer.appendInt32("1", 2);
		writer.endDocument(nested);
		for (const std::string_view name: {"r", "o"})
		{
			nested = writer.beginArray(name);
			for (Poco::Int32 id = 1; id <= 2; ++id)
			{
				const std::size_t element = writer.beginDocument(std::to_string(id - 1));
				writer.appendInt32("id", id);
				writer.endDocument(element);
			}
			writer.endDocument(nested);
		}
	});
	assertEqual(expected, actual);
}


void LiteralTest::testOmittableValues()
{
	int calls = 0;
	const auto lazy = [&calls]
	{
		++calls;
		return calls;
	};
	const std::optional<int> empty;
	const std::optional<std::string> text = "t";

	const std::string actual = literalBytes(R"({"e": ?, "t": ?, "f": ?, "w": ?, "lf": ?, "lt": ?, "wd": ?, "z": 0})"_bson(empty, text,
		when(false, 1), when(true, 2), when(false, lazy), when(true, lazy), when(true, R"({"x": 1})"_bson)));
	assertEqual(1, calls);
	const std::string expected = document([](Writer& writer)
	{
		writer.appendString("t", "t");
		writer.appendInt32("w", 2);
		writer.appendInt32("lt", 1);
		const std::size_t nested = writer.beginDocument("wd");
		writer.appendInt32("x", 1);
		writer.endDocument(nested);
		writer.appendInt32("z", 0);
	});
	assertEqual(expected, actual);
	assertEqual(document([](Writer&) {}), literalBytes(R"({"e": ?})"_bson(empty)));
}


void LiteralTest::testRenumberedArrays()
{
	const std::optional<int> absent;
	const std::optional<int> present = 5;
	const auto expectedArray = [](std::initializer_list<int> values)
	{
		return document([values](Writer& writer)
		{
			const std::size_t array = writer.beginArray("a");
			ArrayIndex index;
			for (const int value: values)
			{
				writer.appendInt32(index.elementName(), value);
				index.next();
			}
			writer.endDocument(array);
		});
	};

	assertEqual(expectedArray({1, 2}), literalBytes(R"({"a": [?, 1, 2]})"_bson(absent)));
	assertEqual(expectedArray({5, 1, 2}), literalBytes(R"({"a": [?, 1, 2]})"_bson(present)));
	assertEqual(expectedArray({1, 2}), literalBytes(R"({"a": [1, ?, 2]})"_bson(absent)));
	assertEqual(expectedArray({1, 5, 2}), literalBytes(R"({"a": [1, ?, 2]})"_bson(present)));
	assertEqual(expectedArray({1, 2}), literalBytes(R"({"a": [1, 2, ?]})"_bson(absent)));
	assertEqual(expectedArray({1, 2, 5}), literalBytes(R"({"a": [1, 2, ?]})"_bson(present)));
	assertEqual(expectedArray({1, 5, 3}), literalBytes(R"({"a": [?, 1, ?, ?, 3]})"_bson(absent, present, when(false, 4))));
	assertEqual(expectedArray({}), literalBytes(R"({"a": [?, ?]})"_bson(absent, when(false, 1))));
	assertEqual(expectedArray({7, 8, 9}), literalBytes(R"({"a": [?, ?, ?]})"_bson(when(true, 7), when(true, [] { return 8; }), 9)));

	// An omittable element without a fixed size.
	const std::optional<std::string> text = "t";
	const std::string withText = document([](Writer& writer)
	{
		const std::size_t array = writer.beginArray("a");
		writer.appendString("0", "t");
		writer.appendInt32("1", 1);
		writer.endDocument(array);
	});
	assertEqual(withText, literalBytes(R"({"a": [?, 1]})"_bson(text)));
	assertEqual(expectedArray({1}), literalBytes(R"({"a": [?, 1]})"_bson(std::optional<std::string>())));

	// A renumbered array in a renumbered array.
	const std::string nested = document([](Writer& writer)
	{
		const std::size_t array = writer.beginArray("a");
		const std::size_t inner = writer.beginArray("0");
		writer.appendInt32("0", 2);
		writer.endDocument(inner);
		writer.appendInt32("1", 3);
		writer.endDocument(array);
	});
	assertEqual(nested, literalBytes(R"({"a": [?, [?, 2], 3]})"_bson(absent, absent)));
}


void LiteralTest::testLongArrays()
{
	const auto expectedArray = [](const std::vector<int>& values)
	{
		return document([&values](Writer& writer)
		{
			const std::size_t array = writer.beginArray("a");
			ArrayIndex index;
			for (const int value: values)
			{
				writer.appendInt32(index.elementName(), value);
				index.next();
			}
			writer.endDocument(array);
		});
	};
	const std::vector<int> ones(LONG_ARRAY_SIZE - 1, 1);
	std::vector<int> elements{1};
	elements.insert(elements.end(), ones.begin(), ones.end());

	// Names known at compile time.
	assertEqual(expectedArray(elements), documentOf([](SubDocument& members) { members.add("a", Poco::BSON::Literal<LONG_ARRAY>()); }));

	// Names written at run time.
	const std::optional<int> absent;
	const std::optional<int> present = 1;
	assertEqual(expectedArray(ones),
		documentOf([&absent](SubDocument& members) { members.add("a", Poco::BSON::Literal<LONG_RENUMBERED_ARRAY>()(absent)); }));
	assertEqual(expectedArray(elements),
		documentOf([&present](SubDocument& members) { members.add("a", Poco::BSON::Literal<LONG_RENUMBERED_ARRAY>()(present)); }));

	// A range written as an array, with names written at run time beyond index 1000.
	const std::vector<int> range(1002, 2);
	const std::string expected = document([&range](Writer& writer)
	{
		const std::size_t array = writer.beginArray("a");
		const std::size_t inner = writer.beginArray("0");
		ArrayIndex index;
		for (const int value: range)
		{
			writer.appendInt32(index.elementName(), value);
			index.next();
		}
		writer.endDocument(inner);
		writer.appendInt32("1", 3);
		writer.endDocument(array);
	});
	assertEqual(expected, literalBytes(R"({"a": [?, ?, 3]})"_bson(range, absent)));
}


void LiteralTest::testMemberPlaceholders()
{
	const std::string source = documentOf(R"({"s": 1})"_bson);
	const std::string other = documentOf(R"({"o": 3})"_bson);
	const std::map<std::string, int> map{{"m", 2}};
	const std::optional<Poco::BSON::DocumentView> empty;
	const std::optional<Poco::BSON::DocumentView> present = viewOf(other);
	int calls = 0;

	const std::string actual = literalBytes(R"({"a": 0, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, "q": {?}, ?, "z": 9})"_bson(viewOf(source), map, Item{4, "four"},
		R"({"l": ?})"_bson(5), R"({"c": 6})"_bson, empty, present, when(false, viewOf(source)),
		when(false, [&calls] { ++calls; return R"({"x": 1})"_bson; }), std::pair<std::string, int>("p", 7),
		filtered(viewOf(source), except("x")), [](SubDocument& document) { document.add("in", 8); }));
	assertEqual(0, calls);

	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("a", 0);
		writer.appendInt32("s", 1);
		writer.appendInt32("m", 2);
		writer.appendInt32("id", 4);
		writer.appendString("name", "four");
		writer.appendInt32("l", 5);
		writer.appendInt32("c", 6);
		writer.appendInt32("o", 3);
		writer.appendInt32("p", 7);
		const std::size_t q = writer.beginDocument("q");
		writer.appendInt32("s", 1);
		writer.endDocument(q);
		writer.appendInt32("in", 8);
		writer.appendInt32("z", 9);
	});
	assertEqual(expected, actual);
}


void LiteralTest::testLiteralsInCallables()
{
	const int value = 2;
	const std::string actual = documentOf([&value](SubDocument& members)
	{
		members.add("d", R"({"a": ?})"_bson(value)).add("a", R"([?, 3])"_bson(value)).extend(R"({"b": ?, ?})"_bson(value, R"({"c": 4})"_bson));
		members.add("s", [&value](SubDocument& sub) { sub.extend(R"({"e": ?})"_bson(value)).add("f", R"([?])"_bson(value)); });
		members.add("r", [&value](SubArray& array) { array.add(R"({"g": ?})"_bson(value), R"([?])"_bson(when(false, value))); });
	});

	const std::string expected = document([](Writer& writer)
	{
		std::size_t nested = writer.beginDocument("d");
		writer.appendInt32("a", 2);
		writer.endDocument(nested);
		nested = writer.beginArray("a");
		writer.appendInt32("0", 2);
		writer.appendInt32("1", 3);
		writer.endDocument(nested);
		writer.appendInt32("b", 2);
		writer.appendInt32("c", 4);
		nested = writer.beginDocument("s");
		writer.appendInt32("e", 2);
		std::size_t inner = writer.beginArray("f");
		writer.appendInt32("0", 2);
		writer.endDocument(inner);
		writer.endDocument(nested);
		nested = writer.beginArray("r");
		inner = writer.beginDocument("0");
		writer.appendInt32("g", 2);
		writer.endDocument(inner);
		inner = writer.beginArray("1");
		writer.endDocument(inner);
		writer.endDocument(nested);
	});
	assertEqual(expected, actual);
	validate(viewOf(actual));
}


void LiteralTest::testFixedSizes()
{
	constexpr auto CONSTANT = R"({"a": 1, "b": [true, {"c": null}]})"_bson;
	constexpr std::optional<std::size_t> CONSTANT_SIZE = fixedValueSize<decltype(CONSTANT)>();
	static_assert(CONSTANT_SIZE.has_value());
	assertEqual(literalBytes(CONSTANT).size(), *CONSTANT_SIZE);

	const int value = 1;
	const auto withInt = R"({"a": ?})"_bson(value);
	static_assert(fixedValueSize<decltype(withInt)>() == 12);
	const auto nested = R"({"a": ?, ?})"_bson(withInt, R"({"b": ?})"_bson(static_cast<Poco::Int64>(1)));
	constexpr std::optional<std::size_t> NESTED_SIZE = fixedValueSize<decltype(nested)>();
	static_assert(NESTED_SIZE.has_value());
	assertEqual(literalBytes(nested).size(), *NESTED_SIZE);

	static_assert(!fixedValueSize<decltype(R"({"a": ?})"_bson("text"s))>().has_value());
	static_assert(!fixedValueSize<decltype(R"({"a": [?]})"_bson(std::optional<int>()))>().has_value());
	static_assert(!fixedValueSize<decltype(R"({?})"_bson(std::map<std::string, int>()))>().has_value());
}


void LiteralTest::testArguments()
{
	// An lvalue is referred to, an rvalue moved in.
	int value = 1;
	const auto bound = R"({"v": ?, "s": ?})"_bson(value, std::string(100, 's'));
	value = 2;
	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("v", 2);
		writer.appendString("s", std::string(100, 's'));
	});
	assertEqual(expected, literalBytes(bound));
	assertEqual(expected, literalBytes(bound));

	const auto copy = bound;
	assertEqual(expected, literalBytes(copy));
}


void LiteralTest::testDepth()
{
	const std::string fits = nested(MAX_DEPTH - 1, ElementType::DOCUMENT);
	const std::string tooDeep = nested(MAX_DEPTH, ElementType::DOCUMENT);
	Writer writer;
	const std::string head = "head";
	writer.appendRaw(head);

	assertEqual(literalBytes(R"({"n": ?})"_bson(viewOf(fits))).size(), writeDocument(writer, R"({"n": ?})"_bson(viewOf(fits))));
	validate(viewOf(written(writer.bytes()).substr(head.size())));
	const std::string before = written(writer.bytes());
	assertEqual("BSON document nesting exceeds 512 levels"s,
		thrownMessage<Poco::InvalidArgumentException>([&] { writeDocument(writer, R"({"n": ?})"_bson(viewOf(tooDeep))); }));
	assertEqual(before, written(writer.bytes()));

	// The levels of the literal count.
	const std::string shallower = nested(MAX_DEPTH - 3, ElementType::DOCUMENT);
	const std::string deeper = nested(MAX_DEPTH - 2, ElementType::DOCUMENT);
	validate(viewOf(documentOf([&](SubDocument& members) { members.extend(R"({"a": {"b": [?]}})"_bson(viewOf(shallower))); })));
	assertTrue(throws<Poco::InvalidArgumentException>([&]
	{
		writeDocument(writer, [&](SubDocument& members) { members.extend(R"({"a": {"b": [?]}})"_bson(viewOf(deeper))); });
	}));

	// The levels of the document that the literal is written into count.
	validate(viewOf(documentOf([&](SubDocument& members)
	{
		members.add("x", [&](SubDocument& sub) { sub.add("y", R"({"a": ?})"_bson(viewOf(shallower))); });
	})));
	assertTrue(throws<Poco::InvalidArgumentException>([&]
	{
		writeDocument(writer, [&](SubDocument& members) { members.add("x", [&](SubDocument& sub) { sub.add("y", R"({"a": ?})"_bson(viewOf(deeper))); }); });
	}));
	assertEqual(before, written(writer.bytes()));
}


void LiteralTest::testSelfWrites()
{
	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, R"({"q": ?})"_bson([&writer](SubDocument&) { writeDocument(writer, R"({"b": 2})"_bson); }));
	}));
	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [&writer](SubDocument& members) { members.extend(R"({"b": ?})"_bson([&writer](SubDocument&) { writeDocument(writer, R"({})"_bson); })); });
	}));
	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [](SubDocument& members) { members.extend(R"({"b": ?})"_bson([&members](SubDocument&) { members.add("c", 1); })); });
	}));
	assertEqual(before, written(writer.bytes()));
}


void LiteralTest::testStrongGuarantee()
{
	const std::vector<int> numbers{1, 2, 3};
	const auto failing = [](int number)
	{
		if (number == 2)
			throw Poco::IOException("user code");
		return number;
	};
	const std::optional<Faulty> faulty = Faulty();
	const std::variant<int, Faulty> faultyVariant = Faulty();
	const auto throwingCallable = [](SubDocument& document)
	{
		document.add("x", std::string(1000, 'x'));
		throw Poco::IOException("callable");
	};

	Writer writer;
	const std::string head = "head";
	writer.appendRaw(head);
	const auto check = [&](const auto& literal)
	{
		assertTrue(throws<Poco::Exception>([&] { writeDocument(writer, literal); }));
		assertTrue(throws<Poco::Exception>([&] { writeDocument(writer, [&literal](SubDocument& members) { members.add("l", literal); }); }));
		assertTrue(throws<Poco::Exception>([&] { writeDocument(writer, [&literal](SubDocument& members) { members.extend(literal); }); }));
		assertEqual(head, written(writer.bytes()));
	};

	check(R"({"a": 1, "f": ?})"_bson(Faulty()));
	check(R"({"a": 1, "f": ?})"_bson(faultyVariant));
	check(R"({"a": 1, "f": ?})"_bson(faulty));
	check(R"({"a": 1, "u": ?})"_bson(static_cast<Poco::UInt64>(1) << 63));
	check(R"({"a": [1, ?, ?]})"_bson(std::optional<int>(), Faulty()));
	check(R"({"a": [?]})"_bson(when(true, []() -> int { throw Poco::IOException("lazy"); })));
	check(R"({"s": "x", ?})"_bson(throwingCallable));
	check(R"({"q": {"r": ?}})"_bson(throwingCallable));
	check(R"({"r": ?})"_bson(numbers | std::views::transform(failing)));
	check(R"({"p": ?})"_bson(arrayOf(numbers, failing)));
	check(R"({"n": {"m": ?}})"_bson(R"({"f": ?})"_bson(Faulty())));
	check(R"({"a": 1, "t": ?})"_bson(BSONTimestamp{Poco::Timestamp(-1), 0}));
#if defined(POCO_OS_FAMILY_UNIX)
	// Not written to, so that the pages need not be backed by memory; Windows would commit them.
	if constexpr (sizeof(void*) == 8)
	{
		const std::unique_ptr<char[]> pLarge = std::make_unique_for_overwrite<char[]>(Poco::BSON::MAX_SIZE);
		check(R"({"a": 1, "s": ?})"_bson(std::string_view(pLarge.get(), Poco::BSON::MAX_SIZE)));
	}
#endif

	writeDocument(writer, R"({"a": 1})"_bson);
	assertEqual(head + literalBytes(R"({"a": 1})"_bson), written(writer.bytes()));
}


CppUnit::Test* LiteralTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("LiteralTest");

	CppUnit_addTest(pSuite, LiteralTest, testConstantLiterals);
	CppUnit_addTest(pSuite, LiteralTest, testScalarPlaceholders);
	CppUnit_addTest(pSuite, LiteralTest, testPlaceholdersWithoutFixedType);
	CppUnit_addTest(pSuite, LiteralTest, testContainerPlaceholders);
	CppUnit_addTest(pSuite, LiteralTest, testLiteralsAsValues);
	CppUnit_addTest(pSuite, LiteralTest, testOmittableValues);
	CppUnit_addTest(pSuite, LiteralTest, testRenumberedArrays);
	CppUnit_addTest(pSuite, LiteralTest, testLongArrays);
	CppUnit_addTest(pSuite, LiteralTest, testMemberPlaceholders);
	CppUnit_addTest(pSuite, LiteralTest, testLiteralsInCallables);
	CppUnit_addTest(pSuite, LiteralTest, testFixedSizes);
	CppUnit_addTest(pSuite, LiteralTest, testArguments);
	CppUnit_addTest(pSuite, LiteralTest, testDepth);
	CppUnit_addTest(pSuite, LiteralTest, testSelfWrites);
	CppUnit_addTest(pSuite, LiteralTest, testStrongGuarantee);

	return pSuite;
}
