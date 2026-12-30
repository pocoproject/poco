//
// BSONBench.cpp
//
// Benchmarks for BSON encoding and decoding with Poco::MongoDB::Document
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include <benchmark/benchmark.h>
#include "BSONBenchData.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/DynamicValue.h"
#include "Poco/BSON/ElementName.h"
#include "Poco/BSON/Writer.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/Element.h"
#include "Poco/MongoDB/ObjectId.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/BinaryReader.h"
#include "Poco/BinaryWriter.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Exception.h"
#include "Poco/MemoryStream.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <span>
#include <string>
#include <string_view>
#include <vector>


using BSONBench::ALL_SHAPES;
using BSONBench::DiscardOutputStream;
using BSONBench::ITEM_COUNT;
using BSONBench::LoopbackServer;
using BSONBench::RECORD_COUNT;
using BSONBench::RECORD_ITEM_COUNT;
using BSONBench::ReadTotal;
using BSONBench::Shape;
using BSONBench::accumulate;
using BSONBench::readAll;
using BSONBench::setBytesProcessed;
using BSONBench::structBytes;
using Poco::BSON::ArrayIndex;
using Poco::BSON::DocumentView;
using Poco::BSON::ElementName;
using Poco::BSON::Writer;
using Poco::Dynamic::Var;
using Poco::MongoDB::Array;
using Poco::MongoDB::Binary;
using Poco::MongoDB::Connection;
using Poco::MongoDB::Document;
using Poco::MongoDB::NullValue;
using Poco::MongoDB::ObjectId;
using Poco::MongoDB::OpMsgMessage;


namespace {


void decode(const std::string& bytes, Document& document)
{
	Poco::MemoryInputStream istr(bytes.data(), bytes.size());
	Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	document.read(reader);
}


void readMessage(const std::string& bytes, OpMsgMessage& message)
{
	Poco::MemoryInputStream istr(bytes.data(), bytes.size());
	message.read(istr);
}


template <typename S>
[[nodiscard]] bool structRoundTrips(const std::string& bytes)
{
	Document document;
	decode(bytes, document);
	S value;
	BSONBench::fromDocument(document, value);
	return BSONBench::encode(*BSONBench::toDocument(value)) == bytes;
}


void prepareInsertRequest(OpMsgMessage& request)
{
	request.setCommandName(OpMsgMessage::CMD_INSERT);
}


void prepareFindRequest(OpMsgMessage& request)
{
	request.setCommandName(OpMsgMessage::CMD_FIND);
	request.body().add("filter", Document::Ptr(new Document));
}


void buildInsertRequest(OpMsgMessage& request)
	// Clears request and makes it the insert request of the documents of insertDocuments(), which
	// are encoded into its document sequence.
{
	request.clear();
	prepareInsertRequest(request);
	for (const Document::Ptr& pDocument: BSONBench::insertDocuments())
		request.addDocument(*pDocument);
}


void prepareRequest(OpMsgMessage& request, bool find)
	// A find request, or the insert request of buildInsertRequest().
{
	if (find)
	{
		prepareFindRequest(request);
	}
	else
	{
		buildInsertRequest(request);
	}
}


[[nodiscard]] bool isExpectedReply(const OpMsgMessage& request, const OpMsgMessage& response)
	// Builds the Documents of the reply, which read() defers to body() and responseDocuments(), so that a timed loop pays for them.
{
	if (request.commandName() == OpMsgMessage::CMD_FIND)
		return response.responseDocuments().size() == ITEM_COUNT;
	return response.body().get<Poco::Int32>("n", 0) == static_cast<Poco::Int32>(RECORD_COUNT);
}


constexpr std::size_t ITEM_FIELD_COUNT = 5;
constexpr std::size_t ACCESSED_ITEM = ITEM_COUNT / 2;


void readFlat(const Document& document, ReadTotal& total)
{
	accumulate(total, document.get<Poco::Int32>("attribute0"));
	accumulate(total, document.get<Poco::Int64>("attribute1"));
	accumulate(total, document.get<double>("attribute2"));
	accumulate(total, document.get<bool>("attribute3"));
	accumulate(total, document.get<std::string>("attribute4").size());
	accumulate(total, document.get<Poco::Timestamp>("attribute5").epochMicroseconds());
	accumulate(total, document.get<std::string>("attribute6").size());
	accumulate(total, document.get<Binary::Ptr>("attribute7")->uuid().version());
	accumulate(total, document.get<Poco::Int32>("attribute8"));
	accumulate(total, document.get<Poco::Int64>("attribute9"));
	accumulate(total, document.get<double>("attribute10"));
	accumulate(total, document.get<bool>("attribute11"));
	accumulate(total, document.get<std::string>("attribute12").size());
	accumulate(total, document.get<Poco::Timestamp>("attribute13").epochMicroseconds());
	accumulate(total, document.get<std::string>("attribute14").size());
	accumulate(total, document.get<NullValue>("attribute15").isNull());
	accumulate(total, document.get<Poco::Int32>("attribute16"));
	accumulate(total, document.get<Poco::Int64>("attribute17"));
	accumulate(total, document.get<double>("attribute18"));
	accumulate(total, document.get<bool>("attribute19"));
	accumulate(total, document.get<std::string>("attribute20").size());
	accumulate(total, document.get<Poco::Timestamp>("attribute21").epochMicroseconds());
	accumulate(total, document.get<std::string>("attribute22").size());
	accumulate(total, document.get<Binary::Ptr>("attribute23")->uuid().version());
	accumulate(total, document.get<Poco::Int32>("attribute24"));
	accumulate(total, document.get<Poco::Int64>("attribute25"));
	accumulate(total, document.get<double>("attribute26"));
	accumulate(total, document.get<bool>("attribute27"));
	accumulate(total, document.get<std::string>("attribute28").size());
	accumulate(total, document.get<Poco::Timestamp>("attribute29").epochMicroseconds());
	accumulate(total, document.get<std::string>("attribute30").size());
	accumulate(total, document.get<NullValue>("attribute31").isNull());
	accumulate(total, document.get<Poco::Int32>("attribute32"));
	accumulate(total, document.get<Poco::Int64>("attribute33"));
	accumulate(total, document.get<double>("attribute34"));
	accumulate(total, document.get<bool>("attribute35"));
	accumulate(total, document.get<std::string>("attribute36").size());
	accumulate(total, document.get<Poco::Timestamp>("attribute37").epochMicroseconds());
	accumulate(total, document.get<std::string>("attribute38").size());
	accumulate(total, document.get<Binary::Ptr>("attribute39")->uuid().version());
}


void readDeep(const Document& document, ReadTotal& total)
{
	accumulate(total, document.get<Poco::Int32>("level"));
	accumulate(total, document.get<std::string>("name").size());
	accumulate(total, document.get<double>("weight"));
	accumulate(total, document.get<bool>("flag"));
	if (document.exists("child"))
		readDeep(*document.get<Document::Ptr>("child"), total);
}


void readRecord(const Document& document, ReadTotal& total)
{
	accumulate(total, document.get<Poco::Int64>("_id"));
	accumulate(total, document.get<std::string>("name").size());
	accumulate(total, document.get<std::string>("email").size());
	accumulate(total, document.get<Poco::Int32>("age"));
	accumulate(total, document.get<double>("score"));
	accumulate(total, document.get<bool>("active"));
	accumulate(total, document.get<Poco::Timestamp>("created").epochMicroseconds());
	accumulate(total, document.get<Poco::Timestamp>("updated").epochMicroseconds());
	accumulate(total, document.get<Binary::Ptr>("uuid")->uuid().version());
	accumulate(total, document.get<double>("rating"));
	accumulate(total, document.get<Poco::Int32>("level"));
	accumulate(total, document.get<Poco::Int64>("balance"));
	accumulate(total, document.get<std::string>("country").size());
	accumulate(total, document.get<std::string>("city").size());
	accumulate(total, document.get<std::string>("notes").size());
	accumulate(total, document.get<bool>("verified"));
	accumulate(total, document.get<Poco::Int32>("visits"));
	accumulate(total, document.get<Poco::Timestamp>("lastLogin").epochMicroseconds());

	const Document& address = *document.get<Document::Ptr>("address");
	accumulate(total, address.get<std::string>("street").size());
	accumulate(total, address.get<std::string>("city").size());
	accumulate(total, address.get<std::string>("zip").size());
	accumulate(total, address.get<std::string>("country").size());
	accumulate(total, address.get<double>("lat"));
	accumulate(total, address.get<double>("lon"));

	const Array& items = *document.get<Array::Ptr>("items");
	for (std::size_t i = 0; i < items.size(); ++i)
	{
		const Document::Ptr pItem = items.get<Document::Ptr>(i);
		accumulate(total, pItem->get<std::string>("sku").size());
		accumulate(total, pItem->get<Poco::Int32>("qty"));
		accumulate(total, pItem->get<double>("price"));
		accumulate(total, pItem->get<std::string>("description").size());
	}
}


void readLongStrings(const Document& document, ReadTotal& total)
{
	accumulate(total, document.get<std::string>("text0").size());
	accumulate(total, document.get<std::string>("text1").size());
	accumulate(total, document.get<std::string>("text2").size());
	accumulate(total, document.get<std::string>("text3").size());
	accumulate(total, document.get<std::string>("text4").size());
	accumulate(total, document.get<std::string>("text5").size());
	accumulate(total, document.get<std::string>("text6").size());
	accumulate(total, document.get<std::string>("text7").size());
}


void readItem(const Document& item, ReadTotal& total)
	// The ITEM_FIELD_COUNT fields of a document in the ARRAY shape and in a find response.
{
	accumulate(total, item.get<Poco::Int64>("_id"));
	accumulate(total, item.get<std::string>("name").size());
	accumulate(total, item.get<double>("value"));
	accumulate(total, item.get<Poco::Int32>("count"));
	accumulate(total, item.get<bool>("active"));
}


void readArray(const Document& document, ReadTotal& total)
{
	const Array& items = *document.get<Array::Ptr>("items");
	for (std::size_t i = 0; i < items.size(); ++i)
		readItem(*items.get<Document::Ptr>(i), total);
}


void readArrayReverse(const Document& document, ReadTotal& total)
	// readArray() from the last document to the first.
{
	const Array& items = *document.get<Array::Ptr>("items");
	for (std::size_t i = items.size(); i-- > 0;)
		readItem(*items.get<Document::Ptr>(i), total);
}


} // namespace


void BSONBench::readAll(const Document& document, Shape shape, ReadTotal& total)
{
	switch (shape)
	{
	case Shape::FLAT:
		readFlat(document, total);
		break;
	case Shape::DEEP:
		readDeep(document, total);
		break;
	case Shape::RECORD:
		readRecord(document, total);
		break;
	case Shape::LONG_STRINGS:
		readLongStrings(document, total);
		break;
	case Shape::ARRAY:
		readArray(document, total);
		break;
	default:
		throw Poco::InvalidArgumentException("Unknown shape");
	}
}


namespace {


[[nodiscard]] Poco::Int64 readOne(const Document& document, Shape shape)
{
	switch (shape)
	{
	case Shape::FLAT:
		return document.get<Poco::Int32>("attribute0");
	case Shape::DEEP:
		{
			const Document* pLevel = &document;
			while (pLevel->exists("child"))
				pLevel = pLevel->get<Document::Ptr>("child").get();
			return pLevel->get<Poco::Int32>("level");
		}
	case Shape::RECORD:
		return document.get<Poco::Int64>("_id");
	case Shape::LONG_STRINGS:
		return static_cast<Poco::Int64>(document.get<std::string>("text7").size());
	case Shape::ARRAY:
		return document.get<Array::Ptr>("items")->get<Document::Ptr>(ACCESSED_ITEM)->get<Poco::Int64>("_id");
	default:
		throw Poco::InvalidArgumentException("Unknown shape");
	}
}


struct AccessExpectation
	// What readOne() returns and how many values readAll() reads, as the generator in BSONBenchData.cpp builds the shapes.
{
	Poco::Int64 readOne;
	std::size_t leafCount;
};


[[nodiscard]] AccessExpectation expectedAccess(Shape shape)
{
	switch (shape)
	{
	case Shape::FLAT:
		return {7, 40};
	case Shape::DEEP:
		return {7, 32};
	case Shape::RECORD:
		return {1000000, 18 + 6 + 10 * 4};
	case Shape::LONG_STRINGS:
		return {4096, 8};
	case Shape::ARRAY:
		return {static_cast<Poco::Int64>(ACCESSED_ITEM), ITEM_COUNT * ITEM_FIELD_COUNT};
	default:
		throw Poco::InvalidArgumentException("Unknown shape");
	}
}


void documentEncode(benchmark::State& state, Shape shape)
{
	const Document& document = BSONBench::documentInput(shape);
	const std::string& bytes = BSONBench::bytesInput(shape);
	if (BSONBench::encode(document) != bytes)
	{
		state.SkipWithError("the document does not encode to its input bytes");
		return;
	}
	DiscardOutputStream ostr;
	Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	for (auto _ : state)
	{
		document.write(writer);
		benchmark::DoNotOptimize(writer);
	}
	setBytesProcessed(state, bytes.size());
}


void documentDecode(benchmark::State& state, Shape shape)
{
	const std::string& bytes = BSONBench::bytesInput(shape);
	Document check;
	decode(bytes, check);
	if (BSONBench::encode(check) != bytes)
	{
		state.SkipWithError("the decoded document does not encode to its input bytes");
		return;
	}
	for (auto _ : state)
	{
		Document document;
		decode(bytes, document);
		benchmark::DoNotOptimize(document);
	}
	setBytesProcessed(state, bytes.size());
}


template <typename S>
void structEncode(benchmark::State& state, Shape shape)
{
	const S& value = BSONBench::structInput<S>(shape);
	const std::string bytes = structBytes<S>(shape);
	if (!structRoundTrips<S>(bytes))
	{
		state.SkipWithError("the struct does not reproduce its BSON bytes");
		return;
	}
	DiscardOutputStream ostr;
	Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	for (auto _ : state)
	{
		Document::Ptr pDocument = BSONBench::toDocument(value);
		pDocument->write(writer);
		benchmark::DoNotOptimize(pDocument);
	}
	setBytesProcessed(state, bytes.size());
}


template <typename S>
void structDecode(benchmark::State& state, Shape shape)
{
	const std::string& bytes = BSONBench::bytesInput(shape);
	if (!structRoundTrips<S>(structBytes<S>(shape)))
	{
		state.SkipWithError("the struct does not reproduce its BSON bytes");
		return;
	}
	for (auto _ : state)
	{
		Document document;
		decode(bytes, document);
		S value;
		BSONBench::fromDocument(document, value);
		benchmark::DoNotOptimize(value);
	}
	setBytesProcessed(state, bytes.size());
}


template <typename S, typename F>
[[nodiscard]] bool writesStructBytes(benchmark::State& state, Shape shape, const F& write, const char* error)
	// Returns true if write(Writer&) appends the bytes of the struct S of shape; otherwise skips state with error.
{
	Writer writer;
	write(writer);
	if (std::ranges::equal(writer.bytes(), structBytes<S>(shape)))
		return true;
	state.SkipWithError(error);
	return false;
}


template <typename S>
void structEncodeCodec(benchmark::State& state, Shape shape)
{
	const S& value = BSONBench::structInput<S>(shape);
	const std::string bytes = structBytes<S>(shape);
	const auto write = [&value](Writer& writer) { Poco::BSON::writeDocument(writer, value); };
	if (!writesStructBytes<S>(state, shape, write, "writeDocument() does not reproduce the BSON bytes of the struct"))
		return;
	Writer writer;
	for (auto _ : state)
	{
		writer.clear();
		write(writer);
		benchmark::DoNotOptimize(writer);
	}
	setBytesProcessed(state, bytes.size());
}


void walkValue(Writer& writer, ElementName name, const Var& value);


template <typename S>
void walkMembers(Writer& writer, const S& members)
{
	for (const auto& [name, member]: members)
		walkValue(writer, name, member);
}


void walkElements(Writer& writer, const std::vector<Var>& elements)
{
	ArrayIndex index;
	for (const Var& element: elements)
	{
		walkValue(writer, index.elementName(), element);
		index.next();
	}
}


void walkValue(Writer& writer, ElementName name, const Var& value)
	// The reference for Converter<Var>::write(): appends value with the Writer functions, with the mapping and in the
	// order of the Converter, for the types of toDocument() only: empty, both struct types, bool, Int32, Int64, double,
	// std::string, Poco::Timestamp, Poco::UUID and std::vector<Var>.
{
	if (value.isEmpty())
	{
		writer.appendNull(name);
	}
	else if (const auto* pOrdered = value.extractIf<Poco::OrderedDynamicStruct>(); pOrdered != nullptr)
	{
		const std::size_t start = writer.beginDocument(name);
		walkMembers(writer, *pOrdered);
		writer.endDocument(start);
	}
	else if (const auto* pString = value.extractIf<std::string>(); pString != nullptr)
	{
		writer.appendString(name, *pString);
	}
	else if (const auto* pInt32 = value.extractIf<Poco::Int32>(); pInt32 != nullptr)
	{
		writer.appendInt32(name, *pInt32);
	}
	else if (const auto* pLong = value.extractIf<long>(); pLong != nullptr)
	{
		writer.appendInt64(name, *pLong);
	}
	else if (const auto* pLongLong = value.extractIf<long long>(); pLongLong != nullptr)
	{
		writer.appendInt64(name, *pLongLong);
	}
	else if (const auto* pDouble = value.extractIf<double>(); pDouble != nullptr)
	{
		writer.appendDouble(name, *pDouble);
	}
	else if (const auto* pBool = value.extractIf<bool>(); pBool != nullptr)
	{
		writer.appendBool(name, *pBool);
	}
	else if (const auto* pSorted = value.extractIf<Poco::DynamicStruct>(); pSorted != nullptr)
	{
		const std::size_t start = writer.beginDocument(name);
		walkMembers(writer, *pSorted);
		writer.endDocument(start);
	}
	else if (const auto* pElements = value.extractIf<std::vector<Var>>(); pElements != nullptr)
	{
		const std::size_t start = writer.beginArray(name);
		walkElements(writer, *pElements);
		writer.endDocument(start);
	}
	else if (const auto* pTimestamp = value.extractIf<Poco::Timestamp>(); pTimestamp != nullptr)
	{
		writer.appendDateTime(name, *pTimestamp);
	}
	else if (const auto* pUUID = value.extractIf<Poco::UUID>(); pUUID != nullptr)
	{
		writer.appendUUID(name, *pUUID);
	}
	else
	{
		throw Poco::BadCastException("The walker does not write " + value.typeName());
	}
}


template <typename S>
void structEncodeWalker(benchmark::State& state, Shape shape)
{
	const S& value = BSONBench::structInput<S>(shape);
	const std::string bytes = structBytes<S>(shape);
	const auto walk = [&value](Writer& writer)
	{
		const std::size_t start = writer.beginDocument();
		walkMembers(writer, value);
		writer.endDocument(start);
	};
	if (!writesStructBytes<S>(state, shape, walk, "the walker does not reproduce the BSON bytes of the struct"))
		return;
	Writer writer;
	for (auto _ : state)
	{
		writer.clear();
		walk(writer);
		benchmark::DoNotOptimize(writer);
	}
	setBytesProcessed(state, bytes.size());
}


template <typename S>
void structDecodeCodec(benchmark::State& state, Shape shape)
{
	const std::string& bytes = BSONBench::bytesInput(shape);
	const DocumentView view{std::span<const char>(bytes)};
	S check;
	Poco::BSON::decode(view, check);
	const auto write = [&check](Writer& writer) { Poco::BSON::writeDocument(writer, check); };
	if (!writesStructBytes<S>(state, shape, write, "the decoded struct does not reproduce its BSON bytes"))
		return;
	for (auto _ : state)
	{
		S value;
		Poco::BSON::decode(view, value);
		benchmark::DoNotOptimize(value);
	}
	setBytesProcessed(state, bytes.size());
}


[[nodiscard]] Document::Ptr recordDocument(int i)
	// Builds the insert record i with Document::add(), with the members and values that BSONBenchData.cpp gives it.
{
	Document::Ptr record = new Document;
	record->add("_id", static_cast<Poco::Int64>(1000000 + i));
	record->add("name", BSONBench::stringAt(i, 16));
	record->add("email", BSONBench::stringAt(i + 1, 24));
	record->add("age", static_cast<Poco::Int32>(20 + i % 50));
	record->add("score", i * 0.5 + 0.125);
	record->add("active", i % 2 == 0);
	record->add("created", BSONBench::timestampAt(i));
	record->add("updated", BSONBench::timestampAt(i + 1));
	record->add("uuid", Binary::Ptr(new Binary(BSONBench::uuidAt(i))));
	record->add("rating", i % 5 + 0.5);
	record->add("level", static_cast<Poco::Int32>(i % 10));
	record->add("balance", static_cast<Poco::Int64>(i) * 1000003);
	record->add("country", BSONBench::stringAt(i, 2));
	record->add("city", BSONBench::stringAt(i + 2, 12));
	record->add("notes", BSONBench::stringAt(i + 3, 64));
	record->add("verified", i % 3 == 0);
	record->add("visits", static_cast<Poco::Int32>(i * 7));
	record->add("lastLogin", BSONBench::timestampAt(i + 2));

	Document& address = record->addNewDocument("address");
	address.add("street", BSONBench::stringAt(i, 20));
	address.add("city", BSONBench::stringAt(i, 12));
	address.add("zip", BSONBench::stringAt(i, 5));
	address.add("country", BSONBench::stringAt(i, 2));
	address.add("lat", 46.05 + i * 0.001);
	address.add("lon", 14.5 + i * 0.001);

	Array& items = record->addNewArray("items");
	for (int j = 0; j < RECORD_ITEM_COUNT; ++j)
	{
		Document::Ptr item = new Document;
		item->add("sku", BSONBench::stringAt(i + j, 8));
		item->add("qty", static_cast<Poco::Int32>(j + 1));
		item->add("price", j * 2.5 + 0.99);
		item->add("description", BSONBench::stringAt(i + j, 24));
		items.add(item);
	}
	return record;
}


void buildDocumentInsertRequest(OpMsgMessage& request)
	// The insert request of prepareRequest(), with the records built with recordDocument().
{
	request.clear();
	prepareInsertRequest(request);
	for (std::size_t i = 0; i < RECORD_COUNT; ++i)
		request.addDocument(*recordDocument(static_cast<int>(i)));
}


[[nodiscard]] bool isDocumentInsertRequest(OpMsgMessage& request)
	// Whether request sends the bytes of the insert request of prepareRequest().
{
	OpMsgMessage documentRequest(BSONBench::DATABASE_NAME, BSONBench::COLLECTION_NAME);
	prepareRequest(documentRequest, false);
	return BSONBench::messageBytes(request) == BSONBench::messageBytes(documentRequest);
}


void insertSend(benchmark::State& state, void (*build)(OpMsgMessage&), bool rebuild)
	// Sends the insert request that build builds; with rebuild, it is built again before every send.
{
	OpMsgMessage request(BSONBench::DATABASE_NAME, BSONBench::COLLECTION_NAME);
	build(request);
	if (!isDocumentInsertRequest(request))
	{
		state.SkipWithError("the built insert request differs from the converted one");
		return;
	}
	const std::size_t bytes = BSONBench::messageBytes(request).size();
	DiscardOutputStream ostr;
	for (auto _ : state)
	{
		if (rebuild)
			build(request);
		request.send(ostr);
		benchmark::DoNotOptimize(ostr);
	}
	setBytesProcessed(state, bytes);
}


void messageInsertSend(benchmark::State& state)
	// Encodes the Documents of the insert request and sends it.
{
	OpMsgMessage request(BSONBench::DATABASE_NAME, BSONBench::COLLECTION_NAME);
	buildInsertRequest(request);
	const std::string bytes = BSONBench::messageBytes(request);
	OpMsgMessage sent;
	readMessage(bytes, sent);
	if (sent.responseDocuments().size() != RECORD_COUNT)
	{
		state.SkipWithError("the insert request does not carry all records");
		return;
	}
	DiscardOutputStream ostr;
	for (auto _ : state)
	{
		buildInsertRequest(request);
		request.send(ostr);
		benchmark::DoNotOptimize(ostr);
	}
	setBytesProcessed(state, bytes.size());
}


void messageFindRead(benchmark::State& state)
{
	const std::string& bytes = BSONBench::findResponseMessage();
	OpMsgMessage response;
	readMessage(bytes, response);
	if (response.responseDocuments().size() != ITEM_COUNT)
	{
		state.SkipWithError("the find response does not carry all documents");
		return;
	}
	for (auto _ : state)
	{
		readMessage(bytes, response);
		// responseDocuments() builds the Documents, which read() defers.
		std::size_t count = response.responseDocuments().size();
		benchmark::DoNotOptimize(count);
	}
	setBytesProcessed(state, bytes.size());
}


void documentAccessReadOne(benchmark::State& state, Shape shape)
{
	const std::string& bytes = BSONBench::bytesInput(shape);
	Document check;
	decode(bytes, check);
	if (readOne(check, shape) != expectedAccess(shape).readOne)
	{
		state.SkipWithError("the value read differs from the generated one");
		return;
	}
	for (auto _ : state)
	{
		Document document;
		decode(bytes, document);
		Poco::Int64 value = readOne(document, shape);
		benchmark::DoNotOptimize(value);
	}
	setBytesProcessed(state, bytes.size());
}


template <typename F>
void documentAccessRead(benchmark::State& state, Shape shape, F read)
	// Decodes a document of the shape and reads it with read(document, total).
{
	const std::string& bytes = BSONBench::bytesInput(shape);
	Document check;
	decode(bytes, check);
	ReadTotal checkTotal;
	read(check, checkTotal);
	if (checkTotal.count != expectedAccess(shape).leafCount)
	{
		state.SkipWithError("the number of values read differs from the generated one");
		return;
	}
	for (auto _ : state)
	{
		Document document;
		decode(bytes, document);
		ReadTotal total;
		read(document, total);
		benchmark::DoNotOptimize(total);
	}
	setBytesProcessed(state, bytes.size());
}


void documentAccessReadWrite(benchmark::State& state, Shape shape)
{
	const std::string& bytes = BSONBench::bytesInput(shape);
	Document check;
	decode(bytes, check);
	if (BSONBench::encode(check) != bytes)
	{
		state.SkipWithError("the decoded document does not encode to its input bytes");
		return;
	}
	DiscardOutputStream ostr;
	Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	for (auto _ : state)
	{
		Document document;
		decode(bytes, document);
		document.write(writer);
		benchmark::DoNotOptimize(writer);
	}
	setBytesProcessed(state, bytes.size());
}


[[nodiscard]] bool hasAllIds(const ReadTotal& total)
	// Whether total holds the _id of every document of a find response.
{
	return total.count == ITEM_COUNT && total.integers == static_cast<Poco::Int64>(ITEM_COUNT * (ITEM_COUNT - 1) / 2);
}


void messageFindAccess(benchmark::State& state, bool allFields)
	// Reads the _id of every document of a find response, or all its fields.
{
	const std::string& bytes = BSONBench::findResponseMessage();
	OpMsgMessage response;
	const auto readResponse = [&bytes, &response, allFields](ReadTotal& total)
	{
		readMessage(bytes, response);
		for (const auto& pDocument: response.responseDocuments())
		{
			if (allFields)
				readItem(*pDocument, total);
			else
				accumulate(total, pDocument->get<Poco::Int64>("_id"));
		}
	};

	ReadTotal checkTotal;
	readResponse(checkTotal);
	const bool valid = allFields ? checkTotal.count == ITEM_COUNT * ITEM_FIELD_COUNT : hasAllIds(checkTotal);
	if (!valid)
	{
		state.SkipWithError("the values read differ from the generated ones");
		return;
	}
	for (auto _ : state)
	{
		ReadTotal total;
		readResponse(total);
		benchmark::DoNotOptimize(total);
	}
	setBytesProcessed(state, bytes.size());
}


template <typename S>
void documentAccessReadStringRepeated(benchmark::State& state, Shape shape, const std::string& name)
	// Reads the string element name of one document of the shape again and again, as an S.
{
	const std::string& bytes = BSONBench::bytesInput(shape);
	Document document;
	decode(bytes, document);
	if (document.get<S>(name).empty())
	{
		state.SkipWithError("the string read is empty");
		return;
	}
	for (auto _ : state)
	{
		std::size_t size = document.get<S>(name).size();
		benchmark::DoNotOptimize(size);
	}
}


[[nodiscard]] const std::string& objectIdFindResponseMessage()
	// A find response of ITEM_COUNT documents with an ObjectId _id and a name.
{
	static const std::string bytes = []
	{
		OpMsgMessage response;
		Document& cursor = response.body().addNewDocument("cursor");
		Array& batch = cursor.addNewArray("firstBatch");
		batch.reserve(ITEM_COUNT);
		for (std::size_t j = 0; j < ITEM_COUNT; ++j)
		{
			Document::Ptr pItem = new Document();
			pItem->add("_id", ObjectId::Ptr(new ObjectId(Poco::NumberFormatter::formatHex(j + 1, 24))));
			pItem->add("name", "item" + std::to_string(j));
			batch.add(pItem);
		}
		cursor.add("id", static_cast<Poco::Int64>(0));
		cursor.add("ns", std::string(BSONBench::DATABASE_NAME) + "." + BSONBench::COLLECTION_NAME);
		response.body().add("ok", 1.0);
		return BSONBench::messageBytes(response);
	}();
	return bytes;
}


void messageFindObjectIds(benchmark::State& state)
	// Reads the ObjectId _id of every document of a find response.
{
	const std::string& bytes = objectIdFindResponseMessage();
	OpMsgMessage response;
	const auto readResponse = [&bytes, &response](ReadTotal& total)
	{
		readMessage(bytes, response);
		for (const auto& pDocument: response.responseDocuments())
			accumulate(total, pDocument->get<ObjectId::Ptr>("_id")->timestamp().epochMicroseconds());
	};

	ReadTotal checkTotal;
	readResponse(checkTotal);
	if (checkTotal.count != ITEM_COUNT)
	{
		state.SkipWithError("the values read differ from the generated ones");
		return;
	}
	for (auto _ : state)
	{
		ReadTotal total;
		readResponse(total);
		benchmark::DoNotOptimize(total);
	}
	setBytesProcessed(state, bytes.size());
}


void documentLoopback(benchmark::State& state, bool find, bool noDelay, int bufferSize)
{
	const std::string& reply = find ? BSONBench::findResponseMessage() : BSONBench::insertResponseMessage();
	LoopbackServer server(reply, bufferSize);
	const Poco::Net::StreamSocket socket = BSONBench::connectSocket(server.address(), bufferSize, noDelay);
	Connection::Ptr pConnection = new Connection(socket);
	OpMsgMessage request(BSONBench::DATABASE_NAME, BSONBench::COLLECTION_NAME);
	prepareRequest(request, find);
	OpMsgMessage response;
	pConnection->sendRequest(request, response);
	if (!isExpectedReply(request, response))
	{
		state.SkipWithError("the reply does not match the request");
		return;
	}
	const std::size_t bytes = find ? reply.size() : BSONBench::messageBytes(request).size();
	for (auto _ : state)
	{
		if (!find)
			buildInsertRequest(request);
		pConnection->sendRequest(request, response);
		bool expected = isExpectedReply(request, response);
		benchmark::DoNotOptimize(expected);
	}
	BSONBench::reportSocketBuffers(state, socket);
	setBytesProcessed(state, bytes);
}


void documentLoopbackPing(benchmark::State& state)
	// One small request and reply per round trip, as for hello, ping or an acknowledgement.
{
	LoopbackServer server(BSONBench::insertResponseMessage());
	const Poco::Net::StreamSocket socket = BSONBench::connectSocket(server.address(), 0, true);
	Connection::Ptr pConnection = new Connection(socket);
	OpMsgMessage request(BSONBench::DATABASE_NAME, BSONBench::COLLECTION_NAME);
	request.setCommandName("ping");
	OpMsgMessage response;
	for (auto _ : state)
	{
		pConnection->sendRequest(request, response);
		bool ok = response.responseOk();
		benchmark::DoNotOptimize(ok);
	}
}


void documentLoopbackOneWrite(benchmark::State& state, bool find)
	// The requests of documentLoopback(), serialised into memory and sent with one write,
	// and the replies received by their length and parsed from memory.
{
	const std::string& reply = find ? BSONBench::findResponseMessage() : BSONBench::insertResponseMessage();
	LoopbackServer server(reply);
	Poco::Net::StreamSocket socket = BSONBench::connectSocket(server.address(), 0, true);
	OpMsgMessage request(BSONBench::DATABASE_NAME, BSONBench::COLLECTION_NAME);
	prepareRequest(request, find);
	// Every request has the same size, so its storage is allocated once.
	std::string requestBytes(BSONBench::messageBytes(request).size(), '\0');
	std::string replyBytes;
	OpMsgMessage response;
	const auto roundTrip = [&]
	{
		if (!find)
			buildInsertRequest(request);
		Poco::MemoryOutputStream ostr(requestBytes.data(), static_cast<std::streamsize>(requestBytes.size()));
		request.send(ostr);
		if (static_cast<std::size_t>(ostr.charsWritten()) != requestBytes.size())
			throw Poco::IOException("The request does not have the size of the first one");
		BSONBench::sendAll(socket, requestBytes);
		if (!BSONBench::receiveMessage(socket, replyBytes))
			throw Poco::IOException("The server closed the connection before its reply was complete");
		Poco::MemoryInputStream istr(replyBytes.data(), replyBytes.size());
		response.read(istr);
	};

	roundTrip();
	if (!isExpectedReply(request, response))
	{
		state.SkipWithError("the reply does not match the request");
		return;
	}
	const std::size_t bytes = find ? reply.size() : requestBytes.size();
	for (auto _ : state)
	{
		roundTrip();
		bool expected = isExpectedReply(request, response);
		benchmark::DoNotOptimize(expected);
	}
	BSONBench::reportSocketBuffers(state, socket);
	setBytesProcessed(state, bytes);
}


template <typename S>
void structLoopbackInsert(benchmark::State& state)
{
	const std::vector<S>& records = BSONBench::insertStructs<S>();
	// A new request per call, built from the structs, as an application builds it.
	const auto buildRequest = [&records](OpMsgMessage& request)
	{
		prepareInsertRequest(request);
		for (const auto& record: records)
			request.addDocument(*BSONBench::toDocument(record));
	};

	LoopbackServer server(BSONBench::insertResponseMessage());
	const Poco::Net::StreamSocket socket = BSONBench::connectSocket(server.address(), 0, true);
	Connection::Ptr pConnection = new Connection(socket);
	OpMsgMessage response;
	std::size_t bytes = 0;
	{
		OpMsgMessage request(BSONBench::DATABASE_NAME, BSONBench::COLLECTION_NAME);
		buildRequest(request);
		pConnection->sendRequest(request, response);
		if (!isExpectedReply(request, response))
		{
			state.SkipWithError("the reply does not match the request");
			return;
		}
		bytes = BSONBench::messageBytes(request).size();
	}
	for (auto _ : state)
	{
		OpMsgMessage request(BSONBench::DATABASE_NAME, BSONBench::COLLECTION_NAME);
		buildRequest(request);
		pConnection->sendRequest(request, response);
		bool expected = isExpectedReply(request, response);
		benchmark::DoNotOptimize(expected);
	}
	BSONBench::reportSocketBuffers(state, socket);
	setBytesProcessed(state, bytes);
}


template <typename S>
void structLoopbackFind(benchmark::State& state)
{
	LoopbackServer server(BSONBench::findResponseMessage());
	const Poco::Net::StreamSocket socket = BSONBench::connectSocket(server.address(), 0, true);
	Connection::Ptr pConnection = new Connection(socket);
	OpMsgMessage request(BSONBench::DATABASE_NAME, BSONBench::COLLECTION_NAME);
	prepareFindRequest(request);
	OpMsgMessage response;
	std::vector<S> results;
	const auto receive = [&]
	{
		pConnection->sendRequest(request, response);
		results.clear();
		results.reserve(response.responseDocuments().size());
		for (const auto& pDocument: response.responseDocuments())
		{
			// Filled in place: a struct pushed into the vector would be copied.
			results.emplace_back();
			BSONBench::fromDocument(*pDocument, results.back());
		}
	};

	receive();
	if (!isExpectedReply(request, response) || results.size() != ITEM_COUNT)
	{
		state.SkipWithError("the reply does not match the request");
		return;
	}
	for (auto _ : state)
	{
		receive();
		benchmark::DoNotOptimize(results);
	}
	BSONBench::reportSocketBuffers(state, socket);
	setBytesProcessed(state, BSONBench::findResponseMessage().size());
}


template <typename S>
void registerStructBenchmarks(const std::string& kind)
{
	for (Shape shape: ALL_SHAPES)
	{
		const std::string name = kind + BSONBench::shapeName(shape);
		benchmark::RegisterBenchmark(("BSONStructEncode_Base_" + name).c_str(), [shape](benchmark::State& state) { structEncode<S>(state, shape); })
			->Unit(benchmark::kMicrosecond);
		benchmark::RegisterBenchmark(("BSONStructDecode_Base_" + name).c_str(), [shape](benchmark::State& state) { structDecode<S>(state, shape); })
			->Unit(benchmark::kMicrosecond);
		benchmark::RegisterBenchmark(("BSONStructEncode_Codec_" + name).c_str(), [shape](benchmark::State& state) { structEncodeCodec<S>(state, shape); })
			->Unit(benchmark::kMicrosecond);
		benchmark::RegisterBenchmark(("BSONStructEncode_Walker_" + name).c_str(), [shape](benchmark::State& state) { structEncodeWalker<S>(state, shape); })
			->Unit(benchmark::kMicrosecond);
		benchmark::RegisterBenchmark(("BSONStructDecode_Codec_" + name).c_str(), [shape](benchmark::State& state) { structDecodeCodec<S>(state, shape); })
			->Unit(benchmark::kMicrosecond);
	}
	benchmark::RegisterBenchmark(("BSONStructLoopback_Base_" + kind + "Insert1000").c_str(), structLoopbackInsert<S>)
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark(("BSONStructLoopback_Base_" + kind + "Find10000").c_str(), structLoopbackFind<S>)
		->Unit(benchmark::kMicrosecond);
}


bool registerBSONBenchmarks()
{
	for (Shape shape: ALL_SHAPES)
	{
		const std::string name = BSONBench::shapeName(shape);
		benchmark::RegisterBenchmark(("BSONDocumentEncode_Base_" + name).c_str(), [shape](benchmark::State& state) { documentEncode(state, shape); })
			->Unit(benchmark::kMicrosecond);
		benchmark::RegisterBenchmark(("BSONDocumentDecode_Base_" + name).c_str(), [shape](benchmark::State& state) { documentDecode(state, shape); })
			->Unit(benchmark::kMicrosecond);
		benchmark::RegisterBenchmark(("BSONDocumentAccess_Base_" + name + "ReadOne").c_str(), [shape](benchmark::State& state) { documentAccessReadOne(state, shape); })
			->Unit(benchmark::kMicrosecond);
		benchmark::RegisterBenchmark(("BSONDocumentAccess_Base_" + name + "ReadAll").c_str(), [shape](benchmark::State& state)
			{
				documentAccessRead(state, shape, [shape](const Document& document, ReadTotal& total) { readAll(document, shape, total); });
			})
			->Unit(benchmark::kMicrosecond);
		benchmark::RegisterBenchmark(("BSONDocumentAccess_Base_" + name + "ReadWrite").c_str(), [shape](benchmark::State& state) { documentAccessReadWrite(state, shape); })
			->Unit(benchmark::kMicrosecond);
	}
	benchmark::RegisterBenchmark("BSONDocumentAccess_Base_Array10kReadReverse", [](benchmark::State& state) { documentAccessRead(state, Shape::ARRAY, readArrayReverse); })
		->Unit(benchmark::kMicrosecond);
	registerStructBenchmarks<Poco::DynamicStruct>("Sorted");
	registerStructBenchmarks<Poco::OrderedDynamicStruct>("Ordered");

	benchmark::RegisterBenchmark("BSONMessage_Base_Insert1000Send", messageInsertSend)
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONMessage_Base_Insert1000BuildSend", [](benchmark::State& state) { insertSend(state, buildDocumentInsertRequest, true); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONMessage_Base_Find10000Read", messageFindRead)
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONMessageAccess_Base_Find10000Ids", [](benchmark::State& state) { messageFindAccess(state, false); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONMessageAccess_Base_Find10000All", [](benchmark::State& state) { messageFindAccess(state, true); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONMessageAccess_Base_Find10000ObjectIds", messageFindObjectIds)
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONDocumentAccess_Base_FlatReadStringRepeated", [](benchmark::State& state) { documentAccessReadStringRepeated<std::string>(state, Shape::FLAT, "attribute38"); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONDocumentAccess_Base_RecordReadStringRepeated", [](benchmark::State& state) { documentAccessReadStringRepeated<std::string>(state, Shape::RECORD, "notes"); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONDocumentAccess_Base_FlatReadStringViewRepeated", [](benchmark::State& state) { documentAccessReadStringRepeated<std::string_view>(state, Shape::FLAT, "attribute38"); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONDocumentAccess_Base_RecordReadStringViewRepeated", [](benchmark::State& state) { documentAccessReadStringRepeated<std::string_view>(state, Shape::RECORD, "notes"); })
		->Unit(benchmark::kMicrosecond);

	constexpr struct
	{
		const char* name;
		bool find;
		bool noDelay;
		int bufferSize;
	} loopbacks[] = {
		{"BSONDocumentLoopback_Base_Insert1000", false, true, 0},
		{"BSONDocumentLoopback_Base_Find10000", true, true, 0},
		{"BSONDocumentLoopback_BaseNagle_Insert1000", false, false, 0},
		{"BSONDocumentLoopback_BaseNagle_Find10000", true, false, 0},
		{"BSONDocumentLoopback_BaseBuf1M_Insert1000", false, true, BSONBench::LARGE_SOCKET_BUFFER_SIZE},
		{"BSONDocumentLoopback_BaseBuf1M_Find10000", true, true, BSONBench::LARGE_SOCKET_BUFFER_SIZE}
	};
	for (const auto& loopback: loopbacks)
	{
		const bool find = loopback.find;
		const bool noDelay = loopback.noDelay;
		const int bufferSize = loopback.bufferSize;
		benchmark::RegisterBenchmark(loopback.name, [find, noDelay, bufferSize](benchmark::State& state) { documentLoopback(state, find, noDelay, bufferSize); })
			->Unit(benchmark::kMicrosecond);
	}
	benchmark::RegisterBenchmark("BSONDocumentLoopback_Base_Ping", documentLoopbackPing)
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONDocumentLoopback_BaseOneWrite_Insert1000", [](benchmark::State& state) { documentLoopbackOneWrite(state, false); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONDocumentLoopback_BaseOneWrite_Find10000", [](benchmark::State& state) { documentLoopbackOneWrite(state, true); })
		->Unit(benchmark::kMicrosecond);
	return true;
}


[[maybe_unused]] const bool BSON_BENCHMARKS_REGISTERED = registerBSONBenchmarks();


//
// Raw BSON message path: insert records built with BSON::Writer and added with
// OpMsgMessage::addDocument(), find replies read through OpMsgMessage::documentViews()
//


void appendRecord(Writer& writer, int i)
	// Appends the insert record i with the members and values that BSONBenchData.cpp gives it.
{
	const std::size_t record = writer.beginDocument();
	writer.appendInt64("_id", 1000000 + i);
	writer.appendString("name", BSONBench::stringAt(i, 16));
	writer.appendString("email", BSONBench::stringAt(i + 1, 24));
	writer.appendInt32("age", 20 + i % 50);
	writer.appendDouble("score", i * 0.5 + 0.125);
	writer.appendBool("active", i % 2 == 0);
	writer.appendDateTime("created", BSONBench::timestampAt(i));
	writer.appendDateTime("updated", BSONBench::timestampAt(i + 1));
	writer.appendUUID("uuid", BSONBench::uuidAt(i));
	writer.appendDouble("rating", i % 5 + 0.5);
	writer.appendInt32("level", i % 10);
	writer.appendInt64("balance", static_cast<Poco::Int64>(i) * 1000003);
	writer.appendString("country", BSONBench::stringAt(i, 2));
	writer.appendString("city", BSONBench::stringAt(i + 2, 12));
	writer.appendString("notes", BSONBench::stringAt(i + 3, 64));
	writer.appendBool("verified", i % 3 == 0);
	writer.appendInt32("visits", i * 7);
	writer.appendDateTime("lastLogin", BSONBench::timestampAt(i + 2));

	const std::size_t address = writer.beginDocument("address");
	writer.appendString("street", BSONBench::stringAt(i, 20));
	writer.appendString("city", BSONBench::stringAt(i, 12));
	writer.appendString("zip", BSONBench::stringAt(i, 5));
	writer.appendString("country", BSONBench::stringAt(i, 2));
	writer.appendDouble("lat", 46.05 + i * 0.001);
	writer.appendDouble("lon", 14.5 + i * 0.001);
	writer.endDocument(address);

	const std::size_t items = writer.beginArray("items");
	ArrayIndex index;
	for (int j = 0; j < RECORD_ITEM_COUNT; ++j)
	{
		const std::size_t item = writer.beginDocument(index.name());
		writer.appendString("sku", BSONBench::stringAt(i + j, 8));
		writer.appendInt32("qty", j + 1);
		writer.appendDouble("price", j * 2.5 + 0.99);
		writer.appendString("description", BSONBench::stringAt(i + j, 24));
		writer.endDocument(item);
		index.next();
	}
	writer.endDocument(items);
	writer.endDocument(record);
}


void prepareRawInsertRequest(OpMsgMessage& request)
	// The insert request of prepareRequest(), with the records built with a Writer.
{
	request.clear();
	prepareInsertRequest(request);
	Writer record;
	for (std::size_t i = 0; i < RECORD_COUNT; ++i)
	{
		record.clear();
		appendRecord(record, static_cast<int>(i));
		request.addDocument(DocumentView(record.bytes()));
	}
}


void readIds(const OpMsgMessage& response, ReadTotal& total)
	// Reads the _id of every document of a find response through its views.
{
	for (const DocumentView& document: response.documentViews())
		accumulate(total, document.get<Poco::Int64>("_id"));
}


void rawMessageFindRead(benchmark::State& state)
{
	const std::string& bytes = BSONBench::findResponseMessage();
	OpMsgMessage response;
	const auto readResponse = [&bytes, &response](ReadTotal& total)
	{
		readMessage(bytes, response);
		readIds(response, total);
	};

	ReadTotal checkTotal;
	readResponse(checkTotal);
	if (!hasAllIds(checkTotal))
	{
		state.SkipWithError("the values read differ from the generated ones");
		return;
	}
	for (auto _ : state)
	{
		ReadTotal total;
		readResponse(total);
		benchmark::DoNotOptimize(total);
	}
	setBytesProcessed(state, bytes.size());
}


void rawDocumentLoopback(benchmark::State& state, bool find)
	// documentLoopback() with TCP_NODELAY and the default socket buffers, the insert request
	// of prepareRawInsertRequest() and the replies read through their views.
{
	const std::string& reply = find ? BSONBench::findResponseMessage() : BSONBench::insertResponseMessage();
	LoopbackServer server(reply);
	const Poco::Net::StreamSocket socket = BSONBench::connectSocket(server.address(), 0, true);
	Connection::Ptr pConnection = new Connection(socket);
	OpMsgMessage request(BSONBench::DATABASE_NAME, BSONBench::COLLECTION_NAME);
	if (find)
		prepareFindRequest(request);
	else
		prepareRawInsertRequest(request);
	OpMsgMessage response;
	const auto roundTrip = [&](ReadTotal& total)
	{
		pConnection->sendRequest(request, response);
		if (find)
			readIds(response, total);
		else
			accumulate(total, response.bodyView().get<Poco::Int32>("n", 0));
	};

	ReadTotal checkTotal;
	roundTrip(checkTotal);
	const bool valid = find ?
		hasAllIds(checkTotal) :
		isDocumentInsertRequest(request) && checkTotal.integers == static_cast<Poco::Int64>(RECORD_COUNT);
	if (!valid)
	{
		state.SkipWithError("the reply does not match the request");
		return;
	}
	const std::size_t bytes = find ? reply.size() : BSONBench::messageBytes(request).size();
	for (auto _ : state)
	{
		ReadTotal total;
		roundTrip(total);
		benchmark::DoNotOptimize(total);
	}
	BSONBench::reportSocketBuffers(state, socket);
	setBytesProcessed(state, bytes);
}


bool registerRawMessageBenchmarks()
{
	benchmark::RegisterBenchmark("BSONMessage_Raw_Insert1000Send", [](benchmark::State& state) { insertSend(state, prepareRawInsertRequest, false); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONMessage_Raw_Insert1000BuildSend", [](benchmark::State& state) { insertSend(state, prepareRawInsertRequest, true); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONMessage_Raw_Find10000Read", rawMessageFindRead)
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONDocumentLoopback_Raw_Insert1000", [](benchmark::State& state) { rawDocumentLoopback(state, false); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONDocumentLoopback_Raw_Find10000", [](benchmark::State& state) { rawDocumentLoopback(state, true); })
		->Unit(benchmark::kMicrosecond);
	return true;
}


[[maybe_unused]] const bool RAW_MESSAGE_BENCHMARKS_REGISTERED = registerRawMessageBenchmarks();


} // namespace
