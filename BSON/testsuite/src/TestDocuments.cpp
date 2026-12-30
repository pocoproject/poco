//
// TestDocuments.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TestDocuments.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/Timestamp.h"
#include "Poco/UUID.h"
#include <array>
#include <cstddef>
#include <string_view>
#include <vector>


using Poco::BSON::ArrayIndex;
using Poco::BSON::Binary;
using Poco::BSON::BSONTimestamp;
using Poco::BSON::Decimal128;
using Poco::BSON::DocumentView;
using Poco::BSON::ElementType;
using Poco::BSON::ObjectId;
using Poco::BSON::Writer;


void appendEveryType(Writer& writer, ArrayIndex* pIndex)
{
	static constexpr std::array<unsigned char, 3> DATA = {1, 2, 3};

	// The name of an index is valid only until the index advances.
	std::string indexName;
	const auto name = [pIndex, &indexName](std::string_view typeName) -> std::string_view
	{
		if (pIndex == nullptr)
			return typeName;
		indexName = pIndex->name();
		pIndex->next();
		return indexName;
	};
	writer.appendDouble(name("double"), 1.5);
	writer.appendString(name("string"), "abc");
	writer.appendBinary(name("bin"), DATA, Binary::SUBTYPE_GENERIC);
	writer.appendUUID(name("uuid"), Poco::UUID("550e8400-e29b-41d4-a716-446655440000"));
	writer.appendObjectId(name("oid"), ObjectId("507f1f77bcf86cd799439011"));
	writer.appendBool(name("bool"), true);
	writer.appendDateTime(name("date"), Poco::Timestamp(1700000000123456));
	writer.appendNull(name("null"));
	writer.appendRegularExpression(name("regex"), "^a.*", "i");
	writer.appendJavaScriptCode(name("js"), "x = 1");
	writer.appendInt32(name("int32"), -7);
	writer.appendTimestamp(name("ts"), BSONTimestamp{Poco::Timestamp::fromEpochTime(1700000000), 7});
	writer.appendInt64(name("int64"), Poco::Int64{1} << 40);
	writer.appendDecimal128(name("dec"), Decimal128::fromString("1.5"));
	writer.appendMaxKey(name("max"));
	writer.appendMinKey(name("min"));
}


std::string nested(int levels, ElementType type)
{
	Writer writer;
	std::vector<std::size_t> starts;
	starts.push_back(writer.beginDocument());
	for (int level = 0; level < levels; ++level)
	{
		const std::string_view name = (level > 0 && type == ElementType::ARRAY) ? "0" : "a";
		starts.push_back(type == ElementType::ARRAY ? writer.beginArray(name) : writer.beginDocument(name));
	}
	for (auto it = starts.rbegin(); it != starts.rend(); ++it)
		writer.endDocument(*it);
	return written(writer.bytes());
}


std::string written(std::span<const char> bytes)
{
	return {bytes.data(), bytes.size()};
}


DocumentView viewOf(const std::string& bytes)
{
	return {bytes.data(), bytes.size()};
}
