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


#endif // BSON_MaxKey_INCLUDED
