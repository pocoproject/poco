//
// Format.h
//
// Library: BSON
// Package: BSON
// Module:  Format
//
// Element types, limits and byte-level helpers of the BSON format.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_Format_INCLUDED
#define BSON_Format_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/ByteOrder.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include <bit>
#include <cstddef>
#include <cstring>
#include <limits>


namespace Poco::BSON {


enum class ElementType: unsigned char
	/// The element types that this library reads and writes.
	///
	/// The deprecated types (undefined, DBPointer, symbol, JavaScript code with
	/// scope) and unknown types are not listed: reading them throws
	/// Poco::NotImplementedException.
{
	DOUBLE     = 0x01, /// 64-bit IEEE 754 floating point
	STRING     = 0x02, /// UTF-8 string
	DOCUMENT   = 0x03, /// embedded document
	ARRAY      = 0x04, /// array, a document with the names "0", "1", ...
	BINARY     = 0x05, /// binary data with a subtype
	OBJECT_ID  = 0x07, /// ObjectId
	BOOLEAN    = 0x08, /// boolean
	DATE_TIME  = 0x09, /// UTC datetime, milliseconds since the Unix epoch
	NULL_VALUE = 0x0A, /// null
	REGEX      = 0x0B, /// regular expression: pattern and options
	JAVASCRIPT = 0x0D, /// JavaScript code
	INT32      = 0x10, /// 32-bit integer
	TIMESTAMP  = 0x11, /// BSONTimestamp
	INT64      = 0x12, /// 64-bit integer
	DECIMAL128 = 0x13, /// Decimal128
	MAX_KEY    = 0x7F, /// MaxKey
	MIN_KEY    = 0xFF  /// MinKey
};


inline constexpr int MAX_DEPTH = 512;
	/// The deepest nesting level that DocumentView::parse() and validate() accept; the
	/// outermost document is level 0. The other functions of this library do not recurse.

inline constexpr std::size_t MAX_SIZE = 0x7FFFFFFF;
	/// The largest size that a BSON length field states.

inline constexpr std::size_t MIN_DOCUMENT_SIZE = 5;
	/// The size of an empty document: the size field and the terminator.

inline constexpr std::size_t MIN_STRING_SIZE = 1;
	/// The size that the length field of an empty string states: the terminator.


[[nodiscard]] Poco::Timestamp timestampFromMilliseconds(Poco::Int64 milliseconds) noexcept;
	/// Returns the BSON datetime, in milliseconds since the Unix epoch, as a Timestamp.
	/// A value outside the range that Poco::DateTime accepts (the years -4713 to 9999)
	/// is clamped to it, so that formatting the result cannot fail.

[[nodiscard]] Poco::Int64 millisecondsFromTimestamp(const Poco::Timestamp& timestamp) noexcept;
	/// Returns the timestamp as a BSON datetime: the milliseconds since the Unix epoch,
	/// truncated toward zero.

[[nodiscard]] Poco::UInt64 encodeTimestamp(const BSONTimestamp& timestamp);
	/// Returns the value of a BSON timestamp as it is stored: the seconds since the Unix
	/// epoch in the high 32 bits, the increment in the low 32 bits.
	/// Throws Poco::RangeException if the time is before 1970-01-01T00:00:00Z or after
	/// 2106-02-07T06:28:15Z; fractions of a second are dropped.

[[nodiscard]] BSONTimestamp decodeTimestamp(Poco::UInt64 value) noexcept;
	/// Returns the BSON timestamp stored as value, the inverse of encodeTimestamp().


namespace Impl {
	// Used by the inline functions of the BSON headers: no part of the public
	// interface.


inline constexpr std::size_t BOOLEAN_SIZE = 1;
inline constexpr std::size_t INT32_SIZE = 4;
inline constexpr std::size_t INT64_SIZE = 8;
inline constexpr std::size_t DECIMAL128_SIZE = 16;
inline constexpr std::size_t UUID_SIZE = 16;
inline constexpr std::size_t STRING_OVERHEAD = INT32_SIZE + 1;
	/// The length field and the terminator of a string value.
inline constexpr std::size_t BINARY_OVERHEAD = INT32_SIZE + 1;
	/// The length field and the subtype of a binary value.


inline constexpr Poco::Timestamp::TimeVal MIN_DATE_TIME = -210895056000000000;
	/// The earliest time Poco::DateTime accepts, DateTime(-4713, 1, 1), in microseconds since the Unix epoch.
inline constexpr Poco::Timestamp::TimeVal MAX_DATE_TIME = 253402300799999999;
	/// The latest time Poco::DateTime accepts, DateTime(9999, 12, 31, 23, 59, 59, 999, 999).

[[noreturn]] PocoBSON_API void throwTimestampOutOfRange();
	/// Throws the Poco::RangeException of encodeTimestamp().

[[nodiscard]] Poco::Int32 loadInt32(const char* data) noexcept;
	/// Returns the little-endian Int32 at data, which needs no alignment.

[[nodiscard]] Poco::Int64 loadInt64(const char* data) noexcept;
	/// Returns the little-endian Int64 at data, which needs no alignment.

[[nodiscard]] Poco::UInt64 loadUInt64(const char* data) noexcept;
	/// Returns the little-endian UInt64 at data, which needs no alignment.

[[nodiscard]] double loadDouble(const char* data) noexcept;
	/// Returns the little-endian IEEE 754 double at data, which needs no alignment.


//
// inlines
//
inline Poco::Int32 loadInt32(const char* data) noexcept
{
	Poco::Int32 value = 0;
	std::memcpy(&value, data, sizeof(value));
	return Poco::ByteOrder::fromLittleEndian(value);
}


inline Poco::Int64 loadInt64(const char* data) noexcept
{
	Poco::Int64 value = 0;
	std::memcpy(&value, data, sizeof(value));
	return Poco::ByteOrder::fromLittleEndian(value);
}


inline Poco::UInt64 loadUInt64(const char* data) noexcept
{
	Poco::UInt64 value = 0;
	std::memcpy(&value, data, sizeof(value));
	return Poco::ByteOrder::fromLittleEndian(value);
}


inline double loadDouble(const char* data) noexcept
{
	return std::bit_cast<double>(loadUInt64(data));
}


} // namespace Impl


//
// inlines
//
inline Poco::Timestamp timestampFromMilliseconds(Poco::Int64 milliseconds) noexcept
{
	if (milliseconds > Impl::MAX_DATE_TIME / Poco::Timespan::MILLISECONDS)
		return Poco::Timestamp(Impl::MAX_DATE_TIME);
	if (milliseconds < Impl::MIN_DATE_TIME / Poco::Timespan::MILLISECONDS)
		return Poco::Timestamp(Impl::MIN_DATE_TIME);
	return Poco::Timestamp(milliseconds * Poco::Timespan::MILLISECONDS);
}


inline Poco::Int64 millisecondsFromTimestamp(const Poco::Timestamp& timestamp) noexcept
{
	return timestamp.epochMicroseconds() / Poco::Timespan::MILLISECONDS;
}


inline Poco::UInt64 encodeTimestamp(const BSONTimestamp& timestamp)
{
	const Poco::Timestamp::TimeVal time = timestamp.ts.epochMicroseconds();
	if (time < 0 || time / Poco::Timestamp::resolution() > std::numeric_limits<Poco::UInt32>::max())
		Impl::throwTimestampOutOfRange();
	const auto seconds = static_cast<Poco::UInt64>(time / Poco::Timestamp::resolution());
	return (seconds << std::numeric_limits<Poco::UInt32>::digits) | timestamp.inc;
}


inline BSONTimestamp decodeTimestamp(Poco::UInt64 value) noexcept
{
	// Not Timestamp::fromEpochTime(): the seconds are unsigned 32-bit,
	// which std::time_t cannot hold where it is a signed 32-bit type.
	const auto seconds = static_cast<Poco::Timestamp::TimeVal>(value >> std::numeric_limits<Poco::UInt32>::digits);
	return BSONTimestamp{
		Poco::Timestamp(seconds * Poco::Timestamp::resolution()),
		static_cast<Poco::UInt32>(value)};
}


} // namespace Poco::BSON


#endif // BSON_Format_INCLUDED
