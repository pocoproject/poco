//
// Database.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  Database
//
// Definition of the Database class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_Database_INCLUDED
#define MongoDB_Database_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/MongoDB/OpMsgCursor.h"


namespace Poco::MongoDB {


class MongoDB_API Database
	/// Database is a helper class for creating requests. MongoDB works with
	/// collection names and uses the part before the first dot as the name of
	/// the database.
{
public:

	enum IndexOptions {
		INDEX_UNIQUE        = 1 << 0,
			///< For new indexes with conditional-inclusion semantics, prefer
			///< partialFilterExpression (see createIndex with extraOptions)
			///< over INDEX_SPARSE.
		INDEX_SPARSE        = 1 << 1,
		INDEX_HIDDEN        = 1 << 3
			///< Hide the index from the query planner (since MongoDB 4.4).
	};

	using FieldIndex = std::tuple<std::string, bool>;
		/// name of the field to index, ascending order (true), descending order (false)

	using IndexedFields = std::vector<FieldIndex>;
		/// Vector of fields to create index on

	explicit Database(const std::string& name);
		/// Creates a Database for the database with the given name.

	virtual ~Database();
		/// Destroys the Database.

	[[nodiscard]] const std::string& name() const;
		/// Database name

	[[nodiscard]] bool authenticate(Connection& connection, const std::string& username, const std::string& password, const std::string& method = std::string());
		/// Authenticates against the database using the given connection,
		/// username and password, and authentication method:
		///
		///   - "SCRAM-SHA-256" (MongoDB 4.0+)
		///   - "SCRAM-SHA-1"   (MongoDB 3.0+)
		///
		/// With an empty method, the mechanism is the one that the server
		/// reports for the user: SCRAM-SHA-256 if it is listed, otherwise
		/// SCRAM-SHA-1.
		///
		/// MONGODB-CR is not supported (requires the legacy wire protocol).
		///
		/// SCRAM-SHA-256 accepts ASCII passwords only; SASLprep (RFC 4013)
		/// is not implemented. Non-ASCII throws Poco::NotImplementedException.
		///
		/// Returns true on success, and false only if the server rejects the
		/// credentials. Throws Poco::ProtocolException for any other error
		/// reply, with the message and the code of the server, for example
		/// when the user has no credentials for the method, and for a reply
		/// that fails the checks of the mechanism, among them a server nonce
		/// that does not extend the client nonce and an iteration count below
		/// 4096 (RFC 5802, section 5.1).

	[[nodiscard]] Document::Ptr queryBuildInfo(Connection& connection) const;
		/// Queries server build info using OP_MSG protocol.

	[[nodiscard]] Document::Ptr queryServerHello(Connection& connection) const;
		/// Queries hello response from server using OP_MSG protocol.

	[[nodiscard]] Int64 count(Connection& connection, const std::string& collectionName) const;
		/// Counts documents in the given collection using the aggregation
		/// framework ([{$count: "n"}]) over OP_MSG. Aggregation-based counting
		/// is preferred over the legacy "count" command because it is part of
		/// the Stable API v1 (since MongoDB 5.0), is accurate on sharded
		/// clusters (the legacy command can over-report due to orphaned
		/// documents), and is permitted in multi-document transactions.
		///
		/// If the command fails, -1 is returned.

	[[nodiscard]] SharedPtr<OpMsgMessage> createOpMsgMessage(const std::string& collectionName) const;
		/// Creates OpMsgMessage for the given collection.

	[[nodiscard]] SharedPtr<OpMsgMessage> createOpMsgMessage() const;
		/// Creates OpMsgMessage for database commands that do not require collection as an argument.

	[[nodiscard]] SharedPtr<OpMsgCursor> createOpMsgCursor(const std::string& collectionName) const;
		/// Creates OpMsgCursor for the given collection.

	Document::Ptr createIndex(
		Connection& connection,
		const std::string& collection,
		const IndexedFields& indexedFields,
		const std::string &indexName,
		unsigned long options = 0,
		int expirationSeconds = 0,
		int version = 0);
		/// Creates an index. The document returned is the response body.
		/// For more info look at the createIndex information on the MongoDB
		/// website. (new wire protocol)
		///
		/// Leave version at 0 to use the server default (v=2 since MongoDB 3.4).
		/// Setting v=1 is only for compatibility with pre-3.4 servers and is
		/// incompatible with text, wildcard, and several other modern index
		/// types.

	Document::Ptr createIndex(
		Connection& connection,
		const std::string& collection,
		const IndexedFields& indexedFields,
		const std::string& indexName,
		Document::Ptr extraOptions,
		unsigned long options = 0,
		int expirationSeconds = 0,
		int version = 0);
		/// Creates an index, allowing arbitrary additional fields in the
		/// per-index spec via extraOptions. Every element of extraOptions
		/// is added to the index spec document on top of the fields derived
		/// from indexedFields, indexName, options, expirationSeconds and
		/// version. Typical keys to pass in extraOptions include:
		///
		///   - "partialFilterExpression" (Document): partial indexes,
		///     MongoDB 3.2+. Preferred over INDEX_SPARSE for new code.
		///   - "collation" (Document): per-index collation, MongoDB 3.4+.
		///   - "wildcardProjection" (Document): wildcard / compound-wildcard
		///     indexes (the wildcard field itself is specified as "$**" or
		///     "path.$**" in indexedFields).
		///   - "weights", "default_language", "language_override" (text indexes).
		///   - "2dsphereIndexVersion", "bits", "min", "max" (geo indexes).
		///
		/// The document returned is the createIndexes response body.

	Document::Ptr dropIndex(
		Connection& connection,
		const std::string& collection,
		const std::string& indexName);
		/// Drops the index with the given name from the collection. Passing "*"
		/// drops all indexes except the _id index; prefer dropAllIndexes() for
		/// that. The document returned is the dropIndexes response body.
		/// (new wire protocol)

	Document::Ptr dropIndex(
		Connection& connection,
		const std::string& collection,
		const IndexedFields& indexedFields);
		/// Drops the index matching the given key specification (the same
		/// IndexedFields form accepted by createIndex). The document returned
		/// is the dropIndexes response body. (new wire protocol)

	Document::Ptr dropAllIndexes(
		Connection& connection,
		const std::string& collection);
		/// Drops all indexes on the collection except the _id index (and, on a
		/// sharded collection, the shard key index). The document returned is
		/// the dropIndexes response body. (new wire protocol)

	static const std::string AUTH_SCRAM_SHA1;
		/// SCRAM-SHA-1 authentication mechanism (MongoDB 3.0+).

	static const std::string AUTH_SCRAM_SHA256;
		/// SCRAM-SHA-256 authentication mechanism (MongoDB 4.0+).

	enum WireVersion
		/// Wire version as reported by the command hello.
		/// See details in MongoDB github, repository specifications.
		/// @see queryServerHello
	{
		VER_26		= 1,
		VER_26_2	= 2,
		VER_30		= 3,
		VER_32		= 4,
		VER_34		= 5,
		VER_36		= 6, ///< First wire version that supports OP_MSG
		VER_40		= 7,
		VER_42		= 8,
		VER_44		= 9,
		VER_50		= 13,
		VER_51		= 14, ///< First wire version that supports *only* OP_MSG
		VER_52		= 15,
		VER_53		= 16,
		VER_60		= 17,
		VER_61		= 18,
		VER_62		= 19,
		VER_63		= 20,
		VER_70		= 21,
		VER_71		= 22,
		VER_72		= 23,
		VER_73		= 24,
		VER_80		= 25,
		VER_81		= 26,
		VER_82		= 27,
		VER_83		= 28,
		VER_90		= 29
	};

protected:
	[[nodiscard]] bool authSCRAM(Connection& connection, const std::string& username, const std::string& password);
		/// Performs SCRAM-SHA-1 authentication.

	[[nodiscard]] bool authSCRAM256(Connection& connection, const std::string& username, const std::string& password);
		/// Performs SCRAM-SHA-256 authentication. ASCII passwords only.

private:
	std::string _dbname;
};


//
// inlines
//
inline const std::string& Database::name() const
{
	return _dbname;
}


inline SharedPtr<OpMsgMessage>
Database::createOpMsgMessage(const std::string& collectionName) const
{
	return new OpMsgMessage(_dbname, collectionName);
}


inline SharedPtr<OpMsgMessage>
Database::createOpMsgMessage() const
{
	// Collection name for database commands is not needed.
	return createOpMsgMessage("");
}


inline SharedPtr<OpMsgCursor>
Database::createOpMsgCursor(const std::string& collectionName) const
{
	return new OpMsgCursor(_dbname, collectionName);
}


} // namespace Poco::MongoDB


#endif // MongoDB_Database_INCLUDED
