//
// TestDocuments.h
//
// Documents, raw BSON, OP_MSG messages and helpers for the MongoDB tests.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TestDocuments_INCLUDED
#define TestDocuments_INCLUDED


#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Fields.h"
#include "Poco/BinaryWriter.h"
#include "Poco/Bugcheck.h"
#include <sstream>
#include <string>


struct Part
	/// An application type that is written as the document {_id: id, name: name}.
{
	Poco::Int32 id;
	std::string name;
};


template <>
struct Poco::BSON::Fields<Part>
{
	static constexpr auto value = fields(field("_id", &Part::id), field("name", &Part::name));
};


[[nodiscard]] inline Poco::MongoDB::Document partDocument(Poco::Int32 id, const std::string& name)
	/// Returns {_id: id, name: name}, as Part{id, name} is written.
{
	Poco::MongoDB::Document document;
	document.add(std::string("_id"), id).add(std::string("name"), name);
	return document;
}


inline Poco::MongoDB::Document::Ptr sizedDocument(Poco::Int32 id, Poco::Int32 size)
	/// Returns {_id: id, p: binary} of exactly size bytes.
{
	poco_assert (size >= 22);
	Poco::MongoDB::Binary::Ptr payload = new Poco::MongoDB::Binary(size - 22, 0);
	// Buffer::clear() zero-fills the buffer; it does not change its size.
	payload->buffer().clear();
	Poco::MongoDB::Document::Ptr doc = new Poco::MongoDB::Document();
	doc->add(std::string("_id"), id);
	doc->add(std::string("p"), payload);
	return doc;
}


[[nodiscard]] inline std::string serialize(const Poco::MongoDB::Document& document)
	/// Returns the BSON bytes of document.
{
	std::ostringstream os;
	Poco::BinaryWriter writer(os, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	document.write(writer);
	writer.flush();
	return os.str();
}


[[nodiscard]] inline Poco::BSON::DocumentView view(const std::string& document)
	/// Returns the view of the BSON bytes document.
{
	return Poco::BSON::DocumentView(document.data(), document.size());
}


[[nodiscard]] inline std::string int32LE(Poco::Int32 value)
	/// Returns the little-endian bytes of value.
{
	std::ostringstream os;
	Poco::BinaryWriter writer(os, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writer << value;
	writer.flush();
	return os.str();
}


[[nodiscard]] inline std::string element(char type, const std::string& name, const std::string& value)
	/// Returns the BSON bytes of an element.
{
	return std::string(1, type) + name + std::string(1, '\0') + value;
}


[[nodiscard]] inline std::string bsonDocument(const std::string& elements)
	/// Returns the BSON bytes of the document with the given elements.
{
	return int32LE(static_cast<Poco::Int32>(4 + elements.size() + 1)) + elements + std::string(1, '\0');
}


[[nodiscard]] inline std::string opMsgWithLength(Poco::Int32 length, const std::string& payload, Poco::Int32 opCode = 2013)
	/// Returns a message whose header states length.
{
	return int32LE(length) + int32LE(1) + int32LE(0) + int32LE(opCode) + payload;
}


[[nodiscard]] inline std::string opMsg(const std::string& sections, Poco::UInt32 flags = 0, Poco::Int32 opCode = 2013)
	/// Returns the OP_MSG message with the given sections.
{
	const std::string payload = int32LE(static_cast<Poco::Int32>(flags)) + sections;
	return opMsgWithLength(static_cast<Poco::Int32>(16 + payload.size()), payload, opCode);
}


[[nodiscard]] inline std::string bodySection(const std::string& document)
	/// Returns the body section of an OP_MSG message.
{
	return std::string(1, '\0') + document;
}


#endif // TestDocuments_INCLUDED
