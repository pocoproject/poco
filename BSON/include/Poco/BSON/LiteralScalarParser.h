//
// LiteralScalarParser.h
//
// Library: BSON
// Package: BSON
// Module:  LiteralScalarParser
//
// The constexpr parsers of the dates, base64 text and UTF-8 sequences in BSON literals.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_LiteralScalarParser_INCLUDED
#define BSON_LiteralScalarParser_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/Format.h"
#include "Poco/Types.h"
#include <array>
#include <chrono>
#include <cstddef>
#include <optional>
#include <string_view>


namespace Poco::BSON::Impl {
	// Used by the BSON literals: no part of the public interface.


class LiteralScalarParser
	/// The parsers of the dates, base64 text and UTF-8 sequences in a literal.
{
public:
	LiteralScalarParser() = delete;

	[[nodiscard]] static constexpr std::optional<Poco::Int64> parseDateTime(std::string_view text) noexcept;
		/// Returns the milliseconds since the Unix epoch of an RFC 3339 date-time with 0 to 3
		/// fraction digits and seconds 0 to 59, or nothing.
		/// Hand-written: Poco::DateTimeParser is not constexpr.

	class Base64Text
		/// Decodes RFC 4648 section 4 base64 with padding, one character at a time.
		/// Hand-written: Poco::Base64Decoder is a stream, not constexpr.
	{
	public:
		Base64Text() = default;
			/// Creates a decoder before the first character.

		template <typename Sink>
		constexpr void add(char c, Sink&& sink) noexcept;
			/// Adds a character of the text; passes the decoded bytes to sink.

		[[nodiscard]] constexpr bool valid() const noexcept;
			/// Returns true if the characters added so far are complete base64 text:
			/// padding where needed, no other character, pad bits 0.

		[[nodiscard]] constexpr std::size_t size() const noexcept;
			/// Returns the number of decoded bytes.

	private:
		[[nodiscard]] static constexpr int digitValue(char c) noexcept;

		template <typename Sink>
		constexpr void emit(Sink& sink) noexcept;

		std::array<unsigned, 4> _quad {};
		std::size_t _count = 0;
		std::size_t _padding = 0;
		std::size_t _size = 0;
		bool _finished = false;
		bool _failed = false;
	};

	[[nodiscard]] static constexpr std::size_t utf8SequenceLength(std::string_view text, std::size_t position) noexcept;
		/// Returns the length of the well-formed UTF-8 sequence (RFC 3629) that starts at
		/// position with a byte above 0x7F, or 0 if it is ill-formed.
		/// Hand-written: Poco::UTF8Encoding is not constexpr.
};


//
// inlines
//


// LiteralScalarParser


constexpr std::size_t LiteralScalarParser::utf8SequenceLength(std::string_view text, std::size_t position) noexcept
{
	const auto byteAt = [text](std::size_t index) { return static_cast<unsigned char>(text[index]); };
	const unsigned lead = byteAt(position);
	std::size_t length = 0;
	unsigned low = 0x80;
	unsigned high = 0xBF;
	if (lead >= 0xC2 && lead <= 0xDF)
	{
		length = 2;
	}
	else if (lead >= 0xE0 && lead <= 0xEF)
	{
		length = 3;
		if (lead == 0xE0) low = 0xA0;   // overlong
		if (lead == 0xED) high = 0x9F;  // surrogates
	}
	else if (lead >= 0xF0 && lead <= 0xF4)
	{
		length = 4;
		if (lead == 0xF0) low = 0x90;   // overlong
		if (lead == 0xF4) high = 0x8F;  // above U+10FFFF
	}
	else
	{
		return 0;
	}
	if (text.size() - position < length) return 0;
	const unsigned second = byteAt(position + 1);
	if (second < low || second > high) return 0;
	for (std::size_t i = 2; i < length; ++i)
	{
		const unsigned next = byteAt(position + i);
		if (next < 0x80 || next > 0xBF) return 0;
	}
	return length;
}


constexpr std::optional<Poco::Int64> LiteralScalarParser::parseDateTime(std::string_view text) noexcept
{
	const auto field = [text](std::size_t offset, std::size_t digits) -> int
	{
		int value = 0;
		for (std::size_t i = offset; i < offset + digits; ++i)
		{
			if (i >= text.size() || !isDecimalDigit(text[i])) return -1;
			value = value * 10 + (text[i] - '0');
		}
		return value;
	};
	// The offsets of the fields in YYYY-MM-DDTHH:MM:SS, each after a separator, and of the fraction or the offset.
	constexpr std::size_t YEAR_DIGITS = 4;
	constexpr std::size_t FIELD_DIGITS = 2;
	constexpr std::size_t MONTH = 5;
	constexpr std::size_t DAY = 8;
	constexpr std::size_t HOUR = 11;
	constexpr std::size_t MINUTE = 14;
	constexpr std::size_t SECOND = 17;
	constexpr std::size_t FRACTION = 19;
	constexpr std::size_t MAX_FRACTION_DIGITS = 3;
	// The time offset +HH:MM.
	constexpr std::size_t OFFSET_HOUR = 1;
	constexpr std::size_t OFFSET_MINUTE = 4;
	constexpr std::size_t OFFSET_LENGTH = 6;
	if (text.size() <= FRACTION || text[MONTH - 1] != '-' || text[DAY - 1] != '-' ||
		(text[HOUR - 1] != 'T' && text[HOUR - 1] != 't') || text[MINUTE - 1] != ':' || text[SECOND - 1] != ':')
		return {};
	const int year = field(0, YEAR_DIGITS);
	const int month = field(MONTH, FIELD_DIGITS);
	const int day = field(DAY, FIELD_DIGITS);
	const int hour = field(HOUR, FIELD_DIGITS);
	const int minute = field(MINUTE, FIELD_DIGITS);
	const int second = field(SECOND, FIELD_DIGITS);
	if (year < 0 || month < 0 || day < 0 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59)
		return {};

	std::size_t position = FRACTION;
	int milliseconds = 0;
	if (text[position] == '.')
	{
		const std::size_t start = ++position;
		while (position < text.size() && isDecimalDigit(text[position])) ++position;
		const std::size_t digits = position - start;
		if (digits == 0 || digits > MAX_FRACTION_DIGITS)
			return {};
		milliseconds = field(start, digits);
		for (std::size_t i = digits; i < MAX_FRACTION_DIGITS; ++i) milliseconds *= 10;
	}

	int offsetMinutes = 0;
	if (position + 1 == text.size() && (text[position] == 'Z' || text[position] == 'z'))
	{
		offsetMinutes = 0;
	}
	else if (position + OFFSET_LENGTH == text.size() && (text[position] == '+' || text[position] == '-') && text[position + OFFSET_MINUTE - 1] == ':')
	{
		const int offsetHour = field(position + OFFSET_HOUR, FIELD_DIGITS);
		const int offsetMinute = field(position + OFFSET_MINUTE, FIELD_DIGITS);
		if (offsetHour < 0 || offsetHour > 23 || offsetMinute < 0 || offsetMinute > 59)
			return {};
		offsetMinutes = offsetHour * 60 + offsetMinute;
		if (text[position] == '-') offsetMinutes = -offsetMinutes;
	}
	else
	{
		return {};
	}

	const std::chrono::year_month_day date{
		std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)}, std::chrono::day{static_cast<unsigned>(day)}};
	if (!date.ok())
		return {};
	// Milliseconds first: the representation of days and minutes may be 32 bits, too narrow for minutes since the epoch.
	const std::chrono::milliseconds time = std::chrono::milliseconds{std::chrono::sys_days{date}.time_since_epoch()} +
		std::chrono::hours{hour} + std::chrono::minutes{minute - offsetMinutes} + std::chrono::seconds{second} +
		std::chrono::milliseconds{milliseconds};
	return static_cast<Poco::Int64>(time.count());
}


// LiteralScalarParser::Base64Text


template <typename Sink>
constexpr void LiteralScalarParser::Base64Text::add(char c, Sink&& sink) noexcept
{
	if (_failed) return;
	if (_finished)
	{
		_failed = true;
		return;
	}
	if (c == '=')
	{
		if (_count < 2)
		{
			_failed = true;
			return;
		}
		_quad[_count++] = 0;
		++_padding;
		if (_count == 4) emit(sink);
		return;
	}
	const int value = digitValue(c);
	if (value < 0 || _padding != 0)
	{
		_failed = true;
		return;
	}
	_quad[_count++] = static_cast<unsigned>(value);
	if (_count == 4) emit(sink);
}


constexpr bool LiteralScalarParser::Base64Text::valid() const noexcept
{
	return !_failed && _count == 0;
}


constexpr std::size_t LiteralScalarParser::Base64Text::size() const noexcept
{
	return _size;
}


constexpr int LiteralScalarParser::Base64Text::digitValue(char c) noexcept
{
	if (c >= 'A' && c <= 'Z') return c - 'A';
	if (c >= 'a' && c <= 'z') return c - 'a' + 26;
	if (c >= '0' && c <= '9') return c - '0' + 52;
	if (c == '+') return 62;
	if (c == '/') return 63;
	return -1;
}


template <typename Sink>
constexpr void LiteralScalarParser::Base64Text::emit(Sink& sink) noexcept
{
	const unsigned bits = (_quad[0] << 18) | (_quad[1] << 12) | (_quad[2] << 6) | _quad[3];
	const std::size_t bytes = 3 - _padding;
	// The bits below the last decoded byte must be 0.
	const unsigned padBits = bits & ((1u << (8 * _padding)) - 1);
	if (padBits != 0)
	{
		_failed = true;
		return;
	}
	for (std::size_t i = 0; i < bytes; ++i)
		sink(static_cast<char>((bits >> (16 - 8 * i)) & 0xFF));
	_size += bytes;
	_count = 0;
	_finished = _padding != 0;
}


} // namespace Poco::BSON::Impl


#endif // BSON_LiteralScalarParser_INCLUDED
