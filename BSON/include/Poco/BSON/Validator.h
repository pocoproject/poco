//
// Validator.h
//
// Library: BSON
// Package: BSON
// Module:  Validator
//
// Definition of the validate() function and the ValidateOptions struct.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_Validator_INCLUDED
#define BSON_Validator_INCLUDED


#include "Poco/BSON/BSON.h"


namespace Poco::BSON {


class DocumentView;


struct ValidateOptions
	/// What validate() accepts besides a well-formed document.
{
	bool allowEmptyNames = true;  /// names of length 0
	bool allowDollarNames = true; /// names that start with '$' (query operators need them)
	bool allowDotNames = true;    /// names that contain '.'
};


PocoBSON_API void validate(const DocumentView& document, const ValidateOptions& options = {});
	/// Checks the whole document at once: every element of every nested document
	/// and array as DocumentView reads it, nesting up to MAX_DEPTH levels as
	/// DocumentView::parse() accepts it, boolean values of 0 or 1, array elements
	/// named "0", "1", ... in order, and element names as the options allow.
	///
	/// Malformed bytes throw a Poco::DataFormatException, and a deprecated or unknown
	/// element type throws a Poco::NotImplementedException, as DocumentView does; in a
	/// nested document, the message of DocumentView is prefixed with the path of that
	/// document, for example "BSON element a.b: BSON element x is not terminated".
	/// Any other violation throws a Poco::DataFormatException whose message names
	/// the element by its path, for example "BSON element a.b.$x: name starts with '$'".
	///
	/// validate() keeps no state between calls; concurrent calls are safe.


} // namespace Poco::BSON


#endif // BSON_Validator_INCLUDED
