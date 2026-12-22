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

	constexpr std::size_t MAX_INPUT_SIZE = 16u * 1024u;
	constexpr std::size_t MAX_KEYS = 16;

	bool queryWithXmlSuffixes(Poco::Util::AbstractConfiguration* cfg, const std::string& key,
		std::size_t maxValueSize)
		/// Queries key and, if its value is within the bound, its next
		/// sibling and its id attribute, whose values are bounded separately.
	{
		if (!queryOne(cfg, key, maxValueSize)) return false;
		(void) queryOne(cfg, key + "[1]", maxValueSize);
		(void) queryOne(cfg, key + "[@id]", maxValueSize);
		return true;
	}


	bool declaresEntity(std::string document)
		/// Returns true if the document contains an entity declaration, in
		/// UTF-16 as well.
	{
		std::erase(document, '\0');
		return document.find("<!ENTITY") != std::string::npos;
	}

}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > MAX_INPUT_SIZE) return 0;

	const std::string document(reinterpret_cast<const char*>(data), size);

	// Entities can create many more elements than the size limit allows,
	// and every lookup of a key scans them.
	if (declaresEntity(document)) return 0;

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
