//
// DynamicValue.h
//
// Library: BSON
// Package: BSON
// Module:  DynamicValue
//
// Definition of the Converter of Dynamic::Var and of decode() into the Dynamic structs.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_DynamicValue_INCLUDED
#define BSON_DynamicValue_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/Value.h"
#include "Poco/BSON/VarHolder.h"
#include "Poco/Dynamic/Struct.h"
#include "Poco/Dynamic/Var.h"


namespace Poco::BSON {


class DocumentView;


template <>
struct Converter<Dynamic::Var>
	/// Writes a Var as the value it holds; see the BSON Literals guide (Dynamic Values).
	/// Throws Poco::BadCastException if the Var holds a type that the builder does not write.
{
	static PocoBSON_API void write(ValueWriter& writer, const Dynamic::Var& value);
};


PocoBSON_API void decode(const DocumentView& document, DynamicStruct& target);
	/// Adds the elements of document to target; a member of the same name gets the new value.
	/// The values are copies: target does not refer to the bytes of document.
	/// Throws Poco::DataFormatException and Poco::NotImplementedException as DocumentView::parse()
	/// does; target then keeps the members added before the element that failed.

PocoBSON_API void decode(const DocumentView& document, OrderedDynamicStruct& target);
	/// Like decode(const DocumentView&, DynamicStruct&); new members follow in the order of the document.


} // namespace Poco::BSON


#endif // BSON_DynamicValue_INCLUDED
