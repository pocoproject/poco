//
// ObjectId.h
//
// Library: BSON
// Package: BSON
// Module:  ObjectId
//
// Definition of the ObjectId class.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_ObjectId_INCLUDED
#define BSON_ObjectId_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/SharedPtr.h"
#include "Poco/Timestamp.h"
#include <cstddef>
#include <span>
#include <string>


namespace Poco::BSON {


class PocoBSON_API ObjectId
	/// ObjectId is a 12-byte BSON type, constructed using:
	///
	///   - a 4-byte timestamp, in seconds since the Unix epoch, big-endian,
	///   - a 5-byte random value, unique to the machine and the process, and
	///   - a 3-byte counter, starting with a random value.
	///
	/// In MongoDB, documents stored in a collection require a unique _id field that acts
	/// as a primary key. Because ObjectIds are small, most likely unique, and fast to generate,
	/// MongoDB uses ObjectIds as the default value for the _id field if the _id field is not
	/// specified; i.e., the mongod adds the _id field and generates a unique ObjectId to assign
	/// as its value.
{
public:
	using Ptr = SharedPtr<ObjectId>;

	static constexpr std::size_t SIZE = 12;
		/// The size of an ObjectId in bytes.

	ObjectId() = delete;

	explicit ObjectId(const std::string& id);
		/// Creates an ObjectId from a string.
		///
		/// The string must contain a hexadecimal representation
		/// of an object ID. This means a string of 24 characters.

	explicit ObjectId(std::span<const unsigned char, SIZE> bytes) noexcept;
		/// Creates an ObjectId from its 12 bytes, in the order of the BSON wire format.

	ObjectId(const ObjectId& copy) noexcept;
		/// Creates an ObjectId by copying another one.

	ObjectId(ObjectId&& other) noexcept;
		/// Creates an ObjectId by moving another one.

	ObjectId& operator=(const ObjectId& copy) noexcept;
		/// Assigns another ObjectId.

	ObjectId& operator=(ObjectId&& other) noexcept;
		/// Move-assigns another ObjectId.

	virtual ~ObjectId();
		/// Destroys the ObjectId.

	[[nodiscard]] Timestamp timestamp() const noexcept;
		/// Returns the timestamp which is stored in the first four bytes of the id,
		/// as unsigned seconds since the Unix epoch.

	[[nodiscard]] std::string toString(const std::string& fmt = "%02x") const;
		/// Returns the id in string format. The fmt parameter
		/// specifies the formatting used for individual members
		/// of the ID char array.

	[[nodiscard]] std::span<const unsigned char, SIZE> bytes() const noexcept;
		/// Returns the 12 bytes of the id, in the order of the BSON wire format.

	[[nodiscard]] bool operator == (const ObjectId& other) const noexcept = default;
		/// Returns true if both ids have the same bytes.

private:
	unsigned char _id[SIZE];
};


//
// inlines
//
inline Timestamp ObjectId::timestamp() const noexcept
{
	const Poco::UInt32 seconds =
		(static_cast<Poco::UInt32>(_id[0]) << 24) |
		(static_cast<Poco::UInt32>(_id[1]) << 16) |
		(static_cast<Poco::UInt32>(_id[2]) <<  8) |
		 static_cast<Poco::UInt32>(_id[3]);
	// Not Timestamp::fromEpochTime(): the seconds are unsigned 32-bit,
	// which std::time_t cannot hold where it is a signed 32-bit type.
	return Timestamp(static_cast<Timestamp::TimeVal>(seconds) * Timestamp::resolution());
}


inline std::span<const unsigned char, ObjectId::SIZE> ObjectId::bytes() const noexcept
{
	return std::span<const unsigned char, SIZE>(_id);
}


} // namespace Poco::BSON


//
// VarHolderImpl<ObjectId>
//


namespace Poco::Dynamic {


template <typename T>
class VarHolderImpl;


template <>
class VarHolderImpl<Poco::BSON::ObjectId>;
	// Defined in Poco/BSON/VarHolder.h. Without this declaration, code that puts a ObjectId
	// into a Var without including that header would compile the generic holder of
	// Foundation: the program would contain two different classes VarHolderImpl<ObjectId>,
	// and the linker would pick one of their convert() functions. With it, such code
	// fails to compile with an incomplete type.


} // namespace Poco::Dynamic


#endif // BSON_ObjectId_INCLUDED
