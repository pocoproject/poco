//
// VarBench.cpp
//
// Benchmarks for Poco::Dynamic::Var
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include <benchmark/benchmark.h>
#include "Poco/Any.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>


using Poco::Any;
using Poco::Dynamic::Var;
using Poco::DynamicStruct;
using Poco::OrderedDynamicStruct;
using Poco::Timestamp;
using Poco::UUID;


namespace {


constexpr std::size_t ARRAY_SIZE = 1000;
constexpr std::size_t LIST_SIZE = 100;
constexpr std::size_t STRUCT_SIZE = 20;
constexpr std::size_t ERASED_MEMBERS_FIRST = 5;
constexpr std::size_t ERASED_MEMBERS_END = 15;
constexpr std::size_t SORT_SIZE = 1000;

// The loop counter is unsigned, so that it wraps; these masks keep its values within int.
constexpr std::uint32_t INT_MASK = 0x7fffffff;
constexpr std::uint32_t ADD_MASK = 0xffff;
constexpr std::uint32_t COMPARE_MASK = 0xf;


// fits into the small string buffer of std::string
[[nodiscard]] const std::string& shortText()
{
	static const std::string text("short");
	return text;
}


// needs a heap allocation in std::string
[[nodiscard]] const std::string& longText()
{
	static const std::string text(100, 'x');
	return text;
}


[[nodiscard]] std::vector<std::string> makeNames(const std::string& prefix, std::size_t first)
{
	std::vector<std::string> result;
	for (std::size_t i = 0; i < STRUCT_SIZE; ++i)
		result.push_back(prefix + std::to_string(first + i));
	return result;
}


[[nodiscard]] const std::vector<std::string>& memberNames()
{
	static const std::vector<std::string> names = makeNames("member", 0);
	return names;
}


// longer than the small string buffer of std::string
[[nodiscard]] const std::vector<std::string>& longMemberNames()
{
	static const std::vector<std::string> names = makeNames("a-rather-long-member-name-", 10);
	return names;
}


// members named by memberNames() with short string values
template <typename S>
[[nodiscard]] S makeLookupStruct()
{
	S result;
	for (const std::string& name: memberNames())
		result.insert(name, "value of " + name);
	return result;
}


// members named by memberNames() with long string values
[[nodiscard]] DynamicStruct makeLongStringStruct()
{
	DynamicStruct result;
	for (const std::string& name: memberNames())
		result.insert(name, longText());
	return result;
}


[[nodiscard]] Var makeInt()
{
	return 42;
}


[[nodiscard]] Var makeUInt64()
{
	return static_cast<Poco::UInt64>(42);
}


[[nodiscard]] Var makeDouble()
{
	return 1234.5;
}


[[nodiscard]] Var makeNumericString()
{
	return std::string("12345");
}


[[nodiscard]] Var makeShortString()
{
	return shortText();
}


[[nodiscard]] Var makeLongString()
{
	return longText();
}


[[nodiscard]] Var makeStruct()
{
	return makeLookupStruct<DynamicStruct>();
}


[[nodiscard]] Var makeUUID()
{
	return UUID::dns();
}


[[nodiscard]] Var makeIntArray()
{
	std::vector<Var> result;
	for (std::size_t i = 0; i < ARRAY_SIZE; ++i)
		result.emplace_back(static_cast<int>(i));
	return result;
}


// a JSON object of about 2 KB: nested objects, an array of objects, and arrays of numbers and strings
[[nodiscard]] Var makeDocument()
{
	constexpr int ITEM_COUNT = 12;
	constexpr int VALUE_COUNT = 20;

	DynamicStruct geo;
	geo.insert("lat", 51.5);
	geo.insert("lon", -0.12);
	DynamicStruct address;
	address.insert("street", std::string("1 Main Street"));
	address.insert("city", std::string("London"));
	address.insert("zip", std::string("12345"));
	address.insert("geo", std::move(geo));
	DynamicStruct owner;
	owner.insert("first", std::string("Ada"));
	owner.insert("last", std::string("Lovelace"));
	owner.insert("address", std::move(address));

	std::vector<Var> items;
	for (int i = 0; i < ITEM_COUNT; ++i)
	{
		DynamicStruct item;
		item.insert("sku", "A" + std::to_string(1000 + i));
		item.insert("qty", i);
		item.insert("price", 2.5 * i);
		item.insert("label", "item number " + std::to_string(i));
		items.emplace_back(std::move(item));
	}
	std::vector<Var> tags;
	std::vector<Var> numbers;
	std::vector<Var> ratios;
	for (int i = 0; i < VALUE_COUNT; ++i)
	{
		tags.emplace_back("tag" + std::to_string(i));
		numbers.emplace_back(100 * (i + 1));
		ratios.emplace_back(1.25 * i);
	}

	DynamicStruct document;
	document.insert("id", 12345);
	document.insert("name", std::string("sample object"));
	document.insert("active", true);
	document.insert("ratio", 0.75);
	document.insert("none", Var());
	document.insert("owner", std::move(owner));
	document.insert("items", std::move(items));
	document.insert("tags", std::move(tags));
	document.insert("numbers", std::move(numbers));
	document.insert("ratios", std::move(ratios));
	return document;
}


[[nodiscard]] const std::string& jsonText()
{
	static const std::string text = Var::toString(makeDocument());
	return text;
}


// integers, floating-point numbers, unsigned integers and strings in no order
[[nodiscard]] std::vector<Var> makeMixedValues()
{
	std::vector<Var> result;
	for (std::size_t i = 0; i < SORT_SIZE; ++i)
	{
		const int key = static_cast<int>((i * 7919) % SORT_SIZE);
		switch (i % 4)
		{
		case 0:
			result.emplace_back(key);
			break;
		case 1:
			result.emplace_back(key + 0.5);
			break;
		case 2:
			result.emplace_back(static_cast<Poco::UInt64>(key));
			break;
		default:
			result.emplace_back("value " + std::to_string(key));
			break;
		}
	}
	return result;
}


void setItemsProcessed(benchmark::State& state, std::size_t itemsPerIteration)
{
	state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(itemsPerIteration));
}


using MakeVar = Var (*)();


//
// Construction and assignment
//


void BM_Var_EmptyVar(benchmark::State& state)
{
	for (auto _ : state)
	{
		Var value;
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK(BM_Var_EmptyVar);


void BM_Var_VarInt(benchmark::State& state)
{
	std::uint32_t counter = 0;
	for (auto _ : state)
	{
		Var value(static_cast<int>(counter++ & INT_MASK));
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK(BM_Var_VarInt);


void BM_Var_AssignInt(benchmark::State& state)
{
	std::uint32_t counter = 0;
	Var value;
	for (auto _ : state)
	{
		value = static_cast<int>(counter++ & INT_MASK);
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK(BM_Var_AssignInt);


void BM_Var_AssignDoubleOverString(benchmark::State& state)
{
	for (auto _ : state)
	{
		Var value(shortText());
		benchmark::DoNotOptimize(value);
		value = 1.5;
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK(BM_Var_AssignDoubleOverString);


void BM_Var_VarString(benchmark::State& state, const std::string& (*text)())
{
	const std::string& source = text();
	for (auto _ : state)
	{
		Var value(source);
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK_CAPTURE(BM_Var_VarString, ShortString, shortText);
BENCHMARK_CAPTURE(BM_Var_VarString, LongString, longText);


void BM_Var_VarLongStringRvalue(benchmark::State& state)
{
	for (auto _ : state)
	{
		std::string text(longText());
		Var value(std::move(text));
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK(BM_Var_VarLongStringRvalue);


void BM_Var_VarConstChar(benchmark::State& state, const std::string& (*text)())
{
	const char* pText = text().c_str();
	for (auto _ : state)
	{
		Var value(pText);
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK_CAPTURE(BM_Var_VarConstChar, ShortString, shortText);
BENCHMARK_CAPTURE(BM_Var_VarConstChar, LongString, longText);


void BM_Var_VarStringView(benchmark::State& state, const std::string& (*text)())
{
	const std::string_view view(text());
	for (auto _ : state)
	{
		Var value(view);
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK_CAPTURE(BM_Var_VarStringView, ShortString, shortText);
BENCHMARK_CAPTURE(BM_Var_VarStringView, LongString, longText);


void BM_Var_AssignString(benchmark::State& state, const std::string& (*text)())
{
	const std::string& source = text();
	Var value;
	for (auto _ : state)
	{
		value = source;
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK_CAPTURE(BM_Var_AssignString, ShortString, shortText);
BENCHMARK_CAPTURE(BM_Var_AssignString, LongString, longText);


//
// Copy, move and swap
//


void BM_Var_CopyConstruct(benchmark::State& state, MakeVar make)
{
	Var source = make();
	benchmark::DoNotOptimize(source);
	for (auto _ : state)
	{
		Var copy(source);
		benchmark::DoNotOptimize(copy);
	}
}
BENCHMARK_CAPTURE(BM_Var_CopyConstruct, Int, makeInt);
BENCHMARK_CAPTURE(BM_Var_CopyConstruct, ShortString, makeShortString);
BENCHMARK_CAPTURE(BM_Var_CopyConstruct, LongString, makeLongString);
BENCHMARK_CAPTURE(BM_Var_CopyConstruct, Struct, makeStruct);
BENCHMARK_CAPTURE(BM_Var_CopyConstruct, UUID, makeUUID);


void BM_Var_MoveLongString(benchmark::State& state)
{
	for (auto _ : state)
	{
		Var source(longText());
		Var target(std::move(source));
		benchmark::DoNotOptimize(target);
	}
}
BENCHMARK(BM_Var_MoveLongString);


void BM_Var_CopyAssign(benchmark::State& state, MakeVar make)
{
	Var source = make();
	benchmark::DoNotOptimize(source);
	Var target;
	for (auto _ : state)
	{
		target = source;
		benchmark::DoNotOptimize(target);
	}
}
BENCHMARK_CAPTURE(BM_Var_CopyAssign, Int, makeInt);
BENCHMARK_CAPTURE(BM_Var_CopyAssign, ShortString, makeShortString);
BENCHMARK_CAPTURE(BM_Var_CopyAssign, LongString, makeLongString);
BENCHMARK_CAPTURE(BM_Var_CopyAssign, Struct, makeStruct);
BENCHMARK_CAPTURE(BM_Var_CopyAssign, UUID, makeUUID);


// two moves per iteration, so that the value returns to its first Var
void BM_Var_MoveAssign(benchmark::State& state, MakeVar make)
{
	Var first = make();
	Var second;
	for (auto _ : state)
	{
		second = std::move(first);
		first = std::move(second);
		benchmark::DoNotOptimize(first);
	}
	setItemsProcessed(state, 2);
}
BENCHMARK_CAPTURE(BM_Var_MoveAssign, Int, makeInt);
BENCHMARK_CAPTURE(BM_Var_MoveAssign, ShortString, makeShortString);
BENCHMARK_CAPTURE(BM_Var_MoveAssign, LongString, makeLongString);
BENCHMARK_CAPTURE(BM_Var_MoveAssign, Struct, makeStruct);
BENCHMARK_CAPTURE(BM_Var_MoveAssign, UUID, makeUUID);


void BM_Var_TimestampCopy(benchmark::State& state)
{
	const Timestamp timestamp;
	for (auto _ : state)
	{
		Var value(timestamp);
		Var copy(value);
		benchmark::DoNotOptimize(copy);
	}
}
BENCHMARK(BM_Var_TimestampCopy);


void BM_Var_UUIDCopy(benchmark::State& state)
{
	const UUID id;
	for (auto _ : state)
	{
		Var value(id);
		Var copy(value);
		benchmark::DoNotOptimize(copy);
	}
}
BENCHMARK(BM_Var_UUIDCopy);


void BM_Var_Swap(benchmark::State& state, MakeVar make)
{
	Var first = make();
	Var second = make();
	for (auto _ : state)
	{
		first.swap(second);
		benchmark::DoNotOptimize(first);
	}
}
BENCHMARK_CAPTURE(BM_Var_Swap, Int, makeInt);
BENCHMARK_CAPTURE(BM_Var_Swap, LongString, makeLongString);


//
// std::vector<Var>
//


template <typename T>
void BM_Var_VectorPushBack(benchmark::State& state, const T& element)
{
	for (auto _ : state)
	{
		std::vector<Var> elements;
		for (std::size_t i = 0; i < ARRAY_SIZE; ++i)
			elements.push_back(Var(element));
		benchmark::DoNotOptimize(elements);
	}
	setItemsProcessed(state, ARRAY_SIZE);
}
BENCHMARK_CAPTURE(BM_Var_VectorPushBack, LongString, longText());
BENCHMARK_CAPTURE(BM_Var_VectorPushBack, UUID, UUID::dns());


void BM_Var_VectorPushBackInt(benchmark::State& state)
{
	for (auto _ : state)
	{
		std::vector<Var> elements;
		for (std::size_t i = 0; i < ARRAY_SIZE; ++i)
			elements.push_back(Var(static_cast<int>(i)));
		benchmark::DoNotOptimize(elements);
	}
	setItemsProcessed(state, ARRAY_SIZE);
}
BENCHMARK(BM_Var_VectorPushBackInt);


void BM_Var_VectorReverseLongString(benchmark::State& state)
{
	std::vector<Var> elements(ARRAY_SIZE, Var(longText()));
	for (auto _ : state)
	{
		std::ranges::reverse(elements);
		benchmark::DoNotOptimize(elements);
	}
	setItemsProcessed(state, ARRAY_SIZE);
}
BENCHMARK(BM_Var_VectorReverseLongString);


// the time includes building the vector, which each iteration empties
void BM_Var_VectorEraseFrontLongString(benchmark::State& state)
{
	for (auto _ : state)
	{
		std::vector<Var> elements(ARRAY_SIZE, Var(longText()));
		while (!elements.empty())
			elements.erase(elements.begin());
		benchmark::DoNotOptimize(elements);
	}
	setItemsProcessed(state, ARRAY_SIZE);
}
BENCHMARK(BM_Var_VectorEraseFrontLongString);


//
// Poco::Any, for comparison
//


void BM_Var_EmptyAny(benchmark::State& state)
{
	for (auto _ : state)
	{
		Any value;
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK(BM_Var_EmptyAny);


void BM_Var_AssignAnyInt(benchmark::State& state)
{
	Any source(42);
	benchmark::DoNotOptimize(source);
	Any target;
	for (auto _ : state)
	{
		target = source;
		benchmark::DoNotOptimize(target);
	}
}
BENCHMARK(BM_Var_AssignAnyInt);


void BM_Var_AnyLongStringMove(benchmark::State& state)
{
	for (auto _ : state)
	{
		Any source(longText());
		Any target(std::move(source));
		benchmark::DoNotOptimize(target);
	}
}
BENCHMARK(BM_Var_AnyLongStringMove);


//
// Struct
//


template <typename S>
void BM_Var_StructBuild(benchmark::State& state)
{
	for (auto _ : state)
	{
		S members;
		for (std::size_t i = 0; i < STRUCT_SIZE; ++i)
			members.insert("member" + std::to_string(i), Var(longText()));
		benchmark::DoNotOptimize(members);
	}
	setItemsProcessed(state, STRUCT_SIZE);
}
BENCHMARK_TEMPLATE(BM_Var_StructBuild, DynamicStruct);
BENCHMARK_TEMPLATE(BM_Var_StructBuild, OrderedDynamicStruct);


// the time includes the copy of the struct that is moved into the Var
void BM_Var_VarFromStructRvalue(benchmark::State& state)
{
	const DynamicStruct prototype = makeLongStringStruct();
	for (auto _ : state)
	{
		DynamicStruct members(prototype);
		Var value(std::move(members));
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK(BM_Var_VarFromStructRvalue);


// the time includes the copy of the struct that is moved into its parent
void BM_Var_NestedStructAssign(benchmark::State& state)
{
	const DynamicStruct child = makeLongStringStruct();
	for (auto _ : state)
	{
		DynamicStruct parent;
		DynamicStruct members(child);
		parent["child"] = std::move(members);
		benchmark::DoNotOptimize(parent);
	}
}
BENCHMARK(BM_Var_NestedStructAssign);


void BM_Var_ReturnVarStruct(benchmark::State& state)
{
	const DynamicStruct prototype = makeLongStringStruct();
	const auto make = [&prototype]()
	{
		Var value(prototype);
		return value;
	};
	for (auto _ : state)
	{
		std::vector<Var> values;
		values.push_back(make());
		benchmark::DoNotOptimize(values);
	}
}
BENCHMARK(BM_Var_ReturnVarStruct);


template <typename S>
void BM_Var_StructLookupExtract(benchmark::State& state)
{
	const std::vector<std::string>& names = memberNames();
	S members = makeLookupStruct<S>();
	for (auto _ : state)
	{
		std::size_t length = 0;
		for (const std::string& name: names)
			length += members[name].template extract<std::string>().size();
		benchmark::DoNotOptimize(length);
	}
	setItemsProcessed(state, STRUCT_SIZE);
}
BENCHMARK_TEMPLATE(BM_Var_StructLookupExtract, DynamicStruct);
BENCHMARK_TEMPLATE(BM_Var_StructLookupExtract, OrderedDynamicStruct);


void BM_Var_StructLookupConvert(benchmark::State& state)
{
	const std::vector<std::string>& names = memberNames();
	DynamicStruct members = makeLookupStruct<DynamicStruct>();
	for (auto _ : state)
	{
		std::size_t length = 0;
		for (const std::string& name: names)
			length += members[name].convert<std::string>().size();
		benchmark::DoNotOptimize(length);
	}
	setItemsProcessed(state, STRUCT_SIZE);
}
BENCHMARK(BM_Var_StructLookupConvert);


// looks up by const char*, which the const operator [] takes without building a std::string
void BM_Var_StructLookupLiteralConst(benchmark::State& state)
{
	const std::vector<std::string>& names = longMemberNames();
	DynamicStruct members;
	for (const std::string& name: names)
		members.insert(name, name);
	const DynamicStruct& constMembers = members;
	std::vector<const char*> keys;
	for (const std::string& name: names)
		keys.push_back(name.c_str());
	for (auto _ : state)
	{
		std::size_t length = 0;
		for (const char* pKey: keys)
			length += constMembers[pKey].extract<std::string>().size();
		benchmark::DoNotOptimize(length);
	}
	setItemsProcessed(state, STRUCT_SIZE);
}
BENCHMARK(BM_Var_StructLookupLiteralConst);


// the time includes building the struct, from which each iteration erases
void BM_Var_OrderedStructEraseMiddle(benchmark::State& state)
{
	const std::vector<std::string>& names = memberNames();
	for (auto _ : state)
	{
		OrderedDynamicStruct members;
		for (const std::string& name: names)
			members.insert(name, 1);
		for (std::size_t i = ERASED_MEMBERS_FIRST; i < ERASED_MEMBERS_END; ++i)
			members.erase(names[i]);
		benchmark::DoNotOptimize(members);
	}
	setItemsProcessed(state, ERASED_MEMBERS_END - ERASED_MEMBERS_FIRST);
}
BENCHMARK(BM_Var_OrderedStructEraseMiddle);


//
// Element access
//


void BM_Var_VarVectorIndex(benchmark::State& state)
{
	Var array = makeIntArray();
	for (auto _ : state)
	{
		int sum = 0;
		for (std::size_t i = 0; i < ARRAY_SIZE; ++i)
			sum += array[i].extract<int>();
		benchmark::DoNotOptimize(sum);
	}
	setItemsProcessed(state, ARRAY_SIZE);
}
BENCHMARK(BM_Var_VarVectorIndex);


void BM_Var_VarVectorIndexConst(benchmark::State& state)
{
	const Var array = makeIntArray();
	for (auto _ : state)
	{
		int sum = 0;
		for (std::size_t i = 0; i < ARRAY_SIZE; ++i)
			sum += array[i].extract<int>();
		benchmark::DoNotOptimize(sum);
	}
	setItemsProcessed(state, ARRAY_SIZE);
}
BENCHMARK(BM_Var_VarVectorIndexConst);


void BM_Var_VarStructLookup(benchmark::State& state)
{
	const std::vector<std::string>& names = memberNames();
	Var members = makeStruct();
	for (auto _ : state)
	{
		std::size_t length = 0;
		for (const std::string& name: names)
			length += members[name].extract<std::string>().size();
		benchmark::DoNotOptimize(length);
	}
	setItemsProcessed(state, STRUCT_SIZE);
}
BENCHMARK(BM_Var_VarStructLookup);


void BM_Var_VarStructLookupConst(benchmark::State& state)
{
	const std::vector<std::string>& names = memberNames();
	const Var members = makeStruct();
	for (auto _ : state)
	{
		std::size_t length = 0;
		for (const std::string& name: names)
			length += members[name].extract<std::string>().size();
		benchmark::DoNotOptimize(length);
	}
	setItemsProcessed(state, STRUCT_SIZE);
}
BENCHMARK(BM_Var_VarStructLookupConst);


void BM_Var_VarStructLookupLongKey(benchmark::State& state)
{
	const std::vector<std::string>& names = longMemberNames();
	DynamicStruct elements;
	for (const std::string& name: names)
		elements.insert(name, name);
	Var members(std::move(elements));
	for (auto _ : state)
	{
		std::size_t length = 0;
		for (const std::string& name: names)
			length += members[name].extract<std::string>().size();
		benchmark::DoNotOptimize(length);
	}
	setItemsProcessed(state, STRUCT_SIZE);
}
BENCHMARK(BM_Var_VarStructLookupLongKey);


//
// Iteration
//


void BM_Var_VectorIterate(benchmark::State& state)
{
	Var array = makeIntArray();
	for (auto _ : state)
	{
		int sum = 0;
		for (auto it = array.begin(); it != array.end(); ++it)
			sum += it->convert<int>();
		benchmark::DoNotOptimize(sum);
	}
	setItemsProcessed(state, ARRAY_SIZE);
}
BENCHMARK(BM_Var_VectorIterate);


void BM_Var_VarVectorRangeFor(benchmark::State& state)
{
	Var array = makeIntArray();
	for (auto _ : state)
	{
		int sum = 0;
		for (const Var& element: array)
			sum += element.extract<int>();
		benchmark::DoNotOptimize(sum);
	}
	setItemsProcessed(state, ARRAY_SIZE);
}
BENCHMARK(BM_Var_VarVectorRangeFor);


void BM_Var_VarListIterate(benchmark::State& state)
{
	std::list<Var> elements;
	for (std::size_t i = 0; i < LIST_SIZE; ++i)
		elements.emplace_back(static_cast<int>(i));
	Var list(std::move(elements));
	for (auto _ : state)
	{
		int sum = 0;
		for (auto it = list.begin(); it != list.end(); ++it)
			sum += it->extract<int>();
		benchmark::DoNotOptimize(sum);
	}
	setItemsProcessed(state, LIST_SIZE);
}
BENCHMARK(BM_Var_VarListIterate);


void BM_Var_VarStructIterate(benchmark::State& state)
{
	Var members = makeStruct();
	for (auto _ : state)
	{
		std::size_t length = 0;
		for (const Var& member: members)
			length += member.extract<std::string>().size();
		benchmark::DoNotOptimize(length);
	}
	setItemsProcessed(state, STRUCT_SIZE);
}
BENCHMARK(BM_Var_VarStructIterate);


//
// JSON
//


void BM_Var_VarParse(benchmark::State& state)
{
	const std::string& text = jsonText();
	for (auto _ : state)
	{
		Var document = Var::parse(text);
		benchmark::DoNotOptimize(document);
	}
	state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(text.size()));
}
BENCHMARK(BM_Var_VarParse);


void BM_Var_VarJsonToString(benchmark::State& state)
{
	const Var document = Var::parse(jsonText());
	for (auto _ : state)
	{
		std::string text = Var::toString(document);
		benchmark::DoNotOptimize(text);
	}
	state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(jsonText().size()));
}
BENCHMARK(BM_Var_VarJsonToString);


//
// Conversions
//


// includes the construction of the Var
void BM_Var_ConvertIntDouble(benchmark::State& state)
{
	std::uint32_t counter = 0;
	for (auto _ : state)
	{
		Var value(static_cast<int>(counter++ & INT_MASK));
		double number = value.convert<double>();
		benchmark::DoNotOptimize(number);
	}
}
BENCHMARK(BM_Var_ConvertIntDouble);


// includes the construction of the Var
void BM_Var_ConvertStringInt(benchmark::State& state)
{
	for (auto _ : state)
	{
		Var value("12345");
		int number = value.convert<int>();
		benchmark::DoNotOptimize(number);
	}
}
BENCHMARK(BM_Var_ConvertStringInt);


void BM_Var_ConvertIntToString(benchmark::State& state)
{
	Var value(12345);
	benchmark::DoNotOptimize(value);
	for (auto _ : state)
	{
		std::string text = value.convert<std::string>();
		benchmark::DoNotOptimize(text);
	}
}
BENCHMARK(BM_Var_ConvertIntToString);


void BM_Var_ConvertDoubleToString(benchmark::State& state)
{
	Var value = makeDouble();
	benchmark::DoNotOptimize(value);
	for (auto _ : state)
	{
		std::string text = value.convert<std::string>();
		benchmark::DoNotOptimize(text);
	}
}
BENCHMARK(BM_Var_ConvertDoubleToString);


void BM_Var_ConvertInt64(benchmark::State& state, MakeVar make)
{
	Var value = make();
	benchmark::DoNotOptimize(value);
	for (auto _ : state)
	{
		Poco::Int64 number = value.convert<Poco::Int64>();
		benchmark::DoNotOptimize(number);
	}
}
BENCHMARK_CAPTURE(BM_Var_ConvertInt64, Int, makeInt);
BENCHMARK_CAPTURE(BM_Var_ConvertInt64, UInt64, makeUInt64);
BENCHMARK_CAPTURE(BM_Var_ConvertInt64, Double, makeDouble);
BENCHMARK_CAPTURE(BM_Var_ConvertInt64, NumericString, makeNumericString);


//
// UUID
//


void BM_Var_UUIDAssign(benchmark::State& state)
{
	const UUID id = UUID::dns();
	Var value;
	for (auto _ : state)
	{
		value = id;
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK(BM_Var_UUIDAssign);


void BM_Var_UUIDMove(benchmark::State& state)
{
	const UUID id = UUID::dns();
	for (auto _ : state)
	{
		Var source(id);
		Var target(std::move(source));
		benchmark::DoNotOptimize(target);
	}
}
BENCHMARK(BM_Var_UUIDMove);


void BM_Var_UUIDExtract(benchmark::State& state)
{
	Var value = makeUUID();
	benchmark::DoNotOptimize(value);
	for (auto _ : state)
	{
		UUID id = value.extract<UUID>();
		benchmark::DoNotOptimize(id);
	}
}
BENCHMARK(BM_Var_UUIDExtract);


void BM_Var_UUIDToString(benchmark::State& state)
{
	Var value = makeUUID();
	benchmark::DoNotOptimize(value);
	for (auto _ : state)
	{
		std::string text = value.convert<std::string>();
		benchmark::DoNotOptimize(text);
	}
}
BENCHMARK(BM_Var_UUIDToString);


void BM_Var_UUIDFromString(benchmark::State& state)
{
	Var value(UUID::dns().toString());
	benchmark::DoNotOptimize(value);
	for (auto _ : state)
	{
		UUID id = value.convert<UUID>();
		benchmark::DoNotOptimize(id);
	}
}
BENCHMARK(BM_Var_UUIDFromString);


//
// Arithmetic and comparison
//


// the left operand is an int that changes in each iteration
void BM_Var_VarAdd(benchmark::State& state, MakeVar makeRight)
{
	Var right = makeRight();
	benchmark::DoNotOptimize(right);
	std::uint32_t counter = 0;
	for (auto _ : state)
	{
		const Var left(static_cast<int>(counter++ & ADD_MASK));
		Var sum = left + right;
		benchmark::DoNotOptimize(sum);
	}
}
BENCHMARK_CAPTURE(BM_Var_VarAdd, IntInt, makeInt);
BENCHMARK_CAPTURE(BM_Var_VarAdd, IntDouble, makeDouble);


void BM_Var_VarAddStringString(benchmark::State& state)
{
	Var left = makeShortString();
	Var right = makeShortString();
	benchmark::DoNotOptimize(left);
	benchmark::DoNotOptimize(right);
	for (auto _ : state)
	{
		Var sum = left + right;
		benchmark::DoNotOptimize(sum);
	}
}
BENCHMARK(BM_Var_VarAddStringString);


void BM_Var_VarEqualIntInt(benchmark::State& state)
{
	Var right(7);
	benchmark::DoNotOptimize(right);
	std::uint32_t counter = 0;
	for (auto _ : state)
	{
		const Var left(static_cast<int>(counter++ & COMPARE_MASK));
		bool equal = left == right;
		benchmark::DoNotOptimize(equal);
	}
}
BENCHMARK(BM_Var_VarEqualIntInt);


void BM_Var_VarLessIntInt(benchmark::State& state)
{
	Var right(7);
	benchmark::DoNotOptimize(right);
	std::uint32_t counter = 0;
	for (auto _ : state)
	{
		const Var left(static_cast<int>(counter++ & COMPARE_MASK));
		bool less = left < right;
		benchmark::DoNotOptimize(less);
	}
}
BENCHMARK(BM_Var_VarLessIntInt);


void BM_Var_VarEqualIntBuiltIn(benchmark::State& state)
{
	std::uint32_t counter = 0;
	for (auto _ : state)
	{
		const Var left(static_cast<int>(counter++ & COMPARE_MASK));
		bool equal = left == 7;
		benchmark::DoNotOptimize(equal);
	}
}
BENCHMARK(BM_Var_VarEqualIntBuiltIn);


void BM_Var_VarEqualStringString(benchmark::State& state)
{
	Var right = makeShortString();
	benchmark::DoNotOptimize(right);
	for (auto _ : state)
	{
		const Var left(shortText());
		bool equal = left == right;
		benchmark::DoNotOptimize(equal);
	}
}
BENCHMARK(BM_Var_VarEqualStringString);


// the time includes the copy of the values, as each iteration needs them unsorted
void BM_Var_VarSortMixed(benchmark::State& state)
{
	const std::vector<Var> unsorted = makeMixedValues();
	for (auto _ : state)
	{
		std::vector<Var> values(unsorted);
		std::ranges::sort(values, Poco::Dynamic::LessByKind());
		benchmark::DoNotOptimize(values);
	}
	setItemsProcessed(state, SORT_SIZE);
}
BENCHMARK(BM_Var_VarSortMixed);


} // namespace
