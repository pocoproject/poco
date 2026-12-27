//
// OpMsgCursor.cpp
//
// Library: MongoDB
// Package: MongoDB
// Module:  OpMsgCursor
//
// Copyright (c) 2022, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/MongoDB/OpMsgCursor.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/ReplicaSetConnection.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Format.h"
#include "Poco/Bugcheck.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>

//
// NOTE:
//
// MongoDB specification indicates that the flag MSG_EXHAUST_ALLOWED shall be
// used in the request when the receiver is ready to receive multiple messages
// without sending additional requests in between. Sender (MongoDB) indicates
// that more messages follow with flag MSG_MORE_TO_COME.
//
// It seems that this does not work properly. MSG_MORE_TO_COME is set and reading
// next messages sometimes works, however often the data is missing in response
// or the message header contains wrong message length and reading blocks.
// Opcode in the header is correct.
//
// Using MSG_EXHAUST_ALLOWED is therefore currently disabled.
//
// It seems that related JIRA ticket is:
//
// https://jira.mongodb.org/browse/SERVER-57297
//
// https://github.com/mongodb/specifications/blob/master/source/message/OP_MSG.rst
//

#define _MONGODB_EXHAUST_ALLOWED_WORKS	false

using namespace std::string_literals;

namespace Poco::MongoDB {


static const std::string keyCursor		{"cursor"s};
static const std::string keyCursors		{"cursors"s};
static const std::string keyBatchSize	{"batchSize"s};
static const std::string keyId			{"id"s};
static const std::string keyNs			{"ns"s};
static const std::string keyCursorsKilled {"cursorsKilled"s};
static const std::string keyCursorsNotFound {"cursorsNotFound"s};

// The server rejects a getMore whose session, transaction and API elements differ from those
// of the command that made the cursor.
constexpr static std::array GET_MORE_REPEATED_ELEMENTS
	{ "lsid"sv, "txnNumber"sv, "autocommit"sv, "apiVersion"sv, "apiStrict"sv, "apiDeprecationErrors"sv };

// Without the session, so that a cursor can be killed after the end of its transaction.
constexpr static std::array KILL_CURSORS_REPEATED_ELEMENTS
	{ "apiVersion"sv, "apiStrict"sv, "apiDeprecationErrors"sv };

[[nodiscard]] static Poco::Int64 cursorIdFromResponse(const BSON::DocumentView& body);
[[nodiscard]] static std::optional<std::string> cursorCollectionFromResponse(const BSON::DocumentView& body);
static void repeatElements(OpMsgMessage& query, std::span<const std::string_view> names);
[[nodiscard]] static bool containsInt64(const BSON::DocumentView& body, std::string_view name, Poco::Int64 id);


OpMsgCursor::OpMsgCursor(const std::string& db, const std::string& collection):
#if _MONGODB_EXHAUST_ALLOWED_WORKS
	_query(db, collection, OpMsgMessage::MSG_EXHAUST_ALLOWED)
#else
	_query(db, collection)
#endif
{
}

OpMsgCursor::~OpMsgCursor()
{
	try
	{
		poco_assert_msg_dbg(_cursorID == 0, "OpMsgCursor destroyed with active cursor - call kill() before destruction");
	}
	catch (...)
	{
	}
}


void OpMsgCursor::setEmptyFirstBatch(bool empty) noexcept
{
	_emptyFirstBatch = empty;
}


bool OpMsgCursor::emptyFirstBatch() const noexcept
{
	return _emptyFirstBatch;
}


void OpMsgCursor::setBatchSize(Int32 batchSize) noexcept
{
	_batchSize = batchSize;
}


Int32 OpMsgCursor::batchSize() const noexcept
{
	return _batchSize;
}


bool OpMsgCursor::isActive() const noexcept
{
	return _cursorID != 0 || _lastBatch || !_query.commandName().empty();
}


template<typename ConnType>
OpMsgMessage& OpMsgCursor::nextImpl(ConnType& connection)
{
	_lastBatch = false;
	if (!isActive())
	{
		_query.clear();
		_response.clear();
		return _response;
	}

	if (_cursorID == 0)
	{
		_response.clear();
		_cursorCollection.clear();

		if (_emptyFirstBatch || _batchSize > 0)
		{
			Int32 bsize = _emptyFirstBatch ? 0 : _batchSize;
			auto& body { _query.body() };
			if (_query.commandName() == OpMsgMessage::CMD_FIND)
			{
				// Prevent duplicated fields if next() fails due to communication
				// issues and is the used again.
				body.remove(keyBatchSize);
				body.add(keyBatchSize, bsize);
			}
			else if (_query.commandName() == OpMsgMessage::CMD_AGGREGATE)
			{
				// Prevent duplicated fields if next() fails due to communication
				// issues and is the used again.
				body.remove(keyCursor);
				auto& cursorDoc = body.addNewDocument(keyCursor);
				cursorDoc.add(keyBatchSize, bsize);
			}
		}

		connection.sendRequest(_query, _response);
	}
	else
	{
#if _MONGODB_EXHAUST_ALLOWED_WORKS
		std::cout << "Response flags: "s << _response.flags() << std::endl;
		if (_response.flags() & OpMsgMessage::MSG_MORE_TO_COME)
		{
			std::cout << "More to come. Reading more response: "s << std::endl;
			_response.clear();
			connection.readResponse(_response);
		}
		else
#endif
		{
			_response.clear();
			_query.setCursor(_cursorID, _batchSize, _cursorCollection.empty() ? _query.collectionName() : _cursorCollection);
			repeatElements(_query, GET_MORE_REPEATED_ELEMENTS);
			connection.sendRequest(_query, _response);
		}
	}

	_cursorID = cursorIdFromResponse(_response.bodyView());
	if (const std::optional<std::string> collection = cursorCollectionFromResponse(_response.bodyView()); collection.has_value())
		_cursorCollection = *collection;
	if (_cursorID == 0)
	{
		// A command name found by the next call is a new query. The body stays readable.
		_lastBatch = true;
		_query._commandName.clear();
	}

	return _response;
}


OpMsgMessage& OpMsgCursor::next(Connection& connection)
{
	return nextImpl(connection);
}


OpMsgMessage& OpMsgCursor::next(ReplicaSetConnection& connection)
{
	return nextImpl(connection);
}


template<typename ConnType>
void OpMsgCursor::killImpl(ConnType& connection)
{
	_response.clear();
	_lastBatch = false;
	if (_cursorID == 0)
	{
		_query.clear();
		_cursorCollection.clear();
	}
	else
	{
		const Poco::Int64 id = _cursorID;

		// killCursors is never re-sent by ReplicaSetConnection, so any outcome
		// here (exception, unconfirmed reply, or success) is final: the cursor
		// must be released before kill() returns, or the destructor's
		// assertion fires on a cursor that can no longer be killed.
		auto release = [this]()
		{
			_cursorID = 0;
			_cursorCollection.clear();
			_query.clear();
			_response.clear();
		};

		try
		{
			_query.setCommandName(OpMsgMessage::CMD_KILL_CURSORS, _cursorCollection.empty() ? _query.collectionName() : _cursorCollection);

			MongoDB::Array::Ptr cursors = new MongoDB::Array();
			cursors->add<Poco::Int64>(id);
			_query.body().add(keyCursors, cursors);
			repeatElements(_query, KILL_CURSORS_REPEATED_ELEMENTS);

			connection.sendRequest(_query, _response);

			// Reading the reply can throw as well: its nested elements are checked here.
			const BSON::DocumentView reply = _response.bodyView();
			if (!containsInt64(reply, keyCursorsKilled, id) && !containsInt64(reply, keyCursorsNotFound, id))
				throw Poco::ProtocolException("Cursor "s + std::to_string(id) + " not killed as expected: "s + _response.body().toString());
		}
		catch (...)
		{
			release();
			throw;
		}

		release();
	}
}


void OpMsgCursor::kill(Connection& connection)
{
	killImpl(connection);
}


void OpMsgCursor::kill(ReplicaSetConnection& connection)
{
	killImpl(connection);
}


[[nodiscard]] Poco::Int64 cursorIdFromResponse(const BSON::DocumentView& body)
{
	const std::optional<BSON::ElementView> cursor = body.find(keyCursor);
	if (!cursor.has_value() || cursor->type() != BSON::ElementType::DOCUMENT)
		return 0;
	return cursor->extract<BSON::DocumentView>().get<Poco::Int64>(keyId, 0);
}


[[nodiscard]] std::optional<std::string> cursorCollectionFromResponse(const BSON::DocumentView& body)
	// Returns the part of cursor.ns after the first dot, which follows the database name.
{
	const std::optional<BSON::ElementView> cursor = body.find(keyCursor);
	if (!cursor.has_value() || cursor->type() != BSON::ElementType::DOCUMENT)
		return std::nullopt;
	const std::optional<BSON::ElementView> ns = cursor->extract<BSON::DocumentView>().find(keyNs);
	if (!ns.has_value() || ns->type() != BSON::ElementType::STRING)
		return std::nullopt;
	const auto name = ns->extract<std::string_view>();
	const std::string_view::size_type dot = name.find('.');
	if (dot == std::string_view::npos)
		return std::nullopt;
	return std::string(name.substr(dot + 1));
}


void repeatElements(OpMsgMessage& query, std::span<const std::string_view> names)
	// Appends the elements with the given names of the body that was sent last. That body
	// is readable until the next send, also after a new command name is set.
{
	try
	{
		for (const BSON::ElementView element: query.bodyView())
		{
			if (std::ranges::find(names, element.name()) != names.end())
				query.bodyWriter().appendElement(element.name(), element);
		}
	}
	catch (const Poco::Exception&)
	{
		// An element that cannot be read ends the search; the request is sent without the rest.
	}
}


[[nodiscard]] bool containsInt64(const BSON::DocumentView& body, std::string_view name, Poco::Int64 id)
{
	const std::optional<BSON::ElementView> array = body.find(name);
	if (!array.has_value() || array->type() != BSON::ElementType::ARRAY)
		return false;
	return std::ranges::any_of(array->extract<BSON::ArrayView>(), [id](const BSON::ElementView& element)
	{
		return element.type() == BSON::ElementType::INT64 && element.extract<Poco::Int64>() == id;
	});
}


// Explicit template instantiation
template OpMsgMessage& OpMsgCursor::nextImpl<Connection>(Connection& connection);
template OpMsgMessage& OpMsgCursor::nextImpl<ReplicaSetConnection>(ReplicaSetConnection& connection);
template void OpMsgCursor::killImpl<Connection>(Connection& connection);
template void OpMsgCursor::killImpl<ReplicaSetConnection>(ReplicaSetConnection& connection);


} // namespace Poco::MongoDB
