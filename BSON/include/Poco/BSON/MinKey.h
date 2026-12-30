//
// MinKey.h
//
// Library: BSON
// Package: BSON
// Module:  MinKey
//
// Definition of the MinKey sentinel type.
//
// Copyright (c) 2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_MinKey_INCLUDED
#define BSON_MinKey_INCLUDED


#include "Poco/BSON/BSON.h"


namespace Poco::BSON {


struct MinKey
	/// Sentinel BSON value (TypeId 0xFF) that compares lower than any other
	/// BSON value. Used by the server for shard-key chunk lower bounds, for
	/// open-ended index range queries, and in the output of administrative
	/// commands such as $indexStats. Has no payload.
{
};


} // namespace Poco::BSON


//
// VarHolderImpl<MinKey>
//


namespace Poco::Dynamic {


template <typename T>
class VarHolderImpl;


template <>
class VarHolderImpl<Poco::BSON::MinKey>;
	// Defined in Poco/BSON/VarHolder.h. Without this declaration, code that puts a MinKey
	// into a Var without including that header would compile the generic holder of
	// Foundation: the program would contain two different classes VarHolderImpl<MinKey>,
	// and the linker would pick one of their convert() functions. With it, such code
	// fails to compile with an incomplete type.


} // namespace Poco::Dynamic


#endif // BSON_MinKey_INCLUDED
