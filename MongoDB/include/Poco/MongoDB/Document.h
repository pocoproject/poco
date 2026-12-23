//
// Document.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  Document
//
// Definition of the Document class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_Document_INCLUDED
#define MongoDB_Document_INCLUDED


#include "Poco/BSON/DocumentView.h"
#include "Poco/BinaryReader.h"
#include "Poco/BinaryWriter.h"
#include "Poco/Buffer.h"
#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Element.h"
#include <algorithm>
#include <concepts>
#include <cstdlib>
#include <limits>
#include <memory>
#include <optional>
#include <set>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>


namespace Poco::MongoDB {


class Array;
class OpMsgMessage;

/// Comparison functor for Element::Ptr with transparent lookup support (C++14+).
/// Allows lookup by std::string without creating Element.
struct ElementPtrCompare
{
	using is_transparent = void;

	bool operator()(const Element::Ptr& lhs, const Element::Ptr& rhs) const noexcept
	{
		return lhs->name() < rhs->name();
	}

	bool operator()(const Element::Ptr& elem, const std::string& name) const noexcept
	{
		return elem->name() < name;
	}

	bool operator()(const std::string& name, const Element::Ptr& elem) const noexcept
	{
		return name < elem->name();
	}
};

class MongoDB_API ElementFindByName
{
public:
	ElementFindByName(std::string_view name) noexcept:
		_name(name)
	{
	}

	bool operator()(const Element::Ptr& element) const noexcept
	{
		return !element.isNull() && element->name() == _name;
	}

private:
	std::string_view _name;
};


template<typename T>
concept Decodable = std::same_as<T, double> || std::same_as<T, std::string> || std::same_as<T, std::string_view> ||
	std::same_as<T, bool> || std::same_as<T, Int32> || std::same_as<T, Int64> || std::same_as<T, Poco::Timestamp> ||
	std::same_as<T, BSONTimestamp> || std::same_as<T, NullValue> || std::same_as<T, BSON::MinKey> || std::same_as<T, BSON::MaxKey>;
	/// A type, other than a pointer type, that a Document reads from the bytes of an element.


class MongoDB_API Document
	/// Represents a MongoDB (BSON) document.
	///
	/// A document read from BSON keeps its bytes and reads its values from them. It makes
	/// the Element objects of a level at the first call that hands out an Element or changes
	/// the level; an object handed out stays the same for later calls. The bytes are shared
	/// with nested documents, copies and the other documents of the same reply, and are kept
	/// until the document is changed, assigned, destroyed or given its own bytes with ownBytes().
	///
	/// THREAD SAFETY:
	/// This class is NOT thread-safe. Document instances must not be accessed
	/// concurrently from multiple threads without external synchronization.
	/// No member function, const ones included, may be called concurrently on one document.
	/// Documents that share only their bytes may be used in different threads. A copy also
	/// shares the objects that the document handed out before; such documents are not
	/// independent of each other.
	///
	/// Each thread should use its own Document instances.
{
public:
	using Ptr = SharedPtr<Document>;
	using Vector = std::vector<Document::Ptr>;

	Document();
		/// Creates an empty Document.

	Document(const Document& other);
		/// Copies other: a built document shares other's Element objects, a document read
		/// from BSON its bytes and the objects it handed out.

	Document(Document&& other) noexcept;
		/// Takes over other's content; other is left an empty document.

	virtual ~Document();
		/// Destroys the Document.

	Document& operator = (const Document& other);
	Document& operator = (Document&& other) noexcept;
		/// As the constructors.

	Document& addElement(Element::Ptr element);
		/// Adds an element to the document, replacing an element with the same name.
		///
		/// The active document is returned to allow chaining of the add methods.

	template<typename T>
	Document& add(const std::string& name, T value)
		/// Creates an element with the given name and value and
		/// adds it to the document.
		///
		/// The active document is returned to allow chaining of the add methods.
	{
		return addElement(new ConcreteElement<T>(name, value));
	}

	template<typename T>
	typename std::enable_if<!std::is_same<typename std::decay<T>::type, const char*>::value, Document&>::type
	add(std::string&& name, T value)
		/// Creates an element with the given name (moved) and value and
		/// adds it to the document. Move semantics for efficiency.
		/// Disabled for const char* to avoid ambiguity.
		///
		/// The active document is returned to allow chaining of the add methods.
	{
		return addElement(new ConcreteElement<T>(std::move(name), value));
	}

	void reserve(std::size_t size);
		/// Reserves space for elements.

	Document& add(const std::string& name, const char* value)
		/// Creates an element with the given name and value and
		/// adds it to the document.
		///
		/// The active document is returned to allow chaining of the add methods.
	{
		return addElement(new ConcreteElement<std::string>(name, std::string(value)));
	}

	Document& addNewDocument(const std::string& name);
		/// Create a new document and add it to this document.
		/// Unlike the other add methods, this method returns
		/// a reference to the new document.

	Array& addNewArray(const std::string& name);
		/// Create a new array and add it to this document.
		/// Method returns a reference to the new array.

	void clear() noexcept;
		/// Removes all elements from the document.

	void elementNames(std::vector<std::string>& keys) const;
		/// Puts all element names into std::vector.

	[[nodiscard]] bool empty() const noexcept;
		/// Returns true if the document doesn't contain any documents.

	[[nodiscard]] bool exists(const std::string& name) const noexcept;
		/// Returns true if the document has an element with the given name.

	template<typename T>
	T get(const std::string& name) const;
		/// Returns the value of the element with the given name. When the element is not
		/// found, a NotFoundException will be thrown. When the element has another type,
		/// a BadCastException will be thrown.
		///
		/// T may be std::string_view for a string element. The view refers to the storage of the
		/// document and is valid until the document is changed, assigned, destroyed or given its
		/// own bytes; ownBytes() of a document that holds this one, or of a copy of such a
		/// document, ends the view as well.

	template<typename T>
	T get(const std::string& name, const T& def) const;
		/// Returns the value of the element with the given name. When the element is not
		/// found, or has the wrong type, the def argument will be returned.

	[[nodiscard]] Element::Ptr get(const std::string& name) const;
		/// Returns the element with the given name.
		/// A null pointer will be returned when the element is not found.

	[[nodiscard]] Int64 getInteger(const std::string& name) const;
		/// Returns an integer. Useful when MongoDB returns Int32, Int64
		/// or double for a number (count for example). This method will always
		/// return an Int64. When the element is not found, a
		/// Poco::NotFoundException will be thrown; a double that is NaN or
		/// outside the range of Int64 throws Poco::RangeException.

	bool remove(const std::string& name);
		/// Removes an element from the document.

	template<typename T>
	bool isType(const std::string& name) const;
		/// Returns true when the type of the element equals the TypeId of ElementTrait.

	void read(BinaryReader& reader);
		/// Reads a document of at most MAX_MESSAGE_SIZE_BYTES bytes from the reader.
		/// An empty document becomes a document read from BSON; a document with elements
		/// appends the elements read, also those whose names it has.
		///
		/// BSON is little-endian; the reader's byte order is not used, as in write().
		///
		/// Only bounds are checked: every length must fit in the enclosing
		/// document, strings and documents must end where their length says and
		/// the size is limited to MAX_MESSAGE_SIZE_BYTES. Throws DataFormatException
		/// if a check fails or the data ends early, and NotImplementedException for an
		/// unsupported element type; the document is then unchanged. The elements of a
		/// nested document, and the nesting depth, are checked when it is handed out or its
		/// level is made: the call that does it throws these exceptions.

	Int32 read(BinaryReader& reader, Int32 maxSize);
		/// Reads a document of at most maxSize bytes and returns its size.
		///
		/// BSON is little-endian; the reader's byte order is not used, as in write().
		///
		/// The checks are those of read(BinaryReader&).

	[[nodiscard]] std::size_t size() const noexcept;
		/// Returns the number of elements in the document.

	[[nodiscard]] virtual std::string toString(int indent = 0) const;
		/// Returns the document as JSON text for logs, which is valid if the names and
		/// strings of the document are valid UTF-8. It is not Extended JSON: the types of
		/// the elements cannot be restored from it.
		///
		/// Throws DataFormatException for a malformed nested document read from BSON.

	void write(BinaryWriter& writer) const;
		/// Writes a document to the writer.
		///
		/// Throws InvalidArgumentException if the document is nested too deeply,
		/// an element that should hold a document holds none, an element name
		/// contains a null character, or the inner length of a binary of the
		/// subtype SUBTYPE_BINARY_OLD disagrees with its data, RangeException
		/// for a BSONTimestamp outside 1970-2106, and DataFormatException for a malformed
		/// nested document read from BSON.

	void write(BSON::Writer& writer) const;
		/// Appends the document to writer as one BSON document; a document read from BSON that
		/// handed out no objects is appended as its bytes. Throws as write(BinaryWriter&) and
		/// leaves writer unchanged then.

	void ownBytes();
		/// Gives a document read from BSON, and the documents read from BSON in it, their own
		/// copy of their bytes, so that they no longer hold the bytes of the reply they were
		/// read from. The documents in it may share that copy.

protected:

	using LinearContainer = std::vector<Element::Ptr>;

	const LinearContainer& elements() const;
		/// Returns const reference to elements in insertion order for read-only access by derived classes.
		/// A document read from BSON makes its Element objects first.

private:
	[[nodiscard]] const LinearContainer& readableElements(LinearContainer& scratch) const;
		/// Returns the elements in insertion order without changing the document: those of
		/// a document read from BSON are made into scratch.

	[[nodiscard]] bool isEncoded() const noexcept;
		/// Returns true if the document reads its values from its bytes.

	[[nodiscard]] std::optional<BSON::ElementView> encodedElement(std::string_view name) const;
		/// Returns the first element with the given name of a document read from BSON.

	[[nodiscard]] std::optional<BSON::ElementView> encodedElement(std::size_t position, std::string_view name) const;
		/// Returns the element at position of an array read from BSON whose names are its
		/// positions, otherwise the first element with the given name.

	[[nodiscard]] static Int64 integerValue(const std::optional<BSON::ElementView>& element, const std::string& name);
		/// Returns element as getInteger() does; name is used in the exceptions. Throws
		/// NotFoundException if there is no element.

	template<typename T>
	struct IsPointer: std::false_type
		/// True for the Poco::SharedPtr types, whose values Element objects hand out.
	{
	};

	template<typename C, typename RC, typename RP>
	struct IsPointer<Poco::SharedPtr<C, RC, RP>>: std::true_type
	{
	};

	template<typename T>
	[[nodiscard]] static bool hasType(const std::optional<BSON::ElementView>& element) noexcept;
		/// Returns true if there is an element and its type is the TypeId of the Element that holds T.

	template<typename T>
	[[nodiscard]] static T valueOf(const std::optional<BSON::ElementView>& element, const std::string& name);
		/// Returns the value of an element of a document read from BSON, for a T that is not a
		/// pointer type; name is used in the exceptions. Throws NotFoundException if there is
		/// no element and BadCastException if it has another type.

	template<typename T>
	[[nodiscard]] static std::optional<T> valueOf(const BSON::ElementView& element);
		/// Returns the value of an element of a document read from BSON, or no value if it has
		/// another type or T is none of the types that decode() reads.

	template<typename T>
	[[nodiscard]] static T valueOr(const std::optional<BSON::ElementView>& element, const T& def);
		/// Returns the value of an element of a document read from BSON, for a T that is not
		/// a pointer type, or def if there is no element or it has another type.

	template<typename T>
	[[nodiscard]] T handOut(const std::optional<BSON::ElementView>& element, const std::string& name) const;
		/// Returns the pointer value of an element of a document read from BSON; name is used to
		/// look up the element if handedOut() makes the level. Throws as valueOf(), and
		/// DataFormatException for a malformed nested document.

	template<typename T>
	[[nodiscard]] T encodedValue(const std::optional<BSON::ElementView>& element, const std::string& name) const;
		/// Returns the value of an element of a document read from BSON as handOut() or valueOf() does.

	template<typename T>
	[[nodiscard]] T encodedValueOr(const std::optional<BSON::ElementView>& element, const std::string& name, const T& def) const;
		/// Returns the value as encodedValue(), or def if there is no element or it has another type.

	template<typename T>
	[[nodiscard]] static std::optional<T> decode(const BSON::ElementView& element);
		/// Returns the value of element, or no value if element does not have the type of the
		/// matching Element. A std::string_view refers to the bytes of a string.
		/// Document.cpp instantiates it for the types of Decodable.

	template<typename T>
	using StoredType = std::conditional_t<std::is_same_v<T, std::string_view>, std::string, T>;
		/// The value type of the Element that holds a value read as T.

	struct Index
		/// Lookup tables of a document read from BSON, made at the first lookup that needs them.
	{
		std::vector<BSON::ElementView> views;
			/// The elements, by position.

		std::vector<Poco::UInt32> byName;
			/// The positions, sorted by name; equal names keep their order.

		bool canonical = false;
			/// True if every element i is named i.

		std::size_t scans = 0;
			/// The lookups by name made with a scan of views, before byName is made.
	};

	struct HandedOut
		/// An object that a pointer getter handed out from a document read from BSON.
	{
		Poco::UInt32 offset = 0;
			/// The offset of its value from the start of the document.

		Document::Ptr document;
			/// A document or an array.

		Element::Ptr element;
			/// The Element that holds any other pointer value.
	};

	static_assert(BSON::MAX_SIZE <= std::numeric_limits<Poco::UInt32>::max(),
		"the offsets and sizes of a document read from BSON must hold every size BSON states");

	Document(std::shared_ptr<const Poco::Buffer<char>> buffer, Poco::UInt32 offset, int depthBound);
		/// Creates a document read from BSON at offset in buffer, depthBound levels above the
		/// deepest allowed level. Checks its size, its terminator and its elements, and throws
		/// DataFormatException for a negative depthBound.

	[[nodiscard]] BSON::DocumentView encodedView() const;
		/// Returns the bytes of a document read from BSON.

	[[nodiscard]] Element::Ptr makeElement(const BSON::ElementView& element) const;
		/// Returns a new Element for element of a document read from BSON.

	[[nodiscard]] LinearContainer readElements() const;
		/// Returns new Element objects for the elements of a document read from BSON, whose
		/// Element objects are not made yet; the document does not change.

	void buildLevel() const;
		/// Makes the Element objects of a document read from BSON, which is then built.
		/// The objects handed out take their places. If it throws, the document is unchanged.

	[[nodiscard]] bool writesBytes() const;
		/// Returns true if the document is written as its bytes. Makes the level of a document
		/// read from BSON that handed out objects, as they may have been changed.

	void releaseBytes() noexcept;
		/// Releases the bytes of a document read from BSON and the views into them. There must
		/// be no objects handed out: they took their places or were discarded.

	void detachBytes();
		/// Makes the level of a document read from BSON, then releases its bytes. Called before
		/// the elements are changed. If it throws, the document is unchanged.

	void moveToBytes(const std::shared_ptr<const Poco::Buffer<char>>& bytes, Poco::UInt32 start);
		/// Makes a document read from BSON, and the documents that it handed out, read from
		/// bytes, a copy of its bytes from the offset start on.

	[[nodiscard]] const HandedOut* handedOut(const BSON::ElementView& element) const;
		/// Returns the object handed out for element, made at the first call, or null if it
		/// made the level because many objects were taken out of order. The pointer is valid
		/// until the next call or change of this document.

	[[nodiscard]] Document::Ptr makeNested(const BSON::ElementView& element) const;
		/// Returns a new document or array for a document or array element of a document read from BSON.

	[[nodiscard]] static Element::Ptr nestedElement(std::string name, BSON::ElementType type, Document::Ptr document);
		/// Returns a new Element named name that holds document, as an array if type is ARRAY.

	[[nodiscard]] Poco::UInt32 relativeOffset(const BSON::ElementView& element) const noexcept;
		/// Returns the offset of the value of element from the start of the document.

	[[nodiscard]] Index& index() const;
		/// Returns the index of a document read from BSON, made with its views if needed.

	[[nodiscard]] std::optional<BSON::ElementView> findIndexed(std::string_view name) const;
		/// Returns the first element with the given name, through the name index.

	void swap(Document& other) noexcept;

	static void writeNested(BSON::Writer& writer, const std::string& name, const Document* pDocument, int depth, bool isArray);
		/// Appends pDocument as a document or an array element nested depth levels deep.

	void writeEncoded(BSON::Writer& writer, const std::string& name, int depth, bool isArray) const;
		/// Appends the bytes of a document read from BSON as an element nested depth levels deep.

	void rebuildElementSet() const;
		/// Rebuilds _elementSet from _elements when it is out of date.

	mutable LinearContainer _elements;
		/// Vector of elements in insertion order; empty while isEncoded().

	mutable std::set<Element::Ptr, ElementPtrCompare> _elementSet;
		/// Ordered set for O(log n) element lookups by name.
		/// Uses heterogeneous lookup (C++14+) - can search by string without creating Element.
		/// Stores Element::Ptr directly, no string duplication.
		/// Built lazily on first get() call after modifications; addElement()
		/// keeps it current for larger documents.

	mutable bool _elementSetValid = false;
		/// Flag indicating whether _elementSet is in sync with _elements.

	mutable std::shared_ptr<const Poco::Buffer<char>> _buffer;
		/// The bytes of a document read from BSON; null when the document is built without them.

	mutable bool _levelBuilt = false;
		/// True if the Element objects of a document read from BSON are made; _buffer is then
		/// kept for the string views read before, until releaseBytes().

	mutable Poco::UInt32 _offset = 0;
	mutable Poco::UInt32 _size = 0;
		/// The document in _buffer.

	mutable Poco::UInt32 _count = 0;
		/// The number of elements of a document read from BSON.

	mutable int _depthBound = BSON::MAX_DEPTH;
		/// MAX_DEPTH minus the level of the document in the document it was read with.

	mutable std::unique_ptr<Index> _index;
		/// Made at the first lookup that needs it; not copied.

	mutable std::vector<HandedOut> _handedOut;
		/// The objects handed out by a document read from BSON, by the offset of their values;
		/// shared by copies.

	friend class Array;
	friend class OpMsgMessage;
	friend struct ElementTraits<Ptr>;
	friend struct ElementTraits<SharedPtr<Array>>;
};


//
// inlines
//
inline Document& Document::addNewDocument(const std::string& name)
{
	Document::Ptr newDoc = new Document();
	add(name, newDoc);
	return *newDoc;
}


inline bool Document::empty() const noexcept
{
	return size() == 0;
}


inline std::size_t Document::size() const noexcept
{
	return isEncoded() ? _count : _elements.size();
}


inline bool Document::writesBytes() const
{
	if (isEncoded() && !_handedOut.empty())
		buildLevel();
	return isEncoded();
}


inline bool Document::isEncoded() const noexcept
{
	return _buffer != nullptr && !_levelBuilt;
}


template<typename T>
T Document::get(const std::string& name) const
{
	if (isEncoded())
		return encodedValue<T>(encodedElement(name), name);

	const Element::Ptr element = get(name);
	if (element.isNull())
	{
		throw NotFoundException(name);
	}

	if (ElementTraits<StoredType<T>>::TypeId == element->type())
	{
		// TypeId already guarantees the type; dynamic_cast can fail across shared libraries with hidden visibility.
		const auto* concrete = static_cast<const ConcreteElement<StoredType<T>>*>(element.get());
		return concrete->value();
	}

	throw BadCastException("Invalid type mismatch!");
}


template<typename T>
T Document::get(const std::string& name, const T& def) const
{
	if (isEncoded())
		return encodedValueOr<T>(encodedElement(name), name, def);

	Element::Ptr element = get(name);
	if (element.isNull())
	{
		return def;
	}

	if (ElementTraits<StoredType<T>>::TypeId == element->type())
	{
		// See note in get<T>(name) above: TypeId check is the type guard,
		// static_cast avoids hidden-visibility RTTI mismatches across DSOs.
		auto* concrete = static_cast<ConcreteElement<StoredType<T>>*>(element.get());
		return concrete->value();
	}

	return def;
}


template<typename T>
bool Document::isType(const std::string& name) const
{
	if (isEncoded())
		return hasType<T>(encodedElement(name));

	Element::Ptr element = get(name);
	if (element.isNull())
	{
		return false;
	}

	return ElementTraits<StoredType<T>>::TypeId == element->type();
}


template<typename T>
bool Document::hasType(const std::optional<BSON::ElementView>& element) noexcept
{
	return element.has_value() && static_cast<int>(element->type()) == ElementTraits<StoredType<T>>::TypeId;
}


template<typename T>
T Document::valueOf(const std::optional<BSON::ElementView>& element, const std::string& name)
{
	if (!element.has_value())
		throw NotFoundException(name);
	std::optional<T> value = valueOf<T>(*element);
	if (!value.has_value())
		throw BadCastException("Invalid type mismatch!");
	return std::move(*value);
}


template<typename T>
std::optional<T> Document::valueOf(const BSON::ElementView& element)
{
	// Any other T is a type that no element read from BSON has.
	if constexpr (Decodable<T>)
		return decode<T>(element);
	else
		return std::nullopt;
}


template<typename T>
T Document::valueOr(const std::optional<BSON::ElementView>& element, const T& def)
{
	std::optional<T> value = element.has_value() ? valueOf<T>(*element) : std::nullopt;
	return value.has_value() ? std::move(*value) : def;
}


template<typename T>
T Document::handOut(const std::optional<BSON::ElementView>& element, const std::string& name) const
{
	if (!element.has_value())
		throw NotFoundException(name);
	if (!hasType<T>(element))
		throw BadCastException("Invalid type mismatch!");
	const HandedOut* handed = handedOut(*element);
	if (handed == nullptr)
		return get<T>(name);
	if constexpr (std::is_same_v<T, Document::Ptr>)
		return handed->document;
	else if constexpr (std::is_same_v<typename T::Type, Array>)
		return handed->document.template unsafeCast<typename T::Type>();
	else
		return static_cast<const ConcreteElement<T>&>(*handed->element).value();
}


template<typename T>
T Document::encodedValue(const std::optional<BSON::ElementView>& element, const std::string& name) const
{
	if constexpr (IsPointer<T>::value)
		return handOut<T>(element, name);
	else
		return valueOf<T>(element, name);
}


template<typename T>
T Document::encodedValueOr(const std::optional<BSON::ElementView>& element, const std::string& name, const T& def) const
{
	if constexpr (IsPointer<T>::value)
		return hasType<T>(element) ? handOut<T>(element, name) : def;
	else
		return valueOr<T>(element, def);
}


// BSON Embedded Document
// spec: document
template<>
struct ElementTraits<Document::Ptr>
{
	enum { TypeId = 0x03 };

	static std::string toString(const Document::Ptr& value, int indent = 0)
	{
		return value.isNull() ? "null" : value->toString(indent);
	}

	static void append(BSON::Writer& writer, const std::string& name, const Document::Ptr& value, int depth)
	{
		Document::writeNested(writer, name, value.get(), depth + 1, false);
	}
};


template<>
inline void BSONReader::read<Document::Ptr>(Document::Ptr& to)
{
	to->read(_reader);
}


template<>
inline void BSONWriter::write<Document::Ptr>(const Document::Ptr& from)
{
	from->write(_writer);
}


} // namespace Poco::MongoDB


#endif // MongoDB_Document_INCLUDED
