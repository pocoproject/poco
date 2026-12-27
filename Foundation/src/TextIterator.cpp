//
// TextIterator.cpp
//
// Library: Foundation
// Package: Text
// Module:  TextIterator
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/TextIterator.h"
#include "Poco/TextEncoding.h"
#include "TextConversion.h"
#include <algorithm>


namespace Poco {


TextIterator::TextIterator():
	_pEncoding(nullptr)
{
}


TextIterator::TextIterator(const std::string& str, const TextEncoding& encoding):
	_pEncoding(&encoding),
	_it(str.begin()),
	_end(str.end())
{
}


TextIterator::TextIterator(const std::string::const_iterator& begin, const std::string::const_iterator& end, const TextEncoding& encoding):
	_pEncoding(&encoding),
	_it(begin),
	_end(end)
{
}


TextIterator::TextIterator(const std::string& str):
	_pEncoding(nullptr),
	_it(str.end()),
	_end(str.end())
{
}


TextIterator::TextIterator(const std::string::const_iterator& end):
	_pEncoding(nullptr),
	_it(end),
	_end(end)
{
}


TextIterator::TextIterator(const TextIterator& it) = default;


TextIterator& TextIterator::operator = (const TextIterator& it)
{
	if (&it != this)
	{
		_pEncoding = it._pEncoding;
		_it        = it._it;
		_end       = it._end;
	}
	return *this;
}


void TextIterator::swap(TextIterator& it) noexcept
{
	std::swap(_pEncoding, it._pEncoding);
	std::swap(_it, it._it);
	std::swap(_end, it._end);
}


int TextIterator::operator * () const
{
	poco_check_ptr (_pEncoding);
	poco_assert (_it != _end);

	const auto* bytes = reinterpret_cast<const unsigned char*>(&*_it);
	const DecodedSequence sequence = decodeSequence(*_pEncoding, bytes, _end - _it);
	return std::max(sequence.character, TextEncoding::MALFORMED_SEQUENCE);
}


TextIterator& TextIterator::operator ++ ()
{
	poco_check_ptr (_pEncoding);
	poco_assert (_it != _end);

	const auto* bytes = reinterpret_cast<const unsigned char*>(&*_it);
	_it += advanceLength(*_pEncoding, bytes, decodeSequence(*_pEncoding, bytes, _end - _it));
	return *this;
}


TextIterator TextIterator::operator ++ (int)
{
	TextIterator prev(*this);
	operator ++ ();
	return prev;
}


} // namespace Poco
