//
// Binary.h
//
// Library: MongoDB
// Package: MongoDB
// Module:  Binary
//
// Definition of the Binary class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MongoDB_Binary_INCLUDED
#define MongoDB_Binary_INCLUDED


#include "Poco/MongoDB/MongoDB.h"
#include "Poco/MongoDB/Element.h"
#include "Poco/Buffer.h"
#include "Poco/UUID.h"


namespace Poco::MongoDB {


class MongoDB_API Binary
	/// Implements BSON Binary.
	///
	/// A Binary stores its data in a Poco::Buffer<unsigned char>.
{
public:
	using Ptr = SharedPtr<Binary>;

	/// BSON Binary subtypes
	enum Subtype
	{
		SUBTYPE_GENERIC      = 0x00,  /// Generic binary data
		SUBTYPE_FUNCTION     = 0x01,  /// Function
		SUBTYPE_BINARY_OLD   = 0x02,  /// Binary (Old)
		SUBTYPE_UUID_OLD     = 0x03,  /// UUID (Old)
		SUBTYPE_UUID         = 0x04,  /// UUID
		SUBTYPE_MD5          = 0x05,  /// MD5
		SUBTYPE_ENCRYPTED    = 0x06,  /// Encrypted BSON value
		SUBTYPE_USER_DEFINED = 0x80   /// User defined (start of range)
	};

	enum class UUIDRepresentation
		/// Byte order of a UUID in a Binary, as defined by the
		/// MongoDB driver specification for UUID representations.
	{
		STANDARD,      /// Subtype 0x04, RFC 4122 byte order.
		PYTHON_LEGACY, /// Subtype 0x03, RFC 4122 byte order.
		JAVA_LEGACY,   /// Subtype 0x03, bytes 0-7 and bytes 8-15 each reversed.
		CSHARP_LEGACY  /// Subtype 0x03, bytes 0-3, 4-5 and 6-7 each reversed, bytes 8-15 unchanged.
	};

	Binary();
		/// Creates an empty Binary with subtype 0.

	Binary(Poco::Int32 size, unsigned char subtype);
		/// Creates a Binary with a buffer of the given size and the given subtype.

	Binary(const UUID& uuid);
		/// Creates a Binary containing an UUID.

	Binary(const UUID& uuid, UUIDRepresentation representation);
		/// Creates a Binary containing an UUID in the given representation:
		/// subtype 0x04 for STANDARD, subtype 0x03 for the legacy representations.

	Binary(const char* data, unsigned char subtype = 0);
		/// Creates a Binary with the contents of the given C-string and the given subtype.

	Binary(const std::string& data, unsigned char subtype = 0);
		/// Creates a Binary with the contents of the given string and the given subtype.

	Binary(const void* data, Poco::Int32 size, unsigned char subtype);
		/// Creates a Binary with the contents of the given buffer and the given subtype.

	virtual ~Binary();
		/// Destroys the Binary.

	const Buffer<unsigned char>& buffer() const;
		/// Returns a reference to the internal buffer

	Buffer<unsigned char>& buffer();
		/// Returns a reference to the internal buffer

	[[nodiscard]] unsigned char subtype() const;
		/// Returns the subtype.

	void subtype(unsigned char type);
		/// Sets the subtype.

	[[nodiscard]] std::string toString(int indent = 0) const;
		/// Returns the contents of the Binary as a string.
		/// For UUID subtype (SUBTYPE_UUID), returns a formatted UUID string
		/// wrapped in UUID() (e.g., UUID("550e8400-e29b-41d4-a716-446655440000")).
		/// For other subtypes, returns Base64-encoded data.

	[[nodiscard]] std::string toRawString() const;
		/// Returns the raw content of the Binary as a string.

	[[nodiscard]] UUID uuid() const;
		/// Returns the UUID when the binary subtype is 0x04.
		/// Otherwise, throws a Poco::BadCastException.

	[[nodiscard]] UUID uuid(UUIDRepresentation representation) const;
		/// Returns the UUID stored in the given representation.
		/// Throws a Poco::BadCastException if the size is not 16 bytes or
		/// the subtype does not match the representation (0x04 for STANDARD,
		/// 0x03 for the legacy representations).

private:
	Buffer<unsigned char> _buffer;
	unsigned char _subtype;
};


//
// inlines
//
inline unsigned char Binary::subtype() const
{
	return _subtype;
}


inline void Binary::subtype(unsigned char type)
{
	_subtype = type;
}


inline const Buffer<unsigned char>& Binary::buffer() const
{
	return _buffer;
}


inline Buffer<unsigned char>& Binary::buffer()
{
	return _buffer;
}


inline std::string Binary::toRawString() const
{
	return {reinterpret_cast<const char*>(_buffer.begin()), _buffer.size()};
}


// BSON Embedded Document
// spec: binary
template<>
struct ElementTraits<Binary::Ptr>
{
	enum { TypeId = 0x05 };

	static std::string toString(const Binary::Ptr& value, int indent = 0)
	{
		return value.isNull() ? R"("<null>")" : value->toString();
	}
};


inline Binary::Ptr BSONReader::readBinary(Int32& available)
{
	need(5, available, "binary header");
	Int32 size = 0;
	unsigned char subtype = 0;
	_reader >> size >> subtype;
	checkStream();
	available -= 5;
	if (size < 0)
		throw DataFormatException("Invalid BSON binary size: " + std::to_string(size));
	need(size, available, "binary");
	Binary::Ptr binary = new Binary(size, subtype);
	if (size > 0)
	{
		_reader.readRaw(reinterpret_cast<char*>(binary->buffer().begin()), size);
		checkStream();
	}
	available -= size;
	return binary;
}


template<>
inline void BSONReader::read<Binary::Ptr>(Binary::Ptr& to)
{
	Int32 available = MAX_MESSAGE_SIZE_BYTES;
	to = readBinary(available);
}


template<>
inline void BSONWriter::write<Binary::Ptr>(const Binary::Ptr& from)
{
	_writer << static_cast<Poco::Int32>(from->buffer().size());
	_writer << from->subtype();
	_writer.writeRaw(reinterpret_cast<const char*>(from->buffer().begin()), from->buffer().size());
}


} // namespace Poco::MongoDB


#endif // MongoDB_Binary_INCLUDED
