//
// DocumentWrite.cpp
//
// Library: MongoDB
// Package: MongoDB
// Module:  Document
//
// Appending a Document to a BSON::Writer.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/MongoDB/Document.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/Writer.h"
#include "Poco/Exception.h"
#include <string>


namespace Poco::MongoDB {


namespace {


[[noreturn]] void throwNestingTooDeep()
{
	throw InvalidArgumentException("BSON document nesting exceeds " + std::to_string(BSON::MAX_DEPTH) + " levels");
}


[[noreturn]] void throwNoDocument(const std::string& name)
{
	throw InvalidArgumentException("BSON element " + name + " holds no document");
}


} // namespace


void Document::write(BSON::Writer& writer) const
{
	const std::size_t size = writer.size();
	try
	{
		if (writesBytes())
		{
			writer.appendRaw(encodedView().bytes());
		}
		else
		{
			const std::size_t start = writer.beginDocument();
			// No element is null.
			for (const auto& element : _elements)
				element.get()->append(writer, 0);
			writer.endDocument(start);
		}
	}
	catch (...)
	{
		writer.truncate(size);
		throw;
	}
}


void Document::writeNested(BSON::Writer& writer, const std::string& name, const Document* pDocument, int depth, bool isArray)
{
	if (pDocument == nullptr)
		throwNoDocument(name);
	if (depth > BSON::MAX_DEPTH)
		throwNestingTooDeep();

	if (pDocument->writesBytes())
	{
		pDocument->writeEncoded(writer, name, depth, isArray);
		return;
	}

	// The elements are appended here, not in a function of their own, for one stack frame less per level.
	const std::size_t start = isArray ? writer.beginArray(name) : writer.beginDocument(name);
	for (const auto& element : pDocument->_elements)
		element.get()->append(writer, depth);
	writer.endDocument(start);
}


void Document::writeEncoded(BSON::Writer& writer, const std::string& name, int depth, bool isArray) const
{
	const BSON::DocumentView view = encodedView();
	// Measured only when written deeper than it was read.
	if (depth > BSON::MAX_DEPTH - _depthBound && depth + BSON::Impl::documentDepth(view) > BSON::MAX_DEPTH)
		throwNestingTooDeep();
	if (isArray)
		writer.appendArray(name, BSON::ArrayView(view));
	else
		writer.appendDocument(name, view);
}


} // namespace Poco::MongoDB
