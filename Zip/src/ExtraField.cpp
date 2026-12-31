//
// ExtraField.cpp
//
// Library: Zip
// Package: Zip
// Module:  ExtraField
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ExtraField.h"
#include "Poco/Zip/ZipCommon.h"
#include "Poco/Zip/ZipUtil.h"


namespace Poco::Zip::Impl {


std::string replaceZip64ExtraField(std::string_view extraField, std::string_view zip64Field)
{
	constexpr Poco::UInt32 TAG_POS = 0;
	constexpr Poco::UInt32 SIZE_POS = 2;

	// Bytes after the last complete field are kept as they are.
	std::string result;
	result.reserve(extraField.size() + zip64Field.size());
	bool hasZip64Field = false;
	std::string_view::size_type fieldPos = 0;
	while (extraField.size() - fieldPos >= ZipCommon::EXTRA_FIELD_HEADER_SIZE)
	{
		const char* pField = extraField.data() + fieldPos;
		const std::string_view::size_type fieldSize =
			static_cast<std::string_view::size_type>(ZipCommon::EXTRA_FIELD_HEADER_SIZE) + ZipUtil::get16BitValue(pField, SIZE_POS);
		if (fieldSize > extraField.size() - fieldPos) break;
		if (ZipUtil::get16BitValue(pField, TAG_POS) != ZipCommon::ZIP64_EXTRA_ID)
		{
			result.append(pField, fieldSize);
		}
		else if (!zip64Field.empty() && !hasZip64Field)
		{
			result.append(zip64Field);
			hasZip64Field = true;
		}
		fieldPos += fieldSize;
	}
	if (!zip64Field.empty() && !hasZip64Field) result.append(zip64Field);
	result.append(extraField.substr(fieldPos));
	return result;
}


} // namespace Poco::Zip::Impl
