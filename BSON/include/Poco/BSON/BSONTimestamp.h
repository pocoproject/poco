//
// BSONTimestamp.h
//
// Library: BSON
// Package: BSON
// Module:  BSONTimestamp
//
// Definition of the BSONTimestamp struct.
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_BSONTimestamp_INCLUDED
#define BSON_BSONTimestamp_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/Timestamp.h"


namespace Poco::BSON {


struct BSONTimestamp
	/// The BSON timestamp type (TypeId 0x11): seconds since the epoch
	/// and an increment that orders events within the same second.
	/// A default BSONTimestamp has the current time and the increment 0.
{
	Poco::Timestamp ts;
	Poco::UInt32 inc = 0;
};


} // namespace Poco::BSON


//
// VarHolderImpl<BSONTimestamp>
//


namespace Poco::Dynamic {


template <typename T>
class VarHolderImpl;


template <>
class VarHolderImpl<Poco::BSON::BSONTimestamp>;
	// Defined in Poco/BSON/VarHolder.h. Without this declaration, code that puts a BSONTimestamp
	// into a Var without including that header would compile the generic holder of
	// Foundation: the program would contain two different classes VarHolderImpl<BSONTimestamp>,
	// and the linker would pick one of their convert() functions. With it, such code
	// fails to compile with an incomplete type.


} // namespace Poco::Dynamic


#endif // BSON_BSONTimestamp_INCLUDED
