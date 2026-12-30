//
// JSONCopy.h
//
// Library: AI/MCP
// Package: Core
// Module:  JSONCopy
//
// Deep copies of JSON values, for objects that leave the library on more
// than one thread. Not installed.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_JSONCopy_INCLUDED
#define AIMCP_JSONCopy_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Object.h"
#include "Poco/Dynamic/Var.h"


namespace Poco::AI::MCP {


[[nodiscard]] Poco::JSON::Object::Ptr copyObject(const Poco::JSON::Object& object);
	/// Copies an object in the order of its names: insertion order when
	/// the object keeps it. Objects and arrays in it are copied as well.

[[nodiscard]] Poco::JSON::Array::Ptr copyArray(const Poco::JSON::Array& array);
	/// Copies an array. Objects and arrays in it are copied as well.

[[nodiscard]] Poco::Dynamic::Var copyValue(const Poco::Dynamic::Var& value);
	/// Copies a JSON value; objects and arrays recursively.


} // namespace Poco::AI::MCP


#endif // AIMCP_JSONCopy_INCLUDED
