//
// BuilderTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "BuilderTest.h"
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
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/Literal.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/BSON/Validator.h"
#include "Poco/BSON/Value.h"
#include "Poco/BSON/WriteContext.h"
#include "Poco/BSON/Writer.h"
#include "Poco/Buffer.h"
#include "Poco/Bugcheck.h"
#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <array>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <optional>
#include <ranges>
#include <ratio>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>


using Poco::BSON::ArrayIndex;
using Poco::BSON::ArrayView;
using Poco::BSON::Binary;
using Poco::BSON::BSONTimestamp;
using Poco::BSON::Decimal128;
using Poco::BSON::DocumentView;
using Poco::BSON::ElementType;
using Poco::BSON::ElementView;
using Poco::BSON::IsArrayElement;
using Poco::BSON::IsDocumentSource;
using Poco::BSON::Impl::Access;
using Poco::BSON::Impl::Operation;
using Poco::BSON::Impl::fixedElementType;
using Poco::BSON::Impl::fixedValueSize;
using Poco::BSON::IsLazyValue;
using Poco::BSON::IsValue;
using Poco::BSON::JavaScriptCode;
using Poco::BSON::MAX_DEPTH;
using Poco::BSON::MaxKey;
using Poco::BSON::MinKey;
using Poco::BSON::ObjectId;
using Poco::BSON::RegularExpression;
using Poco::BSON::SubArray;
using Poco::BSON::SubDocument;
using Poco::BSON::ValueWriter;
using Poco::BSON::Writer;
using Poco::BSON::writeDocument;
using Poco::BSON::arrayOf;
using Poco::BSON::except;
using Poco::BSON::filtered;
using Poco::BSON::only;
using Poco::BSON::validate;
using Poco::BSON::when;
using namespace Poco::BSON::Literals;
using namespace std::string_literals;


namespace {


enum class Color
{
	RED,
	GREEN
};


enum class Plain
{
	A
};


struct Point
{
	int x;
	int y;
};


struct Item
{
	int id;
	std::string name;
	std::optional<std::string> tag;
};


struct Node
{
	std::string name;
	std::optional<int> weight;
	std::vector<Node> children;
};


struct Scores: std::vector<std::pair<std::string, int>>
{
};


struct Dynamic
{
	int value;
};


struct Probe
	// A value whose Converter<Probe>::write() misuses its ValueWriter as mode says.
{
	enum class Mode
	{
		NONE,
		TWO,
		REENTER,
		RETRY
	};

	Mode mode;
};


struct Chain
	// A value that Converter<Chain>::write() writes as links nested documents.
{
	int links;
};


struct Faulty
{
};


struct Both
{
	int a;
};


struct Twice
{
};


struct Reentrant
	// A value whose Converter<Reentrant>::write() adds a member to pReentryTarget first.
{
	int value;
};


SubDocument* pReentryTarget = nullptr;


struct Fragile
	// A value whose construction throws if fail is true. Not trivially copyable, so that
	// std::variant constructs it in place.
{
	explicit Fragile(bool fail)
	{
		if (fail)
			throw Poco::IOException("construction");
	}

	std::string text;
};


struct Segment
	// A range of itself, as std::filesystem::path is.
{
	[[nodiscard]] const Segment* begin() const noexcept
	{
		return this;
	}

	[[nodiscard]] const Segment* end() const noexcept
	{
		return this + 1;
	}
};


using CoarseTimePoint = std::chrono::time_point<std::chrono::system_clock, std::chrono::duration<Poco::Int64, std::ratio<1, 7>>>;


} // namespace


template <>
struct Poco::BSON::Converter<Color>
{
	[[nodiscard]] static std::string_view convert(const Color& color)
	{
		return color == Color::RED ? "red" : "green";
	}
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
struct Poco::BSON::Converter<Scores>
{
	[[nodiscard]] static int convert(const Scores& scores)
	{
		return static_cast<int>(scores.size());
	}
};


template <>
struct Poco::BSON::Converter<std::filesystem::path>
{
	[[nodiscard]] static std::string convert(const std::filesystem::path& path)
	{
		return path.generic_string();
	}
};


template <>
struct Poco::BSON::Converter<::Dynamic>
{
	static void write(ValueWriter& writer, const ::Dynamic& dynamic)
	{
		if (dynamic.value < 0)
			writer.write("negative");
		else
			writer.write(dynamic.value);
	}
};


template <>
struct Poco::BSON::Converter<Probe>
{
	static void write(ValueWriter& writer, const Probe& probe)
	{
		switch (probe.mode)
		{
		case Probe::Mode::NONE:
			break;
		case Probe::Mode::TWO:
			writer.write(1);
			writer.write(2);
			break;
		case Probe::Mode::REENTER:
			writer.write([&writer](SubDocument&) { writer.write(1); });
			break;
		case Probe::Mode::RETRY:
			try
			{
				writer.write([](SubDocument& document)
				{
					document.add("a", 1);
					throw Poco::IOException("first attempt");
				});
			}
			catch (Poco::IOException&)
			{
			}
			writer.write(2);
			break;
		default:
			poco_bugcheck();
		}
	}
};


template <>
struct Poco::BSON::Converter<Chain>
{
	static void write(ValueWriter& writer, const Chain& chain)
	{
		if (chain.links == 0)
			writer.write(1);
		else
			writer.write([&chain](SubDocument& document) { document.add("c", Chain{chain.links - 1}); });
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


template <>
struct Poco::BSON::Converter<Twice>
{
	[[nodiscard]] static int convert(const Twice&)
	{
		return 0;
	}

	static void write(ValueWriter& writer, const Twice&)
	{
		writer.write(0);
	}
};


template <>
struct Poco::BSON::Converter<Reentrant>
{
	static void write(ValueWriter& writer, const Reentrant& reentrant)
	{
		if (pReentryTarget != nullptr)
			pReentryTarget->add("z", 1);
		writer.write(reentrant.value);
	}
};


template <>
struct Poco::BSON::Converter<Fragile>
{
	[[nodiscard]] static int convert(const Fragile&)
	{
		return 0;
	}
};


template <>
struct Poco::BSON::Converter<Both>
{
	[[nodiscard]] static int convert(const Both& both)
	{
		return both.a;
	}
};


template <>
struct Poco::BSON::Fields<Both>
{
	static constexpr auto value = fields(field("a", &Both::a));
};


template <>
struct Poco::BSON::Converter<CoarseTimePoint>
{
	[[nodiscard]] static int convert(const CoarseTimePoint&)
	{
		return 0;
	}
};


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


namespace {


// Values that are not written.
static_assert(!IsValue<char>);
static_assert(!IsValue<wchar_t>);
static_assert(!IsValue<char8_t>);
static_assert(!IsValue<std::byte>);
static_assert(!IsValue<Plain>);
static_assert(!IsValue<int*>);
static_assert(!IsValue<long double>);
static_assert(!IsValue<std::chrono::time_point<std::chrono::system_clock, std::chrono::duration<double>>>);
static_assert(!IsValue<std::optional<std::optional<int>>>);
static_assert(!IsValue<std::list<unsigned char>>);
static_assert(!IsValue<std::vector<char>>);
static_assert(!IsValue<Segment>);
static_assert(!IsValue<Both>);
static_assert(!IsValue<Twice>);
static_assert(!IsValue<CoarseTimePoint>);
static_assert(!IsValue<decltype([](auto&) {})>);
static_assert(!IsValue<decltype([](SubDocument&, int) {})>);

// Members that are no array elements.
static_assert(IsValue<std::optional<int>> && !IsArrayElement<std::optional<int>>);
static_assert(IsValue<decltype(when(true, 1))> && !IsArrayElement<decltype(when(true, 1))>);
static_assert(!IsArrayElement<std::vector<std::optional<int>>>);
static_assert(!IsArrayElement<std::variant<int, std::optional<int>>>);

// Values of the other kinds.
static_assert(IsValue<unsigned char> && IsValue<signed char> && IsValue<Poco::UInt64>);
static_assert(IsValue<std::chrono::system_clock::time_point>);
static_assert(IsValue<std::vector<bool>>);
static_assert(IsValue<std::span<const std::byte>>);
static_assert(IsValue<Node>);
static_assert(IsValue<decltype([](SubArray&) {})>);
static_assert(IsLazyValue<decltype([] { return 1; })>);
static_assert(!IsLazyValue<decltype([] { return std::optional<int>(); })>);
static_assert(!IsLazyValue<decltype([] { return std::optional<DocumentView>(); })>);
static_assert(!IsLazyValue<decltype([] { return when(true, std::pair<std::string, int>()); })>);

// Sources of writeDocument() and extend().
static_assert(IsDocumentSource<std::map<std::string, int>&>);
static_assert(IsDocumentSource<Point>);
static_assert(IsDocumentSource<Item&>);
static_assert(!IsDocumentSource<int>);
static_assert(!IsDocumentSource<std::vector<int>&>);
static_assert(!IsDocumentSource<ArrayView&>);
static_assert(IsDocumentSource<std::pair<std::string, int>> && !IsValue<std::pair<std::string, int>>);
static_assert(IsDocumentSource<std::optional<DocumentView>&> && IsDocumentSource<decltype(when(true, std::declval<DocumentView>()))>);
static_assert(IsDocumentSource<decltype(when(true, std::pair<std::string, int>()))>);
static_assert(!IsValue<decltype(when(true, std::pair<std::string, int>()))>);
static_assert(IsDocumentSource<decltype(filtered(std::declval<const DocumentView&>(), except("a")))>);
static_assert(!IsDocumentSource<std::optional<std::optional<DocumentView>>> && !IsDocumentSource<std::optional<int>>);
static_assert(IsLazyValue<decltype([] { return std::map<std::string, int>(); })>);


template <typename... S>
[[nodiscard]] consteval bool exceptTakes()
	// Returns true if except() takes names of the types S.
{
	return requires (const S&... names) { except(names...); };
}

static_assert(exceptTakes<std::string, const char*>());
static_assert(!exceptTakes<std::string, int>());
static_assert(!exceptTakes<>());


template <typename... S>
[[nodiscard]] consteval bool onlyTakes()
	// Returns true if only() takes names of the types S.
{
	return requires (const S&... names) { only(names...); };
}

static_assert(onlyTakes<std::string, const char*>());
static_assert(!onlyTakes<std::string, int>());
static_assert(!onlyTakes<>());


template <typename R, typename P>
[[nodiscard]] consteval bool arrayOfTakes()
	// Returns true if arrayOf() takes a range R and a projection P.
{
	return requires (R& range, P projection) { arrayOf(range, projection); };
}

static_assert(arrayOfTakes<std::vector<Item>, int Item::*>());
static_assert(!arrayOfTakes<std::vector<Item>, int Point::*>());
static_assert(!arrayOfTakes<int, int Item::*>());


template <typename... F>
[[nodiscard]] consteval bool fieldsTakes()
	// Returns true if fields() takes a table of the types F.
{
	return requires (F... table) { Poco::BSON::fields(table...); };
}

static_assert(fieldsTakes<Poco::BSON::Field<Item, int>, Poco::BSON::Field<Item, std::string>>());
static_assert(!fieldsTakes<Poco::BSON::Field<Item, int>, int>());
static_assert(!fieldsTakes<>());


// Sizes and element types of values.
static_assert(fixedValueSize<short>() == 4 && fixedValueSize<unsigned>() == 8 && fixedValueSize<Poco::DateTime>() == 8);
static_assert(fixedValueSize<BSONTimestamp>() == 8 && fixedValueSize<Poco::UUID>() == 21 && fixedValueSize<std::monostate>() == 0);
static_assert(!fixedValueSize<std::string>().has_value() && !fixedValueSize<std::vector<unsigned char>>().has_value());
static_assert(fixedElementType<float>() == ElementType::DOUBLE && fixedElementType<std::vector<unsigned char>>() == ElementType::BINARY);
static_assert(fixedElementType<std::vector<int>>() == ElementType::ARRAY && fixedElementType<Item>() == ElementType::DOCUMENT);
static_assert(!fixedElementType<std::optional<int>>().has_value() && !fixedElementType<ElementView>().has_value() &&
	!fixedElementType<Point>().has_value());


template <typename T>
[[nodiscard]] std::pair<std::string, std::string> elementAndBody(T&& value)
	// Returns the bytes that writeValue() writes for value as the element "v", and those of
	// its element header and writeValueBody().
{
	Writer element;
	{
		Operation operation(element);
		Poco::BSON::Impl::WriteContext context = Poco::BSON::Impl::startContext(element);
		Poco::BSON::Impl::writeValue(context, "v", value);
	}
	Writer body;
	{
		Operation operation(body);
		constexpr std::optional<ElementType> TYPE = fixedElementType<T&>();
		Access::appendElementHeader(body, *TYPE, "v");
		Poco::BSON::Impl::WriteContext context = Poco::BSON::Impl::startContext(body);
		Poco::BSON::Impl::writeValueBody(context, value);
	}
	return {written(element.bytes()), written(body.bytes())};
}


[[nodiscard]] std::string nestedBytes(int depth)
	// Returns the bytes of {"n": {"n": ... {"v": 1}}} with depth nested documents, written
	// without a depth check.
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	std::vector<std::size_t> starts;
	starts.reserve(static_cast<std::size_t>(depth));
	for (int level = 0; level < depth; ++level)
		starts.push_back(writer.beginDocument("n"));
	writer.appendInt32("v", 1);
	for (const std::size_t offset: std::views::reverse(starts))
		writer.endDocument(offset);
	writer.endDocument(start);
	return written(writer.bytes());
}


[[nodiscard]] Node chainOfNodes(int count)
	// Returns count nodes, each the only child of the one before.
{
	Node node{"leaf", std::nullopt, {}};
	for (int index = 1; index < count; ++index)
	{
		std::vector<Node> children;
		children.push_back(std::move(node));
		node = Node{"node", std::nullopt, std::move(children)};
	}
	return node;
}


} // namespace


BuilderTest::BuilderTest(const std::string& name): CppUnit::TestCase(name)
{
}


BuilderTest::~BuilderTest() = default;


void BuilderTest::setUp()
{
}


void BuilderTest::tearDown()
{
}


void BuilderTest::testScalarValues()
{
	const Poco::Timestamp timestamp(1700000000123456);
	const Poco::DateTime dateTime(2024, 2, 29, 12, 30, 15, 250);
	const std::chrono::system_clock::time_point timePoint(std::chrono::microseconds(1700000000123999));
	const Poco::UUID uuid("6ba7b810-9dad-11d1-80b4-00c04fd430c8");
	const ObjectId objectId("0123456789abcdef01234567");
	const Binary binary("abc"s, Binary::SUBTYPE_USER_DEFINED);
	const Decimal128 decimal(1, 2);
	const RegularExpression regex("^a", "mi");
	JavaScriptCode code;
	code.setCode("f()");
	const BSONTimestamp bsonTimestamp{Poco::Timestamp(1700000000LL * Poco::Timestamp::resolution()), 7};
	const std::string text = "text";
	const char* pPointer = "pointer";
	std::string mutableText = "mutable";
	char* pMutable = mutableText.data();

	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.add("b", true).add("i", -7).add("l", static_cast<Poco::Int64>(std::numeric_limits<Poco::Int32>::max()) + 1).add("d", 2.5).add("f", 1.5F)
			.add("s", text).add("v", std::string_view("view")).add("c", pPointer).add("m", pMutable).add("a", "literal")
			.add("t", timestamp).add("dt", dateTime).add("tp", timePoint).add("u", uuid).add("n", nullptr).add("ms", std::monostate())
			.add("o", objectId).add("bin", binary).add("dec", decimal).add("re", regex).add("js", code).add("ts", bsonTimestamp)
			.add("min", MinKey()).add("max", MaxKey());
	});

	const std::string expected = document([&](Writer& writer)
	{
		writer.appendBool("b", true);
		writer.appendInt32("i", -7);
		writer.appendInt64("l", static_cast<Poco::Int64>(std::numeric_limits<Poco::Int32>::max()) + 1);
		writer.appendDouble("d", 2.5);
		writer.appendDouble("f", 1.5);
		writer.appendString("s", "text");
		writer.appendString("v", "view");
		writer.appendString("c", "pointer");
		writer.appendString("m", "mutable");
		writer.appendString("a", "literal");
		writer.appendDateTime("t", timestamp);
		writer.appendDateTime("dt", dateTime.timestamp());
		writer.appendDateTime("tp", Poco::Timestamp(1700000000123000));
		writer.appendUUID("u", uuid);
		writer.appendNull("n");
		writer.appendNull("ms");
		writer.appendObjectId("o", objectId);
		writer.appendBinary("bin", std::span<const unsigned char>(binary.buffer().begin(), binary.buffer().size()), Binary::SUBTYPE_USER_DEFINED);
		writer.appendDecimal128("dec", decimal);
		writer.appendRegularExpression("re", "^a", "im");
		writer.appendJavaScriptCode("js", "f()");
		writer.appendTimestamp("ts", bsonTimestamp);
		writer.appendMinKey("min");
		writer.appendMaxKey("max");
	});
	assertEqual(expected, bytes);
	validate(viewOf(bytes));
}


void BuilderTest::testIntegerWidths()
{
	const std::string bytes = documentOf([](SubDocument& members)
	{
		members.add("i8", static_cast<Poco::Int8>(-8)).add("u8", static_cast<Poco::UInt8>(200))
			.add("i16", static_cast<Poco::Int16>(-16))
			.add("u16", static_cast<Poco::UInt16>(65535)).add("i32", std::numeric_limits<Poco::Int32>::min())
			.add("u32", std::numeric_limits<Poco::UInt32>::max()).add("i64", std::numeric_limits<Poco::Int64>::min())
			.add("u64", static_cast<Poco::UInt64>(std::numeric_limits<Poco::Int64>::max()));
	});

	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("i8", -8);
		writer.appendInt32("u8", 200);
		writer.appendInt32("i16", -16);
		writer.appendInt32("u16", 65535);
		writer.appendInt32("i32", std::numeric_limits<Poco::Int32>::min());
		writer.appendInt64("u32", std::numeric_limits<Poco::UInt32>::max());
		writer.appendInt64("i64", std::numeric_limits<Poco::Int64>::min());
		writer.appendInt64("u64", std::numeric_limits<Poco::Int64>::max());
	});
	assertEqual(expected, bytes);
}


void BuilderTest::testUnsignedAboveInt64Throws()
{
	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	const Poco::UInt64 above = static_cast<Poco::UInt64>(std::numeric_limits<Poco::Int64>::max()) + 1;

	assertEqual("BSON integer value 9223372036854775808 exceeds the largest Int64"s,
		thrownMessage<Poco::RangeException>([&] { writeDocument(writer, [&](SubDocument& members) { members.add("u", above); }); }));
	assertTrue(throws<Poco::RangeException>([&]
	{
		writeDocument(writer, [&](SubDocument& members) { members.add("q", R"({"b": 2, "u": ?})"_bson(above)); });
	}));
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testCharArrays()
{
	char padded[8] = "ab";
	static constexpr char UNTERMINATED[3] = {'x', 'y', 'z'};
	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.add("p", padded).add("u", UNTERMINATED).add("l", "lit").add("e", "a\0b").add("sv", std::string_view("a\0b", 3));
	});

	const std::string expected = document([](Writer& writer)
	{
		writer.appendString("p", "ab");
		writer.appendString("u", "xyz");
		writer.appendString("l", "lit");
		writer.appendString("e", "a");
		writer.appendString("sv", std::string_view("a\0b", 3));
	});
	assertEqual(expected, bytes);
}


void BuilderTest::testByteRangesAsBinary()
{
	const std::array<unsigned char, 3> bytes{1, 2, 3};
	const std::vector<std::byte> stdBytes{std::byte{4}, std::byte{5}};
	const std::array<unsigned char, 2> bufferBytes{6, 7};
	const Poco::Buffer<unsigned char> buffer(bufferBytes.data(), bufferBytes.size());
	const unsigned char byteArray[3] = {1, 2, 3};
	const std::byte stdByteArray[2] = {std::byte{4}, std::byte{5}};
	const std::string actual = documentOf([&](SubDocument& members)
	{
		members.add("a", bytes).add("s", std::span<const unsigned char>(bytes)).add("v", stdBytes).add("b", buffer)
			.add("e", std::vector<unsigned char>()).add("ca", byteArray).add("cb", stdByteArray);
	});

	const std::string expected = document([](Writer& writer)
	{
		const std::array<unsigned char, 3> first{1, 2, 3};
		const std::array<unsigned char, 2> second{4, 5};
		const std::array<unsigned char, 2> third{6, 7};
		writer.appendBinary("a", first, Binary::SUBTYPE_GENERIC);
		writer.appendBinary("s", first, Binary::SUBTYPE_GENERIC);
		writer.appendBinary("v", second, Binary::SUBTYPE_GENERIC);
		writer.appendBinary("b", third, Binary::SUBTYPE_GENERIC);
		writer.appendBinary("e", {}, Binary::SUBTYPE_GENERIC);
		writer.appendBinary("ca", first, Binary::SUBTYPE_GENERIC);
		writer.appendBinary("cb", second, Binary::SUBTYPE_GENERIC);
	});
	assertEqual(expected, actual);
}


void BuilderTest::testVectorOfBool()
{
	const std::vector<bool> flags{true, false, true};
	const std::string bytes = documentOf([&flags](SubDocument& members) { members.add("f", flags); });

	const std::string expected = document([](Writer& writer)
	{
		const std::size_t array = writer.beginArray("f");
		writer.appendBool("0", true);
		writer.appendBool("1", false);
		writer.appendBool("2", true);
		writer.endDocument(array);
	});
	assertEqual(expected, bytes);
}


void BuilderTest::testNullStringPointerThrows()
{
	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	const char* pNull = nullptr;
	char* pMutableNull = nullptr;

	assertEqual("BSON string value is a null pointer"s,
		thrownMessage<Poco::InvalidArgumentException>([&] { writeDocument(writer, [&](SubDocument& members) { members.add("s", pNull); }); }));
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, [&](SubDocument& members) { members.add("s", pMutableNull); }); }));
	assertTrue(throws<Poco::InvalidArgumentException>([&]
	{
		writeDocument(writer, [&](SubDocument& members) { members.add("q", R"({"b": 2, "s": ?})"_bson(pNull)); });
	}));
	assertEqual(before, written(writer.bytes()));

	const std::string array = documentOf([&](SubDocument& members)
	{
		members.add("a", [&](SubArray& elements)
		{
			elements.add(1);
			assertTrue(throws<Poco::InvalidArgumentException>([&] { elements.add(2, pNull); }));
			elements.add(3);
		});
	});
	assertEqual(documentOf(R"({"a": [1, 3]})"_bson), array);
}


void BuilderTest::testRunTimeNames()
{
	const std::string name = "name";
	const std::string_view view = "view";
	const char* pName = "pointer";
	const std::string bytes = documentOf([&](SubDocument& members) { members.add(name, 1).add(view, 2).add(pName, 3); });

	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("name", 1);
		writer.appendInt32("view", 2);
		writer.appendInt32("pointer", 3);
	});
	assertEqual(expected, bytes);

	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	const std::string withNull("a\0b", 3);
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, [&](SubDocument& members) { members.add(withNull, 4); }); }));
	const std::map<std::string, int> pairs{{"ok", 1}, {withNull, 2}};
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, [&](SubDocument& members) { members.add("m", pairs); }); }));
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, pairs); }));
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testTimePointOutOfRangeThrows()
{
	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	const std::chrono::time_point<std::chrono::system_clock, std::chrono::years> distant(std::chrono::years(1000000000));

	assertTrue(throws<Poco::RangeException>([&] { writeDocument(writer, [&](SubDocument& members) { members.add("t", distant); }); }));
	assertEqual(before, written(writer.bytes()));

	const std::chrono::time_point<std::chrono::system_clock, std::chrono::milliseconds> before1970(std::chrono::milliseconds(-1500));
	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("a", 1);
		writer.appendDateTime("t", Poco::Timestamp(-1500000));
	});
	assertEqual(expected, documentOf([&](SubDocument& members) { members.add("a", 1).add("t", before1970); }));
}


void BuilderTest::testWhen()
{
	int value = 1;
	const auto included = when(true, value);
	value = 2;
	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.add("a", when(true, 1)).add("b", when(false, 1)).add("c", included).add("d", when(false, "x"))
			.add("e", when(true, R"({"x": 1})"_bson));
	});

	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("a", 1);
		writer.appendInt32("c", 2);
		const std::size_t nested = writer.beginDocument("e");
		writer.appendInt32("x", 1);
		writer.endDocument(nested);
	});
	assertEqual(expected, bytes);
}


void BuilderTest::testLazyWhenCalledOnlyIfTrue()
{
	int calls = 0;
	const auto lazy = [&calls]
	{
		++calls;
		return calls;
	};
	const std::string bytes = documentOf([&lazy](SubDocument& members)
	{
		members.add("a", when(false, lazy)).add("b", when(true, lazy))
			.add("c", when(true, [](SubDocument& document) { document.add("x", 1); }));
	});

	assertEqual(1, calls);
	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("b", 1);
		const std::size_t nested = writer.beginDocument("c");
		writer.appendInt32("x", 1);
		writer.endDocument(nested);
	});
	assertEqual(expected, bytes);
}


void BuilderTest::testOptional()
{
	const std::optional<int> empty;
	const std::optional<std::string> text = "t";
	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.add("e", empty).add("t", text).add("r", std::optional<double>(1.5));
	});

	const std::string expected = document([](Writer& writer)
	{
		writer.appendString("t", "t");
		writer.appendDouble("r", 1.5);
	});
	assertEqual(expected, bytes);
	assertEqual(documentOf(R"({})"_bson), documentOf([&empty](SubDocument& members) { members.add("e", empty); }));
}


void BuilderTest::testVariant()
{
	const std::variant<int, std::string> number = 5;
	const std::variant<int, std::string> text = "x"s;
	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.add("n", number).add("t", text).add("m", std::variant<std::monostate, int>());
	});

	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("n", 5);
		writer.appendString("t", "x");
		writer.appendNull("m");
	});
	assertEqual(expected, bytes);

	std::variant<int, Fragile> valueless;
	try
	{
		valueless.emplace<Fragile>(true);
	}
	catch (Poco::IOException&)
	{
	}
	assertTrue(valueless.valueless_by_exception());
	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	assertTrue(throws<std::bad_variant_access>([&] { writeDocument(writer, [&](SubDocument& members) { members.add("v", valueless); }); }));
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testPairRanges()
{
	const std::map<std::string, int> map{{"a", 1}, {"b", 2}};
	const std::vector<std::pair<std::string_view, std::string>> views{{"x", "1"}, {"y", "2"}};
	const std::vector<std::pair<const char*, bool>> pointers{{"p", true}};
	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.add("m", map).add("v", views).add("p", pointers).add("e", std::map<std::string, int>());
	});

	const std::string expected = document([](Writer& writer)
	{
		std::size_t nested = writer.beginDocument("m");
		writer.appendInt32("a", 1);
		writer.appendInt32("b", 2);
		writer.endDocument(nested);
		nested = writer.beginDocument("v");
		writer.appendString("x", "1");
		writer.appendString("y", "2");
		writer.endDocument(nested);
		nested = writer.beginDocument("p");
		writer.appendBool("p", true);
		writer.endDocument(nested);
		nested = writer.beginDocument("e");
		writer.endDocument(nested);
	});
	assertEqual(expected, bytes);
}


void BuilderTest::testRangesAndViews()
{
	const std::vector<int> numbers{1, 2, 3, 4};
	const std::list<std::string> words{"a", "b"};
	const std::vector<std::vector<int>> matrix{{1}, {}};
	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.add("n", numbers).add("w", words).add("m", matrix)
			.add("t", numbers | std::views::transform([](int number) { return number * 10; }))
			.add("f", numbers | std::views::filter([](int number) { return number % 2 == 0; })).add("e", std::vector<int>());
	});

	const std::string expected = document([](Writer& writer)
	{
		std::size_t array = writer.beginArray("n");
		writer.appendInt32("0", 1);
		writer.appendInt32("1", 2);
		writer.appendInt32("2", 3);
		writer.appendInt32("3", 4);
		writer.endDocument(array);
		array = writer.beginArray("w");
		writer.appendString("0", "a");
		writer.appendString("1", "b");
		writer.endDocument(array);
		array = writer.beginArray("m");
		std::size_t inner = writer.beginArray("0");
		writer.appendInt32("0", 1);
		writer.endDocument(inner);
		inner = writer.beginArray("1");
		writer.endDocument(inner);
		writer.endDocument(array);
		array = writer.beginArray("t");
		writer.appendInt32("0", 10);
		writer.appendInt32("1", 20);
		writer.appendInt32("2", 30);
		writer.appendInt32("3", 40);
		writer.endDocument(array);
		array = writer.beginArray("f");
		writer.appendInt32("0", 2);
		writer.appendInt32("1", 4);
		writer.endDocument(array);
		array = writer.beginArray("e");
		writer.endDocument(array);
	});
	assertEqual(expected, bytes);
}


void BuilderTest::testArrayOf()
{
	const std::vector<Item> items{{1, "one", std::nullopt}, {2, "two", "t"}};
	const std::string bytes = documentOf([&items](SubDocument& members)
	{
		members.add("ids", arrayOf(items, &Item::id)).add("names", arrayOf(items, &Item::name))
			.add("twice", arrayOf(std::vector<int>{1, 2}, [](int number) { return number * 2; }));
	});

	const std::string expected = document([](Writer& writer)
	{
		std::size_t array = writer.beginArray("ids");
		writer.appendInt32("0", 1);
		writer.appendInt32("1", 2);
		writer.endDocument(array);
		array = writer.beginArray("names");
		writer.appendString("0", "one");
		writer.appendString("1", "two");
		writer.endDocument(array);
		array = writer.beginArray("twice");
		writer.appendInt32("0", 2);
		writer.appendInt32("1", 4);
		writer.endDocument(array);
	});
	assertEqual(expected, bytes);
}


void BuilderTest::testFixedSizeArrayReservesItsBytes()
{
	// The array reserves its bytes in one growth, which leaves room for the terminator of the document.
	const std::vector<int> numbers(1000);
	Writer writer;
	writeDocument(writer, R"({"a": ?})"_bson(numbers));
	assertEqual(writer.size(), writer.capacity());

	Writer mapped;
	writeDocument(mapped, R"({"a": ?})"_bson(arrayOf(numbers, [](int number) { return number; })));
	assertEqual(mapped.size(), mapped.capacity());

	Writer extended;
	writeDocument(extended, R"({"a": ?})"_bson([&numbers](SubArray& array)
	{
		array.add(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11);
		array.extend(numbers);
	}));
	const std::string expected = document([&numbers](Writer& writer)
	{
		const std::size_t array = writer.beginArray("a");
		ArrayIndex index;
		for (Poco::Int32 value = 1; value <= 11; ++value)
		{
			writer.appendInt32(index.name(), value);
			index.next();
		}
		for (const int number: numbers)
		{
			writer.appendInt32(index.name(), number);
			index.next();
		}
		writer.endDocument(array);
	});
	assertEqual(expected, written(extended.bytes()));
	assertEqual(extended.size(), extended.capacity());
}


void BuilderTest::testViewsAsValues()
{
	const std::string member = documentOf(R"({"a": 1})"_bson);
	const std::string source = documentOf(R"({"m": {"a": 1}, "a": [1, "two"], "ea": []})"_bson);
	const std::string empty = documentOf(R"({})"_bson);
	const DocumentView view = viewOf(source).get<DocumentView>("m");
	const ArrayView array = viewOf(source).get<ArrayView>("a");
	const ElementView element = view.find("a").value();
	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.add("d", viewOf(member)).add("dv", view).add("av", array).add("ev", element).add("e", viewOf(empty))
			.add("ea", viewOf(source).get<ArrayView>("ea"));
	});

	const std::string expected = document([](Writer& writer)
	{
		std::size_t nested = writer.beginDocument("d");
		writer.appendInt32("a", 1);
		writer.endDocument(nested);
		nested = writer.beginDocument("dv");
		writer.appendInt32("a", 1);
		writer.endDocument(nested);
		nested = writer.beginArray("av");
		writer.appendInt32("0", 1);
		writer.appendString("1", "two");
		writer.endDocument(nested);
		writer.appendInt32("ev", 1);
		nested = writer.beginDocument("e");
		writer.endDocument(nested);
		nested = writer.beginArray("ea");
		writer.endDocument(nested);
	});
	assertEqual(expected, bytes);

	const std::string malformed = "\x05\0\0\0\x01"s;
	Writer writer;
	assertTrue(throws<Poco::DataFormatException>([&] { writeDocument(writer, [&](SubDocument& members) { members.add("m", viewOf(malformed)); }); }));
	assertEqual(0, writer.size());
}


void BuilderTest::testInPlaceCallables()
{
	const std::vector<int> ids{1, 2, 3};
	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.add("q", [&](SubDocument& query)
		{
			query.add("owner", 7).add("in", [&](SubArray& in)
			{
				for (const int id: ids)
				{
					if (id != 2)
						in.add(id);
				}
				in.add([](SubDocument& deepest) { deepest.add("x", true); });
			});
		});
	});

	const std::string expected = document([](Writer& writer)
	{
		const std::size_t query = writer.beginDocument("q");
		writer.appendInt32("owner", 7);
		const std::size_t in = writer.beginArray("in");
		writer.appendInt32("0", 1);
		writer.appendInt32("1", 3);
		const std::size_t deepest = writer.beginDocument("2");
		writer.appendBool("x", true);
		writer.endDocument(deepest);
		writer.endDocument(in);
		writer.endDocument(query);
	});
	assertEqual(expected, bytes);
}


void BuilderTest::testLiteralsAsValues()
{
	const int lastId = 7;
	const std::string bytes = documentOf([&lastId](SubDocument& members)
	{
		members.extend(R"({"find": "c", "filter": {"a": {"$gt": ?, "b": {"c": 1}}}, "e": {}})"_bson(lastId));
		members.add("x", R"({"y": 2})"_bson);
		members.add("s", [](SubDocument& sub) { sub.add("z", R"({"w": 3})"_bson); });
	});

	const std::string expected = document([](Writer& writer)
	{
		writer.appendString("find", "c");
		const std::size_t filter = writer.beginDocument("filter");
		const std::size_t a = writer.beginDocument("a");
		writer.appendInt32("$gt", 7);
		const std::size_t b = writer.beginDocument("b");
		writer.appendInt32("c", 1);
		writer.endDocument(b);
		writer.endDocument(a);
		writer.endDocument(filter);
		std::size_t nested = writer.beginDocument("e");
		writer.endDocument(nested);
		nested = writer.beginDocument("x");
		writer.appendInt32("y", 2);
		writer.endDocument(nested);
		nested = writer.beginDocument("s");
		const std::size_t z = writer.beginDocument("z");
		writer.appendInt32("w", 3);
		writer.endDocument(z);
		writer.endDocument(nested);
	});
	assertEqual(expected, bytes);
	validate(viewOf(bytes));
}


void BuilderTest::testLiteralsInArrays()
{
	const std::string bytes = documentOf([](SubDocument& members) { members.add("a", R"([1, {"b": []}, [2]])"_bson).add("d", R"({})"_bson); });

	const std::string expected = document([](Writer& writer)
	{
		const std::size_t a = writer.beginArray("a");
		writer.appendInt32("0", 1);
		const std::size_t first = writer.beginDocument("1");
		const std::size_t b = writer.beginArray("b");
		writer.endDocument(b);
		writer.endDocument(first);
		const std::size_t second = writer.beginArray("2");
		writer.appendInt32("0", 2);
		writer.endDocument(second);
		writer.endDocument(a);
		const std::size_t d = writer.beginDocument("d");
		writer.endDocument(d);
	});
	assertEqual(expected, bytes);
	const std::string added = documentOf([](SubDocument& members)
	{
		members.add("a", [](SubArray& elements) { elements.add(1, R"({"b": []})"_bson, R"([2])"_bson); });
	});
	assertEqual(documentOf(R"({"a": [1, {"b": []}, [2]]})"_bson), added);
}


void BuilderTest::testExtendSources()
{
	const std::string source = documentOf(R"({"a": 1})"_bson);
	const std::string empty = documentOf(R"({})"_bson);
	const std::map<std::string, int> map{{"m", 2}};
	const Item item{3, "three", std::nullopt};

	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.extend(viewOf(source)).extend(map).extend(item).extend(Point{4, 5})
			.extend([](SubDocument& document) { document.add("c", 6); }).extend(viewOf(empty));
		members.add("s", [&](SubDocument& sub) { sub.extend(viewOf(source)).extend(map); });
	});

	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("a", 1);
		writer.appendInt32("m", 2);
		writer.appendInt32("id", 3);
		writer.appendString("name", "three");
		writer.appendInt32("x", 4);
		writer.appendInt32("y", 5);
		writer.appendInt32("c", 6);
		const std::size_t sub = writer.beginDocument("s");
		writer.appendInt32("a", 1);
		writer.appendInt32("m", 2);
		writer.endDocument(sub);
	});
	assertEqual(expected, bytes);
	validate(viewOf(bytes));
}


void BuilderTest::testExtendFiltered()
{
	const std::string source = documentOf(R"({"a": 1, "b": 2, "c": 3})"_bson);
	const std::string bytes = documentOf([&source](SubDocument& members)
	{
		members.extend(filtered(viewOf(source), except("b"))).extend(filtered(viewOf(source), only("b", "x"s)));
		members.add("s", [&source](SubDocument& sub) { sub.extend(filtered(viewOf(source), only(std::string_view("c")))); });
	});

	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("a", 1);
		writer.appendInt32("c", 3);
		writer.appendInt32("b", 2);
		const std::size_t sub = writer.beginDocument("s");
		writer.appendInt32("c", 3);
		writer.endDocument(sub);
	});
	assertEqual(expected, bytes);

	const std::string nested = documentOf(R"({"d": {"e": [1, {"f": 2}]}, "g": 3})"_bson);
	assertEqual(documentOf(R"({"d": {"e": [1, {"f": 2}]}})"_bson), documentOf(filtered(viewOf(nested), except("g"))));
}


void BuilderTest::testOmittableSources()
{
	const std::string source = documentOf(R"({"a": 1})"_bson);
	const std::string presentBytes = documentOf(R"({"b": 2})"_bson);
	const std::optional<DocumentView> empty;
	const std::optional<DocumentView> present = viewOf(presentBytes);
	int calls = 0;
	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.extend(std::pair<std::string, int>("p", 1)).extend(empty).extend(present).extend(when(false, viewOf(source)))
			.extend(when(true, viewOf(source))).extend(when(false, [&calls] { ++calls; return R"({"x": 1})"_bson; }))
			.extend(when(true, [] { return std::pair<std::string_view, int>("l", 3); }))
			.extend(when(true, filtered(viewOf(source), only("a")))).add("v", when(true, viewOf(source)));
	});

	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("p", 1);
		writer.appendInt32("b", 2);
		writer.appendInt32("a", 1);
		writer.appendInt32("l", 3);
		writer.appendInt32("a", 1);
		const std::size_t sub = writer.beginDocument("v");
		writer.appendInt32("a", 1);
		writer.endDocument(sub);
	});
	assertEqual(expected, bytes);
	assertEqual(0, calls);
}


void BuilderTest::testValueBodies()
{
	const std::string bytes = documentOf(R"({"a": 1, "r": [1]})"_bson);
	const ArrayView array = viewOf(bytes).get<ArrayView>("r");
	for (const auto& [element, body]: {elementAndBody(2.5), elementAndBody("text"s), elementAndBody(Poco::UInt64{7}),
		elementAndBody(std::vector<unsigned char>{1, 2}), elementAndBody(nullptr), elementAndBody(std::vector<int>{1, 2}),
		elementAndBody(arrayOf(std::vector<int>{3}, [](int number) { return number * 2; })), elementAndBody(Item{1, "one", std::nullopt}),
		elementAndBody(std::map<std::string, int>{{"m", 1}}), elementAndBody(R"({"a": 1})"_bson), elementAndBody(R"([1, 2])"_bson),
		elementAndBody(viewOf(bytes)), elementAndBody(array),
		elementAndBody([](SubDocument& document) { document.add("x", 1); }),
		elementAndBody([](SubArray& elements) { elements.add(1, "y"); })})
	{
		assertEqual(element, body);
	}
}


void BuilderTest::testArrayExtendRenames()
{
	const std::string source = documentOf(R"({"a": [999, 1000], "b": [1001], "c": [1, 2]})"_bson);
	const std::string bytes = documentOf([&source](SubDocument& members)
	{
		members.add("s", [&source](SubArray& array)
		{
			for (int number = 0; number < 999; ++number)
				array.add(number);
			array.extend(viewOf(source).get<ArrayView>("a")).extend(viewOf(source).get<ArrayView>("b")).extend(std::vector<int>{1002})
				.extend(arrayOf(std::vector<int>{1003}, [](int number) { return number; }));
			array.add(1004);
		});
	});

	const std::string expected = document([](Writer& writer)
	{
		const std::size_t array = writer.beginArray("s");
		ArrayIndex index;
		for (int number = 0; number < 1005; ++number)
		{
			writer.appendInt32(index.elementName(), number);
			index.next();
		}
		writer.endDocument(array);
	});
	assertEqual(expected, bytes);

	const std::string sub = documentOf([&source](SubDocument& members)
	{
		members.add("s", [&source](SubArray& array) { array.add(0).extend(viewOf(source).get<ArrayView>("c")).add(3); });
	});
	assertEqual(documentOf(R"({"s": [0, 1, 2, 3]})"_bson), sub);
}


void BuilderTest::testPrecedence()
{
	const std::string source = documentOf(R"({"a": 1})"_bson);
	Scores scores;
	scores.emplace_back("x", 1);
	scores.emplace_back("y", 2);
	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.add("v", viewOf(source)).add("s", scores).add("c", Color::GREEN).add("p", std::filesystem::path("dir/file"));
	});

	const std::string expected = document([](Writer& writer)
	{
		const std::size_t nested = writer.beginDocument("v");
		writer.appendInt32("a", 1);
		writer.endDocument(nested);
		writer.appendInt32("s", 2);
		writer.appendString("c", "green");
		writer.appendString("p", "dir/file");
	});
	assertEqual(expected, bytes);
}


void BuilderTest::testRecursiveFields()
{
	const Node tree{"root", 3, {Node{"a", std::nullopt, {}}, Node{"b", 1, {}}}};
	const std::string bytes = documentOf([&tree](SubDocument& members) { members.add("t", tree); });
	const std::string extended = documentOf(tree);

	const auto writeNode = [](Writer& writer, std::string_view name, const std::optional<int>& weight)
	{
		writer.appendString("name", name);
		if (weight.has_value())
			writer.appendInt32("weight", *weight);
		const std::size_t children = writer.beginArray("children");
		writer.endDocument(children);
	};
	const auto writeTree = [&writeNode](Writer& writer)
	{
		writer.appendString("name", "root");
		writer.appendInt32("weight", 3);
		const std::size_t children = writer.beginArray("children");
		std::size_t child = writer.beginDocument("0");
		writeNode(writer, "a", std::nullopt);
		writer.endDocument(child);
		child = writer.beginDocument("1");
		writeNode(writer, "b", 1);
		writer.endDocument(child);
		writer.endDocument(children);
	};
	const std::string expected = document([&writeTree](Writer& writer)
	{
		const std::size_t nested = writer.beginDocument("t");
		writeTree(writer);
		writer.endDocument(nested);
	});
	assertEqual(expected, bytes);
	assertEqual(document(writeTree), extended);
}


void BuilderTest::testConverterForms()
{
	const std::string bytes = documentOf([](SubDocument& members)
	{
		members.add("p", Point{1, 2}).add("a", Dynamic{3}).add("b", Dynamic{-1}).add("r", Probe{Probe::Mode::RETRY});
	});
	const std::string array = documentOf([](SubDocument& members)
	{
		members.add("e", [](SubArray& elements) { elements.add(Dynamic{4}, Point{5, 6}); });
	});

	const std::string expected = document([](Writer& writer)
	{
		const std::size_t point = writer.beginDocument("p");
		writer.appendInt32("x", 1);
		writer.appendInt32("y", 2);
		writer.endDocument(point);
		writer.appendInt32("a", 3);
		writer.appendString("b", "negative");
		writer.appendInt32("r", 2);
	});
	assertEqual(expected, bytes);

	const std::string expectedArray = document([](Writer& writer)
	{
		const std::size_t elements = writer.beginArray("e");
		writer.appendInt32("0", 4);
		const std::size_t point = writer.beginDocument("1");
		writer.appendInt32("x", 5);
		writer.appendInt32("y", 6);
		writer.endDocument(point);
		writer.endDocument(elements);
	});
	assertEqual(expectedArray, array);
}


void BuilderTest::testConverterWriteErrors()
{
	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());

	assertEqual("BSON Converter::write() wrote no value"s,
		thrownMessage<Poco::IllegalStateException>([&] { writeDocument(writer, [](SubDocument& members) { members.add("p", Probe{Probe::Mode::NONE}); }); }));
	assertEqual("BSON ValueWriter has written its value or is writing it"s,
		thrownMessage<Poco::IllegalStateException>([&] { writeDocument(writer, [](SubDocument& members) { members.add("p", Probe{Probe::Mode::TWO}); }); }));
	assertTrue(throws<Poco::IllegalStateException>([&] { writeDocument(writer, [](SubDocument& members) { members.add("p", Probe{Probe::Mode::REENTER}); }); }));
	assertEqual(before, written(writer.bytes()));

	const std::string array = documentOf([&](SubDocument& members)
	{
		members.add("a", [&](SubArray& elements)
		{
			elements.add(1);
			assertTrue(throws<Poco::IllegalStateException>([&] { elements.add(Probe{Probe::Mode::TWO}); }));
			elements.add(2);
		});
	});
	assertEqual(documentOf(R"({"a": [1, 2]})"_bson), array);
}


void BuilderTest::testDepthOfViews()
{
	const std::string exact = nestedBytes(MAX_DEPTH - 1);
	const std::string deep = nestedBytes(MAX_DEPTH);
	const std::string tooDeep = nestedBytes(MAX_DEPTH + 1);

	assertEqual(deep, documentOf([&exact](SubDocument& members) { members.add("n", viewOf(exact)); }));

	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, [&deep](SubDocument& members) { members.add("n", viewOf(deep)); }); }));
	assertTrue(throws<Poco::DataFormatException>([&] { writeDocument(writer, [&tooDeep](SubDocument& members) { members.add("n", viewOf(tooDeep)); }); }));
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, [&deep](SubDocument& members) { members.add("n", ArrayView(viewOf(deep))); }); }));
	assertTrue(throws<Poco::InvalidArgumentException>([&]
	{
		writeDocument(writer, [&tooDeep](SubDocument& members) { members.add("n", viewOf(tooDeep).find("n").value()); });
	}));
	assertTrue(throws<Poco::DataFormatException>([&] { writeDocument(writer, viewOf(tooDeep)); }));
	assertEqual(before, written(writer.bytes()));

	// A view of a document that is written once is checked at the level of each use.
	const DocumentView reused = viewOf(exact);
	validate(viewOf(documentOf([&reused](SubDocument& members) { members.add("n", reused).add("m", reused); })));
	assertTrue(throws<Poco::InvalidArgumentException>([&]
	{
		writeDocument(writer, [&reused](SubDocument& members) { members.add("n", reused).add("q", R"({"n": ?})"_bson(reused)); });
	}));
	assertTrue(throws<Poco::InvalidArgumentException>([&]
	{
		writeDocument(writer, [&reused](SubDocument& members) { members.add("a", [&reused](SubArray& elements) { elements.add(reused); }); });
	}));
	assertEqual(before, written(writer.bytes()));

	validate(viewOf(documentOf([&deep](SubDocument& members) { members.add("e", viewOf(deep).find("n").value()); })));
}


void BuilderTest::testDepthOfExtend()
{
	const std::string exact = nestedBytes(MAX_DEPTH);
	const std::string shallower = nestedBytes(MAX_DEPTH - 1);

	validate(viewOf(documentOf([&exact](SubDocument& members) { members.extend(viewOf(exact)).extend(filtered(viewOf(exact), except("v"))); })));

	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	assertTrue(throws<Poco::InvalidArgumentException>([&]
	{
		writeDocument(writer, [&exact](SubDocument& members) { members.add("x", [&exact](SubDocument& sub) { sub.extend(viewOf(exact)); }); });
	}));
	assertTrue(throws<Poco::InvalidArgumentException>([&]
	{
		writeDocument(writer, [&exact](SubDocument& members) { members.add("x", [&exact](SubDocument& sub) { sub.extend(filtered(viewOf(exact), only("n"))); }); });
	}));
	assertEqual(before, written(writer.bytes()));
	validate(viewOf(documentOf([&shallower](SubDocument& members) { members.add("x", [&shallower](SubDocument& sub) { sub.extend(viewOf(shallower)); }); })));

	// Each element of the array nests MAX_DEPTH - 2 levels.
	const std::string holder = documentOf(R"({"a": [?]})"_bson(viewOf(nestedBytes(MAX_DEPTH - 2))));
	const ArrayView deepArray = viewOf(holder).get<ArrayView>("a");
	validate(viewOf(documentOf([&deepArray](SubDocument& members) { members.add("y", [&deepArray](SubArray& sub) { sub.extend(deepArray); }); })));
	assertTrue(throws<Poco::InvalidArgumentException>([&]
	{
		writeDocument(writer, [&deepArray](SubDocument& members)
		{
			members.add("y", [&deepArray](SubArray& outer) { outer.add([&deepArray](SubArray& sub) { sub.extend(deepArray); }); });
		});
	}));

	// Only the members that a filter selects count for the depth; a view is checked completely.
	const std::string mixed = documentOf(R"({"deep": ?, "flat": 1})"_bson(viewOf(shallower)));
	const std::string twice = documentOf([](SubDocument& members) { members.add("flat", 1).add("flat", 1); });
	const std::string flat = documentOf([&mixed](SubDocument& members)
	{
		members.add("n", [&mixed](SubDocument& sub) { sub.extend(filtered(viewOf(mixed), only("flat"))).extend(filtered(viewOf(mixed), only("flat"))); });
	});
	assertEqual(documentOf(R"({"n": ?})"_bson(viewOf(twice))), flat);
	assertTrue(throws<Poco::InvalidArgumentException>([&]
	{
		writeDocument(writer, [&mixed](SubDocument& members) { members.add("n", [&mixed](SubDocument& sub) { sub.extend(filtered(viewOf(mixed), only("deep"))); }); });
	}));
	assertTrue(throws<Poco::DataFormatException>([&] { writeDocument(writer, filtered(viewOf(nestedBytes(MAX_DEPTH + 1)), only("x"))); }));
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testDepthOfCallables()
{
	std::function<void(SubDocument&, int)> nest;
	nest = [&nest](SubDocument& document, int levels)
	{
		if (levels == 0)
			document.add("v", 1);
		else
			document.add("n", [&nest, levels](SubDocument& inner) { nest(inner, levels - 1); });
	};

	assertEqual(nestedBytes(MAX_DEPTH), documentOf([&nest](SubDocument& document) { nest(document, MAX_DEPTH); }));

	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, [&nest](SubDocument& document) { nest(document, MAX_DEPTH + 1); }); }));
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testDepthOfConverterWrite()
{
	validate(viewOf(documentOf([](SubDocument& members) { members.add("c", Chain{MAX_DEPTH}); })));

	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, [](SubDocument& members) { members.add("c", Chain{MAX_DEPTH + 1}); }); }));
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testDepthOfRecursiveFields()
{
	// A chain of k nodes reaches the level 2k as a member and 2k - 1 as the source of extend().
	const Node exact = chainOfNodes(MAX_DEPTH / 2);
	const Node deeper = chainOfNodes(MAX_DEPTH / 2 + 1);

	validate(viewOf(documentOf([&exact](SubDocument& members) { members.add("n", exact).extend(exact); })));

	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, [&deeper](SubDocument& members) { members.add("n", deeper); }); }));
	assertTrue(throws<Poco::InvalidArgumentException>([&] { writeDocument(writer, deeper); }));
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testViewIntoOpenDocumentRefused()
{
	// The members are small, so that the writer does not grow before the view is made.
	Writer writer;
	writeDocument(writer, R"({"x": 1})"_bson);
	const std::string before = written(writer.bytes());
	assertEqual("BSON value refers to the document being written"s, thrownMessage<Poco::InvalidArgumentException>([&]
	{
		writeDocument(writer, [this, &writer](SubDocument& members)
		{
			const std::size_t offset = writer.size();
			members.add("a", R"({"b": 1})"_bson);
			// The value of "a" follows its type and its name.
			const DocumentView member(writer.bytes().subspan(offset + 3));
			assertTrue(throws<Poco::InvalidArgumentException>([&] { members.add("c", R"({"v": ?})"_bson(member)); }));
			assertTrue(throws<Poco::InvalidArgumentException>([&] { members.extend(member); }));
			assertTrue(throws<Poco::InvalidArgumentException>([&] { members.extend(filtered(member, except("x"))); }));
			members.add("b", member);
		});
	}));
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testSelfWriteThroughCallable()
{
	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [&writer](SubDocument& members) { members.add("q", [&writer](SubDocument&) { writeDocument(writer, R"({"z": 1})"_bson); }); });
	}));
	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [&writer](SubDocument& members)
		{
			members.extend([&writer](SubDocument&) { writeDocument(writer, [](SubDocument& other) { other.add("z", 1); }); });
		});
	}));
	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [&writer](SubDocument& members) { members.add("e", [&writer](SubArray&) { writeDocument(writer, R"({})"_bson); }); });
	}));
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testViewOfMemberAllowed()
{
	// The copies grow the heap buffer after some of the elements, so that the others are read
	// from the buffer that the operation keeps.
	const auto writeFirst = [](SubDocument& members)
	{
		members.add("m", [](SubDocument& member)
		{
			for (int index = 0; index < 10; ++index)
				member.add(std::to_string(index), std::string(1000, static_cast<char>('a' + index)));
		});
		members.add("filler", std::string(5000, 'f'));
	};
	const std::string first = documentOf(writeFirst);

	Writer filteredWriter;
	writeDocument(filteredWriter, writeFirst);
	const char* pBefore = filteredWriter.bytes().data();
	writeDocument(filteredWriter, filtered(DocumentView(filteredWriter.bytes()).get<DocumentView>("m"), only("0", "1", "2", "3", "4", "5", "6", "7", "8", "9")));
	assertTrue(filteredWriter.bytes().data() != pBefore);
	const std::string members = document([](Writer& writer)
	{
		for (int index = 0; index < 10; ++index)
			writer.appendString(std::to_string(index), std::string(1000, static_cast<char>('a' + index)));
	});
	assertEqual(first + members, written(filteredWriter.bytes()));

	Writer viewWriter;
	writeDocument(viewWriter, writeFirst);
	pBefore = viewWriter.bytes().data();
	writeDocument(viewWriter, DocumentView(viewWriter.bytes()));
	assertTrue(viewWriter.bytes().data() != pBefore);
	assertEqual(first + first, written(viewWriter.bytes()));
}


void BuilderTest::testSubBuilderReentry()
{
	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	assertEqual("BSON sub-document or sub-array is used while it or a value nested in it is being written"s,
		thrownMessage<Poco::IllegalStateException>([&]
		{
			writeDocument(writer, [](SubDocument& members)
			{
				members.add("q", [](SubDocument& outer) { outer.add("in", [&outer](SubDocument&) { outer.add("z", 1); }); });
			});
		}));
	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [](SubDocument& members) { members.add("q", [](SubArray& outer) { outer.add([&outer](SubArray&) { outer.add(1); }); }); });
	}));
	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [](SubDocument& members)
		{
			members.add("q", [](SubDocument& outer) { outer.add("r", R"({"a": ?})"_bson([&outer](SubDocument&) { outer.add("z", 1); })); });
		});
	}));
	assertEqual(before, written(writer.bytes()));

	const std::string bytes = documentOf([](SubDocument& members)
	{
		members.add("q", [](SubDocument& outer)
		{
			outer.add("in", [](SubDocument& inner) { inner.add("x", 1); });
			outer.add("after", 2);
		});
	});
	const std::string expected = document([](Writer& writer)
	{
		const std::size_t q = writer.beginDocument("q");
		const std::size_t in = writer.beginDocument("in");
		writer.appendInt32("x", 1);
		writer.endDocument(in);
		writer.appendInt32("after", 2);
		writer.endDocument(q);
	});
	assertEqual(expected, bytes);
}


void BuilderTest::testSubBuilderSameLevelReentry()
{
	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());
	const std::vector<int> numbers{1, 2};

	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [&numbers](SubDocument& members)
		{
			members.add("p", [&numbers](SubArray& array)
			{
				array.extend(arrayOf(numbers, [&array](int number)
				{
					array.add(number);
					return number;
				}));
			});
		});
	}));
	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [&numbers](SubDocument& members)
		{
			members.add("r", [&numbers](SubArray& array)
			{
				array.add(numbers | std::views::transform([&array](int number)
				{
					array.add(number);
					return number;
				}));
			});
		});
	}));
	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [](SubDocument& document)
		{
			document.add("x", when(true, [&document]
			{
				document.add("y", 1);
				return 5;
			}));
		});
	}));
	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [](SubDocument& document)
		{
			pReentryTarget = &document;
			document.add("x", Reentrant{5});
		});
	}));
	pReentryTarget = nullptr;
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testViewChangedRefused()
{
	std::string external = documentOf(R"({"a": 1})"_bson);
	const DocumentView view = viewOf(external);
	Writer writer;
	writeDocument(writer, R"({"x": 1})"_bson);
	const std::string before = written(writer.bytes());

	// The literal writes its members in order: the lazy value changes the size field of the view first.
	const auto changeSize = [&external]
	{
		++external[0];
		return 1;
	};
	assertEqual("BSON view is not a complete document: its size field or terminator changed"s,
		thrownMessage<Poco::DataFormatException>([&] { writeDocument(writer, R"({"c": ?, "v": ?})"_bson(when(true, changeSize), view)); }));
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testStrongGuarantee()
{
	const std::vector<int> numbers{1, 2, 3, 4};
	const auto failing = [](int number)
	{
		if (number == 3)
			throw Poco::IOException("user code");
		return number;
	};

	const std::string bytes = documentOf([&](SubDocument& members)
	{
		members.add("a", 1);
		assertTrue(throws<Poco::IOException>([&]
		{
			members.add("q", [](SubDocument& query)
			{
				query.add("big", std::string(1000, 'x'));
				throw Poco::IOException("callable");
			});
		}));
		assertTrue(throws<Poco::IOException>([&] { members.add("r", numbers | std::views::transform(failing)); }));
		assertTrue(throws<Poco::IOException>([&] { members.add("p", arrayOf(numbers, failing)); }));
		assertTrue(throws<Poco::IOException>([&] { members.add("c", Faulty()); }));
		assertTrue(throws<Poco::IOException>([&] { members.add("w", when(true, []() -> int { throw Poco::IOException("lazy"); })); }));
		assertTrue(throws<Poco::IOException>([&] { members.add("b", R"({"x": 1, "y": ?})"_bson(Faulty())); }));
		assertTrue(throws<Poco::IOException>([&]
		{
			members.extend([](SubDocument& document)
			{
				document.add("x", 1);
				throw Poco::IOException("callable");
			});
		}));
		members.add("s", [&](SubArray& array)
		{
			array.add(1);
			assertTrue(throws<Poco::IOException>([&] { array.add(2, Faulty()); }));
			assertTrue(throws<Poco::IOException>([&] { array.extend(numbers | std::views::transform(failing)); }));
			array.add(2);
		});
		members.add("z", 2);
	});
	assertEqual(documentOf(R"({"a": 1, "s": [1, 2], "z": 2})"_bson), bytes);
	validate(viewOf(bytes));

	Writer writer;
	const std::string head = "head";
	writer.appendRaw(head);
	assertTrue(throws<Poco::IOException>([&] { writeDocument(writer, R"({"a": 1, "f": ?})"_bson(Faulty())); }));
	assertTrue(throws<Poco::IOException>([&]
	{
		writeDocument(writer, [](SubDocument& members)
		{
			members.add("big", std::string(1000, 'x'));
			throw Poco::IOException("callable");
		});
	}));
	assertEqual(head, written(writer.bytes()));
}


void BuilderTest::testStrongGuaranteeOfSubBuilders()
{
	const std::string bytes = documentOf([](SubDocument& members)
	{
		members.add("q", [](SubDocument& query)
		{
			query.add("a", 1);
			try
			{
				query.add("b", [](SubDocument& nested)
				{
					nested.add("x", 1);
					throw Poco::IOException("nested");
				});
			}
			catch (Poco::IOException&)
			{
			}
			query.add("c", 3);
		});
		members.add("r", [](SubArray& array)
		{
			array.add(1);
			try
			{
				array.add(2, Faulty());
			}
			catch (Poco::IOException&)
			{
			}
			array.add(3);
		});
	});

	const std::string expected = document([](Writer& writer)
	{
		std::size_t nested = writer.beginDocument("q");
		writer.appendInt32("a", 1);
		writer.appendInt32("c", 3);
		writer.endDocument(nested);
		nested = writer.beginArray("r");
		writer.appendInt32("0", 1);
		writer.appendInt32("1", 3);
		writer.endDocument(nested);
	});
	assertEqual(expected, bytes);

	// A literal member that fails after a deep view leaves its document as before.
	const std::string deep = nestedBytes(MAX_DEPTH - 4);
	const std::string shallow = documentOf(R"({"n": {"n": ?}})"_bson([&deep](SubDocument& query)
	{
		try
		{
			query.add("d", R"({"x": ?, "f": ?})"_bson(viewOf(deep), Faulty()));
		}
		catch (Poco::IOException&)
		{
		}
	}));
	assertEqual(documentOf(R"({"n": {"n": {}}})"_bson), shallow);
}


void BuilderTest::testWriteDocument()
{
	Writer writer;
	const std::string head = "head";
	writer.appendRaw(head);
	const std::size_t size = writeDocument(writer, R"({"a": 1, "q": {"b": 2}})"_bson);
	const std::size_t emptySize = writeDocument(writer, R"({})"_bson);

	const std::string expected = document([](Writer& writer)
	{
		writer.appendInt32("a", 1);
		const std::size_t q = writer.beginDocument("q");
		writer.appendInt32("b", 2);
		writer.endDocument(q);
	});
	assertEqual(expected.size(), size);
	assertEqual(Poco::BSON::MIN_DOCUMENT_SIZE, emptySize);
	assertEqual(head + expected + document([](Writer&) {}), written(writer.bytes()));
}


void BuilderTest::testWriteDocumentNestedThrows()
{
	Writer writer;
	writeDocument(writer, R"({"a": 1})"_bson);
	const std::string before = written(writer.bytes());

	assertTrue(throws<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, R"({"q": ?})"_bson([&writer](SubDocument&) { writeDocument(writer, R"({"b": 2})"_bson); }));
	}));
	assertEqual(before, written(writer.bytes()));
}


void BuilderTest::testWriteDocumentSources()
{
	const std::string source = documentOf(R"({"a": 1, "b": 2})"_bson);
	const std::map<std::string, int> map{{"m", 3}};
	const Item item{4, "four", std::nullopt};
	const std::string empty = document([](Writer&) {});

	Writer writer;
	assertEqual(documentOf(R"({"c": 1})"_bson).size(), writeDocument(writer, [](SubDocument& members) { members.add("c", 1); }));
	writeDocument(writer, viewOf(source));
	writeDocument(writer, map);
	writeDocument(writer, item);
	writeDocument(writer, filtered(viewOf(source), only("b")));
	writeDocument(writer, std::pair<std::string, int>("p", 5));
	writeDocument(writer, Point{6, 7});
	assertEqual(empty.size(), writeDocument(writer, std::optional<DocumentView>()));
	assertEqual(empty.size(), writeDocument(writer, when(false, viewOf(source))));
	const std::string expected = documentOf(R"({"c": 1})"_bson) + source + documentOf(R"({"m": 3})"_bson) +
		documentOf(R"({"id": 4, "name": "four"})"_bson) + documentOf(R"({"b": 2})"_bson) + documentOf(R"({"p": 5})"_bson) +
		documentOf(R"({"x": 6, "y": 7})"_bson) + empty + empty;
	assertEqual(expected, written(writer.bytes()));

	assertTrue(throws<Poco::IOException>([&]
	{
		writeDocument(writer, [](SubDocument& members)
		{
			members.add("a", 1).add("big", std::string(1000, 'x'));
			throw Poco::IOException("callable");
		});
	}));
	assertEqual(expected, written(writer.bytes()));
	assertEqual("BSON writer is used while it is being written"s, thrownMessage<Poco::IllegalStateException>([&]
	{
		writeDocument(writer, [&writer](SubDocument&) { writeDocument(writer, [](SubDocument& other) { other.add("a", 1); }); });
	}));
	assertEqual(expected, written(writer.bytes()));
}


CppUnit::Test* BuilderTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("BuilderTest");

	CppUnit_addTest(pSuite, BuilderTest, testScalarValues);
	CppUnit_addTest(pSuite, BuilderTest, testIntegerWidths);
	CppUnit_addTest(pSuite, BuilderTest, testUnsignedAboveInt64Throws);
	CppUnit_addTest(pSuite, BuilderTest, testCharArrays);
	CppUnit_addTest(pSuite, BuilderTest, testByteRangesAsBinary);
	CppUnit_addTest(pSuite, BuilderTest, testVectorOfBool);
	CppUnit_addTest(pSuite, BuilderTest, testNullStringPointerThrows);
	CppUnit_addTest(pSuite, BuilderTest, testRunTimeNames);
	CppUnit_addTest(pSuite, BuilderTest, testTimePointOutOfRangeThrows);
	CppUnit_addTest(pSuite, BuilderTest, testWhen);
	CppUnit_addTest(pSuite, BuilderTest, testLazyWhenCalledOnlyIfTrue);
	CppUnit_addTest(pSuite, BuilderTest, testOptional);
	CppUnit_addTest(pSuite, BuilderTest, testVariant);
	CppUnit_addTest(pSuite, BuilderTest, testPairRanges);
	CppUnit_addTest(pSuite, BuilderTest, testRangesAndViews);
	CppUnit_addTest(pSuite, BuilderTest, testArrayOf);
	CppUnit_addTest(pSuite, BuilderTest, testFixedSizeArrayReservesItsBytes);
	CppUnit_addTest(pSuite, BuilderTest, testViewsAsValues);
	CppUnit_addTest(pSuite, BuilderTest, testInPlaceCallables);
	CppUnit_addTest(pSuite, BuilderTest, testLiteralsAsValues);
	CppUnit_addTest(pSuite, BuilderTest, testLiteralsInArrays);
	CppUnit_addTest(pSuite, BuilderTest, testExtendSources);
	CppUnit_addTest(pSuite, BuilderTest, testExtendFiltered);
	CppUnit_addTest(pSuite, BuilderTest, testOmittableSources);
	CppUnit_addTest(pSuite, BuilderTest, testValueBodies);
	CppUnit_addTest(pSuite, BuilderTest, testArrayExtendRenames);
	CppUnit_addTest(pSuite, BuilderTest, testPrecedence);
	CppUnit_addTest(pSuite, BuilderTest, testRecursiveFields);
	CppUnit_addTest(pSuite, BuilderTest, testConverterForms);
	CppUnit_addTest(pSuite, BuilderTest, testConverterWriteErrors);
	CppUnit_addTest(pSuite, BuilderTest, testDepthOfViews);
	CppUnit_addTest(pSuite, BuilderTest, testDepthOfExtend);
	CppUnit_addTest(pSuite, BuilderTest, testDepthOfCallables);
	CppUnit_addTest(pSuite, BuilderTest, testDepthOfConverterWrite);
	CppUnit_addTest(pSuite, BuilderTest, testDepthOfRecursiveFields);
	CppUnit_addTest(pSuite, BuilderTest, testViewIntoOpenDocumentRefused);
	CppUnit_addTest(pSuite, BuilderTest, testSelfWriteThroughCallable);
	CppUnit_addTest(pSuite, BuilderTest, testViewOfMemberAllowed);
	CppUnit_addTest(pSuite, BuilderTest, testSubBuilderReentry);
	CppUnit_addTest(pSuite, BuilderTest, testSubBuilderSameLevelReentry);
	CppUnit_addTest(pSuite, BuilderTest, testViewChangedRefused);
	CppUnit_addTest(pSuite, BuilderTest, testStrongGuarantee);
	CppUnit_addTest(pSuite, BuilderTest, testStrongGuaranteeOfSubBuilders);
	CppUnit_addTest(pSuite, BuilderTest, testWriteDocument);
	CppUnit_addTest(pSuite, BuilderTest, testWriteDocumentNestedThrows);
	CppUnit_addTest(pSuite, BuilderTest, testWriteDocumentSources);

	return pSuite;
}
