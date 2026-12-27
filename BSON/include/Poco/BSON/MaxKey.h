//
// MaxKey.h
//
// Library: BSON
// Package: BSON
// Module:  MaxKey
//
// Definition of the MaxKey sentinel type.
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_MaxKey_INCLUDED
#define BSON_MaxKey_INCLUDED


#include "Poco/BSON/BSON.h"


namespace Poco::BSON {


struct MaxKey
	/// Sentinel BSON value (TypeId 0x7F) that compares higher than any other
	/// BSON value. Used by the server for shard-key chunk upper bounds, for
	/// open-ended index range queries, and in the output of administrative
	/// commands such as $indexStats. Has no payload.
{
};


} // namespace Poco::BSON


//
// VarHolderImpl<MaxKey>
//


namespace Poco::Dynamic {


template <typename T>
class VarHolderImpl;


template <>
class VarHolderImpl<Poco::BSON::MaxKey>;
	// Defined in Poco/BSON/VarHolder.h. Without this declaration, code that puts a MaxKey
	// into a Var without including that header would compile the generic holder of
	// Foundation: the program would contain two different classes VarHolderImpl<MaxKey>,
	// and the linker would pick one of their convert() functions. With it, such code
	// fails to compile with an incomplete type.


} // namespace Poco::Dynamic


#endif // BSON_MaxKey_INCLUDED
