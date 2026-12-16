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
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/ElementName.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/Bugcheck.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <array>
#include <concepts>
#include <cstddef>
#include <memory>
#include <span>
#include <string_view>
#include <type_traits>


namespace Poco::BSON {


namespace Impl {


struct Access;


} // namespace Impl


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
	/// regular expression pattern or options that contain a null character,
	/// Poco::RangeException for a value larger than a BSON length field states.
	/// Names are checked where their ElementName is made.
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

	void truncate(std::size_t size);
		/// Removes the bytes from size on; keeps the capacity. size must not be larger
		/// than size() (poco_assert).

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

	[[nodiscard]] std::size_t beginDocument(ElementName name);
		/// Writes a document element and its size field; returns the offset of the size field.

	[[nodiscard]] std::size_t beginArray(ElementName name);
		/// Writes an array element and its size field; returns the offset of the size field.
		/// The names of the elements in the array are those of an ArrayIndex.

	void endDocument(std::size_t start);
		/// Writes the terminator of the document or array whose size field is at start,
		/// then its size. Throws Poco::RangeException if the document would be larger than MAX_SIZE.

	void appendDouble(ElementName name, double value);
		/// Appends a DOUBLE element.

	void appendString(ElementName name, std::string_view value);
		/// Appends a STRING element. The value may contain null characters.

	void appendBool(ElementName name, bool value);
		/// Appends a BOOLEAN element.

	void appendNull(ElementName name);
		/// Appends a NULL_VALUE element.

	void appendInt32(ElementName name, Poco::Int32 value);
		/// Appends an INT32 element.

	void appendInt64(ElementName name, Poco::Int64 value);
		/// Appends an INT64 element.

	void appendDateTime(ElementName name, const Poco::Timestamp& value);
		/// Appends a DATE_TIME element with the value that millisecondsFromTimestamp() returns.

	template <std::integral I>
	void appendDateTime(ElementName name, I value) = delete;
		/// Deleted: an integer would convert implicitly to the microseconds of a Poco::Timestamp.

	void appendUUID(ElementName name, const Poco::UUID& value);
		/// Appends a BINARY element of the subtype Binary::SUBTYPE_UUID.

	void appendBinary(ElementName name, std::span<const unsigned char> data, unsigned char subtype);
		/// Appends a BINARY element; subtype is one of the Binary::Subtype values or a user-defined one.
		/// For Binary::SUBTYPE_BINARY_OLD, the inner length field is written before the data.

	void appendObjectId(ElementName name, const ObjectId& value);
		/// Appends an OBJECT_ID element.

	void appendDecimal128(ElementName name, const Decimal128& value);
		/// Appends a DECIMAL128 element.

	void appendRegularExpression(ElementName name, std::string_view pattern, std::string_view options);
		/// Appends a REGEX element. The options are written in alphabetical order, as BSON requires.

	void appendJavaScriptCode(ElementName name, std::string_view code);
		/// Appends a JAVASCRIPT element.

	void appendTimestamp(ElementName name, const BSONTimestamp& value);
		/// Appends a TIMESTAMP element, encoded as encodeTimestamp() does, which may throw.

	void appendMinKey(ElementName name);
		/// Appends a MIN_KEY element.

	void appendMaxKey(ElementName name);
		/// Appends a MAX_KEY element.

	void appendDocument(ElementName name, const DocumentView& document);
		/// Appends a DOCUMENT element with a copy of the bytes of document.

	void appendArray(ElementName name, const ArrayView& array);
		/// Appends an ARRAY element with a copy of the bytes of array.

	void appendElement(ElementName name, const ElementView& element);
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
	void appendValue(std::size_t bytes, W&& writeValue);
		// Makes room for bytes with one capacity check, then calls writeValue(char* target) for them.
		// A source in the buffer that a growth replaces stays readable during the call.

	template <typename W>
	void appendValueGrowing(std::size_t bytes, W& writeValue);
		// appendValue() for bytes that do not fit.

	template <typename W>
	void appendElementValue(ElementType type, std::string_view name, std::size_t valueSize, W&& writeValue);
		// Makes room for the element with one capacity check, writes its type and name,
		// then calls writeValue(char* target) for the valueSize bytes of the value, as appendValue().

	template <typename T>
	void appendTraitsValue(std::string_view name, const T& value);
		// Appends an element with the value written by the traits of T, with one capacity check
		// after the checks of their size().

	std::unique_ptr<char[]> reallocate(std::size_t bytes);
		// Moves the bytes into a heap buffer of at least twice the capacity, with room for bytes more and a terminator;
		// returns the heap buffer it replaces, empty for the inline one. During an operation, the
		// heap buffer that was current at its start goes to _pKept instead.

	void appendBytes(ElementType type, std::string_view name, std::span<const char> value);
		// Appends an element whose value is a copy of the bytes of value.

	[[noreturn]] static void throwOperationRunning();

	std::array<char, INLINE_CAPACITY> _inlineBuffer;
		// Not initialized: only the bytes below _size are read.
	std::unique_ptr<char[]> _heap;
	char* _data;
		// The first byte of _inlineBuffer or of _heap.
	std::size_t _size = 0;
	std::size_t _capacity = INLINE_CAPACITY;
	const char* _pOperationStart = nullptr;
		// The buffer that was current at the start of the running operation; null if none runs.
	std::size_t _operationStartSize = 0;
		// The size at the start of the running operation, the lower bound of truncate().
	std::unique_ptr<char[]> _pKept;
		// The buffer of _pOperationStart once a growth replaced it, so that views into the bytes
		// written before the operation stay readable until it ends.

	friend struct Impl::Access;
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
	poco_assert (_pOperationStart == nullptr);
	_size = 0;
}


inline void Writer::truncate(std::size_t size)
{
	poco_assert (size <= _size);
	poco_assert (_pOperationStart == nullptr || size >= _operationStartSize);
	_size = size;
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
	Impl::storeLittleEndian(claim(Impl::INT32_SIZE), Poco::Int32{0});
	return start;
}


inline std::size_t Writer::beginDocument(ElementName name)
{
	appendElementValue(ElementType::DOCUMENT, name.view(), Impl::INT32_SIZE, [](char* target) { Impl::storeLittleEndian(target, Poco::Int32{0}); });
	return _size - Impl::INT32_SIZE;
}


inline std::size_t Writer::beginArray(ElementName name)
{
	appendElementValue(ElementType::ARRAY, name.view(), Impl::INT32_SIZE, [](char* target) { Impl::storeLittleEndian(target, Poco::Int32{0}); });
	return _size - Impl::INT32_SIZE;
}


inline void Writer::endDocument(std::size_t start)
{
	poco_assert (start <= _size && _size - start >= Impl::INT32_SIZE);
	const std::size_t size = _size - start + 1;
	if (size > MAX_SIZE)
		Impl::throwTooLarge(size);
	appendByte('\0');
	patchInt32(start, static_cast<Poco::Int32>(size));
}


inline void Writer::appendDouble(ElementName name, double value)
{
	appendTraitsValue(name.view(), value);
}


inline void Writer::appendString(ElementName name, std::string_view value)
{
	appendTraitsValue(name.view(), value);
}


inline void Writer::appendBool(ElementName name, bool value)
{
	appendTraitsValue(name.view(), value);
}


inline void Writer::appendNull(ElementName name)
{
	appendTraitsValue(name.view(), nullptr);
}


inline void Writer::appendInt32(ElementName name, Poco::Int32 value)
{
	appendTraitsValue(name.view(), value);
}


inline void Writer::appendInt64(ElementName name, Poco::Int64 value)
{
	appendTraitsValue(name.view(), value);
}


inline void Writer::appendDateTime(ElementName name, const Poco::Timestamp& value)
{
	appendTraitsValue(name.view(), value);
}


inline void Writer::appendUUID(ElementName name, const Poco::UUID& value)
{
	appendTraitsValue(name.view(), value);
}


inline void Writer::appendBinary(ElementName name, std::span<const unsigned char> data, unsigned char subtype)
{
	appendTraitsValue(name.view(), Impl::BinaryValue{data, subtype});
}


inline void Writer::appendObjectId(ElementName name, const ObjectId& value)
{
	appendTraitsValue(name.view(), value);
}


inline void Writer::appendDecimal128(ElementName name, const Decimal128& value)
{
	appendTraitsValue(name.view(), value);
}


inline void Writer::appendRegularExpression(ElementName name, std::string_view pattern, std::string_view options)
{
	appendTraitsValue(name.view(), Impl::RegularExpressionValue{pattern, options});
}


inline void Writer::appendJavaScriptCode(ElementName name, std::string_view code)
{
	appendTraitsValue(name.view(), Impl::JavaScriptCodeValue{code});
}


inline void Writer::appendTimestamp(ElementName name, const BSONTimestamp& value)
{
	appendTraitsValue(name.view(), Impl::EncodedTimestamp{encodeTimestamp(value)});
}


inline void Writer::appendMinKey(ElementName name)
{
	appendTraitsValue(name.view(), MinKey{});
}


inline void Writer::appendMaxKey(ElementName name)
{
	appendTraitsValue(name.view(), MaxKey{});
}


inline void Writer::appendDocument(ElementName name, const DocumentView& document)
{
	appendTraitsValue(name.view(), document);
}


inline void Writer::appendArray(ElementName name, const ArrayView& array)
{
	appendTraitsValue(name.view(), array);
}


inline void Writer::appendElement(ElementName name, const ElementView& element)
{
	appendBytes(element.type(), name.view(), element.value());
}


inline void Writer::appendRaw(std::span<const char> data)
{
	if (data.size() > _capacity - _size)
	{
		// data may be a view into the buffer that the growth replaces.
		const std::unique_ptr<char[]> pPrevious = reallocate(data.size());
		Impl::storeBytes(_data + _size, data.data(), data.size());
		_size += data.size();
		return;
	}
	Impl::storeBytes(_data + _size, data.data(), data.size());
	_size += data.size();
}


inline void Writer::appendByte(char value)
{
	*claim(1) = value;
}


inline void Writer::patchInt32(std::size_t offset, Poco::Int32 value)
{
	poco_assert (offset <= _size && _size - offset >= Impl::INT32_SIZE);
	Impl::storeLittleEndian(_data + offset, value);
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
inline void Writer::appendValue(std::size_t bytes, W&& writeValue)
{
	if (bytes > _capacity - _size)
	{
		// A separate function keeps this inline function small enough to be inlined into loops.
		appendValueGrowing(bytes, writeValue);
		return;
	}
	char* target = _data + _size;
	_size += bytes;
	writeValue(target);
}


template <typename W>
void Writer::appendValueGrowing(std::size_t bytes, W& writeValue)
{
	// The sources of writeValue may be views into the previous buffer. Kept on
	// this path only, so that the values that fit pay nothing for it.
	const std::unique_ptr<char[]> pPrevious = reallocate(bytes);
	char* target = _data + _size;
	_size += bytes;
	writeValue(target);
}


template <typename W>
inline void Writer::appendElementValue(ElementType type, std::string_view name, std::size_t valueSize, W&& writeValue)
{
	static_assert(std::is_invocable_v<W&, char*>, "appendElementValue() requires a function that takes the char* target of the value");
	appendValue(Impl::elementSize(name, valueSize), [type, name, &writeValue](char* target) { writeValue(Impl::encodeElementHeader(target, type, name)); });
}


template <typename T>
inline void Writer::appendTraitsValue(std::string_view name, const T& value)
{
	static_assert(Impl::HAS_WRITE_TRAITS<T>, "appendTraitsValue() requires a type T whose value traits have the write half");
	using Traits = Impl::ValueTraits<T>;
	appendElementValue(Traits::TYPE, name, Traits::size(value), [&value](char* target) { Traits::store(target, value); });
}


inline void Writer::appendBytes(ElementType type, std::string_view name, std::span<const char> value)
{
	appendElementValue(type, name, value.size(), [value](char* target) { Impl::storeBytes(target, value.data(), value.size()); });
}


} // namespace Poco::BSON


#endif // BSON_Writer_INCLUDED
