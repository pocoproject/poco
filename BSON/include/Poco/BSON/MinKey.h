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


#endif // BSON_MinKey_INCLUDED
