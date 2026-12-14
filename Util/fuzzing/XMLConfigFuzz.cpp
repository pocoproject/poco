//
// XMLConfigFuzz.cpp
//
// Feeds an XML document to XMLConfiguration and queries the keys it
// enumerates, including fixed [1] and [@id] suffixes.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ConfigFuzzShared.h"
#include "Poco/Util/AbstractConfiguration.h"
#include "Poco/Util/XMLConfiguration.h"
#include "Poco/AutoPtr.h"
#include "Poco/Exception.h"
#include "Poco/XML/XMLException.h"
#include <cstddef>
#include <cstdint>
#include <sstream>
#include <string>


using namespace Poco::Util;


namespace
{

	constexpr std::size_t MAX_INPUT_SIZE = 64u * 1024u;
	constexpr std::size_t MAX_KEYS = 64;

	void queryWithXmlSuffixes(Poco::Util::AbstractConfiguration* cfg, const std::string& key)
	{
		queryOne(cfg, key);
		// The [1] suffix selects the next sibling, whose value the walk in
		// queryConfig() has not bounded; read it once and query it only
		// while it is at most MAX_INPUT_SIZE bytes, so a large next
		// sibling behind an empty first one is not read again and again.
		const std::string sibling = key + "[1]";
		std::string siblingValue;
		attempt([&] { siblingValue = cfg->getString(sibling, ""); });
		if (siblingValue.size() <= MAX_INPUT_SIZE)
			queryOne(cfg, sibling);
		queryOne(cfg, key + "[@id]");
	}

}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > MAX_INPUT_SIZE) return 0;

	const std::string document(reinterpret_cast<const char*>(data), size);

	Poco::AutoPtr<XMLConfiguration> cfg;
	try
	{
		std::istringstream in(document);
		cfg = new XMLConfiguration(in);
	}
	catch (const Poco::XML::XMLException&)
	{
		return 0;
	}
	catch (const Poco::PoolOverflowException&)
	{
		return 0;
	}

	queryConfig(cfg.get(), MAX_KEYS, MAX_INPUT_SIZE, queryWithXmlSuffixes);

	return 0;
}
