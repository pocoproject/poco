//
// ValidatorTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ValidatorTest.h"
#include "TestDocuments.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/Validator.h"
#include "Poco/BSON/Writer.h"
#include "Poco/Exception.h"
#include <array>
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>


using Poco::BSON::ArrayIndex;
using Poco::BSON::DocumentView;
using Poco::BSON::ElementType;
using Poco::BSON::ElementView;
using Poco::BSON::ValidateOptions;
using Poco::BSON::Writer;
using namespace std::string_literals;


namespace {


enum class Place
	// Where documentWithName() puts the element with the name.
{
	TOP_LEVEL, // in the outermost document: the path is the name
	NESTED,    // in the document "d": the path is d.<name>
	IN_ARRAY   // in the document that is the first element of the array "d.a": the path is d.a.0.<name>
};


constexpr ValidateOptions STRICT_OPTIONS{.allowEmptyNames = false, .allowDollarNames = false, .allowDotNames = false};


std::optional<std::string> rejection(std::span<const char> bytes, const ValidateOptions& options = {})
	// The message of the DataFormatException that validate() throws for the
	// document at the start of bytes, or no value if it accepts the document.
{
	try
	{
		Poco::BSON::validate(DocumentView(bytes), options);
	}
	catch (Poco::DataFormatException& exc)
	{
		return exc.message();
	}
	return std::nullopt;
}


std::optional<std::string> rejection(const Writer& writer, const ValidateOptions& options = {})
	// The rejection() of the document of the writer.
{
	return rejection(writer.bytes(), options);
}


Writer documentWithName(std::string_view name, Place place)
	// A document with an Int32 element of the name at the place.
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	if (place == Place::TOP_LEVEL)
	{
		writer.appendInt32(name, 1);
	}
	else
	{
		const std::size_t nested = writer.beginDocument("d");
		if (place == Place::NESTED)
		{
			writer.appendInt32(name, 1);
		}
		else
		{
			const std::size_t array = writer.beginArray("a");
			const std::size_t element = writer.beginDocument("0");
			writer.appendInt32(name, 1);
			writer.endDocument(element);
			writer.endDocument(array);
		}
		writer.endDocument(nested);
	}
	writer.endDocument(start);
	return writer;
}


Writer arrayWithNames(std::initializer_list<std::string_view> names)
	// A document with the array "a" whose Int32 elements have the names.
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	const std::size_t array = writer.beginArray("a");
	for (const std::string_view name: names)
		writer.appendInt32(name, 1);
	writer.endDocument(array);
	writer.endDocument(start);
	return writer;
}


Writer twoLevelsAround(std::string_view elements)
	// A document with the document "d" that holds the document "e" whose
	// elements are the raw bytes of elements; all sizes are correct.
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	const std::size_t outer = writer.beginDocument("d");
	const std::size_t inner = writer.beginDocument("e");
	writer.appendRaw(elements);
	writer.endDocument(inner);
	writer.endDocument(outer);
	writer.endDocument(start);
	return writer;
}


} // namespace


ValidatorTest::ValidatorTest(const std::string& name): CppUnit::TestCase(name)
{
}


ValidatorTest::~ValidatorTest() = default;


void ValidatorTest::setUp()
{
}


void ValidatorTest::tearDown()
{
}


void ValidatorTest::testEveryTypeAcceptedWithStrictOptions()
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	appendEveryType(writer, nullptr);
	const std::size_t nested = writer.beginDocument("doc");
	appendEveryType(writer, nullptr);
	writer.endDocument(nested);
	const std::size_t array = writer.beginArray("arr");
	ArrayIndex arrayIndex;
	appendEveryType(writer, &arrayIndex);
	const std::size_t element = writer.beginDocument(arrayIndex.name());
	writer.appendString("name", "value");
	writer.endDocument(element);
	arrayIndex.next();
	const std::size_t inner = writer.beginArray(arrayIndex.name());
	writer.endDocument(inner);
	writer.endDocument(array);
	writer.endDocument(start);

	assertFalse(rejection(writer).has_value());
	assertFalse(rejection(writer, STRICT_OPTIONS).has_value());
}


void ValidatorTest::testEmptyNames()
{
	ValidateOptions rejecting;
	rejecting.allowEmptyNames = false;

	assertFalse(rejection(documentWithName("", Place::TOP_LEVEL)).has_value());
	assertFalse(rejection(documentWithName("", Place::NESTED)).has_value());
	assertFalse(rejection(documentWithName("", Place::IN_ARRAY)).has_value());
	assertMessageEquals("BSON element : name is empty"s, rejection(documentWithName("", Place::TOP_LEVEL), rejecting).value_or("(accepted)"));
	assertMessageEquals("BSON element d.: name is empty"s, rejection(documentWithName("", Place::NESTED), rejecting).value_or("(accepted)"));
	assertMessageEquals("BSON element d.a.0.: name is empty"s, rejection(documentWithName("", Place::IN_ARRAY), rejecting).value_or("(accepted)"));

	assertMessageEquals("BSON element a.: array element is not named 0"s, rejection(arrayWithNames({""})).value_or("(accepted)"));
	assertMessageEquals("BSON element a.: name is empty"s, rejection(arrayWithNames({""}), rejecting).value_or("(accepted)"));
}


void ValidatorTest::testDollarNames()
{
	ValidateOptions rejecting;
	rejecting.allowDollarNames = false;

	assertFalse(rejection(documentWithName("$set", Place::TOP_LEVEL)).has_value());
	assertFalse(rejection(documentWithName("$set", Place::NESTED)).has_value());
	assertFalse(rejection(documentWithName("$set", Place::IN_ARRAY)).has_value());
	assertMessageEquals("BSON element $set: name starts with '$'"s, rejection(documentWithName("$set", Place::TOP_LEVEL), rejecting).value_or("(accepted)"));
	assertMessageEquals("BSON element d.$set: name starts with '$'"s, rejection(documentWithName("$set", Place::NESTED), rejecting).value_or("(accepted)"));
	assertMessageEquals("BSON element d.a.0.$set: name starts with '$'"s, rejection(documentWithName("$set", Place::IN_ARRAY), rejecting).value_or("(accepted)"));
	assertFalse(rejection(documentWithName("a$", Place::TOP_LEVEL), rejecting).has_value());

	assertMessageEquals("BSON element a.$0: name starts with '$'"s, rejection(arrayWithNames({"$0"}), rejecting).value_or("(accepted)"));
}


void ValidatorTest::testDotNames()
{
	ValidateOptions rejecting;
	rejecting.allowDotNames = false;

	assertFalse(rejection(documentWithName("x.y", Place::TOP_LEVEL)).has_value());
	assertFalse(rejection(documentWithName("x.y", Place::NESTED)).has_value());
	assertFalse(rejection(documentWithName("x.y", Place::IN_ARRAY)).has_value());
	assertMessageEquals("BSON element x.y: name contains '.'"s, rejection(documentWithName("x.y", Place::TOP_LEVEL), rejecting).value_or("(accepted)"));
	assertMessageEquals("BSON element d.x.y: name contains '.'"s, rejection(documentWithName("x.y", Place::NESTED), rejecting).value_or("(accepted)"));
	assertMessageEquals("BSON element d.a.0.x.y: name contains '.'"s, rejection(documentWithName("x.y", Place::IN_ARRAY), rejecting).value_or("(accepted)"));
	assertMessageEquals("BSON element .: name contains '.'"s, rejection(documentWithName(".", Place::TOP_LEVEL), rejecting).value_or("(accepted)"));

	assertMessageEquals("BSON element a.0.: name contains '.'"s, rejection(arrayWithNames({"0."}), rejecting).value_or("(accepted)"));
}


void ValidatorTest::testBooleanByte()
{
	Writer writer;
	const std::size_t start = writer.beginDocument();
	writer.appendRaw("\x08" "f\0" "\x00" "\x08" "t\0" "\x01"s);
	writer.endDocument(start);
	assertFalse(rejection(writer, STRICT_OPTIONS).has_value());

	writer.clear();
	const std::size_t two = writer.beginDocument();
	writer.appendRaw("\x08" "b\0" "\x02"s);
	writer.endDocument(two);
	assertMessageEquals("BSON element b: boolean value is not 0 or 1"s, rejection(writer).value_or("(accepted)"));

	assertMessageEquals("BSON element d.e.b: boolean value is not 0 or 1"s, rejection(twoLevelsAround("\x08" "b\0" "\xff"s)).value_or("(accepted)"));
}


void ValidatorTest::testArrayIndexOrder()
{
	assertFalse(rejection(arrayWithNames({})).has_value());
	assertFalse(rejection(arrayWithNames({"0", "1", "2"})).has_value());
	assertMessageEquals("BSON element a.1: array element is not named 0"s, rejection(arrayWithNames({"1", "0"})).value_or("(accepted)"));
	assertMessageEquals("BSON element a.00: array element is not named 0"s, rejection(arrayWithNames({"00"})).value_or("(accepted)"));
	assertMessageEquals("BSON element a.a: array element is not named 0"s, rejection(arrayWithNames({"a"})).value_or("(accepted)"));
	assertMessageEquals("BSON element a.2: array element is not named 1"s, rejection(arrayWithNames({"0", "2"})).value_or("(accepted)"));
	assertMessageEquals("BSON element a.0: array element is not named 1"s, rejection(arrayWithNames({"0", "0"})).value_or("(accepted)"));

	Writer nestedArray;
	const std::size_t document = nestedArray.beginDocument();
	const std::size_t outer = nestedArray.beginArray("a");
	const std::size_t inner = nestedArray.beginArray("0");
	nestedArray.appendInt32("0", 1);
	nestedArray.appendInt32("5", 2);
	nestedArray.endDocument(inner);
	nestedArray.endDocument(outer);
	nestedArray.endDocument(document);
	assertMessageEquals("BSON element a.0.5: array element is not named 1"s, rejection(nestedArray).value_or("(accepted)"));

	static constexpr std::size_t LONG_ARRAY_SIZE = 1002;
	Writer writer;
	const std::size_t start = writer.beginDocument();
	const std::size_t array = writer.beginArray("a");
	ArrayIndex index;
	for (std::size_t i = 0; i < LONG_ARRAY_SIZE; ++i)
	{
		writer.appendNull(index.name());
		index.next();
	}
	writer.endDocument(array);
	writer.endDocument(start);
	assertFalse(rejection(writer, STRICT_OPTIONS).has_value());
}


void ValidatorTest::testDepthLimit()
{
	assertFalse(rejection(nested(Poco::BSON::MAX_DEPTH, ElementType::ARRAY)).has_value());

	std::string path = "a";
	for (int level = 0; level < Poco::BSON::MAX_DEPTH; ++level)
		path += ".0";
	assertMessageEquals("BSON element " + path + ": nesting exceeds " + std::to_string(Poco::BSON::MAX_DEPTH) + " levels",
		rejection(nested(Poco::BSON::MAX_DEPTH + 1, ElementType::ARRAY)).value_or("(accepted)"));
}


void ValidatorTest::testStructureErrorsInNestedDocuments()
{
	// A string whose length runs past the end of its document, and an element list that ends
	// before the size of its document: the outer levels read without an error.
	const std::array<Writer, 2> documents = {
		twoLevelsAround("\x02" "s\0" "\x10\0\0\0" "abc\0"s),
		twoLevelsAround("\x10" "i\0" "\x01\0\0\0" "\0" "\0\0\0"s)};
	const std::array<std::string, 2> messages = {
		"BSON element d.e: BSON element s needs 20 bytes, 8 are left in its document"s,
		"BSON element d.e: BSON document ends before its declared size 16"s};
	for (std::size_t i = 0; i < documents.size(); ++i)
	{
		const DocumentView view(documents[i].bytes());
		assertEqual(1, view.count());
		const std::optional<ElementView> nested = view.find("d");
		assertTrue(nested.has_value());
		assertEqual(1, nested->extract<DocumentView>().count());

		assertMessageEquals(messages[i], rejection(view.bytes()).value_or("(accepted)"));
	}
}


void ValidatorTest::testUnsupportedTypeInNestedDocument()
{
	const Writer writer = twoLevelsAround("\x0e" "u\0" "\x02\0\0\0" "x\0"s);
	try
	{
		Poco::BSON::validate(DocumentView(writer.bytes()));
		fail("validate() must reject an element of a deprecated type");
	}
	catch (Poco::NotImplementedException& exc)
	{
		assertMessageEquals("BSON element d.e: BSON element u has the unsupported type 0x0E"s, exc.message());
	}
}


CppUnit::Test* ValidatorTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ValidatorTest");

	CppUnit_addTest(pSuite, ValidatorTest, testEveryTypeAcceptedWithStrictOptions);
	CppUnit_addTest(pSuite, ValidatorTest, testEmptyNames);
	CppUnit_addTest(pSuite, ValidatorTest, testDollarNames);
	CppUnit_addTest(pSuite, ValidatorTest, testDotNames);
	CppUnit_addTest(pSuite, ValidatorTest, testBooleanByte);
	CppUnit_addTest(pSuite, ValidatorTest, testArrayIndexOrder);
	CppUnit_addTest(pSuite, ValidatorTest, testDepthLimit);
	CppUnit_addTest(pSuite, ValidatorTest, testStructureErrorsInNestedDocuments);
	CppUnit_addTest(pSuite, ValidatorTest, testUnsupportedTypeInNestedDocument);

	return pSuite;
}
