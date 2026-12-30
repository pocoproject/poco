//
// JSONTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "JSONTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Path.h"
#include "Poco/Environment.h"
#include "Poco/File.h"
#include "Poco/FileStream.h"
#include "Poco/Glob.h"
#include "Poco/UTF8Encoding.h"
#include "Poco/UTF8String.h"
#include "Poco/Latin1Encoding.h"
#include "Poco/TextConverter.h"
#include "Poco/Nullable.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Dynamic/Pair.h"
#include "Poco/Exception.h"
#include "Poco/DateTime.h"
#include "Poco/Exception.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <set>
#include <iomanip>
#include <iostream>
#include <exception>
#include <future>
#include <limits>
#include <locale>
#include <sstream>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>


using namespace Poco::JSON;
using namespace Poco::Dynamic;
using Poco::DynamicStruct;
using Poco::DateTime;


namespace {


class ResetTestHandler: public ParseHandler
{
public:
	ResetTestHandler() = default;

	void reset() override;
	[[nodiscard]] int resetCalls() const;

private:
	int _resetCalls = 0;
};


void ResetTestHandler::reset()
{
	++_resetCalls;
	throw Poco::IllegalStateException("reset failure");
}


int ResetTestHandler::resetCalls() const
{
	return _resetCalls;
}


class GroupingPunctuation: public std::numpunct<char>
	/// Writes 1000 as 1.000.
{
protected:
	[[nodiscard]] char do_thousands_sep() const override
	{
		return '.';
	}

	[[nodiscard]] std::string do_grouping() const override
	{
		return "\3";
	}
};


Var parseInput(Parser& parser, const std::string& json, bool useStream)
{
	if (useStream)
	{
		std::istringstream input(json);
		return parser.parse(input);
	}
	return parser.parse(json);
}


} // namespace


JSONTest::JSONTest(const std::string& name): CppUnit::TestCase("JSON")
{

}


JSONTest::~JSONTest() = default;


void JSONTest::setUp()
{
}


void JSONTest::tearDown()
{
}


void JSONTest::testNullProperty()
{
	std::string json = "{ \"test\" : null }";
	Parser parser;

	Var result;
	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}
	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	assertTrue (object->isNull("test"));
	Var test = object->get("test");
	assertTrue (test.isEmpty());

	Poco::Nullable<int> test2 = object->getNullableValue<int>("test");
	assertTrue (test2.isNull());

	DynamicStruct ds = *object;
	assertTrue (ds["test"].isEmpty());

	const DynamicStruct& rds = *object;
	assertTrue (rds["test"].isEmpty());
}


void JSONTest::testTrueProperty()
{
	std::string json = "{ \"test\" : true }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	Var test = object->get("test");
	assertTrue (test.type() == typeid(bool));
	bool value = test;
	assertTrue (value);

	DynamicStruct ds = *object;
	assertTrue (!ds["test"].isEmpty());
	assertTrue (ds["test"]);

	const DynamicStruct& rds = *object;
	assertTrue (!rds["test"].isEmpty());
	assertTrue (rds["test"]);
}


void JSONTest::testFalseProperty()
{
	std::string json = "{ \"test\" : false }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	Var test = object->get("test");
	assertTrue (test.type() == typeid(bool));
	bool value = test;
	assertTrue (!value);

	DynamicStruct ds = *object;
	assertTrue (!ds["test"].isEmpty());
	assertTrue (!ds["test"]);

	const DynamicStruct& rds = *object;
	assertTrue (!rds["test"].isEmpty());
	assertTrue (!rds["test"]);
}


void JSONTest::testNumberProperty()
{
	testNumber(1969);
	testNumber(-1969);
	testNumber(1969.5);
	testNumber(-1969.5);
}


void JSONTest::testUnsignedNumberProperty()
{
	// 4294967295 == unsigned(-1)
	std::string json = "{ \"test\" : 4294967295 }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	Var test = object->get("test");
	assertTrue (test.isNumeric());
	assertTrue (test.isInteger());
	Poco::UInt32 value = test;
	assertTrue (value == -1);

	DynamicStruct ds = *object;
	assertTrue (!ds["test"].isEmpty());
	assertTrue (ds["test"].isNumeric());
	assertTrue (ds["test"].isInteger());
	assertTrue (ds["test"] == 4294967295u);
	value = ds["test"];
	assertTrue (value == -1);

	const DynamicStruct& rds = *object;
	assertTrue (!rds["test"].isEmpty());
	assertTrue (rds["test"].isNumeric());
	assertTrue (rds["test"].isInteger());
	assertTrue (rds["test"] == 4294967295u);
	value = rds["test"];
	assertTrue (value == -1);
}

#if defined(POCO_HAVE_INT64)


void JSONTest::testNumber64Property()
{
	std::string json = "{ \"test\" : -5000000000000000 }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object object = *result.extract<Object::Ptr>();
	Var test = object.get("test");
	assertTrue (test.isInteger());
	Poco::Int64 value = test;
	assertTrue (value == -5000000000000000ll);

	DynamicStruct ds = object;
	assertTrue (!ds["test"].isEmpty());
	assertTrue (ds["test"].isNumeric());
	assertTrue (ds["test"].isInteger());
	assertTrue (ds["test"] == -5000000000000000ll);
	value = ds["test"];
	assertTrue (value == -5000000000000000ll);

	const DynamicStruct& rds = object;
	assertTrue (!rds["test"].isEmpty());
	assertTrue (rds["test"].isNumeric());
	assertTrue (rds["test"].isInteger());
	assertTrue (rds["test"] == -5000000000000000ll);
	value = rds["test"];
	assertTrue (value == -5000000000000000ll);
}


void JSONTest::testUnsignedNumber64Property()
{
	// 18446744073709551615 == UInt64(-1)
	std::string json = "{ \"test\" : 18446744073709551615 }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	Var test = object->get("test");
	assertTrue (test.isInteger());
	Poco::UInt64 value = test;
	assertTrue (value == -1);
	DynamicStruct ds = *object;
	assertTrue (!ds["test"].isEmpty());
	assertTrue (ds["test"].isNumeric());
	assertTrue (ds["test"].isInteger());
	assertTrue (ds["test"] == 18446744073709551615ull);
	value = ds["test"];
	assertTrue (value == -1);

	const DynamicStruct& rds = *object;
	assertTrue (!rds["test"].isEmpty());
	assertTrue (rds["test"].isNumeric());
	assertTrue (rds["test"].isInteger());
	assertTrue (rds["test"] == 18446744073709551615ull);
	value = rds["test"];
	assertTrue (value == -1);
}

#endif


void JSONTest::testStringProperty()
{
	std::string json = "{ \"test\" : \"value\" }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object object = *result.extract<Object::Ptr>();
	Var test = object.get("test");
	assertTrue (test.isString());
	std::string value = test.convert<std::string>();
	assertTrue (value.compare("value") == 0);

	object.set("test2", 'a');
	std::ostringstream ostr;
	object.stringify(ostr);
	assertTrue (ostr.str() == "{\"test\":\"value\",\"test2\":\"a\"}");

	DynamicStruct ds = object;
	assertTrue (!ds["test"].isEmpty());
	assertTrue (ds["test"].isString());
	assertTrue (!ds["test"].isInteger());
	assertTrue (ds["test"] == "value");
	value = ds["test"].toString();
	assertTrue (value == "value");

	const DynamicStruct& rds = object;
	assertTrue (!rds["test"].isEmpty());
	assertTrue (rds["test"].isString());
	assertTrue (!rds["test"].isInteger());
	assertTrue (rds["test"] == "value");
	value = rds["test"].toString();
	assertTrue (value == "value");
}


void JSONTest::testEmptyObject()
{
	std::string json = "{}";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	assertTrue (object->size() == 0);

	DynamicStruct ds = *object;
	assertTrue (ds.size() == 0);

	const DynamicStruct& rds = *object;
	assertTrue (rds.size() == 0);
}


void JSONTest::testEmptyPropertyName()
{
	std::string json = "{\"\": 42}";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	assertTrue (object->size() == 1);

	DynamicStruct ds = *object;
	assertTrue (ds.size() == 1);

	const DynamicStruct& rds = *object;
	assertTrue (rds.size() == 1);

	assertTrue (ds[""] == 42);
}


void JSONTest::testComplexObject()
{
	std::string json =
	"{"
		"\"id\": 1,"
		"\"jsonrpc\": \"2.0\","
		"\"total\": 1,"
		"\"result\": ["
			"{"
				"\"id\": 1,"
				"\"guid\": \"67acfb26-17eb-4a75-bdbd-f0669b7d8f73\","
				"\"picture\": \"http://placehold.it/32x32\","
				"\"age\": 40,"
				"\"name\": \"Angelina Crossman\","
				"\"gender\": \"female\","
				"\"company\": \"Raylog\","
				"\"phone\": \"892-470-2803\","
				"\"email\": \"angelina@raylog.com\","
				"\"address\": \"20726, CostaMesa, Horatio Streets\","
				"\"about\": \"Consectetuer suscipit volutpat eros dolor euismod, "
				"et dignissim in feugiat sed, ea tation exerci quis. Consectetuer, "
				"dolor dolore ad vero ullamcorper, tincidunt facilisis at in facilisi, "
				"iusto illum illum. Autem nibh, sed elit consequat volutpat tation, "
				"nisl lorem lorem sed tation, facilisis dolore. Augue odio molestie, "
				"dolor zzril nostrud aliquam sed, wisi dolor et ut iusto, ea. Magna "
				"ex qui facilisi, hendrerit quis in eros ut, zzril nibh dolore nisl "
				"suscipit, vulputate elit ut lobortis exerci, nulla dolore eros at "
				"aliquam, ullamcorper vero ad iusto. Adipiscing, nisl eros exerci "
				"nisl vel, erat in luptatum in duis, iusto.\","
				"\"registered\": \"2008-04-09T11:13:17 +05:00\","
				"\"tags\": ["
					"\"ut\","
					"\"accumsan\","
					"\"feugait\","
					"\"ex\","
					"\"odio\","
					"\"consequat\","
					"\"delenit\""
				"],"
				"\"friends\": ["
					"{"
						"\"id\": 1,"
						"\"name\": \"Hailey Hardman\""
					"},"
					"{"
						"\"id\": 2,"
						"\"name\": \"Bailey Oldridge\""
					"},"
					"{"
						"\"id\": 3,"
						"\"name\": \"Makayla Campbell\""
					"}"
				"]"
			"}"
		"]"
	"}";

	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	assertTrue (object->size() > 0);

	Object::NameList names = object->getNames();
	assertTrue (names.size() == 4);
	assertTrue (names[0] == "id");
	assertTrue (names[1] == "jsonrpc");
	assertTrue (names[2] == "result");
	assertTrue (names[3] == "total");

	DynamicStruct ds = *object;
	assertTrue (ds.size() > 0);
	assertTrue (ds["id"] == 1);
	assertTrue (ds["jsonrpc"] == 2.0);

	assertTrue (ds["result"].isArray());
	assertTrue (ds["result"].size() == 1);
	assertTrue (ds["result"][0].isStruct());
	assertTrue (ds["result"][0]["id"] == 1);
	assertTrue (ds["result"][0]["guid"] == "67acfb26-17eb-4a75-bdbd-f0669b7d8f73");
	assertTrue (ds["result"][0]["age"] == 40);
	assertTrue (ds["result"][0]["name"] == "Angelina Crossman");
	assertTrue (ds["result"][0]["gender"] == "female");
	assertTrue (ds["result"][0]["company"] == "Raylog");
	assertTrue (ds["result"][0]["phone"] == "892-470-2803");
	assertTrue (ds["result"][0]["email"] == "angelina@raylog.com");
	assertTrue (ds["result"][0]["address"] == "20726, CostaMesa, Horatio Streets");
	assertTrue (ds["result"][0]["about"] == "Consectetuer suscipit volutpat eros dolor euismod, "
		"et dignissim in feugiat sed, ea tation exerci quis. Consectetuer, "
		"dolor dolore ad vero ullamcorper, tincidunt facilisis at in facilisi, "
		"iusto illum illum. Autem nibh, sed elit consequat volutpat tation, "
		"nisl lorem lorem sed tation, facilisis dolore. Augue odio molestie, "
		"dolor zzril nostrud aliquam sed, wisi dolor et ut iusto, ea. Magna "
		"ex qui facilisi, hendrerit quis in eros ut, zzril nibh dolore nisl "
		"suscipit, vulputate elit ut lobortis exerci, nulla dolore eros at "
		"aliquam, ullamcorper vero ad iusto. Adipiscing, nisl eros exerci "
		"nisl vel, erat in luptatum in duis, iusto.");
	assertTrue (ds["result"][0]["registered"] == "2008-04-09T11:13:17 +05:00");

	assertTrue (ds["result"][0]["tags"].isArray());
	assertTrue (ds["result"][0]["tags"].size() == 7);
	assertTrue (ds["result"][0]["tags"][0] == "ut");
	assertTrue (ds["result"][0]["tags"][1] == "accumsan");
	assertTrue (ds["result"][0]["tags"][2] == "feugait");
	assertTrue (ds["result"][0]["tags"][3] == "ex");
	assertTrue (ds["result"][0]["tags"][4] == "odio");
	assertTrue (ds["result"][0]["tags"][5] == "consequat");
	assertTrue (ds["result"][0]["tags"][6] == "delenit");

	assertTrue (ds["result"][0]["friends"][0].isStruct());
	assertTrue (ds["result"][0]["friends"][0]["id"] == 1);
	assertTrue (ds["result"][0]["friends"][0]["name"] == "Hailey Hardman");
	assertTrue (ds["result"][0]["friends"][1]["id"] == 2);
	assertTrue (ds["result"][0]["friends"][1]["name"] == "Bailey Oldridge");
	assertTrue (ds["result"][0]["friends"][2]["id"] == 3);
	assertTrue (ds["result"][0]["friends"][2]["name"] == "Makayla Campbell");

	const DynamicStruct& rds = *object;
	assertTrue (rds.size() > 0);
}


void JSONTest::testDoubleProperty()
{
	std::string json = "{ \"test\" : 1234.5 }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	Var test = object->get("test");
	assertTrue (test.isNumeric());
	double value = test;
	assertTrue (value == 1234.5);

	DynamicStruct ds = *object;
	assertTrue (ds["test"] == 1234.5);
}


void JSONTest::testDouble2Property()
{
	std::string json = "{ \"test\" : 12e34 }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	Var test = object->get("test");
	assertTrue (test.isNumeric());
	double value = test;
	assertTrue (value >= 1.99e34 && value <= 12.01e34);
}


void JSONTest::testDouble3Property()
{
	std::string json = "{ \"test\" : 12e-34 }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	Var test = object->get("test");
	assertTrue (test.isNumeric());
	double value = test;
	assertTrue (value == 12e-34);
}


void JSONTest::testObjectProperty()
{
	std::string json = "{ \"test\" : { \"property\" : \"value\" } }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	assertTrue (object->isObject("test"));
	assertTrue (!object->isArray("test"));

	assertTrue (!object->isArray("nonExistentKey"));
	assertTrue (!object->isObject("nonExistentKey"));

	Var test = object->get("test");
	assertTrue (test.type() == typeid(Object::Ptr));
	Object::Ptr subObject = test.extract<Object::Ptr>();

	test = subObject->get("property");
	assertTrue (test.isString());
	std::string value = test.convert<std::string>();
	assertTrue (value.compare("value") == 0);

	DynamicStruct ds = *object;
	assertTrue (ds["test"].isStruct());
	assertTrue (ds["test"]["property"] == "value");

	// make sure that Object is recognized as such
	{
		Object obj;
		Object inner;
		inner.set("some_number", 5);
		inner.set("some_string", "xyz");
		std::string key = "new_object";
		obj.set(key, inner);
		assertTrue (obj.isObject(key));
	}

	// make sure that Object pointer is recognized as Object
	{
		Object obj;
		Poco::JSON::Object::Ptr inner = new Poco::JSON::Object;
		inner->set("some_number", 5);
		inner->set("some_string", "xyz");
		std::string key = "new_object";
		obj.set(key, inner);
		assertTrue (obj.isObject(key));
	}
}


void JSONTest::testObjectArray()
{
	std::string json = "{ \"test\" : { \"test1\" : [1, 2, 3], \"test2\" : 4 } }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));
	Object::Ptr object = result.extract<Object::Ptr>();
	assertTrue (object->isObject("test"));
	Object::Ptr subObject = object->getObject("test");
	assertTrue (!subObject->isObject("test1"));
	assertTrue (subObject->isArray("test1"));
	assertTrue (!subObject->isObject("test2"));
	assertTrue (!subObject->isArray("test2"));

	DynamicStruct ds = *object;
	assertTrue (ds.size() > 0);
	assertTrue (ds.size() == 1);

	assertTrue (ds["test"].isStruct());
	assertTrue (ds["test"]["test1"].isArray());
	assertTrue (ds["test"]["test1"].size() == 3);
	assertTrue (ds["test"]["test1"][0] == 1);
	assertTrue (ds["test"]["test1"][1] == 2);
	assertTrue (ds["test"]["test1"][2] == 3);
	assertTrue (ds["test"]["test2"] == 4);

	object->set("test3", "another top level value");
	ds = std::move(*object);
	assertTrue (ds.size() == 2);
	assertTrue (ds["test"].isStruct());
	assertTrue (ds["test"]["test1"].isArray());
	assertTrue (ds["test"]["test1"].size() == 3);
	assertTrue (ds["test"]["test1"][0] == 1);
	assertTrue (ds["test"]["test1"][1] == 2);
	assertTrue (ds["test"]["test1"][2] == 3);
	assertTrue (ds["test"]["test2"] == 4);
	assertTrue (ds["test3"] == "another top level value");
}


void JSONTest::testArrayOfObjects()
{
	std::string json = "[ {\"test\" : 0}, { \"test1\" : [1, 2, 3], \"test2\" : 4 } ]";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.isArray());
	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));
	Poco::JSON::Array::Ptr arr = result.extract<Poco::JSON::Array::Ptr>();
	Object::Ptr object = arr->getObject(0);
	assertTrue (object->getValue<int>("test") == 0);
	Object::Ptr subObject = arr->getObject(1);
	Poco::JSON::Array::Ptr subArr = subObject->getArray("test1");
	result = subArr->get(0);
	assertTrue (result == 1);

	Poco::Dynamic::Array da = *arr;
	assertTrue (da.size() == 2);
	assertTrue (da[0].isStruct());
	assertTrue (da[0]["test"] == 0);
	assertTrue (da[1].isStruct());
	assertTrue (da[1]["test1"].isArray());
	assertTrue (da[1]["test1"][0] == 1);
	assertTrue (da[1]["test1"][1] == 2);
	assertTrue (da[1]["test1"][2] == 3);
	assertTrue (da[1]["test2"] == 4);
}


void JSONTest::testEmptyArray()
{
	std::string json = "[]";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));

	Poco::JSON::Array::Ptr array = result.extract<Poco::JSON::Array::Ptr>();
	assertTrue (array->size() == 0);
	assertTrue (array->empty());

	Poco::Dynamic::Array da = *array;
	assertTrue (da.size() == 0);
	assertTrue (da.empty());
}


void JSONTest::testNestedArray()
{
	std::string json = "[[[[]]]]";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));

	Poco::JSON::Array::Ptr array = result.extract<Poco::JSON::Array::Ptr>();
	assertTrue (array->size() == 1);
	assertTrue (!array->empty());

	Poco::Dynamic::Array da = *array;
	assertTrue (da.size() == 1);
	assertTrue (da[0].size() == 1);
	assertTrue (!da.empty());
	assertTrue (da[0][0].size() == 1);
	assertTrue (da[0][0][0].size() == 0);
}


void JSONTest::testNullElement()
{
	std::string json = "[ null ]";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));

	Poco::JSON::Array::Ptr array = result.extract<Poco::JSON::Array::Ptr>();
	assertTrue (array->isNull(0));
	Var test = array->get(0);
	assertTrue (test.isEmpty());

	Poco::Dynamic::Array da = *array;
	assertTrue (da.size() == 1);
	assertTrue (da[0].isEmpty());
}


void JSONTest::testTrueElement()
{
	std::string json = "[ true ]";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));

	Poco::JSON::Array::Ptr array = result.extract<Poco::JSON::Array::Ptr>();
	Var test = array->get(0);
	assertTrue (test.type() == typeid(bool));
	bool value = test;
	assertTrue (value);

	Poco::Dynamic::Array da = *array;
	assertTrue (da.size() == 1);
	assertTrue (da[0]);
}


void JSONTest::testFalseElement()
{
	std::string json = "[ false ]";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));

	Poco::JSON::Array::Ptr array = result.extract<Poco::JSON::Array::Ptr>();
	Var test = array->get(0);
	assertTrue (test.type() == typeid(bool));
	bool value = test;
	assertTrue (!value);

	Poco::Dynamic::Array da = *array;
	assertTrue (da.size() == 1);
	assertTrue (!da[0]);
}


void JSONTest::testNumberElement()
{
	std::string json = "[ 1969 ]";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));

	Poco::JSON::Array::Ptr array = result.extract<Poco::JSON::Array::Ptr>();
	Var test = array->get(0);
	assertTrue (test.isInteger());
	int value = test;
	assertTrue (value == 1969);

	Poco::Dynamic::Array da = *array;
	assertTrue (da.size() == 1);
	assertTrue (da[0] == 1969);
}


void JSONTest::testStringElement()
{
	std::string json = "[ \"value\" ]";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));

	Poco::JSON::Array::Ptr array = result.extract<Poco::JSON::Array::Ptr>();
	Var test = array->get(0);
	assertTrue (test.isString());
	std::string value = test.convert<std::string>();
	assertTrue (value.compare("value") == 0);

	Poco::Dynamic::Array da = *array;
	assertTrue (da.size() == 1);
	assertTrue (da[0] == "value");

	std::stringstream s;
	json = "[ \"\\u0017\" ]";
	Var v = Parser().parse(json);
	Stringifier::condense(v, s);
	std::string ss = s.str();
	assertTrue (s.str() == "[\"\\u0017\"]");
}


void JSONTest::testEmptyObjectElement()
{
	std::string json = "[{}]";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));

	Poco::JSON::Array::Ptr array = result.extract<Poco::JSON::Array::Ptr>();
	Object::Ptr object = array->getObject(0);
	assertTrue (object->size() == 0);

	Poco::Dynamic::Array da = *array;
	assertTrue (da.size() == 1);
	assertTrue (da[0].isStruct());
	assertTrue (da[0].size() == 0);
}


void JSONTest::testDoubleElement()
{
	std::string json = "[ 1234.5 ]";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));

	Poco::JSON::Array::Ptr array = result.extract<Poco::JSON::Array::Ptr>();
	Var test = array->get(0);
	assertTrue (test.isNumeric());
	double value = test;
	assertTrue (value == 1234.5);

	Poco::Dynamic::Array da = *array;
	assertTrue (da.size() == 1);
	assertTrue (da[0] == 1234.5);
}


void JSONTest::testSetArrayElement()
{
	std::string json = "[]";
	Parser parser;
	Var result = parser.parse(json);
	Poco::JSON::Array::Ptr array = result.extract<Poco::JSON::Array::Ptr>();

	Poco::Dynamic::Array dynArray = *array;
	assertTrue (dynArray.size() == 0);

	// array[0] = 7
	array->set(0, 7);
	assertTrue (array->size() == 1);
	assertTrue (array->getElement<int>(0) == 7);

	dynArray = *array;
	assertTrue (dynArray.size() == 1);
	assertTrue (dynArray[0] == 7);

	// array[2] = "foo"
	array->set(2, std::string("foo"));
	assertTrue (array->size() == 3);
	assertTrue (array->getElement<int>(0) == 7);
	assertTrue (array->isNull(1));
	assertTrue (array->getElement<std::string>(2) == "foo");

	dynArray = *array;
	assertTrue (dynArray.size() == 3);
	assertTrue (dynArray[0] == 7);
	assertTrue (dynArray[1].isEmpty());
	assertTrue (dynArray[2] == "foo");

	// array[1] = 13
	array->set(1, 13);
	assertTrue (array->size() == 3);
	assertTrue (array->getElement<int>(0) == 7);
	assertTrue (array->getElement<int>(1) == 13);
	assertTrue (array->getElement<std::string>(2) == "foo");

	dynArray = std::move(*array);
	assertTrue (dynArray.size() == 3);
	assertTrue (dynArray[0] == 7);
	assertTrue (dynArray[1] == 13);
	assertTrue (dynArray[2] == "foo");

	dynArray.clear();
	assertTrue (dynArray.size() == 0);
}


void JSONTest::testOptValue()
{
	std::string json = "{ }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	int n = object->optValue("test", 123);
	assertTrue (n == 123);
}


void JSONTest::testQuery()
{
	std::string json = "{ \"name\" : \"Franky\", \"children\" : [ \"Jonas\", \"Ellen\" ], \"address\": { \"street\": \"A Street\", \"number\": 123, \"city\":\"The City\"} }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Query query(result);

	std::string firstChild = query.findValue("children[0]", "");
	assertTrue (firstChild.compare("Jonas") == 0);
	std::string secondChild = query.findValue("children[1]", "");
	assertTrue (secondChild.compare("Ellen") == 0);
	std::string thirdChild = query.findValue("children[2]", "");
	assertTrue (thirdChild.empty());

	Poco::DynamicStruct ds = *result.extract<Object::Ptr>();
	assertTrue (ds["name"] == "Franky");
	assertTrue (ds["children"].size() == 2);
	assertTrue (ds["children"][0] == "Jonas");
	assertTrue (ds["children"][1] == "Ellen");

	Object::Ptr pAddress = query.findObject("address");
	assertTrue (pAddress->getValue<std::string>("street") == "A Street");
	pAddress = query.findObject("bad address");
	assertTrue (pAddress.isNull());

	Object address;
	address.set("dummy", 123);
	static_cast<void>(query.findObject("bad address", address));
	assertTrue (!address.has("dummy"));
	Object& rAddress = query.findObject("address", address);
	assertTrue (rAddress.getValue<int>("number") == 123);

	Var badAddr = query.find("address.street.anotherObject");
	assertTrue (badAddr.isEmpty());

	using Poco::JSON::Array;

	Array::Ptr pChildren = query.findArray("children");
	assertTrue (pChildren->getElement<std::string>(0) == "Jonas");
	pChildren = query.findArray("no children");
	assertTrue (pChildren.isNull());

	Array children;
	children.add("dummy");
	static_cast<void>(query.findArray("no children", children));
	assertTrue (children.size() == 0);
	Array& rChildren = query.findArray("children", children);
	assertTrue (rChildren.getElement<std::string>(1) == "Ellen");

	Object::Ptr pObj = new Poco::JSON::Object;
	pObj->set("Id", 22);

	Query queryPointer(pObj);
	Var idQueryPointer = queryPointer.find("Id");
	assertTrue (22 == idQueryPointer);

	Query queryObj(*pObj);
	Var idQueryObj = queryObj.find("Id");
	assertTrue (22 == idQueryObj);

	Var bad = 1;
	try
	{
		Query badQuery(bad);
		fail ("must throw");
	}
	catch (Poco::InvalidArgumentException&) { }

	json = R"json({"foo":["bar"]})json";
	try { result = parser.parse(json); }
	catch(JSONException& jsone)
	{
		fail (jsone.message());
	}
	Query queryFoo(result);
	result = queryFoo.find("foo[0]");
	assertTrue (!result.isEmpty());
	result = queryFoo.find("foo[1]");
	assertTrue (result.isEmpty());
	result = queryFoo.find("[1]");
	assertTrue (result.isEmpty());
	result = queryFoo.find("");
	assertTrue (result.convert<std::string>() == json);
}


void JSONTest::testComment()
{
	std::string json = "{ \"name\" : \"Franky\" /* father */, \"children\" : [ \"Jonas\" /* son */ , \"Ellen\" /* daughter */ ] }";
	Parser parser;
	Var result;

	try
	{
		parser.parse(json);
		fail ("must fail");
	}
	catch(Poco::SyntaxException&)
	{
	}
	catch (JSONException&)
	{
	}

	parser.reset();
	parser.setAllowComments(true);
	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));

	Query query(result);

	std::string firstChild = query.findValue("children[0]", "");
	assertTrue (firstChild.compare("Jonas") == 0);
}


void JSONTest::testParserReuseAfterFailure()
{
	for (bool useStream: {false, true})
	{
		Parser parser;
		for (const std::string json: {"{\"first\":[1,2,{\"x\":", "[[1,", "{\"first\":[1,@]}", "{} trailing"})
		{
			try
			{
				parseInput(parser, json, useStream);
				fail("Invalid JSON must throw");
			}
			catch (const JSONException&)
			{
			}
			assertTrue (parser.result().isEmpty());

			Var result = parseInput(parser, "{\"second\":true}", useStream);
			std::ostringstream output;
			Stringifier::condense(result, output);
			assertEqual (std::string("{\"second\":true}"), output.str());

			result = parseInput(parser, "[1,{\"third\":false}]", useStream);
			assertEqual (2, result.extract<Poco::JSON::Array::Ptr>()->size());
		}
	}
}


void JSONTest::testPrintHandlerReuseAfterFailure()
{
	std::ostringstream expected;
	Parser fresh(new PrintHandler(expected, 2));
	fresh.parse("{\"second\":true}");

	for (bool useStream: {false, true})
	{
		std::ostringstream output;
		Parser parser(new PrintHandler(output, 2));
		for (const std::string json: {"{\"first\":[1,2,{\"x\":", "[1,"})
		{
			try
			{
				parseInput(parser, json, useStream);
				fail("Truncated JSON must throw");
			}
			catch (const JSONException&)
			{
			}
			assertTrue (!output.str().empty());
			output.str("");
			parseInput(parser, "{\"second\":true}", useStream);
			assertEqual (expected.str(), output.str());
		}
	}
}


void JSONTest::testParserPreservesJSONExceptionWhenResetThrows()
{
	for (bool useStream: {false, true})
	{
		Poco::SharedPtr<ResetTestHandler> pHandler = new ResetTestHandler;
		Parser parser(pHandler);
		parseInput(parser, "{}", useStream);
		parseInput(parser, "[]", useStream);
		assertEqual (0, pHandler->resetCalls());

		try
		{
			parseInput(parser, "{\"first\":", useStream);
			fail("Truncated JSON must throw");
		}
		catch (const JSONException& exc)
		{
			// ENABLE_TRACE appends a stack trace after the first line.
			assertEqual (std::string("unexpected end of text"), exc.message().substr(0, exc.message().find('\n')));
		}
		assertEqual (1, pHandler->resetCalls());
	}
}


void JSONTest::testParserWithoutHandler()
{
	for (bool useStream: {false, true})
	{
		Parser parser(nullptr);
		try
		{
			parseInput(parser, "{\"first\":[", useStream);
			fail("Truncated JSON must throw");
		}
		catch (const JSONException&)
		{
		}
		assertTrue (parseInput(parser, "{}", useStream).isEmpty());
		assertTrue (parseInput(parser, R"({"null":null,"values":[null,true,1,1.5,"text"]})", useStream).isEmpty());
	}
}


void JSONTest::testParserValueLimit()
{
	// There is no limit unless one is set.
	assertEqual (static_cast<std::size_t>(0), Parser().getValueLimit());
	std::string many("[0");
	for (int i = 0; i < 100000; ++i) many += ",{}";
	many += "]";
	assertEqual (100001, Parser().parse(many).extract<Poco::JSON::Array::Ptr>()->size());

	// An object with an array of eight values. The names do not count.
	const std::string json("{\"name\":[1,0.5,\"text\",true,false,null,{},[]]}");
	constexpr std::size_t VALUES = 10;
	for (bool useStream: {false, true})
	{
		Parser parser;
		parser.setValueLimit(VALUES);
		assertEqual (VALUES, parser.getValueLimit());
		// Each document is counted anew.
		for (int i = 0; i < 2; ++i)
		{
			const Var result = parseInput(parser, json, useStream);
			assertEqual (8, result.extract<Object::Ptr>()->getArray("name")->size());
			parser.reset();
		}

		parser.setValueLimit(VALUES - 1);
		try
		{
			parseInput(parser, json, useStream);
			fail("More values than the limit must throw");
		}
		catch (const JSONException& exc)
		{
			assertMessageEqual ("Maximum number of values exceeded", exc.message());
		}
		assertTrue (parser.result().isEmpty());

		// The values of a document that was refused do not count for the next.
		assertEqual (8, parseInput(parser, "[1,2,3,4,5,6,7,8]", useStream).extract<Poco::JSON::Array::Ptr>()->size());

		// No value is handed on beyond the limit.
		std::ostringstream printed;
		parser.setHandler(new PrintHandler(printed));
		parser.setValueLimit(3);
		try
		{
			parseInput(parser, "[1,2,3,4]", useStream);
			fail("More values than the limit must throw");
		}
		catch (const JSONException&)
		{
		}
		assertEqual (std::string("[1,2"), printed.str());

		parser.setHandler(new ParseHandler);
		parser.setValueLimit(0);
		assertEqual (100001, parseInput(parser, many, useStream).extract<Poco::JSON::Array::Ptr>()->size());
	}
}


void JSONTest::testPrintHandler()
{
	std::string json = "{ \"name\" : \"Homer\", \"age\" : 38, \"wife\" : \"Marge\", \"age\" : 36, \"children\" : [ \"Bart\", \"Lisa\", \"Maggie\" ] }";
	Parser parser;
	std::ostringstream ostr;
	PrintHandler::Ptr pHandler = new PrintHandler(ostr);
	parser.setHandler(pHandler);
	parser.parse(json);
	assertTrue (ostr.str() == "{\"name\":\"Homer\",\"age\":38,\"wife\":\"Marge\",\"age\":36,\"children\":[\"Bart\",\"Lisa\",\"Maggie\"]}");

	pHandler->setIndent(1);
	ostr.str("");
	parser.reset();
	parser.parse(json);
	assertTrue (ostr.str() == "{\n"
		" \"name\" : \"Homer\",\n"
		" \"age\" : 38,\n"
		" \"wife\" : \"Marge\",\n"
		" \"age\" : 36,\n"
		" \"children\" : [\n"
		"  \"Bart\",\n"
		"  \"Lisa\",\n"
		"  \"Maggie\"\n"
		" ]\n"
		"}"
	);

	pHandler->setIndent(2);
	ostr.str("");
	parser.reset();
	parser.parse(json);
	assertTrue (ostr.str() == "{\n"
		"  \"name\" : \"Homer\",\n"
		"  \"age\" : 38,\n"
		"  \"wife\" : \"Marge\",\n"
		"  \"age\" : 36,\n"
		"  \"children\" : [\n"
		"    \"Bart\",\n"
		"    \"Lisa\",\n"
		"    \"Maggie\"\n"
		"  ]\n"
		"}"
	);

	pHandler->setIndent(4);
	ostr.str("");
	parser.reset();
	parser.parse(json);
	assertTrue (ostr.str() == "{\n"
		"    \"name\" : \"Homer\",\n"
		"    \"age\" : 38,\n"
		"    \"wife\" : \"Marge\",\n"
		"    \"age\" : 36,\n"
		"    \"children\" : [\n"
		"        \"Bart\",\n"
		"        \"Lisa\",\n"
		"        \"Maggie\"\n"
		"    ]\n"
		"}"
	);

	json =
		"{"
			"\"array\":"
			"["
				"{"
					"\"key1\":"
					"["
						"1,2,3,"
						"{"
							"\"subkey\":"
							"\"test\""
						"}"
					"]"
				"},"
				"{"
					"\"key2\":"
					"{"
						"\"anotherSubKey\":"
						"["
							"1,"
							"{"
								"\"subSubKey\":"
								"["
									"4,5,6"
								"]"
							"}"
						"]"
					"}"
				"}"
			"]"
		"}";


	ostr.str("");
	pHandler->setIndent(0);
	parser.reset();
	parser.parse(json);
	assertTrue (json == ostr.str());

	json="[[\"a\"],[\"b\"],[[\"c\"],[\"d\"]]]";
	ostr.str("");
	pHandler->setIndent(0);
	parser.reset();
	parser.parse(json);
	assertTrue (json == ostr.str());

	json="[{\"1\":\"one\",\"0\":[\"zero\",\"nil\"]}]";
	ostr.str("");
	pHandler->setIndent(0);
	parser.reset();
	parser.parse(json);
	assertTrue (json == ostr.str());

	json=
		"{"
			"\"a\":100,"
			"\"b\":234.456,"
			"\"child\":"
			"["
				"{"
					"\"id\":0,"
					"\"name\":\"lucy_0\""
				"},"
				"{"
					"\"id\":1,"
					"\"name\":\"lucy_1\""
				"},"
				"{"
					"\"id\":2,"
					"\"name\":\"lucy_4\""
				"},"
				"{"
					"\"id\":3,"
					"\"name\":\"lucy_9\""
				"},"
				"{"
					"\"id\":4,"
					"\"name\":\"lucy_16\""
				"}"
			"],"
			"\"pair\":{"
				"\"a\":123213,"
				"\"b\":\"weoifweifj\""
			"},"
			"\"str\":\"sdfsdf\""
		"}";
	ostr.str("");
	pHandler->setIndent(0);
	parser.reset();
	parser.parse(json);
	assertTrue (json == ostr.str());
}


void JSONTest::testPrintHandlerKeepsNumbers()
{
	const std::string json = R"({"lat":47.376887,"lon":-8.541694,"values":[3.14159265358979,1234567.89,1e+21,1.5e-20,1.7976931348623157e+308]})";
	std::ostringstream ostr;
	PrintHandler::Ptr pHandler = new PrintHandler(ostr);
	Parser parser(pHandler);
	parser.parse(json);
	assertEqual (json, ostr.str());
}


void JSONTest::testPrintHandlerFloatingPoint()
{
	std::ostringstream ostr;
	// The precision of the stream must not limit the digits.
	ostr.precision(3);
	PrintHandler handler(ostr);
	handler.startArray();
	handler.value(0.30000000000000004);
	handler.value(0.1234567f);
	handler.value(std::numeric_limits<double>::quiet_NaN());
	handler.value(-std::numeric_limits<float>::infinity());
	handler.endArray();
	assertEqual ("[0.30000000000000004,0.1234567,null,null]", ostr.str());
}


void JSONTest::testPrintHandlerIntegerFormat()
{
	std::ostringstream ostr;
	ostr.imbue(std::locale(ostr.getloc(), new GroupingPunctuation));
	ostr << std::hex << std::showbase << std::showpos;
	PrintHandler handler(ostr);
	handler.startArray();
	handler.value(1234567);
	handler.value(-1234567);
	handler.value(4000000000U);
	handler.value(std::numeric_limits<Poco::Int64>::min());
	handler.value(std::numeric_limits<Poco::UInt64>::max());
	handler.endArray();
	assertEqual ("[1234567,-1234567,4000000000,-9223372036854775808,18446744073709551615]", ostr.str());
}


void JSONTest::testPrintHandlerFieldWidth()
{
	// a width that the application has set for its next output pads nothing in the JSON text
	std::ostringstream ostr;
	ostr << std::setfill('0');
	PrintHandler handler(ostr);
	const auto pad = [&ostr]() { ostr << std::setw(9); };
	pad(); handler.startObject();
	pad(); handler.key("id");
	pad(); handler.value(7);
	pad(); handler.key("values");
	pad(); handler.startArray();
	pad(); handler.value(8U);
	pad(); handler.value(Poco::Int64(-9));
	pad(); handler.value(Poco::UInt64(10));
	pad(); handler.value(1.5);
	pad(); handler.value(2.5f);
	pad(); handler.value(true);
	pad(); handler.value(std::string("s"));
	pad(); handler.null();
	pad(); handler.endArray();
	pad(); handler.endObject();
	assertEqual (R"({"id":7,"values":[8,-9,10,1.5,2.5,true,"s",null]})", ostr.str());
}


void JSONTest::testHandlerStringLiteral()
{
	std::ostringstream ostr;
	PrintHandler printHandler(ostr);
	ParseHandler parseHandler;
	for (Handler* pHandler: std::initializer_list<Handler*>{&printHandler, &parseHandler})
	{
		const char* pNull = nullptr;
		pHandler->startArray();
		pHandler->value("a\"b");
		pHandler->value(pNull);
		pHandler->value(true);
		pHandler->endArray();
	}
	assertEqual (R"(["a\"b",null,true])", ostr.str());
	assertEqual (R"(["a\"b",null,true])", parseHandler.asVar().toString());
}


void JSONTest::testStringify()
{
	std::ostringstream os;
	Var i = 123;
	Stringifier::stringify(i, os);
	assertTrue (os.str() == "123");

	os.str("");
	Var f = 123.456;
	Stringifier::stringify(f, os);
	assertTrue (os.str() == "123.456");

	os.str("");
	Var s = "abcdef";
	Stringifier::stringify(s, os);
	assertTrue (os.str() == "\"abcdef\"");

	os.str("");
	const DateTime dt(2024, 1, 2, 3, 4, 5, 678);
	Var d = dt;
	Stringifier::stringify(d, os);
	assertTrue (os.str() == "\"2024-01-02T03:04:05.678000Z\"");

	std::string str1 = "\r";
	std::string str2 = "\n";
	Object obj1, obj2;
	obj1.set("payload", str1);
	obj2.set("payload", str2);
	std::ostringstream oss1, oss2;
	Poco::JSON::Stringifier::stringify(obj1, oss1);
	Poco::JSON::Stringifier::stringify(obj2, oss2);
	assertTrue (oss1.str() == "{\"payload\":\"\\r\"}");
	assertTrue (oss2.str() == "{\"payload\":\"\\n\"}");

	Object jObj(false);
	jObj.set("foo\\", 0);
	jObj.set("bar/", 0);
	jObj.set("baz", 0);
	jObj.set("q\"uote\"d", 0);
	jObj.set("backspace", "bs\b");
	jObj.set("newline", "nl\n");
	jObj.set("tab", "tb\t");

	std::stringstream ss;
	jObj.stringify(ss);

	assertTrue (ss.str() == "{\"backspace\":\"bs\\b\",\"bar/\":0,\"baz\":0,\"foo\\\\\":0,"
		"\"newline\":\"nl\\n\",\"q\\\"uote\\\"d\":0,\"tab\":\"tb\\t\"}");

	std::string json = "{ \"Simpsons\" : { \"husband\" : { \"name\" : \"Homer\" , \"age\" : 38 }, \"wife\" : { \"name\" : \"Marge\", \"age\" : 36 }, "
						"\"children\" : [ \"Bart\", \"Lisa\", \"Maggie\" ], "
						"\"address\" : { \"number\" : 742, \"street\" : \"Evergreen Terrace\", \"town\" : \"Springfield\" } } }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));
	std::ostringstream ostr;

	Stringifier::condense(result, ostr);
	std::string str = "{"
						"\"Simpsons\":{"
						"\"address\":{"
						"\"number\":742,"
						"\"street\":\"Evergreen Terrace\","
						"\"town\":\"Springfield\""
						"},"
						"\"children\":["
						"\"Bart\","
						"\"Lisa\","
						"\"Maggie\"],"
						"\"husband\":{"
						"\"age\":38,"
						"\"name\":\"Homer\""
						"},"
						"\"wife\":{"
						"\"age\":36,\"name\":\"Marge\""
						"}}}";

	assertTrue (ostr.str() == str);

	ostr.str("");
	Stringifier::stringify(result, ostr);
	assertTrue (ostr.str() == str);

	ostr.str("");
	Stringifier::stringify(result, ostr, 1);
	str = "{\n"
		" \"Simpsons\": {\n"
		"  \"address\": {\n"
		"   \"number\": 742,\n"
		"   \"street\": \"Evergreen Terrace\",\n"
		"   \"town\": \"Springfield\"\n"
		"  },\n"
		"  \"children\": [\n"
		"   \"Bart\",\n"
		"   \"Lisa\",\n"
		"   \"Maggie\"\n"
		"  ],\n"
		"  \"husband\": {\n"
		"   \"age\": 38,\n"
		"   \"name\": \"Homer\"\n"
		"  },\n"
		"  \"wife\": {\n"
		"   \"age\": 36,\n"
		"   \"name\": \"Marge\"\n"
		"  }\n"
		" }\n"
		"}";
	assertTrue (ostr.str() == str);

	ostr.str("");
	Stringifier::stringify(result, ostr, 2);
	str = "{\n"
		"  \"Simpsons\": {\n"
		"    \"address\": {\n"
		"      \"number\": 742,\n"
		"      \"street\": \"Evergreen Terrace\",\n"
		"      \"town\": \"Springfield\"\n"
		"    },\n"
		"    \"children\": [\n"
		"      \"Bart\",\n"
		"      \"Lisa\",\n"
		"      \"Maggie\"\n"
		"    ],\n"
		"    \"husband\": {\n"
		"      \"age\": 38,\n"
		"      \"name\": \"Homer\"\n"
		"    },\n"
		"    \"wife\": {\n"
		"      \"age\": 36,\n"
		"      \"name\": \"Marge\"\n"
		"    }\n"
		"  }\n"
		"}";
	assertTrue (ostr.str() == str);

	ostr.str("");
	Stringifier::stringify(result, ostr, 4);
	str = "{\n"
		"    \"Simpsons\": {\n"
		"        \"address\": {\n"
		"            \"number\": 742,\n"
		"            \"street\": \"Evergreen Terrace\",\n"
		"            \"town\": \"Springfield\"\n"
		"        },\n"
		"        \"children\": [\n"
		"            \"Bart\",\n"
		"            \"Lisa\",\n"
		"            \"Maggie\"\n"
		"        ],\n"
		"        \"husband\": {\n"
		"            \"age\": 38,\n"
		"            \"name\": \"Homer\"\n"
		"        },\n"
		"        \"wife\": {\n"
		"            \"age\": 36,\n"
		"            \"name\": \"Marge\"\n"
		"        }\n"
		"    }\n"
		"}";
	assertTrue (ostr.str() == str);

	{
		std::string jsonStr = R"json({"default":"\u0007\u0007"})json";
		auto jsonStrUnescape = Poco::UTF8::unescape(jsonStr);
		Poco::JSON::Parser parser1;
		Poco::Dynamic::Var result1 = parser1.parse(jsonStr);
		const auto & obj = result1.extract<Poco::JSON::Object::Ptr>();
		auto default_val = obj->get("default");
		Poco::JSON::Object::Ptr json1 = new Poco::JSON::Object();
		json1->set("default", default_val);
		std::stringstream ss1;
		json1->stringify(ss1);
		assertEqual(ss1.str(), jsonStr);
	}

	{
		std::string jsonStr = R"json({"default":"\u0050\u0050"})json";
		auto jsonStrUnescape = Poco::UTF8::unescape(jsonStr);
		Poco::JSON::Parser parser2;
		Poco::Dynamic::Var result2 = parser2.parse(jsonStr);
		const auto & obj = result2.extract<Poco::JSON::Object::Ptr>();
		auto default_val = obj->get("default");
		Poco::JSON::Object::Ptr json2 = new Poco::JSON::Object();
		json2->set("default", default_val);
		std::stringstream ss2;
		json2->stringify(ss2);
		assertEqual(ss2.str(), jsonStrUnescape);
	}
}


void JSONTest::testStringifyNaN()
{
	Object::Ptr o = new Object;
	o->set("NaN", NAN);
	o->set("Infinity", INFINITY);
	std::ostringstream stream;
	o->stringify(stream, 0);
	assertEqual (stream.str(), std::string(R"({"Infinity":null,"NaN":null})"));
}


void JSONTest::testStringifyInfinity()
{
	Poco::JSON::Array values;
	values.add(std::numeric_limits<float>::infinity());
	values.add(-std::numeric_limits<float>::infinity());
	values.add(std::numeric_limits<double>::infinity());
	values.add(-std::numeric_limits<double>::infinity());
	values.add(std::numeric_limits<long double>::infinity());
	values.add(-std::numeric_limits<long double>::infinity());
	values.add(std::numeric_limits<double>::lowest());
	values.add(std::string("-inf"));
	std::ostringstream stream;
	values.stringify(stream);
	assertEqual (R"([null,null,null,null,null,null,-1.7976931348623157e+308,"-inf"])", stream.str());
}


void JSONTest::testStringifyUUID()
{
	const Poco::UUID uuid("f81d4fae-7dec-11d0-a765-00a0c91e6bf6");
	Poco::JSON::Array::Ptr pIds = new Poco::JSON::Array;
	pIds->add(uuid);
	Object object;
	object.set("id", uuid);
	object.set("ids", pIds);
	std::ostringstream stream;
	object.stringify(stream);
	assertEqual (R"({"id":"f81d4fae-7dec-11d0-a765-00a0c91e6bf6","ids":["f81d4fae-7dec-11d0-a765-00a0c91e6bf6"]})", stream.str());

	Parser parser;
	const Object::Ptr pParsed = parser.parse(stream.str()).extract<Object::Ptr>();
	assertTrue (pParsed->getValue<Poco::UUID>("id") == uuid);
}


void JSONTest::testStringifyChar()
{
	Object object;
	object.set("ascii", 'a');
	object.set("quote", '"');
	object.set("latin1", static_cast<char>(0xE4));
	object.set("last", static_cast<char>(0xFF));
	const std::string json = "{\"ascii\":\"a\",\"last\":\"\xC3\xBF\",\"latin1\":\"\xC3\xA4\",\"quote\":\"\\\"\"}";
	std::ostringstream ostr;
	object.stringify(ostr);
	assertEqual (json, ostr.str());

	ostr.str("");
	object.stringify(ostr, 0, -1, Poco::JSON_ESCAPE_UNICODE);
	assertEqual (R"({"ascii":"a","last":"\u00FF","latin1":"\u00E4","quote":"\""})", ostr.str());

	const Object::Ptr pParsed = Parser().parse(json).extract<Object::Ptr>();
	assertEqual ("\xC3\xA4", pParsed->getValue<std::string>("latin1"));
}


void JSONTest::testStringifyContainerOptions()
{
	constexpr int WRAP = Poco::JSON_WRAP_STRINGS;
	constexpr int ESCAPE = Poco::JSON_WRAP_STRINGS | Poco::JSON_ESCAPE_UNICODE;
	constexpr int ESCAPE_LOWERCASE = ESCAPE | Poco::JSON_LOWERCASE_HEX;
	constexpr int LOWERCASE = Poco::JSON_WRAP_STRINGS | Poco::JSON_LOWERCASE_HEX;
	const auto text = [](const Var& value, int options)
	{
		std::ostringstream ostr;
		Stringifier::stringify(value, ostr, 0, -1, options);
		return ostr.str();
	};

	// U+00FC, U+20AC and U+1F600 as key and value
	const std::string special = "\xC3\xBC\xE2\x82\xAC\xF0\x9F\x98\x80";
	const std::string upper = R"("\u00FC\u20AC\uD83D\uDE00")";
	const std::string lower = R"("\u00fc\u20ac\ud83d\ude00")";
	DynamicStruct ds;
	ds[special] = special;
	assertEqual ("{ \"" + special + "\": \"" + special + "\" }", text(ds, WRAP));
	assertEqual ("{ " + upper + ": " + upper + " }", text(ds, ESCAPE));
	assertEqual ("{ " + lower + ": " + lower + " }", text(ds, ESCAPE_LOWERCASE));
	Poco::OrderedDynamicStruct ods;
	ods[special] = special;
	assertEqual ("{ " + upper + ": " + upper + " }", text(ods, ESCAPE));
	Poco::Dynamic::Array array;
	array.push_back(special);
	array.push_back(ds);
	assertEqual ("[ " + upper + ", { " + upper + ": " + upper + " } ]", text(array, ESCAPE));
	assertEqual ("[ " + upper + " ]", text(std::vector<std::string>{special}, ESCAPE));
	assertEqual ("{ " + upper + ": " + upper + " }", text(Poco::Dynamic::Pair<std::string>(special, special), ESCAPE));

	// inside an object and an array, with the options of the call and of the object
	Object object;
	object.set("struct", ds);
	std::ostringstream ostr;
	object.stringify(ostr, 0, -1, Poco::JSON_ESCAPE_UNICODE);
	assertEqual ("{\"struct\":{ " + upper + ": " + upper + " }}", ostr.str());
	Object escaping(Poco::JSON_ESCAPE_UNICODE | Poco::JSON_LOWERCASE_HEX);
	escaping.set("struct", ds);
	std::ostringstream ostrEscaping;
	escaping.stringify(ostrEscaping);
	assertEqual ("{\"struct\":{ " + lower + ": " + lower + " }}", ostrEscaping.str());
	Poco::JSON::Array jsonArray;
	jsonArray.add(ds);
	std::ostringstream ostrArray;
	jsonArray.stringify(ostrArray, 0, -1, Poco::JSON_ESCAPE_UNICODE);
	assertEqual ("[{ " + upper + ": " + upper + " }]", ostrArray.str());

	// an object inside such a container
	Object::Ptr pNested = new Object;
	pNested->set(special, special);
	Poco::Dynamic::Array nesting;
	nesting.push_back(pNested);
	assertEqual ("[ {" + upper + ":" + upper + "} ]", text(nesting, ESCAPE));

	// a control character has hexadecimal digits as well; a backslash in front of "u" does not make an escape
	DynamicStruct control;
	control["k"] = std::string("\x1F\\u00AB \\\x1F\"");
	assertEqual (R"({ "k": "\u001F\\u00AB \\\u001F\"" })", text(control, WRAP));
	assertEqual (R"({ "k": "\u001f\\u00AB \\\u001f\"" })", text(control, LOWERCASE));

	// each character comes out as in a string outside a container, and reads back
	for (int first = 0; first < 0x110000; first += first < 0x3000 ? 0x100 : 0x10FB)
	{
		std::string chars;
		for (int ch = first; ch < first + 0x100 && ch < 0x110000; ++ch)
		{
			if (ch >= 0xD800 && ch < 0xE000) continue;
			unsigned char bytes[4];
			const int length = Poco::UTF8Encoding().convert(ch, bytes, sizeof(bytes));
			chars.append(reinterpret_cast<const char*>(bytes), length);
		}
		DynamicStruct all;
		all["k"] = chars;
		for (const int options: {WRAP, ESCAPE, ESCAPE_LOWERCASE, LOWERCASE})
		{
			const std::string json = text(all, options);
			assertEqual ("{ \"k\": " + Poco::toJSON(chars, options) + " }", json);
			assertEqual (chars, Parser().parse(json).extract<Object::Ptr>()->getValue<std::string>("k"));
		}
	}
}


void JSONTest::testStringifyNestedOptions()
{
	// the options of the call count, not those of an object or array inside,
	// also when a container is in between
	Object::Ptr pObject = new Object(Poco::JSON_LOWERCASE_HEX);
	pObject->set("k", "\xC3\xBC\x1F\\u00AB");
	Poco::JSON::Array::Ptr pArray = new Poco::JSON::Array(Poco::JSON_LOWERCASE_HEX);
	pArray->add("\xC3\xBC\x1F");
	Object root;
	root.set("direct", pObject);
	root.set("inside", Poco::Dynamic::Array{pObject, pArray});
	const auto text = [&root](int options)
	{
		std::ostringstream ostr;
		root.stringify(ostr, 0, -1, options);
		return ostr.str();
	};
	assertEqual (R"({"direct":{"k":"\u00FC\u001F\\u00AB"},"inside":[ {"k":"\u00FC\u001F\\u00AB"}, ["\u00FC\u001F"] ]})", text(Poco::JSON_ESCAPE_UNICODE));
	assertEqual (R"({"direct":{"k":"\u00fc\u001f\\u00AB"},"inside":[ {"k":"\u00fc\u001f\\u00AB"}, ["\u00fc\u001f"] ]})", text(Poco::JSON_ESCAPE_UNICODE | Poco::JSON_LOWERCASE_HEX));
}


void JSONTest::testOrderedStructFromArray()
{
	// an object in an array keeps the order of its keys in an ordered struct,
	// whether it is there by pointer or by value
	Object ordered(Poco::JSON_PRESERVE_KEY_ORDER);
	ordered.set("z", 1);
	ordered.set("a", 2);
	Poco::JSON::Array inner;
	inner.add(ordered);
	Poco::JSON::Array::Ptr pArray = new Poco::JSON::Array;
	pArray->add(ordered);
	pArray->add(Object::Ptr(new Object(ordered)));
	pArray->add(inner);
	pArray->add(Poco::JSON::Array::Ptr(new Poco::JSON::Array(inner)));
	pArray->add(Object::Ptr());
	Object root(Poco::JSON_PRESERVE_KEY_ORDER);
	root.set("pointer", pArray);
	root.set("value", *pArray);

	const std::string object(R"({ "z": 1, "a": 2 })");
	const std::string array("[ " + object + ", " + object + ", [ " + object + " ], [ " + object + " ], null ]");
	const Poco::OrderedDynamicStruct ods = root;
	assertEqual ("{ \"pointer\": " + array + ", \"value\": " + array + " }", ods.toString());
	assertTrue (ods["pointer"][0].type() == typeid(Poco::OrderedDynamicStruct));

	// a struct without an order has such structs inside
	const Poco::DynamicStruct ds = root;
	assertTrue (ds["pointer"][0].type() == typeid(Poco::DynamicStruct));
	assertTrue (ds["value"][2][0].type() == typeid(Poco::DynamicStruct));
	const Poco::Dynamic::Array vec = *pArray;
	assertTrue (vec[0].type() == typeid(Poco::DynamicStruct));
	assertTrue (vec[3][0]["a"] == 2);
}


void JSONTest::testStringifyNullPointer()
{
	const Object::Ptr pNullObject;
	const Poco::JSON::Array::Ptr pNullArray;
	assertEqual ("null", Var::toString(Var(pNullObject)));
	assertEqual ("null", Var::toString(Var(pNullArray)));

	Object object;
	object.set("array", pNullArray);
	object.set("object", pNullObject);
	// Only JSON output has a text for a null pointer.
	assertEqual ("default", object.optValue<std::string>("array", "default"));
	assertEqual ("default", object.optValue<std::string>("object", "default"));
	DynamicStruct ds;
	ds["array"] = pNullArray;
	ds["object"] = pNullObject;
	assertEqual ("{ \"array\": null, \"object\": null }", ds.toString());
	Poco::JSON::Array array;
	array.add(pNullArray);
	array.add(pNullObject);
	for (int indent: {0, 2})
	{
		std::ostringstream ostr;
		object.stringify(ostr, indent);
		const Object::Ptr pObject = Parser().parse(ostr.str()).extract<Object::Ptr>();
		assertTrue (pObject->size() == 2);
		assertTrue (pObject->isNull("array"));
		assertTrue (pObject->isNull("object"));

		ostr.str("");
		array.stringify(ostr, indent);
		const Poco::JSON::Array::Ptr pArray = Parser().parse(ostr.str()).extract<Poco::JSON::Array::Ptr>();
		assertTrue (pArray->size() == 2);
		assertTrue (pArray->isNull(0));
		assertTrue (pArray->isNull(1));
	}
}


void JSONTest::testStringifyDoubleBeyondIntegerRange()
{
	// Written as integer literals, doubles outside the range of Int64 and UInt64 would not parse back.
	const std::string json = R"({"i":-92233720368547758086.2,"p":18446744073709551616.0,"u":184467440737309550.55})";
	Parser parser;
	std::ostringstream once;
	Stringifier::stringify(parser.parse(json), once);

	Parser reparser;
	const Object::Ptr pObject = reparser.parse(once.str()).extract<Object::Ptr>();
	assertTrue (pObject->get("i").type() == typeid(double));
	assertEqual (-9.223372036854776e19, pObject->getValue<double>("i"));
	assertTrue (pObject->get("p").type() == typeid(double));
	assertEqual (1.8446744073709552e19, pObject->getValue<double>("p"));

	std::ostringstream twice;
	Stringifier::stringify(pObject, twice);
	assertEqual (once.str(), twice.str());
}


void JSONTest::testStringifyNegativeZero()
{
	// Written as -0, a negative zero would parse back as the integer 0 and stringify differently.
	const std::string json = R"([-0.0,-0e5])";
	Parser parser;
	std::ostringstream stream;
	Stringifier::stringify(parser.parse(json), stream);
	assertEqual ("[0,0]", stream.str());
}


void JSONTest::testStringifyPreserveOrder()
{
	Object presObj(Poco::JSON_PRESERVE_KEY_ORDER);
	presObj.set("foo", 0);
	presObj.set("bar", 0);
	presObj.set("baz", 0);
	std::stringstream ss;
	presObj.stringify(ss);
	assertTrue (ss.str() == "{\"foo\":0,\"bar\":0,\"baz\":0}");
	Object::NameList nl = presObj.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");

	ss.str("");
	Stringifier::stringify(presObj, ss);
	assertTrue (ss.str() == "{\"foo\":0,\"bar\":0,\"baz\":0}");

	Object noPresObj;
	noPresObj.set("foo", 0);
	noPresObj.set("bar", 0);
	noPresObj.set("baz", 0);
	ss.str("");
	noPresObj.stringify(ss);
	assertTrue (ss.str() == "{\"bar\":0,\"baz\":0,\"foo\":0}");
	ss.str("");
	Stringifier::stringify(noPresObj, ss);
	assertTrue (ss.str() == "{\"bar\":0,\"baz\":0,\"foo\":0}");

	std::string json = "{ \"Simpsons\" : { \"husband\" : { \"name\" : \"Homer\" , \"age\" : 38 }, \"wife\" : { \"name\" : \"Marge\", \"age\" : 36 }, "
						"\"children\" : [ \"Bart\", \"Lisa\", \"Maggie\" ], "
						"\"address\" : { \"number\" : 742, \"street\" : \"Evergreen Terrace\", \"town\" : \"Springfield\" } } }";

	ParseHandler::Ptr pHandler = new ParseHandler(true);
	Parser parser(pHandler);
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch(JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue (false);
	}

	assertTrue (result.type() == typeid(Object::Ptr));
	std::ostringstream ostr;

	Stringifier::condense(result, ostr);
	assertTrue (ostr.str() == "{\"Simpsons\":{\"husband\":{\"name\":\"Homer\",\"age\":38},\"wife\":{\"name\":\"Marge\",\"age\":36},"
						"\"children\":[\"Bart\",\"Lisa\",\"Maggie\"],"
						"\"address\":{\"number\":742,\"street\":\"Evergreen Terrace\",\"town\":\"Springfield\"}}}");

	ostr.str("");
	Stringifier::stringify(result, ostr);
	assertTrue (ostr.str() == "{\"Simpsons\":{\"husband\":{\"name\":\"Homer\",\"age\":38},\"wife\":{\"name\":\"Marge\",\"age\":36},"
						"\"children\":[\"Bart\",\"Lisa\",\"Maggie\"],"
						"\"address\":{\"number\":742,\"street\":\"Evergreen Terrace\",\"town\":\"Springfield\"}}}");

	ostr.str("");
	Stringifier::stringify(result, ostr, 1);
	assertTrue (ostr.str() == "{\n"
						" \"Simpsons\": {\n"
						"  \"husband\": {\n"
						"   \"name\": \"Homer\",\n"
						"   \"age\": 38\n"
						"  },\n"
						"  \"wife\": {\n"
						"   \"name\": \"Marge\",\n"
						"   \"age\": 36\n"
						"  },\n"
						"  \"children\": [\n"
						"   \"Bart\",\n"
						"   \"Lisa\",\n"
						"   \"Maggie\"\n"
						"  ],\n"
						"  \"address\": {\n"
						"   \"number\": 742,\n"
						"   \"street\": \"Evergreen Terrace\",\n"
						"   \"town\": \"Springfield\"\n"
						"  }\n"
						" }\n"
						"}");

	ostr.str("");
	Stringifier::stringify(result, ostr, 2);
	assertTrue (ostr.str() == "{\n"
						"  \"Simpsons\": {\n"
						"    \"husband\": {\n"
						"      \"name\": \"Homer\",\n"
						"      \"age\": 38\n"
						"    },\n"
						"    \"wife\": {\n"
						"      \"name\": \"Marge\",\n"
						"      \"age\": 36\n"
						"    },\n"
						"    \"children\": [\n"
						"      \"Bart\",\n"
						"      \"Lisa\",\n"
						"      \"Maggie\"\n"
						"    ],\n"
						"    \"address\": {\n"
						"      \"number\": 742,\n"
						"      \"street\": \"Evergreen Terrace\",\n"
						"      \"town\": \"Springfield\"\n"
						"    }\n"
						"  }\n"
						"}");

	ostr.str("");
	Stringifier::stringify(result, ostr, 4);
	assertTrue (ostr.str() == "{\n"
						"    \"Simpsons\": {\n"
						"        \"husband\": {\n"
						"            \"name\": \"Homer\",\n"
						"            \"age\": 38\n"
						"        },\n"
						"        \"wife\": {\n"
						"            \"name\": \"Marge\",\n"
						"            \"age\": 36\n"
						"        },\n"
						"        \"children\": [\n"
						"            \"Bart\",\n"
						"            \"Lisa\",\n"
						"            \"Maggie\"\n"
						"        ],\n"
						"        \"address\": {\n"
						"            \"number\": 742,\n"
						"            \"street\": \"Evergreen Terrace\",\n"
						"            \"town\": \"Springfield\"\n"
						"        }\n"
						"    }\n"
						"}");

	Poco::DynamicStruct ds = *result.extract<Object::Ptr>();
	assertTrue(ds.toString() == "{ \"Simpsons\": { \"address\": { \"number\": 742, \"street\": \"Evergreen Terrace\", \"town\": \"Springfield\" }, "
		"\"children\": [ \"Bart\", \"Lisa\", \"Maggie\" ], "
		"\"husband\": { \"age\": 38, \"name\": \"Homer\" }, "
		"\"wife\": { \"age\": 36, \"name\": \"Marge\" } } }");
	assertTrue (ds["Simpsons"].isStruct());
	assertFalse(ds["Simpsons"].isOrdered());
	assertTrue (ds["Simpsons"]["husband"].isStruct());
	assertTrue (ds["Simpsons"]["husband"]["name"] == "Homer");
	assertTrue (ds["Simpsons"]["husband"]["age"] == 38);

	assertTrue (ds["Simpsons"]["wife"].isStruct());
	assertTrue (ds["Simpsons"]["wife"]["name"] == "Marge");
	assertTrue (ds["Simpsons"]["wife"]["age"] == 36);

	assertTrue (ds["Simpsons"]["children"].isArray());
	assertTrue (ds["Simpsons"]["children"][0] == "Bart");
	assertTrue (ds["Simpsons"]["children"][1] == "Lisa");
	assertTrue (ds["Simpsons"]["children"][2] == "Maggie");

	assertTrue (ds["Simpsons"]["address"].isStruct());
	assertTrue (ds["Simpsons"]["address"]["number"] == 742);
	assertTrue (ds["Simpsons"]["address"]["street"] == "Evergreen Terrace");
	assertTrue (ds["Simpsons"]["address"]["town"] == "Springfield");

	Poco::OrderedDynamicStruct ods = *result.extract<Object::Ptr>();
	assertTrue(ods["Simpsons"].isStruct());
	assertTrue(ods["Simpsons"].isOrdered());
	assertTrue(ods.toString() == "{ \"Simpsons\": { \"husband\": { \"name\": \"Homer\", \"age\": 38 }, "
		"\"wife\": { \"name\": \"Marge\", \"age\": 36 }, "
		"\"children\": [ \"Bart\", \"Lisa\", \"Maggie\" ], "
		"\"address\": { \"number\": 742, \"street\": \"Evergreen Terrace\", "
		"\"town\": \"Springfield\" } } }");
}


void JSONTest::testVarConvert()
{
	std::string json = "{ \"foo\" : { \"bar\" : \"baz\", \"arr\": [1, 2, 3]} }";
	Parser parser;
	Var result;

	try
	{
		result = parser.parse(json);
	}
	catch (JSONException& jsone)
	{
		std::cout << jsone.message() << std::endl;
		assertTrue(false);
	}

	assertTrue(result.type() == typeid(Object::Ptr));

	std::string cvt;
	result.convert(cvt);
	assertTrue(cvt == "{\"foo\":{\"arr\":[1,2,3],\"bar\":\"baz\"}}");

	Object::Ptr object = result.extract<Object::Ptr>();
	Object::Ptr f = object->getObject("foo");

	Var o = f;
	cvt.clear();
	o.convert(cvt);
	assertTrue(cvt == "{\"arr\":[1,2,3],\"bar\":\"baz\"}");

	Var a = f->get("arr");
	cvt.clear();
	a.convert(cvt);
	assertTrue(cvt == "[1,2,3]");
}

void JSONTest::testBasicJson()
{
	// Tests basic JSON structure and accessibility of members

	const auto json = R"(
		{
			"clientConfig" : "Franky",
			"arrayMember": [1, "A", 3.5],
			"objectMember": {
				"a": 1,
				"b": "B"
			}
		}
	)";
    Poco::JSON::Parser jsonParser;
    Var jsonObject = jsonParser.parse(json);

    Poco::JSON::Object::Ptr jsonPtr = jsonObject.extract<Poco::JSON::Object::Ptr>();

    assertFalse(jsonPtr->get("clientConfig").isEmpty());
    const auto testStr = jsonPtr->getValue<std::string>("clientConfig");
    assertEqual(testStr, "Franky");

    const auto testArr = jsonPtr->getArray("arrayMember");
    assertFalse(testArr.isNull());
    assertFalse(testArr->empty());
    assertEqual(testArr->size(), 3);
    assertEqual(testArr->getElement<int>(0), 1);
    assertEqual(testArr->getElement<std::string>(1), "A");

    const auto testObj = jsonPtr->getObject("objectMember");
    assertFalse(testObj.isNull());
    assertEqual(testObj->size(), 2);
    assertEqual(testObj->getValue<int>("a"), 1);
    assertEqual(testObj->getValue<std::string>("b"), "B");

}

void JSONTest::testValidJanssonFiles()
{
	Poco::Path pathPattern(getTestFilesPath("valid"));

	std::set<std::string> paths;
	Poco::Glob::glob(pathPattern, paths);

	for (const auto& path: paths)
	{
		Poco::Path filePath(path, "input");

		if ( filePath.isFile() )
		{
			Poco::File inputFile(filePath);
			if ( inputFile.exists() )
			{
				Poco::FileInputStream fis(filePath.toString());
				std::cout << filePath.toString() << " ... ";

				Parser parser;
				Var result;

				try
				{
					parser.parse(fis);
					result = parser.asVar();
					std::cout << "Ok!" << std::endl;
				}
				catch(JSONException& jsone)
				{
					std::string err = jsone.displayText();
					std::cout << "Failed:" << err << std::endl;
					fail (err);
				}
				catch(Poco::Exception& e)
				{
					std::string err = e.displayText();
					std::cout << "Failed:" << err << std::endl;
					fail (err);
				}
			}
		}
	}
}


void JSONTest::testInvalidJanssonFiles()
{
	Poco::Path pathPattern(getTestFilesPath("invalid"));

	std::set<std::string> paths;
	Poco::Glob::glob(pathPattern, paths);

	for (const auto& path: paths)
	{
		Poco::Path filePath(path, "input");

		if (filePath.isFile())
		{
			Poco::File inputFile(filePath);
			if (inputFile.exists())
			{
				Poco::FileInputStream fis(filePath.toString());
				std::cout << filePath.toString() << " ... ";

				Parser parser;
				parser.setAllowNullByte(false);
				Var result;

				try
				{
					parser.parse(fis);
					result = parser.asVar();
					// We shouldn't get here.
					std::cout << "We didn't get an exception. This is the result: " << result.convert<std::string>() << std::endl;
					fail(result.convert<std::string>());
				}
				catch(Poco::Exception& /*ex*/)
				{
					std::cout << /*" (" << ex.displayText() << ") " <<*/ "Ok!" << std::endl;
				}
			}
		}
	}
}


void JSONTest::testInvalidUnicodeJanssonFiles()
{
	Poco::Path pathPattern(getTestFilesPath("invalid-unicode"));

	std::set<std::string> paths;
	Poco::Glob::glob(pathPattern, paths);

	for (const auto& path: paths)
	{
		Poco::Path filePath(path, "input");

		if ( filePath.isFile() )
		{
			Poco::File inputFile(filePath);
			if ( inputFile.exists() )
			{
				Poco::FileInputStream fis(filePath.toString());
				std::cout << filePath.toString() << " ... ";

				Parser parser;
				parser.setAllowNullByte(false);
				Var result;

				try
				{
					parser.parse(fis);
					result = parser.asVar();
					// We shouldn't get here.
					std::cout << "We didn't get an exception. This is the result: " << result.convert<std::string>() << std::endl;
					fail(result.convert<std::string>());
				}
				catch(Poco::Exception& /*ex*/)
				{
					std::cout << /*" (" << ex.displayText() << ") " <<*/ "Ok!" << std::endl;
				}
			}
		}
	}
}


void JSONTest::testTemplate()
{
	Template tpl;
	tpl.parse("Hello world! From <?= person.name?>.\n<?if person.tooOld?>You're too old.<?endif?>");

	Object::Ptr data = new Object();
	Object::Ptr person = new Object();
	data->set("person", person);
	person->set("name", "Franky");
	person->set("tooOld", true);
	std::ostringstream ostr;
	tpl.render(data, ostr);
	std::cout << ostr.str();
	assertTrue (ostr.str() == "Hello world! From Franky.\nYou're too old.");
}


void JSONTest::testUnicode()
{
	const unsigned char supp[] = {0x61, 0xE1, 0xE9, 0x78, 0xED, 0xF3, 0xFA, 0x0};
	std::string text(reinterpret_cast<const char*>(supp));

	std::string json = "{ \"test\" : \"a\\u00E1\\u00E9x\\u00ED\\u00F3\\u00FA\" }";
	Parser parser;

	Var result;
	parser.parse(json);
	result = parser.asVar();

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	Var test = object->get("test");

	Poco::Latin1Encoding latin1;
	Poco::UTF8Encoding utf8;
	Poco::TextConverter converter(latin1, utf8);
	std::string original;
	converter.convert(text, original);

	assertTrue (test.convert<std::string>() == original);

	parser.reset();
	std::ostringstream os;
	os << '[' << static_cast<char>(0x92) << ']';
	try
	{
		parser.parse(os.str());
		fail("Invalid Unicode sequence, must fail.");
	}
	catch (JSONException&) {}

	parser.reset();
	os.str("");
	os << "[\"" << static_cast<char>(0xC2) << static_cast<char>(0x92) << "\"]";
	result = parser.parse(os.str());
	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));

	parser.reset();
	os.str("");
	os << "[\"" << static_cast<char>(0xAC) << "\"]";
	try
	{
		parser.parse(os.str());
		fail("Invalid Unicode sequence, must fail.");
	}
	catch (JSONException&) {}

	parser.reset();
	os.str("");
	os << "[\"" << static_cast<char>(0xE2) << static_cast<char>(0x82) << static_cast<char>(0xAC) << "\"]";
	result = parser.parse(os.str());
	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));

	parser.reset();
	os.str("");
	os << "[\"" << static_cast<char>(0xA2) << "\"]";
	try
	{
		parser.parse(os.str());
		fail("Invalid Unicode sequence, must fail.");
	}
	catch (JSONException&){}

	parser.reset();
	os.str("");
	os << "[\"" << static_cast<char>(0xF0) << static_cast<char>(0xA4)
		<< static_cast<char>(0xAD) << static_cast<char>(0xAD) << "\"]";
	result = parser.parse(os.str());
	assertTrue (result.type() == typeid(Poco::JSON::Array::Ptr));
}


void JSONTest::testEscape0()
{
	Poco::JSON::Object::Ptr json = new Poco::JSON::Object();

	std::string nullString("B\0b", 3);
	json->set("name", nullString);

	std::stringstream ss;
	json->stringify(ss);

	assertTrue (ss.str().compare("{\"name\":\"B\\u0000b\"}") == 0);

	// parse the JSON containing the escaped string
 	Poco::JSON::Parser parser(new Poco::JSON::ParseHandler());
 	Var result = parser.parse(ss.str());

 	assert(result.type() == typeid(Object::Ptr));

 	Object::Ptr object = result.extract<Object::Ptr>();
 	assert(object->get("name").extract<std::string>() == nullString);
}


void JSONTest::testNonEscapeUnicode()
{
	std::string chinese("{\"arr\":[{ \"name\" : \"\\u4e2d\" }]}");
	Poco::JSON::Parser parser(new Poco::JSON::ParseHandler());
	Var result = parser.parse(chinese);

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	object->setEscapeUnicode(false);

	std::stringstream ss;
	object->stringify(ss);
	assertTrue (ss.str().compare("{\"arr\":[{\"name\":\"\xE4\xB8\xAD\"}]}") == 0);

	const unsigned char utf8Chars[]   = {'{', '"', 'a', 'r', 'r', '"', ':', '[', '{', '"', 'n', 'a', 'm', 'e', '"', ':',
										 '"', 'g', 0xC3, 0xBC, 'n', 't', 'e', 'r', '"', '}', ']', '}', 0};
	std::string utf8Text(reinterpret_cast<const char*>(utf8Chars));
	parser.reset();
	result = parser.parse(utf8Text);
	object = result.extract<Object::Ptr>();
	object->setEscapeUnicode(false);

	ss.str(""); object->stringify(ss);
	assertTrue (ss.str() == "{\"arr\":[{\"name\":\"g\xC3\xBCnter\"}]}");

	Poco::JSON::Object obj1;
	std::string shortEscapeStr("String with \t");
	std::string longEscapeStr("String with \a and \v plus \t for good measure");
	obj1.set("shortEscape", shortEscapeStr);
	obj1.set("longEscape", longEscapeStr);

	ss.str("");
	obj1.stringify(ss);

	parser.reset();
	parser.parse(ss.str());
	result = parser.asVar();

	assertTrue (result.type() == typeid(Object::Ptr));

	object = result.extract<Object::Ptr>();
	Var shortEscape = object->get("shortEscape");
	Var longEscape = object->get("longEscape");
	assertTrue (shortEscape.convert<std::string>() == shortEscapeStr);
	assertTrue (longEscape.convert<std::string>() == longEscapeStr);

	Poco::JSON::Object::Ptr json = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	Poco::JSON::Object::Ptr json2 = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);

	json->set("value", 15);
	json->set("unit", "°C");

	assertFalse (json->getEscapeUnicode());
	assertFalse (json2->getEscapeUnicode());
	json2->set("Temperature", json);
	std::ostringstream buffer {};
	json->stringify(buffer);
	std::string str = buffer.str();
	assertEqual (str, R"({"value":15,"unit":"°C"})");
	std::ostringstream buffer2 {};
	json2->stringify(buffer2);
	std::string str2 = buffer2.str();
	assertEqual (str2, R"({"Temperature":{"value":15,"unit":"°C"}})");
}


void JSONTest::testEscapeUnicode()
{
	Poco::JSON::Object::Ptr json = new Poco::JSON::Object();
	std::string chinese("{ \"name\" : \"\\u4e2d\" }");
	Poco::JSON::Parser parser(new Poco::JSON::ParseHandler());
	Var result = parser.parse(chinese);

	assertTrue (result.type() == typeid(Object::Ptr));

	Object::Ptr object = result.extract<Object::Ptr>();
	object->setEscapeUnicode(true);

	std::stringstream ss;
	object->stringify(ss, 0, -1);
	assertTrue (ss.str().compare("{\"name\":\"\\u4E2D\"}") == 0);

	const unsigned char utf8Chars[]   = {'{', '"', 'n', 'a', 'm', 'e', '"', ':',
			'"', 'g', 0xC3, 0xBC, 'n', 't', 'e', 'r', '"', '}', 0};
	std::string utf8Text(reinterpret_cast<const char*>(utf8Chars));
	parser.reset();
	result = parser.parse(utf8Text);
	object = result.extract<Object::Ptr>();
	object->setEscapeUnicode(true);
	ss.str(""); object->stringify(ss, 0, -1);
	assertTrue (ss.str() == "{\"name\":\"g\\u00FCnter\"}");
}


void JSONTest::testStringifyKeepsFlags()
{
	Parser parser;
	Object::Ptr root = parser.parse("{\"a\":{\"s\":\"\\u4e2d\"},\"b\":[\"\\u00fc\"]}").extract<Object::Ptr>();
	Object::Ptr nested = root->getObject("a");
	Poco::JSON::Array::Ptr array = root->getArray("b");

	std::ostringstream escaped;
	Stringifier::stringify(root, escaped, 0, -1, Poco::JSON_ESCAPE_UNICODE | Poco::JSON_LOWERCASE_HEX);
	assertEqual ("{\"a\":{\"s\":\"\\u4e2d\"},\"b\":[\"\\u00fc\"]}", escaped.str());

	assertFalse (root->getEscapeUnicode());
	assertFalse (root->getLowercaseHex());
	assertFalse (nested->getEscapeUnicode());
	assertFalse (nested->getLowercaseHex());
	assertFalse (array->getEscapeUnicode());
	assertFalse (array->getLowercaseHex());

	const std::string RAW("{\"a\":{\"s\":\"\xE4\xB8\xAD\"},\"b\":[\"\xC3\xBC\"]}");
	std::ostringstream plain;
	root->stringify(plain);
	assertEqual (RAW, plain.str());
	assertEqual (RAW, Var(root).toString());

	nested->setEscapeUnicode(true);
	std::ostringstream parentOut;
	root->stringify(parentOut);
	assertEqual (RAW, parentOut.str());
	assertTrue (nested->getEscapeUnicode());
}


void JSONTest::testConcurrentStringify()
{
	constexpr int THREAD_COUNT = 4;
	constexpr int ITERATIONS = 1000;
	constexpr int ESCAPE_OPTIONS = Poco::JSON_ESCAPE_UNICODE | Poco::JSON_LOWERCASE_HEX;

	const std::string ESCAPED("{\"a\":{\"s\":\"\\u4e2d\"},\"b\":[\"\\u4e2d\"]}");
	const std::string RAW("{\"a\":{\"s\":\"\xE4\xB8\xAD\"},\"b\":[\"\xE4\xB8\xAD\"]}");

	Parser parser;
	const Object::Ptr root = parser.parse(ESCAPED).extract<Object::Ptr>();

	std::vector<int> mismatches(THREAD_COUNT, 0);
	std::vector<std::exception_ptr> errors(THREAD_COUNT);
	std::vector<std::thread> threads;
	for (int t = 0; t < THREAD_COUNT; ++t)
	{
		const bool escape = (t % 2) != 0;
		threads.emplace_back([&, t, escape]()
		{
			try
			{
				for (int i = 0; i < ITERATIONS; ++i)
				{
					std::ostringstream out;
					Stringifier::stringify(root, out, 0, -1, escape ? ESCAPE_OPTIONS : 0);
					if (out.str() != (escape ? ESCAPED : RAW)) ++mismatches[t];
				}
			}
			catch (...)
			{
				errors[t] = std::current_exception();
			}
		});
	}
	for (auto& thread: threads) thread.join();

	for (int t = 0; t < THREAD_COUNT; ++t)
	{
		if (errors[t] != nullptr) std::rethrow_exception(errors[t]);
		assertEqual (0, mismatches[t]);
	}
}


void JSONTest::testConcurrentIteration()
{
	constexpr int THREAD_COUNT = 2;
	constexpr int ITERATIONS = 1000;

	Parser parser;
	// Not const, so that the threads call the non-const begin() and end(), which change nothing.
	Object::Ptr root = parser.parse("{\"a\":1,\"b\":2,\"c\":3}").extract<Object::Ptr>();

	std::vector<int> mismatches(THREAD_COUNT, 0);
	std::vector<std::exception_ptr> errors(THREAD_COUNT);
	std::vector<std::thread> threads;
	for (int t = 0; t < THREAD_COUNT; ++t)
	{
		threads.emplace_back([&, t]()
		{
			try
			{
				for (int i = 0; i < ITERATIONS; ++i)
				{
					int sum = 0;
					for (const auto& member: *root)
						sum += member.second.convert<int>();
					if (sum != 6) ++mismatches[t];
				}
			}
			catch (...)
			{
				errors[t] = std::current_exception();
			}
		});
	}
	for (auto& thread: threads) thread.join();

	for (int t = 0; t < THREAD_COUNT; ++t)
	{
		if (errors[t] != nullptr) std::rethrow_exception(errors[t]);
		assertEqual (0, mismatches[t]);
	}
}


void JSONTest::testConcurrentConversion()
{
	constexpr int ITERATIONS = 1000;

	Parser parser;
	const Object::Ptr pObject = parser.parse(R"({"a":{"k":1},"b":[2]})").extract<Object::Ptr>();
	const Poco::JSON::Array::Ptr pArray = parser.parse(R"([{"k":1},[2]])").extract<Poco::JSON::Array::Ptr>();
	auto convert = [&pObject, &pArray]
	{
		for (int i = 0; i < ITERATIONS; ++i)
		{
			const DynamicStruct ds = *pObject;
			const Poco::OrderedDynamicStruct ods = *pObject;
			const Poco::Dynamic::Array da = *pArray;
			if (ds["a"]["k"] != 1 || ods["b"][0] != 2 || da[0]["k"] != 1 || da[1][0] != 2) return false;
		}
		return true;
	};
	auto first = std::async(std::launch::async, convert);
	auto second = std::async(std::launch::async, convert);
	assertTrue (first.get());
	assertTrue (second.get());
}


void JSONTest::testDoubleBeyondIntegerRangeRoundTrip()
{
	const double values[] = {1.8446744073709552e19, -1.2345678901234567e19, 2.2222222222222222e19};
	for (const double value: values)
	{
		const Var parsed = Var::parse(Var::toString(Var(value)));
		assertTrue (parsed.type() == typeid(double));
		assertEqual (value, parsed.extract<double>());
	}
}


std::string JSONTest::getTestFilesPath(const std::string& type)
{
	std::ostringstream ostr;
	ostr << "data/" << type << '/';
	std::string validDir(ostr.str());
	Poco::Path pathPattern(validDir);
	if (Poco::File(pathPattern).exists())
	{
		validDir += '*';
		return validDir;
	}

	ostr.str("");
	ostr << "/JSON/testsuite/data/" << type << '/';
	validDir = Poco::Environment::get("POCO_BASE") + ostr.str();
	std::cout << validDir << std::endl;
	pathPattern = validDir;

	if (Poco::File(pathPattern).exists())
		validDir += '*';
	else
	{
		std::cout << "Can't find " << validDir << std::endl;
		throw Poco::NotFoundException("cannot locate directory containing valid JSON test files");
	}
	return validDir;
}


void JSONTest::testCopy()
{
	Object obj1(Poco::JSON_PRESERVE_KEY_ORDER);
	obj1.set("foo", 0);
	obj1.set("bar", 0);
	obj1.set("baz", 0);

	Object::NameList nl = obj1.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");

	Object obj2;
	obj2 = obj1;
	nl = obj2.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");

	Object obj3;
	obj3.set("foo", 0);
	obj3.set("bar", 0);
	obj3.set("baz", 0);
	nl = obj3.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "bar");
	assertTrue (nl[1] == "baz");
	assertTrue (nl[2] == "foo");

	Object obj4;
	obj4 = obj3;
	nl = obj4.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "bar");
	assertTrue (nl[1] == "baz");
	assertTrue (nl[2] == "foo");

	obj4 = obj1;
	nl = obj4.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");

	Object obj5(obj1);
	nl = obj5.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");
}


namespace
{
	class CopyThrows
		/// A value whose copy constructor throws while the given flag is set.
	{
	public:
		explicit CopyThrows(const bool* pCopyThrows): _pCopyThrows(pCopyThrows)
		{
		}

		CopyThrows(const CopyThrows& other): _pCopyThrows(other._pCopyThrows)
		{
			if (*_pCopyThrows) throw Poco::RuntimeException("CopyThrows");
		}

		CopyThrows(CopyThrows&&) = delete;
		~CopyThrows() = default;
		CopyThrows& operator = (const CopyThrows&) = delete;
		CopyThrows& operator = (CopyThrows&&) = delete;

	private:
		const bool* _pCopyThrows;
	};
}


void JSONTest::testCopyAssign()
{
	Object target(Poco::JSON_PRESERVE_KEY_ORDER);
	target.set("old", 1);
	{
		Object source(Poco::JSON_PRESERVE_KEY_ORDER);
		source.set("foo", 1);
		source.set("bar", 2);
		source.set("baz", 3);
		target = source;
	}

	// the key order of the copy must refer to the values of the copy
	Object::NameList nl = target.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");

	std::ostringstream ostr;
	target.stringify(ostr);
	assertTrue (ostr.str() == "{\"foo\":1,\"bar\":2,\"baz\":3}");

	target.set("foo", 10);
	std::ostringstream ostr2;
	target.stringify(ostr2);
	assertTrue (ostr2.str() == "{\"foo\":10,\"bar\":2,\"baz\":3}");

	// changes of the source do not change the copy
	Object source(Poco::JSON_PRESERVE_KEY_ORDER);
	source.set("foo", 1);
	source.set("bar", 2);
	source.set("baz", 3);
	target = source;
	source.set("foo", 100);
	const Poco::OrderedDynamicStruct& ds = target;
	assertTrue (ds.size() == 3);
	assertTrue (ds["foo"].convert<int>() == 1);
	source.remove("bar");
	nl = target.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");

	// self-assignment
	Object& self = target;
	target = self;
	nl = target.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");

	// the copy takes the key order option of its source
	Object sorted;
	sorted.set("b", 2);
	sorted.set("a", 1);
	Object ordered(Poco::JSON_PRESERVE_KEY_ORDER);
	ordered.set("x", 0);
	ordered = sorted;
	ordered.set("0", 0);
	nl = ordered.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "0");
	assertTrue (nl[1] == "a");
	assertTrue (nl[2] == "b");

	sorted = target;
	sorted.set("aaa", 4);
	nl = sorted.getNames();
	assertTrue (nl.size() == 4);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");
	assertTrue (nl[3] == "aaa");

	// an empty source
	Object empty(Poco::JSON_PRESERVE_KEY_ORDER);
	sorted = empty;
	assertTrue (sorted.size() == 0);
	assertTrue (sorted.getNames().empty());
	std::ostringstream ostr3;
	sorted.stringify(ostr3);
	assertTrue (ostr3.str() == "{}");

	// a failed assignment leaves an empty object that can be used
	bool copyThrows = false;
	Object throwing(Poco::JSON_PRESERVE_KEY_ORDER);
	throwing.set("a", 1);
	throwing.set("b", CopyThrows(&copyThrows));
	copyThrows = true;
	try
	{
		target = throwing;
		fail ("must throw");
	}
	catch (Poco::RuntimeException&)
	{
	}
	copyThrows = false;
	assertTrue (target.size() == 0);
	assertTrue (target.getNames().empty());
	target.set("c", 3);
	target.set("a", 1);
	std::ostringstream ostr4;
	target.stringify(ostr4);
	assertTrue (ostr4.str() == "{\"c\":3,\"a\":1}");
}


void JSONTest::testCopyArrayStruct()
{
	Poco::JSON::Array source;
	source.add(1);

	Poco::JSON::Array constructed(source);
	const Poco::Dynamic::Array& unchangedArray = constructed;
	assertTrue (unchangedArray.size() == 1);
	constructed.add(2);
	const Poco::Dynamic::Array& constructedArray = constructed;
	assertTrue (constructedArray.size() == 2);
	assertTrue (source.size() == 1);

	Poco::JSON::Array assigned;
	assigned.add(0);
	const Poco::Dynamic::Array& previousArray = assigned;
	assertTrue (previousArray.size() == 1);
	assigned = source;
	const Poco::Dynamic::Array& assignedArray = assigned;
	assertTrue (assignedArray.size() == 1);
	assertTrue (assignedArray[0] == 1);
	assigned.add(2);
	const Poco::Dynamic::Array& changedArray = assigned;
	assertTrue (changedArray.size() == 2);
	assertTrue (source.size() == 1);

	Poco::JSON::Array empty;
	assigned = empty;
	const Poco::Dynamic::Array& emptyArray = assigned;
	assertTrue (emptyArray.empty());
	assertTrue (source.size() == 1);
}


void JSONTest::testMove()
{
	Object obj1(Poco::JSON_PRESERVE_KEY_ORDER);
	obj1.set("foo", 0);
	obj1.set("bar", 0);
	obj1.set("baz", 0);

	Object::NameList nl = obj1.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");

	Object obj2;
	obj2 = std::move(obj1);
	assertTrue (obj1.getNames().size() == 0);

	nl = obj2.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");

	Object obj3;
	obj3.set("foo", 0);
	obj3.set("bar", 0);
	obj3.set("baz", 0);
	nl = obj3.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "bar");
	assertTrue (nl[1] == "baz");
	assertTrue (nl[2] == "foo");

	Object obj4;
	obj4 = std::move(obj3);
	assertTrue (obj3.getNames().size() == 0);

	nl = obj4.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "bar");
	assertTrue (nl[1] == "baz");
	assertTrue (nl[2] == "foo");

	Object obj5(Poco::JSON_PRESERVE_KEY_ORDER);
	obj5.set("foo", 0);
	obj5.set("bar", 0);
	obj5.set("baz", 0);
	nl = obj5.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");

	obj4 = std::move(obj5);
	assertTrue (obj5.getNames().size() == 0);

	nl = obj4.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");
}

void JSONTest::testRemove()
{
	Object obj1;
	obj1.set("foo", 0);
	obj1.set("bar", 0);
	obj1.set("baz", 0);

	Object::NameList nl = obj1.getNames();

	assertTrue(nl.size() == 3);
	assertTrue(nl[0] == "bar");
	assertTrue(nl[1] == "baz");
	assertTrue(nl[2] == "foo");

	obj1.remove("baz");

	nl = obj1.getNames();
	assertTrue(nl.size() == 2);
	assertTrue(nl[0] == "bar");
	assertTrue(nl[1] == "foo");

	Object obj2(Poco::JSON_PRESERVE_KEY_ORDER);
	obj2.set("foo", 0);
	obj2.set("bar", 0);
	obj2.set("baz", 0);

	nl = obj2.getNames();
	assertTrue(nl.size() == 3);
	assertTrue(nl[0] == "foo");
	assertTrue(nl[1] == "bar");
	assertTrue(nl[2] == "baz");

	obj2.remove("bar");
	nl = obj2.getNames();

	assertTrue(nl.size() == 2);
	assertTrue(nl[0] == "foo");
	assertTrue(nl[1] == "baz");

	// a removed key that is set again is the last one
	obj2.set("bar", 1);
	nl = obj2.getNames();

	assertTrue(nl.size() == 3);
	assertTrue(nl[0] == "foo");
	assertTrue(nl[1] == "baz");
	assertTrue(nl[2] == "bar");

	std::ostringstream ostr;
	obj2.stringify(ostr);
	assertTrue(ostr.str() == R"({"foo":0,"baz":0,"bar":1})");

	// a conversion after remove() reflects the removal
	Poco::JSON::Array arr;
	arr.add(1);
	arr.add(2);
	const Poco::Dynamic::Array& before = arr;
	assertTrue(before.size() == 2);

	arr.remove(0);
	const Poco::Dynamic::Array& after = arr;
	assertTrue(after.size() == 1);
	assertTrue(after[0] == 2);
}


void JSONTest::testSetExistingKey()
{
	Object obj(Poco::JSON_PRESERVE_KEY_ORDER);
	obj.set("foo", 1);
	obj.set("bar", 2);
	obj.set("baz", 3);

	Poco::DynamicStruct ds = obj;
	Poco::OrderedDynamicStruct ods = obj;
	assertTrue (ds["bar"] == 2);
	assertTrue (ods["bar"] == 2);

	obj.set("bar", 20);

	// the key keeps its position
	Object::NameList nl = obj.getNames();
	assertTrue (nl.size() == 3);
	assertTrue (nl[0] == "foo");
	assertTrue (nl[1] == "bar");
	assertTrue (nl[2] == "baz");

	std::ostringstream ostr;
	obj.stringify(ostr);
	assertTrue (ostr.str() == R"({"foo":1,"bar":20,"baz":3})");

	// the structs are created again from the changed value
	ds = obj;
	ods = obj;
	assertTrue (ds["bar"] == 20);
	assertTrue (ods["bar"] == 20);
	assertTrue (ods.begin()->first == "foo");

	// a copy has its own key order
	Object copy(obj);
	copy.set("foo", 10);
	std::ostringstream copied;
	copy.stringify(copied);
	assertTrue (copied.str() == R"({"foo":10,"bar":20,"baz":3})");
	std::ostringstream source;
	obj.stringify(source);
	assertTrue (source.str() == R"({"foo":1,"bar":20,"baz":3})");

	Object sorted;
	sorted.set("foo", 1);
	ds = sorted;
	ods = sorted;
	assertTrue (ds["foo"] == 1);
	assertTrue (ods["foo"] == 1);
	sorted.set("foo", 10);
	ds = sorted;
	ods = sorted;
	assertTrue (ds["foo"] == 10);
	assertTrue (ods["foo"] == 10);

	// a key repeated in the parsed text keeps its first position and gets the last value
	Parser parser(new ParseHandler(true));
	Var result = parser.parse(R"({"foo":1,"bar":2,"foo":3})");
	std::ostringstream parsed;
	result.extract<Object::Ptr>()->stringify(parsed);
	assertTrue (parsed.str() == R"({"foo":3,"bar":2})");
}


void JSONTest::testEnum()
{
	enum SAMPLE_ENUM
	{
		SE_VALUE = 42
	};

	enum class SAMPLE_ENUM_CLASS
	{
		VALUE = 42
	};

	enum class SAMPLE_ENUM_CLASS_I8: Poco::Int8
	{
		VALUE = 42
	};

	enum class SAMPLE_ENUM_CLASS_I16: Poco::Int16
	{
		VALUE = 42
	};

	enum class SAMPLE_ENUM_CLASS_I32: Poco::Int32
	{
		VALUE = 42
	};

	enum class SAMPLE_ENUM_CLASS_I64: Poco::Int64
	{
		VALUE = 42
	};

	enum class SAMPLE_ENUM_CLASS_UI8: Poco::UInt8
	{
		VALUE = 42
	};

	enum class SAMPLE_ENUM_CLASS_UI16: Poco::UInt16
	{
		VALUE = 42
	};

	enum class SAMPLE_ENUM_CLASS_UI32: Poco::UInt32
	{
		VALUE = 42
	};

	enum class SAMPLE_ENUM_CLASS_UI64: Poco::UInt64
	{
		VALUE = 42
	};

	{
		Poco::JSON::Object::Ptr obj = new Poco::JSON::Object();
		obj->set("simple_enum", SE_VALUE);
		Poco::Dynamic::Var var(obj);
		std::string expected = "{\"simple_enum\":42}";
		std::string result = var.convert<std::string>();
		assertEquals(expected, result);

		SAMPLE_ENUM se = obj->get("simple_enum").extract<SAMPLE_ENUM>();
		assertTrue(se == SE_VALUE);
	}

	{
		Poco::JSON::Object::Ptr obj = new Poco::JSON::Object();
		obj->set("enum_class", SAMPLE_ENUM_CLASS::VALUE);
		Poco::Dynamic::Var var(obj);
		std::string expected = "{\"enum_class\":42}";
		std::string result = var.convert<std::string>();
		assertEquals(expected, result);

		SAMPLE_ENUM_CLASS se = obj->get("enum_class").extract<SAMPLE_ENUM_CLASS>();
		assertTrue(se == SAMPLE_ENUM_CLASS::VALUE);
	}

	{
		Poco::JSON::Object::Ptr obj = new Poco::JSON::Object();
		obj->set("enum_class_i8", SAMPLE_ENUM_CLASS_I8::VALUE);
		Poco::Dynamic::Var var(obj);
		std::string expected = "{\"enum_class_i8\":42}";
		std::string result = var.convert<std::string>();
		assertEquals(expected, result);

		SAMPLE_ENUM_CLASS_I8 se = obj->get("enum_class_i8").extract<SAMPLE_ENUM_CLASS_I8>();
		assertTrue(se == SAMPLE_ENUM_CLASS_I8::VALUE);
	}

	{
		Poco::JSON::Object::Ptr obj = new Poco::JSON::Object();
		obj->set("enum_class_i16", SAMPLE_ENUM_CLASS_I16::VALUE);
		Poco::Dynamic::Var var(obj);
		std::string expected = "{\"enum_class_i16\":42}";
		std::string result = var.convert<std::string>();
		assertEquals(expected, result);

		SAMPLE_ENUM_CLASS_I16 se = obj->get("enum_class_i16").extract<SAMPLE_ENUM_CLASS_I16>();
		assertTrue(se == SAMPLE_ENUM_CLASS_I16::VALUE);
	}

	{
		Poco::JSON::Object::Ptr obj = new Poco::JSON::Object();
		obj->set("enum_class_i32", SAMPLE_ENUM_CLASS_I32::VALUE);
		Poco::Dynamic::Var var(obj);
		std::string expected = "{\"enum_class_i32\":42}";
		std::string result = var.convert<std::string>();
		assertEquals(expected, result);

		SAMPLE_ENUM_CLASS_I32 se = obj->get("enum_class_i32").extract<SAMPLE_ENUM_CLASS_I32>();
		assertTrue(se == SAMPLE_ENUM_CLASS_I32::VALUE);
	}

	{
		Poco::JSON::Object::Ptr obj = new Poco::JSON::Object();
		obj->set("enum_class_i64", SAMPLE_ENUM_CLASS_I64::VALUE);
		Poco::Dynamic::Var var(obj);
		std::string expected = "{\"enum_class_i64\":42}";
		std::string result = var.convert<std::string>();
		assertEquals(expected, result);

		SAMPLE_ENUM_CLASS_I64 se = obj->get("enum_class_i64").extract<SAMPLE_ENUM_CLASS_I64>();
		assertTrue(se == SAMPLE_ENUM_CLASS_I64::VALUE);
	}

	{
		Poco::JSON::Object::Ptr obj = new Poco::JSON::Object();
		obj->set("enum_class_ui8", SAMPLE_ENUM_CLASS_UI8::VALUE);
		Poco::Dynamic::Var var(obj);
		std::string expected = "{\"enum_class_ui8\":42}";
		std::string result = var.convert<std::string>();
		assertEquals(expected, result);

		SAMPLE_ENUM_CLASS_UI8 se = obj->get("enum_class_ui8").extract<SAMPLE_ENUM_CLASS_UI8>();
		assertTrue(se == SAMPLE_ENUM_CLASS_UI8::VALUE);
	}

	{
		Poco::JSON::Object::Ptr obj = new Poco::JSON::Object();
		obj->set("enum_class_ui16", SAMPLE_ENUM_CLASS_UI16::VALUE);
		Poco::Dynamic::Var var(obj);
		std::string expected = "{\"enum_class_ui16\":42}";
		std::string result = var.convert<std::string>();
		assertEquals(expected, result);

		SAMPLE_ENUM_CLASS_UI16 se = obj->get("enum_class_ui16").extract<SAMPLE_ENUM_CLASS_UI16>();
		assertTrue(se == SAMPLE_ENUM_CLASS_UI16::VALUE);
	}

	{
		Poco::JSON::Object::Ptr obj = new Poco::JSON::Object();
		obj->set("enum_class_ui32", SAMPLE_ENUM_CLASS_UI32::VALUE);
		Poco::Dynamic::Var var(obj);
		std::string expected = "{\"enum_class_ui32\":42}";
		std::string result = var.convert<std::string>();
		assertEquals(expected, result);

		SAMPLE_ENUM_CLASS_UI32 se = obj->get("enum_class_ui32").extract<SAMPLE_ENUM_CLASS_UI32>();
		assertTrue(se == SAMPLE_ENUM_CLASS_UI32::VALUE);
	}

	{
		Poco::JSON::Object::Ptr obj = new Poco::JSON::Object();
		obj->set("enum_class_ui64", SAMPLE_ENUM_CLASS_UI64::VALUE);
		Poco::Dynamic::Var var(obj);
		std::string expected = "{\"enum_class_ui64\":42}";
		std::string result = var.convert<std::string>();
		assertEquals(expected, result);

		SAMPLE_ENUM_CLASS_UI64 se = obj->get("enum_class_ui64").extract<SAMPLE_ENUM_CLASS_UI64>();
		assertTrue(se == SAMPLE_ENUM_CLASS_UI64::VALUE);
	}
}

void JSONTest::testEmbeddedNulKey()
{
	// A key containing an escaped NUL must keep its full length: truncating at
	// the NUL would make two distinct keys collide.
	std::string json = "{ \"admin\\u0000shadow\" : 1, \"admin\" : 2 }";
	Parser parser;
	Var result = parser.parse(json);
	Object::Ptr object = result.extract<Object::Ptr>();
	assertTrue (object->size() == 2);
	assertTrue (object->has(std::string("admin\0shadow", 12)));
	assertTrue (object->has("admin"));
	assertTrue (object->getValue<int>("admin") == 2);
	assertTrue (object->getValue<int>(std::string("admin\0shadow", 12)) == 1);
}


void JSONTest::testCommentsInStrings()
{
	// With comment support enabled, a comment delimiter inside a string value is
	// part of the value and must not remove the text that follows it.
	std::string json = "{ \"user\" : \"attacker/*\", \"isAdmin\" : false, \"note\" : \"*/\" }";
	Parser parser;
	parser.setAllowComments(true);
	Var result = parser.parse(json);
	Object::Ptr object = result.extract<Object::Ptr>();
	assertTrue (object->size() == 3);
	assertTrue (object->has("isAdmin"));
	assertTrue (object->getValue<bool>("isAdmin") == false);
	assertTrue (object->getValue<std::string>("user") == "attacker/*");
	assertTrue (object->getValue<std::string>("note") == "*/");

	// An escaped quote must not end the string either: the value itself is what
	// the escape handling protects.
	std::string escaped = "{ \"a\" : \"x\\\"/*\", \"b\" : 1 }";
	Parser parser2;
	parser2.setAllowComments(true);
	Object::Ptr obj2 = parser2.parse(escaped).extract<Object::Ptr>();
	assertTrue (obj2->size() == 2);
	assertTrue (obj2->getValue<std::string>("a") == "x\"/*");
	assertTrue (obj2->getValue<int>("b") == 1);

	// "/*/" is an opening delimiter, not a complete comment.
	std::string selfClosing = "{ \"a\" : 1, /*/ \"isAdmin\" : true /*/ }";
	Parser parser4;
	parser4.setAllowComments(true);
	try
	{
		parser4.parse(selfClosing);
		fail("/*/ must not close the comment it opens");
	}
	catch (Poco::Exception&)
	{
	}

	// An empty key survives the length-bounded read.
	Parser parser5;
	Object::Ptr obj5 = parser5.parse("{ \"\" : 7 }").extract<Object::Ptr>();
	assertTrue (obj5->has(""));
	assertTrue (obj5->getValue<int>("") == 7);

	// A real comment outside a string is still removed.
	std::string withComment = "{ /* drop me */ \"a\" : 1 }";
	Parser parser3;
	parser3.setAllowComments(true);
	Object::Ptr obj3 = parser3.parse(withComment).extract<Object::Ptr>();
	assertTrue (obj3->size() == 1);
	assertTrue (obj3->getValue<int>("a") == 1);
}


void JSONTest::testVarMoveKeepsContent()
{
	Object::Ptr pObject = new Object;
	pObject->set("key", "value");
	Var objectVar = pObject;
	assertTrue (pObject.referenceCount() == 2);
	Var movedObject(std::move(objectVar));
	assertTrue (objectVar.isEmpty());
	assertTrue (pObject.referenceCount() == 2);
	assertTrue (movedObject.extract<Object::Ptr>().get() == pObject.get());
	assertTrue (movedObject.extract<Object::Ptr>()->getValue<std::string>("key") == "value");

	Poco::JSON::Array::Ptr pArray = new Poco::JSON::Array;
	pArray->add(1);
	Var arrayPtrVar = pArray;
	assertTrue (pArray.referenceCount() == 2);
	Var movedArrayPtr;
	movedArrayPtr = std::move(arrayPtrVar);
	assertTrue (arrayPtrVar.isEmpty());
	assertTrue (pArray.referenceCount() == 2);
	assertTrue (movedArrayPtr.extract<Poco::JSON::Array::Ptr>().get() == pArray.get());

	Poco::JSON::Array array;
	array.add(std::string(100, 'x'));
	array.add(2);
	Var arrayVar = array;
	const Var* pFirst = &*arrayVar.extract<Poco::JSON::Array>().begin();
	Var movedArray(std::move(arrayVar));
	assertTrue (arrayVar.isEmpty());
	assertTrue (&*movedArray.extract<Poco::JSON::Array>().begin() == pFirst);
	assertTrue (movedArray.extract<Poco::JSON::Array>().getElement<std::string>(0) == std::string(100, 'x'));
	assertTrue (movedArray.extract<Poco::JSON::Array>().getElement<int>(1) == 2);
}


void JSONTest::testVarExtractByTypeId()
{
	// The move of an Object allocates only if the construction of an empty std::map does.
	static_assert(std::is_nothrow_move_constructible_v<Object> == std::is_nothrow_default_constructible_v<Object::ValueMap>);

#ifndef POCO_NO_SOO
	using Poco::Placeholder;
	// Type ids are compiled into applications: these values never change.
	assertTrue ((Placeholder<VarHolder>::holderTypeId<VarHolderImpl<Poco::JSON::Array::Ptr>, Poco::JSON::Array::Ptr>() == 128));
	assertTrue ((Placeholder<VarHolder>::holderTypeId<VarHolderImpl<Poco::JSON::Array>, Poco::JSON::Array>() == 129));
	assertTrue ((Placeholder<VarHolder>::holderTypeId<VarHolderImpl<Object::Ptr>, Object::Ptr>() == 130));
	assertTrue ((Placeholder<VarHolder>::holderTypeId<VarHolderImpl<Object>, Object>() == 131));

	assertTrue (Var(Poco::JSON::Array::Ptr(new Poco::JSON::Array)).isLocal());
	assertTrue (Var(Object::Ptr(new Object)).isLocal());
	assertTrue (Var(Poco::JSON::Array()).isLocal() == (sizeof(VarHolderImpl<Poco::JSON::Array>) <= POCO_SMALL_OBJECT_SIZE &&
		std::is_nothrow_move_constructible_v<Poco::JSON::Array>));
	assertTrue (Var(Object()).isLocal() == (sizeof(VarHolderImpl<Object>) <= POCO_SMALL_OBJECT_SIZE &&
		std::is_nothrow_move_constructible_v<Object>));
#endif

	Object::Ptr pObject = new Object;
	pObject->set("key", 1);
	const Var objectVar = pObject;
	assertTrue (objectVar.extract<Object::Ptr>().get() == pObject.get());

	Poco::JSON::Array::Ptr pArray = new Poco::JSON::Array;
	pArray->add(2);
	const Var arrayVar = pArray;
	assertTrue (arrayVar.extract<Poco::JSON::Array::Ptr>().get() == pArray.get());

	const Var objectValueVar = *pObject;
	assertTrue (objectValueVar.extract<Object>().getValue<int>("key") == 1);
	const Var arrayValueVar = *pArray;
	assertTrue (arrayValueVar.extract<Poco::JSON::Array>().getElement<int>(0) == 2);

	try
	{
		static_cast<void>(objectVar.extract<Poco::JSON::Array::Ptr>());
		fail ("extract of an Object::Ptr as Array::Ptr must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	try
	{
		static_cast<void>(arrayVar.extract<Object::Ptr>());
		fail ("extract of an Array::Ptr as Object::Ptr must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	try
	{
		static_cast<void>(objectValueVar.extract<Object::Ptr>());
		fail ("extract of an Object as Object::Ptr must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	try
	{
		static_cast<void>(arrayValueVar.extract<Object>());
		fail ("extract of an Array as Object must throw");
	}
	catch (Poco::BadCastException&)
	{
	}

	try
	{
		static_cast<void>(objectValueVar.extract<Poco::JSON::Array>());
		fail ("extract of an Object as Array must throw");
	}
	catch (Poco::BadCastException&)
	{
	}
}


void JSONTest::testArrayVarIsArray()
{
	Poco::JSON::Array::Ptr pArray = new Poco::JSON::Array;
	assertTrue (Var(pArray).isArray());
	assertTrue (Var(*pArray).isArray());
	assertTrue (!Var(Object::Ptr(new Object)).isArray());
	assertTrue (!Var(Object()).isArray());
}


void JSONTest::testArrayVarElementAccess()
{
	Parser parser;
	Var result = parser.parse("[1, 2, 3]");
	assertEqual (3, result.size());
	assertTrue (result[1] == 2);
	try { static_cast<void>(std::as_const(result)[3]); fail("must throw"); }
	catch (Poco::RangeException&) {}

	std::vector<int> values;
	for (const Var& element: std::as_const(result)) values.push_back(element.convert<int>());
	assertTrue (values == std::vector<int>({1, 2, 3}));

	const Var byValue(*result.extract<Poco::JSON::Array::Ptr>());
	assertEqual (3, byValue.size());
	assertTrue (byValue[2] == 3);
	assertTrue (*(byValue.end() - 1) == 3);
}


void JSONTest::testObjectVarElementAccess()
{
	Parser parser;
	Var result = parser.parse(R"({"b": 2, "a": 1, "c": [3]})");
	assertEqual (3, result.size());
	assertTrue (result["a"] == 1);
	assertTrue (result["c"][0] == 3);
	try { static_cast<void>(result["missing"]); fail("must throw"); }
	catch (Poco::NotFoundException&) {}
	try { static_cast<void>(std::as_const(result)["missing"]); fail("must throw"); }
	catch (Poco::NotFoundException&) {}
	assertEqual (3, result.size());

	std::vector<std::string> values;
	for (const Var& member: std::as_const(result)) values.push_back(member.toString());
	assertTrue (values == std::vector<std::string>({"1", "2", "[3]"}));

	const Var byValue(*result.extract<Object::Ptr>());
	assertTrue (byValue["b"] == 2);
	assertTrue (*(byValue.end() - 1) == result["c"]);
}


void JSONTest::testOrderedObjectVarIteration()
{
	Object::Ptr pObject = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pObject->set("b", 2);
	pObject->set("a", 1);
	pObject->set("c", 3);
	const std::vector<std::string> insertionOrder{"2", "1", "3"};

	std::vector<std::string> values;
	const Var byPointer(pObject);
	for (const Var& member: byPointer) values.push_back(member.toString());
	assertTrue (values == insertionOrder);

	values.clear();
	const Var byValue(*pObject);
	for (const Var& member: byValue) values.push_back(member.toString());
	assertTrue (values == insertionOrder);
	assertTrue (*(byValue.end() - 1) == 3);

	Var writable(pObject);
	*writable.begin() = 5;
	assertTrue (pObject->get("b") == 5);
	assertTrue (pObject->memberAt(1)->first == "a");
}


void JSONTest::testObjectFind()
{
	Object object;
	object.set("a", 1);
	assertTrue (object.find("a") != object.end());
	assertTrue (object.find("a")->second == 1);
	assertTrue (object.find("b") == object.end());
}


void JSONTest::testArrayVarWriteSeenByConversion()
{
	Poco::JSON::Array::Ptr pArray = new Poco::JSON::Array;
	pArray->add(1);
	pArray->add(2);
	assertTrue (static_cast<const Poco::Dynamic::Array&>(*pArray)[0] == 1);

	Var byPointer(pArray);
	byPointer[0] = 7;
	assertTrue (static_cast<const Poco::Dynamic::Array&>(*pArray)[0] == 7);
	for (Var& element: byPointer) element = 9;
	assertTrue (static_cast<const Poco::Dynamic::Array&>(*pArray)[1] == 9);
	pArray->mutableValue(0) = 5;
	assertTrue (static_cast<const Poco::Dynamic::Array&>(*pArray)[0] == 5);
	assertTrue (static_cast<const Poco::Dynamic::Array&>(*pArray)[1] == 9);

	Var byValue(*pArray);
	const auto& array = byValue.extract<Poco::JSON::Array>();
	assertTrue (static_cast<const Poco::Dynamic::Array&>(array)[0] == 5);
	byValue[0] = 3;
	assertTrue (static_cast<const Poco::Dynamic::Array&>(array)[0] == 3);
	assertTrue (pArray->get(0) == 5);
	for (Var& element: byValue) element = 4;
	assertTrue (static_cast<const Poco::Dynamic::Array&>(array)[1] == 4);
}


void JSONTest::testObjectVarWriteSeenByConversion()
{
	Object::Ptr pObject = new Object;
	pObject->set("k", 1);
	assertTrue (static_cast<const Poco::DynamicStruct&>(*pObject)["k"] == 1);
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(*pObject)["k"] == 1);

	Var byPointer(pObject);
	byPointer["k"] = 5;
	assertTrue (static_cast<const Poco::DynamicStruct&>(*pObject)["k"] == 5);
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(*pObject)["k"] == 5);
	for (Var& member: byPointer) member = 6;
	assertTrue (static_cast<const Poco::DynamicStruct&>(*pObject)["k"] == 6);
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(*pObject)["k"] == 6);

	Var byValue(*pObject);
	const auto& object = byValue.extract<Object>();
	assertTrue (static_cast<const Poco::DynamicStruct&>(object)["k"] == 6);
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(object)["k"] == 6);
	byValue["k"] = 7;
	assertTrue (static_cast<const Poco::DynamicStruct&>(object)["k"] == 7);
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(object)["k"] == 7);
	assertTrue (pObject->get("k") == 6);
	for (Var& member: byValue) member = 8;
	assertTrue (static_cast<const Poco::DynamicStruct&>(object)["k"] == 8);
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(object)["k"] == 8);
}


void JSONTest::testObjectIteratorWriteSeenByConversion()
{
	Object object;
	object.set("k", 1);
	assertTrue (static_cast<const Poco::DynamicStruct&>(object)["k"] == 1);
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(object)["k"] == 1);

	for (auto& [key, value]: object) value = 2;
	assertTrue (static_cast<const Poco::DynamicStruct&>(object)["k"] == 2);
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(object)["k"] == 2);

	object.mutableValue(object.find("k")) = 3;
	assertTrue (static_cast<const Poco::DynamicStruct&>(object)["k"] == 3);
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(object)["k"] == 3);
}


void JSONTest::testNestedWriteSeenByConversion()
{
	Object::Ptr pNested = new Object;
	pNested->set("k", 1);
	Object object;
	object.set("nested", pNested);
	Poco::JSON::Array array;
	array.add(pNested);
	assertTrue (static_cast<const Poco::DynamicStruct&>(object)["nested"]["k"] == 1);
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(object)["nested"]["k"] == 1);
	assertTrue (static_cast<const Poco::Dynamic::Array&>(array)[0]["k"] == 1);

	pNested->set("k", 2);
	assertTrue (static_cast<const Poco::DynamicStruct&>(object)["nested"]["k"] == 2);
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(object)["nested"]["k"] == 2);
	assertTrue (static_cast<const Poco::Dynamic::Array&>(array)[0]["k"] == 2);
}


void JSONTest::testConversionReturnsNewValue()
{
	Object object;
	object.set("k", 1);
	const DynamicStruct& ds = object;
	const Poco::OrderedDynamicStruct& ods = object;
	object.set("k", 2);
	const DynamicStruct& changedStruct = object;
	const Poco::OrderedDynamicStruct& changedOrderedStruct = object;
	assertTrue (ds["k"] == 1);
	assertTrue (ods["k"] == 1);
	assertTrue (changedStruct["k"] == 2);
	assertTrue (changedOrderedStruct["k"] == 2);

	Poco::JSON::Array array;
	array.add(1);
	const Poco::Dynamic::Array& da = array;
	array.set(0, 2);
	const Poco::Dynamic::Array& changedArray = array;
	assertTrue (da[0] == 1);
	assertTrue (changedArray[0] == 2);

	object.clear();
	array.clear();
	assertTrue (static_cast<const DynamicStruct&>(object).empty());
	assertTrue (static_cast<const Poco::OrderedDynamicStruct&>(object).empty());
	assertTrue (static_cast<const Poco::Dynamic::Array&>(array).empty());
}


void JSONTest::testConversionOfTemporary()
{
	const std::string text(64, 'x');
	auto makeObject = [&text]
	{
		Object object;
		object.set("a", text);
		return object;
	};
	auto makeObjectPtr = [&makeObject] { return Object::Ptr(new Object(makeObject())); };
	auto makeArray = [&text]
	{
		Poco::JSON::Array array;
		array.add(text);
		return array;
	};
	auto makeArrayPtr = [&makeArray] { return Poco::JSON::Array::Ptr(new Poco::JSON::Array(makeArray())); };

	// The references extend the lifetime of the converted values.
	const DynamicStruct& ds = makeObject();
	const DynamicStruct& dsOfPtr = *makeObjectPtr();
	assertTrue (ds["a"] == text);
	assertTrue (dsOfPtr["a"] == text);

	const Poco::OrderedDynamicStruct& ods = makeObject();
	const Poco::OrderedDynamicStruct& odsOfPtr = *makeObjectPtr();
	assertTrue (ods["a"] == text);
	assertTrue (odsOfPtr["a"] == text);

	const Poco::Dynamic::Array& da = makeArray();
	const Poco::Dynamic::Array& daOfPtr = *makeArrayPtr();
	assertTrue (da[0] == text);
	assertTrue (daOfPtr[0] == text);
}


void JSONTest::testConversionOfNullPointer()
{
	const Object::Ptr pObject;
	const Poco::JSON::Array::Ptr pArray;
	try { static_cast<void>(Object::makeStruct(pObject)); fail("must throw"); }
	catch (Poco::NullPointerException&) {}
	try { static_cast<void>(Object::makeOrderedStruct(pObject)); fail("must throw"); }
	catch (Poco::NullPointerException&) {}
	try { static_cast<void>(Poco::JSON::Array::makeArray(pArray)); fail("must throw"); }
	catch (Poco::NullPointerException&) {}
}


void JSONTest::testConversionOfNestedNullPointer()
{
	for (int options: {0, static_cast<int>(Poco::JSON_PRESERVE_KEY_ORDER)})
	{
		Object object(options);
		object.set("object", Object::Ptr());
		object.set("array", Poco::JSON::Array::Ptr());
		object.set("value", 1);
		const DynamicStruct ds = object;
		const Poco::OrderedDynamicStruct ods = object;
		assertTrue (ds.size() == 3);
		assertTrue (ds["object"].isEmpty());
		assertTrue (ds["array"].isEmpty());
		assertTrue (ds["value"] == 1);
		assertTrue (ods.size() == 3);
		assertTrue (ods["object"].isEmpty());
		assertTrue (ods["array"].isEmpty());
		assertTrue (ods["value"] == 1);
	}

	Poco::JSON::Array array;
	array.add(Object::Ptr());
	array.add(Poco::JSON::Array::Ptr());
	array.add(1);
	const Poco::Dynamic::Array da = array;
	assertTrue (da.size() == 3);
	assertTrue (da[0].isEmpty());
	assertTrue (da[1].isEmpty());
	assertTrue (da[2] == 1);
}


void JSONTest::testConversionOfNestedValue()
{
	// Objects and arrays that are held by value convert as those held by a pointer.
	Object inner;
	inner.set("k", 1);
	Poco::JSON::Array innerArray;
	innerArray.add(2);

	Object object;
	object.set("object", inner);
	object.set("array", innerArray);
	const DynamicStruct ds = object;
	const Poco::OrderedDynamicStruct ods = object;
	assertTrue (ds["object"]["k"] == 1);
	assertTrue (ds["array"][0] == 2);
	assertTrue (ods["object"]["k"] == 1);
	assertTrue (ods["array"][0] == 2);

	Poco::JSON::Array array;
	array.add(inner);
	array.add(innerArray);
	const Poco::Dynamic::Array da = array;
	assertTrue (da[0]["k"] == 1);
	assertTrue (da[1][0] == 2);
}


void JSONTest::testVarConversionMessages()
{
	// The message without the stack trace that a build with ENABLE_TRACE appends.
	const auto messageOf = [](const Poco::Exception& exc)
	{
		return exc.message().substr(0, exc.message().find('\n'));
	};
	const Var arrayVar = Poco::JSON::Array::Ptr(new Poco::JSON::Array);
	const Var objectVar = Object::Ptr(new Object);

	try
	{
		static_cast<void>(arrayVar.convert<Poco::Int8>());
		fail ("conversion of an Array::Ptr to Int8 must throw");
	}
	catch (Poco::BadCastException& exc)
	{
		assertEqual ("Can not convert " + Poco::demangle<Poco::JSON::Array::Ptr>() + " to Int8", messageOf(exc));
	}

	try
	{
		static_cast<void>(arrayVar.convert<DateTime>());
		fail ("conversion of an Array::Ptr to DateTime must throw");
	}
	catch (Poco::BadCastException& exc)
	{
		assertEqual ("Can not convert " + Poco::demangle<Poco::JSON::Array::Ptr>() + " to DateTime", messageOf(exc));
	}

	try
	{
		static_cast<void>(objectVar.convert<Poco::Int8>());
		fail ("conversion of an Object::Ptr to Int8 must throw");
	}
	catch (Poco::BadCastException& exc)
	{
		assertEqual ("Can not convert " + Poco::demangle<Object::Ptr>() + " to Int8", messageOf(exc));
	}

	try
	{
		static_cast<void>(objectVar.convert<DateTime>());
		fail ("conversion of an Object::Ptr to DateTime must throw");
	}
	catch (Poco::NotImplementedException& exc)
	{
		assertEqual ("Conversion not implemented: JSON:Object => DateTime", messageOf(exc));
	}
}


void JSONTest::testVarOrderWithObject()
{
	// A date and time and a JSON object or array compare without converting one to the other.
	const DateTime dt(2026, 12, 14);
	Object::Ptr pObj = new Object;
	pObj->set("a", 1);
	Poco::JSON::Array::Ptr pArray = new Poco::JSON::Array;
	pArray->add(1);
	for (const Var& container: {Var(pObj), Var(pArray)})
	{
		assertFalse (Var(dt) == container);
		std::vector<Var> values{container, Var(dt), Var(1)};
		std::sort(values.begin(), values.end());
		assertTrue (values[0].type() == typeid(int));
		assertTrue (values[1].type() == typeid(DateTime));
		assertTrue (values[2].type() == container.type());
	}
}


CppUnit::Test* JSONTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("JSONTest");

	CppUnit_addTest(pSuite, JSONTest, testNullProperty);
	CppUnit_addTest(pSuite, JSONTest, testTrueProperty);
	CppUnit_addTest(pSuite, JSONTest, testFalseProperty);
	CppUnit_addTest(pSuite, JSONTest, testNumberProperty);
	CppUnit_addTest(pSuite, JSONTest, testUnsignedNumberProperty);
#if defined(POCO_HAVE_INT64)
	CppUnit_addTest(pSuite, JSONTest, testNumber64Property);
	CppUnit_addTest(pSuite, JSONTest, testUnsignedNumber64Property);
#endif
	CppUnit_addTest(pSuite, JSONTest, testStringProperty);
	CppUnit_addTest(pSuite, JSONTest, testEmptyObject);
	CppUnit_addTest(pSuite, JSONTest, testEmptyPropertyName);
	CppUnit_addTest(pSuite, JSONTest, testComplexObject);
	CppUnit_addTest(pSuite, JSONTest, testDoubleProperty);
	CppUnit_addTest(pSuite, JSONTest, testDouble2Property);
	CppUnit_addTest(pSuite, JSONTest, testDouble3Property);
	CppUnit_addTest(pSuite, JSONTest, testObjectProperty);
	CppUnit_addTest(pSuite, JSONTest, testObjectArray);
	CppUnit_addTest(pSuite, JSONTest, testArrayOfObjects);
	CppUnit_addTest(pSuite, JSONTest, testEmptyArray);
	CppUnit_addTest(pSuite, JSONTest, testNestedArray);
	CppUnit_addTest(pSuite, JSONTest, testNullElement);
	CppUnit_addTest(pSuite, JSONTest, testTrueElement);
	CppUnit_addTest(pSuite, JSONTest, testFalseElement);
	CppUnit_addTest(pSuite, JSONTest, testNumberElement);
	CppUnit_addTest(pSuite, JSONTest, testStringElement);
	CppUnit_addTest(pSuite, JSONTest, testEmptyObjectElement);
	CppUnit_addTest(pSuite, JSONTest, testDoubleElement);
	CppUnit_addTest(pSuite, JSONTest, testSetArrayElement);
	CppUnit_addTest(pSuite, JSONTest, testOptValue);
	CppUnit_addTest(pSuite, JSONTest, testQuery);
	CppUnit_addTest(pSuite, JSONTest, testComment);
	CppUnit_addTest(pSuite, JSONTest, testPrintHandler);
	CppUnit_addTest(pSuite, JSONTest, testPrintHandlerKeepsNumbers);
	CppUnit_addTest(pSuite, JSONTest, testPrintHandlerFloatingPoint);
	CppUnit_addTest(pSuite, JSONTest, testPrintHandlerIntegerFormat);
	CppUnit_addTest(pSuite, JSONTest, testPrintHandlerFieldWidth);
	CppUnit_addTest(pSuite, JSONTest, testHandlerStringLiteral);
	CppUnit_addTest(pSuite, JSONTest, testParserReuseAfterFailure);
	CppUnit_addTest(pSuite, JSONTest, testPrintHandlerReuseAfterFailure);
	CppUnit_addTest(pSuite, JSONTest, testParserPreservesJSONExceptionWhenResetThrows);
	CppUnit_addTest(pSuite, JSONTest, testParserWithoutHandler);
	CppUnit_addTest(pSuite, JSONTest, testParserValueLimit);
	CppUnit_addTest(pSuite, JSONTest, testStringify);
	CppUnit_addTest(pSuite, JSONTest, testStringifyNaN);
	CppUnit_addTest(pSuite, JSONTest, testStringifyInfinity);
	CppUnit_addTest(pSuite, JSONTest, testStringifyUUID);
	CppUnit_addTest(pSuite, JSONTest, testStringifyChar);
	CppUnit_addTest(pSuite, JSONTest, testStringifyNullPointer);
	CppUnit_addTest(pSuite, JSONTest, testStringifyContainerOptions);
	CppUnit_addTest(pSuite, JSONTest, testStringifyNestedOptions);
	CppUnit_addTest(pSuite, JSONTest, testOrderedStructFromArray);
	CppUnit_addTest(pSuite, JSONTest, testStringifyDoubleBeyondIntegerRange);
	CppUnit_addTest(pSuite, JSONTest, testStringifyNegativeZero);
	CppUnit_addTest(pSuite, JSONTest, testStringifyPreserveOrder);
	CppUnit_addTest(pSuite, JSONTest, testVarConvert);
	CppUnit_addTest(pSuite, JSONTest, testBasicJson);
	CppUnit_addTest(pSuite, JSONTest, testValidJanssonFiles);
	CppUnit_addTest(pSuite, JSONTest, testInvalidJanssonFiles);
	CppUnit_addTest(pSuite, JSONTest, testInvalidUnicodeJanssonFiles);
	CppUnit_addTest(pSuite, JSONTest, testTemplate);
	CppUnit_addTest(pSuite, JSONTest, testUnicode);
	CppUnit_addTest(pSuite, JSONTest, testEscape0);
	CppUnit_addTest(pSuite, JSONTest, testNonEscapeUnicode);
	CppUnit_addTest(pSuite, JSONTest, testEscapeUnicode);
	CppUnit_addTest(pSuite, JSONTest, testStringifyKeepsFlags);
	CppUnit_addTest(pSuite, JSONTest, testConcurrentStringify);
	CppUnit_addTest(pSuite, JSONTest, testConcurrentIteration);
	CppUnit_addTest(pSuite, JSONTest, testConcurrentConversion);
	CppUnit_addTest(pSuite, JSONTest, testDoubleBeyondIntegerRangeRoundTrip);
	CppUnit_addTest(pSuite, JSONTest, testCopy);
	CppUnit_addTest(pSuite, JSONTest, testCopyAssign);
	CppUnit_addTest(pSuite, JSONTest, testCopyArrayStruct);
	CppUnit_addTest(pSuite, JSONTest, testMove);
	CppUnit_addTest(pSuite, JSONTest, testRemove);
	CppUnit_addTest(pSuite, JSONTest, testSetExistingKey);
	CppUnit_addTest(pSuite, JSONTest, testEnum);
	CppUnit_addTest(pSuite, JSONTest, testEmbeddedNulKey);
	CppUnit_addTest(pSuite, JSONTest, testCommentsInStrings);
	CppUnit_addTest(pSuite, JSONTest, testVarMoveKeepsContent);
	CppUnit_addTest(pSuite, JSONTest, testVarExtractByTypeId);
	CppUnit_addTest(pSuite, JSONTest, testArrayVarIsArray);
	CppUnit_addTest(pSuite, JSONTest, testArrayVarElementAccess);
	CppUnit_addTest(pSuite, JSONTest, testObjectVarElementAccess);
	CppUnit_addTest(pSuite, JSONTest, testObjectFind);
	CppUnit_addTest(pSuite, JSONTest, testArrayVarWriteSeenByConversion);
	CppUnit_addTest(pSuite, JSONTest, testObjectVarWriteSeenByConversion);
	CppUnit_addTest(pSuite, JSONTest, testObjectIteratorWriteSeenByConversion);
	CppUnit_addTest(pSuite, JSONTest, testNestedWriteSeenByConversion);
	CppUnit_addTest(pSuite, JSONTest, testConversionReturnsNewValue);
	CppUnit_addTest(pSuite, JSONTest, testConversionOfTemporary);
	CppUnit_addTest(pSuite, JSONTest, testConversionOfNullPointer);
	CppUnit_addTest(pSuite, JSONTest, testConversionOfNestedNullPointer);
	CppUnit_addTest(pSuite, JSONTest, testConversionOfNestedValue);
	CppUnit_addTest(pSuite, JSONTest, testVarConversionMessages);
	CppUnit_addTest(pSuite, JSONTest, testOrderedObjectVarIteration);
	CppUnit_addTest(pSuite, JSONTest, testVarOrderWithObject);

	return pSuite;
}
