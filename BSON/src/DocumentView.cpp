//
// DocumentView.cpp
//
// Library: BSON
// Package: BSON
// Module:  DocumentView
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/DocumentView.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include <string>
#include <utility>


namespace Poco::BSON {


void DocumentView::throwTooShort(std::size_t available)
{
	throw Poco::DataFormatException("BSON document needs at least " + std::to_string(MIN_DOCUMENT_SIZE) +
		" bytes, " + std::to_string(available) + " are available");
}


void DocumentView::throwInvalidSize(Poco::Int32 size, std::size_t available)
{
	if (std::cmp_less(size, MIN_DOCUMENT_SIZE))
		throw Poco::DataFormatException("BSON document has an invalid size: " + std::to_string(size));
	throw Poco::DataFormatException("BSON document size " + std::to_string(size) +
		" exceeds the " + std::to_string(available) + " bytes available");
}


void DocumentView::throwNotTerminated(std::size_t size)
{
	throw Poco::DataFormatException("BSON document is not terminated at its declared size " + std::to_string(size));
}


void DocumentView::throwEndBeforeSize(std::size_t size)
{
	throw Poco::DataFormatException("BSON document ends before its declared size " + std::to_string(size));
}


void DocumentView::throwNameNotTerminated()
{
	throw Poco::DataFormatException("BSON element name is not terminated within its document");
}


void DocumentView::throwExceeds(std::string_view name, std::size_t size, std::size_t left)
{
	throw Poco::DataFormatException("BSON element " + std::string(name) + " needs " + std::to_string(size) +
		" bytes, " + std::to_string(left) + " are left in its document");
}


void DocumentView::throwInvalidLength(std::string_view name, Poco::Int32 length)
{
	throw Poco::DataFormatException("BSON element " + std::string(name) + " has an invalid length: " + std::to_string(length));
}


void DocumentView::throwValueNotTerminated(std::string_view name)
{
	throw Poco::DataFormatException("BSON element " + std::string(name) + " is not terminated");
}


void DocumentView::throwUnsupportedType(std::string_view name, ElementType type)
{
	throw Poco::NotImplementedException("BSON element " + std::string(name) + " has the unsupported type 0x" +
		Poco::NumberFormatter::formatHex(static_cast<unsigned>(type), 2));
}


void ArrayView::throwNotFound(std::size_t position)
{
	throw Poco::NotFoundException("BSON array has no element at position " + std::to_string(position));
}


void Impl::throwBadCast(const ElementView& element, const char* description)
{
	throw Poco::BadCastException("BSON element " + std::string(element.name()) + " of type 0x" +
		Poco::NumberFormatter::formatHex(static_cast<unsigned>(element.type()), 2) + " is not " + description);
}


void Impl::throwOutOfRange(const ElementView& element, Poco::Int64 value)
{
	throw Poco::RangeException("BSON element " + std::string(element.name()) + " value " + std::to_string(value) +
		" is outside the range of the requested type");
}


void Impl::throwOutOfRange(const ElementView& element, double value)
{
	throw Poco::RangeException("BSON element " + std::string(element.name()) + " value " + Poco::NumberFormatter::format(value) +
		" is outside the range of the requested type");
}


void Impl::throwPrecisionLost(const ElementView& element, Poco::Int64 value)
{
	throw Poco::RangeException("BSON element " + std::string(element.name()) + " value " + std::to_string(value) +
		" would lose precision in the requested floating-point type");
}


void Impl::throwTooDeep()
{
	throw Poco::DataFormatException("BSON document nesting exceeds " + std::to_string(MAX_DEPTH) + " levels");
}


void Impl::throwNotFound(std::string_view name)
{
	throw Poco::NotFoundException("BSON document has no element " + std::string(name));
}


} // namespace Poco::BSON
