//
// VarContainerTest.cpp
//
// Library: Foundation
// Package: Dynamic
// Module:  VarContainerTest
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "VarContainerTest.h"
#include "ValueTestTypes.h"
#include "VarTestSupport.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Exception.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Dynamic/Pair.h"
#include "Poco/Dynamic/VarIterator.h"
#include "Poco/DateTime.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include <map>
#include <list>
#include <deque>
#include <utility>
#include <type_traits>
#include <atomic>
#include <algorithm>
#include <concepts>
#include <iterator>
#include <limits>
#include <ranges>
#include <string>
#include <string_view>
#include <thread>
#include <vector>


using namespace Poco;
using namespace Poco::Dynamic;
using namespace VarTestSupport;


namespace {


std::string messageOf(const Poco::Exception& exc)
	/// Returns the message of exc without the stack trace that a build with ENABLE_TRACE appends.
{
	const std::string& message = exc.message();
	return message.substr(0, message.find('\n'));
}


class ConvertsToString
	/// A name that converts only to std::string.
{
public:
	explicit ConvertsToString(std::string name): _name(std::move(name))
	{
	}

	operator std::string () const
	{
		return _name;
	}

private:
	std::string _name;
};

}


VarContainerTest::VarContainerTest(const std::string& rName): CppUnit::TestCase(rName)
{
}


VarContainerTest::~VarContainerTest() = default;


void VarContainerTest::testIsStruct()
{
	const std::string s1("string");
	constexpr Poco::Int8 s2(-23);
	constexpr Poco::Int16 s3(-33);
	constexpr Poco::Int32 s4(-388);
	constexpr Poco::Int64 s5(-23823838);
	constexpr Poco::UInt8 s6(32u);
	constexpr Poco::UInt16 s7(16000u);
	constexpr Poco::UInt32 s8(334234u);
	constexpr Poco::UInt64 s9(2328328382u);
	constexpr float s10(13.333f);
	constexpr double s11(13.555);
	constexpr bool s12(true);
	constexpr char s13('c');
	constexpr long s14(232323);
	constexpr unsigned long s15(21233232u);
	constexpr long long s16(-23823838);
	constexpr unsigned long s17(2328328382u);
	const std::vector<Var> s18;
	const Struct<std::string> s19;
	const Struct<int> s20;

	const Var d1(s1);
	const Var d2(s2);
	const Var d3(s3);
	const Var d4(s4);
	const Var d5(s5);
	const Var d6(s6);
	const Var d7(s7);
	const Var d8(s8);
	const Var d9(s9);
	const Var d10(s10);
	const Var d11(s11);
	const Var d12(s12);
	const Var d13(s13);
	const Var d14(s14);
	const Var d15(s15);
	const Var d16(s16);
	const Var d17(s17);
	const Var d18(s18);
	const Var d19(s19);
	const Var d20(s20);

	assertTrue (!d1.isStruct());
	assertTrue (!d2.isStruct());
	assertTrue (!d3.isStruct());
	assertTrue (!d4.isStruct());
	assertTrue (!d5.isStruct());
	assertTrue (!d6.isStruct());
	assertTrue (!d7.isStruct());
	assertTrue (!d8.isStruct());
	assertTrue (!d9.isStruct());
	assertTrue (!d10.isStruct());
	assertTrue (!d11.isStruct());
	assertTrue (!d12.isStruct());
	assertTrue (!d13.isStruct());
	assertTrue (!d14.isStruct());
	assertTrue (!d15.isStruct());
	assertTrue (!d16.isStruct());
	assertTrue (!d17.isStruct());
	assertTrue (!d18.isStruct());
	assertTrue (d19.isStruct());
	assertTrue (d20.isStruct());
}


void VarContainerTest::testIsArray()
{
	const std::string s1("string");
	constexpr Poco::Int8 s2(-23);
	constexpr Poco::Int16 s3(-33);
	constexpr Poco::Int32 s4(-388);
	constexpr Poco::Int64 s5(-23823838);
	constexpr Poco::UInt8 s6(32u);
	constexpr Poco::UInt16 s7(16000u);
	constexpr Poco::UInt32 s8(334234u);
	constexpr Poco::UInt64 s9(2328328382u);
	constexpr float s10(13.333f);
	constexpr double s11(13.555);
	constexpr bool s12(true);
	constexpr char s13('c');
	constexpr long s14(232323);
	constexpr unsigned long s15(21233232u);
	constexpr long long s16(-23823838);
	constexpr unsigned long long s17(2328328382u);
	const std::vector<Var> s18;
	const DynamicStruct s19;

	const Var d0;
	const Var d1(s1);
	const Var d2(s2);
	const Var d3(s3);
	const Var d4(s4);
	const Var d5(s5);
	const Var d6(s6);
	const Var d7(s7);
	const Var d8(s8);
	const Var d9(s9);
	const Var d10(s10);
	const Var d11(s11);
	const Var d12(s12);
	const Var d13(s13);
	const Var d14(s14);
	const Var d15(s15);
	const Var d16(s16);
	const Var d17(s17);
	const Var d18(s18);
	const Var d19(s19);

	assertTrue (!d0.isArray());
	assertTrue (!d1.isArray());
	assertTrue (!d2.isArray());
	assertTrue (!d3.isArray());
	assertTrue (!d4.isArray());
	assertTrue (!d5.isArray());
	assertTrue (!d6.isArray());
	assertTrue (!d7.isArray());
	assertTrue (!d8.isArray());
	assertTrue (!d9.isArray());
	assertTrue (!d10.isArray());
	assertTrue (!d11.isArray());
	assertTrue (!d12.isArray());
	assertTrue (!d13.isArray());
	assertTrue (!d14.isArray());
	assertTrue (!d15.isArray());
	assertTrue (!d16.isArray());
	assertTrue (!d17.isArray());
	assertTrue (d18.isArray());
	assertTrue (!d19.isArray());
}


void VarContainerTest::testArrayIdxOperator()
{
	const std::string s1("string");
	constexpr Poco::Int8 s2(-23);
	constexpr Poco::Int16 s3(-33);
	constexpr Poco::Int32 s4(-388);
	constexpr Poco::Int64 s5(-23823838);
	constexpr Poco::UInt8 s6(32u);
	constexpr Poco::UInt16 s7(16000u);
	constexpr Poco::UInt32 s8(334234u);
	constexpr Poco::UInt64 s9(2328328382u);
	constexpr float s10(13.333f);
	constexpr double s11(13.555);
	constexpr bool s12(true);
	constexpr char s13('c');
	constexpr long s14(232323);
	constexpr unsigned long s15(21233232u);
	constexpr long long s16(-23823838);
	constexpr unsigned long long s17(2328328382u);
	std::vector<Var> s18;
	s18.push_back(s1);
	s18.push_back(s2);
	const DynamicStruct s19;

	Var d1(s1);
	Var d2(s2);
	Var d3(s3);
	Var d4(s4);
	Var d5(s5);
	Var d6(s6);
	Var d7(s7);
	Var d8(s8);
	Var d9(s9);
	Var d10(s10);
	Var d11(s11);
	Var d12(s12);
	Var d13(s13);
	Var d14(s14);
	Var d15(s15);
	Var d16(s16);
	Var d17(s17);
	const Var d18(s18);
	Var d19(s19);

	testGetIdxMustThrow(d1, 0);
	testGetIdxMustThrow(d2, 0);
	testGetIdxMustThrow(d3, 0);
	testGetIdxMustThrow(d4, 0);
	testGetIdxMustThrow(d5, 0);
	testGetIdxMustThrow(d6, 0);
	testGetIdxMustThrow(d7, 0);
	testGetIdxMustThrow(d8, 0);
	testGetIdxMustThrow(d9, 0);
	testGetIdxMustThrow(d10, 0);
	testGetIdxMustThrow(d11, 0);
	testGetIdxMustThrow(d12, 0);
	testGetIdxMustThrow(d13, 0);
	testGetIdxMustThrow(d14, 0);
	testGetIdxMustThrow(d15, 0);
	testGetIdxMustThrow(d16, 0);
	testGetIdxMustThrow(d17, 0);
	testGetIdx(d18, 0, s1);
	testGetIdx(d18, 1, s2);

	testGetIdxMustThrow(d1, 1);
	testGetIdxMustThrow(d2, 1);
	testGetIdxMustThrow(d3, 1);
	testGetIdxMustThrow(d4, 1);
	testGetIdxMustThrow(d5, 1);
	testGetIdxMustThrow(d6, 1);
	testGetIdxMustThrow(d7, 1);
	testGetIdxMustThrow(d8, 1);
	testGetIdxMustThrow(d9, 1);
	testGetIdxMustThrow(d10, 1);
	testGetIdxMustThrow(d11, 1);
	testGetIdxMustThrow(d12, 1);
	testGetIdxMustThrow(d13, 1);
	testGetIdxMustThrow(d14, 1);
	testGetIdxMustThrow(d15, 1);
	testGetIdxMustThrow(d16, 1);
	testGetIdxMustThrow(d17, 1);
	testGetIdxMustThrow(d19, 1);
}


void VarContainerTest::testDynamicStructBasics()
{
	DynamicStruct aStruct;
	assertTrue (aStruct.empty());
	assertTrue (aStruct.size() == 0);
	assertTrue (aStruct.members().empty());

	aStruct.insert("First Name", "Little");
	assertTrue (!aStruct.empty());
	assertTrue (aStruct.size() == 1);
	assertTrue (*(aStruct.members().begin()) == "First Name");
	assertTrue (aStruct["First Name"] == "Little");
	aStruct.insert("Last Name", "POCO");
	assertTrue (aStruct.members().size() == 2);
	aStruct.erase("First Name");
	assertTrue (aStruct.size() == 1);
	assertTrue (*(aStruct.members().begin()) == "Last Name");
	aStruct.clear();
	assertTrue (aStruct.size() == 0);
}


void VarContainerTest::testOrderedDynamicStructBasics()
{
	OrderedDynamicStruct aStruct;
	assertTrue(aStruct.empty());
	assertTrue(aStruct.size() == 0);
	assertTrue(aStruct.members().empty());

	aStruct.insert("First Name", "Little");
	assertTrue(!aStruct.empty());
	assertTrue(aStruct.size() == 1);
	assertTrue(*(aStruct.members().begin()) == "First Name");
	assertTrue(aStruct["First Name"] == "Little");
	aStruct.insert("Last Name", "POCO");
	assertTrue(aStruct.members().size() == 2);
	aStruct.erase("First Name");
	assertTrue(aStruct.size() == 1);
	assertTrue(*(aStruct.members().begin()) == "Last Name");
	aStruct.insert("Age", 1);
	assertTrue(aStruct["Age"] == 1);
	assertTrue(aStruct.members().size() == 2);
	assertTrue(*(aStruct.members().begin()) == "Last Name");
	aStruct.clear();
	assertTrue(aStruct.size() == 0);
}


void VarContainerTest::testDynamicStructEmptyString()
{
	DynamicStruct aStruct;
	aStruct["Empty"] = "";
	aStruct["Space"] = " ";
	assertEqual(aStruct.toString(true), "{ \"Empty\": \"\", \"Space\": \" \" }");
}


void VarContainerTest::testDynamicStructNoEscapeString()
{
	DynamicStruct aStruct;
	aStruct["Birthday"] = "{ \"Day\": 12, \"Month\": \"May\", \"Year\": 2005 }";
	assertEqual(aStruct.toString(false), "{ \"Birthday\": { \"Day\": 12, \"Month\": \"May\", \"Year\": 2005 } }");
}


void VarContainerTest::testDynamicStructString()
{
	DynamicStruct aStruct;
	aStruct["First Name"] = "Junior";
	aStruct["Last Name"] = "POCO";
	Var a1(aStruct);
	assertTrue (a1["First Name"] == "Junior");
	assertTrue (a1["Last Name"] == "POCO");
	a1["First Name"] = "Senior";
	assertTrue (a1["First Name"] == "Senior");
	testGetIdxMustThrow(a1, 0);

	Struct<std::string> s1;
	s1["1"] = 1;
	s1["2"] = 2;
	s1["3"] = 3;

	Struct<std::string> s2(s1);
	assertTrue (s2["1"] == 1);
	assertTrue (s2["2"] == 2);
	assertTrue (s2["3"] == 3);

	std::map<std::string, int> m1;
	m1["1"] = 1;
	m1["2"] = 2;
	m1["3"] = 3;

	Struct<std::string> m2(m1);
	assertTrue (m2["1"] == 1);
	assertTrue (m2["2"] == 2);
	assertTrue (m2["3"] == 3);
}


void VarContainerTest::testOrderedDynamicStructString()
{
	OrderedDynamicStruct aStruct;
	aStruct["First Name"] = "Junior";
	aStruct["Last Name"] = "POCO";
	Var a1(aStruct);
	assertTrue(a1["First Name"] == "Junior");
	assertTrue(a1["Last Name"] == "POCO");
	a1["First Name"] = "Senior";
	assertTrue(a1["First Name"] == "Senior");
	testGetIdxMustThrow(a1, 0);

	using OrderedStruct = OrderedDynamicStruct;
	OrderedStruct s1;
	s1["1"] = 1;
	s1["2"] = 2;
	s1["3"] = 3;

	OrderedStruct s2(s1);
	assertTrue(s2["1"] == 1);
	assertTrue(s2["2"] == 2);
	assertTrue(s2["3"] == 3);

	OrderedMap<std::string, int> m1;
	m1["2"] = 2;
	m1["1"] = 1;
	m1["3"] = 3;
	assertTrue (m1.begin()->first == "2");
	assertTrue(m1.begin()->second == 2);

	OrderedStruct m2(m1);
	assertTrue(m2["1"] == 1);
	assertTrue(m2["2"] == 2);
	assertTrue(m2["3"] == 3);
}


void VarContainerTest::testDynamicStructInt()
{
	Dynamic::Struct<int> aStruct;
	aStruct[0] = "Junior";
	aStruct[1] = "POCO";
	aStruct[2] = 10;
	Var a1(aStruct);
	assertTrue (a1[0]== "Junior");
	assertTrue (a1[1]== "POCO");
	assertTrue (a1[2]== 10);
	a1[0] = "Senior";
	assertTrue (a1[0] == "Senior");

	Struct<int> s1;
	s1[1] = "1";
	s1[2] = "2";
	s1[3] = "3";

	Struct<int> s2(s1);
	assertTrue (s2[1] == "1");
	assertTrue (s2[2] == "2");
	assertTrue (s2[3] == "3");

	std::map<int, std::string> m1;
	m1[1] = "1";
	m1[2] = "2";
	m1[3] = "3";

	Struct<int> m2(m1);
	assertTrue (m2[1] == "1");
	assertTrue (m2[2] == "2");
	assertTrue (m2[3] == "3");
}


void VarContainerTest::testOrderedDynamicStructInt()
{
	using OrderedStruct = Struct<int, OrderedMap<int, Var>, OrderedSet<int>>;
	OrderedStruct aStruct;
	aStruct[0] = "POCO";
	aStruct[1] = "Junior";
	aStruct[2] = 100;
	aStruct[3] = 10;

	Var a1(aStruct);
	assertTrue(a1[0] == "POCO");
	assertTrue(a1[1] == "Junior");
	assertTrue(a1[2] == 100);
	assertTrue(a1[3] == 10);
	a1[0] = "Senior";
	assertTrue(a1[0] == "Senior");

	OrderedStruct s1;
	s1[1] = "1";
	s1[2] = "2";
	s1[3] = "3";

	OrderedStruct s2(s1);
	assertTrue(s2[1] == "1");
	assertTrue(s2[2] == "2");
	assertTrue(s2[3] == "3");

	OrderedMap<int, std::string> m1;
	m1[1] = "2";
	m1[2] = "1";
	m1[3] = "3";

	OrderedStruct m2(m1);
	assertTrue(m2[1] == "2");
	assertTrue(m2[2] == "1");
	assertTrue(m2[3] == "3");
}


void VarContainerTest::testDynamicPair()
{
	Pair<int> aPair;
	assertTrue (0 == aPair.first());
	try
	{
		const std::string s = aPair.second().convert<std::string>();
		fail ("must fail");
	}
	catch (InvalidAccessException&) { }

	Var va(aPair);
	assertTrue ("{ \"0\": null }" == va.convert<std::string>());
	assertTrue (aPair.toString() == va.convert<std::string>());

	aPair = Pair<int>(4, "123");
	assertTrue ("123" == aPair.second());

	va = aPair;
	assertTrue ("{ \"4\": \"123\" }" == va.convert<std::string>());
	assertTrue (aPair.toString() == va.convert<std::string>());

	constexpr int i = 1;
	const std::string s = "2";
	const Pair<int> iPair(i, s);
	assertTrue (1 == iPair.first());
	assertTrue ("2" == iPair.second());

	const Pair<std::string> sPair(s, i);
	assertTrue ("2" == sPair.first());
	assertTrue (1 == sPair.second());

	const std::pair<int, std::string> p = std::make_pair(i, s);
	const Pair<int> pPair(p);
	assertTrue (1 == pPair.first());
	assertTrue ("2" == pPair.second());

	const Var vp(pPair);
	assertTrue ("{ \"1\": \"2\" }" == vp.convert<std::string>());
	assertTrue (pPair.toString() == vp.convert<std::string>());

	const Var vs(sPair);
	assertTrue ("{ \"2\": 1 }" == vs.convert<std::string>());
	assertTrue (sPair.toString() == vs.convert<std::string>());
}


void VarContainerTest::testGetIdxMustThrow(Var& a1, std::vector<Var>::size_type n)
{
	try
	{
		Var val1 = a1[n];
		fail("bad cast - must throw");
		val1 = 0; // silence the compiler
	}
	catch (Poco::InvalidAccessException&)
	{
	}
	catch (Poco::RangeException&)
	{
	}

	try
	{
		const Var& c1 = a1;
		const Var& cval1 = c1[n];
		fail("bad const cast - must throw");
		assertTrue (cval1 == c1); // silence the compiler
	}
	catch (Poco::InvalidAccessException&)
	{
	}
	catch (Poco::RangeException&)
	{
	}
}


void VarContainerTest::testIterator()
{
	Var da;
	try
	{
		static_cast<void>(da.begin());
		fail("calling begin() on empty Var must throw");
	}
	catch (const InvalidAccessException&) { }

	da = Poco::Dynamic::Array();
	assertTrue(da.begin() == da.end());
	assertTrue(da.begin() <= da.end());
	assertTrue(da.begin() >= da.end());

	da = 1;
	assertTrue (!da.isEmpty());
	assertTrue (da == 1);
	assertTrue (*da.begin() == 1);
	try
	{
		da[0] = 2;
		fail ("element access on a scalar must throw");
	}
	catch (InvalidAccessException&) {}
	assertTrue (da.begin() != da.end());
	assertTrue (da.begin() <= da.end());
	assertTrue (da.begin() < da.end());
	assertTrue (da.end() >= da.begin());
	assertTrue (da.end() > da.begin());

	Var::Iterator it = da.begin();
	const Var::Iterator end = da.end();
	assertTrue (it != end);
	assertTrue (++it == end);
	assertTrue (--it == da.begin());
	it++;
	assertTrue (it == end);
	try
	{
		++it;
		fail ("must fail");
	}
	catch (RangeException&) {}
	assertTrue (it == end);

	da = "abc";
	assertTrue (da.size() == 3);
	assertTrue (!da.isArray());
	assertTrue (da.isString());
	assertTrue (da.at(0) == 'a');
	assertTrue (da.at(1) == 'b');
	assertTrue (da.at(2) == 'c');

	da.at(0) = 'b';
	assertTrue (da.at(0) == 'b');
	da.at(1) = 'c';
	assertTrue (da.at(1) == 'c');
	da.at(2) = 'a';
	assertTrue (da.at(2) == 'a');

	assertTrue (throws<InvalidAccessException>([&da] { return da[0]; }));
	assertTrue (throws<InvalidAccessException>([&da] { return da.begin(); }));

	testContainerIterator<std::vector<Var> >();
	testContainerIterator<std::list<Var> >();
	testContainerIterator<std::deque<Var> >();
}


void VarContainerTest::testIteratorSwap()
{
	static_assert(std::is_nothrow_swappable_v<Poco::Dynamic::VarIterator>);

	const Poco::Dynamic::Array arr{1, 2, 3};
	Var v = arr;
	Var::Iterator it1 = v.begin();
	Var::Iterator it2 = v.end();
	static_assert(noexcept(it1.swap(it2)));
	assertTrue (it1 != it2);

	Poco::Dynamic::swap(it1, it2);
	assertTrue (it1 == v.end());
	assertTrue (it2 == v.begin());

	using std::swap;
	swap(it1, it2);
	assertTrue (it1 == v.begin());
	assertTrue (it2 == v.end());
}


void VarContainerTest::testConstElementAccessDoesNotInsert()
{
	DynamicStruct ds;
	ds["a"] = 1;
	const Var sorted(ds);
	try { static_cast<void>(sorted["x"]); fail("must throw"); }
	catch (NotFoundException&) {}
	assertEqual (1, sorted.size());
	assertTrue (sorted["a"] == 1);

	OrderedDynamicStruct ods;
	ods["a"] = 1;
	const Var ordered(ods);
	try { static_cast<void>(ordered["x"]); fail("must throw"); }
	catch (NotFoundException&) {}
	assertEqual (1, ordered.size());

	Struct<int> is;
	is[1] = 1;
	const Var intKeys(is);
	try { static_cast<void>(intKeys[2]); fail("must throw"); }
	catch (NotFoundException&) {}
	assertEqual (1, intKeys.size());
	assertTrue (intKeys[1] == 1);

	const Var array(Poco::Dynamic::Array{1, 2});
	try { static_cast<void>(array[2]); fail("must throw"); }
	catch (RangeException&) {}
	assertTrue (array[1] == 2);

	Var mutableStruct(ds);
	mutableStruct["x"] = 2;
	assertEqual (2, mutableStruct.size());
	assertTrue (std::as_const(mutableStruct)["x"] == 2);
}


void VarContainerTest::testConstElementAccessFromThreads()
{
	DynamicStruct ds;
	ds["a"] = 1;
	ds["b"] = 2;
	const Var shared(ds);
	std::atomic<int> errors(0);

	const auto reader = [&shared, &errors]()
	{
		for (int i = 0; i < 1000; ++i)
		{
			try
			{
				int sum = 0;
				for (const Var& member: shared) sum += member.convert<int>();
				if (sum != 3 || shared["a"] != 1) ++errors;
				static_cast<void>(shared["missing"]);
				++errors;
			}
			catch (NotFoundException&)
			{
			}
			catch (Exception&)
			{
				++errors;
			}
		}
	};
	std::thread first(reader);
	std::thread second(reader);
	first.join();
	second.join();

	assertEqual (0, errors.load());
	assertEqual (2, shared.size());
}


void VarContainerTest::testStructIterationYieldsMembersInKeyOrder()
{
	Struct<int> intKeys;
	intKeys[7] = "seven";
	intKeys[-1] = "minus one";
	intKeys[3] = "three";
	Var v(intKeys);
	std::vector<std::string> values;
	for (auto it = v.begin(); it != v.end() && values.size() < 10; ++it) values.push_back(it->toString());
	assertTrue (values == std::vector<std::string>({"minus one", "three", "seven"}));
	assertEqual (3, v.size());

	DynamicStruct sorted;
	sorted["b"] = 2;
	sorted["a"] = 1;
	sorted["c"] = 3;
	const Var constSorted(sorted);
	std::vector<int> numbers;
	for (const Var& member: constSorted) numbers.push_back(member.convert<int>());
	assertTrue (numbers == std::vector<int>({1, 2, 3}));

	OrderedDynamicStruct ordered;
	ordered["b"] = 2;
	ordered["a"] = 1;
	ordered["c"] = 3;
	const Var orderedVar(ordered);
	numbers.clear();
	for (const Var& member: orderedVar) numbers.push_back(member.convert<int>());
	assertTrue (numbers == std::vector<int>({2, 1, 3}));
	assertEqual (3, orderedVar.size());

	Var mutableOrderedVar(ordered);
	numbers.clear();
	for (Var& member: mutableOrderedVar)
	{
		numbers.push_back(member.convert<int>());
		if (member == 1) member = 10;
	}
	assertTrue (numbers == std::vector<int>({2, 1, 3}));
	assertTrue (mutableOrderedVar["a"] == 10);

	Var sortedVar(sorted);
	for (Var& member: sortedVar) member = member.convert<int>() * 10;
	assertTrue (sortedVar["a"] == 10);
	assertTrue (sortedVar["c"] == 30);
}


void VarContainerTest::testIteratorArithmeticAtEnd()
{
	Var array(Poco::Dynamic::Array{1, 2, 3});
	assertTrue (*(array.end() - 1) == 3);
	assertTrue (*--array.end() == 3);
	assertTrue (array.begin() + 3 == array.end());
	try { static_cast<void>(array.end() + 1); fail("must throw"); }
	catch (RangeException&) {}
	try { static_cast<void>(array.begin() - 1); fail("must throw"); }
	catch (RangeException&) {}
	try { static_cast<void>(*array.end()); fail("must throw"); }
	catch (InvalidAccessException&) {}

	DynamicStruct ds;
	ds["a"] = 1;
	ds["b"] = 2;
	const Var structVar(ds);
	assertTrue (*(structVar.end() - 1) == 2);
	assertTrue (*(structVar.end() - 2) == 1);
	try { static_cast<void>(structVar.end() + 1); fail("must throw"); }
	catch (RangeException&) {}
}


void VarContainerTest::testListIteratorMovesInBothDirections()
{
	Var list(Poco::Dynamic::List{0, 1, 2, 3, 4});
	int expected = 0;
	for (auto it = list.begin(); it != list.end(); ++it) assertTrue (*it == expected++);
	auto it = list.end();
	while (it != list.begin())
	{
		--it;
		assertTrue (*it == --expected);
	}
	assertTrue (*(it + 4) == 4);
	it = it + 3;
	assertTrue (*it == 3);
	it = it - 2;
	assertTrue (*it == 1);
	assertTrue (*(list.end() - 1) == 4);
	*it = 10;
	assertTrue (list[1] == 10);
}


void VarContainerTest::testIteratorIsRandomAccessRange()
{
	static_assert(std::random_access_iterator<Var::Iterator>);
	static_assert(std::random_access_iterator<Var::ConstIterator>);
	static_assert(std::ranges::random_access_range<Var>);
	static_assert(std::ranges::random_access_range<const Var>);
	static_assert(std::same_as<std::iter_reference_t<Var::Iterator>, Var&>);
	static_assert(std::same_as<std::iter_reference_t<Var::ConstIterator>, const Var&>);
	static_assert(std::same_as<decltype(*std::declval<const Var&>().begin()), const Var&>);
	static_assert(std::convertible_to<Var::Iterator, Var::ConstIterator>);

	Var array(Poco::Dynamic::Array{1, 2, 3, 2});
	assertTrue (std::ranges::find(array, Var(3)) == array.begin() + 2);
	assertEqual (2, std::ranges::count(array, Var(2)));

	const Var& constArray = array;
	const Var::ConstIterator constIt = array.begin();
	assertTrue (constIt == constArray.begin());
	assertTrue (constIt[3] == 2);
	assertTrue (*(1 + constIt) == 2);

	assertEqual (4, array.end() - array.begin());
	Var::Iterator it = array.begin();
	const Var::Iterator previous = it++;
	assertTrue (previous == array.begin());
	assertTrue (it - previous == 1);
	it += 2;
	assertTrue (*it == 2);
	it -= 1;
	assertTrue (*it == 3);
	assertTrue (previous < it);
	assertTrue (Var::Iterator() == Var::Iterator());
}


void VarContainerTest::testElementAccessOnNonContainerThrows()
{
	Var scalar(1);
	try { static_cast<void>(scalar[0]); fail("must throw"); }
	catch (InvalidAccessException&) {}
	try { static_cast<void>(std::as_const(scalar)["a"]); fail("must throw"); }
	catch (InvalidAccessException&) {}

	int count = 0;
	for (const Var& element: std::as_const(scalar))
	{
		assertTrue (&element == &scalar);
		++count;
	}
	assertEqual (1, count);
}


void VarContainerTest::testPairElementAccessByName()
{
	Var pair(Pair<std::string>("key", 5));
	assertTrue (pair["key"] == 5);
	pair["key"] = 6;
	assertTrue (std::as_const(pair)["key"] == 6);
	try { static_cast<void>(std::as_const(pair)["other"]); fail("must throw"); }
	catch (NotFoundException&) {}
}


void VarContainerTest::testStructValueTypeIsContainerValueType()
{
	using Ordered = OrderedDynamicStruct;
	assertTrue ((std::is_same_v<Ordered::ValueType, std::remove_cvref_t<decltype(*std::declval<Ordered&>().begin())>>));
	assertTrue ((std::is_same_v<DynamicStruct::ValueType, std::remove_cvref_t<decltype(*std::declval<DynamicStruct&>().begin())>>));

	Ordered ordered;
	ordered["a"] = 1;
	const Ordered::ValueType& member = *ordered.begin();
	assertTrue (&member.second == &ordered.begin()->second);
	ordered.find("a").value() = 2;
	assertTrue (ordered["a"] == 2);

	DynamicStruct sorted;
	sorted["a"] = 1;
	const DynamicStruct::ValueType& sortedMember = *sorted.begin();
	assertTrue (&sortedMember.second == &sorted.begin()->second);
	sorted.find("a")->second = 2;
	assertTrue (sorted["a"] == 2);
}


template <typename S>
void VarContainerTest::checkEraseReturnsNextIterator()
{
	S s;
	int i = 0;
	for (const char* name: {"a", "b", "c", "d", "e", "f"}) s[name] = i++;

	auto it = s.erase(s.find("d"));
	assertTrue (it != s.end());
	assertTrue (it->first == "e");
	assertTrue (it->second == 4);
	it = s.erase(s.find("f"));
	assertTrue (it == s.end());

	assertEqual (1, s.erase("a"));
	assertEqual (0, s.erase("a"));
	std::vector<std::string> names;
	std::vector<int> values;
	for (const auto& [name, value]: s)
	{
		names.push_back(name);
		values.push_back(value.template extract<int>());
	}
	assertTrue ((names == std::vector<std::string>{"b", "c", "e"}));
	assertTrue ((values == std::vector<int>{1, 2, 4}));
}


void VarContainerTest::testStructEraseReturnsNextIterator()
{
	checkEraseReturnsNextIterator<DynamicStruct>();
	checkEraseReturnsNextIterator<OrderedDynamicStruct>();
}


void VarContainerTest::testIntStructLookupNamesKey()
{
	const Struct<int> s;
	try
	{
		static_cast<void>(s[42]);
		fail("must throw");
	}
	catch (NotFoundException& exc)
	{
		assertEqual ("42", messageOf(exc));
		assertEqual (0, exc.code());
	}

	const Struct<int, OrderedMap<int, Var>, OrderedSet<int>> ordered;
	try
	{
		static_cast<void>(ordered[-7]);
		fail("must throw");
	}
	catch (NotFoundException& exc)
	{
		assertEqual ("-7", messageOf(exc));
	}

	const Var var(s);
	try
	{
		static_cast<void>(var[42]);
		fail("must throw");
	}
	catch (NotFoundException& exc)
	{
		assertEqual ("42", messageOf(exc));
	}
}


template <typename S>
void VarContainerTest::checkAtThrowsNamingKey()
{
	S s;
	s["a"] = 1;
	s.at("a") = 2;
	assertTrue (std::as_const(s).at("a") == 2);
	try
	{
		static_cast<void>(s.at("missing"));
		fail("must throw");
	}
	catch (NotFoundException& exc)
	{
		assertEqual ("missing", messageOf(exc));
	}
	try
	{
		static_cast<void>(std::as_const(s).at("missing"));
		fail("must throw");
	}
	catch (NotFoundException& exc)
	{
		assertEqual ("missing", messageOf(exc));
	}
	assertEqual (1, s.size());
}


void VarContainerTest::testStructAtThrowsNamingKey()
{
	checkAtThrowsNamingKey<DynamicStruct>();
	checkAtThrowsNamingKey<OrderedDynamicStruct>();

	Struct<int> intKeys;
	intKeys[1] = 1;
	assertTrue (intKeys.at(1) == 1);
	try
	{
		static_cast<void>(intKeys.at(2));
		fail("must throw");
	}
	catch (NotFoundException& exc)
	{
		assertEqual ("2", messageOf(exc));
	}
	try
	{
		static_cast<void>(intKeys.getVar(2));
		fail("must throw");
	}
	catch (NotFoundException& exc)
	{
		assertEqual ("2", messageOf(exc));
	}
}


void VarContainerTest::testStructWithoutTransparentLookupInVar()
{
	using PlainStruct = Struct<std::string, std::map<std::string, Var>, std::set<std::string>>;
	PlainStruct plain;
	plain["a"] = 1;
	Var var(plain);
	assertTrue (var["a"] == 1);
	var["b"] = 2;
	assertTrue (var.extract<PlainStruct>().size() == 2);
	const Var constVar(plain);
	assertTrue (constVar["a"] == 1);
	try
	{
		static_cast<void>(constVar["missing"]);
		fail("must throw");
	}
	catch (NotFoundException&)
	{
	}
}


template <typename S>
void VarContainerTest::checkHeterogeneousLookup()
{
	S s;
	s[std::string("first")] = 1;
	s.insert(std::string("second"), 2);

	const std::string_view text("first,second,third");
	const std::string_view first = text.substr(0, 5);
	const std::string_view second = text.substr(6, 6);
	const std::string_view third = text.substr(13);

	assertTrue (s.contains(first));
	assertTrue (s.contains("second"));
	assertFalse (s.contains(third));
	assertTrue (s.find(second) != s.end());
	assertTrue (s.find(third) == s.end());
	assertTrue (std::as_const(s).find("first") != std::as_const(s).end());
	assertTrue (s.at(second) == 2);
	assertTrue (std::as_const(s)[first] == 1);
	assertTrue (std::as_const(s)["second"] == 2);
	try
	{
		static_cast<void>(std::as_const(s)[third]);
		fail("must throw");
	}
	catch (NotFoundException& exc)
	{
		assertEqual ("third", messageOf(exc));
	}

	Var var(s);
	assertTrue (var[first] == 1);
	var[third] = 3;
	assertTrue (std::as_const(var)[third] == 3);
	assertEqual (3, var.size());
}


void VarContainerTest::testStructHeterogeneousLookup()
{
	checkHeterogeneousLookup<DynamicStruct>();
	checkHeterogeneousLookup<OrderedDynamicStruct>();

	assertTrue (Var(OrderedDynamicStruct()).isOrdered());
	assertFalse (Var(DynamicStruct()).isOrdered());
	assertTrue ((Var(Struct<int, OrderedMap<int, Var>, OrderedSet<int>>()).isOrdered()));
	assertFalse (Var(Struct<int>()).isOrdered());
}


template <typename S>
void VarContainerTest::checkLookupByConvertibleName()
{
	S s;
	static_cast<void>(s["a"]);
	static_cast<void>(s[std::string("b")]);
	assertEqual (2, s.size());
	// A std::string_view name inserts into a non-const Struct as a string does.
	s[std::string_view("c")] = 3;
	assertEqual (3, s.size());
	assertTrue (s["c"] == 3);
	s[std::string_view("a")] = 1;
	assertEqual (3, s.size());
	assertTrue (s["a"] == 1);

	const S& constStruct = s;
	try
	{
		static_cast<void>(constStruct[std::string_view("e")]);
		fail ("must throw");
	}
	catch (NotFoundException&)
	{
	}
	assertEqual (1, s.erase("c"));
	assertEqual (2, s.size());

	const Var name("c");
	s[name] = 3;
	assertEqual (3, s.size());
	assertTrue (constStruct[name] == 3);
	assertTrue (s.at(name) == 3);
	assertTrue (constStruct.at(name) == 3);
	assertTrue (s.contains(name));
	assertTrue (s.find(name) != s.end());
	assertTrue (constStruct.find(name) != constStruct.end());
	assertEqual (1, s.erase(name));
	assertFalse (s.contains(name));
	assertEqual (2, s.size());
	Var mutableName("a");
	assertTrue (s.contains(mutableName));
	assertEqual (1, s.erase(mutableName));
	assertEqual (1, s.size());
	s[mutableName] = 1;
	try
	{
		static_cast<void>(constStruct[name]);
		fail ("must throw");
	}
	catch (NotFoundException& exc)
	{
		assertEqual ("c", messageOf(exc));
	}

	const ConvertsToString converted("d");
	s[converted] = 4;
	assertEqual (3, s.size());
	assertTrue (constStruct[converted] == 4);
	assertTrue (s.at(converted) == 4);
	assertTrue (constStruct.at(converted) == 4);
	assertTrue (s.contains(converted));
	assertTrue (s.find(converted) != s.end());
	assertTrue (constStruct.find(converted) != constStruct.end());
	assertEqual (1, s.erase(converted));
	assertFalse (s.contains(converted));
}


void VarContainerTest::testIndexOutOfRangeNamesContainer()
{
	const Var vector(std::vector<Var>{1});
	const Var list(std::list<Var>{1});
	const Var deque(std::deque<Var>{1});
	try
	{
		static_cast<void>(vector[1]);
		fail ("must throw");
	}
	catch (RangeException& exc)
	{
		assertEqual ("Vector index out of range", messageOf(exc));
	}
	try
	{
		static_cast<void>(list[1]);
		fail ("must throw");
	}
	catch (RangeException& exc)
	{
		assertEqual ("List index out of range", messageOf(exc));
	}
	try
	{
		static_cast<void>(deque[1]);
		fail ("must throw");
	}
	catch (RangeException& exc)
	{
		assertEqual ("Deque index out of range", messageOf(exc));
	}
}


void VarContainerTest::testStructLookupByConvertibleName()
{
	static_assert(!std::is_convertible_v<Var, std::string_view>);
	checkLookupByConvertibleName<DynamicStruct>();
	checkLookupByConvertibleName<OrderedDynamicStruct>();

	static_assert(std::is_same_v<Struct<int>::LookupKey, const int&>);
	Struct<int> intKeys;
	intKeys[1] = 2;
	assertTrue (intKeys.contains(1));
	assertTrue (intKeys.at(1) == 2);
	assertEqual (1, intKeys.erase(1));
}


template <typename S>
void VarContainerTest::checkConstructionFromPairs()
{
	const S one{{"a", 1}};
	assertEqual (1, one.size());
	assertTrue (one["a"] == 1);
	const S several{{"a", 1}, {"b", 2}};
	assertEqual (2, several.size());
	assertTrue (several["b"] == 2);

	// A pair of string literals is also an iterator range, from which the container could be constructed.
	const S copyInitialized = {{"a", "x"}};
	assertTrue (copyInitialized["a"] == "x");
	const S copyInitializedSeveral = {{"a", "x"}, {"b", "y"}};
	assertEqual (2, copyInitializedSeveral.size());
	const S parenthesized({{"a", "x"}});
	assertTrue (parenthesized["a"] == "x");
	const S parenthesizedSeveral({{"a", "x"}, {"b", "y"}});
	assertEqual (2, parenthesizedSeveral.size());

	const auto sizeOf = [](const S& s) { return s.size(); };
	assertEqual (1, sizeOf({{"a", 1}}));
	assertEqual (2, sizeOf({{"a", 1}, {"b", 2}}));

	const Var var = S{{"a", 1}};
	assertTrue (var["a"] == 1);
	const Var varSeveral = S{{"a", 1}, {"b", 2}};
	assertEqual (2, varSeveral.size());

	const std::string name("a");
	const S mixed{{name, std::string("x")}, {"b", 2.5}, {"c", S{{"x", 1}}}};
	assertTrue (mixed["a"] == "x");
	assertTrue (mixed["b"] == 2.5);
	assertTrue (mixed["c"]["x"] == 1);
	const S nested{{"c", S{{"x", 1}}}};
	assertTrue (nested["c"]["x"] == 1);

	const S duplicate{{"a", 1}, {"a", 2}};
	assertEqual (1, duplicate.size());
	assertTrue (duplicate["a"] == 1);
}


void VarContainerTest::testStructFromNameValuePairs()
{
	checkConstructionFromPairs<DynamicStruct>();
	checkConstructionFromPairs<OrderedDynamicStruct>();

	const OrderedDynamicStruct ordered{{"b", 1}, {"a", 2}};
	assertEqual ("b", ordered.begin()->first);
	const Struct<int> intKeys{{1, "x"}};
	assertTrue (intKeys[1] == "x");
}


template <typename S>
void VarContainerTest::checkInsertMovesValue()
{
	S s;
	CopyCounter::resetCopies();
	s.insert("a", CopyCounter(1));
	Var value(CopyCounter(2));
	s.insert("b", std::move(value));
	S nested;
	nested.insert("c", CopyCounter(3));
	s.insert("nested", std::move(nested));
	assertEqual (0, CopyCounter::copies());
	assertEqual (1, s["a"].template extract<CopyCounter>().value());
	assertEqual (2, s["b"].template extract<CopyCounter>().value());
	assertEqual (3, s["nested"]["c"].template extract<CopyCounter>().value());

	const auto result = s.insert("a", 5);
	assertFalse (result.second);
	assertTrue (result.first->first == "a");
	assertEqual (1, s["a"].template extract<CopyCounter>().value());
}


void VarContainerTest::testStructInsertMovesValue()
{
	checkInsertMovesValue<DynamicStruct>();
	checkInsertMovesValue<OrderedDynamicStruct>();
}


template <typename S>
void VarContainerTest::checkTryEmplaceAndInsertOrAssign()
{
	S s;
	CopyCounter::resetCopies();
	auto result = s.tryEmplace("a", CopyCounter(1));
	assertTrue (result.second);
	assertTrue (result.first->first == "a");
	result = s.tryEmplace("a", CopyCounter(2));
	assertFalse (result.second);
	assertEqual (1, s["a"].template extract<CopyCounter>().value());

	result = s.insertOrAssign("a", CopyCounter(3));
	assertFalse (result.second);
	assertEqual (3, s["a"].template extract<CopyCounter>().value());
	result = s.insertOrAssign("b", CopyCounter(4));
	assertTrue (result.second);
	assertEqual (4, s["b"].template extract<CopyCounter>().value());
	assertEqual (0, CopyCounter::copies());

	const std::string existing("a");
	result = s.tryEmplace(existing, CopyCounter(5));
	assertFalse (result.second);
	assertTrue (result.first->first == "a");
	assertEqual (3, s["a"].template extract<CopyCounter>().value());
	result = s.insertOrAssign(existing, CopyCounter(6));
	assertFalse (result.second);
	assertTrue (result.first->first == "a");
	assertEqual (6, s["a"].template extract<CopyCounter>().value());
	const std::string added("d");
	result = s.tryEmplace(added, CopyCounter(7));
	assertTrue (result.second);
	assertTrue (result.first->first == "d");
	assertEqual ("d", added);
	std::string moved("e");
	result = s.insertOrAssign(std::move(moved), CopyCounter(8));
	assertTrue (result.second);
	assertTrue (result.first->first == "e");
	assertEqual (8, s["e"].template extract<CopyCounter>().value());
	assertEqual (0, CopyCounter::copies());

	const CopyCounter unused(9);
	result = s.tryEmplace(existing, unused);
	assertFalse (result.second);
	std::string existingName("a");
	result = s.tryEmplace(std::move(existingName), unused);
	assertFalse (result.second);
	assertTrue (result.first->first == "a");
	assertEqual (6, s["a"].template extract<CopyCounter>().value());
	assertEqual (0, CopyCounter::copies());
	std::string newName("f");
	result = s.tryEmplace(std::move(newName), CopyCounter(10));
	assertTrue (result.second);
	assertTrue (result.first->first == "f");
	assertEqual (10, s["f"].template extract<CopyCounter>().value());

	std::string name("c");
	s[std::move(name)] = 5;
	assertTrue (s["c"] == 5);
	assertEqual (6, s.size());
}


void VarContainerTest::testStructTryEmplaceAndInsertOrAssign()
{
	checkTryEmplaceAndInsertOrAssign<DynamicStruct>();
	checkTryEmplaceAndInsertOrAssign<OrderedDynamicStruct>();
}


template <typename S>
void VarContainerTest::checkEraseIf()
{
	S s;
	int i = 0;
	for (const char* name: {"f", "e", "d", "c", "b", "a"}) s[name] = i++;
	const auto erased = s.eraseIf([](const typename S::ValueType& member) { return member.second.template extract<int>() % 2 == 1; });
	assertEqual (3, erased);
	assertEqual (3, s.size());
	assertTrue (s.contains("f"));
	assertTrue (s.contains("d"));
	assertTrue (s.contains("b"));
	assertEqual (0, s.eraseIf([](const typename S::ValueType&) { return false; }));
}


void VarContainerTest::testStructEraseIf()
{
	checkEraseIf<DynamicStruct>();
	checkEraseIf<OrderedDynamicStruct>();

	OrderedDynamicStruct ordered;
	for (const char* name: {"z", "y", "x", "w"}) ordered[name] = 0;
	ordered.eraseIf([](const OrderedDynamicStruct::ValueType& member) { return member.first == "y"; });
	std::vector<std::string> names;
	for (const auto& member: ordered) names.push_back(member.first);
	assertTrue ((names == std::vector<std::string>{"z", "x", "w"}));
}


void VarContainerTest::testPairToStringIsConst()
{
	const Pair<std::string> pair("key", 1);
	assertEqual ("{ \"key\": 1 }", pair.toString());
	const Pair<int> intPair(2, "value");
	assertEqual ("{ \"2\": \"value\" }", intPair.toString());
	assertEqual (pair.toString(), Var(pair).convert<std::string>());
}


void VarContainerTest::testStructAndPairCastMessages()
{
	const Var pair(Pair<std::string>("key", 1));
	try
	{
		static_cast<void>(pair.convert<DateTime>());
		fail("must throw");
	}
	catch (BadCastException& exc)
	{
		assertEqual ("Can not convert " + Poco::demangle<Pair<std::string>>() + " to DateTime", messageOf(exc));
	}

	const Var ds(DynamicStruct{});
	try
	{
		static_cast<void>(ds.convert<Timestamp>());
		fail("must throw");
	}
	catch (BadCastException& exc)
	{
		assertEqual ("Can not convert " + Poco::demangle<DynamicStruct>() + " to Timestamp", messageOf(exc));
	}
}


void VarContainerTest::testIteratorMoveByLowestDifference()
{
	Var array = std::vector<Var>{1, 2};
	VarIterator it = array.begin();
	constexpr auto LOWEST = std::numeric_limits<VarIterator::difference_type>::min();
	assertTrue (throws<RangeException>([&it] { return it -= LOWEST; }));
	assertTrue (throws<RangeException>([&it] { return it - LOWEST; }));
	assertTrue (it == array.begin());
}


void VarContainerTest::testStructKeyAndValueViews()
{
	DynamicStruct sorted;
	sorted.insert("b", 2);
	sorted.insert("a", 1);
	assertTrue (std::ranges::equal(std::views::keys(sorted), std::vector<std::string>{"a", "b"}));
	assertTrue (std::ranges::equal(std::views::values(sorted), std::vector<Var>{1, 2}));
	const DynamicStruct& constSorted = sorted;
	assertTrue (std::ranges::equal(std::views::keys(constSorted), std::vector<std::string>{"a", "b"}));

	OrderedDynamicStruct ordered;
	ordered.insert("b", 2);
	ordered.insert("a", 1);
	assertTrue (std::ranges::equal(std::views::keys(ordered), std::vector<std::string>{"b", "a"}));
	assertTrue (std::ranges::equal(std::views::values(ordered), std::vector<Var>{2, 1}));
	const OrderedDynamicStruct& constOrdered = ordered;
	assertTrue (std::ranges::equal(std::views::values(constOrdered), std::vector<Var>{2, 1}));
}


template <typename C>
void VarContainerTest::checkSequenceIterator()
{
	Var sequence = C{1, 2, 3};
	VarIterator it = sequence.begin();
	assertTrue (*it == 1);
	assertTrue (it[2] == 3);
	*it = 10;
	assertTrue (sequence[0] == 10);
	sequence[1] = "text";
	++it;
	assertTrue (*it == "text");
	it += 2;
	assertTrue (it == sequence.end());
	assertTrue (throws<InvalidAccessException>([&it] { return *it; }));
	try
	{
		++it;
		fail("must throw");
	}
	catch (RangeException& exc)
	{
		assertEqual ("End of iterator reached.", messageOf(exc));
	}
	assertTrue (it == sequence.end());
	--it;
	assertTrue (*it == 3);

	const Var& constSequence = sequence;
	ConstVarIterator constIt = constSequence.begin();
	try
	{
		--constIt;
		fail("must throw");
	}
	catch (RangeException& exc)
	{
		assertEqual ("Beginning of iterator reached.", messageOf(exc));
	}
	assertTrue (constIt == constSequence.begin());
	assertEqual (10, constIt->convert<int>());
	assertTrue (std::ranges::find(constSequence, Var(3)) == constSequence.end() - 1);
	assertEqual (3, constSequence.end() - constSequence.begin());
	std::string joined;
	for (const Var& element: constSequence) joined += element.convert<std::string>();
	assertEqual ("10text3", joined);
}


void VarContainerTest::testSequenceIteratorAccessesElementsInPlace()
{
	checkSequenceIterator<std::vector<Var>>();
	checkSequenceIterator<std::deque<Var>>();
	checkSequenceIterator<std::list<Var>>();
}


void VarContainerTest::testIteratorWithoutElementsOfVarThrows()
{
	VarIterator unset;
	assertTrue (throws<InvalidAccessException>([&unset] { return *unset; }));
	assertTrue (throws<InvalidAccessException>([&unset] { return ++unset; }));

	Var numbers = std::vector<int>{1, 2};
	VarIterator it = numbers.begin();
	assertTrue (throws<InvalidAccessException>([&it] { return *it; }));
	++it;
	assertTrue (++it == numbers.end());
}


void VarContainerTest::testIndexWithVarKey()
{
	DynamicStruct members;
	members.insert("a", 1);
	Var record(members);
	assertTrue (record[Var("a")] == 1);
	assertTrue (std::as_const(record)[Var(std::string("a"))] == 1);
	record[Var("b")] = 2;
	assertTrue (record["b"] == 2);
	assertTrue (throws<NotFoundException>([&record] { return std::as_const(record)[Var("c")]; }));

	Var numbers = std::vector<Var>{10, 20};
	assertTrue (numbers[Var(1)] == 20);
	assertTrue (std::as_const(numbers)[Var(static_cast<Poco::UInt8>(0))] == 10);

	assertTrue (throws<InvalidArgumentException>([&record] { return record[Var(1.5)]; }));
	assertTrue (throws<InvalidArgumentException>([&numbers] { return std::as_const(numbers)[Var()]; }));
	// A char is an integer, but not an index.
	assertTrue (throws<InvalidArgumentException>([&numbers] { return numbers[Var(static_cast<char>(1))]; }));
	assertTrue (throws<InvalidArgumentException>(
		[&numbers] { return std::as_const(numbers)[Var(static_cast<char>(1))]; }));
}


void VarContainerTest::testContainerAssignment()
{
	const std::string text(100, 'x');

	DynamicStruct members;
	members["a"] = 1;
	members["text"] = text;
	Var structVar = members;
	DynamicStruct changed = structVar.extract<DynamicStruct>();
	changed["n"] = 2;
	structVar = changed;
	assertTrue (structVar.size() == 3);
	assertTrue (structVar["a"] == 1);
	assertTrue (structVar["n"] == 2);
	assertTrue (structVar["text"].extract<std::string>() == text);
	const Var structSource = members;
	structVar = structSource;
	assertTrue (structVar.size() == 2);
	assertFalse (structVar.extract<DynamicStruct>().contains("n"));
	assertTrue (structVar["text"].extract<std::string>() == text);

	OrderedDynamicStruct orderedMembers;
	orderedMembers["z"] = 1;
	orderedMembers["a"] = "text";
	Var orderedVar = orderedMembers;
	OrderedDynamicStruct orderedChanged = orderedVar.extract<OrderedDynamicStruct>();
	orderedChanged["m"] = 2;
	orderedVar = orderedChanged;
	assertTrue (orderedVar.toString() == R"({ "z": 1, "a": "text", "m": 2 })");
	const Var orderedSource = orderedMembers;
	orderedVar = orderedSource;
	assertTrue (orderedVar.toString() == R"({ "z": 1, "a": "text" })");

	Var vectorVar = std::vector<Var>{1, text};
	std::vector<Var> vector = vectorVar.extract<std::vector<Var>>();
	vector.emplace_back(3);
	vectorVar = vector;
	assertTrue (vectorVar.size() == 3);
	assertTrue (vectorVar[1].extract<std::string>() == text);
	assertTrue (vectorVar[2] == 3);
	const Var vectorSource = std::vector<Var>{4};
	vectorVar = vectorSource;
	assertTrue (vectorVar.size() == 1);
	assertTrue (vectorVar[0] == 4);

	Var listVar = std::list<Var>{1, text};
	std::list<Var> list = listVar.extract<std::list<Var>>();
	list.emplace_back(3);
	listVar = list;
	assertTrue (listVar.size() == 3);
	assertTrue (listVar[1].extract<std::string>() == text);
	assertTrue (listVar[2] == 3);
	const Var listSource = std::list<Var>{4};
	listVar = listSource;
	assertTrue (listVar.size() == 1);
	assertTrue (listVar[0] == 4);

	Var dequeVar = std::deque<Var>{1, text};
	std::deque<Var> deque = dequeVar.extract<std::deque<Var>>();
	deque.emplace_back(3);
	dequeVar = deque;
	assertTrue (dequeVar.size() == 3);
	assertTrue (dequeVar[1].extract<std::string>() == text);
	assertTrue (dequeVar[2] == 3);
	const Var dequeSource = std::deque<Var>{4};
	dequeVar = dequeSource;
	assertTrue (dequeVar.size() == 1);
	assertTrue (dequeVar[0] == 4);

	Var pairVar = Pair<std::string>("key", 1);
	const Var pairSource = Pair<std::string>("other", text);
	pairVar = pairSource;
	assertTrue (pairVar.extract<Pair<std::string>>().first() == "other");
	assertTrue (pairVar.extract<Pair<std::string>>().second().extract<std::string>() == text);
}


void VarContainerTest::testStringIsNotIterable()
{
	Var text("abc");
	assertTrue (text.size() == 3);
	try
	{
		for ([[maybe_unused]] const Var& element: text) {}
		fail ("must throw");
	}
	catch (InvalidAccessException& exc)
	{
		assertEqual ("Not a container.", messageOf(exc));
	}
	assertTrue (throws<InvalidAccessException>([&text] { return text.end(); }));
	const Var constText(text);
	assertTrue (throws<InvalidAccessException>([&constText] { return constText.begin(); }));
	assertTrue (throws<InvalidAccessException>([&constText] { return constText.end(); }));
	const Var utf16Text(UTF16String(2, 'x'));
	assertTrue (throws<InvalidAccessException>([&utf16Text] { return utf16Text.begin(); }));
	assertTrue (throws<InvalidAccessException>([&utf16Text] { return utf16Text.end(); }));

	const Var number(1);
	std::size_t count = 0;
	for (const Var& element: number) count += (element == 1) ? 1 : 0;
	assertEqual (1, count);
}


void VarContainerTest::testIntStructKeyOutOfRange()
{
	Var intKeys = Struct<int>();
	intKeys[7] = "seven";
	assertTrue (throws<RangeException>([&intKeys] { return intKeys[3000000000u]; }));
	assertTrue (throws<RangeException>(
		[&intKeys] { return std::as_const(intKeys)[static_cast<Poco::UInt64>(1) << 40]; }));
	assertTrue (throws<RangeException>([&intKeys] { return intKeys[Var(static_cast<Poco::UInt64>(3000000000u))]; }));
	assertEqual (1, intKeys.size());
	assertTrue (intKeys[7] == "seven");

	Var orderedIntKeys = Struct<int, OrderedMap<int, Var>, OrderedSet<int>>();
	assertTrue (throws<RangeException>([&orderedIntKeys] { return orderedIntKeys[3000000000u]; }));
	assertEqual (0, orderedIntKeys.size());
}


void VarContainerTest::testStructFromMovedData()
{
	const std::string text(100, 'x');
	DynamicStruct::Data data;
	data["text"] = text;
	const char* pText = data["text"].extract<std::string>().data();
	const DynamicStruct moved(std::move(data));
	assertTrue (moved["text"].extract<std::string>().data() == pText);

	OrderedDynamicStruct::Data orderedData;
	orderedData["text"] = text;
	const char* pOrderedText = orderedData["text"].extract<std::string>().data();
	const OrderedDynamicStruct orderedMoved(std::move(orderedData));
	assertTrue (orderedMoved["text"].extract<std::string>().data() == pOrderedText);
}


void VarContainerTest::setUp()
{
}


void VarContainerTest::tearDown()
{
}


CppUnit::Test* VarContainerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("VarContainerTest");

	CppUnit_addTest(pSuite, VarContainerTest, testIsStruct);
	CppUnit_addTest(pSuite, VarContainerTest, testIsArray);
	CppUnit_addTest(pSuite, VarContainerTest, testArrayIdxOperator);
	CppUnit_addTest(pSuite, VarContainerTest, testDynamicPair);
	CppUnit_addTest(pSuite, VarContainerTest, testDynamicStructBasics);
	CppUnit_addTest(pSuite, VarContainerTest, testOrderedDynamicStructBasics);
	CppUnit_addTest(pSuite, VarContainerTest, testDynamicStructEmptyString);
	CppUnit_addTest(pSuite, VarContainerTest, testDynamicStructNoEscapeString);
	CppUnit_addTest(pSuite, VarContainerTest, testDynamicStructString);
	CppUnit_addTest(pSuite, VarContainerTest, testOrderedDynamicStructString);
	CppUnit_addTest(pSuite, VarContainerTest, testDynamicStructInt);
	CppUnit_addTest(pSuite, VarContainerTest, testOrderedDynamicStructInt);
	CppUnit_addTest(pSuite, VarContainerTest, testIterator);
	CppUnit_addTest(pSuite, VarContainerTest, testIteratorSwap);
	CppUnit_addTest(pSuite, VarContainerTest, testConstElementAccessDoesNotInsert);
	CppUnit_addTest(pSuite, VarContainerTest, testConstElementAccessFromThreads);
	CppUnit_addTest(pSuite, VarContainerTest, testStructIterationYieldsMembersInKeyOrder);
	CppUnit_addTest(pSuite, VarContainerTest, testIteratorArithmeticAtEnd);
	CppUnit_addTest(pSuite, VarContainerTest, testListIteratorMovesInBothDirections);
	CppUnit_addTest(pSuite, VarContainerTest, testIteratorIsRandomAccessRange);
	CppUnit_addTest(pSuite, VarContainerTest, testElementAccessOnNonContainerThrows);
	CppUnit_addTest(pSuite, VarContainerTest, testPairElementAccessByName);
	CppUnit_addTest(pSuite, VarContainerTest, testStructValueTypeIsContainerValueType);
	CppUnit_addTest(pSuite, VarContainerTest, testStructEraseReturnsNextIterator);
	CppUnit_addTest(pSuite, VarContainerTest, testIntStructLookupNamesKey);
	CppUnit_addTest(pSuite, VarContainerTest, testStructAtThrowsNamingKey);
	CppUnit_addTest(pSuite, VarContainerTest, testStructWithoutTransparentLookupInVar);
	CppUnit_addTest(pSuite, VarContainerTest, testStructHeterogeneousLookup);
	CppUnit_addTest(pSuite, VarContainerTest, testStructLookupByConvertibleName);
	CppUnit_addTest(pSuite, VarContainerTest, testIndexOutOfRangeNamesContainer);
	CppUnit_addTest(pSuite, VarContainerTest, testStructFromNameValuePairs);
	CppUnit_addTest(pSuite, VarContainerTest, testStructInsertMovesValue);
	CppUnit_addTest(pSuite, VarContainerTest, testStructTryEmplaceAndInsertOrAssign);
	CppUnit_addTest(pSuite, VarContainerTest, testStructEraseIf);
	CppUnit_addTest(pSuite, VarContainerTest, testPairToStringIsConst);
	CppUnit_addTest(pSuite, VarContainerTest, testStructAndPairCastMessages);
	CppUnit_addTest(pSuite, VarContainerTest, testIteratorMoveByLowestDifference);
	CppUnit_addTest(pSuite, VarContainerTest, testStructKeyAndValueViews);
	CppUnit_addTest(pSuite, VarContainerTest, testSequenceIteratorAccessesElementsInPlace);
	CppUnit_addTest(pSuite, VarContainerTest, testIteratorWithoutElementsOfVarThrows);
	CppUnit_addTest(pSuite, VarContainerTest, testIndexWithVarKey);
	CppUnit_addTest(pSuite, VarContainerTest, testContainerAssignment);
	CppUnit_addTest(pSuite, VarContainerTest, testStringIsNotIterable);
	CppUnit_addTest(pSuite, VarContainerTest, testIntStructKeyOutOfRange);
	CppUnit_addTest(pSuite, VarContainerTest, testStructFromMovedData);

	return pSuite;
}
