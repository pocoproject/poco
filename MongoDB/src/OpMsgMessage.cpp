//
// OpMsgMessage.cpp
//
// Library: MongoDB
// Package: MongoDB
// Module:  OpMsgMessage
//
// Copyright (c) 2022, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//

#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/MongoDB/MessageHeader.h"
#include "Poco/BSON/Format.h"
#include "Poco/BinaryReader.h"
#include "Poco/Exception.h"
#include "Poco/MemoryStream.h"
#include "Poco/Net/StreamSocket.h"
#include <algorithm>
#include <array>
#include <istream>
#include <map>
#include <optional>
#include <ostream>
#include <utility>

#define POCO_MONGODB_DUMP	false

#if POCO_MONGODB_DUMP
#include "Poco/Logger.h"
#include <iostream>
#endif

namespace Poco::MongoDB {

// Query and write
const std::string OpMsgMessage::CMD_INSERT { "insert"s };
const std::string OpMsgMessage::CMD_DELETE { "delete"s };
const std::string OpMsgMessage::CMD_UPDATE { "update"s };
const std::string OpMsgMessage::CMD_FIND { "find"s };
const std::string OpMsgMessage::CMD_FIND_AND_MODIFY { "findAndModify"s };
const std::string OpMsgMessage::CMD_BULK_WRITE { "bulkWrite"s };
const std::string OpMsgMessage::CMD_GET_MORE { "getMore"s };

// Aggregation
const std::string OpMsgMessage::CMD_AGGREGATE { "aggregate"s };
const std::string OpMsgMessage::CMD_COUNT { "count"s };
const std::string OpMsgMessage::CMD_DISTINCT { "distinct"s };

// Replication and administration
const std::string OpMsgMessage::CMD_HELLO { "hello"s };
const std::string OpMsgMessage::CMD_REPL_SET_GET_STATUS { "replSetGetStatus"s };
const std::string OpMsgMessage::CMD_REPL_SET_GET_CONFIG { "replSetGetConfig"s };

const std::string OpMsgMessage::CMD_CREATE { "create"s };
const std::string OpMsgMessage::CMD_CREATE_INDEXES { "createIndexes"s };
const std::string OpMsgMessage::CMD_DROP_INDEXES { "dropIndexes"s };
const std::string OpMsgMessage::CMD_DROP { "drop"s };
const std::string OpMsgMessage::CMD_DROP_DATABASE { "dropDatabase"s };
const std::string OpMsgMessage::CMD_KILL_CURSORS { "killCursors"s };
const std::string OpMsgMessage::CMD_LIST_DATABASES { "listDatabases"s };
const std::string OpMsgMessage::CMD_LIST_INDEXES { "listIndexes"s };
const std::string OpMsgMessage::CMD_LIST_COLLECTIONS { "listCollections"s };
const std::string OpMsgMessage::CMD_RENAME_COLLECTION { "renameCollection"s };
const std::string OpMsgMessage::CMD_COLL_MOD { "collMod"s };
const std::string OpMsgMessage::CMD_GET_PARAMETER { "getParameter"s };
const std::string OpMsgMessage::CMD_SET_PARAMETER { "setParameter"s };

// Diagnostic
const std::string OpMsgMessage::CMD_BUILD_INFO { "buildInfo"s };
const std::string OpMsgMessage::CMD_DB_STATS { "dbStats"s };
const std::string OpMsgMessage::CMD_HOST_INFO { "hostInfo"s };
const std::string OpMsgMessage::CMD_PING { "ping"s };
const std::string OpMsgMessage::CMD_SERVER_STATUS { "serverStatus"s };
const std::string OpMsgMessage::CMD_CONNECTION_STATUS { "connectionStatus"s };
const std::string OpMsgMessage::CMD_EXPLAIN { "explain"s };
const std::string OpMsgMessage::CMD_LIST_COMMANDS { "listCommands"s };
const std::string OpMsgMessage::CMD_GET_LOG { "getLog"s };

// Authentication
const std::string OpMsgMessage::CMD_SASL_START { "saslStart"s };
const std::string OpMsgMessage::CMD_SASL_CONTINUE { "saslContinue"s };


[[nodiscard]] static const std::string& commandIdentifier(const std::string& command);
	/// Commands have different names for the payload that is sent in a separate section


static const std::string keyDb			{ "$db"s };
static const std::string keyCollection	{ "collection"s };
static const std::string keyCursor		{ "cursor"s };
static const std::string keyOk			{ "ok"s };
static const std::string keyFirstBatch	{ "firstBatch"s };
static const std::string keyNextBatch	{ "nextBatch"s };
static const std::string keyBatchSize	{ "batchSize"s };
static const std::string keyWriteConcern	{ "writeConcern"s };
static const std::string keyW			{ "w"s };

constexpr static Poco::UInt8 PAYLOAD_TYPE_0 { 0 };
constexpr static Poco::UInt8 PAYLOAD_TYPE_1 { 1 };

// The flags follow the header; the sections follow the flags.
constexpr static std::size_t FLAGS_OFFSET { MessageHeader::MSG_HEADER_SIZE };
constexpr static std::size_t SECTIONS_OFFSET { FLAGS_OFFSET + BSON::Impl::INT32_SIZE };

// Smallest message that can be parsed: the header and the flags.
constexpr static Poco::Int32 OP_MSG_MIN_SIZE { SECTIONS_OFFSET };

// The server rejects a larger document in a document sequence: a write command
// statement may exceed maxBsonObjectSize by 16 KiB.
constexpr static Poco::Int32 MAX_SEQUENCE_DOCUMENT_SIZE { BSON_MAX_DOCUMENT_SIZE + 16 * 1024 };

// The level of the documents of cursor.firstBatch and cursor.nextBatch in the body.
constexpr static int BATCH_DOCUMENT_LEVEL { 3 };

// The body of a message that was neither sent nor received: the size and the terminator.
constexpr static std::array<char, BSON::MIN_DOCUMENT_SIZE> EMPTY_DOCUMENT { static_cast<char>(BSON::MIN_DOCUMENT_SIZE), '\0', '\0', '\0', '\0' };

static_assert(!BSON::IsDocumentSource<Document&> && !BSON::IsDocumentSource<const Document&>,
	"Document must not satisfy IsDocumentSource, so that addDocument(const Document&) takes it");


[[noreturn]] static void throwDocumentTooLarge(std::size_t size)
{
	throw Poco::InvalidArgumentException("MongoDB document of " + std::to_string(size) +
		" bytes exceeds the maximum of " + std::to_string(MAX_SEQUENCE_DOCUMENT_SIZE) + " bytes");
}


[[noreturn]] static void throwMessageTooLarge(std::size_t size)
{
	throw Poco::InvalidArgumentException("MongoDB request of " + std::to_string(size) +
		" bytes exceeds the maximum message size of " + std::to_string(MAX_MESSAGE_SIZE_BYTES) + " bytes");
}


[[nodiscard]] static bool isZero(const BSON::ElementView& element)
	/// Returns true if element is a number equal to 0.
{
	switch (element.type())
	{
	case BSON::ElementType::INT32:
		return element.extract<Poco::Int32>() == 0;
	case BSON::ElementType::INT64:
		return element.extract<Poco::Int64>() == 0;
	case BSON::ElementType::DOUBLE:
		return element.extract<double>() == 0.0;
	default:
		return false;
	}
}


[[nodiscard]] static bool hasUnacknowledgedWriteConcern(const BSON::DocumentView& body)
	/// Returns true if body has exactly one writeConcern, a document whose w is a number equal to 0.
{
	int count = 0;
	bool unacknowledged = false;
	for (const BSON::ElementView element: body)
	{
		if (element.name() != keyWriteConcern)
			continue;
		++count;
		if (element.type() == BSON::ElementType::DOCUMENT)
		{
			const std::optional<BSON::ElementView> w = element.extract<BSON::DocumentView>().find(keyW);
			unacknowledged = w.has_value() && isZero(*w);
		}
		else unacknowledged = false;
	}
	return count == 1 && unacknowledged;
}


static void appendBatchViews(const BSON::DocumentView& body, std::vector<BSON::DocumentView>& views)
	/// Appends the documents of cursor.firstBatch, or else cursor.nextBatch, of body to views.
{
	// Every element is walked instead of found with find(), so that each top-level element is checked.
	std::optional<BSON::ElementView> cursor;
	for (const BSON::ElementView element: body)
	{
		if (!cursor.has_value() && element.name() == keyCursor)
			cursor = element;
	}
	if (!cursor.has_value() || cursor->type() != BSON::ElementType::DOCUMENT)
		return;

	std::optional<BSON::ElementView> firstBatch;
	std::optional<BSON::ElementView> nextBatch;
	for (const BSON::ElementView element: cursor->extract<BSON::DocumentView>())
	{
		if (!firstBatch.has_value() && element.name() == keyFirstBatch)
			firstBatch = element;
		else if (!nextBatch.has_value() && element.name() == keyNextBatch)
			nextBatch = element;
	}
	std::optional<BSON::ElementView> batch;
	if (firstBatch.has_value() && firstBatch->type() == BSON::ElementType::ARRAY)
		batch = firstBatch;
	else if (nextBatch.has_value() && nextBatch->type() == BSON::ElementType::ARRAY)
		batch = nextBatch;
	if (!batch.has_value())
		return;

	for (const BSON::ElementView element: batch->extract<BSON::ArrayView>())
	{
		if (element.type() == BSON::ElementType::DOCUMENT)
			views.push_back(element.extract<BSON::DocumentView>());
	}
}


[[noreturn]] static void rethrowSocketException(const std::string& message)
	/// Rethrows the current exception; a Poco::Exception other than IOException and
	/// TimeoutException is nested in an IOException with message.
{
	try
	{
		throw;
	}
	catch (const Poco::IOException&)
	{
		throw;
	}
	catch (const Poco::TimeoutException&)
	{
		throw;
	}
	catch (const Poco::Exception& e)
	{
		throw Poco::IOException(message, e);
	}
}


[[nodiscard]] static std::size_t receiveSome(std::istream& istr, char* data, std::size_t length)
	/// Receives up to length bytes; returns 0 at the end of the stream.
{
	istr.read(data, static_cast<std::streamsize>(length));
	return static_cast<std::size_t>(istr.gcount());
}


[[nodiscard]] static std::size_t receiveSome(Poco::Net::StreamSocket& socket, char* data, std::size_t length)
	/// Receives up to length bytes; returns 0 if the peer closed the connection.
{
	try
	{
		const int count = socket.receiveBytes(data, static_cast<int>(length));
		return count > 0 ? static_cast<std::size_t>(count) : 0;
	}
	catch (...)
	{
		rethrowSocketException("Failed to receive the MongoDB response");
	}
}


template <typename S>
static void receiveExactly(S& source, char* message, std::size_t offset, std::size_t end)
	/// Receives the bytes of message from offset to end.
{
	while (offset < end)
	{
		const std::size_t count = receiveSome(source, message + offset, end - offset);
		if (count == 0)
		{
			throw Poco::IOException("Incomplete MongoDB message: expected " + std::to_string(end) +
				" bytes, received " + std::to_string(offset));
		}
		offset += count;
	}
}


OpMsgMessage::OpMsgMessage() :
	Message(MessageHeader::OP_MSG)
{
}


OpMsgMessage::OpMsgMessage(const std::string& databaseName, const std::string& collectionName, UInt32 flags) :
	Message(MessageHeader::OP_MSG),
	_databaseName(databaseName),
	_collectionName(collectionName),
	_flags(flags)
{
}


OpMsgMessage::OpMsgMessage(const OpMsgMessage& other):
	Message(other),
	_databaseName(other._databaseName),
	_collectionName(other._collectionName),
	_flags(other._flags),
	_commandName(other._commandName),
	_acknowledged(other._acknowledged),
	_body(other._body),
	_documents(other._documents),
	_decoded(other._decoded),
	_documentCount(other._documentCount),
	_documentViews(other._documentViews),
	_sequenceViewCount(other._sequenceViewCount),
	_bodyOffset(other._bodyOffset),
	_bodySize(other._bodySize),
	_content(other._content)
{
	_bodyElements.appendRaw(other._bodyElements.bytes());
	_sequence.appendRaw(other._sequence.bytes());
	_encoded.appendRaw(other._encoded.bytes());
	if (other._content == Content::RECEIVED)
	{
		// Neither message may receive into the bytes that both hold.
		_received = other._received;
		_receivedShared = true;
		other._receivedShared = true;
	}
}


OpMsgMessage::OpMsgMessage(OpMsgMessage&& other) noexcept:
	Message(other),
	_databaseName(std::move(other._databaseName)),
	_collectionName(std::move(other._collectionName)),
	_flags(other._flags),
	_commandName(std::move(other._commandName)),
	_acknowledged(other._acknowledged),
	_body(std::move(other._body)),
	_documents(std::move(other._documents)),
	_decoded(other._decoded),
	_bodyElements(std::move(other._bodyElements)),
	_sequence(std::move(other._sequence)),
	_documentCount(other._documentCount),
	_encoded(std::move(other._encoded)),
	_received(std::move(other._received)),
	_receivedShared(other._receivedShared),
	_documentViews(std::move(other._documentViews)),
	_sequenceViewCount(other._sequenceViewCount),
	_bodyOffset(other._bodyOffset),
	_bodySize(other._bodySize),
	_content(other._content)
{
	other.clear();
	other._databaseName.clear();
	other._collectionName.clear();
}


OpMsgMessage::~OpMsgMessage() = default;


OpMsgMessage& OpMsgMessage::operator = (const OpMsgMessage& other)
{
	// OpMsgCursor::next() returns the same message each time, so callers assign it to itself.
	if (this != &other)
	{
		OpMsgMessage copy(other);
		swap(copy);
	}
	return *this;
}


OpMsgMessage& OpMsgMessage::operator = (OpMsgMessage&& other) noexcept
{
	OpMsgMessage moved(std::move(other));
	swap(moved);
	return *this;
}


void OpMsgMessage::swap(OpMsgMessage& other) noexcept
{
	std::swap(_header, other._header);
	_databaseName.swap(other._databaseName);
	_collectionName.swap(other._collectionName);
	std::swap(_flags, other._flags);
	_commandName.swap(other._commandName);
	std::swap(_acknowledged, other._acknowledged);
	_body.swap(other._body);
	_documents.swap(other._documents);
	std::swap(_decoded, other._decoded);
	std::swap(_bodyElements, other._bodyElements);
	std::swap(_sequence, other._sequence);
	std::swap(_documentCount, other._documentCount);
	std::swap(_encoded, other._encoded);
	_received.swap(other._received);
	std::swap(_receivedShared, other._receivedShared);
	_documentViews.swap(other._documentViews);
	std::swap(_sequenceViewCount, other._sequenceViewCount);
	std::swap(_bodyOffset, other._bodyOffset);
	std::swap(_bodySize, other._bodySize);
	std::swap(_content, other._content);
}


const std::string& OpMsgMessage::databaseName() const
{
	return _databaseName;
}


const std::string& OpMsgMessage::collectionName() const
{
	return _collectionName;
}


void OpMsgMessage::setCommandName(const std::string& command)
{
	setCommandName(command, _collectionName);
}


void OpMsgMessage::setCommandName(const std::string& command, const std::string& collection)
{
	decodeReceived();
	_commandName = command;
	_body.clear();
	_bodyElements.clear();
	if (!_acknowledged)
	{
		_acknowledged = true;
		_flags &= ~MSG_MORE_TO_COME;
	}
	// The Documents of a received message are not part of a request.
	_documents.clear();
	if (commandIdentifier(_commandName).empty())
	{
		_sequence.clear();
		_documentCount = 0;
	}

	// IMPORTANT: Command name must be first
	if (collection.empty())
	{
		// Collection is not specified. It is assumed that this particular command does
		// not need it.
		_body.add(_commandName, static_cast<Int32>(1));
	}
	else
	{
		_body.add(_commandName, collection);
	}
	_body.add(keyDb, _databaseName);
}


void OpMsgMessage::setCursor(Poco::Int64 cursorID, Poco::Int32 batchSize, const std::string& collection)
{
	decodeReceived();
	_commandName = OpMsgMessage::CMD_GET_MORE;
	_body.clear();
	_bodyElements.clear();
	_documents.clear();
	_sequence.clear();
	_documentCount = 0;

	// IMPORTANT: Command name must be first
	_body.add(_commandName, cursorID);
	_body.add(keyDb, _databaseName);
	_body.add(keyCollection, collection);
	if (batchSize > 0)
	{
		_body.add(keyBatchSize, batchSize);
	}
}


const std::string& OpMsgMessage::commandName() const
{
	return _commandName;
}


void OpMsgMessage::setAcknowledgedRequest(bool ack)
{
	decodeReceived();
	if (commandIdentifier(_commandName).empty() && _commandName != CMD_CREATE_INDEXES)
		return;

	_acknowledged = ack;

	auto writeConcern = _body.get<Document::Ptr>(keyWriteConcern, nullptr);
	if (writeConcern != nullptr)
		writeConcern->remove(keyW);

	if (ack)
	{
		_flags = _flags & (~MSG_MORE_TO_COME);
	}
	else
	{
		_flags = _flags | MSG_MORE_TO_COME;
		if (writeConcern == nullptr)
			_body.addNewDocument(keyWriteConcern).add(keyW, 0);
		else
			writeConcern->add(keyW, 0);
	}

}


bool OpMsgMessage::acknowledgedRequest() const
{
	return _acknowledged;
}


UInt32 OpMsgMessage::flags() const
{
	return _flags;
}


BSON::Writer& OpMsgMessage::bodyWriter()
{
	return _bodyElements;
}


void OpMsgMessage::addDocument(const Document& document)
{
	const std::size_t start = _sequence.size();
	document.write(_sequence);
	documentAdded(start);
}


void OpMsgMessage::addDocuments(std::span<const char> bytes)
{
	const std::size_t start = _sequence.size();
	const std::size_t count = _documentCount;
	try
	{
		std::size_t offset = 0;
		while (offset < bytes.size())
		{
			const BSON::DocumentView document(bytes.subspan(offset));
			addDocument(document);
			offset += document.size();
		}
	}
	catch (...)
	{
		_sequence.truncate(start);
		_documentCount = count;
		throw;
	}
}


void OpMsgMessage::documentAdded(std::size_t start)
{
	const std::size_t size = _sequence.size() - start;
	if (size > MAX_SEQUENCE_DOCUMENT_SIZE)
	{
		_sequence.truncate(start);
		throwDocumentTooLarge(size);
	}
	++_documentCount;
}


BSON::DocumentView OpMsgMessage::bodyView() const
{
	switch (_content)
	{
	case Content::SENT:
		return BSON::DocumentView(_encoded.bytes().data() + _bodyOffset, _bodySize);
	case Content::RECEIVED:
		return BSON::DocumentView(_received->begin() + _bodyOffset, _bodySize);
	default:
		return BSON::DocumentView(EMPTY_DOCUMENT);
	}
}


std::shared_ptr<const Poco::Buffer<char>> OpMsgMessage::receivedBytes() const
{
	if (_content != Content::RECEIVED)
		return nullptr;
	_receivedShared = true;
	return _received;
}


std::span<const BSON::DocumentView> OpMsgMessage::documentViews() const
{
	return _documentViews;
}


Document& OpMsgMessage::body()
{
	decodeReceived();
	return _body;
}


const Document& OpMsgMessage::body() const
{
	decodeReceived();
	return _body;
}


const Document::Vector& OpMsgMessage::responseDocuments() const
{
	decodeReceived();
	return _documents;
}


bool OpMsgMessage::responseOk() const
{
	Poco::Int64 ok {false};
	if (_content == Content::RECEIVED)
	{
		const std::optional<BSON::ElementView> element = bodyView().find(keyOk);
		if (element.has_value())
			ok = element->convert<Poco::Int64>();
	}
	else if (_body.exists(keyOk))
	{
		ok = _body.getInteger(keyOk);
	}
	return (ok != 0);
}


void OpMsgMessage::clear()
{
	_flags = MSG_FLAGS_DEFAULT;
	_commandName.clear();
	_acknowledged = true;
	_body.clear();
	_documents.clear();
	_decoded = false;
	_bodyElements.clear();
	_sequence.clear();
	_documentCount = 0;
	_encoded.clear();
	// Bytes that were handed out are never written again.
	if (_receivedShared)
	{
		_received.reset();
		_receivedShared = false;
	}
	else if (_received != nullptr)
	{
		_received->resize(0);
	}
	_documentViews.clear();
	_sequenceViewCount = 0;
	_bodyOffset = 0;
	_bodySize = 0;
	_content = Content::NONE;
}


void OpMsgMessage::send(std::ostream& ostr)
{
	assemble({});
	const std::span<const char> message = _encoded.bytes();
	ostr.write(message.data(), static_cast<std::streamsize>(message.size()));
	ostr.flush();
}


void OpMsgMessage::send(Poco::Net::StreamSocket& socket)
{
	send(socket, {});
}


void OpMsgMessage::send(Poco::Net::StreamSocket& socket, std::span<const char> element)
{
	assemble(element);
	const std::span<const char> message = _encoded.bytes();
	try
	{
		std::size_t sent = 0;
		while (sent < message.size())
		{
			const int count = socket.sendBytes(message.data() + sent, static_cast<int>(message.size() - sent));
			if (count <= 0)
				throw Poco::IOException("Failed to send the MongoDB request");
			sent += static_cast<std::size_t>(count);
		}
	}
	catch (...)
	{
		rethrowSocketException("Failed to send the MongoDB request");
	}
}


void OpMsgMessage::read(std::istream& istr)
{
	receive(istr);
}


void OpMsgMessage::read(Poco::Net::StreamSocket& socket)
{
	receive(socket);
}


void OpMsgMessage::assemble(std::span<const char> element)
{
	decodeReceived();
	_encoded.clear();
	_documentViews.clear();
	_sequenceViewCount = 0;
	_content = Content::NONE;

	if (_flags & MSG_CHECKSUM_PRESENT)
		throw Poco::InvalidArgumentException("MongoDB message checksums are not supported");

	// The header and the flags are patched in once the message is complete.
	static constexpr std::array<char, SECTIONS_OFFSET> ZEROS {};
	_encoded.appendRaw(ZEROS);
	_encoded.patchInt32(FLAGS_OFFSET, static_cast<Poco::Int32>(_flags));

	_encoded.appendByte(static_cast<char>(PAYLOAD_TYPE_0));
	const std::size_t bodyOffset = _encoded.size();
	_body.write(_encoded);
	// The raw elements follow the elements of _body; endDocument() writes the terminator again.
	_encoded.truncate(_encoded.size() - 1);
	_encoded.appendRaw(_bodyElements.bytes());
	_encoded.appendRaw(element);
	_encoded.endDocument(bodyOffset);
	const std::size_t bodySize = _encoded.size() - bodyOffset;

	if (_sequence.size() != 0)
		appendSequence();

	// The server closes the connection instead of replying to a larger message.
	if (_encoded.size() > MAX_MESSAGE_SIZE_BYTES)
		throwMessageTooLarge(_encoded.size());

	// Raw elements cannot be edited, so a writeConcern beside the one that
	// setAcknowledgedRequest(false) adds is rejected instead of sent twice.
	if (!_acknowledged && !hasUnacknowledgedWriteConcern(BSON::DocumentView(_encoded.bytes().data() + bodyOffset, bodySize)))
	{
		throw Poco::InvalidArgumentException("Unacknowledged MongoDB request \"" + _commandName +
			"\" needs exactly one writeConcern with w equal to 0");
	}

	messageLength(static_cast<Poco::Int32>(_encoded.size() - MessageHeader::MSG_HEADER_SIZE));
	// The fields in the order of MessageHeader::write().
	const std::array header { _header.getMessageLength(), _header.getRequestID(), _header.responseTo(),
		static_cast<Poco::Int32>(_header.opCode()) };
	std::size_t offset = 0;
	for (const Poco::Int32 field: header)
	{
		_encoded.patchInt32(offset, field);
		offset += sizeof(field);
	}

#if POCO_MONGODB_DUMP
	std::string dump;
	Logger::formatDump(dump, _encoded.bytes().data(), _encoded.size());
	std::cout << dump << std::endl;
#endif

	_bodyOffset = bodyOffset;
	_bodySize = bodySize;
	_content = Content::SENT;
}


void OpMsgMessage::appendSequence()
{
	const std::string& identifier = commandIdentifier(_commandName);
	if (identifier.empty())
		throw Poco::InvalidArgumentException("MongoDB command \"" + _commandName + "\" has no document sequence");

	_encoded.appendByte(static_cast<char>(PAYLOAD_TYPE_1));
	// The size of the section is patched in once its end is known.
	const std::size_t sizeOffset = _encoded.size();
	static constexpr std::array<char, BSON::Impl::INT32_SIZE> SIZE_PLACEHOLDER {};
	_encoded.appendRaw(SIZE_PLACEHOLDER);
	_encoded.appendRaw({identifier.c_str(), identifier.size() + 1});
	const std::size_t size = _encoded.size() + _sequence.size();
	if (size > MAX_MESSAGE_SIZE_BYTES)
		throwMessageTooLarge(size);
	_encoded.appendRaw(_sequence.bytes());
	_encoded.patchInt32(sizeOffset, static_cast<Poco::Int32>(_encoded.size() - sizeOffset));
}


template <typename S>
void OpMsgMessage::receive(S& source)
{
	clear();
	try
	{
		std::array<char, MessageHeader::MSG_HEADER_SIZE> header {};
		receiveExactly(source, header.data(), 0, header.size());
		{
			MemoryInputStream istr(header.data(), header.size());
			BinaryReader reader(istr, BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
			_header.read(reader);
		}

		// The errors are DataFormatException: an IOException would make ReplicaSetConnection
		// send the request again.
		const Poco::Int32 length = _header.getMessageLength();
		if (length < OP_MSG_MIN_SIZE || length > MAX_MESSAGE_SIZE_BYTES)
			throw Poco::DataFormatException("Invalid MongoDB message length: " + std::to_string(length));

		// Sized from the header, so that the first read allocates once.
		const auto size = static_cast<std::size_t>(length);
		if (_received == nullptr)
			_received = std::make_shared<Poco::Buffer<char>>(size);
		else
			_received->resize(size, false);
		std::ranges::copy(header, _received->begin());
		// Never past the end of the message, so that a following message stays in the source.
		receiveExactly(source, _received->begin(), header.size(), size);

#if POCO_MONGODB_DUMP
		std::cout
			<< "Message hdr: " << _header.getMessageLength() << ' '
			<< _header.opCode() << ' ' << _header.getRequestID() << ' ' << _header.responseTo()
			<< std::endl;
		std::string dump;
		Logger::formatDump(dump, _received->begin(), _received->size());
		std::cout << dump << std::endl;
#endif

		parseReceived();
	}
	catch (...)
	{
		clear();
		throw;
	}
}


void OpMsgMessage::parseReceived()
{
	// Checked after the payload, so that the stream stays in sync.
	if (_header.opCode() != MessageHeader::OP_MSG)
		throw Poco::DataFormatException("Unexpected MongoDB message opcode: " + std::to_string(static_cast<Poco::Int32>(_header.opCode())));

	// Each section and document must fit in the bytes left; documents may exceed 16 MiB.
	const char* message = _received->begin();
	_flags = static_cast<UInt32>(BSON::Impl::loadInt32(message + FLAGS_OFFSET));

	std::size_t end = _received->size();
	if (_flags & MSG_CHECKSUM_PRESENT)
	{
		// CRC-32C of the message; not verified.
		end -= BSON::Impl::INT32_SIZE;
	}

	std::size_t pos = SECTIONS_OFFSET;
	bool haveBody = false;
	while (pos < end)
	{
		const auto payloadType = static_cast<Poco::UInt8>(message[pos++]);
		if (payloadType == PAYLOAD_TYPE_0)
		{
			if (haveBody)
				throw Poco::DataFormatException("MongoDB message has more than one body section");
			haveBody = true;
			const BSON::DocumentView body(message + pos, end - pos);
			_bodyOffset = pos;
			_bodySize = body.size();
			pos += body.size();
		}
		else if (payloadType == PAYLOAD_TYPE_1)
		{
			if (end - pos < BSON::Impl::INT32_SIZE)
				throw Poco::DataFormatException("Truncated MongoDB message section");
			const Poco::Int32 sectionSize = BSON::Impl::loadInt32(message + pos);
			if (std::cmp_less(sectionSize, BSON::Impl::INT32_SIZE + 1) || std::cmp_greater(sectionSize, end - pos))
				throw Poco::DataFormatException("Invalid MongoDB message section size: " + std::to_string(sectionSize));
			const std::size_t sectionEnd = pos + static_cast<std::size_t>(sectionSize);

			const char* identifierEnd = std::find(message + pos + BSON::Impl::INT32_SIZE, message + sectionEnd, '\0');
			if (identifierEnd == message + sectionEnd)
				throw Poco::DataFormatException("MongoDB message section identifier is not terminated");

			pos = static_cast<std::size_t>(identifierEnd - message) + 1;
			while (pos < sectionEnd)
			{
				const BSON::DocumentView doc(message + pos, sectionEnd - pos);
				_documentViews.push_back(doc);
				pos += doc.size();
			}
		}
		else
		{
			throw Poco::DataFormatException("Unsupported MongoDB message section kind: " + std::to_string(payloadType));
		}
	}

	if (!haveBody)
		throw Poco::DataFormatException("MongoDB message has no body section");
	_sequenceViewCount = _documentViews.size();

	appendBatchViews(BSON::DocumentView(message + _bodyOffset, _bodySize), _documentViews);

	_content = Content::RECEIVED;
}


void OpMsgMessage::decodeReceived() const
{
	if (_content != Content::RECEIVED || _decoded)
		return;

	// _body and _documents are empty until the first decode; a decode that throws leaves them empty.
	try
	{
		_body = Document(_received, static_cast<Poco::UInt32>(_bodyOffset), BSON::MAX_DEPTH);
		_documents.reserve(_documentViews.size());
		for (std::size_t i = 0; i < _documentViews.size(); ++i)
		{
			const auto offset = static_cast<Poco::UInt32>(_documentViews[i].data() - _received->begin());
			const int depthBound = i < _sequenceViewCount ? BSON::MAX_DEPTH : BSON::MAX_DEPTH - BATCH_DOCUMENT_LEVEL;
			_documents.push_back(new Document(_received, offset, depthBound));
		}
	}
	catch (...)
	{
		_body.clear();
		_documents.clear();
		throw;
	}
	// The documents hold the bytes, which are therefore never received into again.
	_receivedShared = true;
	_decoded = true;
}

const std::string& commandIdentifier(const std::string& command)
{
	// Names of identifiers for commands that send bulk documents in the request
	// The identifier is set in the section type 1.
	static const std::map<std::string, std::string> identifiers {
		{ OpMsgMessage::CMD_INSERT, "documents"s },
		{ OpMsgMessage::CMD_DELETE, "deletes"s },
		{ OpMsgMessage::CMD_UPDATE, "updates"s }
	};

	const auto i = identifiers.find(command);
	if (i != identifiers.end())
	{
		return i->second;
	}

	// This likely means that documents are incorrectly set for a command
	// that does not send list of documents in section type 1.
	static const std::string emptyIdentifier;
	return emptyIdentifier;
}


} // namespace Poco::MongoDB
