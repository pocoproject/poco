//
// JSONTest.h
//
// Definition of the JSONTest class.
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef JSONTest_INCLUDED
#define JSONTest_INCLUDED


#include "Poco/JSON/JSON.h"
#include "CppUnit/TestCase.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Parser.h"
#include "Poco/JSON/Query.h"
#include "Poco/JSON/JSONException.h"
#include "Poco/JSON/Stringifier.h"
#include "Poco/JSON/ParseHandler.h"
#include "Poco/JSON/PrintHandler.h"
#include "Poco/JSON/Template.h"
#include <sstream>


class JSONTest: public CppUnit::TestCase
{
public:
	explicit JSONTest(const std::string& name);
	~JSONTest() override;

	void testNullProperty();
	void testTrueProperty();
	void testFalseProperty();
	void testNumberProperty();
	void testUnsignedNumberProperty();
#if defined(POCO_HAVE_INT64)
	void testNumber64Property();
	void testUnsignedNumber64Property();
#endif
	void testStringProperty();
	void testEmptyObject();
	void testEmptyPropertyName();
	void testComplexObject();
	void testDoubleProperty();
	void testDouble2Property();
	void testDouble3Property();
	void testObjectProperty();
	void testObjectArray();
	void testArrayOfObjects();
	void testEmptyArray();
	void testNestedArray();
	void testNullElement();
	void testTrueElement();
	void testFalseElement();
	void testNumberElement();
	void testStringElement();
	void testEmptyObjectElement();
	void testDoubleElement();
	void testSetArrayElement();
	void testOptValue();
	void testQuery();
	void testComment();
	void testPrintHandler();
	void testPrintHandlerKeepsNumbers();
	void testPrintHandlerFloatingPoint();
	void testPrintHandlerIntegerFormat();
	void testPrintHandlerFieldWidth();
	void testHandlerStringLiteral();
	void testParserReuseAfterFailure();
	void testPrintHandlerReuseAfterFailure();
	void testParserPreservesJSONExceptionWhenResetThrows();
	void testParserWithoutHandler();
	void testParserValueLimit();
	void testStringify();
	void testStringifyNaN();
	void testStringifyInfinity();
	void testStringifyUUID();
	void testStringifyChar();
	void testStringifyNullPointer();
	void testStringifyContainerOptions();
	void testStringifyNestedOptions();
	void testOrderedStructFromArray();
	void testStringifyDoubleBeyondIntegerRange();
	void testStringifyNegativeZero();
	void testStringifyPreserveOrder();
	void testVarConvert();

	void testBasicJson();

	void testValidJanssonFiles();
	void testInvalidJanssonFiles();
	void testTemplate();
	void testUnicode();
	void testInvalidUnicodeJanssonFiles();
	void testEscape0();
	void testNonEscapeUnicode();
	void testEscapeUnicode();
	void testStringifyKeepsFlags();
	void testConcurrentStringify();
	void testConcurrentIteration();
	void testConcurrentConversion();
	void testDoubleBeyondIntegerRangeRoundTrip();

	void testCopy();
	void testCopyAssign();
	void testCopyArrayStruct();
	void testMove();
	void testRemove();
	void testSetExistingKey();

	void testEnum();
	void testEmbeddedNulKey();
	void testCommentsInStrings();
	void testVarMoveKeepsContent();
	void testVarExtractByTypeId();
	void testArrayVarIsArray();
	void testArrayVarElementAccess();
	void testObjectVarElementAccess();
	void testObjectFind();
	void testArrayVarWriteSeenByConversion();
	void testObjectVarWriteSeenByConversion();
	void testObjectIteratorWriteSeenByConversion();
	void testNestedWriteSeenByConversion();
	void testConversionReturnsNewValue();
	void testConversionOfTemporary();
	void testConversionOfNullPointer();
	void testConversionOfNestedNullPointer();
	void testConversionOfNestedValue();
	void testVarConversionMessages();
	void testOrderedObjectVarIteration();
	void testVarOrderWithObject();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	std::string getTestFilesPath(const std::string& type);

	template <typename T>
	void testNumber(T number)
	{
		std::ostringstream os;
		os << "{ \"test\" : " << number << " }";
		std::string json = os.str();
		Poco::JSON::Parser parser;
		Poco::Dynamic::Var result;

		try
		{
			result = parser.parse(json);
		}
		catch (Poco::JSON::JSONException& jsone)
		{
			std::cout << jsone.message() << std::endl;
			assertTrue  (false);
		}

		assertTrue  (result.type() == typeid(Poco::JSON::Object::Ptr));

		Poco::JSON::Object::Ptr object = result.extract<Poco::JSON::Object::Ptr>();
		Poco::Dynamic::Var test = object->get("test");
		assertTrue  (test.isNumeric());
		T value = test;
		assertTrue  (value == number);

		Poco::DynamicStruct ds = *object;
		assertTrue  (!ds["test"].isEmpty());
		assertTrue  (ds["test"].isNumeric());
		assertTrue  (ds["test"] == number);

		const Poco::DynamicStruct& rds = *object;
		assertTrue  (!rds["test"].isEmpty());
		assertTrue  (rds["test"].isNumeric());
		assertTrue  (rds["test"] == number);
	}
};


#endif // JSONTest_INCLUDED
