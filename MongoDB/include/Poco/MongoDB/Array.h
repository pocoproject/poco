//
// Array.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  Array
//
// Definition of the Array class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_Array_INCLUDED
#define MongoDB_Array_INCLUDED


#include "Poco/NumberFormatter.h"
#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Document.h"
#include <memory>
#include <optional>
#include <utility>


namespace Poco::MongoDB {


class MongoDB_API Array: public Document
	/// This class represents a BSON Array.
{
public:
	using Ptr = SharedPtr<Array>;

	Array();
		/// Creates an empty Array.

	Array(const Array& other) = default;
	Array(Array&& other) noexcept = default;
		/// As the Document constructors.

	~Array() override = default;
		/// Destroys the Array.

	Array& operator = (const Array& other) = default;
	Array& operator = (Array&& other) noexcept = default;
		/// As the Document operators.

	// Document template functions available for backward compatibility
	using Document::add;
	using Document::get;
	using Document::getInteger;

	template<typename T>
	Document& add(T value)
		/// Creates an element with the name from the current pos and value and
		/// adds it to the array document.
		///
		/// The active document is returned to allow chaining of the add methods.
	{
		return Document::add<T>(Poco::NumberFormatter::format(size()), value);
	}

	Document& add(const char* value)
		/// Creates an element with a name from the current pos and value and
		/// adds it to the array document.
		///
		/// The active document is returned to allow chaining of the add methods.
	{
		return Document::add(Poco::NumberFormatter::format(size()), value);
	}

	template<typename T>
	T get(std::size_t pos) const;
		/// Returns the element at the given index and tries to convert
		/// it to the template type. If the element is not found, a
		/// Poco::NotFoundException will be thrown. If the element cannot be
		/// converted a BadCastException will be thrown.

	template<typename T>
	T get(std::size_t pos, const T& deflt) const;
		/// Returns the element at the given index and tries to convert
		/// it to the template type. If the element is not found, or
		/// has the wrong type, the deflt argument will be returned.

	[[nodiscard]] Element::Ptr get(std::size_t pos) const;
		/// Returns the element at the given index.
		/// An empty element will be returned if the element is not found.

	[[nodiscard]] Int64 getInteger(std::size_t pos) const;
		/// Returns the element at the given index as an integer. Useful when MongoDB
		/// returns Int32, Int64 or double for a number. When the element is not found,
		/// a Poco::NotFoundException will be thrown. If the element is not a number,
		/// a Poco::BadCastException will be thrown.

	template<typename T>
	[[nodiscard]] bool isType(std::size_t pos) const;
		/// Returns true if the type of the element equals the TypeId of ElementTrait,
		/// otherwise false.

	[[nodiscard]] std::string toString(int indent = 0) const override;
		/// Returns the Array as JSON text for logs, which is valid if the names and strings
		/// in it are valid UTF-8, as Document::toString() does. It is not Extended JSON.
		///
		/// Throws DataFormatException for a malformed nested document read from BSON.

private:
	Array(std::shared_ptr<const Poco::Buffer<char>> buffer, Poco::UInt32 offset, int depthBound);
		/// Creates an array read from BSON, as the Document constructor with these arguments.

	friend class Document;
	friend void BSONReader::read<Array::Ptr>(Array::Ptr& to);
};


//
// inlines
//
template<typename T>
T Array::get(std::size_t pos) const
{
	const std::string name = Poco::NumberFormatter::format(pos);
	if (isEncoded())
		return encodedValue<T>(encodedElement(pos, name), name);
	return Document::get<T>(name);
}


template<typename T>
T Array::get(std::size_t pos, const T& deflt) const
{
	const std::string name = Poco::NumberFormatter::format(pos);
	if (isEncoded())
		return encodedValueOr<T>(encodedElement(pos, name), name, deflt);
	return Document::get<T>(name, deflt);
}


template<typename T>
bool Array::isType(std::size_t pos) const
{
	const std::string name = Poco::NumberFormatter::format(pos);
	if (isEncoded())
		return hasType<T>(encodedElement(pos, name));
	return Document::isType<T>(name);
}


// BSON Embedded Array
// spec: document
template<>
struct ElementTraits<Array::Ptr>
{
	enum { TypeId = 0x04 };

	static std::string toString(const Array::Ptr& value, int indent = 0)
	{
		return value.isNull() ? "null" : value->toString(indent);
	}

	static void append(BSON::Writer& writer, const std::string& name, const Array::Ptr& value, int depth)
	{
		Document::writeNested(writer, name, value.get(), depth + 1, true);
	}
};


template<>
inline void BSONReader::read<Array::Ptr>(Array::Ptr& to)
{
	to->read(_reader);
}


template<>
inline void BSONWriter::write<Array::Ptr>(const Array::Ptr& from)
{
	from->write(_writer);
}


} // namespace Poco::MongoDB


#endif // MongoDB_Array_INCLUDED
