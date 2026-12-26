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
#include "Poco/Buffer.h"
#include "Poco/ByteOrder.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <string_view>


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
	/// The deepest nesting level that DocumentView::parse(), validate(), writeDocument() and
	/// extract() accept; the outermost document is level 0.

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
	// Used by the BSON and MongoDB libraries: no part of the public interface.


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

[[noreturn]] PocoBSON_API void throwTooLarge(std::size_t size);
	/// Throws the Poco::RangeException of a value or document of size bytes, larger than MAX_SIZE.

[[noreturn]] PocoBSON_API void throwNullCharacterInRegex();
	/// Throws the Poco::InvalidArgumentException of a regular expression that contains a null character.

void sortRegexOptions(std::span<char> options) noexcept;
	/// Sorts the options of a regular expression in alphabetical order, as BSON requires.

[[nodiscard]] std::string base64Of(const Buffer<unsigned char>& buffer);
	/// Returns buffer in Base64, with padding and without line breaks.

[[nodiscard]] Poco::Int32 loadInt32(const char* data) noexcept;
	/// Returns the little-endian Int32 at data, which needs no alignment.

[[nodiscard]] Poco::Int64 loadInt64(const char* data) noexcept;
	/// Returns the little-endian Int64 at data, which needs no alignment.

[[nodiscard]] Poco::UInt64 loadUInt64(const char* data) noexcept;
	/// Returns the little-endian UInt64 at data, which needs no alignment.

[[nodiscard]] double loadDouble(const char* data) noexcept;
	/// Returns the little-endian IEEE 754 double at data, which needs no alignment.

template <typename T>
char* storeLittleEndian(char* target, T value) noexcept;
	/// Writes the integer value little-endian at target, which needs no alignment; returns the end.

char* storeDouble(char* target, double value) noexcept;
	/// Writes the IEEE 754 double value little-endian at target, which needs no alignment; returns the end.

char* storeBytes(char* target, const void* source, std::size_t size) noexcept;
	/// Copies size bytes from source to target; source may be null if size is 0. Returns the end.

[[nodiscard]] std::size_t elementSize(std::string_view name, std::size_t valueSize) noexcept;
	/// Returns the size of an element with the given name and a value of valueSize bytes.

char* encodeElementHeader(char* target, ElementType type, std::string_view name) noexcept;
	/// Writes the type and the name of an element; returns where the value goes.

[[nodiscard]] constexpr int hexDigitValue(char c) noexcept;
	/// Returns the value of a hexadecimal digit in either case, or -1.
	/// Hand-written: Poco::NumberParser is not constexpr, nor is std::from_chars before C++23.

[[nodiscard]] constexpr bool isDecimalDigit(char c) noexcept;
	/// Returns true for 0 to 9. Hand-written: Poco::Ascii is not constexpr.

template <typename F>
constexpr void forEachLittleEndianByte(Poco::UInt64 value, std::size_t size, F store);
	/// Calls store(char) with the size low-order bytes of value, the least significant first.
	/// constexpr, unlike storeLittleEndian().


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


template <typename T>
inline char* storeLittleEndian(char* target, T value) noexcept
{
	const T littleEndian = Poco::ByteOrder::toLittleEndian(value);
	std::memcpy(target, &littleEndian, sizeof(littleEndian));
	return target + sizeof(littleEndian);
}


inline char* storeDouble(char* target, double value) noexcept
{
	return storeLittleEndian(target, std::bit_cast<Poco::UInt64>(value));
}


inline char* storeBytes(char* target, const void* source, std::size_t size) noexcept
{
	// memcpy() must not receive a null source, which an empty view may have.
	if (size != 0)
		std::memcpy(target, source, size);
	return target + size;
}


inline std::size_t elementSize(std::string_view name, std::size_t valueSize) noexcept
{
	// The type, the name and its terminator, the value.
	return 1 + name.size() + 1 + valueSize;
}


inline char* encodeElementHeader(char* target, ElementType type, std::string_view name) noexcept
{
	*target++ = static_cast<char>(type);
	target = storeBytes(target, name.data(), name.size());
	*target++ = '\0';
	return target;
}


inline void sortRegexOptions(std::span<char> options) noexcept
{
	// Sorted as unsigned bytes, so that the order does not depend on the signedness of char.
	// An insertion sort for the usual few options, as std::ranges::sort is not inlined.
	constexpr std::size_t INSERTION_SORT_LIMIT = 16;
	const auto unsignedByte = [](char option) { return static_cast<unsigned char>(option); };
	if (options.size() > INSERTION_SORT_LIMIT)
	{
		std::ranges::sort(options, {}, unsignedByte);
		return;
	}
	for (auto next = options.begin() + (options.empty() ? 0 : 1); next != options.end(); ++next)
	{
		const char option = *next;
		auto hole = next;
		for (; hole != options.begin() && unsignedByte(hole[-1]) > unsignedByte(option); --hole)
			*hole = hole[-1];
		*hole = option;
	}
}


constexpr int hexDigitValue(char c) noexcept
{
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}


constexpr bool isDecimalDigit(char c) noexcept
{
	return c >= '0' && c <= '9';
}


template <typename F>
constexpr void forEachLittleEndianByte(Poco::UInt64 value, std::size_t size, F store)
{
	for (std::size_t i = 0; i < size; ++i)
		store(static_cast<char>((value >> (8 * i)) & 0xFF));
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
