//
// TextConverter.cpp
//
// Library: Foundation
// Package: Text
// Module:  TextConverter
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/TextConverter.h"
#include "Poco/TextEncoding.h"
#include "TextConversion.h"
#include <functional>


namespace Poco {


TextConverter::TextConverter(const TextEncoding& inEncoding, const TextEncoding& outEncoding, int defaultChar):
	_inEncoding(inEncoding),
	_outEncoding(outEncoding),
	_defaultChar(defaultChar)
{
}


std::size_t TextConverter::convert(
	std::string_view source,
	std::string& destination,
	Transform trans) const
{
	// An append can reallocate the storage of destination, so a source
	// that lies in it is converted from a copy.
	const std::less<> less;
	const char* storage = destination.data();
	if (!less(source.data(), storage) && less(source.data(), storage + destination.capacity()))
	{
		const std::string copy(source);
		return convert(copy.data(), copy.size(), destination, trans);
	}
	return convert(source.data(), source.size(), destination, trans);
}


std::size_t TextConverter::convert(
	const void* source,
	std::size_t length,
	std::string& destination,
	Transform trans) const
{
	if (length == 0) return 0;
	poco_check_ptr (source);

	std::size_t errors = 0;
	const unsigned char* it  = static_cast<const unsigned char*>(source);
	const unsigned char* end = static_cast<const unsigned char*>(source) + length;
	unsigned char buffer[TextEncoding::MAX_SEQUENCE_LENGTH];

	while (it < end)
	{
		const DecodedSequence sequence = decodeSequence(_inEncoding, it, end - it);
		it += advanceLength(_inEncoding, it, sequence);
		int uc = sequence.character;
		if (uc < 0)
		{
			uc = _defaultChar;
			++errors;
		}

		if (trans != NO_TRANSFORM) uc = trans(uc);
		const int n = encodeCharacter(_outEncoding, uc, _defaultChar, buffer);
		destination.append(reinterpret_cast<const char*>(buffer), n);
	}
	return errors;
}


} // namespace Poco
