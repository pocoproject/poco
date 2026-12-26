//
// WriteContext.h
//
// Library: BSON
// Package: BSON
// Module:  WriteContext
//
// The context of a write operation of writeDocument() and the BSON literals, and their access
// to the private members of Writer.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_WriteContext_INCLUDED
#define BSON_WriteContext_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/ElementName.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/Writer.h"


namespace Poco::BSON::Impl {
	// Used by the inline functions of the BSON headers: no part of the public interface.


struct WriteContext
	/// The state of one operation, shared by every nested write of it.
{
	Writer& writer;
	const char* pGuardBegin; /// views that reach into [pGuardBegin, pGuardEnd) are refused as values
	const char* pGuardEnd;
	int level;               /// the level of the document or array that is open for writing
};


struct Access
	/// Gives the inline functions of the BSON headers access to the private members of Writer and
	/// of the classes of Builder.h and Literal.h; the member templates are defined in
	/// Builder.h and Literal.h.
{
	Access() = delete;

	static void beginOperation(Writer& writer);
		/// Throws Poco::IllegalStateException if an operation runs; otherwise starts one.

	static void endOperation(Writer& writer) noexcept;
		/// Frees the kept buffer and ends the operation.

	static void appendElementHeader(Writer& writer, ElementType type, ElementName name);
		/// Appends the type and the name of an element; the caller appends its value.

	template <typename T>
	static void appendBody(Writer& writer, const T& value);
		/// Appends the value that the traits of T write, the bytes of an element after its name,
		/// with the checks of their size().

	template <typename T>
	static void appendTraitsValue(Writer& writer, ElementName name, const T& value);
		/// Appends an element with the value that the traits of T write, as the public appends do.

	template <typename B>
	[[nodiscard]] static decltype(auto) literalArguments(const B& literal) noexcept;
		/// Returns the arguments of literal: std::tuple<> for a Literal, the tuple of a BoundLiteral.

	template <typename T, typename... A>
	[[nodiscard]] static T make(A&&... arguments);
		/// Constructs T, a SubDocument, a SubArray or a ValueWriter, with its private constructor.

	template <typename V>
	[[nodiscard]] static bool valueWritten(const V& valueWriter) noexcept;
		/// Returns true if valueWriter, a ValueWriter, has written its value.
};


class Operation
	/// Runs an operation on a writer, such as writeDocument(), from its construction
	/// to its destruction. While it runs, a growth keeps the buffer that was current at its start
	/// until the operation ends, truncate() does not go below the size at its start, and clear()
	/// and the moves are programming errors (poco_assert).
{
public:
	Operation() = delete;

	POCO_NODISCARD_CTOR explicit Operation(Writer& writer);
		/// Throws Poco::IllegalStateException if an operation runs on writer.

	Operation(const Operation&) = delete;
	Operation(Operation&&) = delete;
	Operation& operator = (const Operation&) = delete;
	Operation& operator = (Operation&&) = delete;

	~Operation();

private:
	Writer& _writer;
};


[[nodiscard]] WriteContext startContext(Writer& writer) noexcept;
	/// Returns the context of an operation that starts on writer: the level 0, and the free
	/// capacity of the buffer as the guard.


//
// inlines
//
inline void Access::beginOperation(Writer& writer)
{
	if (writer._pOperationStart != nullptr)
		Writer::throwOperationRunning();
	writer._pOperationStart = writer._data;
	writer._operationStartSize = writer._size;
}


inline void Access::endOperation(Writer& writer) noexcept
{
	writer._pKept.reset();
	writer._pOperationStart = nullptr;
}


inline void Access::appendElementHeader(Writer& writer, ElementType type, ElementName name)
{
	writer.appendElementValue(type, name.view(), 0, [](char*) {});
}


template <typename T>
inline void Access::appendBody(Writer& writer, const T& value)
{
	static_assert(HAS_WRITE_TRAITS<T>, "appendBody() requires a type T whose value traits have the write half");
	using Traits = ValueTraits<T>;
	writer.appendValue(Traits::size(value), [&value](char* target) { Traits::store(target, value); });
}


template <typename T>
inline void Access::appendTraitsValue(Writer& writer, ElementName name, const T& value)
{
	writer.appendTraitsValue(name.view(), value);
}


inline Operation::Operation(Writer& writer):
	_writer(writer)
{
	Access::beginOperation(writer);
}


inline Operation::~Operation()
{
	Access::endOperation(_writer);
}


inline WriteContext startContext(Writer& writer) noexcept
{
	return {
		.writer = writer,
		.pGuardBegin = writer.bytes().data() + writer.size(),
		.pGuardEnd = writer.bytes().data() + writer.capacity(),
		.level = 0};
}


} // namespace Poco::BSON::Impl


#endif // BSON_WriteContext_INCLUDED
