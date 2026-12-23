//
// DocumentView.h
//
// Library: BSON
// Package: BSON
// Module:  DocumentView
//
// Definition of the DocumentView, ArrayView, ElementView and ElementIterator classes,
// and of the value traits that read and write the values of elements.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_DocumentView_INCLUDED
#define BSON_DocumentView_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/BSONTimestamp.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Decimal128.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/JavaScriptCode.h"
#include "Poco/BSON/MaxKey.h"
#include "Poco/BSON/MinKey.h"
#include "Poco/BSON/ObjectId.h"
#include "Poco/BSON/RegularExpression.h"
#include "Poco/DateTime.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>


namespace Poco::BSON {


class ArrayView;
class DocumentView;


class PocoBSON_API ElementView
	/// An element of a DocumentView: its type, its name and the bytes of its value.
	///
	/// Only DocumentView creates elements, from bytes it has checked. Like the
	/// DocumentView it comes from, an element refers to the bytes of the document,
	/// which must stay allocated and unchanged while it is used.
	///
	/// Concurrent const use of one view is safe; it reads the bytes only.
{
public:
	ElementView() = delete;

	ElementView(const ElementView&) = default;
	ElementView(ElementView&&) noexcept = default;
	ElementView& operator = (const ElementView&) = default;
	ElementView& operator = (ElementView&&) noexcept = default;

	~ElementView() = default;

	[[nodiscard]] ElementType type() const noexcept;
		/// Returns the type of the element.

	[[nodiscard]] std::string_view name() const noexcept;
		/// Returns the name of the element.

	[[nodiscard]] std::span<const char> value() const noexcept;
		/// Returns the bytes of the value as they are in the document.

	template <typename T>
	[[nodiscard]] bool isType() const noexcept;
		/// Returns true if extract<T>() returns the value of the element.

	template <typename T>
	[[nodiscard]] T extract() const;
		/// Returns the value of the element as T, without a conversion. The types T and
		/// the element types from which they are returned:
		///
		///   - double: DOUBLE
		///   - Poco::Int32: INT32
		///   - Poco::Int64: INT64
		///   - bool: BOOLEAN; false for the byte 0, true for any other
		///   - std::string_view, std::string: STRING, without the terminator; the value may contain null characters
		///   - Poco::Timestamp: DATE_TIME, clamped as timestampFromMilliseconds() does
		///   - ObjectId: OBJECT_ID
		///   - Decimal128: DECIMAL128
		///   - BSONTimestamp: TIMESTAMP
		///   - Poco::UUID: BINARY of the subtype Binary::SUBTYPE_UUID with 16 bytes
		///   - std::span<const unsigned char>: the data of BINARY; binarySubtype() returns its subtype.
		///     For Binary::SUBTYPE_BINARY_OLD, the data follows the inner length field, which is not returned.
		///   - Binary: a copy of the data and the subtype of BINARY
		///   - DocumentView: DOCUMENT or ARRAY
		///   - ArrayView: ARRAY
		///   - RegularExpression: a copy of REGEX
		///   - JavaScriptCode: a copy of JAVASCRIPT
		///   - MinKey: MIN_KEY
		///   - MaxKey: MAX_KEY
		///
		/// Any other T does not compile. std::string_view, std::span, DocumentView and
		/// ArrayView refer to the bytes of the document. Integers are requested with the
		/// Poco::IntNN types, not with long or long long: Poco::Int64 is long on LP64 Linux
		/// and long long elsewhere.
		///
		/// Throws Poco::BadCastException if the element has another type.

	template <typename T>
	[[nodiscard]] T convert() const;
		/// Returns the value of the element converted to T:
		///
		///   - an arithmetic type other than bool from INT32, INT64 or DOUBLE, with the
		///     rules of Poco::Dynamic::Var. A value outside the range of an integer T
		///     throws Poco::RangeException; for a double,
		///     the range is lowest() <= value <= max() and value < 2^digits, which excludes NaN and infinity,
		///     and the value is truncated toward zero. An integer whose significant bits,
		///     from the highest to the lowest set bit, do not fit into the digits of a
		///     floating-point T throws Poco::RangeException, as does a double outside the
		///     range of a float T.
		///   - bool from BOOLEAN, Poco::Timestamp and Poco::DateTime from DATE_TIME and
		///     std::string from STRING, as extract() returns them.
		///
		/// Any other T does not compile.
		///
		/// Throws Poco::BadCastException if the element has another type.

	[[nodiscard]] unsigned char binarySubtype() const;
		/// Returns the subtype of a BINARY element.

	[[nodiscard]] std::string_view regexPattern() const;
		/// Returns the pattern of a REGEX element.

	[[nodiscard]] std::string_view regexOptions() const;
		/// Returns the options of a REGEX element.

private:
	ElementView(ElementType type, std::string_view name, std::span<const char> value) noexcept;

	template <typename T, typename F>
	[[nodiscard]] T convertNumber(F value) const;
		// Returns the value of a number element, of type F, converted to the arithmetic type T.

	void checkType(ElementType expected, const char* description) const;

	ElementType _type;
	std::string_view _name;
	std::span<const char> _value;

	friend class DocumentView;
};


class PocoBSON_API ElementIterator
	/// The forward iterator over the elements of a DocumentView or an ArrayView.
	///
	/// The iterator reads and checks an element when it reaches it, as
	/// DocumentView::forEach() does. It refers to the bytes of the document, not to
	/// the view, so it stays valid when the view is destroyed, as long as the bytes do.
{
public:
	using iterator_concept = std::forward_iterator_tag; /// A C++20 forward iterator.
	using iterator_category = std::input_iterator_tag;  /// operator*() returns a value, which a C++17 forward iterator does not.
	using value_type = ElementView;                     /// The element.
	using reference = ElementView;                      /// The element, by value.
	using difference_type = std::ptrdiff_t;             /// The distance between two iterators.

	ElementIterator() noexcept = default;
		/// Creates an iterator that is equal only to default-constructed iterators.

	ElementIterator(const ElementIterator&) = default;
	ElementIterator(ElementIterator&&) noexcept = default;
	ElementIterator& operator = (const ElementIterator&) = default;
	ElementIterator& operator = (ElementIterator&&) noexcept = default;

	~ElementIterator() = default;

	[[nodiscard]] ElementView operator * () const noexcept;
		/// Returns the element at the position of the iterator.

	ElementIterator& operator ++ ();
		/// Moves to the next element and reads it.
		///
		/// Throws Poco::DataFormatException or Poco::NotImplementedException for the
		/// element as DocumentView::forEach() does; the iterator is then unchanged.

	ElementIterator operator ++ (int);
		/// Moves to the next element as the prefix operator does and returns the
		/// iterator at the previous position.

	[[nodiscard]] bool operator == (const ElementIterator& other) const noexcept;
		/// Returns true if both iterators are at the same position of the same bytes.

private:
	ElementIterator(const char* data, std::size_t size, std::size_t offset);
		// Reads the element at offset, unless offset is the terminator of the document.

	ElementIterator(const char* data, std::size_t size) noexcept;
		// Creates the iterator at the terminator of the document, which end() returns.

	const char* _data = nullptr;
	std::size_t _size = 0;
	// Offsets only: operator * rebuilds the element, which is cheaper than copying a stored one.
	std::size_t _offset = 0;
	std::size_t _valueOffset = 0;
	std::size_t _next = 0;

	friend class DocumentView;
};


template <typename H>
concept IsDocumentHandler = requires (
	H& handler,
	std::string_view name,
	const DocumentView& document,
	const ArrayView& array,
	const ElementView& element)
{
	handler.onDouble(name, double{});
	handler.onString(name, std::string_view{});
	handler.onBinary(name, std::span<const unsigned char>{}, static_cast<unsigned char>(0));
	handler.onBool(name, bool{});
	handler.onDateTime(name, Poco::Int64{});
	handler.onNull(name);
	handler.onInt32(name, Poco::Int32{});
	handler.onInt64(name, Poco::Int64{});
	handler.onOther(element);
	requires requires (std::remove_reference_t<decltype(handler.beginDocument(name, document))>& child)
	{
		handler.endDocument(name, child);
	};
	requires requires (std::remove_reference_t<decltype(handler.beginArray(name, array))>& child)
	{
		handler.endArray(name, child);
	};
};
	/// The handler that DocumentView::parse() calls for every element. onDouble() to
	/// onInt64() receive the values of the types they name, onDateTime() the milliseconds
	/// since the Unix epoch as stored, which ElementView::extract<Poco::Timestamp>() would
	/// clamp to the range of Poco::DateTime; onOther() receives the elements of the other
	/// types: ObjectId, regular expression, JavaScript code, timestamp, Decimal128, MinKey
	/// and MaxKey.
	///
	/// beginDocument() returns the handler of the nested document, by value or by
	/// reference; endDocument() receives that handler after the nested document has been
	/// parsed. beginArray() and endArray() do the same for arrays.


class PocoBSON_API DocumentView
	/// A BSON document in a byte buffer. Nothing is copied: the bytes must stay
	/// allocated and unchanged while the view and the elements, spans and string
	/// views obtained from it are used.
	///
	/// The constructor checks the size and the terminator of the document. Every
	/// element is checked when it is reached: its value lies within the document,
	/// its name and its strings are terminated, and the inner length field of binary
	/// data of the subtype Binary::SUBTYPE_BINARY_OLD agrees with the length of the value.
	/// Of a nested document, count(), find() and forEach() check only the size and the
	/// terminator; parse() and validate() check its elements as well. Malformed bytes throw
	/// Poco::DataFormatException with a message that names the element; an element
	/// type that is deprecated or unknown throws Poco::NotImplementedException.
	///
	/// The view is a forward range of ElementView: begin() and end() return an ElementIterator.
	///
	/// Concurrent const use of one view is safe; it reads the bytes only.
{
public:
	using ConstIterator = ElementIterator; /// The iterator over the elements.

	DocumentView() = delete;

	DocumentView(const char* data, std::size_t available);
		/// Creates the view of the document at data, which must fit in the available
		/// bytes. Bytes after the end of the document are allowed and ignored.
		///
		/// Throws Poco::DataFormatException if fewer than MIN_DOCUMENT_SIZE bytes are
		/// available, if the size field is smaller than MIN_DOCUMENT_SIZE or larger
		/// than available, or if the last byte of the document is not 0.

	explicit DocumentView(std::span<const char> bytes);
		/// Creates the view of the document at the start of bytes, as DocumentView(bytes.data(), bytes.size()).

	DocumentView(const DocumentView&) = default;
	DocumentView(DocumentView&&) noexcept = default;
	DocumentView& operator = (const DocumentView&) = default;
	DocumentView& operator = (DocumentView&&) noexcept = default;

	~DocumentView() = default;

	[[nodiscard]] const char* data() const noexcept;
		/// Returns the first byte of the document.

	[[nodiscard]] std::size_t size() const noexcept;
		/// Returns the size of the document, as its size field states.

	[[nodiscard]] std::span<const char> bytes() const noexcept;
		/// Returns the bytes of the document.

	[[nodiscard]] bool empty() const noexcept;
		/// Returns true if the document has no elements.

	[[nodiscard]] std::size_t count() const;
		/// Returns the number of elements.

	[[nodiscard]] bool exists(std::string_view name) const;
		/// Returns true if the document has an element with the name.
		/// The elements before it are checked.

	[[nodiscard]] std::optional<ElementView> find(std::string_view name) const;
		/// Returns the first element with the name, or no value if there is none.
		/// The elements before it are checked.

	template <typename T>
	[[nodiscard]] T get(std::string_view name) const;
		/// Returns the value of the first element with the name, as ElementView::extract<T>() does.
		///
		/// Throws Poco::NotFoundException if there is no element with the name, and
		/// Poco::BadCastException if the element has another type.

	template <typename T>
	[[nodiscard]] T get(std::string_view name, const T& def) const;
		/// Returns the value of the first element with the name, as ElementView::extract<T>() does,
		/// or def if there is no element with the name or the element has another type.

	template <typename T>
	[[nodiscard]] bool isType(std::string_view name) const;
		/// Returns true if there is an element with the name and ElementView::isType<T>() is true
		/// for the first one.

	template <typename F>
	void forEach(F&& visit) const;
		/// Calls visit(const ElementView&), which returns void or bool, for every element, in order.
		/// A visit that returns bool ends the traversal when it returns false.

	template <IsDocumentHandler H>
	void parse(H& handler) const;
		/// Calls the handler for every element, in order, nested documents and arrays included,
		/// as IsDocumentHandler describes. Calls are resolved at compile time.
		///
		/// Throws Poco::DataFormatException if documents are nested deeper than MAX_DEPTH.

	[[nodiscard]] ConstIterator begin() const;
		/// Returns the iterator at the first element, which it reads and checks.

	[[nodiscard]] ConstIterator end() const noexcept;
		/// Returns the iterator after the last element.

	[[nodiscard]] bool operator == (const DocumentView& other) const noexcept;
		/// Returns true if both documents have the same bytes.

private:
	static constexpr std::size_t FIRST_ELEMENT = Impl::INT32_SIZE;

	[[nodiscard]] static ElementView readElement(const char* data, std::size_t size, std::size_t& offset);
		// Checks the element at offset of the document of size bytes at data, returns it
		// and advances offset to the next one.

	[[nodiscard]] static ElementView elementAt(const char* data, std::size_t offset, std::size_t valueOffset, std::size_t end) noexcept;
		// Returns the element at offset of the document at data, whose value reaches from valueOffset to end.

	[[nodiscard]] static std::size_t valueSize(ElementType type, std::string_view name, const char* value, std::size_t left);
		// Checks the value at value, with left bytes before the terminator of the document,
		// and returns its size.

	[[nodiscard]] static std::size_t lengthSize(
		std::string_view name,
		const char* value,
		std::size_t left,
		std::size_t prefix,
		Poco::Int32 minimum);
		// Returns prefix plus the Int32 length at value, after checking the length
		// against minimum and the result against the left bytes.

	[[nodiscard]] static std::size_t terminatedSize(
		std::string_view name,
		const char* value,
		std::size_t left,
		std::size_t prefix,
		Poco::Int32 minimum);
		// As lengthSize(), for a value whose last byte must be 0.

	[[nodiscard]] static std::size_t cstringSize(std::string_view name, const char* value, std::size_t left);
		// Returns the size of the cstring at value, its terminator included.

	[[nodiscard]] static std::size_t binarySize(std::string_view name, const char* value, std::size_t left);
		// As lengthSize() for a binary value; checks the inner length field of Binary::SUBTYPE_BINARY_OLD.

	static std::size_t need(std::string_view name, std::size_t size, std::size_t left);
		// Returns size if it fits in the left bytes.

	template <IsDocumentHandler H>
	void parseLevel(H& handler, int depth) const;

	template <IsDocumentHandler H>
	static void dispatch(H& handler, const ElementView& element, int depth);

	[[noreturn]] static void throwTooShort(std::size_t available);
	[[noreturn]] static void throwInvalidSize(Poco::Int32 size, std::size_t available);
	[[noreturn]] static void throwNotTerminated(std::size_t size);
	[[noreturn]] static void throwEndBeforeSize(std::size_t size);
	[[noreturn]] static void throwNameNotTerminated();
	[[noreturn]] static void throwExceeds(std::string_view name, std::size_t size, std::size_t left);
	[[noreturn]] static void throwInvalidLength(std::string_view name, Poco::Int32 length);
	[[noreturn]] static void throwValueNotTerminated(std::string_view name);
	[[noreturn]] static void throwUnsupportedType(std::string_view name, ElementType type);

	const char* _data;
	std::size_t _size;

	friend class ElementIterator;
};


class PocoBSON_API ArrayView
	/// A BSON array in a byte buffer, whose elements are accessed by their position,
	/// as with MongoDB::Array and JSON::Array. Like DocumentView, it copies nothing and
	/// checks every element when it is reached.
	///
	/// The position of an element is its place in the order of the elements; the names
	/// of the elements are not checked (validate() checks them). find(), get() and
	/// isType() read the elements from the first one to the position; forEach() and
	/// the iterators read all elements in one pass.
	///
	/// The view is a forward range of ElementView: begin() and end() return an ElementIterator.
	///
	/// Concurrent const use of one view is safe; it reads the bytes only.
{
public:
	using ConstIterator = ElementIterator; /// The iterator over the elements.

	ArrayView() = delete;

	explicit ArrayView(const DocumentView& array) noexcept;
		/// Creates the view of the array whose bytes array refers to.

	ArrayView(const ArrayView&) = default;
	ArrayView(ArrayView&&) noexcept = default;
	ArrayView& operator = (const ArrayView&) = default;
	ArrayView& operator = (ArrayView&&) noexcept = default;

	~ArrayView() = default;

	[[nodiscard]] DocumentView document() const noexcept;
		/// Returns the view of the bytes of the array as a document.

	[[nodiscard]] std::size_t count() const;
		/// Returns the number of elements.

	[[nodiscard]] bool empty() const noexcept;
		/// Returns true if the array has no elements.

	[[nodiscard]] std::optional<ElementView> find(std::size_t position) const;
		/// Returns the element at the position, or no value if the array has fewer elements.

	template <typename T>
	[[nodiscard]] T get(std::size_t position) const;
		/// Returns the value of the element at the position, as ElementView::extract<T>() does.
		///
		/// Throws Poco::NotFoundException if the array has fewer elements, and
		/// Poco::BadCastException if the element has another type.

	template <typename T>
	[[nodiscard]] T get(std::size_t position, const T& def) const;
		/// Returns the value of the element at the position, as ElementView::extract<T>() does,
		/// or def if the array has fewer elements or the element has another type.

	template <typename T>
	[[nodiscard]] bool isType(std::size_t position) const;
		/// Returns true if there is an element at the position and ElementView::isType<T>()
		/// is true for it.

	template <typename F>
	void forEach(F&& visit) const;
		/// Calls visit(const ElementView&), which returns void or bool, for every element, in order.
		/// A visit that returns bool ends the traversal when it returns false.

	[[nodiscard]] ConstIterator begin() const;
		/// Returns the iterator at the first element, which it reads and checks.

	[[nodiscard]] ConstIterator end() const noexcept;
		/// Returns the iterator after the last element.

	[[nodiscard]] bool operator == (const ArrayView& other) const noexcept;
		/// Returns true if both arrays have the same bytes.

private:
	[[noreturn]] static void throwNotFound(std::size_t position);

	DocumentView _document;
};


namespace Impl {


[[noreturn]] PocoBSON_API void throwBadCast(const ElementView& element, const char* description);
	/// Throws the Poco::BadCastException of an element that is not of the type description names.

[[noreturn]] PocoBSON_API void throwOutOfRange(const ElementView& element, Poco::Int64 value);
	/// Throws the Poco::RangeException of an element whose value the requested type cannot hold.

[[noreturn]] PocoBSON_API void throwOutOfRange(const ElementView& element, double value);
	/// Throws the Poco::RangeException of an element whose value the requested type cannot hold.

[[noreturn]] PocoBSON_API void throwPrecisionLost(const ElementView& element, Poco::Int64 value);
	/// Throws the Poco::RangeException of an element whose value the requested floating-point type cannot hold exactly.

[[noreturn]] PocoBSON_API void throwTooDeep();
	/// Throws the Poco::DataFormatException of documents nested deeper than MAX_DEPTH.

[[nodiscard]] int nestedDepth(int depth);
	/// Returns the nesting level of a document or array that is an element of a document at depth.
	/// Calls throwTooDeep() above MAX_DEPTH.

[[noreturn]] PocoBSON_API void throwNotFound(std::string_view name);
	/// Throws the Poco::NotFoundException of a document without an element name.


template <typename T>
struct ValueTraits
	/// The table of a value type T, specialized for every supported T, with a read half,
	/// a write half or both.
	///
	/// The read half gives the element types from which ElementView::extract<T>() returns
	/// a T: DESCRIPTION names the expected type in the message of a Poco::BadCastException,
	/// matches() checks the element and load() returns the value of an element that matches.
	///
	/// The write half gives the element TYPE that Writer writes a T as; size() returns the
	/// size of the value after every check, FIXED_SIZE where all values have one size;
	/// store() writes size() bytes without a check and returns the end.
{
};


template <typename T>
inline constexpr bool HAS_VALUE_TRAITS = requires { ValueTraits<T>::DESCRIPTION; };
	/// True if ElementView::extract<T>() supports T.

template <typename T>
inline constexpr bool HAS_WRITE_TRAITS = requires { ValueTraits<T>::TYPE; };
	/// True if the traits of T have the write half.

template <typename T>
inline constexpr bool HAS_FIXED_SIZE = requires { ValueTraits<T>::FIXED_SIZE; };
	/// True if every value of T is written with FIXED_SIZE bytes.


struct BinaryValue
	/// The value of a BINARY element, for writing. Subtype Binary::SUBTYPE_BINARY_OLD
	/// is written with its inner length field.
{
	BinaryValue() = delete;

	BinaryValue(std::span<const unsigned char> binaryData, unsigned char binarySubtype) noexcept;
		/// Creates the value of binaryData with binarySubtype and computes its length field.

	const std::span<const unsigned char> data;
	const unsigned char subtype;
	const std::size_t length;
		/// The value of the length field, which counts the inner length field of the old subtype.
};


struct RegularExpressionValue
	/// The value of a REGEX element, for writing. A null character in either part throws;
	/// the options are written in alphabetical order.
{
	std::string_view pattern;
	std::string_view options;
};


struct JavaScriptCodeValue
	/// The value of a JAVASCRIPT element, for writing.
{
	std::string_view code;
};


struct EncodedTimestamp
	/// The value of a TIMESTAMP element, for writing, as encodeTimestamp() returns it.
{
	Poco::UInt64 value;
};


template <>
struct ValueTraits<double>
{
	static constexpr const char* DESCRIPTION = "a double";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static double load(const ElementView& element) noexcept;

	static constexpr ElementType TYPE = ElementType::DOUBLE;
	static constexpr std::size_t FIXED_SIZE = INT64_SIZE;

	[[nodiscard]] static std::size_t size(const double&) noexcept;
	static char* store(char* target, const double& value) noexcept;
};


template <>
struct ValueTraits<Poco::Int32>
{
	static constexpr const char* DESCRIPTION = "an Int32";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static Poco::Int32 load(const ElementView& element) noexcept;

	static constexpr ElementType TYPE = ElementType::INT32;
	static constexpr std::size_t FIXED_SIZE = INT32_SIZE;

	[[nodiscard]] static std::size_t size(const Poco::Int32&) noexcept;
	static char* store(char* target, const Poco::Int32& value) noexcept;
};


template <>
struct ValueTraits<Poco::Int64>
{
	static constexpr const char* DESCRIPTION = "an Int64";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static Poco::Int64 load(const ElementView& element) noexcept;

	static constexpr ElementType TYPE = ElementType::INT64;
	static constexpr std::size_t FIXED_SIZE = INT64_SIZE;

	[[nodiscard]] static std::size_t size(const Poco::Int64&) noexcept;
	static char* store(char* target, const Poco::Int64& value) noexcept;
};


template <>
struct ValueTraits<bool>
{
	static constexpr const char* DESCRIPTION = "a boolean";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static bool load(const ElementView& element) noexcept;

	static constexpr ElementType TYPE = ElementType::BOOLEAN;
	static constexpr std::size_t FIXED_SIZE = BOOLEAN_SIZE;

	[[nodiscard]] static std::size_t size(const bool&) noexcept;
	static char* store(char* target, const bool& value) noexcept;
};


template <>
struct ValueTraits<std::string_view>
{
	static constexpr const char* DESCRIPTION = "a string";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static std::string_view load(const ElementView& element) noexcept;

	static constexpr ElementType TYPE = ElementType::STRING;

	[[nodiscard]] static std::size_t size(const std::string_view& value);
	static char* store(char* target, const std::string_view& value) noexcept;
};


template <>
struct ValueTraits<std::string>
{
	static constexpr const char* DESCRIPTION = ValueTraits<std::string_view>::DESCRIPTION;

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static std::string load(const ElementView& element);
};


template <>
struct ValueTraits<Poco::Timestamp>
{
	static constexpr const char* DESCRIPTION = "a datetime";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static Poco::Timestamp load(const ElementView& element) noexcept;

	static constexpr ElementType TYPE = ElementType::DATE_TIME;
	static constexpr std::size_t FIXED_SIZE = INT64_SIZE;

	[[nodiscard]] static std::size_t size(const Poco::Timestamp&) noexcept;
	static char* store(char* target, const Poco::Timestamp& value) noexcept;
};


template <>
struct ValueTraits<ObjectId>
{
	static constexpr const char* DESCRIPTION = "an ObjectId";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static ObjectId load(const ElementView& element) noexcept;

	static constexpr ElementType TYPE = ElementType::OBJECT_ID;
	static constexpr std::size_t FIXED_SIZE = ObjectId::SIZE;

	[[nodiscard]] static std::size_t size(const ObjectId&) noexcept;
	static char* store(char* target, const ObjectId& value) noexcept;
};


template <>
struct ValueTraits<Decimal128>
{
	static constexpr const char* DESCRIPTION = "a Decimal128";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static Decimal128 load(const ElementView& element);

	static constexpr ElementType TYPE = ElementType::DECIMAL128;
	static constexpr std::size_t FIXED_SIZE = DECIMAL128_SIZE;

	[[nodiscard]] static std::size_t size(const Decimal128&) noexcept;
	static char* store(char* target, const Decimal128& value) noexcept;
};


template <>
struct ValueTraits<BSONTimestamp>
{
	static constexpr const char* DESCRIPTION = "a timestamp";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static BSONTimestamp load(const ElementView& element) noexcept;
};


template <>
struct ValueTraits<std::span<const unsigned char>>
{
	static constexpr const char* DESCRIPTION = "binary data";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static std::span<const unsigned char> load(const ElementView& element) noexcept;
};


template <>
struct ValueTraits<Binary>
{
	static constexpr const char* DESCRIPTION = ValueTraits<std::span<const unsigned char>>::DESCRIPTION;

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static Binary load(const ElementView& element);
};


template <>
struct ValueTraits<Poco::UUID>
{
	static constexpr const char* DESCRIPTION = "a UUID";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static Poco::UUID load(const ElementView& element);

	static constexpr ElementType TYPE = ElementType::BINARY;
	static constexpr std::size_t FIXED_SIZE = BINARY_OVERHEAD + UUID_SIZE;

	[[nodiscard]] static std::size_t size(const Poco::UUID&) noexcept;
	static char* store(char* target, const Poco::UUID& value);
};


template <>
struct ValueTraits<DocumentView>
{
	static constexpr const char* DESCRIPTION = "a document or an array";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static DocumentView load(const ElementView& element);

	static constexpr ElementType TYPE = ElementType::DOCUMENT;

	[[nodiscard]] static std::size_t size(const DocumentView& value) noexcept;
	static char* store(char* target, const DocumentView& value) noexcept;
};


template <>
struct ValueTraits<ArrayView>
{
	static constexpr const char* DESCRIPTION = "an array";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static ArrayView load(const ElementView& element);

	static constexpr ElementType TYPE = ElementType::ARRAY;

	[[nodiscard]] static std::size_t size(const ArrayView& value) noexcept;
	static char* store(char* target, const ArrayView& value) noexcept;
};


template <>
struct ValueTraits<RegularExpression>
{
	static constexpr const char* DESCRIPTION = "a regular expression";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static RegularExpression load(const ElementView& element);
};


template <>
struct ValueTraits<JavaScriptCode>
{
	static constexpr const char* DESCRIPTION = "JavaScript code";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static JavaScriptCode load(const ElementView& element);
};


template <>
struct ValueTraits<MinKey>
{
	static constexpr const char* DESCRIPTION = "a MinKey";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static MinKey load(const ElementView&) noexcept;

	static constexpr ElementType TYPE = ElementType::MIN_KEY;
	static constexpr std::size_t FIXED_SIZE = 0;

	[[nodiscard]] static std::size_t size(const MinKey&) noexcept;
	static char* store(char* target, const MinKey&) noexcept;
};


template <>
struct ValueTraits<MaxKey>
{
	static constexpr const char* DESCRIPTION = "a MaxKey";

	[[nodiscard]] static bool matches(const ElementView& element) noexcept;
	[[nodiscard]] static MaxKey load(const ElementView&) noexcept;

	static constexpr ElementType TYPE = ElementType::MAX_KEY;
	static constexpr std::size_t FIXED_SIZE = 0;

	[[nodiscard]] static std::size_t size(const MaxKey&) noexcept;
	static char* store(char* target, const MaxKey&) noexcept;
};


template <>
struct ValueTraits<std::nullptr_t>
{
	static constexpr ElementType TYPE = ElementType::NULL_VALUE;
	static constexpr std::size_t FIXED_SIZE = 0;

	[[nodiscard]] static std::size_t size(const std::nullptr_t&) noexcept;
	static char* store(char* target, const std::nullptr_t&) noexcept;
};


template <>
struct ValueTraits<EncodedTimestamp>
{
	static constexpr ElementType TYPE = ElementType::TIMESTAMP;
	static constexpr std::size_t FIXED_SIZE = INT64_SIZE;

	[[nodiscard]] static std::size_t size(const EncodedTimestamp&) noexcept;
	static char* store(char* target, const EncodedTimestamp& value) noexcept;
};


template <>
struct ValueTraits<BinaryValue>
{
	static constexpr ElementType TYPE = ElementType::BINARY;

	[[nodiscard]] static std::size_t size(const BinaryValue& value);
	static char* store(char* target, const BinaryValue& value) noexcept;
};


template <>
struct ValueTraits<RegularExpressionValue>
{
	static constexpr ElementType TYPE = ElementType::REGEX;

	[[nodiscard]] static std::size_t size(const RegularExpressionValue& value);
	static char* store(char* target, const RegularExpressionValue& value) noexcept;

private:
	static constexpr std::size_t INSERTION_SORT_LIMIT = 16;
};


template <>
struct ValueTraits<JavaScriptCodeValue>
{
	static constexpr ElementType TYPE = ElementType::JAVASCRIPT;

	[[nodiscard]] static std::size_t size(const JavaScriptCodeValue& value);
	static char* store(char* target, const JavaScriptCodeValue& value) noexcept;
};


} // namespace Impl


//
// inlines
//
inline ElementView::ElementView(ElementType type, std::string_view name, std::span<const char> value) noexcept:
	_type(type),
	_name(name),
	_value(value)
{
	// Inline, as it runs for every element that a DocumentView reads.
}


inline ElementType ElementView::type() const noexcept
{
	return _type;
}


inline std::string_view ElementView::name() const noexcept
{
	return _name;
}


inline std::span<const char> ElementView::value() const noexcept
{
	return _value;
}


template <typename T>
bool ElementView::isType() const noexcept
{
	static_assert(Impl::HAS_VALUE_TRAITS<T>, "isType<T>() requires a type T that ElementView::extract<T>() supports");
	return Impl::ValueTraits<T>::matches(*this);
}


template <typename T>
T ElementView::extract() const
{
	static_assert(Impl::HAS_VALUE_TRAITS<T>, "extract<T>() requires a type T that ElementView::extract<T>() supports");
	using Traits = Impl::ValueTraits<T>;
	if (!Traits::matches(*this))
		Impl::throwBadCast(*this, Traits::DESCRIPTION);
	return Traits::load(*this);
}


template <typename T>
T ElementView::convert() const
{
	static_assert(std::is_arithmetic_v<T> || std::is_same_v<T, Poco::Timestamp> || std::is_same_v<T, Poco::DateTime> ||
		std::is_same_v<T, std::string>,
		"convert<T>() requires an arithmetic type, Poco::Timestamp, Poco::DateTime or std::string");
	if constexpr (std::is_same_v<T, Poco::DateTime>)
	{
		return Poco::DateTime(extract<Poco::Timestamp>());
	}
	else if constexpr (std::is_same_v<T, bool> || !std::is_arithmetic_v<T>)
	{
		return extract<T>();
	}
	else
	{
		switch (_type)
		{
		case ElementType::INT32:
			return convertNumber<T>(Impl::loadInt32(_value.data()));
		case ElementType::INT64:
			return convertNumber<T>(Impl::loadInt64(_value.data()));
		case ElementType::DOUBLE:
			return convertNumber<T>(Impl::loadDouble(_value.data()));
		default:
			Impl::throwBadCast(*this, "a number");
		}
	}
}


template <typename T, typename F>
T ElementView::convertNumber(F value) const
{
	if constexpr (std::is_floating_point_v<F> && std::is_integral_v<T>)
	{
		// lowest() and 2^digits are exact in F; max() is not for a 64-bit T, where it rounds up to 2^digits,
		// which value < UPPER excludes. The negated comparison rejects NaN.
		constexpr F LOWER = static_cast<F>(std::numeric_limits<T>::lowest());
		constexpr F MAX = static_cast<F>(std::numeric_limits<T>::max());
		constexpr F UPPER = static_cast<F>(std::uintmax_t{1} << (std::numeric_limits<T>::digits - 1)) * 2;
		if (!(value >= LOWER && value <= MAX && value < UPPER))
			Impl::throwOutOfRange(*this, value);
	}
	else if constexpr (std::is_floating_point_v<F>)
	{
		if constexpr (std::numeric_limits<T>::max() < std::numeric_limits<F>::max())
		{
			if (value < std::numeric_limits<T>::lowest() || value > std::numeric_limits<T>::max())
				Impl::throwOutOfRange(*this, value);
		}
	}
	else if constexpr (std::is_integral_v<T>)
	{
		// Unary plus promotes character types, which std::cmp_less() does not accept.
		if (std::cmp_less(value, +std::numeric_limits<T>::lowest()) || std::cmp_greater(value, +std::numeric_limits<T>::max()))
			Impl::throwOutOfRange(*this, Poco::Int64{value});
	}
	else if constexpr (std::numeric_limits<F>::digits > std::numeric_limits<T>::digits)
	{
		using Magnitude = std::make_unsigned_t<F>;
		// Unsigned arithmetic, so that the magnitude of the lowest value does not overflow.
		const Magnitude magnitude = value < 0 ? Magnitude{0} - static_cast<Magnitude>(value) : static_cast<Magnitude>(value);
		if (static_cast<int>(std::bit_width(magnitude)) - std::countr_zero(magnitude) > std::numeric_limits<T>::digits)
			Impl::throwPrecisionLost(*this, Poco::Int64{value});
	}
	return static_cast<T>(value);
}


inline unsigned char ElementView::binarySubtype() const
{
	checkType(ElementType::BINARY, Impl::ValueTraits<std::span<const unsigned char>>::DESCRIPTION);
	return static_cast<unsigned char>(_value[Impl::INT32_SIZE]);
}


inline std::string_view ElementView::regexPattern() const
{
	checkType(ElementType::REGEX, Impl::ValueTraits<RegularExpression>::DESCRIPTION);
	return {_value.data()};
}


inline std::string_view ElementView::regexOptions() const
{
	const std::string_view pattern = regexPattern();
	return {_value.data() + pattern.size() + 1};
}


inline void ElementView::checkType(ElementType expected, const char* description) const
{
	if (_type != expected)
		Impl::throwBadCast(*this, description);
}


inline ElementIterator::ElementIterator(const char* data, std::size_t size, std::size_t offset):
	_data(data),
	_size(size),
	_offset(offset),
	_next(offset)
{
	// Inline and with a body of its own instead of ++*this, as it runs for every traversal of a document.
	if (_offset < _size - 1)
		_valueOffset = static_cast<std::size_t>(DocumentView::readElement(_data, _size, _next).value().data() - _data);
}


inline ElementIterator::ElementIterator(const char* data, std::size_t size) noexcept:
	_data(data),
	_size(size),
	_offset(size - 1),
	_next(size - 1)
{
}


inline ElementView ElementIterator::operator * () const noexcept
{
	return DocumentView::elementAt(_data, _offset, _valueOffset, _next);
}


inline ElementIterator& ElementIterator::operator ++ ()
{
	std::size_t next = _next;
	if (next < _size - 1)
		_valueOffset = static_cast<std::size_t>(DocumentView::readElement(_data, _size, next).value().data() - _data);
	_offset = _next;
	_next = next;
	return *this;
}


inline ElementIterator ElementIterator::operator ++ (int)
{
	ElementIterator previous(*this);
	++*this;
	return previous;
}


inline bool ElementIterator::operator == (const ElementIterator& other) const noexcept
{
	return _data == other._data && _offset == other._offset;
}


inline DocumentView::DocumentView(const char* data, std::size_t available):
	_data(data),
	_size(0)
{
	// Inline, as it runs for every nested document that is read.
	if (available < MIN_DOCUMENT_SIZE)
		throwTooShort(available);
	const Poco::Int32 size = Impl::loadInt32(data);
	if (std::cmp_less(size, MIN_DOCUMENT_SIZE) || std::cmp_greater(size, available))
		throwInvalidSize(size, available);
	_size = static_cast<std::size_t>(size);
	if (_data[_size - 1] != '\0')
		throwNotTerminated(_size);
}


inline DocumentView::DocumentView(std::span<const char> bytes):
	DocumentView(bytes.data(), bytes.size())
{
}


inline const char* DocumentView::data() const noexcept
{
	return _data;
}


inline std::size_t DocumentView::size() const noexcept
{
	return _size;
}


inline std::span<const char> DocumentView::bytes() const noexcept
{
	return {_data, _size};
}


inline bool DocumentView::empty() const noexcept
{
	return _size == MIN_DOCUMENT_SIZE;
}


inline std::size_t DocumentView::count() const
{
	std::size_t result = 0;
	forEach([&result](const ElementView&) { ++result; });
	return result;
}


inline bool DocumentView::exists(std::string_view name) const
{
	return find(name).has_value();
}


inline std::optional<ElementView> DocumentView::find(std::string_view name) const
{
	std::size_t offset = FIRST_ELEMENT;
	while (offset < _size - 1)
	{
		const std::size_t start = offset;
		if (readElement(_data, _size, offset).name() == name)
		{
			// Rebuilt from offsets rather than copied from readElement().
			return elementAt(_data, start, start + name.size() + 2, offset);
		}
	}
	return std::nullopt;
}


template <typename T>
T DocumentView::get(std::string_view name) const
{
	const std::optional<ElementView> element = find(name);
	if (!element.has_value())
		Impl::throwNotFound(name);
	return element->extract<T>();
}


template <typename T>
T DocumentView::get(std::string_view name, const T& def) const
{
	const std::optional<ElementView> element = find(name);
	if (element.has_value() && element->isType<T>())
		return element->extract<T>();
	return def;
}


template <typename T>
bool DocumentView::isType(std::string_view name) const
{
	const std::optional<ElementView> element = find(name);
	return element.has_value() && element->isType<T>();
}


template <typename F>
void DocumentView::forEach(F&& visit) const
{
	static_assert(std::is_invocable_v<F&, const ElementView&>, "forEach() requires a function that takes a const ElementView&");
	using Result = std::invoke_result_t<F&, const ElementView&>;
	static_assert(std::is_void_v<Result> || std::is_same_v<Result, bool>, "forEach() requires a function that returns void or bool");
	// A copy, so that a visitor that assigns to this view does not change the traversal.
	const DocumentView document(*this);
	std::size_t offset = FIRST_ELEMENT;
	while (offset < document._size - 1)
	{
		const ElementView element = readElement(document._data, document._size, offset);
		if constexpr (std::is_same_v<Result, bool>)
		{
			if (!visit(element))
				return;
		}
		else
		{
			visit(element);
		}
	}
}


template <IsDocumentHandler H>
void DocumentView::parse(H& handler) const
{
	parseLevel(handler, 0);
}


inline DocumentView::ConstIterator DocumentView::begin() const
{
	return ConstIterator(_data, _size, FIRST_ELEMENT);
}


inline DocumentView::ConstIterator DocumentView::end() const noexcept
{
	return ConstIterator(_data, _size);
}


inline bool DocumentView::operator == (const DocumentView& other) const noexcept
{
	return std::ranges::equal(bytes(), other.bytes());
}


inline ElementView DocumentView::readElement(const char* data, std::size_t size, std::size_t& offset)
{
	// The terminator of the document is not part of the element list.
	const std::size_t end = size - 1;
	if (data[offset] == '\0')
		throwEndBeforeSize(size);
	const char* pName = data + offset + 1;
	const auto* pNameEnd = static_cast<const char*>(std::memchr(pName, '\0', end - offset - 1));
	if (pNameEnd == nullptr)
		throwNameNotTerminated();
	const auto type = static_cast<ElementType>(static_cast<unsigned char>(data[offset]));
	const std::string_view name(pName, static_cast<std::size_t>(pNameEnd - pName));
	const std::size_t valueOffset = static_cast<std::size_t>(pNameEnd - data) + 1;
	const std::size_t valueBytes = valueSize(type, name, data + valueOffset, end - valueOffset);
	offset = valueOffset + valueBytes;
	return ElementView(type, name, std::span<const char>(data + valueOffset, valueBytes));
}


inline ElementView DocumentView::elementAt(const char* data, std::size_t offset, std::size_t valueOffset, std::size_t end) noexcept
{
	const auto type = static_cast<ElementType>(static_cast<unsigned char>(data[offset]));
	const std::string_view name(data + offset + 1, valueOffset - offset - 2);
	return ElementView(type, name, std::span<const char>(data + valueOffset, end - valueOffset));
}


inline std::size_t DocumentView::valueSize(ElementType type, std::string_view name, const char* value, std::size_t left)
{
	switch (type)
	{
	case ElementType::DOUBLE:
	case ElementType::DATE_TIME:
	case ElementType::TIMESTAMP:
	case ElementType::INT64:
		return need(name, Impl::INT64_SIZE, left);
	case ElementType::INT32:
		return need(name, Impl::INT32_SIZE, left);
	case ElementType::BOOLEAN:
		return need(name, Impl::BOOLEAN_SIZE, left);
	case ElementType::OBJECT_ID:
		return need(name, ObjectId::SIZE, left);
	case ElementType::DECIMAL128:
		return need(name, Impl::DECIMAL128_SIZE, left);
	case ElementType::NULL_VALUE:
	case ElementType::MIN_KEY:
	case ElementType::MAX_KEY:
		return 0;
	case ElementType::STRING:
	case ElementType::JAVASCRIPT:
		return terminatedSize(name, value, left, Impl::INT32_SIZE, static_cast<Poco::Int32>(MIN_STRING_SIZE));
	case ElementType::DOCUMENT:
	case ElementType::ARRAY:
		return terminatedSize(name, value, left, 0, static_cast<Poco::Int32>(MIN_DOCUMENT_SIZE));
	case ElementType::BINARY:
		return binarySize(name, value, left);
	case ElementType::REGEX:
		{
			const std::size_t pattern = cstringSize(name, value, left);
			return pattern + cstringSize(name, value + pattern, left - pattern);
		}
	default:
		throwUnsupportedType(name, type);
	}
}


inline std::size_t DocumentView::need(std::string_view name, std::size_t size, std::size_t left)
{
	if (size > left)
		throwExceeds(name, size, left);
	return size;
}


inline std::size_t DocumentView::lengthSize(
	std::string_view name,
	const char* value,
	std::size_t left,
	std::size_t prefix,
	Poco::Int32 minimum)
{
	need(name, Impl::INT32_SIZE, left);
	const Poco::Int32 length = Impl::loadInt32(value);
	if (length < minimum)
		throwInvalidLength(name, length);
	return need(name, prefix + static_cast<std::size_t>(length), left);
}


inline std::size_t DocumentView::terminatedSize(
	std::string_view name,
	const char* value,
	std::size_t left,
	std::size_t prefix,
	Poco::Int32 minimum)
{
	const std::size_t size = lengthSize(name, value, left, prefix, minimum);
	if (value[size - 1] != '\0')
		throwValueNotTerminated(name);
	return size;
}


inline std::size_t DocumentView::cstringSize(std::string_view name, const char* value, std::size_t left)
{
	const auto* pTerminator = static_cast<const char*>(std::memchr(value, '\0', left));
	if (pTerminator == nullptr)
		throwValueNotTerminated(name);
	return static_cast<std::size_t>(pTerminator - value) + 1;
}


inline std::size_t DocumentView::binarySize(std::string_view name, const char* value, std::size_t left)
{
	const std::size_t size = lengthSize(name, value, left, Impl::BINARY_OVERHEAD, 0);
	if (static_cast<unsigned char>(value[Impl::INT32_SIZE]) == Binary::SUBTYPE_BINARY_OLD)
	{
		const std::size_t length = size - Impl::BINARY_OVERHEAD;
		if (length < Impl::INT32_SIZE)
			throwInvalidLength(name, static_cast<Poco::Int32>(length));
		const Poco::Int32 innerLength = Impl::loadInt32(value + Impl::BINARY_OVERHEAD);
		if (std::cmp_not_equal(innerLength, length - Impl::INT32_SIZE))
			throwInvalidLength(name, innerLength);
	}
	return size;
}


template <IsDocumentHandler H>
void DocumentView::parseLevel(H& handler, int depth) const
{
	forEach([&handler, depth](const ElementView& element) { dispatch(handler, element, depth); });
}


template <IsDocumentHandler H>
void DocumentView::dispatch(H& handler, const ElementView& element, int depth)
{
	const std::string_view name = element.name();
	switch (element.type())
	{
	case ElementType::DOUBLE:
		handler.onDouble(name, element.extract<double>());
		break;
	case ElementType::STRING:
		handler.onString(name, element.extract<std::string_view>());
		break;
	case ElementType::DOCUMENT:
		{
			const int level = Impl::nestedDepth(depth);
			const DocumentView document = element.extract<DocumentView>();
			auto&& child = handler.beginDocument(name, document);
			document.parseLevel(child, level);
			handler.endDocument(name, child);
		}
		break;
	case ElementType::ARRAY:
		{
			const int level = Impl::nestedDepth(depth);
			const ArrayView array = element.extract<ArrayView>();
			auto&& child = handler.beginArray(name, array);
			array.document().parseLevel(child, level);
			handler.endArray(name, child);
		}
		break;
	case ElementType::BINARY:
		handler.onBinary(name, element.extract<std::span<const unsigned char>>(), element.binarySubtype());
		break;
	case ElementType::BOOLEAN:
		handler.onBool(name, element.extract<bool>());
		break;
	case ElementType::DATE_TIME:
		handler.onDateTime(name, Impl::loadInt64(element.value().data()));
		break;
	case ElementType::NULL_VALUE:
		handler.onNull(name);
		break;
	case ElementType::INT32:
		handler.onInt32(name, element.extract<Poco::Int32>());
		break;
	case ElementType::INT64:
		handler.onInt64(name, element.extract<Poco::Int64>());
		break;
	default:
		// readElement() has rejected the types that ElementType does not list.
		handler.onOther(element);
		break;
	}
}


inline ArrayView::ArrayView(const DocumentView& array) noexcept:
	_document(array)
{
	// Inline, as it runs for every array that is read.
}


inline DocumentView ArrayView::document() const noexcept
{
	return _document;
}


inline std::size_t ArrayView::count() const
{
	return _document.count();
}


inline bool ArrayView::empty() const noexcept
{
	return _document.empty();
}


inline std::optional<ElementView> ArrayView::find(std::size_t position) const
{
	std::size_t index = 0;
	for (const ElementView element: _document)
	{
		if (index == position)
			return element;
		++index;
	}
	return std::nullopt;
}


template <typename T>
T ArrayView::get(std::size_t position) const
{
	const std::optional<ElementView> element = find(position);
	if (!element.has_value())
		throwNotFound(position);
	return element->extract<T>();
}


template <typename T>
T ArrayView::get(std::size_t position, const T& def) const
{
	const std::optional<ElementView> element = find(position);
	if (element.has_value() && element->isType<T>())
		return element->extract<T>();
	return def;
}


template <typename T>
bool ArrayView::isType(std::size_t position) const
{
	const std::optional<ElementView> element = find(position);
	return element.has_value() && element->isType<T>();
}


template <typename F>
void ArrayView::forEach(F&& visit) const
{
	_document.forEach(std::forward<F>(visit));
}


inline ArrayView::ConstIterator ArrayView::begin() const
{
	return _document.begin();
}


inline ArrayView::ConstIterator ArrayView::end() const noexcept
{
	return _document.end();
}


inline bool ArrayView::operator == (const ArrayView& other) const noexcept
{
	return _document == other._document;
}


inline Impl::BinaryValue::BinaryValue(std::span<const unsigned char> binaryData, unsigned char binarySubtype) noexcept:
	data(binaryData),
	subtype(binarySubtype),
	length((binarySubtype == Binary::SUBTYPE_BINARY_OLD ? INT32_SIZE : 0) + binaryData.size())
{
	// Inline, as it runs for every binary value written. The length computed here keeps
	// size() and store() small enough to be inlined into the appends.
}


static_assert(std::forward_iterator<ElementIterator>, "ElementIterator must be a forward iterator");
static_assert(std::ranges::forward_range<DocumentView>, "DocumentView must be a forward range");
static_assert(std::ranges::forward_range<ArrayView>, "ArrayView must be a forward range");


namespace Impl {


inline int nestedDepth(int depth)
{
	if (depth >= MAX_DEPTH)
		throwTooDeep();
	return depth + 1;
}


inline bool ValueTraits<double>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::DOUBLE;
}


inline double ValueTraits<double>::load(const ElementView& element) noexcept
{
	return loadDouble(element.value().data());
}


inline std::size_t ValueTraits<double>::size(const double&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<double>::store(char* target, const double& value) noexcept
{
	return storeDouble(target, value);
}


inline bool ValueTraits<Poco::Int32>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::INT32;
}


inline Poco::Int32 ValueTraits<Poco::Int32>::load(const ElementView& element) noexcept
{
	return loadInt32(element.value().data());
}


inline std::size_t ValueTraits<Poco::Int32>::size(const Poco::Int32&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<Poco::Int32>::store(char* target, const Poco::Int32& value) noexcept
{
	return storeLittleEndian(target, value);
}


inline bool ValueTraits<Poco::Int64>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::INT64;
}


inline Poco::Int64 ValueTraits<Poco::Int64>::load(const ElementView& element) noexcept
{
	return loadInt64(element.value().data());
}


inline std::size_t ValueTraits<Poco::Int64>::size(const Poco::Int64&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<Poco::Int64>::store(char* target, const Poco::Int64& value) noexcept
{
	return storeLittleEndian(target, value);
}


inline bool ValueTraits<bool>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::BOOLEAN;
}


inline bool ValueTraits<bool>::load(const ElementView& element) noexcept
{
	return element.value()[0] != '\0';
}


inline std::size_t ValueTraits<bool>::size(const bool&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<bool>::store(char* target, const bool& value) noexcept
{
	*target++ = value ? '\1' : '\0';
	return target;
}


inline bool ValueTraits<std::string_view>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::STRING;
}


inline std::string_view ValueTraits<std::string_view>::load(const ElementView& element) noexcept
{
	const std::span<const char> value = element.value();
	return {value.data() + INT32_SIZE, value.size() - STRING_OVERHEAD};
}


inline std::size_t ValueTraits<std::string_view>::size(const std::string_view& value)
{
	// The length field counts the terminator.
	if (value.size() >= MAX_SIZE)
		throwTooLarge(value.size());
	return STRING_OVERHEAD + value.size();
}


inline char* ValueTraits<std::string_view>::store(char* target, const std::string_view& value) noexcept
{
	target = storeLittleEndian(target, static_cast<Poco::Int32>(value.size() + 1));
	target = storeBytes(target, value.data(), value.size());
	*target++ = '\0';
	return target;
}


inline bool ValueTraits<std::string>::matches(const ElementView& element) noexcept
{
	return ValueTraits<std::string_view>::matches(element);
}


inline std::string ValueTraits<std::string>::load(const ElementView& element)
{
	return std::string(ValueTraits<std::string_view>::load(element));
}


inline bool ValueTraits<Poco::Timestamp>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::DATE_TIME;
}


inline Poco::Timestamp ValueTraits<Poco::Timestamp>::load(const ElementView& element) noexcept
{
	return timestampFromMilliseconds(loadInt64(element.value().data()));
}


inline std::size_t ValueTraits<Poco::Timestamp>::size(const Poco::Timestamp&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<Poco::Timestamp>::store(char* target, const Poco::Timestamp& value) noexcept
{
	return storeLittleEndian(target, millisecondsFromTimestamp(value));
}


inline bool ValueTraits<ObjectId>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::OBJECT_ID;
}


inline ObjectId ValueTraits<ObjectId>::load(const ElementView& element) noexcept
{
	return ObjectId(std::span<const unsigned char, ObjectId::SIZE>(reinterpret_cast<const unsigned char*>(element.value().data()), ObjectId::SIZE));
}


inline std::size_t ValueTraits<ObjectId>::size(const ObjectId&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<ObjectId>::store(char* target, const ObjectId& value) noexcept
{
	return storeBytes(target, value.bytes().data(), ObjectId::SIZE);
}


inline bool ValueTraits<Decimal128>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::DECIMAL128;
}


inline Decimal128 ValueTraits<Decimal128>::load(const ElementView& element)
{
	const char* pValue = element.value().data();
	return Decimal128(loadUInt64(pValue), loadUInt64(pValue + INT64_SIZE));
}


inline std::size_t ValueTraits<Decimal128>::size(const Decimal128&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<Decimal128>::store(char* target, const Decimal128& value) noexcept
{
	target = storeLittleEndian(target, value.low());
	return storeLittleEndian(target, value.high());
}


inline bool ValueTraits<BSONTimestamp>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::TIMESTAMP;
}


inline BSONTimestamp ValueTraits<BSONTimestamp>::load(const ElementView& element) noexcept
{
	return decodeTimestamp(loadUInt64(element.value().data()));
}


inline bool ValueTraits<std::span<const unsigned char>>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::BINARY;
}


inline std::span<const unsigned char> ValueTraits<std::span<const unsigned char>>::load(const ElementView& element) noexcept
{
	const std::span<const char> value = element.value();
	const std::size_t offset = static_cast<unsigned char>(value[INT32_SIZE]) == Binary::SUBTYPE_BINARY_OLD
		? BINARY_OVERHEAD + INT32_SIZE
		: BINARY_OVERHEAD;
	return {reinterpret_cast<const unsigned char*>(value.data() + offset), value.size() - offset};
}


inline bool ValueTraits<Binary>::matches(const ElementView& element) noexcept
{
	return ValueTraits<std::span<const unsigned char>>::matches(element);
}


inline Binary ValueTraits<Binary>::load(const ElementView& element)
{
	const std::span<const unsigned char> data = ValueTraits<std::span<const unsigned char>>::load(element);
	return Binary(data.data(), static_cast<Poco::Int32>(data.size()), static_cast<unsigned char>(element.value()[INT32_SIZE]));
}


inline bool ValueTraits<Poco::UUID>::matches(const ElementView& element) noexcept
{
	const std::span<const char> value = element.value();
	return element.type() == ElementType::BINARY &&
		static_cast<unsigned char>(value[INT32_SIZE]) == Binary::SUBTYPE_UUID &&
		value.size() == BINARY_OVERHEAD + UUID_SIZE;
}


inline Poco::UUID ValueTraits<Poco::UUID>::load(const ElementView& element)
{
	Poco::UUID uuid;
	uuid.copyFrom(element.value().data() + BINARY_OVERHEAD);
	return uuid;
}


inline std::size_t ValueTraits<Poco::UUID>::size(const Poco::UUID&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<Poco::UUID>::store(char* target, const Poco::UUID& value)
{
	// Not noexcept: UUID::copyTo() is not declared so, although it only copies.
	target = storeLittleEndian(target, static_cast<Poco::Int32>(UUID_SIZE));
	*target++ = static_cast<char>(Binary::SUBTYPE_UUID);
	value.copyTo(target);
	return target + UUID_SIZE;
}


inline bool ValueTraits<DocumentView>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::DOCUMENT || element.type() == ElementType::ARRAY;
}


inline DocumentView ValueTraits<DocumentView>::load(const ElementView& element)
{
	return DocumentView(element.value());
}


inline std::size_t ValueTraits<DocumentView>::size(const DocumentView& value) noexcept
{
	return value.size();
}


inline char* ValueTraits<DocumentView>::store(char* target, const DocumentView& value) noexcept
{
	return storeBytes(target, value.data(), value.size());
}


inline bool ValueTraits<ArrayView>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::ARRAY;
}


inline ArrayView ValueTraits<ArrayView>::load(const ElementView& element)
{
	return ArrayView(DocumentView(element.value()));
}


inline std::size_t ValueTraits<ArrayView>::size(const ArrayView& value) noexcept
{
	return value.document().size();
}


inline char* ValueTraits<ArrayView>::store(char* target, const ArrayView& value) noexcept
{
	return storeBytes(target, value.document().data(), value.document().size());
}


inline bool ValueTraits<RegularExpression>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::REGEX;
}


inline RegularExpression ValueTraits<RegularExpression>::load(const ElementView& element)
{
	return RegularExpression(std::string(element.regexPattern()), std::string(element.regexOptions()));
}


inline bool ValueTraits<JavaScriptCode>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::JAVASCRIPT;
}


inline JavaScriptCode ValueTraits<JavaScriptCode>::load(const ElementView& element)
{
	const std::span<const char> value = element.value();
	JavaScriptCode code;
	code.setCode(std::string(value.data() + INT32_SIZE, value.size() - STRING_OVERHEAD));
	return code;
}


inline bool ValueTraits<MinKey>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::MIN_KEY;
}


inline MinKey ValueTraits<MinKey>::load(const ElementView&) noexcept
{
	return {};
}


inline std::size_t ValueTraits<MinKey>::size(const MinKey&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<MinKey>::store(char* target, const MinKey&) noexcept
{
	return target;
}


inline bool ValueTraits<MaxKey>::matches(const ElementView& element) noexcept
{
	return element.type() == ElementType::MAX_KEY;
}


inline MaxKey ValueTraits<MaxKey>::load(const ElementView&) noexcept
{
	return {};
}


inline std::size_t ValueTraits<MaxKey>::size(const MaxKey&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<MaxKey>::store(char* target, const MaxKey&) noexcept
{
	return target;
}


inline std::size_t ValueTraits<std::nullptr_t>::size(const std::nullptr_t&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<std::nullptr_t>::store(char* target, const std::nullptr_t&) noexcept
{
	return target;
}


inline std::size_t ValueTraits<EncodedTimestamp>::size(const EncodedTimestamp&) noexcept
{
	return FIXED_SIZE;
}


inline char* ValueTraits<EncodedTimestamp>::store(char* target, const EncodedTimestamp& value) noexcept
{
	return storeLittleEndian(target, value.value);
}


inline std::size_t ValueTraits<BinaryValue>::size(const BinaryValue& value)
{
	if (value.length > MAX_SIZE)
		throwTooLarge(value.length);
	return BINARY_OVERHEAD + value.length;
}


inline char* ValueTraits<BinaryValue>::store(char* target, const BinaryValue& value) noexcept
{
	target = storeLittleEndian(target, static_cast<Poco::Int32>(value.length));
	*target++ = static_cast<char>(value.subtype);
	if (value.subtype == Binary::SUBTYPE_BINARY_OLD)
		target = storeLittleEndian(target, static_cast<Poco::Int32>(value.data.size()));
	return storeBytes(target, value.data.data(), value.data.size());
}


inline std::size_t ValueTraits<RegularExpressionValue>::size(const RegularExpressionValue& value)
{
	if (value.pattern.find('\0') != std::string_view::npos || value.options.find('\0') != std::string_view::npos)
		throwNullCharacterInRegex();
	return value.pattern.size() + 1 + value.options.size() + 1;
}


inline char* ValueTraits<RegularExpressionValue>::store(char* target, const RegularExpressionValue& value) noexcept
{
	target = storeBytes(target, value.pattern.data(), value.pattern.size());
	*target++ = '\0';
	char* const pOptions = target;
	target = storeBytes(target, value.options.data(), value.options.size());
	// Sorted as unsigned bytes, so that the order does not depend on the signedness of char.
	// An insertion sort for the usual few options, as std::ranges::sort is not inlined.
	const auto unsignedByte = [](char option) { return static_cast<unsigned char>(option); };
	if (value.options.size() > INSERTION_SORT_LIMIT)
		std::ranges::sort(pOptions, target, {}, unsignedByte);
	else
	{
		for (char* pNext = pOptions + 1; pNext < target; ++pNext)
		{
			const char option = *pNext;
			char* pHole = pNext;
			for (; pHole > pOptions && unsignedByte(pHole[-1]) > unsignedByte(option); --pHole)
				*pHole = pHole[-1];
			*pHole = option;
		}
	}
	*target++ = '\0';
	return target;
}


inline std::size_t ValueTraits<JavaScriptCodeValue>::size(const JavaScriptCodeValue& value)
{
	return ValueTraits<std::string_view>::size(value.code);
}


inline char* ValueTraits<JavaScriptCodeValue>::store(char* target, const JavaScriptCodeValue& value) noexcept
{
	return ValueTraits<std::string_view>::store(target, value.code);
}


} // namespace Impl


} // namespace Poco::BSON


// The iterators refer to the bytes of the document, not to the view.
template <>
inline constexpr bool std::ranges::enable_borrowed_range<Poco::BSON::DocumentView> = true;
template <>
inline constexpr bool std::ranges::enable_borrowed_range<Poco::BSON::ArrayView> = true;


// Not a sized range: DocumentView::size() is the number of bytes, where std::ranges expects
// the number of elements.
template <>
inline constexpr bool std::ranges::disable_sized_range<Poco::BSON::DocumentView> = true;


#endif // BSON_DocumentView_INCLUDED
