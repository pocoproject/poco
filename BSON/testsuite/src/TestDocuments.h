//
// TestDocuments.h
//
// Documents and helpers that several test classes of the BSON test suite use.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef TestDocuments_INCLUDED
#define TestDocuments_INCLUDED


#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/Writer.h"
#include <concepts>
#include <cstddef>
#include <span>
#include <string>
#include <utility>


void appendEveryType(Poco::BSON::Writer& writer, Poco::BSON::ArrayIndex* pIndex);
	/// Appends an element of every type that ElementType lists, except DOCUMENT and
	/// ARRAY. The elements are named after their type ("double", "string", ...), or,
	/// if pIndex is not nullptr, with the names of pIndex, which advances for each.

std::string nested(int levels, Poco::BSON::ElementType type);
	/// Returns a document with levels documents or arrays, as type states, nested in
	/// each other. Each is named "a" in a document and "0" in an array.

[[nodiscard]] std::string written(std::span<const char> bytes);
	/// Returns a copy of bytes.

[[nodiscard]] Poco::BSON::DocumentView viewOf(const std::string& bytes);
	/// Returns the document in bytes.

template <typename F>
	requires std::invocable<F&, Poco::BSON::Writer&>
[[nodiscard]] std::string document(F&& writeMembers);
	/// Returns the bytes of the document whose members writeMembers(Writer&) appends.

template <typename D>
[[nodiscard]] std::string documentOf(D&& source);
	/// Returns the bytes of the document that writeDocument() writes for source.

template <typename E, typename F>
[[nodiscard]] bool throws(const F& function);
	/// Returns true if function() throws E.

template <typename E, typename F>
[[nodiscard]] std::string thrownMessage(const F& function);
	/// Returns the first line of the message of the E that function() throws, or "nothing thrown".


//
// inlines
//
template <typename F>
	requires std::invocable<F&, Poco::BSON::Writer&>
std::string document(F&& writeMembers)
{
	Poco::BSON::Writer writer;
	const std::size_t start = writer.beginDocument();
	writeMembers(writer);
	writer.endDocument(start);
	return written(writer.bytes());
}


template <typename D>
std::string documentOf(D&& source)
{
	Poco::BSON::Writer writer;
	Poco::BSON::writeDocument(writer, std::forward<D>(source));
	return written(writer.bytes());
}


template <typename E, typename F>
bool throws(const F& function)
{
	try
	{
		function();
	}
	catch (E&)
	{
		return true;
	}
	return false;
}


template <typename E, typename F>
std::string thrownMessage(const F& function)
{
	try
	{
		function();
	}
	catch (E& exception)
	{
		// POCO_ENABLE_TRACE appends a stack trace on a new line.
		return exception.message().substr(0, exception.message().find('\n'));
	}
	return "nothing thrown";
}


#endif // TestDocuments_INCLUDED
