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
		int n = _inEncoding.queryConvert(it, 1);
		int uc;
		int read = 1;

		while (-1 > n && -n > read && (end - it) >= -n)
		{
			read = -n;
			n = _inEncoding.queryConvert(it, read);
		}

		if (-1 > n && (end - it) < -n)
		{
			it = end;
		}
		else
		{
			it += read;
		}

		if (-1 >= n)
		{
			uc = _defaultChar;
			++errors;
		}
		else
		{
			uc = n;
		}

		if (trans != NO_TRANSFORM) uc = trans(uc);
		n = _outEncoding.convert(uc, buffer, sizeof(buffer));
		if (n == 0) n = _outEncoding.convert(_defaultChar, buffer, sizeof(buffer));
		poco_assert (static_cast<std::size_t>(n) <= sizeof(buffer));
		destination.append(reinterpret_cast<const char*>(buffer), n);
	}
	return errors;
}


} // namespace Poco
