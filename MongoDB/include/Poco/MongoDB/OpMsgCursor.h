//
// OpMsgCursor.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  OpMsgCursor
//
// Definition of the OpMsgCursor class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_OpMsgCursor_INCLUDED
#define MongoDB_OpMsgCursor_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include <string>


namespace Poco::MongoDB {


class Connection;
class ReplicaSetConnection;

class MongoDB_API OpMsgCursor: public Document
	/// OpMsgCursor is a helper class for querying multiple documents using OpMsgMessage.
	/// Set a new command on query() after the last batch or kill() to run another query.
	/// The last batch clears the command name; the next call or kill() clears the rest of
	/// the query (see isActive()).
	///
	/// USAGE:
	/// Supports both Connection and ReplicaSetConnection; with the latter only the
	/// initial find or aggregate may be re-sent. Use the same connection for the
	/// whole life of a cursor.
	///
	/// getMore repeats the elements lsid, txnNumber, autocommit, apiVersion, apiStrict and
	/// apiDeprecationErrors of the first command, killCursors the last three; no other
	/// element is repeated. Elements that follow an element of the first command that the
	/// library cannot read are not repeated. Both name the collection of the namespace that
	/// the server reports for the cursor.
	///
	/// The views of a batch are valid until the next call of next() or kill(); see
	/// OpMsgMessage::receivedBytes() to keep them.
	///
	/// NOTE: A batchSize (find) or cursor (aggregate) element appended to the query
	/// with OpMsgMessage::appendBody() or bodyWriter() is sent in addition to the one
	/// that setBatchSize() or setEmptyFirstBatch() adds, and the server rejects the
	/// duplicate.
	///
	/// RESOURCE MANAGEMENT:
	/// When a cursor is no longer needed, you should call kill() to release server-side
	/// resources. If kill() is not called explicitly, the server will keep the cursor
	/// open until it times out.
	///
	/// THREAD SAFETY:
	/// This class is NOT thread-safe. A cursor must not be used concurrently from
	/// multiple threads. Each thread should have its own cursor instances.
	/// The next() method modifies internal state and is not safe for concurrent access.
{
public:
	OpMsgCursor(const std::string& dbname, const std::string& collectionName);
		/// Creates a OpMsgCursor for the given database and collection.

	~OpMsgCursor() override;
		/// Destroys the OpMsgCursor.

	void setEmptyFirstBatch(bool empty) noexcept;
		/// Empty first batch is used to get error response faster with little server processing

	[[nodiscard]] bool emptyFirstBatch() const noexcept;

	void setBatchSize(Int32 batchSize) noexcept;
		/// Set non-default batch size

	[[nodiscard]] Int32 batchSize() const noexcept;
		/// Current batch size (zero or negative number indicates default batch size)

	[[nodiscard]] Int64 cursorID() const noexcept;

	[[nodiscard]] bool isActive() const noexcept;
		/// Returns false before a query command is set, after kill(), and after the call
		/// of next() that follows the batch with cursor ID zero or a returned error reply.
		/// That call sends nothing, clears query() and returns an empty response, unless a
		/// new command was set.

	OpMsgMessage& next(Connection& connection);
		/// Tries to get the next documents. As long as response message has a
		/// cursor ID next can be called to retrieve the next bunch of documents.
		///
		/// The cursor must be killed (see kill()) when not all documents are needed.

	OpMsgMessage& next(ReplicaSetConnection& connection);
		/// Tries to get the next documents. As long as response message has a
		/// cursor ID next can be called to retrieve the next bunch of documents.
		///
		/// The cursor must be killed (see kill()) when not all documents are needed.
		///
		/// The getMore request is not re-sent. After next() throws, call kill() and
		/// run the query again with a new cursor. After the connection was dropped,
		/// getMore may reach another server (CursorNotFound); check responseOk() of
		/// each batch, as an error reply ends the cursor like its last batch.

	[[nodiscard]] OpMsgMessage& query();
		/// Returns the associated query.

	void kill(Connection& connection);
		/// Kills the cursor and resets its internal state. Call this method when
		/// you don't need all documents to release server resources.
		///
		/// The cursor is always released on the client: the request is not re-sent,
		/// cursorsNotFound counts as killed, and a reply that lists the cursor as
		/// neither killed nor not found throws Poco::ProtocolException. A second
		/// call after a failed kill() sends nothing: the cursor is already released.

	void kill(ReplicaSetConnection& connection);
		/// Kills the cursor and resets its internal state. Call this method when
		/// you don't need all documents to release server resources.
		///
		/// The cursor is always released on the client: the request is not re-sent,
		/// cursorsNotFound counts as killed, and a reply that lists the cursor as
		/// neither killed nor not found throws Poco::ProtocolException. A second
		/// call after a failed kill() sends nothing: the cursor is already released.

private:
	template<typename ConnType>
	OpMsgMessage& nextImpl(ConnType& connection);
		/// Template implementation for next() to avoid code duplication.

	template<typename ConnType>
	void killImpl(ConnType& connection);
		/// Template implementation for kill() to avoid code duplication.

	OpMsgMessage    _query;
	OpMsgMessage 	_response;

	bool			_emptyFirstBatch { false };
	Int32			_batchSize { -1 };
		/// Batch size used in the cursor. Zero or negative value means that default shall be used.

	Int64			_cursorID { 0 };

	std::string		_cursorCollection;
		/// The collection of the namespace that the server reported for the cursor; empty
		/// if it reported none.

	bool			_lastBatch { false };
		/// The last next() returned the batch with cursor ID zero and cleared the command
		/// name of the query.
};


//
// inlines
//
inline OpMsgMessage& OpMsgCursor::query()
{
	return _query;
}

inline Int64 OpMsgCursor::cursorID() const noexcept
{
	return _cursorID;
}


} // namespace Poco::MongoDB


#endif // MongoDB_OpMsgCursor_INCLUDED
