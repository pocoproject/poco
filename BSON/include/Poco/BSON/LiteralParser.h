//
// LiteralParser.h
//
// Library: BSON
// Package: BSON
// Module:  LiteralParser
//
// The constexpr parser of the text of BSON literals.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_LiteralParser_INCLUDED
#define BSON_LiteralParser_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/DecimalParser.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JSONNumber.h"
#include "Poco/BSON/LiteralEvent.h"
#include "Poco/BSON/LiteralScalarParser.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/Types.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>


namespace Poco::BSON::Impl {
	// Used by the BSON literals: no part of the public interface.


template <LiteralCapacities C>
class LiteralParser
	/// Parses the text of a literal into the BSON bytes of its constants and the events
	/// between them. constexpr, also at run time with fixed capacities: a capacity that
	/// is too small stops the parse and sets capacityExceeded().
	/// Hand-written: no constexpr JSON parser exists in the project or the standard library.
{
public:
	LiteralParser() = delete;

	constexpr LiteralParser(std::string_view text, LiteralSyntax syntax);
		/// Parses text in syntax. text must outlive the parser.

	template <LiteralCapacities COUNTED>
		requires (COUNTED == LiteralCapacities{})
	explicit constexpr LiteralParser(const LiteralParser<COUNTED>& counted);
		/// Parses the text of counted, a CountingLiteralParser, in its syntax, as above; the text
		/// must outlive the parser, counted need not. Faster than parsing the text again: the grammar
		/// scan of counted is reused.

	[[nodiscard]] constexpr bool capacityExceeded() const noexcept;
		/// Returns true if a capacity was too small; the parse stopped there. The results
		/// are complete if error() is NONE and capacityExceeded() is false.

	[[nodiscard]] constexpr LiteralCapacities used() const noexcept;
		/// The capacities that the parse used.

	[[nodiscard]] constexpr std::span<const char> bytes() const noexcept;
		/// Returns the BSON bytes of the constants, which the events refer to.

	[[nodiscard]] constexpr std::span<const LiteralEvent> events() const noexcept;
		/// Returns the parts of the literal, in text order.

	[[nodiscard]] constexpr std::span<const std::size_t> placeholders() const noexcept;
		/// The text offsets of the placeholders, in text order.

	[[nodiscard]] constexpr LiteralForm form() const noexcept;
		/// Returns whether the literal is a document or an array.

	[[nodiscard]] constexpr int maxDepth() const noexcept;
		/// The level of the deepest document or array.

	[[nodiscard]] constexpr LiteralError error() const noexcept;
		/// Returns the first error, or NONE.

	[[nodiscard]] constexpr std::size_t errorOffset() const noexcept;
		/// Returns the position of the first error in the text.

private:
	template <LiteralCapacities>
	friend class LiteralParser;

	constexpr LiteralParser(std::string_view text, LiteralSyntax syntax, bool scan);
		// Without scan, text must be one that the grammar scan accepts.

	template <typename T, std::size_t N>
	class LiteralBuffer
		// Up to N elements in a fixed array. Elements beyond N are counted, not stored,
		// so that a parse can report the capacity it needs.
	{
	public:
		LiteralBuffer() = default;
			// Creates an empty buffer.

		constexpr void push(const T& value) noexcept;
			// Appends value; beyond N only counts it.

		constexpr void truncate(std::size_t size) noexcept;
			// Removes the elements from size on.

		[[nodiscard]] constexpr T& operator [] (std::size_t index) noexcept;
			// Returns a stored element: index is below size(), which is at most N.

		[[nodiscard]] constexpr const T* data() const noexcept;
			// Returns the first element; the elements up to the smaller of size() and N are stored.

		[[nodiscard]] constexpr std::span<T> tail(std::size_t from) noexcept;
			// Returns the stored elements from from on.

		[[nodiscard]] constexpr std::span<const T> view() const noexcept;
			// Returns the stored elements.

		[[nodiscard]] constexpr std::size_t size() const noexcept;
			// Returns the number of elements, stored or counted.

		[[nodiscard]] constexpr std::size_t peak() const noexcept;
			// Returns the largest size() so far.

		[[nodiscard]] constexpr bool exceeded() const noexcept;
			// Returns true if size() ever exceeded N.

	private:
		std::array<T, N> _data {};
		std::size_t _size = 0;
		std::size_t _peak = 0;
	};

	struct ParseState
		// The position and the sizes before a nested document, restored to parse it again as a type wrapper.
	{
		std::size_t position = 0;
		std::size_t bytes = 0;
		std::size_t events = 0;
		std::size_t placeholders = 0;
		std::size_t containers = 0;
		int maxDepth = 0;
	};

	struct ValueContext
		// Where a value is written.
	{
		std::size_t header = 0; // the type byte of the element in the bytes
		std::size_t start = 0;  // the value in the text
		int level = 0;          // the container that holds the element
		bool inArray = false;
	};

	enum class WrapperKey: unsigned char
	{
		NONE,
		OID,
		DATE,
		UUID,
		BINARY,
		NUMBER_INT,
		NUMBER_LONG,
		NUMBER_DOUBLE,
		NUMBER_DECIMAL,
		REGULAR_EXPRESSION,
		TIMESTAMP,
		MIN_KEY,
		MAX_KEY,
		CODE,
		SYMBOL,
		DB_POINTER,
		UNDEFINED,
		SCOPE,   // with $code: a deprecated wrapper; alone an ordinary member
		TYPE     // with $binary: the Extended JSON v1 form; alone an ordinary member
	};

	struct WrapperKeyName
	{
		std::string_view name;
		WrapperKey key = WrapperKey::NONE;
	};

	struct WrapperMember
	{
		WrapperKey key = WrapperKey::NONE;
		std::size_t value = 0;
	};

	struct WrapperInspection
		// The members of a type wrapper, before it is checked.
	{
		std::size_t count = 0;
		std::array<WrapperMember, 2> members {};
		bool unsupported = false;
		std::size_t placeholder = std::string_view::npos;
		std::size_t end = 0;
	};

	struct ShortName
		// A decoded name, for the comparison with keys; a longer name matches no key.
	{
		static constexpr std::size_t CAPACITY = 24;

		std::array<char, CAPACITY> chars {};
		std::size_t size = 0;

		constexpr void add(char c) noexcept
		{
			if (size < CAPACITY) chars[size] = c;
			++size;
		}

		[[nodiscard]] constexpr bool equals(std::string_view key) const noexcept
		{
			return size <= CAPACITY && std::string_view(chars.data(), size) == key;
		}
	};

	static constexpr std::array<WrapperKeyName, 18> WRAPPER_KEYS = {{
		{"$oid", WrapperKey::OID},
		{"$date", WrapperKey::DATE},
		{"$uuid", WrapperKey::UUID},
		{"$binary", WrapperKey::BINARY},
		{"$numberInt", WrapperKey::NUMBER_INT},
		{"$numberLong", WrapperKey::NUMBER_LONG},
		{"$numberDouble", WrapperKey::NUMBER_DOUBLE},
		{"$numberDecimal", WrapperKey::NUMBER_DECIMAL},
		{"$regularExpression", WrapperKey::REGULAR_EXPRESSION},
		{"$timestamp", WrapperKey::TIMESTAMP},
		{"$minKey", WrapperKey::MIN_KEY},
		{"$maxKey", WrapperKey::MAX_KEY},
		{"$code", WrapperKey::CODE},
		{"$symbol", WrapperKey::SYMBOL},
		{"$dbPointer", WrapperKey::DB_POINTER},
		{"$undefined", WrapperKey::UNDEFINED},
		{"$scope", WrapperKey::SCOPE},
		{"$type", WrapperKey::TYPE}
	}};

	static constexpr std::array<std::string_view, 1> DATE_KEYS = {"$numberLong"};
	static constexpr std::array<std::string_view, 2> BINARY_KEYS = {"base64", "subType"};
	static constexpr std::array<std::string_view, 2> REGULAR_EXPRESSION_KEYS = {"pattern", "options"};
	static constexpr std::array<std::string_view, 2> TIMESTAMP_KEYS = {"t", "i"};
	static constexpr std::array<std::size_t, 4> UUID_HYPHENS = {8, 13, 18, 23};

	static constexpr bool COUNTING = C == LiteralCapacities{};
		// All capacities 0: counts the capacities without storing anything.

	constexpr bool fail(LiteralError error, std::size_t offset) noexcept;
		// Records the first error; returns false.
	[[nodiscard]] static constexpr LiteralError literalError(NumberError error) noexcept;
		// Returns the LiteralError of the same name.
	[[nodiscard]] constexpr bool full() const noexcept;
		// Returns true if the parse must stop because a capacity is exceeded.
	[[nodiscard]] constexpr bool stored() const noexcept;
		// Returns true if every element is stored, so that the parse may read them back.

	[[nodiscard]] constexpr std::size_t spaceEnd(std::size_t position) const noexcept;
	[[nodiscard]] constexpr std::size_t numberEnd(std::size_t position) const noexcept;
		// Returns the end of the run of characters that can belong to a number or a word.
	[[nodiscard]] constexpr std::size_t stringEnd(std::size_t position) const noexcept;
	[[nodiscard]] constexpr std::size_t skipValue(std::size_t position) const noexcept;
	[[nodiscard]] constexpr std::size_t firstPlaceholder(std::size_t start, std::size_t end) const noexcept;
		// The functions above read text that the grammar scan accepted.
	[[nodiscard]] constexpr bool hexQuad(std::size_t position, Poco::UInt32& value) const noexcept;

	template <typename Sink>
	[[nodiscard]] constexpr bool lexString(Sink&& sink, bool name);
		// Decodes the string at the current position into sink and moves past it.
	template <typename Sink>
	[[nodiscard]] constexpr bool lexEscape(Sink& sink, bool name);
	template <typename Sink>
	constexpr void decodeString(std::size_t position, Sink&& sink);
		// Decodes the string at position into sink; keeps the current position.

	[[nodiscard]] constexpr bool scanContainer(int level);
	[[nodiscard]] constexpr bool scanMember(int level);
	[[nodiscard]] constexpr bool scanValue(int level);
		// The grammar scan, which runs before anything is emitted, so that grammar errors come first.

	[[nodiscard]] constexpr bool parseContainer(int level);
	[[nodiscard]] constexpr bool parseDocumentBody(int level);
	[[nodiscard]] constexpr bool parseArrayBody(int level);
	[[nodiscard]] constexpr bool parseMember(int level);
	[[nodiscard]] constexpr bool parseValue(const ValueContext& context);
	[[nodiscard]] constexpr bool parseNestedDocument(const ValueContext& context);
	constexpr void parseStringValue(const ValueContext& context, std::size_t position);
		// Writes the string at position and moves past it.
	[[nodiscard]] constexpr bool parseNumber(const ValueContext& context);
	[[nodiscard]] constexpr bool checkDuplicates(std::size_t firstEvent, int level, std::size_t members);

	constexpr void addContainer() noexcept;
	constexpr void addPlaceholder(LiteralEvent::Kind kind, int level, bool inArray);
	constexpr void addBytesEvent(const ValueContext& context, std::size_t offset);
	constexpr void appendLittleEndian(Poco::UInt64 value, std::size_t size);
	constexpr void setByte(std::size_t offset, char value) noexcept;
	constexpr void patchInt32(std::size_t offset, std::size_t value) noexcept;
	[[nodiscard]] constexpr std::size_t decodeToScratch(std::size_t position);
		// Decodes the string at position after the bytes in use; returns where it starts.
	[[nodiscard]] constexpr bool decodeHexBytes(std::size_t position, std::size_t length, std::span<const std::size_t> hyphens);
		// Appends the bytes of the pairs of hexadecimal digits of the string at position. Returns false
		// unless the string has length characters, a hyphen at each of the positions hyphens and digits elsewhere.
	[[nodiscard]] constexpr std::string_view scratch(std::size_t offset) const noexcept;
	[[nodiscard]] constexpr ParseState saveState() const noexcept;
	constexpr void restoreState(const ParseState& state) noexcept;

	[[nodiscard]] constexpr ShortName shortName(std::size_t position);
	[[nodiscard]] constexpr WrapperKey wrapperKey(std::size_t position);
	[[nodiscard]] static constexpr bool makesWrapper(WrapperKey key) noexcept;
	template <typename F>
	constexpr void forEachMember(std::size_t position, F&& function) const;
		// Calls function(name, value) with the text positions of each member that is not a placeholder.
	[[nodiscard]] constexpr bool isWrapperDocument(std::size_t position);
	[[nodiscard]] constexpr WrapperInspection inspectWrapper(std::size_t position);
	template <std::size_t N>
	[[nodiscard]] constexpr std::optional<std::array<std::size_t, N>> innerMembers(std::size_t position, const std::array<std::string_view, N>& keys);
		// Returns the value positions of the members of the document at position, in the order
		// of keys, if it has exactly these members.
	[[nodiscard]] static constexpr std::optional<Poco::Int64> wrapperInteger(std::string_view text, LiteralError& error) noexcept;

	[[nodiscard]] constexpr bool parseWrapper(const ValueContext& context);
	[[nodiscard]] constexpr bool parseObjectId(const ValueContext& context, std::size_t value);
	[[nodiscard]] constexpr bool parseDate(const ValueContext& context, std::size_t value);
	[[nodiscard]] constexpr bool parseUUID(const ValueContext& context, std::size_t value);
	[[nodiscard]] constexpr bool parseBinary(const ValueContext& context, std::size_t value);
	[[nodiscard]] constexpr bool parseWrapperNumber(const ValueContext& context, WrapperKey key, std::size_t value);
	[[nodiscard]] constexpr bool parseRegularExpression(const ValueContext& context, std::size_t value);
	[[nodiscard]] constexpr bool parseTimestamp(const ValueContext& context, std::size_t value);
	[[nodiscard]] constexpr bool parseKey(const ValueContext& context, ElementType type, std::size_t value);
	[[nodiscard]] constexpr bool parseCode(const ValueContext& context, std::size_t value);

	std::string_view _text;
	const char* _chars;
		// The characters of _text: indexing a pointer takes fewer constant-evaluation steps than string_view::operator [].
	LiteralBuffer<char, C.bytes> _bytes;
	LiteralBuffer<LiteralEvent, C.events> _events;
	LiteralBuffer<std::size_t, C.placeholders> _placeholders;
	std::size_t _containers = 0;
	std::size_t _containersPeak = 0;
	std::size_t _position = 0;
	LiteralForm _form = LiteralForm::DOCUMENT;
	int _maxDepth = 0;
	LiteralError _error = LiteralError::NONE;
	std::size_t _errorOffset = 0;
	LiteralSyntax _syntax;
};


using CountingLiteralParser = LiteralParser<LiteralCapacities{}>;
	/// The parser whose used() are the capacities that a parse of the text in the syntax needs:
	/// exact for a valid text, an upper bound otherwise.


//
// inlines
//


// LiteralParser::LiteralBuffer


template <LiteralCapacities C>
template <typename T, std::size_t N>
constexpr void LiteralParser<C>::LiteralBuffer<T, N>::push(const T& value) noexcept
{
	if (_size < N) _data[_size] = value;
	++_size;
	if (_size > _peak) _peak = _size;
}


template <LiteralCapacities C>
template <typename T, std::size_t N>
constexpr void LiteralParser<C>::LiteralBuffer<T, N>::truncate(std::size_t size) noexcept
{
	if (size < _size) _size = size;
}


template <LiteralCapacities C>
template <typename T, std::size_t N>
constexpr T& LiteralParser<C>::LiteralBuffer<T, N>::operator [] (std::size_t index) noexcept
{
	return _data[index];
}


template <LiteralCapacities C>
template <typename T, std::size_t N>
constexpr const T* LiteralParser<C>::LiteralBuffer<T, N>::data() const noexcept
{
	return _data.data();
}


template <LiteralCapacities C>
template <typename T, std::size_t N>
constexpr std::span<T> LiteralParser<C>::LiteralBuffer<T, N>::tail(std::size_t from) noexcept
{
	const std::size_t end = _size < N ? _size : N;
	if (from >= end) return {};
	return std::span<T>(_data).subspan(from, end - from);
}


template <LiteralCapacities C>
template <typename T, std::size_t N>
constexpr std::span<const T> LiteralParser<C>::LiteralBuffer<T, N>::view() const noexcept
{
	return std::span<const T>(_data).first(_size < N ? _size : N);
}


template <LiteralCapacities C>
template <typename T, std::size_t N>
constexpr std::size_t LiteralParser<C>::LiteralBuffer<T, N>::size() const noexcept
{
	return _size;
}


template <LiteralCapacities C>
template <typename T, std::size_t N>
constexpr std::size_t LiteralParser<C>::LiteralBuffer<T, N>::peak() const noexcept
{
	return _peak;
}


template <LiteralCapacities C>
template <typename T, std::size_t N>
constexpr bool LiteralParser<C>::LiteralBuffer<T, N>::exceeded() const noexcept
{
	return _peak > N;
}


// LiteralParser: public interface


template <LiteralCapacities C>
constexpr LiteralParser<C>::LiteralParser(std::string_view text, LiteralSyntax syntax):
	LiteralParser(text, syntax, true)
{
}


template <LiteralCapacities C>
template <LiteralCapacities COUNTED>
	requires (COUNTED == LiteralCapacities{})
constexpr LiteralParser<C>::LiteralParser(const LiteralParser<COUNTED>& counted):
	LiteralParser(counted._text, counted._syntax, counted.error() != LiteralError::NONE)
{
}


template <LiteralCapacities C>
constexpr LiteralParser<C>::LiteralParser(std::string_view text, LiteralSyntax syntax, bool scan):
	_text(text),
	_chars(text.data()),
	_syntax(syntax)
{
	_position = spaceEnd(0);
	if (scan)
	{
		if (_position == _text.size() || (_chars[_position] != '{' && _chars[_position] != '['))
		{
			fail(LiteralError::EXPECTED_DOCUMENT_OR_ARRAY, _position);
			return;
		}
		if (!scanContainer(0))
			return;
		_position = spaceEnd(_position);
		if (_position != _text.size())
		{
			fail(LiteralError::TRAILING_CHARACTERS, _position);
			return;
		}
		_position = spaceEnd(0);
	}

	_form = _chars[_position] == '[' ? LiteralForm::ARRAY : LiteralForm::DOCUMENT;
	if (_syntax == LiteralSyntax::READ_PATTERN && _form == LiteralForm::ARRAY)
	{
		fail(LiteralError::NOT_A_READ_PATTERN, _position);
		return;
	}
	// The outcome is in error() and capacityExceeded().
	static_cast<void>(parseContainer(0));
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::capacityExceeded() const noexcept
{
	return _bytes.exceeded() || _events.exceeded() || _placeholders.exceeded() || _containersPeak > C.containers;
}


template <LiteralCapacities C>
constexpr LiteralCapacities LiteralParser<C>::used() const noexcept
{
	return {.bytes = _bytes.peak(), .events = _events.peak(), .placeholders = _placeholders.peak(), .containers = _containersPeak};
}


template <LiteralCapacities C>
constexpr std::span<const char> LiteralParser<C>::bytes() const noexcept
{
	return _bytes.view();
}


template <LiteralCapacities C>
constexpr std::span<const LiteralEvent> LiteralParser<C>::events() const noexcept
{
	return _events.view();
}


template <LiteralCapacities C>
constexpr std::span<const std::size_t> LiteralParser<C>::placeholders() const noexcept
{
	return _placeholders.view();
}


template <LiteralCapacities C>
constexpr LiteralForm LiteralParser<C>::form() const noexcept
{
	return _form;
}


template <LiteralCapacities C>
constexpr int LiteralParser<C>::maxDepth() const noexcept
{
	return _maxDepth;
}


template <LiteralCapacities C>
constexpr LiteralError LiteralParser<C>::error() const noexcept
{
	return _error;
}


template <LiteralCapacities C>
constexpr std::size_t LiteralParser<C>::errorOffset() const noexcept
{
	return _errorOffset;
}


// LiteralParser: state and text


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::fail(LiteralError error, std::size_t offset) noexcept
{
	if (_error == LiteralError::NONE)
	{
		_error = error;
		_errorOffset = offset;
	}
	return false;
}


template <LiteralCapacities C>
constexpr LiteralError LiteralParser<C>::literalError(NumberError error) noexcept
{
	switch (error)
	{
	case NumberError::NONE:
		return LiteralError::NONE;
	case NumberError::INVALID_NUMBER:
		return LiteralError::INVALID_NUMBER;
	case NumberError::TOO_MANY_DIGITS:
		return LiteralError::TOO_MANY_DIGITS;
	case NumberError::DOUBLE_OUT_OF_RANGE:
		return LiteralError::DOUBLE_OUT_OF_RANGE;
	case NumberError::DOUBLE_ROUNDS_TO_ZERO:
	default:
		return LiteralError::DOUBLE_ROUNDS_TO_ZERO;
	}
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::full() const noexcept
{
	return !COUNTING && capacityExceeded();
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::stored() const noexcept
{
	return !COUNTING && !capacityExceeded();
}


template <LiteralCapacities C>
constexpr std::size_t LiteralParser<C>::spaceEnd(std::size_t position) const noexcept
{
	while (position < _text.size() &&
		(_chars[position] == ' ' || _chars[position] == '\t' || _chars[position] == '\n' || _chars[position] == '\r'))
		++position;
	return position;
}


template <LiteralCapacities C>
constexpr std::size_t LiteralParser<C>::numberEnd(std::size_t position) const noexcept
{
	while (position < _text.size())
	{
		const char c = _chars[position];
		if (!isDecimalDigit(c) && !(c >= 'a' && c <= 'z') && !(c >= 'A' && c <= 'Z') && c != '.' && c != '+' && c != '-')
			break;
		++position;
	}
	return position;
}


template <LiteralCapacities C>
constexpr std::size_t LiteralParser<C>::stringEnd(std::size_t position) const noexcept
{
	++position;
	while (_chars[position] != '"')
		position += _chars[position] == '\\' ? 2 : 1;
	return position + 1;
}


template <LiteralCapacities C>
constexpr std::size_t LiteralParser<C>::skipValue(std::size_t position) const noexcept
{
	const char first = _chars[position];
	if (first == '"') return stringEnd(position);
	if (first == '?') return position + 1;
	if (first != '{' && first != '[') return numberEnd(position);
	int depth = 0;
	do
	{
		// No continue: MSVC 19.52 evaluates continue in a do-while loop as the end of the constexpr function,
		// https://developercommunity.visualstudio.com/t/864851
		const char c = _chars[position];
		if (c == '"')
		{
			position = stringEnd(position);
		}
		else
		{
			if (c == '{' || c == '[') ++depth;
			else if (c == '}' || c == ']') --depth;
			++position;
		}
	}
	while (depth > 0);
	return position;
}


template <LiteralCapacities C>
constexpr std::size_t LiteralParser<C>::firstPlaceholder(std::size_t start, std::size_t end) const noexcept
{
	for (std::size_t position = start; position < end;)
	{
		if (_chars[position] == '?') return position;
		position = _chars[position] == '"' ? stringEnd(position) : position + 1;
	}
	return std::string_view::npos;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::hexQuad(std::size_t position, Poco::UInt32& value) const noexcept
{
	if (_text.size() - position < 4) return false;
	value = 0;
	for (std::size_t i = position; i < position + 4; ++i)
	{
		const int digit = hexDigitValue(_chars[i]);
		if (digit < 0) return false;
		value = value * 16 + static_cast<Poco::UInt32>(digit);
	}
	return true;
}


template <LiteralCapacities C>
template <typename Sink>
constexpr bool LiteralParser<C>::lexString(Sink&& sink, bool name)
{
	const std::size_t quote = _position++;
	while (true)
	{
		if (_position >= _text.size())
			return fail(LiteralError::UNTERMINATED_STRING, quote);
		const char c = _chars[_position];
		const auto byte = static_cast<unsigned char>(c);
		if (c == '"')
		{
			++_position;
			return true;
		}
		if (byte < 0x20)
			return fail(LiteralError::CONTROL_CHARACTER_IN_STRING, _position);
		if (c == '\\')
		{
			if (!lexEscape(sink, name)) return false;
		}
		else if (byte < 0x80)
		{
			sink(c);
			++_position;
		}
		else
		{
			const std::size_t length = LiteralScalarParser::utf8SequenceLength(_text, _position);
			if (length == 0)
				return fail(LiteralError::INVALID_UTF8, _position);
			for (std::size_t i = 0; i < length; ++i)
				sink(_chars[_position + i]);
			_position += length;
		}
	}
}


template <LiteralCapacities C>
template <typename Sink>
constexpr bool LiteralParser<C>::lexEscape(Sink& sink, bool name)
{
	const std::size_t backslash = _position;
	if (backslash + 1 >= _text.size())
		return fail(LiteralError::INVALID_ESCAPE, backslash);
	char simple = 0;
	switch (_chars[backslash + 1])
	{
	case '"': simple = '"'; break;
	case '\\': simple = '\\'; break;
	case '/': simple = '/'; break;
	case 'b': simple = '\b'; break;
	case 'f': simple = '\f'; break;
	case 'n': simple = '\n'; break;
	case 'r': simple = '\r'; break;
	case 't': simple = '\t'; break;
	case 'u': break;
	default:
		return fail(LiteralError::INVALID_ESCAPE, backslash);
	}
	if (simple != 0)
	{
		sink(simple);
		_position += 2;
		return true;
	}

	Poco::UInt32 code = 0;
	std::size_t next = backslash + 6;
	if (!hexQuad(backslash + 2, code) || (code >= 0xDC00 && code <= 0xDFFF))
		return fail(LiteralError::INVALID_ESCAPE, backslash);
	if (code >= 0xD800 && code <= 0xDBFF)
	{
		Poco::UInt32 low = 0;
		if (next + 1 >= _text.size() || _chars[next] != '\\' || _chars[next + 1] != 'u' ||
			!hexQuad(next + 2, low) || low < 0xDC00 || low > 0xDFFF)
			return fail(LiteralError::INVALID_ESCAPE, backslash);
		code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
		next += 6;
	}
	if (code == 0 && name)
		return fail(LiteralError::NULL_CHARACTER_IN_NAME, backslash);

	if (code < 0x80)
	{
		sink(static_cast<char>(code));
	}
	else if (code < 0x800)
	{
		sink(static_cast<char>(0xC0 | (code >> 6)));
		sink(static_cast<char>(0x80 | (code & 0x3F)));
	}
	else if (code < 0x10000)
	{
		sink(static_cast<char>(0xE0 | (code >> 12)));
		sink(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
		sink(static_cast<char>(0x80 | (code & 0x3F)));
	}
	else
	{
		sink(static_cast<char>(0xF0 | (code >> 18)));
		sink(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
		sink(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
		sink(static_cast<char>(0x80 | (code & 0x3F)));
	}
	_position = next;
	return true;
}


template <LiteralCapacities C>
template <typename Sink>
constexpr void LiteralParser<C>::decodeString(std::size_t position, Sink&& sink)
{
	const std::size_t saved = _position;
	_position = position;
	// The grammar scan accepted the string.
	static_cast<void>(lexString(sink, false));
	_position = saved;
}


// LiteralParser: the grammar scan


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::scanContainer(int level)
{
	if (level > MAX_LITERAL_DEPTH)
		return fail(LiteralError::TOO_DEEP, _position);
	const bool isArray = _chars[_position] == '[';
	const char closer = isArray ? ']' : '}';
	_position = spaceEnd(_position + 1);
	if (_position < _text.size() && _chars[_position] == closer)
	{
		++_position;
		return true;
	}
	while (true)
	{
		if (!(isArray ? scanValue(level) : scanMember(level)))
			return false;
		_position = spaceEnd(_position);
		if (_position == _text.size())
			return fail(LiteralError::UNEXPECTED_END, _position);
		if (_chars[_position] == closer)
		{
			++_position;
			return true;
		}
		if (_chars[_position] != ',')
			return fail(LiteralError::EXPECTED_COMMA_OR_CLOSE, _position);
		const std::size_t comma = _position;
		_position = spaceEnd(_position + 1);
		if (_position < _text.size() && _chars[_position] == closer)
			return fail(LiteralError::TRAILING_COMMA, comma);
	}
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::scanMember(int level)
{
	if (_position == _text.size())
		return fail(LiteralError::UNEXPECTED_END, _position);
	if (_chars[_position] == '?')
	{
		++_position;
		return true;
	}
	if (_chars[_position] != '"')
		return fail(LiteralError::EXPECTED_NAME, _position);
	if (!lexString([](char) {}, true))
		return false;
	_position = spaceEnd(_position);
	if (_position == _text.size())
		return fail(LiteralError::UNEXPECTED_END, _position);
	if (_chars[_position] != ':')
		return fail(LiteralError::EXPECTED_COLON, _position);
	_position = spaceEnd(_position + 1);
	return scanValue(level);
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::scanValue(int level)
{
	if (_position == _text.size())
		return fail(LiteralError::UNEXPECTED_END, _position);
	const char c = _chars[_position];
	if (c == '{' || c == '[')
		return scanContainer(level + 1);
	if (c == '"')
		return lexString([](char) {}, false);
	if (c == '?')
	{
		++_position;
		return true;
	}
	if (c == '-' || isDecimalDigit(c))
	{
		const std::size_t end = numberEnd(_position);
		if (!JSONNumber::splitNumber(_text.substr(_position, end - _position)).has_value())
			return fail(LiteralError::INVALID_NUMBER, _position);
		_position = end;
		return true;
	}
	for (const std::string_view word: {std::string_view("true"), std::string_view("false"), std::string_view("null")})
	{
		if (c == word.front() && _text.substr(_position, word.size()) == word)
		{
			_position += word.size();
			return true;
		}
	}
	return fail(LiteralError::EXPECTED_VALUE, _position);
}


// LiteralParser: emitting


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseContainer(int level)
{
	const bool isArray = _chars[_position] == '[';
	const std::size_t container = _containers;
	addContainer();
	if (level > _maxDepth) _maxDepth = level;
	const std::size_t open = _events.size();
	_events.push({.kind = LiteralEvent::Kind::OPEN, .level = level, .offset = _bytes.size(), .index = container,
		.textOffset = _position});
	++_position;
	if (!(isArray ? parseArrayBody(level) : parseDocumentBody(level)))
		return false;
	if (stored()) _events[open].length = _events.size() - open;
	_events.push({.kind = LiteralEvent::Kind::CLOSE, .level = level, .offset = _bytes.size(), .index = container,
		.textOffset = _position - 1});
	return !full();
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseDocumentBody(int level)
{
	const std::size_t firstEvent = _events.size();
	std::size_t members = 0;
	_position = spaceEnd(_position);
	while (_chars[_position] != '}')
	{
		if (_chars[_position] == '?')
		{
			addPlaceholder(LiteralEvent::Kind::MEMBERS, level, false);
		}
		else
		{
			// A key of a type wrapper in a nested document: the caller parses the document again as a wrapper.
			if (level > 0 && makesWrapper(wrapperKey(_position)))
				return false;
			if (!parseMember(level))
				return false;
			++members;
		}
		if (full())
			return false;
		_position = spaceEnd(_position);
		if (_chars[_position] == ',') _position = spaceEnd(_position + 1);
	}
	++_position;
	return checkDuplicates(firstEvent, level, members);
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseArrayBody(int level)
{
	ArrayIndex index;
	_position = spaceEnd(_position);
	while (_chars[_position] != ']')
	{
		const std::size_t header = _bytes.size();
		_bytes.push(0);
		for (const char c: index.name())
			_bytes.push(c);
		_bytes.push(0);
		_events.push({.kind = LiteralEvent::Kind::ELEMENT, .array = true, .level = level, .offset = header,
			.length = _bytes.size() - header, .textOffset = _position});
		if (!parseValue({.header = header, .start = _position, .level = level, .inArray = true}))
			return false;
		index.next();
		if (full())
			return false;
		_position = spaceEnd(_position);
		if (_chars[_position] == ',') _position = spaceEnd(_position + 1);
	}
	++_position;
	return true;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseMember(int level)
{
	const std::size_t name = _position;
	const std::size_t header = _bytes.size();
	_bytes.push(0);
	// The grammar scan accepted the name.
	static_cast<void>(lexString([this](char c) { _bytes.push(c); }, true));
	_bytes.push(0);
	_events.push({.kind = LiteralEvent::Kind::ELEMENT, .array = false, .level = level, .offset = header,
		.length = _bytes.size() - header, .textOffset = name});
	_position = spaceEnd(spaceEnd(_position) + 1);
	return parseValue({.header = header, .start = _position, .level = level, .inArray = false});
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseValue(const ValueContext& context)
{
	const char c = _chars[context.start];
	if (_syntax == LiteralSyntax::READ_PATTERN && c != '?' && c != '{')
		return fail(LiteralError::NOT_A_READ_PATTERN, context.start);
	switch (c)
	{
	case '?':
		addPlaceholder(LiteralEvent::Kind::VALUE, context.level, context.inArray);
		return true;
	case '{':
		setByte(context.header, static_cast<char>(ElementType::DOCUMENT));
		return parseNestedDocument(context);
	case '[':
		setByte(context.header, static_cast<char>(ElementType::ARRAY));
		return parseContainer(context.level + 1);
	case '"':
		setByte(context.header, static_cast<char>(ElementType::STRING));
		parseStringValue(context, context.start);
		return true;
	case 't':
	case 'f':
	{
		setByte(context.header, static_cast<char>(ElementType::BOOLEAN));
		const std::size_t offset = _bytes.size();
		_bytes.push(c == 't' ? 1 : 0);
		addBytesEvent(context, offset);
		_position = numberEnd(context.start);
		return true;
	}
	case 'n':
		setByte(context.header, static_cast<char>(ElementType::NULL_VALUE));
		_position = numberEnd(context.start);
		return true;
	default:
		return parseNumber(context);
	}
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseNestedDocument(const ValueContext& context)
{
	const ParseState state = saveState();
	if (parseContainer(context.level + 1))
		return true;
	// After an error inside it, a document that is a type wrapper is checked as one: the outermost wrapper decides.
	if (full() || !isWrapperDocument(context.start))
		return false;
	restoreState(state);
	if (_syntax == LiteralSyntax::READ_PATTERN)
		return fail(LiteralError::NOT_A_READ_PATTERN, context.start);
	return parseWrapper(context);
}


template <LiteralCapacities C>
constexpr void LiteralParser<C>::parseStringValue(const ValueContext& context, std::size_t position)
{
	const std::size_t offset = _bytes.size();
	appendLittleEndian(0, INT32_SIZE);
	_position = position;
	// The grammar scan accepted the string.
	static_cast<void>(lexString([this](char c) { _bytes.push(c); }, false));
	_bytes.push(0);
	patchInt32(offset, _bytes.size() - offset - INT32_SIZE);
	addBytesEvent(context, offset);
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseNumber(const ValueContext& context)
{
	_position = numberEnd(context.start);
	const std::string_view text = _text.substr(context.start, _position - context.start);
	const std::optional<JSONNumber::NumberText> number = JSONNumber::splitNumber(text);
	if (!number.has_value())
		return fail(LiteralError::INVALID_NUMBER, context.start);
	const std::size_t offset = _bytes.size();
	if (number->fraction.empty() && number->exponent.empty())
	{
		const std::optional<Poco::Int64> value = JSONNumber::integerValue(*number);
		if (!value.has_value())
			return fail(LiteralError::INTEGER_OUT_OF_RANGE, context.start);
		const bool isInt32 = static_cast<Poco::Int32>(*value) == *value;
		setByte(context.header, static_cast<char>(isInt32 ? ElementType::INT32 : ElementType::INT64));
		appendLittleEndian(static_cast<Poco::UInt64>(*value), isInt32 ? INT32_SIZE : INT64_SIZE);
	}
	else
	{
		setByte(context.header, static_cast<char>(ElementType::DOUBLE));
		double value = 0;
		if constexpr (!COUNTING)
		{
			NumberError error = NumberError::NONE;
			const std::optional<double> parsed = JSONNumber::parseDouble(text, error);
			if (!parsed.has_value())
				return fail(literalError(error), context.start);
			value = *parsed;
		}
		appendLittleEndian(std::bit_cast<Poco::UInt64>(value), INT64_SIZE);
	}
	addBytesEvent(context, offset);
	return true;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::checkDuplicates(std::size_t firstEvent, int level, std::size_t members)
{
	if (members < 2)
		return true;
	const std::size_t scratchStart = _events.size();
	if (!stored())
	{
		// The copies below count toward the capacity also when nothing is stored.
		for (std::size_t i = 0; i < members; ++i)
			_events.push({});
		_events.truncate(scratchStart);
		return !full();
	}
	for (std::size_t i = firstEvent; i < scratchStart; ++i)
	{
		const LiteralEvent& event = _events[i];
		if (event.kind == LiteralEvent::Kind::ELEMENT && event.level == level)
			_events.push(event);
		else if (event.kind == LiteralEvent::Kind::OPEN)
			i += event.length;
	}
	if (full())
		return false;
	const auto name = [this](const LiteralEvent& element)
	{
		return std::string_view(_bytes.data() + element.offset + 1, element.length - 2);
	};
	const std::span<LiteralEvent> elements = _events.tail(scratchStart);
	// std::sort: fewer constant-evaluation steps than std::ranges::sort.
	// Names compared by hand: char_traits::compare of libstdc++ takes several constant-evaluation steps per character.
	std::sort(elements.begin(), elements.end(), [this](const LiteralEvent& left, const LiteralEvent& right)
	{
		const char* leftName = _bytes.data() + left.offset + 1;
		const char* rightName = _bytes.data() + right.offset + 1;
		const std::size_t length = (left.length < right.length ? left.length : right.length) - 2;
		for (std::size_t i = 0; i < length; ++i)
		{
			if (leftName[i] != rightName[i])
				return static_cast<unsigned char>(leftName[i]) < static_cast<unsigned char>(rightName[i]);
		}
		return left.length != right.length ? left.length < right.length : left.textOffset < right.textOffset;
	});
	std::size_t duplicate = std::string_view::npos;
	for (std::size_t i = 1; i < elements.size(); ++i)
	{
		if (name(elements[i]) == name(elements[i - 1]) && elements[i].textOffset < duplicate)
			duplicate = elements[i].textOffset;
	}
	_events.truncate(scratchStart);
	if (duplicate != std::string_view::npos)
		return fail(LiteralError::DUPLICATE_NAME, duplicate);
	return true;
}


template <LiteralCapacities C>
constexpr void LiteralParser<C>::addContainer() noexcept
{
	++_containers;
	if (_containers > _containersPeak) _containersPeak = _containers;
}


template <LiteralCapacities C>
constexpr void LiteralParser<C>::addPlaceholder(LiteralEvent::Kind kind, int level, bool inArray)
{
	_events.push({.kind = kind, .array = inArray, .level = level, .offset = _bytes.size(),
		.index = _placeholders.size(), .textOffset = _position});
	_placeholders.push(_position);
	++_position;
}


template <LiteralCapacities C>
constexpr void LiteralParser<C>::addBytesEvent(const ValueContext& context, std::size_t offset)
{
	_events.push({.kind = LiteralEvent::Kind::BYTES, .array = context.inArray, .level = context.level, .offset = offset,
		.length = _bytes.size() - offset, .textOffset = context.start});
}


template <LiteralCapacities C>
constexpr void LiteralParser<C>::appendLittleEndian(Poco::UInt64 value, std::size_t size)
{
	forEachLittleEndianByte(value, size, [this](char byte) { _bytes.push(byte); });
}


template <LiteralCapacities C>
constexpr void LiteralParser<C>::setByte(std::size_t offset, char value) noexcept
{
	// Fewer constant-evaluation steps than stored(); the results are incomplete anyway if another capacity is exceeded.
	if (offset < C.bytes) _bytes[offset] = value;
}


template <LiteralCapacities C>
constexpr void LiteralParser<C>::patchInt32(std::size_t offset, std::size_t value) noexcept
{
	forEachLittleEndianByte(value, INT32_SIZE, [this, &offset](char byte) { setByte(offset++, byte); });
}


template <LiteralCapacities C>
constexpr std::size_t LiteralParser<C>::decodeToScratch(std::size_t position)
{
	const std::size_t offset = _bytes.size();
	decodeString(position, [this](char c) { _bytes.push(c); });
	return offset;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::decodeHexBytes(std::size_t position, std::size_t length, std::span<const std::size_t> hyphens)
{
	std::size_t count = 0;
	std::size_t digits = 0;
	int high = 0;
	bool valid = true;
	decodeString(position, [&](char c)
	{
		const bool hyphen = std::ranges::find(hyphens, count) != hyphens.end();
		const int digit = hexDigitValue(c);
		++count;
		if (!valid || count > length || (hyphen && c != '-') || (!hyphen && digit < 0))
		{
			valid = false;
			return;
		}
		if (hyphen) return;
		if (digits % 2 == 0)
			high = digit;
		else
			_bytes.push(static_cast<char>(high * 16 + digit));
		++digits;
	});
	return valid && count == length;
}


template <LiteralCapacities C>
constexpr std::string_view LiteralParser<C>::scratch(std::size_t offset) const noexcept
{
	return std::string_view(_bytes.data() + offset, _bytes.size() - offset);
}


template <LiteralCapacities C>
constexpr typename LiteralParser<C>::ParseState LiteralParser<C>::saveState() const noexcept
{
	return {.position = _position, .bytes = _bytes.size(), .events = _events.size(), .placeholders = _placeholders.size(),
		.containers = _containers, .maxDepth = _maxDepth};
}


template <LiteralCapacities C>
constexpr void LiteralParser<C>::restoreState(const ParseState& state) noexcept
{
	_position = state.position;
	_bytes.truncate(state.bytes);
	_events.truncate(state.events);
	_placeholders.truncate(state.placeholders);
	_containers = state.containers;
	_maxDepth = state.maxDepth;
	_error = LiteralError::NONE;
	_errorOffset = 0;
}


// LiteralParser: type wrappers


template <LiteralCapacities C>
constexpr typename LiteralParser<C>::ShortName LiteralParser<C>::shortName(std::size_t position)
{
	constexpr auto fits = [](std::string_view key) { return key.size() <= ShortName::CAPACITY; };
	static_assert(std::ranges::all_of(WRAPPER_KEYS, fits, &WrapperKeyName::name) && std::ranges::all_of(DATE_KEYS, fits) &&
		std::ranges::all_of(BINARY_KEYS, fits) && std::ranges::all_of(REGULAR_EXPRESSION_KEYS, fits) &&
		std::ranges::all_of(TIMESTAMP_KEYS, fits), "every key must fit a ShortName");
	ShortName name;
	decodeString(position, [&name](char c) { name.add(c); });
	return name;
}


template <LiteralCapacities C>
constexpr typename LiteralParser<C>::WrapperKey LiteralParser<C>::wrapperKey(std::size_t position)
{
	// Every key starts with '$', which may be escaped.
	if (_chars[position + 1] != '$' && _chars[position + 1] != '\\')
		return WrapperKey::NONE;
	const ShortName name = shortName(position);
	// std::find_if: fewer constant-evaluation steps than std::ranges::find_if.
	const auto entry = std::find_if(WRAPPER_KEYS.begin(), WRAPPER_KEYS.end(), [&name](const WrapperKeyName& candidate) { return name.equals(candidate.name); });
	return entry != WRAPPER_KEYS.end() ? entry->key : WrapperKey::NONE;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::makesWrapper(WrapperKey key) noexcept
{
	return key != WrapperKey::NONE && key != WrapperKey::SCOPE && key != WrapperKey::TYPE;
}


template <LiteralCapacities C>
template <typename F>
constexpr void LiteralParser<C>::forEachMember(std::size_t position, F&& function) const
{
	position = spaceEnd(position + 1);
	while (_chars[position] != '}')
	{
		if (_chars[position] == '?')
		{
			position = spaceEnd(position + 1);
		}
		else
		{
			const std::size_t name = position;
			position = spaceEnd(spaceEnd(stringEnd(position)) + 1);
			const std::size_t value = position;
			position = spaceEnd(skipValue(position));
			function(name, value);
		}
		if (_chars[position] == ',') position = spaceEnd(position + 1);
	}
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::isWrapperDocument(std::size_t position)
{
	bool wrapper = false;
	forEachMember(position, [this, &wrapper](std::size_t name, std::size_t)
	{
		if (!wrapper && makesWrapper(wrapperKey(name))) wrapper = true;
	});
	return wrapper;
}


template <LiteralCapacities C>
constexpr typename LiteralParser<C>::WrapperInspection LiteralParser<C>::inspectWrapper(std::size_t position)
{
	WrapperInspection inspection;
	inspection.end = skipValue(position);
	inspection.placeholder = firstPlaceholder(position, inspection.end);
	bool code = false;
	bool scope = false;
	bool deprecated = false;
	forEachMember(position, [&](std::size_t name, std::size_t value)
	{
		const WrapperKey key = wrapperKey(name);
		if (inspection.count < inspection.members.size())
			inspection.members[inspection.count] = {.key = key, .value = value};
		++inspection.count;
		code = code || key == WrapperKey::CODE;
		scope = scope || key == WrapperKey::SCOPE;
		deprecated = deprecated || key == WrapperKey::SYMBOL || key == WrapperKey::DB_POINTER || key == WrapperKey::UNDEFINED;
	});
	const WrapperMember& first = inspection.members[0];
	const WrapperMember& second = inspection.members[1];
	const bool binaryVersion1 = inspection.count == 2 &&
		((first.key == WrapperKey::BINARY && second.key == WrapperKey::TYPE) ||
		 (first.key == WrapperKey::TYPE && second.key == WrapperKey::BINARY)) &&
		_chars[first.value] == '"' && _chars[second.value] == '"';
	inspection.unsupported = deprecated || (code && scope) || binaryVersion1;
	return inspection;
}


template <LiteralCapacities C>
template <std::size_t N>
constexpr std::optional<std::array<std::size_t, N>> LiteralParser<C>::innerMembers(std::size_t position, const std::array<std::string_view, N>& keys)
{
	std::array<std::size_t, N> values {};
	std::array<bool, N> found {};
	std::size_t count = 0;
	bool known = true;
	forEachMember(position, [&](std::size_t name, std::size_t value)
	{
		++count;
		const ShortName decoded = shortName(name);
		for (std::size_t i = 0; i < N; ++i)
		{
			if (!found[i] && decoded.equals(keys[i]))
			{
				found[i] = true;
				values[i] = value;
				return;
			}
		}
		known = false;
	});
	if (!known || count != N)
		return {};
	return values;
}


template <LiteralCapacities C>
constexpr std::optional<Poco::Int64> LiteralParser<C>::wrapperInteger(std::string_view text, LiteralError& error) noexcept
{
	const std::optional<JSONNumber::NumberText> number = JSONNumber::splitNumber(text);
	if (!number.has_value() || !number->fraction.empty() || !number->exponent.empty())
	{
		error = LiteralError::INVALID_NUMBER;
		return {};
	}
	const std::optional<Poco::Int64> value = JSONNumber::integerValue(*number);
	if (!value.has_value())
		error = LiteralError::INTEGER_OUT_OF_RANGE;
	return value;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseWrapper(const ValueContext& context)
{
	const WrapperInspection inspection = inspectWrapper(context.start);
	if (inspection.placeholder != std::string_view::npos)
		return fail(LiteralError::PLACEHOLDER_IN_TYPE_WRAPPER, inspection.placeholder);
	if (inspection.unsupported)
		return fail(LiteralError::UNSUPPORTED_TYPE_WRAPPER, context.start);
	if (inspection.count != 1)
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	const WrapperMember& member = inspection.members[0];
	bool parsed = false;
	switch (member.key)
	{
	case WrapperKey::OID:
		parsed = parseObjectId(context, member.value);
		break;
	case WrapperKey::DATE:
		parsed = parseDate(context, member.value);
		break;
	case WrapperKey::UUID:
		parsed = parseUUID(context, member.value);
		break;
	case WrapperKey::BINARY:
		parsed = parseBinary(context, member.value);
		break;
	case WrapperKey::NUMBER_INT:
	case WrapperKey::NUMBER_LONG:
	case WrapperKey::NUMBER_DOUBLE:
	case WrapperKey::NUMBER_DECIMAL:
		parsed = parseWrapperNumber(context, member.key, member.value);
		break;
	case WrapperKey::REGULAR_EXPRESSION:
		parsed = parseRegularExpression(context, member.value);
		break;
	case WrapperKey::TIMESTAMP:
		parsed = parseTimestamp(context, member.value);
		break;
	case WrapperKey::MIN_KEY:
		parsed = parseKey(context, ElementType::MIN_KEY, member.value);
		break;
	case WrapperKey::MAX_KEY:
		parsed = parseKey(context, ElementType::MAX_KEY, member.value);
		break;
	case WrapperKey::CODE:
		parsed = parseCode(context, member.value);
		break;
	default:
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	}
	_position = inspection.end;
	return parsed;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseObjectId(const ValueContext& context, std::size_t value)
{
	if (_chars[value] != '"')
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	setByte(context.header, static_cast<char>(ElementType::OBJECT_ID));
	const std::size_t offset = _bytes.size();
	if (!decodeHexBytes(value, 2 * ObjectId::SIZE, {}))
		return fail(LiteralError::INVALID_OBJECT_ID, value);
	addBytesEvent(context, offset);
	return true;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseDate(const ValueContext& context, std::size_t value)
{
	std::size_t text = value;
	const bool numberLong = _chars[value] == '{';
	if (numberLong)
	{
		const std::optional<std::array<std::size_t, 1>> inner = innerMembers(value, DATE_KEYS);
		if (!inner.has_value() || _chars[(*inner)[0]] != '"')
			return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
		text = (*inner)[0];
	}
	else if (_chars[value] != '"')
	{
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	}
	setByte(context.header, static_cast<char>(ElementType::DATE_TIME));
	const std::size_t offset = decodeToScratch(text);
	Poco::Int64 milliseconds = 0;
	if (stored())
	{
		LiteralError error = LiteralError::NONE;
		const std::string_view decoded = scratch(offset);
		const std::optional<Poco::Int64> parsed = numberLong ? wrapperInteger(decoded, error) : LiteralScalarParser::parseDateTime(decoded);
		if (!parsed.has_value())
			return fail(LiteralError::INVALID_DATE, text);
		milliseconds = *parsed;
	}
	_bytes.truncate(offset);
	appendLittleEndian(static_cast<Poco::UInt64>(milliseconds), INT64_SIZE);
	addBytesEvent(context, offset);
	return true;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseUUID(const ValueContext& context, std::size_t value)
{
	if (_chars[value] != '"')
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	setByte(context.header, static_cast<char>(ElementType::BINARY));
	const std::size_t offset = _bytes.size();
	appendLittleEndian(UUID_SIZE, INT32_SIZE);
	_bytes.push(static_cast<char>(Binary::SUBTYPE_UUID));
	// 8-4-4-4-12 hexadecimal digits.
	constexpr std::size_t LENGTH = 36;
	if (!decodeHexBytes(value, LENGTH, UUID_HYPHENS))
		return fail(LiteralError::INVALID_UUID, value);
	addBytesEvent(context, offset);
	return true;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseBinary(const ValueContext& context, std::size_t value)
{
	if (_chars[value] != '{')
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	const std::optional<std::array<std::size_t, 2>> inner = innerMembers(value, BINARY_KEYS);
	if (!inner.has_value() || _chars[(*inner)[0]] != '"' || _chars[(*inner)[1]] != '"')
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	const std::size_t data = (*inner)[0];
	const std::size_t subtypeText = (*inner)[1];

	unsigned subtype = 0;
	std::size_t digits = 0;
	bool subtypeValid = true;
	decodeString(subtypeText, [&](char c)
	{
		const int digit = hexDigitValue(c);
		if (digit < 0 || digits == 2)
			subtypeValid = false;
		else
			subtype = subtype * 16 + static_cast<unsigned>(digit);
		++digits;
	});
	subtypeValid = subtypeValid && digits > 0;

	setByte(context.header, static_cast<char>(ElementType::BINARY));
	const std::size_t offset = _bytes.size();
	const bool old = subtype == Binary::SUBTYPE_BINARY_OLD;
	appendLittleEndian(0, INT32_SIZE);
	_bytes.push(static_cast<char>(subtype));
	if (old) appendLittleEndian(0, INT32_SIZE);
	LiteralScalarParser::Base64Text decoder;
	decodeString(data, [this, &decoder](char c) { decoder.add(c, [this](char byte) { _bytes.push(byte); }); });
	// In text order.
	const bool dataFirst = data < subtypeText;
	if (dataFirst && !decoder.valid())
		return fail(LiteralError::INVALID_BASE64, data);
	if (!subtypeValid)
		return fail(LiteralError::INVALID_SUBTYPE, subtypeText);
	if (!decoder.valid())
		return fail(LiteralError::INVALID_BASE64, data);
	patchInt32(offset, decoder.size() + (old ? INT32_SIZE : 0));
	if (old) patchInt32(offset + BINARY_OVERHEAD, decoder.size());
	addBytesEvent(context, offset);
	return true;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseWrapperNumber(const ValueContext& context, WrapperKey key, std::size_t value)
{
	if (_chars[value] != '"')
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	constexpr Poco::UInt64 INFINITY_BITS = 0x7FF0000000000000;
	constexpr Poco::UInt64 NEGATIVE_INFINITY_BITS = 0xFFF0000000000000;
	constexpr Poco::UInt64 NAN_BITS = 0x7FF8000000000000;
	ElementType type = ElementType::DOUBLE;
	std::size_t size = INT64_SIZE;
	switch (key)
	{
	case WrapperKey::NUMBER_INT:
		type = ElementType::INT32;
		size = INT32_SIZE;
		break;
	case WrapperKey::NUMBER_LONG:
		type = ElementType::INT64;
		break;
	case WrapperKey::NUMBER_DECIMAL:
		type = ElementType::DECIMAL128;
		size = DECIMAL128_SIZE;
		break;
	default:
		break;
	}
	setByte(context.header, static_cast<char>(type));
	const std::size_t offset = decodeToScratch(value);
	Poco::UInt64 low = 0;
	Poco::UInt64 high = 0;
	if (stored())
	{
		const std::string_view decoded = scratch(offset);
		LiteralError error = LiteralError::NONE;
		if (type == ElementType::INT32 || type == ElementType::INT64)
		{
			const std::optional<Poco::Int64> parsed = wrapperInteger(decoded, error);
			if (parsed.has_value() && type == ElementType::INT32 && static_cast<Poco::Int32>(*parsed) != *parsed)
				error = LiteralError::INTEGER_OUT_OF_RANGE;
			low = static_cast<Poco::UInt64>(parsed.value_or(0));
		}
		else if (type == ElementType::DECIMAL128)
		{
			const DecimalParser::Result result = DecimalParser::parse(decoded);
			switch (result.error)
			{
			case DecimalParser::Error::NONE:
				break;
			case DecimalParser::Error::TOO_MANY_DIGITS:
			case DecimalParser::Error::EXPONENT_TOO_SMALL:
				error = LiteralError::DECIMAL_INEXACT;
				break;
			case DecimalParser::Error::VALUE_TOO_LARGE:
				error = LiteralError::DECIMAL_OVERFLOW;
				break;
			default:
				error = LiteralError::DECIMAL_SYNTAX;
				break;
			}
			low = result.low;
			high = result.high;
		}
		else if (decoded == "Infinity")
		{
			low = INFINITY_BITS;
		}
		else if (decoded == "-Infinity")
		{
			low = NEGATIVE_INFINITY_BITS;
		}
		else if (decoded == "NaN")
		{
			low = NAN_BITS;
		}
		else
		{
			NumberError numberError = NumberError::NONE;
			const std::optional<double> parsed = JSONNumber::parseDouble(decoded, numberError);
			error = literalError(numberError);
			low = std::bit_cast<Poco::UInt64>(parsed.value_or(0.0));
		}
		if (error != LiteralError::NONE)
			return fail(error, value);
	}
	_bytes.truncate(offset);
	appendLittleEndian(low, size < INT64_SIZE ? size : INT64_SIZE);
	if (size == DECIMAL128_SIZE) appendLittleEndian(high, INT64_SIZE);
	addBytesEvent(context, offset);
	return true;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseRegularExpression(const ValueContext& context, std::size_t value)
{
	if (_chars[value] != '{')
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	const std::optional<std::array<std::size_t, 2>> inner = innerMembers(value, REGULAR_EXPRESSION_KEYS);
	if (!inner.has_value() || _chars[(*inner)[0]] != '"' || _chars[(*inner)[1]] != '"')
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	std::array<std::size_t, 2> parts = *inner;
	// In text order.
	if (parts[1] < parts[0]) std::ranges::swap(parts[0], parts[1]);
	const auto withNull = std::ranges::find_if(parts, [this](std::size_t part)
	{
		bool null = false;
		decodeString(part, [&null](char c) { null = null || c == '\0'; });
		return null;
	});
	if (withNull != parts.end())
		return fail(LiteralError::INVALID_REGULAR_EXPRESSION, *withNull);

	setByte(context.header, static_cast<char>(ElementType::REGEX));
	const std::size_t offset = _bytes.size();
	const auto push = [this](char c) { _bytes.push(c); };
	decodeString((*inner)[0], push);
	_bytes.push(0);
	const std::size_t options = _bytes.size();
	decodeString((*inner)[1], push);
	// Sorted as Writer::appendRegularExpression() sorts them.
	if (stored()) std::ranges::sort(_bytes.tail(options), {}, [](char option) { return static_cast<unsigned char>(option); });
	_bytes.push(0);
	addBytesEvent(context, offset);
	return true;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseTimestamp(const ValueContext& context, std::size_t value)
{
	if (_chars[value] != '{')
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	const std::optional<std::array<std::size_t, 2>> inner = innerMembers(value, TIMESTAMP_KEYS);
	const auto isNumber = [this](std::size_t position) { return _chars[position] == '-' || isDecimalDigit(_chars[position]); };
	if (!inner.has_value() || !isNumber((*inner)[0]) || !isNumber((*inner)[1]))
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	constexpr Poco::Int64 LARGEST_PART = 0xFFFFFFFF;
	const auto part = [this](std::size_t position) -> std::optional<Poco::UInt64>
	{
		// Also -0 is rejected.
		if (_chars[position] == '-')
			return {};
		LiteralError error = LiteralError::NONE;
		const std::optional<Poco::Int64> integer = wrapperInteger(_text.substr(position, numberEnd(position) - position), error);
		if (!integer.has_value() || *integer > LARGEST_PART)
			return {};
		return static_cast<Poco::UInt64>(*integer);
	};
	const std::optional<Poco::UInt64> time = part((*inner)[0]);
	const std::optional<Poco::UInt64> increment = part((*inner)[1]);
	// In text order.
	const bool timeFirst = (*inner)[0] < (*inner)[1];
	if (timeFirst && !time.has_value())
		return fail(LiteralError::INVALID_TIMESTAMP, (*inner)[0]);
	if (!increment.has_value())
		return fail(LiteralError::INVALID_TIMESTAMP, (*inner)[1]);
	if (!time.has_value())
		return fail(LiteralError::INVALID_TIMESTAMP, (*inner)[0]);
	setByte(context.header, static_cast<char>(ElementType::TIMESTAMP));
	const std::size_t offset = _bytes.size();
	appendLittleEndian((*time << 32) | *increment, INT64_SIZE);
	addBytesEvent(context, offset);
	return true;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseKey(const ValueContext& context, ElementType type, std::size_t value)
{
	if (_text.substr(value, numberEnd(value) - value) != "1")
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	setByte(context.header, static_cast<char>(type));
	return true;
}


template <LiteralCapacities C>
constexpr bool LiteralParser<C>::parseCode(const ValueContext& context, std::size_t value)
{
	if (_chars[value] != '"')
		return fail(LiteralError::INVALID_TYPE_WRAPPER, context.start);
	setByte(context.header, static_cast<char>(ElementType::JAVASCRIPT));
	parseStringValue(context, value);
	return true;
}


} // namespace Poco::BSON::Impl


#endif // BSON_LiteralParser_INCLUDED
