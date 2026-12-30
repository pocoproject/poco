//
// OpMsgMessage.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  OpMsgMessage
//
// Definition of the OpMsgMessage class.
//
// Copyright (c) 2022-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_OpMsgMessage_INCLUDED
#define MongoDB_OpMsgMessage_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Message.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Value.h"
#include "Poco/BSON/Writer.h"
#include "Poco/Buffer.h"
#include <cstddef>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>


namespace Poco::Net {


class StreamSocket;


} // namespace Poco::Net


namespace Poco::MongoDB {


class MongoDB_API OpMsgMessage: public Message
	/// This class represents a request/response (OP_MSG) to send requests and receive responses to/from MongoDB.
	///
	/// A request is assembled in one buffer and written with one write. A reply is
	/// received into one buffer and offered as views (bodyView(), documentViews()).
	/// body() and responseDocuments() return Documents that read their values from the same
	/// buffer and share it (see Document); they make Element objects only for the
	/// levels that a caller changes or takes objects from. The buffers keep their
	/// capacity when the message is cleared or reused, so the memory of the largest
	/// message stays with the object until it is assigned or destroyed. A receive buffer
	/// that Documents, a copy of the message or a caller hold is replaced by a new one.
	///
	/// bodyView(), documentViews() and every view, span and string_view obtained from
	/// them stay valid until the next send(), read(), clear() or assignment, or the
	/// destruction of the message; a view into received bytes stays valid while
	/// receivedBytes() is held.
	///
	/// THREAD SAFETY:
	/// This class is NOT thread-safe. OpMsgMessage instances must not be accessed
	/// concurrently from multiple threads without external synchronization, not even
	/// through const member functions or by copying.
	/// Each thread should use its own message instances.
{
public:

	// Constants for most often used MongoDB commands that can be sent using OP_MSG
	// For complete list see: https://www.mongodb.com/docs/manual/reference/command/ 

	// Query and write
	static const std::string CMD_INSERT;
	static const std::string CMD_DELETE;
	static const std::string CMD_UPDATE;
	static const std::string CMD_FIND;
	static const std::string CMD_FIND_AND_MODIFY;
	static const std::string CMD_BULK_WRITE;
		/// Since MongoDB 8.0. Name constant only: the type-1 payload sections
		/// (ops/nsInfo) are not wired into commandIdentifier(), so callers must
		/// build the command body manually.

	// Aggregation
	static const std::string CMD_AGGREGATE;
	static const std::string CMD_COUNT;
		/// Legacy command; outside Stable API v1 since MongoDB 5.0.
		/// Prefer aggregation $count (see Database::count).
	static const std::string CMD_DISTINCT;

	// Replication and administration 
	static const std::string CMD_HELLO;
	static const std::string CMD_REPL_SET_GET_STATUS;
	static const std::string CMD_REPL_SET_GET_CONFIG;

	static const std::string CMD_CREATE;
	static const std::string CMD_CREATE_INDEXES;
	static const std::string CMD_DROP_INDEXES;
	static const std::string CMD_DROP;
	static const std::string CMD_DROP_DATABASE;
	static const std::string CMD_KILL_CURSORS;
	static const std::string CMD_LIST_DATABASES;
	static const std::string CMD_LIST_INDEXES;
	static const std::string CMD_LIST_COLLECTIONS;
	static const std::string CMD_RENAME_COLLECTION;
	static const std::string CMD_COLL_MOD;
	static const std::string CMD_GET_PARAMETER;
	static const std::string CMD_SET_PARAMETER;

	// Diagnostic
	static const std::string CMD_BUILD_INFO;
	static const std::string CMD_DB_STATS;
	static const std::string CMD_HOST_INFO;
	static const std::string CMD_PING;
	static const std::string CMD_SERVER_STATUS;
	static const std::string CMD_CONNECTION_STATUS;
	static const std::string CMD_EXPLAIN;
	static const std::string CMD_LIST_COMMANDS;
	static const std::string CMD_GET_LOG;

	// Authentication
	static const std::string CMD_SASL_START;
	static const std::string CMD_SASL_CONTINUE;


	enum Flags : UInt32
	{
		MSG_FLAGS_DEFAULT		= 0,

		MSG_CHECKSUM_PRESENT	= (1 << 0),

		MSG_MORE_TO_COME		= (1 << 1),
			/// Sender will send another message and is not prepared for overlapping messages

		MSG_EXHAUST_ALLOWED		= (1 << 16)
			/// Client is prepared for multiple replies (using the moreToCome bit) to this request
	};

	OpMsgMessage();
		/// Creates an OpMsgMessage for response.

	OpMsgMessage(const std::string& databaseName, const std::string& collectionName, UInt32 flags = MSG_FLAGS_DEFAULT);
		/// Creates an OpMsgMessage for requests.

	OpMsgMessage(const OpMsgMessage& other);
		/// Copies other: body() as Document's copy constructor does, the Documents of
		/// responseDocuments() shared, the raw elements, the document sequence and the sent bytes
		/// copied, the received bytes shared read-only.

	OpMsgMessage(OpMsgMessage&& other) noexcept;
		/// Takes over other's content; other is left cleared, without database and collection
		/// names, and can be used again. Views into received bytes stay valid and belong to
		/// this message, as does the span of documentViews(); bodyView() of a sent request
		/// must be called again.

	~OpMsgMessage() override;

	OpMsgMessage& operator = (const OpMsgMessage& other);
		/// Copies other as the copy constructor does. If it throws, the message is unchanged.

	OpMsgMessage& operator = (OpMsgMessage&& other) noexcept;
		/// Takes over other's content as the move constructor does.

	[[nodiscard]] const std::string& databaseName() const;

	[[nodiscard]] const std::string& collectionName() const;

	void setCommandName(const std::string& command);
		/// Sets the command name and clears the body: the elements of body() and the raw
		/// elements. An unacknowledged request becomes acknowledged again. The document
		/// sequence (addDocument() and addDocuments()) is kept for a command that takes one
		/// (insert, update, delete) and cleared for any other. The Documents of a received
		/// message (responseDocuments()) are cleared.

	[[nodiscard]] const std::string& commandName() const;
		/// Current command name.

	void setAcknowledgedRequest(bool ack);
		/// Set false to create request that does not return response.
		/// It has effect only for insert, update, delete and createIndexes.
		/// Default is true (request returns acknowledge response).
		///
		/// False replaces w of writeConcern with 0, true removes w: a previous value is
		/// not restored.

	[[nodiscard]] bool acknowledgedRequest() const;

	[[nodiscard]] UInt32 flags() const;

	template <typename D>
		requires BSON::IsDocumentSource<D&&>
	void appendBody(D&& source);
		/// Appends the members of the document of source to the body, as BSON::writeDocument()
		/// writes them: a literal, a type with a Fields table, a DynamicStruct or
		/// OrderedDynamicStruct, an in-place callable, or a DocumentView, which is checked
		/// completely. They follow the elements of body() and the members appended before, in the
		/// order of the calls. Throws what writeDocument() throws; the body is unchanged then.

	[[nodiscard]] BSON::Writer& bodyWriter();
		/// The raw elements of the body; appendBody() appends here as well. Holds elements only,
		/// without the size and terminator of a document: call the append functions with a name,
		/// never the unnamed beginDocument().
		///
		/// Raw elements are not checked beyond what the Writer checks; BSON::validate() checks a
		/// document completely.

	template <typename D>
		requires BSON::IsDocumentSource<D&&>
	void addDocument(D&& source);
		/// Appends the document of source to the document sequence, as BSON::writeDocument()
		/// writes it; the sources are those of appendBody(). Throws InvalidArgumentException if
		/// the document exceeds BSON_MAX_DOCUMENT_SIZE + 16 KiB, and what writeDocument() throws;
		/// the sequence is unchanged then.

	void addDocument(const Document& document);
		/// Appends document to the document sequence as Document::write() writes it. Throws as
		/// Document::write() does and as the template for the size; the sequence is unchanged then.

	void addDocuments(std::span<const char> bytes);
		/// Appends the BSON documents that follow one another in bytes, each checked completely
		/// and against the size limit. Throws DataFormatException for a malformed document or for
		/// bytes after the last one, NotImplementedException for an element of a deprecated or
		/// unknown type, InvalidArgumentException for a document that is too large. All or none:
		/// the sequence is unchanged if it throws. Empty bytes add nothing.

	[[nodiscard]] std::size_t documentCount() const noexcept;
		/// The number of documents added with addDocument() and addDocuments(). The documents of
		/// a received document sequence are not counted and not sent again.

	[[nodiscard]] BSON::DocumentView bodyView() const;
		/// The body of the message as last received by read() or sent by send(); the empty
		/// document if neither happened since construction or clear(), after a failed read(), and
		/// after a send() that throws before anything is written, unless that is a received
		/// message whose Documents cannot be made (see body()). Changes made after that through
		/// body(), appendBody() or bodyWriter() appear only after the next send().
		///
		/// A request sent on a connection of a ReplicaSet ends with the element $readPreference,
		/// which body() does not have, unless the mode of the read preference is Primary or the
		/// server is a standalone server.

	[[nodiscard]] std::shared_ptr<const Poco::Buffer<char>> receivedBytes() const;
		/// The message as last received, header included; null unless the message holds a
		/// completely received message (after construction, clear(), send() or a failed read()).
		/// The bytes do not change while a pointer to them is held, also after this message is
		/// reused or destroyed: read() then receives into a new buffer.

	[[nodiscard]] std::span<const BSON::DocumentView> documentViews() const;
		/// The documents of the message as received: those of the document sequence, then the
		/// documents of cursor.firstBatch or cursor.nextBatch in the order of the array, as
		/// responseDocuments() first returns them. Empty for a message that was not received. Copies
		/// of the views stay valid while receivedBytes() is held; the span does not.

	[[nodiscard]] Document& body();
		/// Access to body document.
		/// Additional query arguments shall be added after setting the command name.
		///
		/// On a received message the Documents of body() and responseDocuments() are made over the
		/// received bytes at the first call of either, also through a member function that
		/// changes the body. That call throws DataFormatException or NotImplementedException
		/// for a document of documentViews() whose elements Document::read() rejects, and so does
		/// every later call. The elements of nested documents are checked when their level is made.

	[[nodiscard]] const Document& body() const;

	[[nodiscard]] const Document::Vector& responseDocuments() const;
		/// The Documents of a received message: one for each of documentViews(), separate from
		/// the batch elements of body() with the same bytes. Made and thrown as for body().

	[[nodiscard]] bool responseOk() const;
		/// Reads "ok" of bodyView() for a received message, of body() otherwise. Throws
		/// BadCastException if ok is not a number, RangeException if it is NaN or outside the
		/// range of Int64.

	void clear();
		/// Clears every part: flags, command name, acknowledgement (back to true), body, raw
		/// elements, document sequence, sent and received bytes and views.

	void send(std::ostream& ostr);
		/// Writes the request to the stream.
		///
		/// Throws InvalidArgumentException, before anything is written, if the
		/// message exceeds MAX_MESSAGE_SIZE_BYTES, nesting is too deep,
		/// a name contains a null character or MSG_CHECKSUM_PRESENT is set, which
		/// is not supported, for a document sequence of a command other than insert,
		/// update and delete, and for an unacknowledged request whose body does not hold
		/// exactly one writeConcern with w equal to 0; for an unacknowledged request,
		/// DataFormatException or NotImplementedException for raw body elements that
		/// cannot be read; RangeException for a BSONTimestamp outside 1970-2106; on a
		/// received message the exceptions of body(). Other limits are left to the server.
		/// A failed write is reported through the state of the stream.

	void send(Poco::Net::StreamSocket& socket);
		/// Assembles the request as send(std::ostream&) does and writes it to socket.
		///
		/// Throws the exceptions of send(std::ostream&) before anything is written. Once
		/// writing has started, throws only IOException (a failure of the socket other than
		/// IOException and TimeoutException is nested in one) and TimeoutException.

	void read(std::istream& istr);
		/// Reads the response from the stream. The message is cleared first, so
		/// that a reused message never holds parts of two responses. The message
		/// must carry an OP_MSG opcode and exactly one body section.
		///
		/// Nothing past the end of the message is read. Checks the frame of the message, its
		/// sections and documents, and the top-level elements of the body and of the cursor;
		/// nested elements are checked when they are read. Documents may exceed
		/// BSON_MAX_DOCUMENT_SIZE. Throws DataFormatException if a check fails,
		/// NotImplementedException for an unsupported element type, and IOException if the
		/// stream ends early.

	void read(Poco::Net::StreamSocket& socket);
		/// Reads the response from the socket as read(std::istream&) does, with receiveBytes().
		///
		/// Throws the exceptions of read(std::istream&), IOException if the peer closes the
		/// connection early, and TimeoutException; a failure of the socket other than
		/// IOException and TimeoutException is nested in an IOException.

private:
	enum class Content
		/// What the body offset and size refer to.
	{
		NONE,
		SENT,
		RECEIVED
	};

	// Only used by the cursor
	static const std::string CMD_GET_MORE;

	friend class OpMsgCursor;
	friend class Connection;

	void send(Poco::Net::StreamSocket& socket, std::span<const char> element);
		/// Sends the request as send(StreamSocket&) does, with the encoded element, which may
		/// be empty, as the last element of the body.

	void setCursor(Poco::Int64 cursorID, Poco::Int32 batchSize, const std::string& collection);
		/// Sets the command "getMore" for the cursor id and the collection, with batch size
		/// (if it is greater than 0).

	void setCommandName(const std::string& command, const std::string& collection);
		/// Sets the command name as setCommandName(command) does, for the given collection.

	void assemble(std::span<const char> element);
		/// Assembles the message in _encoded, with the encoded element at the end of the body.

	void appendSequence();
		/// Appends the document sequence section to _encoded.

	void documentAdded(std::size_t start);
		/// Counts the document appended to _sequence from start on. Removes it and throws
		/// InvalidArgumentException if it exceeds BSON_MAX_DOCUMENT_SIZE + 16 KiB.

	template <typename S>
	void receive(S& source);
		/// Receives the message from source as read() describes.

	void parseReceived();
		/// Checks the sections of the message in _received and records the body and the views.

	void swap(OpMsgMessage& other) noexcept;
		/// Exchanges all members with other, the header included.

	void decodeReceived() const;
		/// Makes the Documents current: on a received message whose Documents were not made
		/// yet, makes _body and _documents over the received bytes, which are then shared.

	std::string			_databaseName;
	std::string			_collectionName;
	UInt32				_flags { MSG_FLAGS_DEFAULT };
	std::string			_commandName;
	bool				_acknowledged {true};

	mutable Document			_body;
	mutable Document::Vector	_documents;
	mutable bool				_decoded { false };

	BSON::Writer		_bodyElements;
	BSON::Writer		_sequence;
	std::size_t			_documentCount { 0 };
	BSON::Writer		_encoded;
	std::shared_ptr<Poco::Buffer<char>>	_received;
	mutable bool		_receivedShared { false };
	std::vector<BSON::DocumentView>	_documentViews;
	std::size_t			_sequenceViewCount { 0 };
	std::size_t			_bodyOffset { 0 };
	std::size_t			_bodySize { 0 };
	Content				_content { Content::NONE };

};


//
// inlines
//
template <typename D>
	requires BSON::IsDocumentSource<D&&>
void OpMsgMessage::appendBody(D&& source)
{
	BSON::Writer writer;
	const std::size_t size = BSON::writeDocument(writer, std::forward<D>(source));
	// The members lie between the size field and the terminator.
	_bodyElements.appendRaw(writer.bytes().subspan(BSON::Impl::INT32_SIZE, size - BSON::MIN_DOCUMENT_SIZE));
}


template <typename D>
	requires BSON::IsDocumentSource<D&&>
void OpMsgMessage::addDocument(D&& source)
{
	const std::size_t start = _sequence.size();
	BSON::writeDocument(_sequence, std::forward<D>(source));
	documentAdded(start);
}


inline std::size_t OpMsgMessage::documentCount() const noexcept
{
	return _documentCount;
}


} // namespace Poco::MongoDB


#endif // MongoDB_OpMsgMessage_INCLUDED
