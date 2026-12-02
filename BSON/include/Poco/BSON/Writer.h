//
// Writer.h
//
// Library: BSON
// Package: BSON
// Module:  Writer
//
// Definition of the Writer class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_Writer_INCLUDED
#define BSON_Writer_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/Bugcheck.h"
#include "Poco/ByteOrder.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstring>
#include <memory>
#include <span>
#include <string_view>
#include <type_traits>


namespace Poco::BSON {


class PocoBSON_API Writer
	/// Appends BSON to one contiguous buffer that it owns. Does not allocate for
	/// documents up to 256 bytes.
	///
	/// The writer does not track nesting: every beginDocument() or beginArray()
	/// is closed by an endDocument() with the offset it returned. Nor does it check
	/// the contents of appended documents and raw bytes: appendDocument() copies the
	/// bytes as they are.
	///
	/// A name or a value passed to an append may be a view into the bytes of the
	/// writer itself, such as an element of a DocumentView of bytes(), if it lies
	/// below size().
	///
	/// An append that throws writes nothing: Poco::InvalidArgumentException for a
	/// name, regular expression pattern or options that contain a null character,
	/// Poco::RangeException for a value larger than a BSON length field states.
	///
	/// This class is not thread safe.
{
public:
	Writer() noexcept;
		/// Creates an empty writer that uses the inline buffer.

	explicit Writer(std::size_t capacity);
		/// Creates an empty writer with room for at least capacity bytes.

	Writer(Writer&& other) noexcept;
		/// Takes the bytes of other: copies them out of its inline buffer or takes its
		/// heap buffer. Leaves other empty and usable.

	Writer& operator = (Writer&& other) noexcept;
		/// Releases the own buffer and takes the bytes of other as the move constructor does.

	Writer(const Writer&) = delete;
	Writer& operator = (const Writer&) = delete;

	~Writer();
		/// Releases the buffer.

	void reserve(std::size_t capacity);
		/// Makes the capacity at least capacity bytes, as std::vector::reserve() does;
		/// grows the buffer only if capacity is larger than capacity().

	void clear() noexcept;
		/// Sets the size to 0 and keeps the capacity.

	[[nodiscard]] std::span<const char> bytes() const noexcept;
		/// Returns the bytes written. The view is valid until the writer grows, is cleared,
		/// is moved or is destroyed.

	[[nodiscard]] std::size_t size() const noexcept;
		/// Returns the number of bytes written.

	[[nodiscard]] std::size_t capacity() const noexcept;
		/// Returns the number of bytes the buffer holds without growing.

	[[nodiscard]] std::size_t beginDocument();
		/// Writes the size field of a document that is not an element, such as the
		/// outermost one, and returns its offset for endDocument().

	[[nodiscard]] std::size_t beginDocument(std::string_view name);
		/// Writes a document element and its size field; returns the offset of the size field.

	[[nodiscard]] std::size_t beginArray(std::string_view name);
		/// Writes an array element and its size field; returns the offset of the size field.
		/// The names of the elements in the array are those of an ArrayIndex.

	void endDocument(std::size_t start);
		/// Writes the terminator of the document or array whose size field is at start,
		/// then its size. Throws Poco::RangeException if the document would be larger than MAX_SIZE.

	void appendDouble(std::string_view name, double value);
		/// Appends a DOUBLE element.

	void appendString(std::string_view name, std::string_view value);
		/// Appends a STRING element. The value may contain null characters.

	void appendBool(std::string_view name, bool value);
		/// Appends a BOOLEAN element.

	void appendNull(std::string_view name);
		/// Appends a NULL_VALUE element.

	void appendInt32(std::string_view name, Poco::Int32 value);
		/// Appends an INT32 element.

	void appendInt64(std::string_view name, Poco::Int64 value);
		/// Appends an INT64 element.

	void appendDateTime(std::string_view name, const Poco::Timestamp& value);
		/// Appends a DATE_TIME element with the value that millisecondsFromTimestamp() returns.

	template <std::integral I>
	void appendDateTime(std::string_view name, I value) = delete;
		/// Deleted: an integer would convert implicitly to the microseconds of a Poco::Timestamp.

	void appendUUID(std::string_view name, const Poco::UUID& value);
		/// Appends a BINARY element of the subtype Binary::SUBTYPE_UUID.

	void appendBinary(std::string_view name, std::span<const unsigned char> data, unsigned char subtype);
		/// Appends a BINARY element; subtype is one of the Binary::Subtype values or a user-defined one.
		/// For Binary::SUBTYPE_BINARY_OLD, the inner length field is written before the data.

	void appendObjectId(std::string_view name, const ObjectId& value);
		/// Appends an OBJECT_ID element.

	void appendDecimal128(std::string_view name, const Decimal128& value);
		/// Appends a DECIMAL128 element.

	void appendRegularExpression(std::string_view name, std::string_view pattern, std::string_view options);
		/// Appends a REGEX element. The options are written in alphabetical order, as BSON requires.

	void appendJavaScriptCode(std::string_view name, std::string_view code);
		/// Appends a JAVASCRIPT element.

	void appendTimestamp(std::string_view name, const BSONTimestamp& value);
		/// Appends a TIMESTAMP element, encoded as encodeTimestamp() does, which may throw.

	void appendMinKey(std::string_view name);
		/// Appends a MIN_KEY element.

	void appendMaxKey(std::string_view name);
		/// Appends a MAX_KEY element.

	void appendDocument(std::string_view name, const DocumentView& document);
		/// Appends a DOCUMENT element with a copy of the bytes of document.

	void appendArray(std::string_view name, const ArrayView& array);
		/// Appends an ARRAY element with a copy of the bytes of array.

	void appendElement(std::string_view name, const ElementView& element);
		/// Appends an element of the type and with a copy of the value of element, under name.

	void appendRaw(std::span<const char> data);
		/// Appends the bytes of data as they are.
		///
		/// appendRaw(), appendByte() and patchInt32() check no name, size or structure:
		/// they write the framing around documents, such as the header of a message.

	void appendByte(char value);
		/// Appends one byte, unchecked as appendRaw().

	void patchInt32(std::size_t offset, Poco::Int32 value);
		/// Overwrites the four bytes at offset, which must have been written; unchecked
		/// otherwise, as appendRaw().

private:
	static constexpr std::size_t INLINE_CAPACITY = 256;

	[[nodiscard]] char* claim(std::size_t bytes);
		// Makes room for bytes with one capacity check and returns where they go.

	template <typename W>
	void appendElementValue(ElementType type, std::string_view name, std::size_t valueSize, W&& writeValue);
		// Checks the name, makes room for the element with one capacity check, writes its type and name,
		// then calls writeValue(char* target) for the valueSize bytes of the value. A source in the
		// buffer that a growth replaces stays readable during the call.

	char* startElement(ElementType type, std::string_view name, std::size_t bytes) noexcept;
		// Writes the type and the name of an element of bytes that fit in the capacity; returns where
		// the value goes.

	std::unique_ptr<char[]> reallocate(std::size_t bytes);
		// Moves the bytes into a heap buffer with room for bytes more, at least twice the capacity;
		// returns the heap buffer it replaces, empty for the inline one.

	[[nodiscard]] static std::size_t elementSize(std::string_view name, std::size_t valueSize) noexcept;

	void appendStringValue(ElementType type, std::string_view name, std::string_view value);
		// Appends an element whose value is a length, the bytes of value and a terminator.

	void appendBytes(ElementType type, std::string_view name, std::span<const char> value);
		// Appends an element whose value is a copy of the bytes of value.

	static void checkCString(std::string_view value);

	static char* store(char* target, const void* source, std::size_t size) noexcept;

	template <typename T>
	static char* storeLittleEndian(char* target, T value) noexcept;

	[[noreturn]] static void throwNullCharacter();
	[[noreturn]] static void throwTooLarge(std::size_t size);

	std::array<char, INLINE_CAPACITY> _inlineBuffer;
		// Not initialized: only the bytes below _size are read.
	std::unique_ptr<char[]> _heap;
	char* _data;
		// The first byte of _inlineBuffer or of _heap.
	std::size_t _size = 0;
	std::size_t _capacity = INLINE_CAPACITY;
};


//
// inlines
//
inline void Writer::reserve(std::size_t capacity)
{
	if (capacity > _capacity)
		reallocate(capacity - _size);
}


inline void Writer::clear() noexcept
{
	_size = 0;
}


inline std::span<const char> Writer::bytes() const noexcept
{
	return {_data, _size};
}


inline std::size_t Writer::size() const noexcept
{
	return _size;
}


inline std::size_t Writer::capacity() const noexcept
{
	return _capacity;
}


inline std::size_t Writer::beginDocument()
{
	const std::size_t start = _size;
	storeLittleEndian(claim(Impl::INT32_SIZE), Poco::Int32{0});
	return start;
}


inline std::size_t Writer::beginDocument(std::string_view name)
{
	appendElementValue(ElementType::DOCUMENT, name, Impl::INT32_SIZE, [](char* target) { storeLittleEndian(target, Poco::Int32{0}); });
	return _size - Impl::INT32_SIZE;
}


inline std::size_t Writer::beginArray(std::string_view name)
{
	appendElementValue(ElementType::ARRAY, name, Impl::INT32_SIZE, [](char* target) { storeLittleEndian(target, Poco::Int32{0}); });
	return _size - Impl::INT32_SIZE;
}


inline void Writer::endDocument(std::size_t start)
{
	poco_assert (start <= _size && _size - start >= Impl::INT32_SIZE);
	const std::size_t size = _size - start + 1;
	if (size > MAX_SIZE)
		throwTooLarge(size);
	appendByte('\0');
	patchInt32(start, static_cast<Poco::Int32>(size));
}


inline void Writer::appendDouble(std::string_view name, double value)
{
	appendElementValue(ElementType::DOUBLE, name, Impl::INT64_SIZE,
		[value](char* target) { storeLittleEndian(target, std::bit_cast<Poco::UInt64>(value)); });
}


inline void Writer::appendString(std::string_view name, std::string_view value)
{
	appendStringValue(ElementType::STRING, name, value);
}


inline void Writer::appendBool(std::string_view name, bool value)
{
	appendElementValue(ElementType::BOOLEAN, name, Impl::BOOLEAN_SIZE, [value](char* target) { *target = value ? '\1' : '\0'; });
}


inline void Writer::appendNull(std::string_view name)
{
	appendElementValue(ElementType::NULL_VALUE, name, 0, [](char*) {});
}


inline void Writer::appendInt32(std::string_view name, Poco::Int32 value)
{
	appendElementValue(ElementType::INT32, name, Impl::INT32_SIZE, [value](char* target) { storeLittleEndian(target, value); });
}


inline void Writer::appendInt64(std::string_view name, Poco::Int64 value)
{
	appendElementValue(ElementType::INT64, name, Impl::INT64_SIZE, [value](char* target) { storeLittleEndian(target, value); });
}


inline void Writer::appendDateTime(std::string_view name, const Poco::Timestamp& value)
{
	appendElementValue(ElementType::DATE_TIME, name, Impl::INT64_SIZE,
		[&value](char* target) { storeLittleEndian(target, millisecondsFromTimestamp(value)); });
}


inline void Writer::appendUUID(std::string_view name, const Poco::UUID& value)
{
	appendElementValue(ElementType::BINARY, name, Impl::BINARY_OVERHEAD + Impl::UUID_SIZE, [&value](char* target)
	{
		target = storeLittleEndian(target, static_cast<Poco::Int32>(Impl::UUID_SIZE));
		*target++ = static_cast<char>(Binary::SUBTYPE_UUID);
		value.copyTo(target);
	});
}


inline void Writer::appendBinary(std::string_view name, std::span<const unsigned char> data, unsigned char subtype)
{
	const std::size_t innerLengthSize = subtype == Binary::SUBTYPE_BINARY_OLD ? Impl::INT32_SIZE : 0;
	const std::size_t length = innerLengthSize + data.size();
	if (length > MAX_SIZE)
		throwTooLarge(length);
	appendElementValue(ElementType::BINARY, name, Impl::BINARY_OVERHEAD + length, [data, subtype, innerLengthSize, length](char* target)
	{
		target = storeLittleEndian(target, static_cast<Poco::Int32>(length));
		*target++ = static_cast<char>(subtype);
		if (innerLengthSize != 0)
			target = storeLittleEndian(target, static_cast<Poco::Int32>(data.size()));
		store(target, data.data(), data.size());
	});
}


inline void Writer::appendObjectId(std::string_view name, const ObjectId& value)
{
	appendElementValue(ElementType::OBJECT_ID, name, ObjectId::SIZE,
		[&value](char* target) { store(target, value.bytes().data(), ObjectId::SIZE); });
}


inline void Writer::appendDecimal128(std::string_view name, const Decimal128& value)
{
	appendElementValue(ElementType::DECIMAL128, name, Impl::DECIMAL128_SIZE, [&value](char* target)
	{
		target = storeLittleEndian(target, value.low());
		storeLittleEndian(target, value.high());
	});
}


inline void Writer::appendRegularExpression(std::string_view name, std::string_view pattern, std::string_view options)
{
	checkCString(pattern);
	checkCString(options);
	const std::size_t valueSize = pattern.size() + 1 + options.size() + 1;
	appendElementValue(ElementType::REGEX, name, valueSize, [pattern, options](char* target)
	{
		target = store(target, pattern.data(), pattern.size());
		*target++ = '\0';
		char* const pOptions = target;
		target = store(target, options.data(), options.size());
		// Sorted as unsigned bytes, so that the order does not depend on the signedness of char.
		std::ranges::sort(pOptions, target, {}, [](char option) { return static_cast<unsigned char>(option); });
		*target = '\0';
	});
}


inline void Writer::appendJavaScriptCode(std::string_view name, std::string_view code)
{
	appendStringValue(ElementType::JAVASCRIPT, name, code);
}


inline void Writer::appendTimestamp(std::string_view name, const BSONTimestamp& value)
{
	const Poco::UInt64 encoded = encodeTimestamp(value);
	appendElementValue(ElementType::TIMESTAMP, name, Impl::INT64_SIZE, [encoded](char* target) { storeLittleEndian(target, encoded); });
}


inline void Writer::appendMinKey(std::string_view name)
{
	appendElementValue(ElementType::MIN_KEY, name, 0, [](char*) {});
}


inline void Writer::appendMaxKey(std::string_view name)
{
	appendElementValue(ElementType::MAX_KEY, name, 0, [](char*) {});
}


inline void Writer::appendDocument(std::string_view name, const DocumentView& document)
{
	appendBytes(ElementType::DOCUMENT, name, document.bytes());
}


inline void Writer::appendArray(std::string_view name, const ArrayView& array)
{
	appendBytes(ElementType::ARRAY, name, array.document().bytes());
}


inline void Writer::appendElement(std::string_view name, const ElementView& element)
{
	appendBytes(element.type(), name, element.value());
}


inline void Writer::appendRaw(std::span<const char> data)
{
	if (data.size() > _capacity - _size)
	{
		// data may be a view into the buffer that the growth replaces.
		const std::unique_ptr<char[]> pPrevious = reallocate(data.size());
		store(_data + _size, data.data(), data.size());
		_size += data.size();
		return;
	}
	store(_data + _size, data.data(), data.size());
	_size += data.size();
}


inline void Writer::appendByte(char value)
{
	*claim(1) = value;
}


inline void Writer::patchInt32(std::size_t offset, Poco::Int32 value)
{
	poco_assert (offset <= _size && _size - offset >= Impl::INT32_SIZE);
	storeLittleEndian(_data + offset, value);
}


inline char* Writer::claim(std::size_t bytes)
{
	if (bytes > _capacity - _size)
		reallocate(bytes);
	char* target = _data + _size;
	_size += bytes;
	return target;
}


template <typename W>
inline void Writer::appendElementValue(ElementType type, std::string_view name, std::size_t valueSize, W&& writeValue)
{
	static_assert(std::is_invocable_v<W&, char*>, "appendElementValue() requires a function that takes the char* target of the value");
	checkCString(name);
	const std::size_t bytes = elementSize(name, valueSize);
	if (bytes > _capacity - _size)
	{
		// The name and the sources of writeValue may be views into the previous buffer. Kept on
		// this path only, so that the elements that fit pay nothing for it.
		const std::unique_ptr<char[]> pPrevious = reallocate(bytes);
		writeValue(startElement(type, name, bytes));
		return;
	}
	writeValue(startElement(type, name, bytes));
}


inline char* Writer::startElement(ElementType type, std::string_view name, std::size_t bytes) noexcept
{
	char* target = _data + _size;
	_size += bytes;
	*target++ = static_cast<char>(type);
	target = store(target, name.data(), name.size());
	*target++ = '\0';
	return target;
}


inline void Writer::appendStringValue(ElementType type, std::string_view name, std::string_view value)
{
	// The length field counts the terminator.
	if (value.size() >= MAX_SIZE)
		throwTooLarge(value.size());
	appendElementValue(type, name, Impl::STRING_OVERHEAD + value.size(), [value](char* target)
	{
		target = storeLittleEndian(target, static_cast<Poco::Int32>(value.size() + 1));
		target = store(target, value.data(), value.size());
		*target = '\0';
	});
}


inline void Writer::appendBytes(ElementType type, std::string_view name, std::span<const char> value)
{
	appendElementValue(type, name, value.size(), [value](char* target) { store(target, value.data(), value.size()); });
}


inline std::size_t Writer::elementSize(std::string_view name, std::size_t valueSize) noexcept
{
	// The type, the name and its terminator, the value.
	return 1 + name.size() + 1 + valueSize;
}


inline void Writer::checkCString(std::string_view value)
{
	if (value.find('\0') != std::string_view::npos)
		throwNullCharacter();
}


inline char* Writer::store(char* target, const void* source, std::size_t size) noexcept
{
	// memcpy() must not receive a null source, which an empty view may have.
	if (size != 0)
		std::memcpy(target, source, size);
	return target + size;
}


template <typename T>
inline char* Writer::storeLittleEndian(char* target, T value) noexcept
{
	const T littleEndian = Poco::ByteOrder::toLittleEndian(value);
	std::memcpy(target, &littleEndian, sizeof(littleEndian));
	return target + sizeof(littleEndian);
}


} // namespace Poco::BSON


#endif // BSON_Writer_INCLUDED
