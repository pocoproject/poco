//
// ExtraField.h
//
// Library: Zip
// Package: Zip
// Module:  ExtraField
//
// Definition of internal functions for ZIP extra fields.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Zip_ExtraField_INCLUDED
#define Zip_ExtraField_INCLUDED


#include "Poco/Zip/Zip.h"
#include <string>
#include <string_view>


namespace Poco::Zip::Impl {


[[nodiscard]] std::string replaceZip64ExtraField(std::string_view extraField, std::string_view zip64Field);
	/// Returns extraField with its first ZIP64 extra field replaced by zip64Field and any further
	/// ZIP64 extra fields removed. If extraField has no ZIP64 extra field and zip64Field is not
	/// empty, zip64Field is added after the last complete field. If zip64Field is empty, all
	/// ZIP64 extra fields are removed. Bytes after the last complete field are kept as they are.


} // namespace Poco::Zip::Impl


#endif // Zip_ExtraField_INCLUDED
