//
// VarJSONFuzz.cpp
//
// Feeds arbitrary bytes as JSON to Poco::Dynamic::Var::parse(), whose result
// must convert to JSON with Var::toString(const Var&) and parse back to a value
// with the same JSON text.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Dynamic/Var.h"
#include "Poco/Exception.h"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <string_view>


using Poco::Dynamic::Var;


namespace {


constexpr std::size_t MAX_INPUT_SIZE = std::size_t{64} * 1024;
	/// The largest input that is parsed, which bounds the time of a run.


} // namespace


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > MAX_INPUT_SIZE) return 0;

	Var value;
	try
	{
		value = Var::parse(std::string_view(reinterpret_cast<const char*>(data), size));
	}
	catch (const Poco::SyntaxException&)
	{
		return 0;
	}
	catch (const Poco::RangeException&)
	{
		return 0;
	}

	// Any exception of the second parse is a finding as well.
	const std::string json = Var::toString(value);
	if (Var::toString(Var::parse(json)) != json)
	{
		std::cerr << "Var::toString() of the parsed JSON output differs from the output\n";
		std::abort();
	}
	return 0;
}
