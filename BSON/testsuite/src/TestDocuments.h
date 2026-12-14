//
// TestDocuments.h
//
// Documents that several test classes of the BSON test suite use.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TestDocuments_INCLUDED
#define TestDocuments_INCLUDED


#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/Writer.h"
#include <string>


void appendEveryType(Poco::BSON::Writer& writer, Poco::BSON::ArrayIndex* pIndex);
	/// Appends an element of every type that ElementType lists, except DOCUMENT and
	/// ARRAY. The elements are named after their type ("double", "string", ...), or,
	/// if pIndex is not nullptr, with the names of pIndex, which advances for each.

std::string nested(int levels, Poco::BSON::ElementType type);
	/// Returns a document with levels documents or arrays, as type states, nested in
	/// each other. Each is named "a" in a document and "0" in an array.


#endif // TestDocuments_INCLUDED
