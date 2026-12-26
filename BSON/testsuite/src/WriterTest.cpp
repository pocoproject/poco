//
// WriterTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "WriterTest.h"
#include "TestDocuments.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/ElementName.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/WriteContext.h"
#include "Poco/BSON/Writer.h"
#include "Poco/Exception.h"
#include "Poco/Timestamp.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>


using Poco::BSON::ArrayIndex;
using Poco::BSON::ArrayView;
using Poco::BSON::Binary;
using Poco::BSON::BSONTimestamp;
using Poco::BSON::Decimal128;
using Poco::BSON::DocumentView;
using Poco::BSON::ElementName;
using Poco::BSON::ElementType;
using Poco::BSON::ElementView;
using Poco::BSON::MaxKey;
using Poco::BSON::MinKey;
using Poco::BSON::ObjectId;
using Poco::BSON::Writer;
using Poco::BSON::Impl::Access;
using Poco::BSON::Impl::BinaryValue;
using Poco::BSON::Impl::EncodedTimestamp;
using Poco::BSON::Impl::JavaScriptCodeValue;
using Poco::BSON::Impl::Operation;
using Poco::BSON::Impl::RegularExpressionValue;
using namespace std::string_literals;


namespace {


Writer heapWriterWithDocument(std::string_view name = "s")
	// A writer on the heap that holds the document {name: "abcdefghij"}.
{
	Writer writer(1000);
	const std::size_t start = writer.beginDocument();
	writer.appendString(name, "abcdefghij");
	writer.endDocument(start);
	return writer;
}


template <typename F>
std::string appendGrowing(Writer& writer, std::size_t elementSize, F&& append)
	// Fills the writer until one byte less than elementSize is free, so that append
	// grows the buffer; returns the bytes that append writes, or a message if the
	// buffer did not grow.
{
	writer.appendRaw(std::string(writer.capacity() - writer.size() - elementSize + 1, 'x'));
	const std::size_t size = writer.size();
	const std::size_t capacity = writer.capacity();
	append();
	if (writer.capacity() == capacity)
		return "the append did not grow the buffer";
	return written(writer.bytes()).substr(size);
}


template <typename F>
[[nodiscard]] std::string valueAfterName(F&& appendElement)
	// Returns the bytes that appendElement writes into an empty writer after the type and the
	// one-character name of the element.
{
	static constexpr std::size_t HEADER_SIZE = 3;
	Writer writer;
	appendElement(writer);
	return written(writer.bytes()).substr(HEADER_SIZE);
}


template <typename F>
[[nodiscard]] std::string bodyOf(F&& appendBody)
	// Returns the bytes that appendBody writes into an empty writer.
{
	Writer writer;
	appendBody(writer);
	return written(writer.bytes());
}


template <typename T>
[[nodiscard]] std::string traitsElement(const T& value)
	// Returns the element "v" that Access::appendTraitsValue() writes for value into an empty writer.
{
	Writer writer;
	Access::appendTraitsValue(writer, "v", value);
	return written(writer.bytes());
}


template <typename T>
[[nodiscard]] std::string traitsBody(const T& value)
	// Returns the bytes that Access::appendBody() writes for value into an empty writer.
{
	Writer writer;
	Access::appendBody(writer, value);
	return written(writer.bytes());
}


template <typename F>
bool throwsInvalidArgument(F&& append)
{
	try
	{
		append();
	}
	catch (Poco::InvalidArgumentException&)
	{
		return true;
	}
	return false;
}


} // namespace


WriterTest::WriterTest(const std::string& name): CppUnit::TestCase(name)
{
}


WriterTest::~WriterTest() = default;


void WriterTest::setUp()
{
}


void WriterTest::tearDown()
{
}


void WriterTest::testFixedSizeValues()
{
	Writer writer;
	writer.appendDouble("d", 1.5);
	assertEqual("\x01" "d\0" "\0\0\0\0\0\0\xf8\x3f"s, written(writer.bytes()));

	writer.clear();
	writer.appendBool("t", true);
	writer.appendBool("f", false);
	assertEqual("\x08" "t\0" "\x01" "\x08" "f\0" "\0"s, written(writer.bytes()));

	writer.clear();
	writer.appendNull("n");
	writer.appendMinKey("a");
	writer.appendMaxKey("z");
	assertEqual("\x0a" "n\0" "\xff" "a\0" "\x7f" "z\0"s, written(writer.bytes()));

	writer.clear();
	writer.appendInt32("i", -2);
	assertEqual("\x10" "i\0" "\xfe\xff\xff\xff"s, written(writer.bytes()));

	writer.clear();
	writer.appendInt64("l", 0x0102030405060708);
	assertEqual("\x12" "l\0" "\x08\x07\x06\x05\x04\x03\x02\x01"s, written(writer.bytes()));

	writer.clear();
	writer.appendDateTime("t", Poco::Timestamp(1700000000123456));
	assertEqual("\x09" "t\0" "\x7b\x68\xe5\xcf\x8b\x01\0\0"s, written(writer.bytes()));

	writer.clear();
	writer.appendObjectId("o", ObjectId("507f1f77bcf86cd799439011"));
	assertEqual("\x07" "o\0" "\x50\x7f\x1f\x77\xbc\xf8\x6c\xd7\x99\x43\x90\x11"s, written(writer.bytes()));

	writer.clear();
	writer.appendDecimal128("m", Decimal128(0x0102030405060708, 0x1112131415161718));
	assertEqual("\x13" "m\0" "\x08\x07\x06\x05\x04\x03\x02\x01" "\x18\x17\x16\x15\x14\x13\x12\x11"s, written(writer.bytes()));

	writer.clear();
	writer.appendTimestamp("s", BSONTimestamp{Poco::Timestamp::fromEpochTime(1700000000), 7});
	assertEqual("\x11" "s\0" "\x07\0\0\0" "\0\xf1\x53\x65"s, written(writer.bytes()));
}


void WriterTest::testDateTimeTruncatesTowardZero()
{
	Writer writer;
	writer.appendDateTime("t", Poco::Timestamp(-1500));
	assertEqual("\x09" "t\0" "\xff\xff\xff\xff\xff\xff\xff\xff"s, written(writer.bytes()));
}


void WriterTest::testStringValues()
{
	Writer writer;
	writer.appendString("s", "a\0b"s);
	assertEqual("\x02" "s\0" "\x04\0\0\0" "a\0b\0"s, written(writer.bytes()));

	writer.clear();
	writer.appendString("e", "");
	assertEqual("\x02" "e\0" "\x01\0\0\0" "\0"s, written(writer.bytes()));

	writer.clear();
	writer.appendJavaScriptCode("j", "x = 1");
	assertEqual("\x0d" "j\0" "\x06\0\0\0" "x = 1\0"s, written(writer.bytes()));

	writer.clear();
	writer.appendRegularExpression("r", "^a.*", "i");
	assertEqual("\x0b" "r\0" "^a.*\0" "i\0"s, written(writer.bytes()));
}


void WriterTest::testRegularExpressionOptionsSorted()
{
	Writer writer;
	writer.appendRegularExpression("r", "a", "mi");
	assertEqual("\x0b" "r\0" "a\0" "im\0"s, written(writer.bytes()));

	writer.clear();
	writer.appendRegularExpression("r", "a", "");
	assertEqual("\x0b" "r\0" "a\0" "\0"s, written(writer.bytes()));

	writer.clear();
	writer.appendRegularExpression("r", "a", "imsx");
	assertEqual("\x0b" "r\0" "a\0" "imsx\0"s, written(writer.bytes()));

	writer.clear();
	writer.appendRegularExpression("r", "a", "xsmui");
	assertEqual("\x0b" "r\0" "a\0" "imsux\0"s, written(writer.bytes()));

	writer.clear();
	writer.appendRegularExpression("r", "a", "\x80" "mi" "\x7f" "i");
	assertEqual("\x0b" "r\0" "a\0" "iim" "\x7f\x80" "\0"s, written(writer.bytes()));

	// Long options, beyond the insertion sort.
	std::string options;
	for (int i = 255; i > 0; --i)
		options += static_cast<char>(i);
	std::string sorted(options.rbegin(), options.rend());
	writer.clear();
	writer.appendRegularExpression("r", "a", options + options);
	std::string expected;
	for (char option: sorted)
		expected.append(2, option);
	assertEqual("\x0b" "r\0" "a\0"s + expected + '\0', written(writer.bytes()));
}


void WriterTest::testBinaryValues()
{
	static constexpr std::array<unsigned char, 3> DATA = {1, 2, 3};
	Writer writer;
	writer.appendBinary("b", DATA, Binary::SUBTYPE_USER_DEFINED);
	assertEqual("\x05" "b\0" "\x03\0\0\0" "\x80" "\x01\x02\x03"s, written(writer.bytes()));

	writer.clear();
	writer.appendBinary("e", {}, Binary::SUBTYPE_GENERIC);
	assertEqual("\x05" "e\0" "\0\0\0\0" "\0"s, written(writer.bytes()));

	writer.clear();
	writer.appendUUID("u", Poco::UUID("550e8400-e29b-41d4-a716-446655440000"));
	assertEqual("\x05" "u\0" "\x10\0\0\0" "\x04" "\x55\x0e\x84\x00\xe2\x9b\x41\xd4\xa7\x16\x44\x66\x55\x44\x00\x00"s, written(writer.bytes()));
}


void WriterTest::testOldBinaryRoundTrip()
{
	static constexpr std::array<unsigned char, 3> DATA = {1, 2, 3};
	Writer writer;
	const std::size_t start = writer.beginDocument();
	writer.appendBinary("b", DATA, Binary::SUBTYPE_BINARY_OLD);
	writer.appendBinary("e", {}, Binary::SUBTYPE_BINARY_OLD);
	writer.endDocument(start);
	assertEqual(
		"\x20\0\0\0"
		"\x05" "b\0" "\x07\0\0\0" "\x02" "\x03\0\0\0" "\x01\x02\x03"
		"\x05" "e\0" "\x04\0\0\0" "\x02" "\0\0\0\0"
		"\0"s,
		written(writer.bytes()));

	const DocumentView document(writer.bytes());
	const std::optional<ElementView> data = document.find("b");
	assertTrue(data.has_value());
	assertTrue(std::ranges::equal(DATA, data->extract<std::span<const unsigned char>>()));
	assertEqual(12, data->value().size());
	const std::optional<ElementView> empty = document.find("e");
	assertTrue(empty.has_value());
	assertTrue(empty->extract<std::span<const unsigned char>>().empty());
}


void WriterTest::testNestedDocumentsAndArrays()
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	const std::size_t inner = writer.beginDocument("d");
	writer.appendInt32("i", 1);
	writer.endDocument(inner);
	const std::size_t array = writer.beginArray("a");
	ArrayIndex index;
	writer.appendBool(index.name(), true);
	index.next();
	writer.appendNull(index.name());
	writer.endDocument(array);
	writer.endDocument(start);

	assertEqual(
		"\x23\0\0\0"
		"\x03" "d\0" "\x0c\0\0\0" "\x10" "i\0" "\x01\0\0\0" "\0"
		"\x04" "a\0" "\x0c\0\0\0" "\x08" "0\0" "\x01" "\x0a" "1\0" "\0"
		"\0"s,
		written(writer.bytes()));
}


void WriterTest::testCopiedDocumentsAndElements()
{
	const std::string inner = "\x0c\0\0\0" "\x10" "i\0" "\x01\0\0\0" "\0"s;
	const std::string outer = "\x14\0\0\0" "\x03" "d\0"s + inner + "\0"s;
	const DocumentView document(outer.data(), outer.size());
	const std::string array = "\x0c\0\0\0" "\x10" "0\0" "\x01\0\0\0" "\0"s;
	const DocumentView arrayView(array.data(), array.size());

	Writer writer;
	writer.appendDocument("c", document);
	assertEqual("\x03" "c\0"s + outer, written(writer.bytes()));

	writer.clear();
	writer.appendArray("a", ArrayView(arrayView));
	assertEqual("\x04" "a\0"s + array, written(writer.bytes()));

	const std::optional<ElementView> element = document.find("d");
	assertTrue(element.has_value());
	writer.clear();
	writer.appendElement("e", *element);
	assertEqual("\x03" "e\0"s + inner, written(writer.bytes()));

	writer.clear();
	writer.appendRaw(document.bytes());
	writer.appendByte('x');
	assertEqual(outer + "x", written(writer.bytes()));
}


void WriterTest::testGrowthKeepsContent()
{
	Writer writer;
	assertEqual(256, writer.capacity());

	// Each element takes at least 7 bytes.
	static constexpr std::size_t ELEMENT_COUNT = 40;
	std::string expected;
	ArrayIndex index;
	for (std::size_t i = 0; i < ELEMENT_COUNT; ++i)
	{
		writer.appendInt32(index.name(), static_cast<Poco::Int32>(index.index()));
		expected += "\x10"s + std::string(index.name()) + "\0"s + static_cast<char>(index.index()) + "\0\0\0"s;
		index.next();
	}
	assertEqual(512, writer.capacity());
	assertEqual(expected, written(writer.bytes()));
}


void WriterTest::testGrowthLeavesRoomForTerminator()
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	// Larger than twice the capacity, so that the buffer grows to the size the append needs.
	writer.appendString("s", std::string(4 * writer.capacity(), 's'));
	const char* pGrown = writer.bytes().data();
	writer.endDocument(start);
	assertTrue(writer.bytes().data() == pGrown);
}


void WriterTest::testAppendFromOwnBytesWhileGrowing()
{
	const std::string string = "abcdefghij";
	{
		Writer writer = heapWriterWithDocument();
		const DocumentView document(writer.bytes());
		const std::string expected = "\x03" "d\0"s + std::string(document.data(), document.size());
		assertEqual(expected, appendGrowing(writer, expected.size(), [&] { writer.appendDocument("d", document); }));
	}
	{
		Writer writer = heapWriterWithDocument("0");
		const DocumentView document(writer.bytes());
		const std::string expected = "\x04" "a\0"s + std::string(document.data(), document.size());
		assertEqual(expected, appendGrowing(writer, expected.size(), [&] { writer.appendArray("a", ArrayView(document)); }));
	}
	{
		Writer writer = heapWriterWithDocument();
		const std::optional<ElementView> element = DocumentView(writer.bytes()).find("s");
		assertTrue(element.has_value());
		const std::string expected = "\x02" "s\0" "\x0b\0\0\0"s + string + "\0"s;
		assertEqual(expected, appendGrowing(writer, expected.size(), [&] { writer.appendElement(element->name(), *element); }));
	}
	{
		Writer writer = heapWriterWithDocument();
		const std::string_view value = DocumentView(writer.bytes()).find("s").value().extract<std::string_view>();
		const std::string expected = "\x02" "c\0" "\x0b\0\0\0"s + string + "\0"s;
		assertEqual(expected, appendGrowing(writer, expected.size(), [&] { writer.appendString("c", value); }));
	}
	{
		Writer writer = heapWriterWithDocument();
		const std::string_view value = DocumentView(writer.bytes()).find("s").value().extract<std::string_view>();
		const std::string expected = "\x0d" "j\0" "\x0b\0\0\0"s + string + "\0"s;
		assertEqual(expected, appendGrowing(writer, expected.size(), [&] { writer.appendJavaScriptCode("j", value); }));
	}
	{
		Writer writer = heapWriterWithDocument();
		const std::string_view value = DocumentView(writer.bytes()).find("s").value().extract<std::string_view>();
		const std::span<const unsigned char> data(reinterpret_cast<const unsigned char*>(value.data()), value.size());
		const std::string expected = "\x05" "b\0" "\x0a\0\0\0" "\x80"s + string;
		assertEqual(expected, appendGrowing(writer, expected.size(), [&] { writer.appendBinary("b", data, Binary::SUBTYPE_USER_DEFINED); }));
	}
	{
		Writer writer = heapWriterWithDocument();
		const std::string_view value = DocumentView(writer.bytes()).find("s").value().extract<std::string_view>();
		const std::string expected = "\x0b" "r\0"s + string + "\0"s + string + "\0"s;
		assertEqual(expected, appendGrowing(writer, expected.size(), [&] { writer.appendRegularExpression("r", value, value); }));
	}
	{
		Writer writer = heapWriterWithDocument();
		const std::span<const char> bytes = writer.bytes();
		const std::string expected(bytes.data(), bytes.size());
		assertEqual(expected, appendGrowing(writer, expected.size(), [&] { writer.appendRaw(bytes); }));
	}
	{
		Writer writer = heapWriterWithDocument();
		const std::string_view name = DocumentView(writer.bytes()).find("s").value().extract<std::string_view>();
		const std::string expected = "\x10"s + string + "\0" "\x01\0\0\0"s;
		assertEqual(expected, appendGrowing(writer, expected.size(), [&] { writer.appendInt32(name, 1); }));
	}
}


void WriterTest::testMoveConstructionFromInline()
{
	Writer source;
	source.appendInt32("i", 1);
	const std::string content = written(source.bytes());

	Writer target(std::move(source));
	assertEqual(content, written(target.bytes()));
	assertEqual(256, target.capacity());

	assertEqual(0, source.size());
	assertEqual(256, source.capacity());
	source.appendNull("n");
	assertEqual("\x0a" "n\0"s, written(source.bytes()));
}


void WriterTest::testMoveConstructionFromHeap()
{
	Writer source(1000);
	source.appendInt32("i", 1);
	const std::string content = written(source.bytes());
	const char* pHeap = source.bytes().data();
	const std::size_t capacity = source.capacity();

	Writer target(std::move(source));
	assertEqual(content, written(target.bytes()));
	assertTrue(target.bytes().data() == pHeap);
	assertEqual(capacity, target.capacity());

	assertEqual(0, source.size());
	assertEqual(256, source.capacity());
	source.appendNull("n");
	assertEqual("\x0a" "n\0"s, written(source.bytes()));
}


void WriterTest::testMoveAssignment()
{
	Writer inlineSource;
	inlineSource.appendInt32("i", 1);
	Writer heapTarget(1000);
	heapTarget.appendNull("n");
	heapTarget = std::move(inlineSource);
	assertEqual("\x10" "i\0" "\x01\0\0\0"s, written(heapTarget.bytes()));
	assertEqual(256, heapTarget.capacity());
	assertEqual(0, inlineSource.size());

	Writer heapSource(1000);
	heapSource.appendNull("n");
	const char* pHeap = heapSource.bytes().data();
	Writer inlineTarget;
	inlineTarget.appendInt32("i", 1);
	inlineTarget = std::move(heapSource);
	assertEqual("\x0a" "n\0"s, written(inlineTarget.bytes()));
	assertTrue(inlineTarget.bytes().data() == pHeap);
	assertEqual(0, heapSource.size());
	assertEqual(256, heapSource.capacity());
}


void WriterTest::testClearKeepsCapacity()
{
	Writer writer(1000);
	writer.appendString("s", std::string(600, 'x'));
	const std::size_t capacity = writer.capacity();
	writer.clear();
	assertEqual(0, writer.size());
	assertTrue(writer.bytes().empty());
	assertEqual(capacity, writer.capacity());
}


void WriterTest::testReserve()
{
	Writer writer;
	writer.appendNull("n");
	writer.reserve(100);
	assertEqual(256, writer.capacity());
	writer.reserve(256);
	assertEqual(256, writer.capacity());

	writer.reserve(1000);
	assertTrue(writer.capacity() >= 1000);
	assertEqual("\x0a" "n\0"s, written(writer.bytes()));

	const std::size_t capacity = writer.capacity();
	writer.reserve(capacity);
	assertEqual(capacity, writer.capacity());
}


void WriterTest::testTruncateKeepsCapacity()
{
	Writer writer(1000);
	writer.appendNull("a");
	const std::size_t size = writer.size();
	writer.appendString("s", std::string(600, 'x'));
	const std::size_t capacity = writer.capacity();

	writer.truncate(size);
	assertEqual("\x0a" "a\0"s, written(writer.bytes()));
	assertEqual(capacity, writer.capacity());

	writer.truncate(size);
	writer.appendNull("b");
	assertEqual("\x0a" "a\0" "\x0a" "b\0"s, written(writer.bytes()));
}


void WriterTest::testTruncateBeyondSizeAsserts()
{
	Writer writer;
	writer.appendNull("a");
	try
	{
		writer.truncate(writer.size() + 1);
		fail("truncate() beyond the size must assert");
	}
	catch (Poco::AssertionViolationException&)
	{
	}
	assertEqual("\x0a" "a\0"s, written(writer.bytes()));
}


void WriterTest::testArrayIndexNames()
{
	ArrayIndex index;
	for (std::size_t i = 0; i <= 100001; ++i)
	{
		assertEqual(i, index.index());
		assertEqual(std::to_string(i), std::string(index.name()));
		index.next();
	}
}


void WriterTest::testArrayIndexElementName()
{
	ArrayIndex index;
	for (std::size_t i = 0; i <= 1001; ++i)
	{
		const std::string_view name = index.elementName().view();
		assertTrue(name.data() == index.name().data());
		assertEqual(std::to_string(i), std::string(name));
		index.next();
	}
}


void WriterTest::testElementNameSources()
{
	static constexpr char CONSTANT_NAME[] = "c";
	char buffer[] = "p";
	char* pName = buffer;
	const char* pConstName = "q";
	const std::string stringName = "s";
	const std::string_view viewName = "v";

	Writer writer;
	writer.appendNull("l");
	writer.appendNull(CONSTANT_NAME);
	writer.appendNull(pName);
	writer.appendNull(pConstName);
	writer.appendNull(stringName);
	writer.appendNull(std::string("t"));
	writer.appendNull(viewName);
	assertEqual("\x0a" "l\0" "\x0a" "c\0" "\x0a" "p\0" "\x0a" "q\0" "\x0a" "s\0" "\x0a" "t\0" "\x0a" "v\0"s, written(writer.bytes()));

	assertTrue(throwsInvalidArgument([] { return ElementName(std::string_view("a\0b", 3)); }));
	assertTrue(throwsInvalidArgument([] { return ElementName("a\0b"s); }));
}


void WriterTest::testElementNameNullPointer()
{
	const char* pConstName = nullptr;
	char* pName = nullptr;
	assertTrue(throwsInvalidArgument([&] { return ElementName(pConstName); }));
	assertTrue(throwsInvalidArgument([&] { return ElementName(pName); }));

	Writer writer;
	assertTrue(throwsInvalidArgument([&] { writer.appendNull(pConstName); }));
	assertEqual(0, writer.size());
}


void WriterTest::testNullCharacterLeavesSizeUnchanged()
{
	static constexpr std::array<unsigned char, 1> DATA = {1};
	const std::string empty = "\x05\0\0\0\0"s;
	const DocumentView document(empty.data(), empty.size());
	const std::string withElement = "\x08\0\0\0" "\x0a" "n\0" "\0"s;
	const DocumentView source(withElement.data(), withElement.size());
	const std::optional<ElementView> element = source.find("n");
	assertTrue(element.has_value());
	const std::string name = "a\0b"s;

	Writer writer;
	writer.appendNull("n");
	const std::size_t size = writer.size();

	assertTrue(throwsInvalidArgument([&] { writer.appendDouble(name, 1.0); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendString(name, "x"); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendBool(name, true); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendNull(name); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendInt32(name, 1); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendInt64(name, 1); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendDateTime(name, Poco::Timestamp(0)); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendUUID(name, Poco::UUID()); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendBinary(name, DATA, Binary::SUBTYPE_GENERIC); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendObjectId(name, ObjectId("507f1f77bcf86cd799439011")); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendDecimal128(name, Decimal128()); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendRegularExpression(name, "a", "i"); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendRegularExpression("r", "a\0b"s, "i"); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendRegularExpression("r", "a", "i\0m"s); }));
	const std::string nullInPattern = "a\0b"s;
	const std::string nullInOptions = "i\0m"s;
	assertTrue(throwsInvalidArgument([&] { Access::appendTraitsValue(writer, "r", RegularExpressionValue{nullInPattern, "i"}); }));
	assertTrue(throwsInvalidArgument([&] { Access::appendTraitsValue(writer, "r", RegularExpressionValue{"a", nullInOptions}); }));
	assertTrue(throwsInvalidArgument([&] { Access::appendBody(writer, RegularExpressionValue{nullInPattern, "i"}); }));
	assertTrue(throwsInvalidArgument([&] { Access::appendBody(writer, RegularExpressionValue{"a", nullInOptions}); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendJavaScriptCode(name, "x"); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendTimestamp(name, BSONTimestamp{Poco::Timestamp(0), 1}); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendMinKey(name); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendMaxKey(name); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendDocument(name, document); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendArray(name, ArrayView(document)); }));
	assertTrue(throwsInvalidArgument([&] { writer.appendElement(name, *element); }));
	assertTrue(throwsInvalidArgument([&] { return writer.beginDocument(name); }));
	assertTrue(throwsInvalidArgument([&] { return writer.beginArray(name); }));

	assertEqual(size, writer.size());
	assertEqual("\x0a" "n\0"s, written(writer.bytes()));
}


void WriterTest::testTimestampOutOfRangeLeavesSizeUnchanged()
{
	Writer writer;
	writer.appendNull("n");
	const std::size_t size = writer.size();

	try
	{
		writer.appendTimestamp("t", BSONTimestamp{Poco::Timestamp(-1), 0});
		fail("a time before 1970 must throw");
	}
	catch (Poco::RangeException&)
	{
	}
	try
	{
		writer.appendTimestamp("t", BSONTimestamp{Poco::Timestamp(Poco::Timestamp::TimeVal{0x100000000} * Poco::Timestamp::resolution()), 0});
		fail("a time after 2106-02-07T06:28:15Z must throw");
	}
	catch (Poco::RangeException&)
	{
	}
	assertEqual(size, writer.size());
}


void WriterTest::testOperationRunsOnce()
{
	Writer writer;
	{
		const Operation operation(writer);
		assertTrue(throws<Poco::IllegalStateException>([&] { const Operation nested(writer); }));
		// The rejected operation leaves the first one running.
		assertTrue(throws<Poco::IllegalStateException>([&] { const Operation nested(writer); }));
	}
	const Operation next(writer);
	assertTrue(throws<Poco::IllegalStateException>([&] { const Operation nested(writer); }));
}


void WriterTest::testOperationKeepsStartBuffer()
{
	{
		Writer writer = heapWriterWithDocument();
		const DocumentView document(writer.bytes());
		const std::string expected(document.data(), document.size());
		{
			const Operation operation(writer);
			const std::size_t startCapacity = writer.capacity();
			writer.appendString("a", std::string(writer.capacity(), 'a'));
			const std::size_t grownCapacity = writer.capacity();
			writer.appendString("b", std::string(writer.capacity(), 'b'));
			assertTrue(startCapacity < grownCapacity && grownCapacity < writer.capacity());

			assertEqual(expected, std::string(document.data(), document.size()));
			writer.appendDocument("d", document);
		}
		const std::string bytes = written(writer.bytes());
		assertEqual(expected, bytes.substr(bytes.size() - expected.size()));
	}
	{
		Writer writer;
		writer.appendNull("n");
		const std::span<const char> bytes = writer.bytes();
		const Operation operation(writer);
		writer.appendString("a", std::string(writer.capacity(), 'a'));
		writer.appendString("b", std::string(writer.capacity(), 'b'));
		assertEqual("\x0a" "n\0"s, std::string(bytes.data(), bytes.size()));
	}
}


void WriterTest::testOperationKeepsSourceOfGrowingAppend()
{
	{
		Writer writer = heapWriterWithDocument();
		const DocumentView document(writer.bytes());
		const std::string expected = "\x03" "d\0"s + std::string(document.data(), document.size());
		const Operation operation(writer);
		assertEqual(expected, appendGrowing(writer, expected.size(), [&] { writer.appendDocument("d", document); }));
	}
	{
		Writer writer = heapWriterWithDocument();
		const DocumentView document(writer.bytes());
		const std::string expected = "\x03" "d\0"s + std::string(document.data(), document.size());
		const Operation operation(writer);
		writer.appendString("a", std::string(writer.capacity(), 'a'));
		assertEqual(expected, appendGrowing(writer, expected.size(), [&] { writer.appendDocument("d", document); }));
	}
	{
		Writer writer = heapWriterWithDocument();
		const DocumentView document(writer.bytes());
		const std::string expected(document.data(), document.size());
		const Operation operation(writer);
		const std::size_t capacity = writer.capacity();
		writer.reserve(4 * capacity);
		assertTrue(writer.capacity() > capacity);
		assertEqual(expected, std::string(document.data(), document.size()));
	}
}


void WriterTest::testOperationLimitsTruncate()
{
	Writer writer;
	writer.appendNull("a");
	const std::size_t start = writer.size();
	const Operation operation(writer);
	writer.appendNull("b");
	writer.truncate(start);
	assertEqual("\x0a" "a\0"s, written(writer.bytes()));

	try
	{
		writer.truncate(start - 1);
		fail("truncate() below the size at the start of the operation must assert");
	}
	catch (Poco::AssertionViolationException&)
	{
	}
	assertEqual(start, writer.size());

	writer.reserve(1000);
	assertTrue(writer.capacity() >= 1000);
	assertEqual("\x0a" "a\0"s, written(writer.bytes()));
}


void WriterTest::testElementHeader()
{
	Writer writer;
	Access::appendElementHeader(writer, ElementType::INT32, "i");
	Access::appendBody(writer, Poco::Int32{-2});
	Writer expected;
	expected.appendInt32("i", -2);
	assertEqual(written(expected.bytes()), written(writer.bytes()));

	const std::string string = "abcdefghij";
	Writer growing = heapWriterWithDocument();
	const std::string_view name = DocumentView(growing.bytes()).find("s").value().extract<std::string_view>();
	const std::string header = "\x0a"s + string + "\0"s;
	assertEqual(header, appendGrowing(growing, header.size(), [&] { Access::appendElementHeader(growing, ElementType::NULL_VALUE, name); }));
}


void WriterTest::testElementsMatchPublicAppends()
{
	static constexpr std::array<unsigned char, 3> DATA = {1, 2, 3};
	const BSONTimestamp timestamp{Poco::Timestamp::fromEpochTime(1700000000), 7};
	const ObjectId id("507f1f77bcf86cd799439011");
	const Poco::UUID uuid("550e8400-e29b-41d4-a716-446655440000");
	const Decimal128 decimal(0x0102030405060708, 0x1112131415161718);
	const std::string documentBytes = "\x0c\0\0\0" "\x10" "0\0" "\x01\0\0\0" "\0"s;
	const DocumentView document(documentBytes.data(), documentBytes.size());

	assertEqual(bodyOf([](Writer& writer) { writer.appendDouble("v", 1.5); }), traitsElement(1.5));
	assertEqual(bodyOf([](Writer& writer) { writer.appendBool("v", true); }), traitsElement(true));
	assertEqual(bodyOf([](Writer& writer) { writer.appendInt32("v", -2); }), traitsElement(Poco::Int32{-2}));
	assertEqual(bodyOf([](Writer& writer) { writer.appendInt64("v", 0x0102030405060708); }), traitsElement(Poco::Int64{0x0102030405060708}));
	assertEqual(bodyOf([](Writer& writer) { writer.appendString("v", "a\0b"s); }), traitsElement(std::string_view("a\0b", 3)));
	assertEqual(bodyOf([](Writer& writer) { writer.appendDateTime("v", Poco::Timestamp(-1500)); }), traitsElement(Poco::Timestamp(-1500)));
	assertEqual(bodyOf([&](Writer& writer) { writer.appendObjectId("v", id); }), traitsElement(id));
	assertEqual(bodyOf([&](Writer& writer) { writer.appendUUID("v", uuid); }), traitsElement(uuid));
	assertEqual(bodyOf([&](Writer& writer) { writer.appendDecimal128("v", decimal); }), traitsElement(decimal));
	assertEqual(bodyOf([](Writer& writer) { writer.appendNull("v"); }), traitsElement(nullptr));
	assertEqual(bodyOf([](Writer& writer) { writer.appendMinKey("v"); }), traitsElement(MinKey{}));
	assertEqual(bodyOf([](Writer& writer) { writer.appendMaxKey("v"); }), traitsElement(MaxKey{}));
	assertEqual(bodyOf([&](Writer& writer) { writer.appendTimestamp("v", timestamp); }),
		traitsElement(EncodedTimestamp{Poco::BSON::encodeTimestamp(timestamp)}));
	assertEqual(bodyOf([](Writer& writer) { writer.appendBinary("v", DATA, Binary::SUBTYPE_USER_DEFINED); }),
		traitsElement(BinaryValue{DATA, Binary::SUBTYPE_USER_DEFINED}));
	assertEqual(bodyOf([](Writer& writer) { writer.appendBinary("v", DATA, Binary::SUBTYPE_BINARY_OLD); }),
		traitsElement(BinaryValue{DATA, Binary::SUBTYPE_BINARY_OLD}));
	assertEqual(bodyOf([](Writer& writer) { writer.appendRegularExpression("v", "a", "mi"); }),
		traitsElement(RegularExpressionValue{"a", "mi"}));
	assertEqual(bodyOf([](Writer& writer) { writer.appendJavaScriptCode("v", "x = 1"); }), traitsElement(JavaScriptCodeValue{"x = 1"}));
	assertEqual(bodyOf([&](Writer& writer) { writer.appendDocument("v", document); }), traitsElement(document));
	assertEqual(bodyOf([&](Writer& writer) { writer.appendArray("v", ArrayView(document)); }), traitsElement(ArrayView(document)));

	// Written out, since the public appends and the traits share their code.
	assertEqual("\x05" "v\0" "\x07\0\0\0" "\x02" "\x03\0\0\0" "\x01\x02\x03"s, traitsElement(BinaryValue{DATA, Binary::SUBTYPE_BINARY_OLD}));
	assertEqual("\x0b" "v\0" "a\0" "imsx\0"s, traitsElement(RegularExpressionValue{"a", "xsmi"}));
	assertEqual("\x05" "v\0" "\x10\0\0\0" "\x04" "\x55\x0e\x84\x00\xe2\x9b\x41\xd4\xa7\x16\x44\x66\x55\x44\x00\x00"s, traitsElement(uuid));
}


void WriterTest::testBodiesMatchPublicAppends()
{
	static constexpr std::array<unsigned char, 3> DATA = {1, 2, 3};
	const BSONTimestamp timestamp{Poco::Timestamp::fromEpochTime(1700000000), 7};
	const ObjectId id("507f1f77bcf86cd799439011");
	const Poco::UUID uuid("550e8400-e29b-41d4-a716-446655440000");
	const Decimal128 decimal(0x0102030405060708, 0x1112131415161718);
	const std::string documentBytes = "\x0c\0\0\0" "\x10" "0\0" "\x01\0\0\0" "\0"s;
	const DocumentView document(documentBytes.data(), documentBytes.size());

	assertEqual(valueAfterName([](Writer& writer) { writer.appendBool("v", true); }), traitsBody(true));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendBool("v", false); }), traitsBody(false));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendInt32("v", -2); }), traitsBody(Poco::Int32{-2}));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendInt64("v", 0x0102030405060708); }), traitsBody(Poco::Int64{0x0102030405060708}));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendDouble("v", 1.5); }), traitsBody(1.5));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendString("v", "a\0b"s); }), traitsBody(std::string_view("a\0b", 3)));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendString("v", ""); }), traitsBody(std::string_view()));

	const Poco::Timestamp time(1700000000123456);
	assertEqual(valueAfterName([&](Writer& writer) { writer.appendDateTime("v", time); }), traitsBody(time));
	const Poco::Timestamp negative(-1500);
	assertEqual(valueAfterName([&](Writer& writer) { writer.appendDateTime("v", negative); }), traitsBody(negative));

	assertEqual(valueAfterName([&](Writer& writer) { writer.appendObjectId("v", id); }), traitsBody(id));
	assertEqual(valueAfterName([&](Writer& writer) { writer.appendDecimal128("v", decimal); }), traitsBody(decimal));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendNull("v"); }), traitsBody(nullptr));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendMinKey("v"); }), traitsBody(MinKey{}));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendMaxKey("v"); }), traitsBody(MaxKey{}));
	assertEqual(valueAfterName([&](Writer& writer) { writer.appendTimestamp("v", timestamp); }),
		traitsBody(EncodedTimestamp{Poco::BSON::encodeTimestamp(timestamp)}));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendBinary("v", DATA, Binary::SUBTYPE_USER_DEFINED); }),
		traitsBody(BinaryValue{DATA, Binary::SUBTYPE_USER_DEFINED}));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendBinary("v", DATA, Binary::SUBTYPE_BINARY_OLD); }),
		traitsBody(BinaryValue{DATA, Binary::SUBTYPE_BINARY_OLD}));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendBinary("v", {}, Binary::SUBTYPE_GENERIC); }),
		traitsBody(BinaryValue{{}, Binary::SUBTYPE_GENERIC}));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendRegularExpression("v", "a", "mi"); }),
		traitsBody(RegularExpressionValue{"a", "mi"}));
	assertEqual(valueAfterName([](Writer& writer) { writer.appendJavaScriptCode("v", "x = 1"); }), traitsBody(JavaScriptCodeValue{"x = 1"}));
	assertEqual(valueAfterName([&](Writer& writer) { writer.appendDocument("v", document); }), traitsBody(document));
	assertEqual(valueAfterName([&](Writer& writer) { writer.appendArray("v", ArrayView(document)); }), traitsBody(ArrayView(document)));

	const std::string uuidValue = valueAfterName([&](Writer& writer) { writer.appendUUID("v", uuid); });
	assertEqual(uuidValue, traitsBody(uuid));
	Writer growing;
	assertEqual(uuidValue, appendGrowing(growing, uuidValue.size(), [&] { Access::appendBody(growing, uuid); }));
}


void WriterTest::testStringBody()
{
	const std::string string = "abcdefghij";
	Writer growing = heapWriterWithDocument();
	const std::string_view value = DocumentView(growing.bytes()).find("s").value().extract<std::string_view>();
	const std::string expected = "\x0b\0\0\0"s + string + "\0"s;
	assertEqual(expected, appendGrowing(growing, expected.size(), [&] { Access::appendBody(growing, value); }));
}


void WriterTest::testStringBodyTooLarge()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// Not written to, so that the pages need not be backed by memory; Windows would commit them.
	if constexpr (sizeof(void*) < 8)
		return;
	const std::unique_ptr<char[]> pLarge = std::make_unique_for_overwrite<char[]>(Poco::BSON::MAX_SIZE);
	const std::string_view large(pLarge.get(), Poco::BSON::MAX_SIZE);

	Writer writer;
	writer.appendNull("n");
	const std::size_t size = writer.size();
	assertTrue(throws<Poco::RangeException>([&] { Access::appendBody(writer, large); }));
	assertTrue(throws<Poco::RangeException>([&] { Access::appendTraitsValue(writer, "s", large); }));
	assertTrue(throws<Poco::RangeException>([&] { writer.appendString("s", large); }));
	assertEqual(size, writer.size());
#endif
}


CppUnit::Test* WriterTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("WriterTest");

	CppUnit_addTest(pSuite, WriterTest, testFixedSizeValues);
	CppUnit_addTest(pSuite, WriterTest, testDateTimeTruncatesTowardZero);
	CppUnit_addTest(pSuite, WriterTest, testStringValues);
	CppUnit_addTest(pSuite, WriterTest, testRegularExpressionOptionsSorted);
	CppUnit_addTest(pSuite, WriterTest, testBinaryValues);
	CppUnit_addTest(pSuite, WriterTest, testOldBinaryRoundTrip);
	CppUnit_addTest(pSuite, WriterTest, testNestedDocumentsAndArrays);
	CppUnit_addTest(pSuite, WriterTest, testCopiedDocumentsAndElements);
	CppUnit_addTest(pSuite, WriterTest, testGrowthKeepsContent);
	CppUnit_addTest(pSuite, WriterTest, testGrowthLeavesRoomForTerminator);
	CppUnit_addTest(pSuite, WriterTest, testAppendFromOwnBytesWhileGrowing);
	CppUnit_addTest(pSuite, WriterTest, testMoveConstructionFromInline);
	CppUnit_addTest(pSuite, WriterTest, testMoveConstructionFromHeap);
	CppUnit_addTest(pSuite, WriterTest, testMoveAssignment);
	CppUnit_addTest(pSuite, WriterTest, testClearKeepsCapacity);
	CppUnit_addTest(pSuite, WriterTest, testReserve);
	CppUnit_addTest(pSuite, WriterTest, testTruncateKeepsCapacity);
	CppUnit_addTest(pSuite, WriterTest, testTruncateBeyondSizeAsserts);
	CppUnit_addTest(pSuite, WriterTest, testArrayIndexNames);
	CppUnit_addTest(pSuite, WriterTest, testArrayIndexElementName);
	CppUnit_addTest(pSuite, WriterTest, testElementNameSources);
	CppUnit_addTest(pSuite, WriterTest, testElementNameNullPointer);
	CppUnit_addTest(pSuite, WriterTest, testNullCharacterLeavesSizeUnchanged);
	CppUnit_addTest(pSuite, WriterTest, testTimestampOutOfRangeLeavesSizeUnchanged);
	CppUnit_addTest(pSuite, WriterTest, testOperationRunsOnce);
	CppUnit_addTest(pSuite, WriterTest, testOperationKeepsStartBuffer);
	CppUnit_addTest(pSuite, WriterTest, testOperationKeepsSourceOfGrowingAppend);
	CppUnit_addTest(pSuite, WriterTest, testOperationLimitsTruncate);
	CppUnit_addTest(pSuite, WriterTest, testElementHeader);
	CppUnit_addTest(pSuite, WriterTest, testElementsMatchPublicAppends);
	CppUnit_addTest(pSuite, WriterTest, testBodiesMatchPublicAppends);
	CppUnit_addTest(pSuite, WriterTest, testStringBody);
	CppUnit_addTest(pSuite, WriterTest, testStringBodyTooLarge);

	return pSuite;
}
