//
// Builder.cpp
//
// Library: BSON
// Package: BSON
// Module:  Builder
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/Builder.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/Value.h"
#include "Poco/Exception.h"
#include "Poco/Types.h"
#include <algorithm>
#include <span>
#include <string>
#include <string_view>


namespace Poco::BSON {


namespace {


class DepthHandler
	// The handler of DocumentView::parse() that records the deepest nesting level.
{
public:
	DepthHandler() = delete;

	DepthHandler(int level, int& deepest) noexcept;
		// Handles the elements of a document at level and records the deepest level in deepest.

	DepthHandler(const DepthHandler&) = default;
	DepthHandler(DepthHandler&&) noexcept = default;
	DepthHandler& operator = (const DepthHandler&) = default;
	DepthHandler& operator = (DepthHandler&&) noexcept = default;

	~DepthHandler() = default;

	void onDouble(std::string_view, double) noexcept;
	void onString(std::string_view, std::string_view) noexcept;
	void onBinary(std::string_view, std::span<const unsigned char>, unsigned char) noexcept;
	void onBool(std::string_view, bool) noexcept;
	void onDateTime(std::string_view, Poco::Int64) noexcept;
	void onNull(std::string_view) noexcept;
	void onInt32(std::string_view, Poco::Int32) noexcept;
	void onInt64(std::string_view, Poco::Int64) noexcept;
	void onOther(const ElementView&) noexcept;
	[[nodiscard]] DepthHandler beginDocument(std::string_view, const DocumentView&) noexcept;
	void endDocument(std::string_view, const DepthHandler&) noexcept;
	[[nodiscard]] DepthHandler beginArray(std::string_view, const ArrayView&) noexcept;
	void endArray(std::string_view, const DepthHandler&) noexcept;
		// The calls that IsDocumentHandler requires.

private:
	[[nodiscard]] DepthHandler nested() const noexcept;

	int _level;
	int* _pDeepest;
};


DepthHandler::DepthHandler(int level, int& deepest) noexcept:
	_level(level),
	_pDeepest(&deepest)
{
}


void DepthHandler::onDouble(std::string_view, double) noexcept
{
}


void DepthHandler::onString(std::string_view, std::string_view) noexcept
{
}


void DepthHandler::onBinary(std::string_view, std::span<const unsigned char>, unsigned char) noexcept
{
}


void DepthHandler::onBool(std::string_view, bool) noexcept
{
}


void DepthHandler::onDateTime(std::string_view, Poco::Int64) noexcept
{
}


void DepthHandler::onNull(std::string_view) noexcept
{
}


void DepthHandler::onInt32(std::string_view, Poco::Int32) noexcept
{
}


void DepthHandler::onInt64(std::string_view, Poco::Int64) noexcept
{
}


void DepthHandler::onOther(const ElementView&) noexcept
{
}


DepthHandler DepthHandler::beginDocument(std::string_view, const DocumentView&) noexcept
{
	return nested();
}


void DepthHandler::endDocument(std::string_view, const DepthHandler&) noexcept
{
}


DepthHandler DepthHandler::beginArray(std::string_view, const ArrayView&) noexcept
{
	return nested();
}


void DepthHandler::endArray(std::string_view, const DepthHandler&) noexcept
{
}


DepthHandler DepthHandler::nested() const noexcept
{
	*_pDeepest = std::max(*_pDeepest, _level + 1);
	return DepthHandler(_level + 1, *_pDeepest);
}


} // namespace


void Impl::throwSubBuilderReentered()
{
	throw Poco::IllegalStateException("BSON sub-document or sub-array is used while it or a value nested in it is being written");
}


void Impl::throwValueWriterUsed()
{
	throw Poco::IllegalStateException("BSON ValueWriter has written its value or is writing it");
}


void Impl::throwNoValueWritten()
{
	throw Poco::IllegalStateException("BSON Converter::write() wrote no value");
}


void Impl::throwNestingTooDeep()
{
	throw Poco::InvalidArgumentException("BSON document nesting exceeds " + std::to_string(MAX_DEPTH) + " levels");
}


void Impl::throwRefersToDocument()
{
	throw Poco::InvalidArgumentException("BSON value refers to the document being written");
}


void Impl::throwViewChanged()
{
	throw Poco::DataFormatException("BSON view is not a complete document: its size field or terminator changed");
}


void Impl::throwNullStringPointer()
{
	throw Poco::InvalidArgumentException("BSON string value is a null pointer");
}


void Impl::throwIntegerOutOfRange(Poco::UInt64 value)
{
	throw Poco::RangeException("BSON integer value " + std::to_string(value) + " exceeds the largest Int64");
}


void Impl::throwTimePointOutOfRange()
{
	throw Poco::RangeException("BSON datetime value is outside the range of Poco::Timestamp");
}


int Impl::documentDepth(const DocumentView& document)
{
	int deepest = 0;
	DepthHandler handler(0, deepest);
	document.parse(handler);
	return deepest;
}


} // namespace Poco::BSON
