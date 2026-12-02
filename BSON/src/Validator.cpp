//
// Validator.cpp
//
// Library: BSON
// Package: BSON
// Module:  Validator
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/Validator.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Format.h"
#include "Poco/Exception.h"
#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <type_traits>


namespace Poco::BSON {


namespace {


class DocumentValidator
	// Checks a document against the options.
{
public:
	DocumentValidator() = delete;
	explicit DocumentValidator(const ValidateOptions& options);
	DocumentValidator(const DocumentValidator&) = delete;
	DocumentValidator(DocumentValidator&&) = delete;
	DocumentValidator& operator = (const DocumentValidator&) = delete;
	DocumentValidator& operator = (DocumentValidator&&) = delete;
	~DocumentValidator() = default;

	void check(const DocumentView& document);
		// Checks the document and all documents nested in it.

private:
	struct Name
		// The name of an element on the current path; trivial, so that _names needs no
		// initialization: an entry is written before it is read.
	{
		const char* pData;
		std::size_t size;
	};
	static_assert(std::is_trivially_default_constructible_v<Name>, "Name must be trivially default constructible");

	void checkDocument(const DocumentView& document, int depth, bool isArray);
		// Checks the elements of a document or array at the nesting level depth.
		// No try/catch per level: on MSVC, a rethrow from a handler nests on the stack
		// of the handlers below it, which overflows at MAX_DEPTH levels.
	void checkName(std::string_view name, int depth);
	void checkValue(const ElementView& element, int depth);
	[[nodiscard]] std::string path(int depth) const;
		// Returns the names of the elements that hold the document at depth, from the outermost one.
	[[noreturn]] void fail(int depth, std::string_view name, const std::string& reason);
		// Throws for the element with the name in the document at depth.

	ValidateOptions _options;
	bool _checkNames;                       // whether any name rule is active; skips checkName() otherwise
	std::array<Name, MAX_DEPTH> _names;     // the names of the elements that hold the document being checked, by depth
	int _depth = 0;                         // the depth of the document being iterated
	bool _failed = false;                   // set by fail(), whose message names the path already
};


DocumentValidator::DocumentValidator(const ValidateOptions& options):
	_options(options),
	_checkNames(!options.allowEmptyNames || !options.allowDollarNames || !options.allowDotNames)
{
}


void DocumentValidator::check(const DocumentView& document)
{
	// An error of DocumentView in a nested document gets the path of that document.
	try
	{
		checkDocument(document, 0, false);
	}
	catch (const Poco::DataFormatException& exc)
	{
		if (_failed || _depth == 0) throw;
		throw Poco::DataFormatException("BSON element " + path(_depth) + ": " + exc.message());
	}
	catch (const Poco::NotImplementedException& exc)
	{
		if (_failed || _depth == 0) throw;
		throw Poco::NotImplementedException("BSON element " + path(_depth) + ": " + exc.message());
	}
}


void DocumentValidator::checkDocument(const DocumentView& document, int depth, bool isArray)
{
	_depth = depth;
	ArrayIndex index;
	document.forEach([this, depth, isArray, &index](const ElementView& element)
	{
		const std::string_view name = element.name();
		if (_checkNames)
			checkName(name, depth);
		if (isArray)
		{
			if (name != index.name())
				fail(depth, name, "array element is not named " + std::string(index.name()));
			index.next();
		}
		checkValue(element, depth);
	});
}


void DocumentValidator::checkName(std::string_view name, int depth)
{
	if (!_options.allowEmptyNames && name.empty())
		fail(depth, name, "name is empty");
	if (!_options.allowDollarNames && name.starts_with('$'))
		fail(depth, name, "name starts with '$'");
	if (!_options.allowDotNames && name.find('.') != std::string_view::npos)
		fail(depth, name, "name contains '.'");
}


void DocumentValidator::checkValue(const ElementView& element, int depth)
{
	switch (element.type())
	{
	case ElementType::BOOLEAN:
		// extract<bool>() takes any byte other than 0 as true; the BSON specification allows only 0 and 1.
		if (static_cast<unsigned char>(element.value()[0]) > 1)
			fail(depth, element.name(), "boolean value is not 0 or 1");
		break;
	case ElementType::DOCUMENT:
	case ElementType::ARRAY:
		if (depth >= MAX_DEPTH)
			fail(depth, element.name(), "nesting exceeds " + std::to_string(MAX_DEPTH) + " levels");
		// Stored only before descending: the elements without a nested document do not store their name.
		_names[static_cast<std::size_t>(depth)] = {.pData = element.name().data(), .size = element.name().size()};
		checkDocument(element.extract<DocumentView>(), depth + 1, element.type() == ElementType::ARRAY);
		_depth = depth;
		break;
	default:
		break;
	}
}


std::string DocumentValidator::path(int depth) const
{
	std::string result;
	const std::size_t end = static_cast<std::size_t>(depth);
	for (std::size_t i = 0; i < end; ++i)
	{
		if (i != 0) result += '.';
		result.append(_names[i].pData, _names[i].size);
	}
	return result;
}


void DocumentValidator::fail(int depth, std::string_view name, const std::string& reason)
{
	_failed = true;
	std::string elementPath = path(depth);
	if (depth != 0) elementPath += '.';
	elementPath += name;
	throw Poco::DataFormatException("BSON element " + elementPath + ": " + reason);
}


} // namespace


void validate(const DocumentView& document, const ValidateOptions& options)
{
	DocumentValidator validator(options);
	validator.check(document);
}


} // namespace Poco::BSON
