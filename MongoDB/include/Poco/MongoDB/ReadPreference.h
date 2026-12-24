//
// ReadPreference.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  ReadPreference
//
// Definition of the ReadPreference class.
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_ReadPreference_INCLUDED
#define MongoDB_ReadPreference_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/ServerDescription.h"
#include <vector>


namespace Poco::MongoDB {


class TopologyDescription;  // Forward declaration


class MongoDB_API ReadPreference
	/// Configures read preference mode and constraints for MongoDB operations.
	///
	/// Read preferences determine which replica set members receive read
	/// operations. The five read preference modes are:
	///
	/// - Primary: Read from the primary only (default, strongest consistency)
	/// - PrimaryPreferred: Read from primary, fallback to secondary
	/// - Secondary: Read from secondary only (distributes load)
	/// - SecondaryPreferred: Read from secondary, fallback to primary
	/// - Nearest: Read from a member (primary or secondary) with a low round-trip time
	///
	/// The read preference selects a server. A connection of a ReplicaSet sends it
	/// with every request, as the element $readPreference of the body, unless the mode
	/// is Primary or the server is a standalone server.
	///
	/// Additional constraints:
	/// - Tag sets: Target specific replica set members by tags
	/// - Max staleness: Limit how stale secondary data can be
	///
	/// Nearest selects among the members whose round-trip time is at most 15 ms
	/// above the lowest one. The time is that of the last hello command.
	///
	/// See the page "MongoDB Replica Sets" of the user guide for examples.
	///
	/// THREAD SAFETY:
	/// An object is not changed after construction. Without tags it can be used by
	/// several threads at the same time. With tags, several threads can pass it to the
	/// functions of one ReplicaSet at the same time; any other use of the object by
	/// several threads, a copy included, is not safe, as for a Document.
{
public:
	enum class Mode
		/// Read preference mode enumeration
	{
		Primary,              /// Read from primary only
		PrimaryPreferred,     /// Read from primary, fallback to secondary
		Secondary,            /// Read from secondary only
		SecondaryPreferred,   /// Read from secondary, fallback to primary
		Nearest               /// Read from a member with a low round-trip time
	};

	using enum Mode;

	static constexpr Poco::Int64 NO_MAX_STALENESS = -1;
		/// Constant indicating no max staleness constraint

	explicit ReadPreference(Mode mode = Primary);
		/// Creates a ReadPreference with the specified mode.

	ReadPreference(Mode mode, const Document& tags, Poco::Int64 maxStalenessSeconds = NO_MAX_STALENESS);
		/// Creates a ReadPreference with mode, tag set, and optional max staleness.
		/// maxStalenessSeconds: maximum replication lag in seconds (-1 for no limit)

	ReadPreference(const ReadPreference& other);
		/// Copy constructor.

	ReadPreference(ReadPreference&& other) noexcept;
		/// Move constructor.

	~ReadPreference();
		/// Destroys the ReadPreference.

	ReadPreference& operator=(const ReadPreference& other);
		/// Assignment operator.

	ReadPreference& operator=(ReadPreference&& other) noexcept;
		/// Move assignment operator.

	[[nodiscard]] Mode mode() const;
		/// Returns the read preference mode.

	[[nodiscard]] const Document& tags() const;
		/// Returns the tag set for server selection.

	[[nodiscard]] Poco::Int64 maxStalenessSeconds() const;
		/// Returns the max staleness in seconds, or NO_MAX_STALENESS if not set.

	[[nodiscard]] std::vector<ServerDescription> selectServers(
		const TopologyDescription& topology,
		Poco::Int64 heartbeatFrequencyUs = 10000000) const;
		/// Selects eligible servers from the topology based on this read preference.
		/// heartbeatFrequencyUs is the topology monitoring interval in microseconds,
		/// used in the maxStalenessSeconds calculation per the MongoDB Server Selection spec.
		/// See: https://github.com/mongodb/specifications/blob/master/source/server-selection/server-selection.md
		/// Defaults to 10 seconds (10000000 us) per the MongoDB specification.
		/// Returns a vector of eligible servers.
		/// If no servers match, returns an empty vector.

	[[nodiscard]] std::string toString() const;
		/// Returns a string representation of the read preference.

	[[nodiscard]] static ReadPreference primary();
		/// Factory method for Primary read preference.

	[[nodiscard]] static ReadPreference primaryPreferred();
		/// Factory method for PrimaryPreferred read preference.

	[[nodiscard]] static ReadPreference secondary();
		/// Factory method for Secondary read preference.

	[[nodiscard]] static ReadPreference secondaryPreferred();
		/// Factory method for SecondaryPreferred read preference.

	[[nodiscard]] static ReadPreference nearest();
		/// Factory method for Nearest read preference.

private:
	[[nodiscard]] bool matchesTags(const ServerDescription& server) const;
	[[nodiscard]] std::vector<ServerDescription> filterByTags(const std::vector<ServerDescription>& servers) const;
	[[nodiscard]] std::vector<ServerDescription> filterByMaxStaleness(const std::vector<ServerDescription>& servers,
		const ServerDescription& primary, Poco::Int64 heartbeatFrequencyUs) const;
	[[nodiscard]] std::vector<ServerDescription> selectByNearest(const std::vector<ServerDescription>& servers) const;

	Mode _mode{Primary};
	Document _tags;
	Poco::Int64 _maxStalenessSeconds{NO_MAX_STALENESS};
};


//
// inlines
//


inline ReadPreference::Mode ReadPreference::mode() const
{
	return _mode;
}


inline const Document& ReadPreference::tags() const
{
	return _tags;
}


inline Poco::Int64 ReadPreference::maxStalenessSeconds() const
{
	return _maxStalenessSeconds;
}


inline ReadPreference ReadPreference::primary()
{
	return ReadPreference(Primary);
}


inline ReadPreference ReadPreference::primaryPreferred()
{
	return ReadPreference(PrimaryPreferred);
}


inline ReadPreference ReadPreference::secondary()
{
	return ReadPreference(Secondary);
}


inline ReadPreference ReadPreference::secondaryPreferred()
{
	return ReadPreference(SecondaryPreferred);
}


inline ReadPreference ReadPreference::nearest()
{
	return ReadPreference(Nearest);
}


} // namespace Poco::MongoDB


#endif // MongoDB_ReadPreference_INCLUDED
