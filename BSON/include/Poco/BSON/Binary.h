//
// Binary.h
//
// Library: BSON
// Package: BSON
// Module:  Binary
//
// Definition of the Binary class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_Binary_INCLUDED
#define BSON_Binary_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/Buffer.h"
#include "Poco/SharedPtr.h"
#include "Poco/UUID.h"
#include <string>


namespace Poco::BSON {


class PocoBSON_API Binary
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

	explicit Binary(const UUID& uuid);
		/// Creates a Binary containing an UUID.

	Binary(const UUID& uuid, UUIDRepresentation representation);
		/// Creates a Binary containing an UUID in the given representation:
		/// subtype 0x04 for STANDARD, subtype 0x03 for the legacy representations.

	explicit Binary(const char* data, unsigned char subtype = 0);
		/// Creates a Binary with the contents of the given C-string and the given subtype.

	explicit Binary(const std::string& data, unsigned char subtype = 0);
		/// Creates a Binary with the contents of the given string and the given subtype.

	Binary(const void* data, Poco::Int32 size, unsigned char subtype);
		/// Creates a Binary with the contents of the given buffer and the given subtype.

	virtual ~Binary();
		/// Destroys the Binary.

	[[nodiscard]] const Buffer<unsigned char>& buffer() const;
		/// Returns a reference to the internal buffer

	Buffer<unsigned char>& buffer();
		/// Returns a reference to the internal buffer

	[[nodiscard]] unsigned char subtype() const;
		/// Returns the subtype.

	void subtype(unsigned char type);
		/// Sets the subtype.

	[[nodiscard]] std::string toString(int indent = 0) const;
		/// Returns the contents of the Binary as a string in double quotes.
		/// For UUID subtype (SUBTYPE_UUID), returns a formatted UUID string
		/// wrapped in UUID() (e.g., "UUID(550e8400-e29b-41d4-a716-446655440000)").
		/// For other subtypes, returns Base64-encoded data without line breaks.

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


} // namespace Poco::BSON


//
// VarHolderImpl<Binary>
//


namespace Poco::Dynamic {


template <typename T>
class VarHolderImpl;


template <>
class VarHolderImpl<Poco::BSON::Binary>;
	// Defined in Poco/BSON/VarHolder.h. Without this declaration, code that puts a Binary
	// into a Var without including that header would compile the generic holder of
	// Foundation: the program would contain two different classes VarHolderImpl<Binary>,
	// and the linker would pick one of their convert() functions. With it, such code
	// fails to compile with an incomplete type.


} // namespace Poco::Dynamic


#endif // BSON_Binary_INCLUDED
