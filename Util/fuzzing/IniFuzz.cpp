//
// IniFuzz.cpp
//
// Feeds an INI document to IniFileConfiguration and queries the keys it
// enumerates.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ConfigFuzzShared.h"
#include "Poco/Util/IniFileConfiguration.h"
#include "Poco/AutoPtr.h"
#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>


using namespace Poco::Util;


namespace
{

	constexpr std::size_t MAX_INPUT_SIZE = 64u * 1024u;
	constexpr std::size_t MAX_KEYS = 64;

}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > MAX_INPUT_SIZE) return 0;

	const std::string document(reinterpret_cast<const char*>(data), size);

	std::istringstream in(document);
	Poco::AutoPtr<IniFileConfiguration> cfg = new IniFileConfiguration(in);
	queryConfig(cfg.get(), MAX_KEYS, MAX_INPUT_SIZE, queryOne);

	return 0;
}
