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
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/Element.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/BinaryReader.h"
#include "Poco/BinaryWriter.h"
#include "Poco/Exception.h"
#include "Poco/MemoryStream.h"
#include "Poco/Timestamp.h"
#include "Poco/UUID.h"
#include <string>
#include <vector>


using BSONBench::ALL_SHAPES;
using BSONBench::DiscardOutputStream;
using BSONBench::ITEM_COUNT;
using BSONBench::LoopbackServer;
using BSONBench::RECORD_COUNT;
using BSONBench::ReadTotal;
using BSONBench::Shape;
using BSONBench::accumulate;
using BSONBench::readAll;
using BSONBench::setBytesProcessed;
using BSONBench::structBytes;
using Poco::MongoDB::Array;
using Poco::MongoDB::Binary;
using Poco::MongoDB::Connection;
using Poco::MongoDB::Document;
using Poco::MongoDB::NullValue;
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


void prepareRequest(OpMsgMessage& request, bool find)
	// A find request, or an insert request of the documents of insertDocuments().
{
	if (find)
	{
		prepareFindRequest(request);
	}
	else
	{
		prepareInsertRequest(request);
		request.documents() = BSONBench::insertDocuments();
	}
}


[[nodiscard]] bool isExpectedReply(const OpMsgMessage& request, const OpMsgMessage& response)
{
	if (request.commandName() == OpMsgMessage::CMD_FIND)
		return response.documents().size() == ITEM_COUNT;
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


void messageInsertSend(benchmark::State& state)
{
	OpMsgMessage request(BSONBench::DATABASE_NAME, BSONBench::COLLECTION_NAME);
	prepareInsertRequest(request);
	request.documents() = BSONBench::insertDocuments();
	const std::string bytes = BSONBench::messageBytes(request);
	OpMsgMessage sent;
	readMessage(bytes, sent);
	if (sent.documents().size() != RECORD_COUNT)
	{
		state.SkipWithError("the insert request does not carry all records");
		return;
	}
	DiscardOutputStream ostr;
	for (auto _ : state)
	{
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
	if (response.documents().size() != ITEM_COUNT)
	{
		state.SkipWithError("the find response does not carry all documents");
		return;
	}
	for (auto _ : state)
	{
		readMessage(bytes, response);
		benchmark::DoNotOptimize(response);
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


void documentAccessReadAll(benchmark::State& state, Shape shape)
{
	const std::string& bytes = BSONBench::bytesInput(shape);
	Document check;
	decode(bytes, check);
	ReadTotal checkTotal;
	readAll(check, shape, checkTotal);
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
		readAll(document, shape, total);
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


void messageFindAccess(benchmark::State& state, bool allFields)
	// Reads the _id of every document of a find response, or all its fields.
{
	const std::string& bytes = BSONBench::findResponseMessage();
	OpMsgMessage response;
	const auto readResponse = [&bytes, &response, allFields](ReadTotal& total)
	{
		readMessage(bytes, response);
		for (const auto& pDocument: response.documents())
		{
			if (allFields)
				readItem(*pDocument, total);
			else
				accumulate(total, pDocument->get<Poco::Int64>("_id"));
		}
	};

	ReadTotal checkTotal;
	readResponse(checkTotal);
	const bool valid = allFields ?
		checkTotal.count == ITEM_COUNT * ITEM_FIELD_COUNT :
		checkTotal.count == ITEM_COUNT && checkTotal.integers == static_cast<Poco::Int64>(ITEM_COUNT * (ITEM_COUNT - 1) / 2);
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
		pConnection->sendRequest(request, response);
		benchmark::DoNotOptimize(response);
	}
	BSONBench::reportSocketBuffers(state, socket);
	setBytesProcessed(state, bytes);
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
		benchmark::DoNotOptimize(response);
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
		Document::Vector& documents = request.documents();
		documents.reserve(records.size());
		for (const auto& record: records)
			documents.push_back(BSONBench::toDocument(record));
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
		benchmark::DoNotOptimize(response);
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
		results.reserve(response.documents().size());
		for (const auto& pDocument: response.documents())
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
		benchmark::RegisterBenchmark(("BSONDocumentAccess_Base_" + name + "ReadAll").c_str(), [shape](benchmark::State& state) { documentAccessReadAll(state, shape); })
			->Unit(benchmark::kMicrosecond);
		benchmark::RegisterBenchmark(("BSONDocumentAccess_Base_" + name + "ReadWrite").c_str(), [shape](benchmark::State& state) { documentAccessReadWrite(state, shape); })
			->Unit(benchmark::kMicrosecond);
	}
	registerStructBenchmarks<Poco::DynamicStruct>("Sorted");
	registerStructBenchmarks<Poco::OrderedDynamicStruct>("Ordered");

	benchmark::RegisterBenchmark("BSONMessage_Base_Insert1000Send", messageInsertSend)
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONMessage_Base_Find10000Read", messageFindRead)
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONMessageAccess_Base_Find10000Ids", [](benchmark::State& state) { messageFindAccess(state, false); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONMessageAccess_Base_Find10000All", [](benchmark::State& state) { messageFindAccess(state, true); })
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
	benchmark::RegisterBenchmark("BSONDocumentLoopback_BaseOneWrite_Insert1000", [](benchmark::State& state) { documentLoopbackOneWrite(state, false); })
		->Unit(benchmark::kMicrosecond);
	benchmark::RegisterBenchmark("BSONDocumentLoopback_BaseOneWrite_Find10000", [](benchmark::State& state) { documentLoopbackOneWrite(state, true); })
		->Unit(benchmark::kMicrosecond);
	return true;
}


[[maybe_unused]] const bool BSON_BENCHMARKS_REGISTERED = registerBSONBenchmarks();


} // namespace
