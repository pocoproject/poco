//
// LiteralEvent.h
//
// Library: BSON
// Package: BSON
// Module:  LiteralEvent
//
// The events, errors and capacities of a parsed BSON literal.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_LiteralEvent_INCLUDED
#define BSON_LiteralEvent_INCLUDED


#include "Poco/BSON/BSON.h"
#include <cstddef>
#include <string_view>


namespace Poco::BSON::Impl {
	// Used by the BSON literals: no part of the public interface.


enum class LiteralForm: unsigned char
	/// The form of a literal, decided by its first character.
{
	DOCUMENT, /// {...}
	ARRAY     /// [...]
};


enum class LiteralSyntax: unsigned char
	/// The syntax that a parse accepts.
{
	LITERAL,     /// a literal
	READ_PATTERN /// a document whose member values are value placeholders or read patterns
};


enum class LiteralError: unsigned char
	/// The first error of a literal. No enumerator is a name that windows.h,
	/// math.h or cmath define as a macro.
{
	NONE,                        /// no error
	EXPECTED_DOCUMENT_OR_ARRAY,  /// the text does not start with { or [
	UNEXPECTED_END,              /// the text ends inside a document or array
	EXPECTED_VALUE,
	EXPECTED_NAME,               /// a member starts with neither a name nor ?
	EXPECTED_COLON,
	EXPECTED_COMMA_OR_CLOSE,
	TRAILING_COMMA,              /// a comma before } or ]
	TRAILING_CHARACTERS,         /// characters after the outermost document or array
	UNTERMINATED_STRING,
	CONTROL_CHARACTER_IN_STRING, /// an unescaped character below U+0020
	INVALID_ESCAPE,              /// an unknown or malformed escape, or a lone surrogate
	INVALID_UTF8,
	NULL_CHARACTER_IN_NAME,      /// \u0000 in a name
	DUPLICATE_NAME,              /// a constant name appears twice in a document
	INVALID_NUMBER,
	INTEGER_OUT_OF_RANGE,        /// an integer beyond Int64, or beyond Int32 in $numberInt
	TOO_MANY_DIGITS,             /// a double with more than 40 significant digits
	DOUBLE_OUT_OF_RANGE,         /// above the largest double
	DOUBLE_ROUNDS_TO_ZERO,       /// a value other than zero that rounds to zero
	TOO_DEEP,                    /// nesting deeper than MAX_LITERAL_DEPTH
	INVALID_TYPE_WRAPPER,        /// a type wrapper whose members or JSON types differ from its form
	UNSUPPORTED_TYPE_WRAPPER,    /// a deprecated type wrapper or the Extended JSON v1 binary form
	PLACEHOLDER_IN_TYPE_WRAPPER,
	INVALID_OBJECT_ID,
	INVALID_DATE,
	INVALID_UUID,
	INVALID_BASE64,
	INVALID_SUBTYPE,
	DECIMAL_SYNTAX,
	DECIMAL_INEXACT,             /// a $numberDecimal that needs rounding
	DECIMAL_OVERFLOW,
	INVALID_REGULAR_EXPRESSION,  /// a null character in the pattern or the options
	INVALID_TIMESTAMP,
	NOT_A_READ_PATTERN           /// a constant, array or type wrapper in a read pattern
};


inline constexpr int MAX_LITERAL_DEPTH = 64;
	/// The deepest nesting level inside one literal; the outermost document or array is level 0.


struct LiteralEvent
	/// A part of a parsed literal. The size fields and terminators of documents and
	/// arrays are not in the bytes: OPEN and CLOSE stand for them.
{
	enum class Kind: unsigned char
		/// What a part is.
	{
		BYTES,   /// constant value bytes
		OPEN,    /// the start of a document or array
		CLOSE,   /// the end of a document or array
		ELEMENT, /// an element header: type, name, terminator; the type is 0 for a value placeholder
		VALUE,   /// a value placeholder, after its ELEMENT
		MEMBERS  /// a member placeholder
	};

	Kind kind = Kind::BYTES;     /// the kind of the part
	bool array = false;         /// except OPEN, CLOSE: the container that holds the part is an array
	int level = 0;              /// OPEN, CLOSE: the level of the container; otherwise of the container that holds the part
	std::size_t offset = 0;     /// the position in the bytes
	std::size_t length = 0;     /// BYTES, ELEMENT: the number of bytes; OPEN: the number of events up to its CLOSE
	std::size_t index = 0;      /// OPEN, CLOSE: the container; VALUE, MEMBERS: the placeholder
	std::size_t textOffset = 0; /// the position in the text: the name, value, placeholder or bracket
};


struct LiteralPosition
	/// A position in the text of a literal.
{
	std::size_t line = 1;   /// 1 is the line of R"(
	std::size_t column = 1; /// in bytes, from 1
};


struct LiteralCapacities
	/// The capacities of a LiteralParser, or the parts that a parse used.
{
	std::size_t bytes = 0;        /// the BSON bytes of the constants
	std::size_t events = 0;
	std::size_t placeholders = 0;
	std::size_t containers = 0;   /// the documents and arrays

	[[nodiscard]] constexpr bool operator == (const LiteralCapacities& other) const noexcept = default;
};


[[nodiscard]] constexpr LiteralPosition literalPosition(std::string_view text, std::size_t offset) noexcept;
	/// Returns the line and column of offset in text.

template <LiteralError CODE, std::size_t LINE, std::size_t COLUMN>
consteval void reportLiteralError();
	/// Fails the compilation unless CODE is NONE. The error, line and column are the
	/// template arguments, which the compiler shows in the message.


//
// inlines
//
constexpr LiteralPosition literalPosition(std::string_view text, std::size_t offset) noexcept
{
	LiteralPosition position;
	const std::size_t end = offset < text.size() ? offset : text.size();
	for (std::size_t i = 0; i < end; ++i)
	{
		if (text[i] == '\n')
		{
			++position.line;
			position.column = 1;
		}
		else
		{
			++position.column;
		}
	}
	return position;
}


template <LiteralError CODE, std::size_t LINE, std::size_t COLUMN>
consteval void reportLiteralError()
{
	static_assert(CODE == LiteralError::NONE, "malformed BSON literal: see the error, line and column in the template arguments");
}


} // namespace Poco::BSON::Impl


#endif // BSON_LiteralEvent_INCLUDED
