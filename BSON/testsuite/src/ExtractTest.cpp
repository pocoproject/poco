//
// ExtractTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ExtractTest.h"
#include "TestDocuments.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Extract.h"
#include "Poco/BSON/Fields.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/Literal.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/BSON/Validator.h"
#include "Poco/BSON/Writer.h"
#include "Poco/Buffer.h"
#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <array>
#include <chrono>
#include <cstddef>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>
#include <ratio>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>


using Poco::BSON::ArrayView;
using Poco::BSON::Binary;
using Poco::BSON::BSONTimestamp;
using Poco::BSON::Decimal128;
using Poco::BSON::DocumentView;
using Poco::BSON::ElementType;
using Poco::BSON::ElementView;
using Poco::BSON::IsExtractTarget;
using Poco::BSON::JavaScriptCode;
using Poco::BSON::MAX_DEPTH;
using Poco::BSON::MaxKey;
using Poco::BSON::MinKey;
using Poco::BSON::ObjectId;
using Poco::BSON::RegularExpression;
using Poco::BSON::SubDocument;
using Poco::BSON::Writer;
using Poco::BSON::extract;
using Poco::BSON::member;
using namespace Poco::BSON::Literals;
using namespace std::string_literals;


namespace {


struct Item
{
	int id = 0;
	std::string name;
	std::optional<std::string> tag;

	[[nodiscard]] bool operator == (const Item& other) const = default;
};


struct Node
{
	std::string name;
	std::optional<int> weight;
	std::vector<Node> children;

	[[nodiscard]] bool operator == (const Node& other) const = default;
};


struct Record
{
	Poco::Int64 id = 0;
	std::string name;
	std::vector<unsigned char> data;
	std::optional<double> score;
	std::vector<Item> items;
	std::chrono::sys_time<std::chrono::milliseconds> created;
	bool active = false;

	[[nodiscard]] bool operator == (const Record& other) const = default;
};


struct Constant
	// A type with a const member: a target, whose read does not compile.
{
	const int value = 0;
};


} // namespace


template <>
struct Poco::BSON::Fields<Item>
{
	static constexpr auto value = fields(field("id", &Item::id), field("name", &Item::name), field("tag", &Item::tag));
};


template <>
struct Poco::BSON::Fields<Node>
{
	static constexpr auto value = fields(field("name", &Node::name), field("weight", &Node::weight), field("children", &Node::children));
};


template <>
struct Poco::BSON::Fields<Record>
{
	static constexpr auto value = fields(field("id", &Record::id), field("name", &Record::name), field("data", &Record::data),
		field("score", &Record::score), field("items", &Record::items), field("created", &Record::created),
		field("active", &Record::active));
};


template <>
struct Poco::BSON::Fields<Constant>
{
	static constexpr auto value = fields(field("value", &Constant::value));
};


namespace {


// Variables that extract() fills.
static_assert(IsExtractTarget<bool> && IsExtractTarget<int> && IsExtractTarget<unsigned char> && IsExtractTarget<Poco::UInt64>);
static_assert(IsExtractTarget<double> && IsExtractTarget<float>);
static_assert(IsExtractTarget<std::string> && IsExtractTarget<std::string_view>);
static_assert(IsExtractTarget<Poco::Timestamp> && IsExtractTarget<Poco::DateTime> && IsExtractTarget<std::chrono::system_clock::time_point>);
static_assert(IsExtractTarget<Poco::UUID> && IsExtractTarget<ObjectId> && IsExtractTarget<Binary> && IsExtractTarget<MinKey>);
static_assert(IsExtractTarget<DocumentView> && IsExtractTarget<ArrayView> && IsExtractTarget<ElementView>);
static_assert(IsExtractTarget<std::vector<unsigned char>> && IsExtractTarget<std::vector<std::byte>> && IsExtractTarget<Poco::Buffer<unsigned char>>);
static_assert(IsExtractTarget<std::vector<int>> && IsExtractTarget<std::vector<bool>> && IsExtractTarget<std::vector<Item>>);
static_assert(IsExtractTarget<std::vector<std::vector<unsigned char>>>);
static_assert(IsExtractTarget<Item> && IsExtractTarget<Node> && IsExtractTarget<Constant>);
static_assert(IsExtractTarget<std::optional<int>> && IsExtractTarget<std::optional<DocumentView>> && IsExtractTarget<std::optional<Item>>);

// Variables that it does not fill.
static_assert(!IsExtractTarget<const int>);
static_assert(!IsExtractTarget<const std::string>);
static_assert(!IsExtractTarget<char>);
static_assert(!IsExtractTarget<wchar_t>);
static_assert(!IsExtractTarget<long double>);
static_assert(!IsExtractTarget<std::span<const unsigned char>>);
static_assert(!IsExtractTarget<std::array<unsigned char, 4>>);
static_assert(!IsExtractTarget<std::chrono::time_point<std::chrono::system_clock, std::chrono::duration<double>>>);
static_assert(!IsExtractTarget<std::optional<std::optional<int>>>);
static_assert(!IsExtractTarget<std::vector<std::optional<int>>>);
static_assert(!IsExtractTarget<std::vector<std::vector<int>>>);
static_assert(!IsExtractTarget<std::vector<char>>);
static_assert(!IsExtractTarget<SubDocument>);
static_assert(!IsExtractTarget<int*>);


template <typename V>
[[nodiscard]] consteval bool extractTakesArrayLiteral()
	// Returns true if extract() takes an array literal bound to an lvalue of type V.
{
	return requires (const DocumentView& view, V& value) { extract(view, R"([?])"_bson(value)); };
}

static_assert(requires (const DocumentView& view, int& value) { extract(view, R"({"a": ?, "g": {?}})"_bson(value, member("b", value))); });
static_assert(!extractTakesArrayLiteral<int>());


template <typename V>
[[nodiscard]] consteval bool memberTakes()
	// Returns true if member() takes a target of type V, as forwarded.
{
	return requires (V&& value) { member("a", std::forward<V>(value)); };
}

static_assert(memberTakes<int&>());
static_assert(!memberTakes<int>());
static_assert(!memberTakes<const int&>());


// A read pattern with 42 members in one group.
constexpr auto MANY_MEMBERS = R"({"g": {"m0": ?, "m1": ?, "m2": ?, "m3": ?, "m4": ?, "m5": ?, "m6": ?, "m7": ?, "m8": ?, "m9": ?,
	"m10": ?, "m11": ?, "m12": ?, "m13": ?, "m14": ?, "m15": ?, "m16": ?, "m17": ?, "m18": ?, "m19": ?,
	"m20": ?, "m21": ?, "m22": ?, "m23": ?, "m24": ?, "m25": ?, "m26": ?, "m27": ?, "m28": ?, "m29": ?,
	"m30": ?, "m31": ?, "m32": ?, "m33": ?, "m34": ?, "m35": ?, "m36": ?, "m37": ?, "m38": ?, "m39": ?,
	"absent": ?, ?}})"_bson;
constexpr std::size_t MANY_MEMBERS_COUNT = 40;


template <typename O>
[[nodiscard]] consteval bool extractTakesObject()
	// Returns true if extract() takes an lvalue of type O as an object.
{
	return requires (const DocumentView& view, O& object) { extract(view, object); };
}

static_assert(extractTakesObject<Item>());
static_assert(!extractTakesObject<const Item>());
static_assert(!extractTakesObject<int>());


[[nodiscard]] std::string dateTimeDocument(Poco::Int64 milliseconds)
	// Returns {"t": milliseconds} as a DATE_TIME of any value.
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	writer.appendInt64("t", milliseconds);
	writer.endDocument(start);
	std::string bytes = written(writer.bytes());
	bytes[Poco::BSON::Impl::INT32_SIZE] = static_cast<char>(ElementType::DATE_TIME);
	return bytes;
}


[[nodiscard]] std::string nodeChain(int count)
	// Returns a Node document of count nodes, each the only child of the one before.
{
	Writer writer;
	std::vector<std::size_t> starts{writer.beginDocument()};
	for (int index = 0; index < count; ++index)
	{
		if (index > 0)
			starts.push_back(writer.beginDocument("0"));
		writer.appendString("name", "n");
		starts.push_back(writer.beginArray("children"));
	}
	for (const std::size_t start: std::views::reverse(starts))
		writer.endDocument(start);
	return written(writer.bytes());
}


[[nodiscard]] int chainLength(const Node& node)
	// Returns the number of nodes from node along the first children.
{
	int length = 1;
	for (const Node* pNode = &node; !pNode->children.empty(); pNode = &pNode->children.front())
		++length;
	return length;
}


[[nodiscard]] std::string wrapped(const std::string& bytes, std::string_view name)
	// Returns {name: the document in bytes}.
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	writer.appendDocument(name, viewOf(bytes));
	writer.endDocument(start);
	return written(writer.bytes());
}


[[nodiscard]] std::string malformedInMiddle()
	// Returns {"a": 1, "b": "xyz", "c": 2} with a length of "b" that exceeds the document.
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	writer.appendInt32("a", 1);
	writer.appendString("b", "xyz");
	writer.appendInt32("c", 2);
	writer.endDocument(start);
	std::string bytes = written(writer.bytes());
	const std::size_t length = bytes.find(std::string_view("b\0", 2)) + 2;
	bytes.replace(length, Poco::BSON::Impl::INT32_SIZE, "\x7f\x7f\x7f\x7f");
	return bytes;
}


} // namespace


ExtractTest::ExtractTest(const std::string& name): CppUnit::TestCase(name)
{
}


ExtractTest::~ExtractTest() = default;


void ExtractTest::setUp()
{
}


void ExtractTest::tearDown()
{
}


void ExtractTest::testScalarTargets()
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
	const std::string source = documentOf(R"({"b": true, "i": 7, "l": ?, "d": 2.5, "s": "text", "t": ?, "u": ?, "o": ?,
		"bin": ?, "dec": ?, "re": ?, "js": ?, "ts": ?, "min": ?, "max": ?, "doc": {"x": 1}, "arr": [1, 2], "n": null})"_bson(
		static_cast<Poco::Int64>(1) << 40, timestamp, uuid, objectId, binary, decimal, regex, code, bsonTimestamp, MinKey(), MaxKey()));
	const DocumentView view = viewOf(source);

	bool b = false;
	int i = 0;
	unsigned char small = 0;
	Poco::Int64 l = 0;
	long long wide = 0;
	Poco::UInt64 unsignedWide = 0;
	double d = 0;
	float f = 0;
	std::string s;
	std::string_view sv;
	Poco::Timestamp t(0);
	Poco::DateTime dt;
	std::chrono::system_clock::time_point tp;
	Poco::UUID u;
	ObjectId o("000000000000000000000000");
	Binary bin;
	Decimal128 dec;
	RegularExpression re;
	JavaScriptCode js;
	BSONTimestamp ts;
	MinKey min;
	MaxKey max;
	DocumentView document = view;
	ArrayView array(view);
	ElementView element = view.find("b").value();

	extract(view, R"({"b": ?, "i": ?, "l": ?, "d": ?, "s": ?, "t": ?, "u": ?, "o": ?, "bin": ?, "dec": ?, "re": ?, "js": ?, "ts": ?,
		"min": ?, "max": ?, "doc": ?, "arr": ?, "n": ?, ?, ?, ?, ?, ?, ?, ?})"_bson(b, i, l, d, s, t, u, o, bin, dec, re, js, ts, min, max,
		document, array, element, member("i", small), member("l", wide), member("l", unsignedWide), member("d", f), member("s", sv),
		member("t", dt), member("t", tp)));

	assertTrue(b);
	assertEqual(7, i);
	assertEqual(7, small);
	assertEqual(static_cast<Poco::Int64>(1) << 40, l);
	assertEqual(static_cast<Poco::Int64>(1) << 40, wide);
	assertEqual(static_cast<Poco::UInt64>(1) << 40, unsignedWide);
	assertEqual(2.5, d);
	assertEqual(2.5F, f);
	assertEqual("text"s, s);
	assertEqual("text"s, std::string(sv));
	assertTrue(t == timestamp);
	assertTrue(dt.timestamp() == timestamp);
	assertEqual(timestamp.epochMicroseconds(), std::chrono::duration_cast<std::chrono::microseconds>(tp.time_since_epoch()).count());
	assertTrue(u == uuid);
	assertTrue(o == objectId);
	assertEqual(static_cast<int>(Binary::SUBTYPE_USER_DEFINED), bin.subtype());
	assertEqual("abc"s, bin.toRawString());
	assertTrue(dec == decimal);
	assertEqual("^a"s, re.getPattern());
	assertEqual("im"s, re.getOptions());
	assertEqual("f()"s, js.getCode());
	assertTrue(ts.ts == bsonTimestamp.ts);
	assertEqual(7, ts.inc);
	assertEqual(1, document.get<Poco::Int32>("x"));
	assertEqual(2, array.get<Poco::Int32>(1));
	assertTrue(element.type() == ElementType::NULL_VALUE);
	assertEqual("n"s, std::string(element.name()));
}


void ExtractTest::testIntegerTargets()
{
	const std::string source = documentOf(R"({"i": 300, "l": ?, "n": -1, "d": 3.7, "whole": 4.0, "b": true})"_bson(static_cast<Poco::Int64>(1) << 40));
	const DocumentView view = viewOf(source);

	Poco::Int64 l = 0;
	extract(view, R"({"i": ?})"_bson(l));
	assertEqual(300, l);

	int i = 5;
	assertEqual("BSON element d of type 0x01 is not an integer"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"d": ?})"_bson(i)); }));
	assertEqual(5, i);
	assertEqual("BSON element whole of type 0x01 is not an integer"s,
		thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"whole": ?})"_bson(i)); }));
	assertEqual("BSON element b of type 0x08 is not an integer"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"b": ?})"_bson(i)); }));

	unsigned char small = 0;
	Poco::Int32 narrow = 0;
	unsigned positive = 0;
	assertTrue(throws<Poco::RangeException>([&] { extract(view, R"({"i": ?})"_bson(small)); }));
	assertTrue(throws<Poco::RangeException>([&] { extract(view, R"({"l": ?})"_bson(narrow)); }));
	assertTrue(throws<Poco::RangeException>([&] { extract(view, R"({"n": ?})"_bson(positive)); }));
	assertEqual("BSON element l value 1099511627776 is outside the range of the requested type"s,
		thrownMessage<Poco::RangeException>([&] { extract(view, R"({"l": ?})"_bson(narrow)); }));
	assertEqual(0, small);
	assertEqual(0, narrow);
	assertEqual(0, positive);
}


void ExtractTest::testFloatingPointTargets()
{
	constexpr Poco::Int64 EXACT = static_cast<Poco::Int64>(1) << 53;
	const std::string source = documentOf(R"({"i": 7, "exact": ?, "inexact": ?, "large": 1e39, "fine": 16777217, "s": "1.5"})"_bson(
		EXACT, EXACT + 1));
	const DocumentView view = viewOf(source);

	double d = 0;
	double e = 0;
	float f = 0;
	extract(view, R"({"i": ?, "exact": ?, ?})"_bson(d, e, member("i", f)));
	assertEqual(7.0, d);
	assertEqual(static_cast<double>(EXACT), e);
	assertEqual(7.0F, f);

	assertEqual("BSON element inexact value 9007199254740993 would lose precision in the requested floating-point type"s,
		thrownMessage<Poco::RangeException>([&] { extract(view, R"({"inexact": ?})"_bson(d)); }));
	assertTrue(throws<Poco::RangeException>([&] { extract(view, R"({"large": ?})"_bson(f)); }));
	assertTrue(throws<Poco::RangeException>([&] { extract(view, R"({"fine": ?})"_bson(f)); }));
	assertEqual("BSON element s of type 0x02 is not a number"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"s": ?})"_bson(d)); }));
	assertEqual(7.0, d);
	assertEqual(7.0F, f);
}


void ExtractTest::testByteContainers()
{
	const std::vector<unsigned char> bytes{1, 2, 3};
	const Poco::UUID uuid("6ba7b810-9dad-11d1-80b4-00c04fd430c8");
	const std::string source = documentOf(R"({"bin": ?, "empty": ?, "uuid": ?, "s": "abc"})"_bson(bytes, std::vector<unsigned char>(), uuid));
	const DocumentView view = viewOf(source);

	std::vector<unsigned char> data{9, 9, 9, 9};
	std::vector<std::byte> byteData;
	Poco::Buffer<unsigned char> buffer(0);
	std::vector<unsigned char> empty{1};
	extract(view, R"({"bin": ?, ?, ?, "empty": ?})"_bson(data, member("bin", byteData), member("bin", buffer), empty));
	assertTrue(data == bytes);
	assertEqual(3, byteData.size());
	assertTrue(byteData[2] == std::byte{3});
	assertEqual(3, buffer.size());
	assertEqual(2, buffer[1]);
	assertTrue(empty.empty());

	assertEqual("BSON element uuid of type 0x05 is not binary data of the generic subtype"s,
		thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"uuid": ?})"_bson(data)); }));
	assertEqual("BSON element s of type 0x02 is not binary data"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"s": ?})"_bson(data)); }));
	assertTrue(data == bytes);

	Binary binary;
	extract(view, R"({"uuid": ?})"_bson(binary));
	assertEqual(static_cast<int>(Binary::SUBTYPE_UUID), binary.subtype());
}


void ExtractTest::testTimePoints()
{
	using Seconds = std::chrono::sys_time<std::chrono::seconds>;
	using Milliseconds = std::chrono::sys_time<std::chrono::milliseconds>;
	using Sevenths = std::chrono::time_point<std::chrono::system_clock, std::chrono::duration<Poco::Int64, std::ratio<1, 7>>>;

	Seconds seconds;
	Milliseconds milliseconds;
	Sevenths sevenths;
	const std::string positive = dateTimeDocument(1999);
	extract(viewOf(positive), R"({"t": ?, ?, ?})"_bson(seconds, member("t", milliseconds), member("t", sevenths)));
	assertEqual(1, seconds.time_since_epoch().count());
	assertEqual(1999, milliseconds.time_since_epoch().count());
	assertEqual(13, sevenths.time_since_epoch().count());

	const std::string negative = dateTimeDocument(-1999);
	extract(viewOf(negative), R"({"t": ?, ?})"_bson(seconds, member("t", sevenths)));
	assertEqual(-1, seconds.time_since_epoch().count());
	assertEqual(-13, sevenths.time_since_epoch().count());

	const std::string lowest = dateTimeDocument(std::numeric_limits<Poco::Int64>::lowest());
	extract(viewOf(lowest), R"({"t": ?, ?})"_bson(milliseconds, member("t", seconds)));
	assertEqual(std::numeric_limits<Poco::Int64>::lowest(), milliseconds.time_since_epoch().count());
	assertEqual(std::numeric_limits<Poco::Int64>::lowest() / 1000, seconds.time_since_epoch().count());

	Poco::Timestamp timestamp(0);
	extract(viewOf(lowest), R"({"t": ?})"_bson(timestamp));
	assertEqual(Poco::BSON::Impl::MIN_DATE_TIME, timestamp.epochMicroseconds());

	const std::string source = documentOf(R"({"s": "x"})"_bson);
	assertEqual("BSON element s of type 0x02 is not a datetime"s,
		thrownMessage<Poco::BadCastException>([&] { extract(viewOf(source), R"({"s": ?})"_bson(seconds)); }));
}


void ExtractTest::testTimePointOutOfRangeThrows()
{
	using Nanoseconds = std::chrono::time_point<std::chrono::system_clock, std::chrono::duration<Poco::Int64, std::nano>>;
	using NarrowSeconds = std::chrono::time_point<std::chrono::system_clock, std::chrono::duration<Poco::Int32>>;
	using UnsignedSeconds = std::chrono::time_point<std::chrono::system_clock, std::chrono::duration<Poco::UInt32>>;

	constexpr Poco::Int64 LARGEST_NANOSECONDS = std::numeric_limits<Poco::Int64>::max() / 1000000;
	Nanoseconds nanoseconds;
	const std::string largest = dateTimeDocument(LARGEST_NANOSECONDS);
	extract(viewOf(largest), R"({"t": ?})"_bson(nanoseconds));
	assertEqual(LARGEST_NANOSECONDS * 1000000, nanoseconds.time_since_epoch().count());

	const std::string above = dateTimeDocument(LARGEST_NANOSECONDS + 1);
	assertEqual("BSON element t value 9223372036855 is outside the range of the requested type"s,
		thrownMessage<Poco::RangeException>([&] { extract(viewOf(above), R"({"t": ?})"_bson(nanoseconds)); }));
	const std::string below = dateTimeDocument(-LARGEST_NANOSECONDS - 1);
	assertTrue(throws<Poco::RangeException>([&] { extract(viewOf(below), R"({"t": ?})"_bson(nanoseconds)); }));
	assertEqual(LARGEST_NANOSECONDS * 1000000, nanoseconds.time_since_epoch().count());

	constexpr Poco::Int64 LARGEST_SECONDS = std::numeric_limits<Poco::Int32>::max();
	NarrowSeconds narrow;
	const std::string fits = dateTimeDocument(LARGEST_SECONDS * 1000 + 999);
	extract(viewOf(fits), R"({"t": ?})"_bson(narrow));
	assertEqual(std::numeric_limits<Poco::Int32>::max(), narrow.time_since_epoch().count());
	const std::string tooLarge = dateTimeDocument((LARGEST_SECONDS + 1) * 1000);
	assertTrue(throws<Poco::RangeException>([&] { extract(viewOf(tooLarge), R"({"t": ?})"_bson(narrow)); }));

	UnsignedSeconds unsignedSeconds;
	const std::string negative = dateTimeDocument(-1000);
	assertTrue(throws<Poco::RangeException>([&] { extract(viewOf(negative), R"({"t": ?})"_bson(unsignedSeconds)); }));
}


void ExtractTest::testMissingMembers()
{
	const std::string source = documentOf(R"({"a": 1})"_bson);
	int a = 0;
	int b = 0;
	assertEqual("BSON document has no element b"s, thrownMessage<Poco::NotFoundException>([&] { extract(viewOf(source), R"({"a": ?, "b": ?})"_bson(a, b)); }));
	assertEqual(1, a);

	const std::string name = "c";
	assertEqual("BSON document has no element c"s, thrownMessage<Poco::NotFoundException>([&] { extract(viewOf(source), R"({?})"_bson(member(name, b))); }));

	std::optional<int> optional = 5;
	extract(viewOf(source), R"({"b": ?})"_bson(optional));
	assertFalse(optional.has_value());

	extract(viewOf(documentOf(R"({})"_bson)), R"({})"_bson);
	extract(viewOf(source), R"({})"_bson);
}


void ExtractTest::testNullMembers()
{
	const std::string source = documentOf(R"({"n": null})"_bson);
	const DocumentView view = viewOf(source);

	int i = 3;
	std::string s = "s";
	DocumentView document = view;
	std::vector<int> values;
	assertEqual("BSON element n of type 0x0A is not an integer"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"n": ?})"_bson(i)); }));
	assertTrue(throws<Poco::BadCastException>([&] { extract(view, R"({"n": ?})"_bson(s)); }));
	assertTrue(throws<Poco::BadCastException>([&] { extract(view, R"({"n": ?})"_bson(document)); }));
	assertTrue(throws<Poco::BadCastException>([&] { extract(view, R"({"n": ?})"_bson(values)); }));
	assertEqual(3, i);

	std::optional<int> optional = 4;
	std::optional<std::vector<int>> optionalValues = std::vector<int>{1};
	extract(view, R"({"n": ?, ?})"_bson(optional, member("n", optionalValues)));
	assertFalse(optional.has_value());
	assertFalse(optionalValues.has_value());
}


void ExtractTest::testWrongTypeMembers()
{
	const std::string source = documentOf(R"({"s": "text", "i": 1, "d": {"x": 1}, "a": [1]})"_bson);
	const DocumentView view = viewOf(source);

	bool b = false;
	std::string s;
	Poco::UUID uuid;
	ArrayView array(view);
	DocumentView document = view;
	assertEqual("BSON element s of type 0x02 is not a boolean"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"s": ?})"_bson(b)); }));
	assertEqual("BSON element i of type 0x10 is not a string"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"i": ?})"_bson(s)); }));
	assertTrue(throws<Poco::BadCastException>([&] { extract(view, R"({"s": ?})"_bson(uuid)); }));
	assertEqual("BSON element d of type 0x03 is not an array"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"d": ?})"_bson(array)); }));

	extract(view, R"({"a": ?})"_bson(document));
	assertEqual(1, ArrayView(document).get<Poco::Int32>(0));

	std::optional<int> optional = 2;
	assertTrue(throws<Poco::BadCastException>([&] { extract(view, R"({"s": ?})"_bson(optional)); }));
	assertEqual(2, optional.value());
}


void ExtractTest::testOptionalTargets()
{
	const std::string source = documentOf(R"({"i": 1, "v": [1, 2], "bin": ?, "d": {"x": 1}, "item": {"id": 3, "name": "c"}})"_bson(
		std::vector<unsigned char>{7}));
	const DocumentView view = viewOf(source);

	std::optional<int> i;
	std::optional<std::vector<int>> values;
	std::optional<std::vector<unsigned char>> bytes;
	std::optional<DocumentView> document;
	std::optional<Item> item;
	std::optional<std::string> absent = "set";
	extract(view, R"({"i": ?, "v": ?, "bin": ?, "d": ?, "item": ?, "x": ?})"_bson(i, values, bytes, document, item, absent));
	assertEqual(1, i.value());
	assertTrue(values.value() == std::vector<int>({1, 2}));
	assertTrue(bytes.value() == std::vector<unsigned char>({7}));
	assertEqual(1, document.value().get<Poco::Int32>("x"));
	assertTrue(item.value() == Item({3, "c", std::nullopt}));
	assertFalse(absent.has_value());

	extract(viewOf(documentOf(R"({"i": null})"_bson)), R"({"i": ?})"_bson(i));
	assertFalse(i.has_value());
}


void ExtractTest::testGroups()
{
	const std::string source = documentOf(R"({"name": "n", "static": {"size": 10, "created": "today", "inner": {"deep": 4}}, "one": {"x": 5},
		"empty": {}, "l1": {"l2": {"l3": {"v": 6}}}})"_bson);
	const DocumentView view = viewOf(source);

	std::string name;
	int size = 0;
	std::string created;
	int deep = 0;
	int x = 0;
	int v = 0;
	extract(view, R"({"name": ?, "static": {"size": ?, "created": ?, "inner": {"deep": ?}}, "one": {"x": ?}, "empty": {},
		"l1": {"l2": {"l3": {"v": ?}}}})"_bson(name, size, created, deep, x, v));
	assertEqual("n"s, name);
	assertEqual(10, size);
	assertEqual("today"s, created);
	assertEqual(4, deep);
	assertEqual(5, x);
	assertEqual(6, v);

	extract(view, R"({"static": {}, "l1": {"l2": {"l3": {}}}})"_bson);
	assertEqual("BSON document has no element missing"s,
		thrownMessage<Poco::NotFoundException>([&] { extract(view, R"({"static": {"inner": {"missing": ?}}})"_bson(x)); }));
	assertEqual("BSON document has no element l4"s,
		thrownMessage<Poco::NotFoundException>([&] { extract(view, R"({"l1": {"l2": {"l3": {"l4": {}}}}})"_bson); }));
}


void ExtractTest::testGroupsNotDocuments()
{
	const std::string source = documentOf(R"({"n": null, "i": 1, "a": [1]})"_bson);
	const DocumentView view = viewOf(source);

	int x = 0;
	assertEqual("BSON document has no element g"s, thrownMessage<Poco::NotFoundException>([&] { extract(view, R"({"g": {"x": ?}})"_bson(x)); }));
	assertEqual("BSON document has no element g"s, thrownMessage<Poco::NotFoundException>([&] { extract(view, R"({"g": {}})"_bson); }));
	assertEqual("BSON element n of type 0x0A is not a document"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"n": {"x": ?}})"_bson(x)); }));
	assertEqual("BSON element i of type 0x10 is not a document"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"i": {}})"_bson); }));
	assertEqual("BSON element a of type 0x04 is not a document"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"a": {"0": ?}})"_bson(x)); }));

	const std::string outer = documentOf(R"({"g": ?})"_bson(viewOf(source)));
	assertEqual("BSON document has no element m"s,
		thrownMessage<Poco::NotFoundException>([&] { extract(viewOf(outer), R"({"g": {"m": {"x": ?}}})"_bson(x)); }));
	assertEqual("BSON element n of type 0x0A is not a document"s,
		thrownMessage<Poco::BadCastException>([&] { extract(viewOf(outer), R"({"g": {"n": {"x": ?}}})"_bson(x)); }));
	assertEqual("BSON element i of type 0x10 is not a document"s, thrownMessage<Poco::BadCastException>([&] { extract(viewOf(outer), R"({"g": {"i": {}}})"_bson); }));
	assertEqual(0, x);
}


void ExtractTest::testOptionalGroup()
{
	std::optional<int> size = 1;
	std::optional<std::string> label = "label";
	const auto pattern = R"({"static": {"size": ?, "label": ?}})"_bson(size, label);

	extract(viewOf(documentOf(R"({"static": {"size": 10}})"_bson)), pattern);
	assertEqual(10, size.value());
	assertFalse(label.has_value());

	label = "label";
	extract(viewOf(documentOf(R"({"static": null})"_bson)), pattern);
	assertFalse(size.has_value());
	assertFalse(label.has_value());

	size = 2;
	label = "label";
	extract(viewOf(documentOf(R"({})"_bson)), pattern);
	assertFalse(size.has_value());
	assertFalse(label.has_value());

	std::optional<int> x = 3;
	extract(viewOf(documentOf(R"({})"_bson)), R"({"g": {?}})"_bson(member("x", x)));
	assertFalse(x.has_value());
	x = 4;
	extract(viewOf(documentOf(R"({"g": null})"_bson)), R"({"g": {?}})"_bson(member("x", x)));
	assertFalse(x.has_value());

	// A group without targets does not make its parent required.
	x = 5;
	extract(viewOf(documentOf(R"({})"_bson)), R"({"g": {"x": ?, "e": {}}})"_bson(x));
	assertFalse(x.has_value());
	assertEqual("BSON document has no element e"s,
		thrownMessage<Poco::NotFoundException>([&] { extract(viewOf(documentOf(R"({"g": {"x": 6}})"_bson)), R"({"g": {"x": ?, "e": {}}})"_bson(x)); }));
	extract(viewOf(documentOf(R"({"g": {"x": 7, "e": {}}})"_bson)), R"({"g": {"x": ?, "e": {}}})"_bson(x));
	assertEqual(7, x.value());
}


void ExtractTest::testOptionalGroupNotDocument()
{
	std::optional<int> size = 1;
	assertEqual("BSON element static of type 0x10 is not a document"s,
		thrownMessage<Poco::BadCastException>([&] { extract(viewOf(documentOf(R"({"static": 1})"_bson)), R"({"static": {"size": ?}})"_bson(size)); }));
	assertEqual(1, size.value());
	assertEqual("BSON element static of type 0x04 is not a document"s,
		thrownMessage<Poco::BadCastException>([&] { extract(viewOf(documentOf(R"({"static": []})"_bson)), R"({"static": {"size": ?}})"_bson(size)); }));
	assertEqual(1, size.value());
}


void ExtractTest::testOptionalGroupLevels()
{
	std::optional<int> c = 1;
	std::optional<int> d = 2;
	std::optional<int> e = 3;
	const auto pattern = R"({"a": {"b": {"c": ?, "x": {"e": ?}}, "d": ?}})"_bson(c, e, d);

	extract(viewOf(documentOf(R"({"a": {"d": 4, "b": {"c": 5, "x": null}}})"_bson)), pattern);
	assertEqual(5, c.value());
	assertEqual(4, d.value());
	assertFalse(e.has_value());

	e = 6;
	extract(viewOf(documentOf(R"({"a": {"d": 7, "b": null}})"_bson)), pattern);
	assertFalse(c.has_value());
	assertEqual(7, d.value());
	assertFalse(e.has_value());

	c = 8;
	e = 9;
	extract(viewOf(documentOf(R"({})"_bson)), pattern);
	assertFalse(c.has_value());
	assertFalse(d.has_value());
	assertFalse(e.has_value());

	assertEqual("BSON element b of type 0x02 is not a document"s,
		thrownMessage<Poco::BadCastException>([&] { extract(viewOf(documentOf(R"({"a": {"b": "s"}})"_bson)), pattern); }));
}


void ExtractTest::testRequiredGroupsWithOptionalTargets()
{
	std::optional<int> x = 1;
	int y = 2;
	assertEqual("BSON document has no element g"s,
		thrownMessage<Poco::NotFoundException>([&] { extract(viewOf(documentOf(R"({})"_bson)), R"({"g": {"x": ?, "y": ?}})"_bson(x, y)); }));
	assertEqual("BSON element g of type 0x0A is not a document"s,
		thrownMessage<Poco::BadCastException>([&] { extract(viewOf(documentOf(R"({"g": null})"_bson)), R"({"g": {"x": ?, "y": ?}})"_bson(x, y)); }));
	assertEqual("BSON document has no element g"s,
		thrownMessage<Poco::NotFoundException>([&] { extract(viewOf(documentOf(R"({})"_bson)), R"({"g": {"e": {}}})"_bson); }));
	assertEqual(1, x.value());
	assertEqual(2, y);
}


void ExtractTest::testManyTargets()
{
	std::array<std::string, MANY_MEMBERS_COUNT> names;
	for (std::size_t index = 0; index < MANY_MEMBERS_COUNT; ++index)
		names[index] = "m" + std::to_string(index);
	const std::string source = documentOf(R"({"g": ?})"_bson([&names](SubDocument& group)
	{
		for (std::size_t index = 0; index < MANY_MEMBERS_COUNT; ++index)
			group.add(names[index], static_cast<int>(index));
		group.add("m0", -1);
	}));

	std::array<int, MANY_MEMBERS_COUNT> values{};
	std::optional<int> absent = 1;
	int duplicate = 1;
	[&]<std::size_t... I>(std::index_sequence<I...>)
	{
		extract(viewOf(source), MANY_MEMBERS(values[I]..., absent, member("m0", duplicate)));
	}(std::make_index_sequence<MANY_MEMBERS_COUNT>());
	for (std::size_t index = 0; index < MANY_MEMBERS_COUNT; ++index)
		assertEqual(static_cast<int>(index), values[index]);
	assertFalse(absent.has_value());
	assertEqual(0, duplicate);

	int required = 0;
	const auto extractWithRequired = [&]<std::size_t... I>(std::index_sequence<I...>)
	{
		extract(viewOf(source), MANY_MEMBERS(values[I]..., required, member("m0", duplicate)));
	};
	assertEqual("BSON document has no element absent"s,
		thrownMessage<Poco::NotFoundException>([&] { extractWithRequired(std::make_index_sequence<MANY_MEMBERS_COUNT>()); }));
}


void ExtractTest::testManyTargetsInOnePass()
{
	std::array<std::string, MANY_MEMBERS_COUNT> names;
	Writer writer;
	const std::size_t start = writer.beginDocument();
	for (std::size_t index = 0; index < MANY_MEMBERS_COUNT; ++index)
	{
		names[index] = "m" + std::to_string(index);
		writer.appendInt32(names[index], static_cast<Poco::Int32>(index + 1));
	}
	writer.appendString("bad", "xyz");
	writer.endDocument(start);
	std::string group = written(writer.bytes());
	const std::size_t length = group.find(std::string_view("bad\0", 4)) + 4;
	group.replace(length, Poco::BSON::Impl::INT32_SIZE, "\x7f\x7f\x7f\x7f");
	const std::string source = wrapped(group, "g");

	// The member of the last target would follow the malformed one: no target is filled.
	std::array<int, MANY_MEMBERS_COUNT> values{};
	std::optional<int> absent;
	int duplicate = 0;
	const auto extractWithAbsent = [&]<std::size_t... I>(std::index_sequence<I...>)
	{
		extract(viewOf(source), MANY_MEMBERS(values[I]..., absent, member("m0", duplicate)));
	};
	assertTrue(throws<Poco::DataFormatException>([&] { extractWithAbsent(std::make_index_sequence<MANY_MEMBERS_COUNT>()); }));
	for (const int value: values)
		assertEqual(0, value);
	assertEqual(0, duplicate);
}


void ExtractTest::testPatternReused()
{
	int a = 0;
	int b = 0;
	const auto pattern = R"({"s": {"a": ?, "b": ?}})"_bson(a, b);

	{
		// On the heap, so that a member found in it is not readable after it is gone.
		const std::string first = documentOf(R"({"s": {"a": 3, "b": 3}, "padding": ?})"_bson(std::string(1000, 'x')));
		extract(viewOf(first), pattern);
		assertEqual(3, a);
	}
	const std::string second = documentOf(R"({"s": {"a": 4, "b": 4}})"_bson);
	extract(viewOf(second), pattern);
	assertEqual(4, a);
	assertEqual(4, b);

	const std::string wrongType = documentOf(R"({"s": {"a": 5, "b": "text"}})"_bson);
	assertTrue(throws<Poco::BadCastException>([&] { extract(viewOf(wrongType), pattern); }));
	assertEqual(5, a);
	extract(viewOf(second), pattern);
	assertEqual(4, a);
	assertEqual(4, b);
}


void ExtractTest::testVectors()
{
	const std::string source = documentOf(R"({"i": [1, 2, 3], "s": ["a", "b"], "d": [{"x": 1}, {"x": 2}], "bin": [?, ?],
		"b": [true, false], "items": [{"id": 1, "name": "a"}, {"id": 2, "name": "b", "tag": "t"}], "mixed": [1, "x"], "empty": [],
		"doc": {"0": 1}})"_bson(std::vector<unsigned char>{1}, std::vector<unsigned char>{2, 3}));
	const DocumentView view = viewOf(source);

	std::vector<int> integers{9, 9, 9, 9};
	std::vector<std::string> strings;
	std::vector<DocumentView> documents;
	std::vector<ElementView> elements;
	std::vector<std::vector<unsigned char>> binaries;
	std::vector<bool> flags;
	std::vector<Item> items;
	std::vector<int> empty{1};
	extract(view, R"({"i": ?, "s": ?, "d": ?, "mixed": ?, "bin": ?, "b": ?, "items": ?, "empty": ?})"_bson(integers, strings, documents,
		elements, binaries, flags, items, empty));
	assertTrue(integers == std::vector<int>({1, 2, 3}));
	assertTrue(strings == std::vector<std::string>({"a", "b"}));
	assertEqual(2, documents.size());
	assertEqual(2, documents[1].get<Poco::Int32>("x"));
	assertEqual(2, elements.size());
	assertTrue(elements[1].type() == ElementType::STRING);
	assertTrue(binaries == std::vector<std::vector<unsigned char>>({{1}, {2, 3}}));
	assertTrue(flags == std::vector<bool>({true, false}));
	assertTrue(items == std::vector<Item>({{1, "a", std::nullopt}, {2, "b", "t"}}));
	assertTrue(empty.empty());

	assertEqual("BSON element 1 of type 0x02 is not an integer"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"mixed": ?})"_bson(integers)); }));
	assertEqual("BSON element doc of type 0x03 is not an array"s, thrownMessage<Poco::BadCastException>([&] { extract(view, R"({"doc": ?})"_bson(integers)); }));
}


void ExtractTest::testFields()
{
	const std::string source = documentOf(R"({"id": 1, "name": "a", "tag": "t", "other": true})"_bson);
	Item item;
	extract(viewOf(source), item);
	assertTrue(item == Item({1, "a", "t"}));

	const std::string untagged = documentOf(R"({"name": "b", "id": 2})"_bson);
	extract(viewOf(untagged), item);
	assertTrue(item == Item({2, "b", std::nullopt}));

	const std::string nested = documentOf(R"({"item": ?, "n": 1})"_bson(viewOf(source)));
	Item nestedItem;
	extract(viewOf(nested), R"({"item": ?})"_bson(nestedItem));
	assertTrue(nestedItem == Item({1, "a", "t"}));
	assertEqual("BSON element n of type 0x10 is not a document"s, thrownMessage<Poco::BadCastException>([&] { extract(viewOf(nested), R"({"n": ?})"_bson(nestedItem)); }));

	const std::string nameless = documentOf(R"({"id": 3})"_bson);
	assertEqual("BSON document has no element name"s, thrownMessage<Poco::NotFoundException>([&] { extract(viewOf(nameless), item); }));
	assertEqual(3, item.id);
}


void ExtractTest::testRecursiveFields()
{
	const Node tree{"root", 1, {{"a", std::nullopt, {}}, {"b", 2, {{"c", 3, {}}}}}};
	const std::string source = documentOf(R"({"tree": ?})"_bson(tree));

	Node copy;
	extract(viewOf(source), R"({"tree": ?})"_bson(copy));
	assertTrue(copy == tree);
}


void ExtractTest::testRoundTrip()
{
	const Record record{42, "record", {0, 1, 255}, 2.5, {{1, "a", std::nullopt}, {2, "b", "t"}},
		std::chrono::sys_time<std::chrono::milliseconds>(std::chrono::milliseconds(1700000000123)), true};

	const std::string members = documentOf(record);
	Record copy;
	extract(viewOf(members), copy);
	assertTrue(copy == record);

	const std::string nested = documentOf(R"({"r": ?})"_bson(record));
	Record nestedRecord;
	extract(viewOf(nested), R"({"r": ?})"_bson(nestedRecord));
	assertTrue(nestedRecord == record);

	Record unscored = record;
	unscored.score.reset();
	unscored.data.clear();
	extract(viewOf(documentOf(R"({"r": ?})"_bson(unscored))), R"({"r": ?})"_bson(nestedRecord));
	assertTrue(nestedRecord == unscored);
}


void ExtractTest::testMemberTargets()
{
	const std::string source = documentOf(R"({"a": 1, "b": 2, "g": {"c": 3}})"_bson);
	int first = 0;
	Poco::Int64 second = 0;
	std::optional<int> third;
	extract(viewOf(source), R"({"a": ?, "b": ?, ?})"_bson(first, third, member("a", second)));
	assertEqual(1, first);
	assertEqual(1, second);
	assertEqual(2, third.value());

	const std::string name = "c";
	int c = 0;
	std::optional<int> absent = 4;
	extract(viewOf(source), R"({"g": {?, ?}})"_bson(member(name, c), member("x", absent)));
	assertEqual(3, c);
	assertFalse(absent.has_value());

	std::string text;
	assertEqual("BSON element b of type 0x10 is not a string"s,
		thrownMessage<Poco::BadCastException>([&] { extract(viewOf(source), R"({?})"_bson(member("b", text))); }));

	int b = 0;
	auto named = member("b", b);
	const auto constNamed = member("a", first);
	first = 0;
	extract(viewOf(source), R"({?, ?})"_bson(named, constNamed));
	assertEqual(2, b);
	assertEqual(1, first);
}


void ExtractTest::testFirstMemberWins()
{
	const std::string source = documentOf([](SubDocument& members)
	{
		members.add("a", 1).add("a", "second").add("g", R"({"x": 2})"_bson).add("g", R"({"x": "y"})"_bson);
	});
	int a = 0;
	int b = 0;
	int x = 0;
	extract(viewOf(source), R"({"a": ?, ?, "g": {"x": ?}})"_bson(a, member("a", b), x));
	assertEqual(1, a);
	assertEqual(1, b);
	assertEqual(2, x);

	ElementView element = viewOf(source).find("a").value();
	const std::string groupFirst = documentOf([](SubDocument& members) { members.add("g", R"({"x": 3})"_bson).add("g", 4); });
	extract(viewOf(groupFirst), R"({"g": {"x": ?}, ?})"_bson(x, member("g", element)));
	assertEqual(3, x);
	assertTrue(element.type() == ElementType::DOCUMENT);

	const std::string integerFirst = documentOf([](SubDocument& members) { members.add("g", 4).add("g", R"({"x": 5})"_bson); });
	assertEqual("BSON element g of type 0x10 is not a document"s,
		thrownMessage<Poco::BadCastException>([&] { extract(viewOf(integerFirst), R"({?, "g": {"x": ?}})"_bson(member("g", element), x)); }));
	assertTrue(element.type() == ElementType::INT32);
	assertEqual(3, x);
}


void ExtractTest::testNestingDepth()
{
	// Levels are the documents and arrays nested in the document that extract() reads, as
	// DocumentView::parse() counts them: a chain of n nodes nests 2 * n - 1, and a member one more.
	const std::string levels511 = nodeChain(MAX_DEPTH / 2);
	const std::string levels512 = wrapped(levels511, "x");
	const std::string levels513 = nodeChain(MAX_DEPTH / 2 + 1);
	const std::string levels513InGroup = wrapped(levels512, "g");
	Poco::BSON::validate(viewOf(levels512));
	assertTrue(throws<Poco::DataFormatException>([&] { Poco::BSON::validate(viewOf(levels513)); }));

	Node node;
	extract(viewOf(levels511), node);
	assertEqual(MAX_DEPTH / 2, chainLength(node));
	extract(viewOf(levels512), R"({"x": ?})"_bson(node));
	std::vector<Node> chain;
	extract(viewOf(levels512), R"({"x": {"children": ?}})"_bson(chain));
	assertEqual(1, chain.size());

	assertEqual("BSON document nesting exceeds 512 levels"s, thrownMessage<Poco::DataFormatException>([&] { extract(viewOf(levels513), node); }));
	assertTrue(throws<Poco::DataFormatException>([&] { extract(viewOf(levels513InGroup), R"({"g": {"x": ?}})"_bson(node)); }));
	assertTrue(throws<Poco::DataFormatException>([&] { extract(viewOf(wrapped(levels513, "x")), R"({"x": ?})"_bson(node)); }));
	assertTrue(throws<Poco::DataFormatException>([&] { extract(viewOf(levels513), R"({"children": ?})"_bson(chain)); }));
}


void ExtractTest::testEarlyExit()
{
	const std::string bytes = malformedInMiddle();
	const DocumentView view = viewOf(bytes);

	int a = 0;
	int first = 0;
	extract(view, R"({"a": ?, ?})"_bson(a, member("a", first)));
	assertEqual(1, a);
	assertEqual(1, first);
	extract(view, R"({})"_bson);

	int c = 0;
	assertTrue(throws<Poco::DataFormatException>([&] { extract(view, R"({"c": ?})"_bson(c)); }));
	std::optional<int> absent;
	assertTrue(throws<Poco::DataFormatException>([&] { extract(view, R"({"a": ?, "x": ?})"_bson(a, absent)); }));
	assertEqual(0, c);

	Writer writer;
	const std::size_t start = writer.beginDocument();
	writer.appendDocument("g", view);
	writer.endDocument(start);
	const DocumentView outer(writer.bytes());
	extract(outer, R"({"g": {"a": ?}})"_bson(a));
	extract(outer, R"({"g": {}})"_bson);
	assertTrue(throws<Poco::DataFormatException>([&] { extract(outer, R"({"g": {"c": ?}})"_bson(c)); }));
}


void ExtractTest::testTargetsBeforeExceptionKeepValues()
{
	const std::string source = documentOf(R"({"a": 1, "s": "text", "b": 2})"_bson);
	int a = 0;
	int s = 0;
	int b = 0;
	assertTrue(throws<Poco::BadCastException>([&] { extract(viewOf(source), R"({"a": ?, "s": ?, "b": ?})"_bson(a, s, b)); }));
	assertEqual(1, a);
	assertEqual(0, s);
	assertEqual(0, b);
}


void ExtractTest::testViewsReferToDocument()
{
	const std::string source = documentOf(R"({"s": "text", "d": {"x": 1}})"_bson);
	const std::span<const char> bytes(source);
	std::string_view text;
	DocumentView document = viewOf(source);
	extract(viewOf(source), R"({"s": ?, "d": ?})"_bson(text, document));
	const std::less<const char*> less;
	assertTrue(!less(text.data(), bytes.data()) && less(text.data(), bytes.data() + bytes.size()));
	assertTrue(!less(document.data(), bytes.data()) && less(document.data(), bytes.data() + bytes.size()));
}


CppUnit::Test* ExtractTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ExtractTest");

	CppUnit_addTest(pSuite, ExtractTest, testScalarTargets);
	CppUnit_addTest(pSuite, ExtractTest, testIntegerTargets);
	CppUnit_addTest(pSuite, ExtractTest, testFloatingPointTargets);
	CppUnit_addTest(pSuite, ExtractTest, testByteContainers);
	CppUnit_addTest(pSuite, ExtractTest, testTimePoints);
	CppUnit_addTest(pSuite, ExtractTest, testTimePointOutOfRangeThrows);
	CppUnit_addTest(pSuite, ExtractTest, testMissingMembers);
	CppUnit_addTest(pSuite, ExtractTest, testNullMembers);
	CppUnit_addTest(pSuite, ExtractTest, testWrongTypeMembers);
	CppUnit_addTest(pSuite, ExtractTest, testOptionalTargets);
	CppUnit_addTest(pSuite, ExtractTest, testGroups);
	CppUnit_addTest(pSuite, ExtractTest, testGroupsNotDocuments);
	CppUnit_addTest(pSuite, ExtractTest, testOptionalGroup);
	CppUnit_addTest(pSuite, ExtractTest, testOptionalGroupNotDocument);
	CppUnit_addTest(pSuite, ExtractTest, testOptionalGroupLevels);
	CppUnit_addTest(pSuite, ExtractTest, testRequiredGroupsWithOptionalTargets);
	CppUnit_addTest(pSuite, ExtractTest, testManyTargets);
	CppUnit_addTest(pSuite, ExtractTest, testManyTargetsInOnePass);
	CppUnit_addTest(pSuite, ExtractTest, testPatternReused);
	CppUnit_addTest(pSuite, ExtractTest, testVectors);
	CppUnit_addTest(pSuite, ExtractTest, testFields);
	CppUnit_addTest(pSuite, ExtractTest, testRecursiveFields);
	CppUnit_addTest(pSuite, ExtractTest, testRoundTrip);
	CppUnit_addTest(pSuite, ExtractTest, testMemberTargets);
	CppUnit_addTest(pSuite, ExtractTest, testFirstMemberWins);
	CppUnit_addTest(pSuite, ExtractTest, testNestingDepth);
	CppUnit_addTest(pSuite, ExtractTest, testEarlyExit);
	CppUnit_addTest(pSuite, ExtractTest, testTargetsBeforeExceptionKeepValues);
	CppUnit_addTest(pSuite, ExtractTest, testViewsReferToDocument);

	return pSuite;
}
