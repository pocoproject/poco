//
// BSONBenchData.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "BSONBenchData.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Element.h"
#include "Poco/MongoDB/MessageHeader.h"
#include "Poco/BinaryWriter.h"
#include "Poco/Bugcheck.h"
#include "Poco/ByteOrder.h"
#include "Poco/Exception.h"
#include "Poco/Timespan.h"
#include <array>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <type_traits>
#include <typeinfo>


using Poco::Dynamic::Var;
using Poco::MongoDB::Array;
using Poco::MongoDB::Binary;
using Poco::MongoDB::Document;
using Poco::MongoDB::Element;
using Poco::MongoDB::ElementTraits;
using Poco::MongoDB::MessageHeader;
using Poco::MongoDB::NullValue;
using Poco::MongoDB::OpMsgMessage;


namespace BSONBench {
namespace {


constexpr Poco::Timestamp::TimeVal BASE_TIME = 1700000000000000;
constexpr int FLAT_MEMBER_COUNT = 40;
constexpr int FLAT_TYPE_COUNT = 8;
constexpr int DEEP_LEVEL_COUNT = 8;
constexpr int LONG_STRING_COUNT = 8;
constexpr std::size_t LONG_STRING_LENGTH = 4096;
constexpr std::size_t SHAPE_COUNT = std::size(ALL_SHAPES);


template <typename S>
S flat()
{
	S value;
	for (int k = 0; k < FLAT_MEMBER_COUNT; ++k)
	{
		const std::string name = "attribute" + std::to_string(k);
		switch (k % FLAT_TYPE_COUNT)
		{
		case 0:
			value[name] = static_cast<Poco::Int32>(k * 1000 + 7);
			break;
		case 1:
			value[name] = (static_cast<Poco::Int64>(k) << 33) | 5;
			break;
		case 2:
			value[name] = k * 1.25 + 0.5;
			break;
		case 3:
			value[name] = (k % 3 == 0);
			break;
		case 4:
			value[name] = stringAt(k, 16);
			break;
		case 5:
			value[name] = timestampAt(k);
			break;
		case 6:
			value[name] = stringAt(k, 40);
			break;
		default:
			if ((k / FLAT_TYPE_COUNT) % 2 == 0)
				value[name] = uuidAt(k);
			else
				value[name] = Var();
			break;
		}
	}
	return value;
}


template <typename S>
S level(int depth)
{
	S value;
	value["level"] = static_cast<Poco::Int32>(depth);
	value["name"] = stringAt(depth, 16);
	value["weight"] = depth + 0.25;
	value["flag"] = (depth % 2 == 0);
	if (depth < DEEP_LEVEL_COUNT - 1)
		value["child"] = level<S>(depth + 1);
	return value;
}


template <typename S>
S record(int i)
{
	S value;
	value["_id"] = static_cast<Poco::Int64>(1000000 + i);
	value["name"] = stringAt(i, 16);
	value["email"] = stringAt(i + 1, 24);
	value["age"] = static_cast<Poco::Int32>(20 + i % 50);
	value["score"] = i * 0.5 + 0.125;
	value["active"] = (i % 2 == 0);
	value["created"] = timestampAt(i);
	value["updated"] = timestampAt(i + 1);
	value["uuid"] = uuidAt(i);
	value["rating"] = i % 5 + 0.5;
	value["level"] = static_cast<Poco::Int32>(i % 10);
	value["balance"] = static_cast<Poco::Int64>(i) * 1000003;
	value["country"] = stringAt(i, 2);
	value["city"] = stringAt(i + 2, 12);
	value["notes"] = stringAt(i + 3, 64);
	value["verified"] = (i % 3 == 0);
	value["visits"] = static_cast<Poco::Int32>(i * 7);
	value["lastLogin"] = timestampAt(i + 2);

	S address;
	address["street"] = stringAt(i, 20);
	address["city"] = stringAt(i, 12);
	address["zip"] = stringAt(i, 5);
	address["country"] = stringAt(i, 2);
	address["lat"] = 46.05 + i * 0.001;
	address["lon"] = 14.5 + i * 0.001;
	value["address"] = address;

	std::vector<Var> items;
	items.reserve(RECORD_ITEM_COUNT);
	for (int j = 0; j < RECORD_ITEM_COUNT; ++j)
	{
		S item;
		item["sku"] = stringAt(i + j, 8);
		item["qty"] = static_cast<Poco::Int32>(j + 1);
		item["price"] = j * 2.5 + 0.99;
		item["description"] = stringAt(i + j, 24);
		items.emplace_back(item);
	}
	value["items"] = items;
	return value;
}


template <typename S>
S longStrings()
{
	S value;
	for (int k = 0; k < LONG_STRING_COUNT; ++k)
		value["text" + std::to_string(k)] = stringAt(k, LONG_STRING_LENGTH);
	return value;
}


template <typename S>
S item(int j)
{
	S value;
	value["_id"] = static_cast<Poco::Int64>(j);
	value["name"] = stringAt(j, 20);
	value["value"] = j * 0.01;
	value["count"] = static_cast<Poco::Int32>(j % 1000);
	value["active"] = (j % 3 != 0);
	return value;
}


template <typename S>
S array()
{
	std::vector<Var> items;
	items.reserve(ITEM_COUNT);
	for (std::size_t j = 0; j < ITEM_COUNT; ++j)
		items.emplace_back(item<S>(static_cast<int>(j)));
	S value;
	value["items"] = items;
	return value;
}


template <typename S>
S makeShape(Shape shape)
{
	switch (shape)
	{
	case Shape::FLAT:
		return flat<S>();
	case Shape::DEEP:
		return level<S>(0);
	case Shape::RECORD:
		return record<S>(0);
	case Shape::LONG_STRINGS:
		return longStrings<S>();
	case Shape::ARRAY:
		return array<S>();
	default:
		throw Poco::InvalidArgumentException("Unknown shape");
	}
}


template <typename Add>
void addValue(const std::string& name, const Var& value, Add add);


Array::Ptr toArray(const std::string& name, const std::vector<Var>& values)
{
	Array::Ptr pArray = new Array;
	pArray->reserve(values.size());
	for (const auto& value: values)
		addValue(name, value, [&pArray](const auto& converted) { pArray->add(converted); });
	return pArray;
}


template <typename Add>
void addValue(const std::string& name, const Var& value, Add add)
	// Calls add with the BSON value of value; name is the member that the error message names.
{
	const std::type_info& type = value.type();
	if (value.isEmpty())
		add(NullValue());
	else if (type == typeid(Poco::Int32))
		add(value.extract<Poco::Int32>());
	else if (type == typeid(Poco::Int64))
		add(value.extract<Poco::Int64>());
	else if (type == typeid(double))
		add(value.extract<double>());
	else if (type == typeid(bool))
		add(value.extract<bool>());
	else if (type == typeid(std::string))
		add(value.extract<std::string>());
	else if (type == typeid(Poco::Timestamp))
		add(value.extract<Poco::Timestamp>());
	else if (type == typeid(Poco::UUID))
		add(Binary::Ptr(new Binary(value.extract<Poco::UUID>())));
	else if (type == typeid(Poco::DynamicStruct))
		add(toDocument(value.extract<Poco::DynamicStruct>()));
	else if (type == typeid(Poco::OrderedDynamicStruct))
		add(toDocument(value.extract<Poco::OrderedDynamicStruct>()));
	else if (type == typeid(std::vector<Var>))
		add(toArray(name, value.extract<std::vector<Var>>()));
	else
		throw Poco::BadCastException("Member " + name + " has a type that BSON conversion does not support");
}


template <typename S>
void assignValue(const Element& element, Var& target)
{
	switch (element.type())
	{
	case ElementTraits<double>::TypeId:
		target = valueOf<double>(element);
		break;
	case ElementTraits<std::string>::TypeId:
		target = valueOf<std::string>(element);
		break;
	case ElementTraits<Document::Ptr>::TypeId:
		{
			S child;
			fromDocument(*valueOf<Document::Ptr>(element), child);
			target = child;
		}
		break;
	case ElementTraits<Array::Ptr>::TypeId:
		{
			const Array& array = *valueOf<Array::Ptr>(element);
			std::vector<Var> items;
			items.reserve(array.size());
			for (std::size_t i = 0; i < array.size(); ++i)
			{
				items.emplace_back();
				assignValue<S>(*array.get(i), items.back());
			}
			target = items;
		}
		break;
	case ElementTraits<Binary::Ptr>::TypeId:
		{
			const Binary& binary = *valueOf<Binary::Ptr>(element);
			if (binary.subtype() != Binary::SUBTYPE_UUID)
				throw Poco::BadCastException("Element " + element.name() + " is binary data that is not a UUID");
			target = binary.uuid();
		}
		break;
	case ElementTraits<bool>::TypeId:
		target = valueOf<bool>(element);
		break;
	case ElementTraits<Poco::Timestamp>::TypeId:
		target = valueOf<Poco::Timestamp>(element);
		break;
	case ElementTraits<NullValue>::TypeId:
		target.clear();
		break;
	case ElementTraits<Poco::Int32>::TypeId:
		target = valueOf<Poco::Int32>(element);
		break;
	case ElementTraits<Poco::Int64>::TypeId:
		target = valueOf<Poco::Int64>(element);
		break;
	default:
		throw Poco::BadCastException("Element " + element.name() + " has a BSON type that the conversion does not support");
	}
}


} // namespace


const char* shapeName(Shape shape)
{
	switch (shape)
	{
	case Shape::FLAT:
		return "Flat";
	case Shape::DEEP:
		return "Deep";
	case Shape::RECORD:
		return "Record";
	case Shape::LONG_STRINGS:
		return "LongStrings";
	case Shape::ARRAY:
		return "Array10k";
	default:
		throw Poco::InvalidArgumentException("Unknown shape");
	}
}


Poco::Timestamp timestampAt(int i)
{
	return Poco::Timestamp(BASE_TIME + static_cast<Poco::Timestamp::TimeVal>(i) * 1000);
}


Poco::UUID uuidAt(int i)
{
	constexpr int UUID_SIZE = 16;
	char bytes[UUID_SIZE];
	for (int k = 0; k < UUID_SIZE; ++k)
		bytes[k] = static_cast<char>((i * 31 + k * 7) & 0xFF);
	Poco::UUID uuid;
	uuid.copyFrom(bytes);
	return uuid;
}


std::string stringAt(int i, std::size_t length)
{
	constexpr std::size_t LETTER_COUNT = 26;
	std::string result(length, '\0');
	for (std::size_t k = 0; k < length; ++k)
		result[k] = static_cast<char>('a' + (static_cast<std::size_t>(i) + k) % LETTER_COUNT);
	return result;
}


template <typename S>
const S& structInput(Shape shape)
{
	static const std::array<S, SHAPE_COUNT> inputs{
		makeShape<S>(Shape::FLAT),
		makeShape<S>(Shape::DEEP),
		makeShape<S>(Shape::RECORD),
		makeShape<S>(Shape::LONG_STRINGS),
		makeShape<S>(Shape::ARRAY)
	};
	return inputs[static_cast<std::size_t>(shape)];
}


template <typename S>
std::string structBytes(Shape shape)
{
	// The bytes of the ordered struct are those of documentInput(), which is converted from it.
	if constexpr (std::is_same_v<S, Poco::OrderedDynamicStruct>)
		return bytesInput(shape);
	else
		return encode(*toDocument(structInput<S>(shape)));
}


const Document& documentInput(Shape shape)
{
	static const std::array<Document::Ptr, SHAPE_COUNT> documents = []
	{
		std::array<Document::Ptr, SHAPE_COUNT> result;
		for (Shape s: ALL_SHAPES)
			result[static_cast<std::size_t>(s)] = toDocument(structInput<Poco::OrderedDynamicStruct>(s));
		return result;
	}();
	return *documents[static_cast<std::size_t>(shape)];
}


const std::string& bytesInput(Shape shape)
{
	static const std::array<std::string, SHAPE_COUNT> bytes = []
	{
		std::array<std::string, SHAPE_COUNT> result;
		for (Shape s: ALL_SHAPES)
			result[static_cast<std::size_t>(s)] = encode(documentInput(s));
		return result;
	}();
	return bytes[static_cast<std::size_t>(shape)];
}


template <typename S>
const std::vector<S>& insertStructs()
{
	static const std::vector<S> records = []
	{
		std::vector<S> result;
		result.reserve(RECORD_COUNT);
		for (std::size_t i = 0; i < RECORD_COUNT; ++i)
		{
			result.emplace_back();
			result.back() = record<S>(static_cast<int>(i));
		}
		return result;
	}();
	return records;
}


const Document::Vector& insertDocuments()
{
	static const Document::Vector documents = []
	{
		Document::Vector result;
		result.reserve(RECORD_COUNT);
		for (const auto& value: insertStructs<Poco::OrderedDynamicStruct>())
			result.push_back(toDocument(value));
		return result;
	}();
	return documents;
}


const std::string& insertResponseMessage()
{
	static const std::string bytes = []
	{
		OpMsgMessage response;
		response.body()
			.add("n", static_cast<Poco::Int32>(RECORD_COUNT))
			.add("ok", 1.0);
		return messageBytes(response);
	}();
	return bytes;
}


const std::string& findResponseMessage()
{
	static const std::string bytes = []
	{
		OpMsgMessage response;
		Document& cursor = response.body().addNewDocument("cursor");
		Array& batch = cursor.addNewArray("firstBatch");
		batch.reserve(ITEM_COUNT);
		for (std::size_t j = 0; j < ITEM_COUNT; ++j)
			batch.add(toDocument(item<Poco::OrderedDynamicStruct>(static_cast<int>(j))));
		cursor.add("id", static_cast<Poco::Int64>(0));
		cursor.add("ns", std::string(DATABASE_NAME) + "." + COLLECTION_NAME);
		response.body().add("ok", 1.0);
		return messageBytes(response);
	}();
	return bytes;
}


std::string encode(const Document& document)
{
	std::ostringstream ostr;
	Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	document.write(writer);
	return ostr.str();
}


std::string messageBytes(OpMsgMessage& message)
{
	std::ostringstream ostr;
	message.send(ostr);
	return ostr.str();
}


template <typename S>
Document::Ptr toDocument(const S& value)
{
	Document::Ptr pDocument = new Document;
	pDocument->reserve(value.size());
	for (const auto& [name, member]: value)
		addValue(name, member, [&pDocument, &name](const auto& converted) { pDocument->add(name, converted); });
	return pDocument;
}


template <typename S>
void fromDocument(const Document& document, S& value)
{
	std::vector<std::string> names;
	document.elementNames(names);
	for (const auto& name: names)
		assignValue<S>(*document.get(name), value[name]);
}


void setBytesProcessed(benchmark::State& state, std::size_t size)
{
	state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) * static_cast<std::int64_t>(size));
}


Poco::Net::StreamSocket connectSocket(const Poco::Net::SocketAddress& address, int bufferSize, bool noDelay)
{
	Poco::Net::StreamSocket socket(address.family());
	if (bufferSize > 0)
	{
		// Before connecting, so that the window scale of the connection can use the receive buffer.
		socket.setSendBufferSize(bufferSize);
		socket.setReceiveBufferSize(bufferSize);
	}
	socket.connect(address);
	if (noDelay)
		socket.setNoDelay(true);
	return socket;
}


void reportSocketBuffers(benchmark::State& state, const Poco::Net::StreamSocket& socket)
{
	state.counters["sndbuf"] = benchmark::Counter(static_cast<double>(socket.getSendBufferSize()));
	state.counters["rcvbuf"] = benchmark::Counter(static_cast<double>(socket.getReceiveBufferSize()));
}


void sendAll(Poco::Net::StreamSocket& socket, std::span<const char> bytes)
{
	std::size_t sent = 0;
	while (sent < bytes.size())
		sent += static_cast<std::size_t>(socket.sendBytes(bytes.data() + sent, static_cast<int>(bytes.size() - sent)));
}


bool receiveAll(Poco::Net::StreamSocket& socket, std::span<char> buffer)
{
	std::size_t received = 0;
	while (received < buffer.size())
	{
		const int n = socket.receiveBytes(buffer.data() + received, static_cast<int>(buffer.size() - received));
		if (n <= 0)
			return false;
		received += static_cast<std::size_t>(n);
	}
	return true;
}


bool receiveMessage(Poco::Net::StreamSocket& socket, std::string& message)
{
	// The header has its own buffer: message is resized only to its final length, which keeps its storage without refilling it.
	char header[MessageHeader::MSG_HEADER_SIZE];
	if (!receiveAll(socket, header))
		return false;
	Poco::Int32 length = 0;
	std::memcpy(&length, header, sizeof(length));
	length = Poco::ByteOrder::fromLittleEndian(length);
	if (length < MessageHeader::MSG_HEADER_SIZE)
		return false;
	message.resize(static_cast<std::size_t>(length));
	std::memcpy(message.data(), header, sizeof(header));
	return receiveAll(socket, std::span<char>(message).subspan(sizeof(header)));
}


DiscardOutputStream::DiscardOutputStream():
	std::ostream(&_buffer)
{
}


std::streamsize DiscardOutputStream::Buffer::xsputn(const char_type*, std::streamsize count)
{
	return count;
}


DiscardOutputStream::Buffer::int_type DiscardOutputStream::Buffer::overflow(int_type ch)
{
	return traits_type::not_eof(ch);
}


LoopbackServer::LoopbackServer(std::string response, int bufferSize):
	_response(std::move(response)),
	_socket(listenOnLoopback(bufferSize)),
	_thread(&LoopbackServer::run, this)
{
}


LoopbackServer::~LoopbackServer()
{
	_stop = true;
	try
	{
		_thread.join();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


Poco::Net::SocketAddress LoopbackServer::address() const
{
	return _socket.address();
}


Poco::Net::ServerSocket LoopbackServer::listenOnLoopback(int bufferSize)
{
	const Poco::Net::SocketAddress address("127.0.0.1", 0);
	Poco::Net::ServerSocket socket;
	if (bufferSize > 0)
	{
		// Before listening, so that the accepted connection inherits them.
		socket.init(address.af());
		socket.setSendBufferSize(bufferSize);
		socket.setReceiveBufferSize(bufferSize);
	}
	socket.bind(address, true);
	socket.listen();
	return socket;
}


void LoopbackServer::run()
{
	// Accepting waits in intervals, so that a server that no client connects to still stops.
	const Poco::Timespan acceptInterval(100 * Poco::Timespan::MILLISECONDS);
	try
	{
		while (!_stop)
		{
			if (_socket.poll(acceptInterval, Poco::Net::Socket::SELECT_READ))
			{
				Poco::Net::StreamSocket connection = _socket.acceptConnection();
				connection.setNoDelay(true);
				serve(connection);
				return;
			}
		}
	}
	catch (const Poco::IOException&)
	{
		// The client closed or reset its connection; the server has nothing left to answer.
	}
}


void LoopbackServer::serve(Poco::Net::StreamSocket& connection) const
{
	std::string request;
	while (receiveMessage(connection, request))
		sendAll(connection, _response);
}


template const Poco::DynamicStruct& structInput<Poco::DynamicStruct>(Shape shape);
template const Poco::OrderedDynamicStruct& structInput<Poco::OrderedDynamicStruct>(Shape shape);
template std::string structBytes<Poco::DynamicStruct>(Shape shape);
template std::string structBytes<Poco::OrderedDynamicStruct>(Shape shape);
template const std::vector<Poco::DynamicStruct>& insertStructs<Poco::DynamicStruct>();
template const std::vector<Poco::OrderedDynamicStruct>& insertStructs<Poco::OrderedDynamicStruct>();
template Document::Ptr toDocument<Poco::DynamicStruct>(const Poco::DynamicStruct& value);
template Document::Ptr toDocument<Poco::OrderedDynamicStruct>(const Poco::OrderedDynamicStruct& value);
template void fromDocument<Poco::DynamicStruct>(const Document& document, Poco::DynamicStruct& value);
template void fromDocument<Poco::OrderedDynamicStruct>(const Document& document, Poco::OrderedDynamicStruct& value);


} // namespace BSONBench
