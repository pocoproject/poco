//
// DynamicValueFuzz.cpp
//
// Reads arbitrary bytes as a BSON document and decodes it with decode() into a
// DynamicStruct and into an OrderedDynamicStruct. A document that decodes must convert
// to a string with toString() and be written by writeDocument(), and the written bytes,
// decoded and written again, must give the same bytes.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/Builder.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/DynamicValue.h"
#include "Poco/BSON/Writer.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Exception.h"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <span>
#include <string>


using Poco::BSON::DocumentView;
using Poco::BSON::Writer;


namespace {


constexpr std::size_t MAX_INPUT_SIZE = 65536;


[[noreturn]] void fail(const char* reason)
{
	std::cerr << reason << '\n';
	std::abort();
}


template <typename S>
[[nodiscard]] std::string encoded(const S& source)
	/// Returns the bytes that writeDocument() writes for source.
{
	Writer writer;
	Poco::BSON::writeDocument(writer, source);
	return {writer.bytes().data(), writer.bytes().size()};
}


template <typename S>
void checkRoundTrip(const DocumentView& document)
	/// Decodes the document into an S. Malformed bytes and unsupported element types
	/// end the check; anything else that a later step throws is a finding.
{
	S decoded;
	try
	{
		Poco::BSON::decode(document, decoded);
	}
	catch (const Poco::DataFormatException&)
	{
		return;
	}
	catch (const Poco::NotImplementedException&)
	{
		return;
	}
	// Every value of a decoded document converts to a string.
	if (decoded.toString().empty())
		fail("toString() of a decoded document is empty");
	const std::string first = encoded(decoded);
	S again;
	Poco::BSON::decode(DocumentView(std::span<const char>(first)), again);
	if (encoded(again) != first)
		fail("a decoded document, written and decoded again, gives other bytes");
}


} // namespace


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > MAX_INPUT_SIZE) return 0;

	std::optional<DocumentView> document;
	try
	{
		document.emplace(reinterpret_cast<const char*>(data), size);
	}
	catch (const Poco::DataFormatException&)
	{
		return 0;
	}

	checkRoundTrip<Poco::DynamicStruct>(*document);
	checkRoundTrip<Poco::OrderedDynamicStruct>(*document);

	return 0;
}
