//
// DocumentViewTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "DocumentViewTest.h"
#include "TestDocuments.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/BSON/Writer.h"
#include "Poco/ByteOrder.h"
#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Timestamp.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <ctime>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>


using Poco::BSON::ArrayIndex;
using Poco::BSON::ArrayView;
using Poco::BSON::Binary;
using Poco::BSON::BSONTimestamp;
using Poco::BSON::Decimal128;
using Poco::BSON::DocumentView;
using Poco::BSON::ElementIterator;
using Poco::BSON::ElementType;
using Poco::BSON::ElementView;
using Poco::BSON::IsDocumentHandler;
using Poco::BSON::JavaScriptCode;
using Poco::BSON::MaxKey;
using Poco::BSON::MinKey;
using Poco::BSON::ObjectId;
using Poco::BSON::RegularExpression;
using Poco::BSON::Writer;
using namespace std::string_literals;


namespace {


class Recorder
	// A DocumentView::parse() handler that writes every call into its log.
{
public:
	Recorder() = default;
	Recorder(const Recorder&) = default;
	Recorder(Recorder&&) noexcept = default;
	Recorder& operator = (const Recorder&) = default;
	Recorder& operator = (Recorder&&) noexcept = default;
	~Recorder() = default;

	void onDouble(std::string_view name, double value);
	void onString(std::string_view name, std::string_view value);
	void onBinary(std::string_view name, std::span<const unsigned char> data, unsigned char subtype);
	void onBool(std::string_view name, bool value);
	void onDateTime(std::string_view name, Poco::Int64 milliseconds);
	void onNull(std::string_view name);
	void onInt32(std::string_view name, Poco::Int32 value);
	void onInt64(std::string_view name, Poco::Int64 value);
	void onOther(const ElementView& element);
	[[nodiscard]] Recorder beginDocument(std::string_view, const DocumentView&);
	void endDocument(std::string_view name, Recorder& child);
	[[nodiscard]] Recorder beginArray(std::string_view, const ArrayView&);
	void endArray(std::string_view name, Recorder& child);

	[[nodiscard]] const std::string& log() const;

private:
	void add(std::string_view name, const std::string& value);

	std::string _log;
};


void Recorder::onDouble(std::string_view name, double value)
{
	add(name, "double " + Poco::NumberFormatter::format(value));
}


void Recorder::onString(std::string_view name, std::string_view value)
{
	add(name, "string " + std::string(value));
}


void Recorder::onBinary(std::string_view name, std::span<const unsigned char> data, unsigned char subtype)
{
	add(name, "binary " + std::to_string(subtype) + " " + std::to_string(data.size()));
}


void Recorder::onBool(std::string_view name, bool value)
{
	add(name, value ? "bool true" : "bool false");
}


void Recorder::onDateTime(std::string_view name, Poco::Int64 milliseconds)
{
	add(name, "datetime " + std::to_string(milliseconds));
}


void Recorder::onNull(std::string_view name)
{
	add(name, "null");
}


void Recorder::onInt32(std::string_view name, Poco::Int32 value)
{
	add(name, "int32 " + std::to_string(value));
}


void Recorder::onInt64(std::string_view name, Poco::Int64 value)
{
	add(name, "int64 " + std::to_string(value));
}


void Recorder::onOther(const ElementView& element)
{
	add(element.name(), "other " + std::to_string(static_cast<int>(element.type())));
}


Recorder Recorder::beginDocument(std::string_view, const DocumentView&)
{
	return {};
}


void Recorder::endDocument(std::string_view name, Recorder& child)
{
	add(name, "{" + child._log + "}");
}


Recorder Recorder::beginArray(std::string_view, const ArrayView&)
{
	return {};
}


void Recorder::endArray(std::string_view name, Recorder& child)
{
	add(name, "[" + child._log + "]");
}


const std::string& Recorder::log() const
{
	return _log;
}


void Recorder::add(std::string_view name, const std::string& value)
{
	_log += std::string(name) + "=" + value + ";";
}


class ValueCounter
	// A DocumentView::parse() handler that counts the values of all levels: it
	// returns itself as the handler of nested documents and arrays.
{
public:
	ValueCounter() = default;
	ValueCounter(const ValueCounter&) = delete;
	ValueCounter(ValueCounter&&) = delete;
	ValueCounter& operator = (const ValueCounter&) = delete;
	ValueCounter& operator = (ValueCounter&&) = delete;
	~ValueCounter() = default;

	void onDouble(std::string_view, double);
	void onString(std::string_view, std::string_view);
	void onBinary(std::string_view, std::span<const unsigned char>, unsigned char);
	void onBool(std::string_view, bool);
	void onDateTime(std::string_view, Poco::Int64);
	void onNull(std::string_view);
	void onInt32(std::string_view, Poco::Int32);
	void onInt64(std::string_view, Poco::Int64);
	void onOther(const ElementView&);
	[[nodiscard]] ValueCounter& beginDocument(std::string_view, const DocumentView&);
	void endDocument(std::string_view, ValueCounter&);
	[[nodiscard]] ValueCounter& beginArray(std::string_view, const ArrayView&);
	void endArray(std::string_view, ValueCounter&);

	[[nodiscard]] std::size_t count() const;

private:
	std::size_t _count = 0;
};


void ValueCounter::onDouble(std::string_view, double)
{
	++_count;
}


void ValueCounter::onString(std::string_view, std::string_view)
{
	++_count;
}


void ValueCounter::onBinary(std::string_view, std::span<const unsigned char>, unsigned char)
{
	++_count;
}


void ValueCounter::onBool(std::string_view, bool)
{
	++_count;
}


void ValueCounter::onDateTime(std::string_view, Poco::Int64)
{
	++_count;
}


void ValueCounter::onNull(std::string_view)
{
	++_count;
}


void ValueCounter::onInt32(std::string_view, Poco::Int32)
{
	++_count;
}


void ValueCounter::onInt64(std::string_view, Poco::Int64)
{
	++_count;
}


void ValueCounter::onOther(const ElementView&)
{
	++_count;
}


ValueCounter& ValueCounter::beginDocument(std::string_view, const DocumentView&)
{
	return *this;
}


void ValueCounter::endDocument(std::string_view, ValueCounter&)
{
}


ValueCounter& ValueCounter::beginArray(std::string_view, const ArrayView&)
{
	return *this;
}


void ValueCounter::endArray(std::string_view, ValueCounter&)
{
}


std::size_t ValueCounter::count() const
{
	return _count;
}


class HandlerWithoutEndArray
	// Provides what IsDocumentHandler requires except endArray().
{
public:
	HandlerWithoutEndArray() = delete;
	~HandlerWithoutEndArray() = default;

	void onDouble(std::string_view, double);
	void onString(std::string_view, std::string_view);
	void onBinary(std::string_view, std::span<const unsigned char>, unsigned char);
	void onBool(std::string_view, bool);
	void onDateTime(std::string_view, Poco::Int64);
	void onNull(std::string_view);
	void onInt32(std::string_view, Poco::Int32);
	void onInt64(std::string_view, Poco::Int64);
	void onOther(const ElementView&);
	HandlerWithoutEndArray& beginDocument(std::string_view, const DocumentView&);
	void endDocument(std::string_view, HandlerWithoutEndArray&);
	HandlerWithoutEndArray& beginArray(std::string_view, const ArrayView&);
};


static_assert(IsDocumentHandler<Recorder>, "a handler whose beginDocument() returns a value satisfies IsDocumentHandler");
static_assert(IsDocumentHandler<ValueCounter>, "a handler whose beginDocument() returns a reference satisfies IsDocumentHandler");
static_assert(!IsDocumentHandler<HandlerWithoutEndArray>, "a handler without endArray() does not satisfy IsDocumentHandler");


template <typename V, typename F>
[[nodiscard]] consteval bool forEachTakes()
	// Returns true if forEach() of the view V takes a visitor F.
{
	return requires (const V& view, F visit) { view.forEach(visit); };
}

static_assert(forEachTakes<DocumentView, void (*)(const ElementView&)>());
static_assert(forEachTakes<DocumentView, bool (*)(const ElementView&)>());
static_assert(!forEachTakes<DocumentView, int (*)(const ElementView&)>());
static_assert(!forEachTakes<DocumentView, void (*)(int)>());
static_assert(forEachTakes<ArrayView, void (*)(const ElementView&)>());
static_assert(forEachTakes<ArrayView, bool (*)(const ElementView&)>());
static_assert(!forEachTakes<ArrayView, int (*)(const ElementView&)>());
static_assert(!forEachTakes<ArrayView, void (*)(int)>());


std::string everyType()
	// A document with an element of every type that ElementType lists.
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	appendEveryType(writer, nullptr);
	const std::size_t inner = writer.beginDocument("doc");
	writer.appendInt32("i", 1);
	writer.endDocument(inner);
	const std::size_t array = writer.beginArray("arr");
	ArrayIndex index;
	writer.appendString(index.name(), "x");
	index.next();
	writer.appendBool(index.name(), true);
	writer.endDocument(array);
	writer.endDocument(start);
	return {writer.bytes().data(), writer.bytes().size()};
}


std::string document(const std::string& elements)
	// A document of the elements with a correct size field and terminator.
{
	const Poco::Int32 size = Poco::ByteOrder::toLittleEndian(static_cast<Poco::Int32>(elements.size() + Poco::BSON::MIN_DOCUMENT_SIZE));
	std::string result(Poco::BSON::Impl::INT32_SIZE, '\0');
	std::memcpy(result.data(), &size, sizeof(size));
	return result + elements + '\0';
}


ElementView elementNamed(const DocumentView& view, std::string_view name)
	// The first element with the name; a missing one fails the test.
{
	const std::optional<ElementView> element = view.find(name);
	if (!element.has_value())
		throw Poco::NotFoundException(std::string(name));
	return *element;
}


template <typename E>
bool parseThrows(const char* data, std::size_t available)
	// Returns true if constructing the view or parsing it throws E.
{
	try
	{
		const DocumentView view(data, available);
		Recorder recorder;
		view.parse(recorder);
	}
	catch (E&)
	{
		return true;
	}
	return false;
}


template <typename E>
bool parseThrows(const std::string& bytes)
{
	return parseThrows<E>(bytes.data(), bytes.size());
}


template <typename T>
bool isTypeAgreesWithExtract(const ElementView& element, std::size_t& types)
	// Returns true if isType<T>() is true exactly when extract<T>() does not throw;
	// counts the T for which it is true in types.
{
	const bool extracted = !throws<Poco::BadCastException>([&element] { return element.extract<T>(); });
	if (extracted)
		++types;
	return element.isType<T>() == extracted;
}


std::string numbers()
	// A document of numbers at the limits of the integer and floating-point types.
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	writer.appendInt32("int8Max", 127);
	writer.appendInt32("int8MaxPlusOne", 128);
	writer.appendInt32("int8Min", -128);
	writer.appendInt32("int8MinMinusOne", -129);
	writer.appendInt32("uint8Max", 255);
	writer.appendInt32("uint8MaxPlusOne", 256);
	writer.appendInt32("minusOne", -1);
	writer.appendInt32("twoTo24", 1 << 24);
	writer.appendInt32("twoTo24PlusOne", (1 << 24) + 1);
	writer.appendInt32("int32Max", std::numeric_limits<Poco::Int32>::max());
	writer.appendInt32("int32Min", std::numeric_limits<Poco::Int32>::min());
	writer.appendInt64("int64Five", 5);
	writer.appendInt64("int32MaxPlusOne", Poco::Int64{std::numeric_limits<Poco::Int32>::max()} + 1);
	writer.appendInt64("int32MinMinusOne", Poco::Int64{std::numeric_limits<Poco::Int32>::min()} - 1);
	writer.appendInt64("uint32Max", Poco::Int64{std::numeric_limits<Poco::UInt32>::max()});
	writer.appendInt64("uint32MaxPlusOne", Poco::Int64{std::numeric_limits<Poco::UInt32>::max()} + 1);
	writer.appendInt64("twoTo53", Poco::Int64{1} << 53);
	writer.appendInt64("twoTo53PlusOne", (Poco::Int64{1} << 53) + 1);
	writer.appendInt64("threeTimesTwoTo60", Poco::Int64{3} << 60);
	writer.appendInt64("int64Max", std::numeric_limits<Poco::Int64>::max());
	writer.appendInt64("int64Min", std::numeric_limits<Poco::Int64>::min());
	writer.appendDouble("int8MaxFraction", 127.9);
	writer.appendDouble("int8MaxDouble", 127.0);
	writer.appendDouble("int8MaxPlusOneDouble", 128.0);
	writer.appendDouble("int8MinDouble", -128.0);
	writer.appendDouble("int8MinFraction", -128.5);
	writer.appendDouble("uint8MaxFraction", 255.5);
	writer.appendDouble("uint8MaxDouble", 255.0);
	writer.appendDouble("uint8MaxPlusOneDouble", 256.0);
	writer.appendDouble("minusHalf", -0.5);
	writer.appendDouble("minusZero", -0.0);
	writer.appendDouble("minusOneAndHalf", -1.5);
	writer.appendDouble("oneAndHalf", 1.5);
	writer.appendDouble("belowTwoTo63", 9223372036854774784.0);
	writer.appendDouble("twoTo63", 9223372036854775808.0);
	writer.appendDouble("belowTwoTo64", 18446744073709549568.0);
	writer.appendDouble("twoTo64", 18446744073709551616.0);
	writer.appendDouble("int64MinDouble", -9223372036854775808.0);
	writer.appendDouble("nan", std::numeric_limits<double>::quiet_NaN());
	writer.appendDouble("infinity", std::numeric_limits<double>::infinity());
	writer.appendDouble("minusInfinity", -std::numeric_limits<double>::infinity());
	writer.appendDouble("floatMax", std::numeric_limits<float>::max());
	writer.appendDouble("aboveFloatMax", 1e39);
	writer.appendDouble("belowFloatLowest", -1e39);
	writer.endDocument(start);
	return {writer.bytes().data(), writer.bytes().size()};
}


template <typename T>
bool convertThrowsRange(const DocumentView& view, std::string_view name)
	// Returns true if converting the element with the name to T throws a RangeException.
{
	const ElementView element = elementNamed(view, name);
	return throws<Poco::RangeException>([&element] { return element.convert<T>(); });
}


bool sameElement(const ElementView& first, const ElementView& second)
	// Returns true if both are the same element of the same bytes.
{
	return first.type() == second.type() &&
		first.name().data() == second.name().data() &&
		first.name().size() == second.name().size() &&
		first.value().data() == second.value().data() &&
		first.value().size() == second.value().size();
}


std::string arrays()
	// A document with the array "a" of an Int32, a string and a double, the document
	// "d" and the empty array "e".
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	const std::size_t array = writer.beginArray("a");
	ArrayIndex index;
	writer.appendInt32(index.name(), 10);
	index.next();
	writer.appendString(index.name(), "x");
	index.next();
	writer.appendDouble(index.name(), 2.5);
	writer.endDocument(array);
	const std::size_t inner = writer.beginDocument("d");
	writer.appendInt32("i", 1);
	writer.endDocument(inner);
	const std::size_t empty = writer.beginArray("e");
	writer.endDocument(empty);
	writer.endDocument(start);
	return {writer.bytes().data(), writer.bytes().size()};
}


template <typename T>
[[nodiscard]] std::string storedElement(const T& value)
	// A document with the element "v" whose value the write half of the traits of T stores;
	// empty, which no DocumentView accepts, if store() does not end after size() bytes.
{
	using Traits = Poco::BSON::Impl::ValueTraits<T>;
	const std::size_t valueSize = Traits::size(value);
	std::string document = "\0\0\0\0"s + static_cast<char>(Traits::TYPE) + "v\0"s;
	const std::size_t offset = document.size();
	document.resize(offset + valueSize + 1);
	if (Traits::store(document.data() + offset, value) != document.data() + offset + valueSize)
		return {};
	Poco::BSON::Impl::storeLittleEndian(document.data(), static_cast<Poco::Int32>(document.size()));
	return document;
}


template <typename T>
[[nodiscard]] T loaded(const std::string& document)
	// The value of the element "v" of document, as ElementView::extract<T>() reads it.
{
	return DocumentView(document.data(), document.size()).find("v").value().extract<T>();
}


} // namespace


DocumentViewTest::DocumentViewTest(const std::string& name): CppUnit::TestCase(name)
{
}


DocumentViewTest::~DocumentViewTest() = default;


void DocumentViewTest::setUp()
{
}


void DocumentViewTest::tearDown()
{
}


void DocumentViewTest::testExtractEveryType()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());

	assertEqual(1.5, elementNamed(view, "double").extract<double>());
	assertEqual("abc"s, std::string(elementNamed(view, "string").extract<std::string_view>()));
	assertEqual("abc"s, elementNamed(view, "string").extract<std::string>());

	const DocumentView doc = elementNamed(view, "doc").extract<DocumentView>();
	assertEqual(1, doc.count());
	assertEqual(1, elementNamed(doc, "i").extract<Poco::Int32>());

	const DocumentView arr = elementNamed(view, "arr").extract<DocumentView>();
	assertTrue(elementNamed(view, "arr").type() == ElementType::ARRAY);
	assertEqual("x"s, std::string(elementNamed(arr, "0").extract<std::string_view>()));
	assertTrue(elementNamed(arr, "1").extract<bool>());
	assertTrue(elementNamed(view, "arr").extract<ArrayView>().document() == arr);

	const ElementView bin = elementNamed(view, "bin");
	const std::span<const unsigned char> data = bin.extract<std::span<const unsigned char>>();
	assertTrue(std::ranges::equal(data, std::array<unsigned char, 3>{1, 2, 3}));
	assertTrue(bin.binarySubtype() == Binary::SUBTYPE_GENERIC);
	const Binary binary = bin.extract<Binary>();
	assertTrue(std::ranges::equal(std::span(binary.buffer().begin(), binary.buffer().size()), data));
	assertTrue(binary.subtype() == Binary::SUBTYPE_GENERIC);

	assertTrue(elementNamed(view, "uuid").extract<Poco::UUID>() == Poco::UUID("550e8400-e29b-41d4-a716-446655440000"));
	assertEqual("507f1f77bcf86cd799439011"s, elementNamed(view, "oid").extract<ObjectId>().toString());
	assertTrue(elementNamed(view, "bool").extract<bool>());
	assertTrue(elementNamed(view, "date").extract<Poco::Timestamp>() == Poco::Timestamp(1700000000123000));
	assertTrue(elementNamed(view, "null").type() == ElementType::NULL_VALUE);
	assertTrue(elementNamed(view, "null").value().empty());
	assertEqual("^a.*"s, std::string(elementNamed(view, "regex").regexPattern()));
	assertEqual("i"s, std::string(elementNamed(view, "regex").regexOptions()));
	const RegularExpression regex = elementNamed(view, "regex").extract<RegularExpression>();
	assertEqual("^a.*"s, regex.getPattern());
	assertEqual("i"s, regex.getOptions());
	assertEqual("x = 1"s, elementNamed(view, "js").extract<JavaScriptCode>().getCode());
	assertEqual(-7, elementNamed(view, "int32").extract<Poco::Int32>());

	const BSONTimestamp timestamp = elementNamed(view, "ts").extract<BSONTimestamp>();
	assertEqual(static_cast<std::time_t>(1700000000), timestamp.ts.epochTime());
	assertEqual(7, timestamp.inc);

	assertEqual(Poco::Int64{1} << 40, elementNamed(view, "int64").extract<Poco::Int64>());
	assertTrue(elementNamed(view, "dec").extract<Decimal128>() == Decimal128::fromString("1.5"));
	assertTrue(elementNamed(view, "max").isType<MaxKey>());
	assertTrue(!throws<Poco::BadCastException>([&] { return elementNamed(view, "max").extract<MaxKey>(); }));
	assertTrue(elementNamed(view, "min").isType<MinKey>());
	assertTrue(!throws<Poco::BadCastException>([&] { return elementNamed(view, "min").extract<MinKey>(); }));
}


void DocumentViewTest::testParseEveryType()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());
	Recorder recorder;
	view.parse(recorder);
	assertEqual(
		"double=double 1.5;string=string abc;"
		"bin=binary 0 3;uuid=binary 4 16;oid=other 7;bool=bool true;date=datetime 1700000000123;"
		"null=null;regex=other 11;js=other 13;int32=int32 -7;ts=other 17;int64=int64 1099511627776;"
		"dec=other 19;max=other 127;min=other 255;doc={i=int32 1;};arr=[0=string x;1=bool true;];"s,
		recorder.log());
}


void DocumentViewTest::testFind()
{
	const std::string bytes = document("\x10" "a\0" "\x01\0\0\0" "\x10" "b\0" "\x02\0\0\0" "\x10" "a\0" "\x03\0\0\0"s);
	const DocumentView view(bytes.data(), bytes.size());

	const std::optional<ElementView> b = view.find("b");
	assertTrue(b.has_value());
	assertEqual(2, b->extract<Poco::Int32>());

	const std::optional<ElementView> a = view.find("a");
	assertTrue(a.has_value());
	assertEqual(1, a->extract<Poco::Int32>());

	assertTrue(!view.find("c").has_value());
	assertTrue(!view.find("").has_value());
}


void DocumentViewTest::testForEachOrder()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());
	std::string names;
	view.forEach([&names](const ElementView& element) { names += std::string(element.name()) + ","; });
	assertEqual("double,string,bin,uuid,oid,bool,date,null,regex,js,int32,ts,int64,dec,max,min,doc,arr,"s, names);
}


void DocumentViewTest::testForEachKeepsTheViewItStarted()
{
	const std::string bytes = everyType();
	const std::string empty = document(""s);
	DocumentView view(bytes.data(), bytes.size());
	std::size_t visited = 0;
	view.forEach([&](const ElementView&)
	{
		++visited;
		view = DocumentView(empty.data(), empty.size());
	});
	assertEqual(18, visited);
}


void DocumentViewTest::testForEachPassesConstElement()
{
	struct ConstElementVisitor
	{
		std::size_t& visited;
		void operator () (const ElementView&) const { ++visited; }
		void operator () (ElementView&&) const = delete;
	};

	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());
	std::size_t visited = 0;
	view.forEach(ConstElementVisitor{visited});
	assertEqual(18, visited);
}


void DocumentViewTest::testForEachStopsWhenVisitReturnsFalse()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());
	std::size_t visited = 0;
	view.forEach([&visited](const ElementView&) { return ++visited < 3; });
	assertEqual(3, visited);

	visited = 0;
	view.forEach([&visited](const ElementView&) { ++visited; return true; });
	assertEqual(18, visited);

	visited = 0;
	view.forEach([&visited](const ElementView&) { ++visited; });
	assertEqual(18, visited);

	// The element after the one that ends the traversal is not read.
	const std::string malformed = document("\x10" "a\0" "\x01\0\0\0" "\x02" "s\0" "\x10\0\0\0" "abc\0"s);
	visited = 0;
	DocumentView(malformed.data(), malformed.size()).forEach([&visited](const ElementView&) { ++visited; return false; });
	assertEqual(1, visited);
}


void DocumentViewTest::testHandlerReturnsReference()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());
	ValueCounter counter;
	view.parse(counter);
	// 16 values at the top level, one in "doc" and two in "arr".
	assertEqual(19, counter.count());
}


void DocumentViewTest::testFindBeforeMalformedElement()
{
	const std::string bytes = document("\x10" "a\0" "\x01\0\0\0" "\x02" "s\0" "\x10\0\0\0" "abc\0"s);
	const DocumentView view(bytes.data(), bytes.size());
	assertEqual(1, elementNamed(view, "a").extract<Poco::Int32>());

	try
	{
		assertEqual(2, view.count());
		fail("count() must check every element");
	}
	catch (Poco::DataFormatException&)
	{
	}

	std::string names;
	try
	{
		view.forEach([&names](const ElementView& element) { names += std::string(element.name()) + ","; });
		fail("forEach() must check every element");
	}
	catch (Poco::DataFormatException&)
	{
	}
	assertEqual("a,"s, names);
}


void DocumentViewTest::testCountAndEmpty()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());
	assertEqual(18, view.count());
	assertTrue(!view.empty());

	const std::string emptyBytes = document("");
	const DocumentView empty(emptyBytes.data(), emptyBytes.size());
	assertEqual(0, empty.count());
	assertTrue(empty.empty());
	assertTrue(!empty.find("a").has_value());
}


void DocumentViewTest::testEquality()
{
	const std::string bytes = everyType();
	const std::string copy = bytes + "trailing";
	const std::string other = document("\x0a" "n\0"s);
	const std::string sameSize = document("\x0a" "m\0"s);

	const DocumentView view(bytes.data(), bytes.size());
	assertTrue(view == DocumentView(copy.data(), copy.size()));
	assertTrue(view != DocumentView(other.data(), other.size()));
	assertTrue(DocumentView(other.data(), other.size()) != DocumentView(sameSize.data(), sameSize.size()));
}


void DocumentViewTest::testNestedDocumentsAndArrays()
{
	const std::string bytes = document(
		"\x03" "d\0" "\x14\0\0\0" "\x04" "a\0" "\x0c\0\0\0" "\x10" "0\0" "\x05\0\0\0" "\0" "\0"s);
	const DocumentView view(bytes.data(), bytes.size());

	const DocumentView outer = elementNamed(view, "d").extract<DocumentView>();
	assertEqual(outer.size(), elementNamed(view, "d").value().size());
	const DocumentView array = elementNamed(outer, "a").extract<DocumentView>();
	assertEqual(5, elementNamed(array, "0").extract<Poco::Int32>());

	Recorder recorder;
	view.parse(recorder);
	assertEqual("d={a=[0=int32 5;];};"s, recorder.log());
}


void DocumentViewTest::testTrailingBytesAllowed()
{
	const std::string bytes = everyType();
	const std::string withTrailing = bytes + "\x01\x02\x03"s;
	const DocumentView view(withTrailing.data(), withTrailing.size());
	assertEqual(bytes.size(), view.size());
	assertEqual(18, view.count());
	assertTrue(!parseThrows<Poco::Exception>(withTrailing));
}


void DocumentViewTest::testFewerThanFiveBytesAvailable()
{
	const std::string bytes = document("");
	for (std::size_t available = 0; available < Poco::BSON::MIN_DOCUMENT_SIZE; ++available)
		assertTrue(parseThrows<Poco::DataFormatException>(bytes.data(), available));
	assertTrue(parseThrows<Poco::DataFormatException>(nullptr, 0));
}


void DocumentViewTest::testSizeFieldTooSmall()
{
	assertTrue(parseThrows<Poco::DataFormatException>("\x04\0\0\0" "\0"s));
}


void DocumentViewTest::testSizeFieldNegative()
{
	assertTrue(parseThrows<Poco::DataFormatException>("\xff\xff\xff\xff" "\0"s));
}


void DocumentViewTest::testSizeFieldLargerThanAvailable()
{
	assertTrue(parseThrows<Poco::DataFormatException>("\x06\0\0\0" "\0"s));
}


void DocumentViewTest::testMissingTerminator()
{
	assertTrue(parseThrows<Poco::DataFormatException>("\x05\0\0\0" "\x01"s));
	assertTrue(parseThrows<Poco::DataFormatException>("\x08\0\0\0" "\x0a" "n\0" "\x01"s));
}


void DocumentViewTest::testElementTypeZeroBeforeEnd()
{
	assertTrue(parseThrows<Poco::DataFormatException>("\x0a\0\0\0" "\0" "abcd" "\0"s));
}


void DocumentViewTest::testElementNameNotTerminated()
{
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x0a" "abc"s)));
}


void DocumentViewTest::testStringLengthZero()
{
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x02" "s\0" "\0\0\0\0" "\0"s)));
}


void DocumentViewTest::testStringLengthNegative()
{
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x02" "s\0" "\xff\xff\xff\xff" "x\0"s)));
}


void DocumentViewTest::testStringPastEnd()
{
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x02" "s\0" "\x10\0\0\0" "abc\0"s)));
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x02" "s\0" "\x04\0"s)));
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x0d" "j\0" "\x10\0\0\0" "abc\0"s)));
}


void DocumentViewTest::testStringNotTerminated()
{
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x02" "s\0" "\x04\0\0\0" "abcd"s)));
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x0d" "j\0" "\x04\0\0\0" "abcd"s)));
}


void DocumentViewTest::testBinaryLengthNegative()
{
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x05" "b\0" "\xff\xff\xff\xff"s)));
}


void DocumentViewTest::testBinaryPastEnd()
{
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x05" "b\0" "\x10\0\0\0" "\0" "abc"s)));
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x05" "b\0" "\0\0\0\0"s)));
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x05" "b\0" "\0\0"s)));
}


void DocumentViewTest::testOldBinaryInnerLength()
{
	const std::string wrongInnerLength = document("\x05" "b\0" "\x07\0\0\0" "\x02" "\x04\0\0\0" "\x01\x02\x03"s);
	assertTrue(parseThrows<Poco::DataFormatException>(wrongInnerLength));
	const DocumentView view(wrongInnerLength.data(), wrongInnerLength.size());
	try
	{
		assertTrue(view.find("b").has_value());
		fail("find() must check the inner length field");
	}
	catch (Poco::DataFormatException&)
	{
	}

	assertTrue(parseThrows<Poco::DataFormatException>(document("\x05" "b\0" "\x03\0\0\0" "\x02" "\x01\x02\x03"s)));
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x05" "b\0" "\0\0\0\0" "\x02"s)));

	// The other subtypes have no inner length field.
	const std::string generic = document("\x05" "b\0" "\x03\0\0\0" "\0" "\x01\x02\x03"s);
	const DocumentView genericView(generic.data(), generic.size());
	assertTrue(std::ranges::equal(elementNamed(genericView, "b").extract<std::span<const unsigned char>>(), std::array<unsigned char, 3>{1, 2, 3}));
}


void DocumentViewTest::testNestedDocumentPastParent()
{
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x03" "d\0" "\x20\0\0\0" "\x10" "i\0" "\x01\0\0\0" "\0"s)));
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x04" "a\0" "\x0c\0\0\0" "\x10" "0\0" "\x01\0\0\0" "\x01"s)));
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x03" "d\0" "\x04\0\0\0" "\0"s)));
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x03" "d\0" "\x05\0"s)));
}


void DocumentViewTest::testRegexPatternNotTerminated()
{
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x0b" "r\0" "abc"s)));
}


void DocumentViewTest::testRegexOptionsNotTerminated()
{
	assertTrue(parseThrows<Poco::DataFormatException>(document("\x0b" "r\0" "abc\0" "i"s)));
}


void DocumentViewTest::testFixedSizeValuesCutOff()
{
	struct FixedSize
	{
		char type;
		std::size_t size;
	};
	static constexpr std::array<FixedSize, 8> FIXED_SIZES = {{
		{'\x01', 8}, {'\x07', 12}, {'\x08', 1}, {'\x09', 8}, {'\x10', 4}, {'\x11', 8}, {'\x12', 8}, {'\x13', 16}
	}};
	for (const FixedSize& fixed: FIXED_SIZES)
	{
		const std::string complete = document(fixed.type + "v\0"s + std::string(fixed.size, 'x'));
		assertTrue(!parseThrows<Poco::Exception>(complete));
		const std::string cutOff = document(fixed.type + "v\0"s + std::string(fixed.size - 1, 'x'));
		assertTrue(parseThrows<Poco::DataFormatException>(cutOff));
	}
}


void DocumentViewTest::testUnsupportedTypes()
{
	static constexpr std::array<char, 5> UNSUPPORTED_TYPES = {'\x06', '\x0c', '\x0e', '\x0f', '\x42'};
	for (const char type: UNSUPPORTED_TYPES)
	{
		const std::string bytes = document("\x10" "a\0" "\x01\0\0\0"s + type + "u\0" "\x01\0\0\0" "x\0"s);
		const DocumentView view(bytes.data(), bytes.size());
		assertEqual(1, elementNamed(view, "a").extract<Poco::Int32>());
		try
		{
			assertEqual(2, view.count());
			fail("an element of a deprecated or unknown type must throw");
		}
		catch (Poco::NotImplementedException&)
		{
		}
	}
}


void DocumentViewTest::testDepthLimit()
{
	assertTrue(!parseThrows<Poco::Exception>(nested(Poco::BSON::MAX_DEPTH, ElementType::DOCUMENT)));
	assertTrue(parseThrows<Poco::DataFormatException>(nested(Poco::BSON::MAX_DEPTH + 1, ElementType::DOCUMENT)));
}


void DocumentViewTest::testBadCast()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());
	const ElementView null = elementNamed(view, "null");

	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<DocumentView>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<double>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<std::string_view>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<std::span<const unsigned char>>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.binarySubtype(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<Poco::UUID>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<ObjectId>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<bool>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<Poco::Timestamp>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.regexPattern(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.regexOptions(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<JavaScriptCode>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<Poco::Int32>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<BSONTimestamp>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<Poco::Int64>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<Decimal128>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<std::string>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<Binary>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<ArrayView>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<RegularExpression>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<MinKey>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return null.extract<MaxKey>(); }));

	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "int32").extract<Poco::Int64>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "int64").extract<Poco::Int32>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "js").extract<std::string_view>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "string").extract<JavaScriptCode>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "date").extract<BSONTimestamp>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "doc").extract<ArrayView>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "min").extract<MaxKey>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "max").extract<MinKey>(); }));
	assertTrue(!elementNamed(view, "doc").isType<ArrayView>());
	assertTrue(elementNamed(view, "arr").isType<DocumentView>());

	try
	{
		assertEqual(-7.0, elementNamed(view, "int32").extract<double>());
		fail("extract() of another type must throw");
	}
	catch (Poco::BadCastException& exc)
	{
		assertMessageEquals("Bad cast exception: BSON element int32 of type 0x10 is not a double", exc.displayText());
	}
}


void DocumentViewTest::testIsTypeAgreesWithExtract()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());
	std::size_t types = 0;
	view.forEach([this, &types](const ElementView& element)
	{
		assertTrue(isTypeAgreesWithExtract<double>(element, types));
		assertTrue(isTypeAgreesWithExtract<Poco::Int32>(element, types));
		assertTrue(isTypeAgreesWithExtract<Poco::Int64>(element, types));
		assertTrue(isTypeAgreesWithExtract<bool>(element, types));
		assertTrue(isTypeAgreesWithExtract<std::string_view>(element, types));
		assertTrue(isTypeAgreesWithExtract<std::string>(element, types));
		assertTrue(isTypeAgreesWithExtract<Poco::Timestamp>(element, types));
		assertTrue(isTypeAgreesWithExtract<ObjectId>(element, types));
		assertTrue(isTypeAgreesWithExtract<Decimal128>(element, types));
		assertTrue(isTypeAgreesWithExtract<BSONTimestamp>(element, types));
		assertTrue(isTypeAgreesWithExtract<Poco::UUID>(element, types));
		assertTrue(isTypeAgreesWithExtract<std::span<const unsigned char>>(element, types));
		assertTrue(isTypeAgreesWithExtract<Binary>(element, types));
		assertTrue(isTypeAgreesWithExtract<DocumentView>(element, types));
		assertTrue(isTypeAgreesWithExtract<ArrayView>(element, types));
		assertTrue(isTypeAgreesWithExtract<RegularExpression>(element, types));
		assertTrue(isTypeAgreesWithExtract<JavaScriptCode>(element, types));
		assertTrue(isTypeAgreesWithExtract<MinKey>(element, types));
		assertTrue(isTypeAgreesWithExtract<MaxKey>(element, types));
	});
	// One type for each element, two for the string, the binary data and the array,
	// three for the UUID and none for null.
	assertEqual(22, types);
}


void DocumentViewTest::testBoolOtherThanZeroIsTrue()
{
	const std::string bytes = document("\x08" "t\0" "\x02" "\x08" "f\0" "\0"s);
	const DocumentView view(bytes.data(), bytes.size());
	assertTrue(elementNamed(view, "t").extract<bool>());
	assertTrue(!elementNamed(view, "f").extract<bool>());
}


void DocumentViewTest::testUUIDSubtypeAndSize()
{
	static constexpr std::array<unsigned char, 16> SIXTEEN = {};
	static constexpr std::array<unsigned char, 3> THREE = {1, 2, 3};

	Writer writer;
	const std::size_t start = writer.beginDocument();
	writer.appendBinary("generic", SIXTEEN, Binary::SUBTYPE_GENERIC);
	writer.appendBinary("oldUUID", SIXTEEN, Binary::SUBTYPE_UUID_OLD);
	writer.appendBinary("short", THREE, Binary::SUBTYPE_UUID);
	writer.endDocument(start);
	const DocumentView view(writer.bytes());

	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "generic").extract<Poco::UUID>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "oldUUID").extract<Poco::UUID>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "short").extract<Poco::UUID>(); }));
	assertEqual(3, elementNamed(view, "short").extract<std::span<const unsigned char>>().size());
	assertTrue(!elementNamed(view, "generic").isType<Poco::UUID>());
	assertTrue(!elementNamed(view, "oldUUID").isType<Poco::UUID>());
	assertTrue(!elementNamed(view, "short").isType<Poco::UUID>());
	assertTrue(elementNamed(view, "short").isType<std::span<const unsigned char>>());
}


void DocumentViewTest::testDateTimeClamped()
{
	const std::string bytes = document(
		"\x09" "max\0" "\xff\xff\xff\xff\xff\xff\xff\x7f"
		"\x09" "min\0" "\0\0\0\0\0\0\0\x80"s);
	const DocumentView view(bytes.data(), bytes.size());

	assertTrue(elementNamed(view, "max").extract<Poco::Timestamp>() == Poco::DateTime(9999, 12, 31, 23, 59, 59, 999, 999).timestamp());
	assertTrue(elementNamed(view, "min").extract<Poco::Timestamp>() == Poco::DateTime(-4713, 1, 1).timestamp());
}


void DocumentViewTest::testTruncatedDocuments()
{
	const std::string bytes = everyType();
	for (std::size_t length = 0; length < bytes.size(); ++length)
	{
		// An exact allocation, so that a sanitizer reports a read past the prefix.
		const auto pPrefix = std::make_unique<char[]>(length);
		std::copy_n(bytes.data(), length, pPrefix.get());
		assertTrue(parseThrows<Poco::DataFormatException>(pPrefix.get(), length));

		if (length >= Poco::BSON::Impl::INT32_SIZE)
		{
			const Poco::Int32 size = Poco::ByteOrder::toLittleEndian(static_cast<Poco::Int32>(length));
			std::memcpy(pPrefix.get(), &size, sizeof(size));
			assertTrue(parseThrows<Poco::DataFormatException>(pPrefix.get(), length) ||
				parseThrows<Poco::NotImplementedException>(pPrefix.get(), length));
		}
	}
}


void DocumentViewTest::testExistsGetAndIsType()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());

	assertTrue(view.exists("int32"));
	assertTrue(!view.exists("missing"));

	assertEqual(-7, view.get<Poco::Int32>("int32"));
	assertEqual("abc"s, view.get<std::string>("string"));
	assertEqual(1, view.get<DocumentView>("doc").count());
	assertEqual(2, view.get<ArrayView>("arr").count());
	assertTrue(throws<Poco::BadCastException>([&] { return view.get<Poco::Int64>("int32"); }));
	try
	{
		assertEqual(0, view.get<Poco::Int32>("missing"));
		fail("get() of a missing element must throw");
	}
	catch (Poco::NotFoundException& exc)
	{
		assertMessageEquals("Not found: BSON document has no element missing", exc.displayText());
	}

	assertEqual(-7, view.get<Poco::Int32>("int32", 5));
	assertEqual(5, view.get<Poco::Int32>("missing", 5));
	assertEqual(5, view.get<Poco::Int32>("int64", 5));
	assertEqual("x"s, std::string(view.get<std::string_view>("int32", "x")));

	assertTrue(view.isType<Poco::Int32>("int32"));
	assertTrue(!view.isType<Poco::Int64>("int32"));
	assertTrue(!view.isType<Poco::Int32>("missing"));
}


void DocumentViewTest::testGetReturnsFirstElementOfName()
{
	const std::string bytes = document("\x10" "a\0" "\x01\0\0\0" "\x02" "a\0" "\x02\0\0\0" "x\0"s);
	const DocumentView view(bytes.data(), bytes.size());
	assertEqual(1, view.get<Poco::Int32>("a"));
	assertTrue(throws<Poco::BadCastException>([&] { return view.get<std::string_view>("a"); }));
	assertEqual("y"s, std::string(view.get<std::string_view>("a", "y")));
	assertTrue(!view.isType<std::string_view>("a"));
}


void DocumentViewTest::testConvertIntegerToInteger()
{
	const std::string bytes = numbers();
	const DocumentView view(bytes.data(), bytes.size());

	assertEqual(127, elementNamed(view, "int8Max").convert<Poco::Int8>());
	assertTrue(convertThrowsRange<Poco::Int8>(view, "int8MaxPlusOne"));
	assertEqual(-128, elementNamed(view, "int8Min").convert<Poco::Int8>());
	assertTrue(convertThrowsRange<Poco::Int8>(view, "int8MinMinusOne"));
	assertTrue(convertThrowsRange<Poco::Int8>(view, "int64Max"));
	assertTrue(convertThrowsRange<Poco::Int8>(view, "int64Min"));

	assertEqual(255, elementNamed(view, "uint8Max").convert<Poco::UInt8>());
	assertTrue(convertThrowsRange<Poco::UInt8>(view, "uint8MaxPlusOne"));
	assertTrue(convertThrowsRange<Poco::UInt8>(view, "minusOne"));

	assertEqual(128, elementNamed(view, "int8MaxPlusOne").convert<Poco::Int16>());
	assertTrue(convertThrowsRange<Poco::Int16>(view, "int32Max"));

	assertEqual(std::numeric_limits<Poco::Int32>::max(), elementNamed(view, "int32Max").convert<Poco::Int32>());
	assertEqual(std::numeric_limits<Poco::Int32>::min(), elementNamed(view, "int32Min").convert<Poco::Int32>());
	assertEqual(5, elementNamed(view, "int64Five").convert<Poco::Int32>());
	assertTrue(convertThrowsRange<Poco::Int32>(view, "int32MaxPlusOne"));
	assertTrue(convertThrowsRange<Poco::Int32>(view, "int32MinMinusOne"));

	assertEqual(std::numeric_limits<Poco::UInt32>::max(), elementNamed(view, "uint32Max").convert<Poco::UInt32>());
	assertTrue(convertThrowsRange<Poco::UInt32>(view, "uint32MaxPlusOne"));
	assertTrue(convertThrowsRange<Poco::UInt32>(view, "minusOne"));

	assertEqual(std::numeric_limits<Poco::Int64>::max(), elementNamed(view, "int64Max").convert<Poco::Int64>());
	assertEqual(std::numeric_limits<Poco::Int64>::min(), elementNamed(view, "int64Min").convert<Poco::Int64>());
	assertEqual(std::numeric_limits<Poco::Int32>::min(), elementNamed(view, "int32Min").convert<Poco::Int64>());

	assertEqual(std::numeric_limits<Poco::Int64>::max(), elementNamed(view, "int64Max").convert<Poco::UInt64>());
	assertTrue(convertThrowsRange<Poco::UInt64>(view, "minusOne"));
	assertTrue(convertThrowsRange<Poco::UInt64>(view, "int64Min"));

	try
	{
		assertEqual(0, elementNamed(view, "int8MaxPlusOne").convert<Poco::Int8>());
		fail("convert() of a value outside the range must throw");
	}
	catch (Poco::RangeException& exc)
	{
		assertMessageEquals("Out of range: BSON element int8MaxPlusOne value 128 is outside the range of the requested type", exc.displayText());
	}
}


void DocumentViewTest::testConvertDoubleToInteger()
{
	const std::string bytes = numbers();
	const DocumentView view(bytes.data(), bytes.size());

	assertTrue(convertThrowsRange<Poco::Int8>(view, "int8MaxFraction"));
	assertEqual(127, elementNamed(view, "int8MaxDouble").convert<Poco::Int8>());
	assertTrue(convertThrowsRange<Poco::Int8>(view, "int8MaxPlusOneDouble"));
	assertEqual(-128, elementNamed(view, "int8MinDouble").convert<Poco::Int8>());
	assertTrue(convertThrowsRange<Poco::Int8>(view, "int8MinFraction"));

	assertTrue(convertThrowsRange<Poco::UInt8>(view, "uint8MaxFraction"));
	assertEqual(255, elementNamed(view, "uint8MaxDouble").convert<Poco::UInt8>());
	assertTrue(convertThrowsRange<Poco::UInt8>(view, "uint8MaxPlusOneDouble"));
	assertTrue(convertThrowsRange<Poco::UInt8>(view, "minusHalf"));
	assertEqual(0, elementNamed(view, "minusZero").convert<Poco::UInt8>());

	assertEqual(-1, elementNamed(view, "minusOneAndHalf").convert<Poco::Int32>());
	assertEqual(1, elementNamed(view, "oneAndHalf").convert<Poco::Int64>());

	assertEqual(Poco::Int64{9223372036854774784}, elementNamed(view, "belowTwoTo63").convert<Poco::Int64>());
	assertTrue(convertThrowsRange<Poco::Int64>(view, "twoTo63"));
	assertEqual(std::numeric_limits<Poco::Int64>::min(), elementNamed(view, "int64MinDouble").convert<Poco::Int64>());
	assertEqual(Poco::UInt64{1} << 63, elementNamed(view, "twoTo63").convert<Poco::UInt64>());
	assertEqual(Poco::UInt64{18446744073709549568u}, elementNamed(view, "belowTwoTo64").convert<Poco::UInt64>());
	assertTrue(convertThrowsRange<Poco::UInt64>(view, "twoTo64"));

	for (const std::string_view name: {"nan", "infinity", "minusInfinity"})
	{
		assertTrue(convertThrowsRange<Poco::Int32>(view, name));
		assertTrue(convertThrowsRange<Poco::Int64>(view, name));
		assertTrue(convertThrowsRange<Poco::UInt64>(view, name));
	}

	try
	{
		assertEqual(0, elementNamed(view, "int8MaxFraction").convert<Poco::Int8>());
		fail("convert() of a value outside the range must throw");
	}
	catch (Poco::RangeException& exc)
	{
		assertMessageEquals("Out of range: BSON element int8MaxFraction value 127.9 is outside the range of the requested type", exc.displayText());
	}
}


void DocumentViewTest::testConvertToFloatingPoint()
{
	const std::string bytes = numbers();
	const DocumentView view(bytes.data(), bytes.size());

	assertEqual(16777216.0f, elementNamed(view, "twoTo24").convert<float>());
	assertTrue(convertThrowsRange<float>(view, "twoTo24PlusOne"));
	assertTrue(convertThrowsRange<float>(view, "int32Max"));
	assertEqual(-2147483648.0f, elementNamed(view, "int32Min").convert<float>());
	assertEqual(3.0f * 1152921504606846976.0f, elementNamed(view, "threeTimesTwoTo60").convert<float>());

	assertEqual(2147483647.0, elementNamed(view, "int32Max").convert<double>());
	assertEqual(9007199254740992.0, elementNamed(view, "twoTo53").convert<double>());
	assertTrue(convertThrowsRange<double>(view, "twoTo53PlusOne"));
	assertTrue(convertThrowsRange<double>(view, "int64Max"));
	assertEqual(-9223372036854775808.0, elementNamed(view, "int64Min").convert<double>());

	try
	{
		assertEqual(0.0f, elementNamed(view, "twoTo24PlusOne").convert<float>());
		fail("convert() of an integer that loses precision must throw");
	}
	catch (Poco::RangeException& exc)
	{
		assertMessageEquals("Out of range: BSON element twoTo24PlusOne value 16777217 would lose precision in the requested floating-point type",
			exc.displayText());
	}

	assertEqual(127.9, elementNamed(view, "int8MaxFraction").convert<double>());
	assertTrue(std::isnan(elementNamed(view, "nan").convert<double>()));
	assertEqual(std::numeric_limits<double>::infinity(), elementNamed(view, "infinity").convert<double>());

	assertEqual(127.9f, elementNamed(view, "int8MaxFraction").convert<float>());
	assertEqual(std::numeric_limits<float>::max(), elementNamed(view, "floatMax").convert<float>());
	assertTrue(convertThrowsRange<float>(view, "aboveFloatMax"));
	assertTrue(convertThrowsRange<float>(view, "belowFloatLowest"));
	assertTrue(convertThrowsRange<float>(view, "infinity"));
	assertTrue(std::isnan(elementNamed(view, "nan").convert<float>()));
}


void DocumentViewTest::testConvertOtherTypes()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());

	assertTrue(elementNamed(view, "bool").convert<bool>());
	assertTrue(elementNamed(view, "date").convert<Poco::Timestamp>() == Poco::Timestamp(1700000000123000));
	assertTrue(elementNamed(view, "date").convert<Poco::DateTime>() == Poco::DateTime(Poco::Timestamp(1700000000123000)));
	assertEqual("abc"s, elementNamed(view, "string").convert<std::string>());
	assertEqual(-7.0, elementNamed(view, "int32").convert<double>());

	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "int32").convert<bool>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "string").convert<Poco::Int32>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "bool").convert<double>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "date").convert<Poco::Int64>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "int32").convert<std::string>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "int64").convert<Poco::DateTime>(); }));
	assertTrue(throws<Poco::BadCastException>([&] { return elementNamed(view, "null").convert<Poco::Int64>(); }));
}


void DocumentViewTest::testIteratorsVisitEveryElement()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());

	std::vector<ElementView> visited;
	view.forEach([&visited](const ElementView& element) { visited.push_back(element); });
	assertTrue(std::ranges::equal(view, visited, sameElement));

	std::string names;
	for (const ElementView element: view)
		names += std::string(element.name()) + ",";
	assertEqual("double,string,bin,uuid,oid,bool,date,null,regex,js,int32,ts,int64,dec,max,min,doc,arr,"s, names);
}


void DocumentViewTest::testIteratorsWithRangeAlgorithms()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());

	assertEqual(view.count(), std::ranges::distance(view));
	const DocumentView::ConstIterator it = std::ranges::find_if(view, [](const ElementView& element) { return element.type() == ElementType::INT32; });
	assertTrue(it != view.end());
	assertEqual("int32"s, std::string((*it).name()));
	assertEqual(2, std::ranges::count_if(view, [](const ElementView& element) { return element.isType<DocumentView>(); }));
	assertTrue(std::ranges::find_if(view, [](const ElementView& element) { return element.name() == "missing"; }) == view.end());
}


void DocumentViewTest::testIteratorsAreMultipass()
{
	const std::string bytes = everyType();
	const DocumentView view(bytes.data(), bytes.size());

	DocumentView::ConstIterator first = view.begin();
	DocumentView::ConstIterator copy = first;
	++first;
	assertEqual("double"s, std::string((*copy).name()));
	assertEqual("string"s, std::string((*first).name()));
	++copy;
	assertTrue(copy == first);
	assertTrue(first++ == copy);
	assertTrue(first != copy);
	assertEqual("bin"s, std::string((*first).name()));

	assertTrue(ElementIterator() == ElementIterator());
	assertTrue(ElementIterator() != view.end());
}


void DocumentViewTest::testIteratorsOfEmptyDocument()
{
	const std::string bytes = document("");
	const DocumentView view(bytes.data(), bytes.size());
	assertTrue(view.begin() == view.end());
	assertEqual(0, std::ranges::distance(view));
}


void DocumentViewTest::testIteratorThrowsAtMalformedElement()
{
	const std::string bytes = document("\x10" "a\0" "\x01\0\0\0" "\x02" "s\0" "\x10\0\0\0" "abc\0"s);
	const DocumentView view(bytes.data(), bytes.size());
	DocumentView::ConstIterator it = view.begin();
	assertEqual("a"s, std::string((*it).name()));
	try
	{
		++it;
		fail("an iterator must check the element it moves to");
	}
	catch (Poco::DataFormatException&)
	{
	}
	assertTrue(it == view.begin());
	assertEqual(1, (*it).extract<Poco::Int32>());

	const std::string malformedFirst = document("\x02" "s\0" "\x10\0\0\0" "abc\0"s);
	const DocumentView malformed(malformedFirst.data(), malformedFirst.size());
	assertTrue(throws<Poco::DataFormatException>([&] { return malformed.begin(); }));
}


void DocumentViewTest::testIteratorsOutliveTheView()
{
	const std::string bytes = everyType();
	DocumentView::ConstIterator it;
	DocumentView::ConstIterator end;
	{
		const DocumentView view(bytes.data(), bytes.size());
		it = view.begin();
		end = view.end();
	}
	std::size_t count = 0;
	while (it != end)
	{
		++it;
		++count;
	}
	assertEqual(18, count);

	// std::ranges algorithms return an iterator, not std::ranges::dangling, for a temporary view.
	const DocumentView::ConstIterator found = std::ranges::find_if(DocumentView(bytes.data(), bytes.size()),
		[](const ElementView& element) { return element.name() == "int64"; });
	assertEqual(Poco::Int64{1} << 40, (*found).extract<Poco::Int64>());
}


void DocumentViewTest::testArrayViewCountAndEmpty()
{
	const std::string bytes = arrays();
	const DocumentView view(bytes.data(), bytes.size());

	const ArrayView array = view.get<ArrayView>("a");
	assertEqual(3, array.count());
	assertTrue(!array.empty());

	const ArrayView empty = view.get<ArrayView>("e");
	assertEqual(0, empty.count());
	assertTrue(empty.empty());
	assertTrue(!empty.find(0).has_value());
	assertTrue(empty.begin() == empty.end());
}


void DocumentViewTest::testArrayViewFindByPosition()
{
	const std::string bytes = arrays();
	const ArrayView array = DocumentView(bytes.data(), bytes.size()).get<ArrayView>("a");

	const std::optional<ElementView> first = array.find(0);
	assertTrue(first.has_value());
	assertEqual(10, first->extract<Poco::Int32>());

	const std::optional<ElementView> middle = array.find(1);
	assertTrue(middle.has_value());
	assertEqual("x"s, std::string(middle->extract<std::string_view>()));

	const std::optional<ElementView> last = array.find(2);
	assertTrue(last.has_value());
	assertEqual(2.5, last->extract<double>());

	assertTrue(!array.find(3).has_value());
	assertTrue(!array.find(std::numeric_limits<std::size_t>::max()).has_value());
}


void DocumentViewTest::testArrayViewPositionIsOrderNotName()
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	const std::size_t array = writer.beginArray("a");
	writer.appendInt32("1", 1);
	writer.appendInt32("0", 2);
	writer.appendInt32("7", 3);
	writer.endDocument(array);
	writer.endDocument(start);

	const ArrayView view = DocumentView(writer.bytes()).get<ArrayView>("a");
	assertEqual(1, view.get<Poco::Int32>(0));
	assertEqual(2, view.get<Poco::Int32>(1));
	assertEqual(3, view.get<Poco::Int32>(2));
	assertEqual("0"s, std::string(view.find(1).value().name()));
}


void DocumentViewTest::testArrayViewGetAndIsType()
{
	const std::string bytes = arrays();
	const ArrayView array = DocumentView(bytes.data(), bytes.size()).get<ArrayView>("a");

	assertEqual(10, array.get<Poco::Int32>(0));
	assertEqual("x"s, std::string(array.get<std::string_view>(1)));
	assertEqual(2.5, array.get<double>(2));
	assertTrue(throws<Poco::BadCastException>([&] { return array.get<Poco::Int32>(1); }));
	try
	{
		assertEqual(0, array.get<Poco::Int32>(3));
		fail("get() after the last element must throw");
	}
	catch (Poco::NotFoundException& exc)
	{
		assertMessageEquals("Not found: BSON array has no element at position 3", exc.displayText());
	}

	assertEqual(10, array.get<Poco::Int32>(0, 7));
	assertEqual(7, array.get<Poco::Int32>(1, 7));
	assertEqual(7, array.get<Poco::Int32>(3, 7));
	assertEqual(2.5, array.get<double>(2, 0.0));

	assertTrue(array.isType<Poco::Int32>(0));
	assertTrue(!array.isType<Poco::Int32>(1));
	assertTrue(array.isType<std::string>(1));
	assertTrue(array.isType<double>(2));
	assertTrue(!array.isType<double>(3));
}


void DocumentViewTest::testArrayViewForEachOrder()
{
	const std::string bytes = arrays();
	const ArrayView array = DocumentView(bytes.data(), bytes.size()).get<ArrayView>("a");
	std::string names;
	array.forEach([&names](const ElementView& element) { names += std::string(element.name()) + ","; });
	assertEqual("0,1,2,"s, names);
}


void DocumentViewTest::testArrayViewForEachStopsWhenVisitReturnsFalse()
{
	const std::string bytes = arrays();
	const ArrayView array = DocumentView(bytes.data(), bytes.size()).get<ArrayView>("a");
	std::string names;
	array.forEach([&names](const ElementView& element) { names += std::string(element.name()) + ","; return element.name() != "1"; });
	assertEqual("0,1,"s, names);

	names.clear();
	array.forEach([&names](const ElementView& element) { names += std::string(element.name()) + ","; return true; });
	assertEqual("0,1,2,"s, names);
}


void DocumentViewTest::testArrayViewEquality()
{
	const std::string bytes = arrays();
	const std::string copy = bytes;
	const DocumentView view(bytes.data(), bytes.size());
	const ArrayView array = view.get<ArrayView>("a");

	assertTrue(array == DocumentView(copy.data(), copy.size()).get<ArrayView>("a"));
	assertTrue(array != view.get<ArrayView>("e"));
	assertTrue(array == ArrayView(array.document()));
}


void DocumentViewTest::testExtractArrayView()
{
	const std::string bytes = arrays();
	const DocumentView view(bytes.data(), bytes.size());

	const ElementView array = view.find("a").value();
	assertTrue(array.isType<ArrayView>());
	assertTrue(array.extract<ArrayView>().document() == array.extract<DocumentView>());

	const ElementView document = view.find("d").value();
	assertTrue(!document.isType<ArrayView>());
	try
	{
		assertEqual(0, document.extract<ArrayView>().count());
		fail("extract<ArrayView>() of a document must throw");
	}
	catch (Poco::BadCastException& exc)
	{
		assertMessageEquals("Bad cast exception: BSON element d of type 0x03 is not an array", exc.displayText());
	}
	assertTrue(throws<Poco::BadCastException>([&] { return view.get<ArrayView>("d"); }));
}


void DocumentViewTest::testAppendArrayRoundTrip()
{
	const std::string bytes = arrays();
	const ArrayView array = DocumentView(bytes.data(), bytes.size()).get<ArrayView>("a");

	Writer writer;
	const std::size_t start = writer.beginDocument();
	writer.appendArray("copy", array);
	writer.endDocument(start);

	const DocumentView copy(writer.bytes());
	assertTrue(copy.find("copy").value().type() == ElementType::ARRAY);
	assertTrue(copy.get<ArrayView>("copy") == array);
	assertEqual(10, copy.get<ArrayView>("copy").get<Poco::Int32>(0));
}


void DocumentViewTest::testArrayViewIterators()
{
	const std::string bytes = arrays();
	const DocumentView view(bytes.data(), bytes.size());
	const ArrayView array = view.get<ArrayView>("a");

	std::string names;
	for (const ElementView element: array)
		names += std::string(element.name()) + ",";
	assertEqual("0,1,2,"s, names);

	assertEqual(array.count(), std::ranges::distance(array));
	assertEqual(1, std::ranges::count_if(array, [](const ElementView& element) { return element.isType<double>(); }));

	const ArrayView::ConstIterator found = std::ranges::find_if(view.get<ArrayView>("a"),
		[](const ElementView& element) { return element.isType<std::string_view>(); });
	assertTrue(found != array.end());
	assertEqual("x"s, std::string((*found).extract<std::string_view>()));
}


void DocumentViewTest::testArrayViewFindBeforeMalformedElement()
{
	const std::string bytes = "\x17\0\0\0" "\x10" "0\0" "\x01\0\0\0" "\x02" "1\0" "\x10\0\0\0" "abc\0" "\0"s;
	const ArrayView array{DocumentView(bytes.data(), bytes.size())};

	assertEqual(1, array.get<Poco::Int32>(0));
	assertTrue(throws<Poco::DataFormatException>([&] { return array.find(1); }));
	assertTrue(throws<Poco::DataFormatException>([&] { return array.count(); }));
}


void DocumentViewTest::testValueTraitsRoundTrip()
{
	assertEqual(1.5, loaded<double>(storedElement(1.5)));
	assertEqual(-2, loaded<Poco::Int32>(storedElement(Poco::Int32{-2})));
	assertTrue(loaded<Poco::Int64>(storedElement(Poco::Int64{0x0102030405060708})) == 0x0102030405060708);
	assertTrue(loaded<bool>(storedElement(true)));
	assertFalse(loaded<bool>(storedElement(false)));

	const std::string string = storedElement(std::string_view("a\0b", 3));
	assertEqual("a\0b"s, std::string(loaded<std::string_view>(string)));
	const std::string empty = storedElement(std::string_view());
	assertTrue(loaded<std::string_view>(empty).empty());

	const Poco::Timestamp time(1700000000123000);
	assertTrue(loaded<Poco::Timestamp>(storedElement(time)) == time);
	const ObjectId id("507f1f77bcf86cd799439011");
	assertTrue(loaded<ObjectId>(storedElement(id)) == id);
	const Decimal128 decimal(0x0102030405060708, 0x1112131415161718);
	assertTrue(loaded<Decimal128>(storedElement(decimal)) == decimal);
	const Poco::UUID uuid("550e8400-e29b-41d4-a716-446655440000");
	assertTrue(loaded<Poco::UUID>(storedElement(uuid)) == uuid);

	const std::string documentBytes = "\x0c\0\0\0" "\x10" "0\0" "\x01\0\0\0" "\0"s;
	const DocumentView document(documentBytes.data(), documentBytes.size());
	const std::string storedDocument = storedElement(document);
	assertTrue(loaded<DocumentView>(storedDocument) == document);
	const ArrayView array(document);
	const std::string storedArray = storedElement(array);
	assertTrue(loaded<ArrayView>(storedArray) == array);

	const std::string minKey = storedElement(MinKey{});
	assertTrue(DocumentView(minKey.data(), minKey.size()).find("v").value().isType<MinKey>());
	const std::string maxKey = storedElement(MaxKey{});
	assertTrue(DocumentView(maxKey.data(), maxKey.size()).find("v").value().isType<MaxKey>());
}


CppUnit::Test* DocumentViewTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("DocumentViewTest");

	CppUnit_addTest(pSuite, DocumentViewTest, testExtractEveryType);
	CppUnit_addTest(pSuite, DocumentViewTest, testParseEveryType);
	CppUnit_addTest(pSuite, DocumentViewTest, testHandlerReturnsReference);
	CppUnit_addTest(pSuite, DocumentViewTest, testFindBeforeMalformedElement);
	CppUnit_addTest(pSuite, DocumentViewTest, testFind);
	CppUnit_addTest(pSuite, DocumentViewTest, testForEachOrder);
	CppUnit_addTest(pSuite, DocumentViewTest, testForEachKeepsTheViewItStarted);
	CppUnit_addTest(pSuite, DocumentViewTest, testForEachPassesConstElement);
	CppUnit_addTest(pSuite, DocumentViewTest, testForEachStopsWhenVisitReturnsFalse);
	CppUnit_addTest(pSuite, DocumentViewTest, testCountAndEmpty);
	CppUnit_addTest(pSuite, DocumentViewTest, testEquality);
	CppUnit_addTest(pSuite, DocumentViewTest, testNestedDocumentsAndArrays);
	CppUnit_addTest(pSuite, DocumentViewTest, testTrailingBytesAllowed);
	CppUnit_addTest(pSuite, DocumentViewTest, testFewerThanFiveBytesAvailable);
	CppUnit_addTest(pSuite, DocumentViewTest, testSizeFieldTooSmall);
	CppUnit_addTest(pSuite, DocumentViewTest, testSizeFieldNegative);
	CppUnit_addTest(pSuite, DocumentViewTest, testSizeFieldLargerThanAvailable);
	CppUnit_addTest(pSuite, DocumentViewTest, testMissingTerminator);
	CppUnit_addTest(pSuite, DocumentViewTest, testElementTypeZeroBeforeEnd);
	CppUnit_addTest(pSuite, DocumentViewTest, testElementNameNotTerminated);
	CppUnit_addTest(pSuite, DocumentViewTest, testStringLengthZero);
	CppUnit_addTest(pSuite, DocumentViewTest, testStringLengthNegative);
	CppUnit_addTest(pSuite, DocumentViewTest, testStringPastEnd);
	CppUnit_addTest(pSuite, DocumentViewTest, testStringNotTerminated);
	CppUnit_addTest(pSuite, DocumentViewTest, testBinaryLengthNegative);
	CppUnit_addTest(pSuite, DocumentViewTest, testBinaryPastEnd);
	CppUnit_addTest(pSuite, DocumentViewTest, testOldBinaryInnerLength);
	CppUnit_addTest(pSuite, DocumentViewTest, testNestedDocumentPastParent);
	CppUnit_addTest(pSuite, DocumentViewTest, testRegexPatternNotTerminated);
	CppUnit_addTest(pSuite, DocumentViewTest, testRegexOptionsNotTerminated);
	CppUnit_addTest(pSuite, DocumentViewTest, testFixedSizeValuesCutOff);
	CppUnit_addTest(pSuite, DocumentViewTest, testUnsupportedTypes);
	CppUnit_addTest(pSuite, DocumentViewTest, testDepthLimit);
	CppUnit_addTest(pSuite, DocumentViewTest, testBadCast);
	CppUnit_addTest(pSuite, DocumentViewTest, testBoolOtherThanZeroIsTrue);
	CppUnit_addTest(pSuite, DocumentViewTest, testUUIDSubtypeAndSize);
	CppUnit_addTest(pSuite, DocumentViewTest, testDateTimeClamped);
	CppUnit_addTest(pSuite, DocumentViewTest, testTruncatedDocuments);
	CppUnit_addTest(pSuite, DocumentViewTest, testIsTypeAgreesWithExtract);
	CppUnit_addTest(pSuite, DocumentViewTest, testExistsGetAndIsType);
	CppUnit_addTest(pSuite, DocumentViewTest, testGetReturnsFirstElementOfName);
	CppUnit_addTest(pSuite, DocumentViewTest, testConvertIntegerToInteger);
	CppUnit_addTest(pSuite, DocumentViewTest, testConvertDoubleToInteger);
	CppUnit_addTest(pSuite, DocumentViewTest, testConvertToFloatingPoint);
	CppUnit_addTest(pSuite, DocumentViewTest, testConvertOtherTypes);
	CppUnit_addTest(pSuite, DocumentViewTest, testIteratorsVisitEveryElement);
	CppUnit_addTest(pSuite, DocumentViewTest, testIteratorsWithRangeAlgorithms);
	CppUnit_addTest(pSuite, DocumentViewTest, testIteratorsAreMultipass);
	CppUnit_addTest(pSuite, DocumentViewTest, testIteratorsOfEmptyDocument);
	CppUnit_addTest(pSuite, DocumentViewTest, testIteratorThrowsAtMalformedElement);
	CppUnit_addTest(pSuite, DocumentViewTest, testIteratorsOutliveTheView);
	CppUnit_addTest(pSuite, DocumentViewTest, testArrayViewCountAndEmpty);
	CppUnit_addTest(pSuite, DocumentViewTest, testArrayViewFindByPosition);
	CppUnit_addTest(pSuite, DocumentViewTest, testArrayViewPositionIsOrderNotName);
	CppUnit_addTest(pSuite, DocumentViewTest, testArrayViewGetAndIsType);
	CppUnit_addTest(pSuite, DocumentViewTest, testArrayViewForEachOrder);
	CppUnit_addTest(pSuite, DocumentViewTest, testArrayViewForEachStopsWhenVisitReturnsFalse);
	CppUnit_addTest(pSuite, DocumentViewTest, testArrayViewEquality);
	CppUnit_addTest(pSuite, DocumentViewTest, testExtractArrayView);
	CppUnit_addTest(pSuite, DocumentViewTest, testAppendArrayRoundTrip);
	CppUnit_addTest(pSuite, DocumentViewTest, testArrayViewIterators);
	CppUnit_addTest(pSuite, DocumentViewTest, testArrayViewFindBeforeMalformedElement);
	CppUnit_addTest(pSuite, DocumentViewTest, testValueTraitsRoundTrip);

	return pSuite;
}
