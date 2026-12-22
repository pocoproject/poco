//
// Builder.h
//
// Library: BSON
// Package: BSON
// Module:  Builder
//
// Definition of the value writing, SubDocument, SubArray, ValueWriter, NameFilter and
// writeDocument().
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_Builder_INCLUDED
#define BSON_Builder_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/ElementName.h"
#include "Poco/BSON/Fields.h"
#include "Poco/BSON/FixedString.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/Value.h"
#include "Poco/BSON/WriteContext.h"
#include "Poco/BSON/Writer.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>


namespace Poco::BSON {


namespace Impl {
	// Used by the inline functions of the BSON headers: no part of the public interface.


template <typename T>
void writeValue(WriteContext& context, ElementName name, T&& value);
	/// Appends value as the element name to the document or array open for writing.

template <typename T>
void writeValueBody(WriteContext& context, T&& value);
	/// Appends value, of a type with a fixedElementType(), after an element header that is written.

template <LiteralMode MODE, typename B>
void writeLiteral(WriteContext& context, const B& literal);
	/// Appends literal, a Literal or BoundLiteral: in MODE VALUE its document or array, in MODE
	/// SPLICE the members of its document. Defined in Literal.h.

template <typename B>
void writeLiteralDocument(WriteContext& context, const B& literal);
	/// Appends literal, a document literal, as the document at the level 0 of writeDocument().
	/// Defined in Literal.h.

template <typename T>
void writeArrayElement(WriteContext& context, ArrayIndex& index, T&& value);
	/// Appends value with the name of index and advances index.

template <typename D>
void writeDocumentSource(WriteContext& context, D&& source);
	/// Appends the members that writing source as a value would write.

template <std::size_t N>
void writeFiltered(WriteContext& context, const DocumentView& source, const NameFilter<N>& filter);
	/// Appends the members of source that filter selects.

template <typename A>
void writeArraySource(WriteContext& context, ArrayIndex& index, A&& source);
	/// Appends the elements of source with the names of index.

template <typename G, typename S, typename F>
void writeGuarded(WriteContext& context, S& state, F&& write);
	/// Calls write() while a guard G of state exists; leaves the document as before if write() throws.

template <typename F>
void writeSubBuilder(WriteContext& context, bool& writing, F&& write);
	/// Calls write() for a SubDocument or SubArray whose writing flag is writing.
	/// Throws Poco::IllegalStateException if the sub-builder or a value nested in it is being written;
	/// leaves the document as before if write() throws.


[[noreturn]] PocoBSON_API void throwSubBuilderReentered();
	/// Throws the Poco::IllegalStateException of a SubDocument or SubArray used while it or a value nested in it is written.

[[noreturn]] PocoBSON_API void throwValueWriterUsed();
	/// Throws the Poco::IllegalStateException of a ValueWriter that has written or is writing its value.

[[noreturn]] PocoBSON_API void throwNoValueWritten();
	/// Throws the Poco::IllegalStateException of a Converter<T>::write() that wrote no value.

[[noreturn]] PocoBSON_API void throwNestingTooDeep();
	/// Throws the Poco::InvalidArgumentException of a document nested deeper than MAX_DEPTH.

[[noreturn]] PocoBSON_API void throwRefersToDocument();
	/// Throws the Poco::InvalidArgumentException of a view value that refers to the document being written.

[[noreturn]] PocoBSON_API void throwViewChanged();
	/// Throws the Poco::DataFormatException of a view whose size field or terminator changed.

[[nodiscard]] PocoBSON_API int documentDepth(const DocumentView& document);
	/// Returns the deepest nesting level of document, checking all its elements.


} // namespace Impl


template <std::size_t N>
class NameFilter
	/// The names of except() or only(), for filtered(). Refers to the names, which are compared exactly.
{
public:
	enum class Selection: unsigned char
		/// Which members a filter selects.
	{
		EXCEPT, /// the members that are not named
		ONLY    /// the named members
	};

	NameFilter() = delete;

	NameFilter(const std::array<std::string_view, N>& names, Selection selection) noexcept;
		/// Selects members by names, as selection states.

	NameFilter(const NameFilter&) = default;
	NameFilter(NameFilter&&) noexcept = default;
	NameFilter& operator = (const NameFilter&) = default;
	NameFilter& operator = (NameFilter&&) noexcept = default;

	~NameFilter() = default;

	[[nodiscard]] bool selects(std::string_view name) const noexcept;
		/// Returns true if filtered() selects the member name.

private:
	std::array<std::string_view, N> _names;
	Selection _selection;
};


template <typename... S>
[[nodiscard]] NameFilter<sizeof...(S)> except(const S&... names);
	/// Returns the filter that selects every member but those named names. The filter refers to
	/// names, which must outlive it.

template <typename... S>
[[nodiscard]] NameFilter<sizeof...(S)> only(const S&... names);
	/// Returns the filter that selects only the members named names. The filter refers to names,
	/// which must outlive it.


class ValueWriter
	/// The element that Converter<T>::write() writes; its name or array position is decided.
	/// Exists only during the call. This class is not thread safe.
{
public:
	ValueWriter() = delete;
	ValueWriter(const ValueWriter&) = delete;
	ValueWriter(ValueWriter&&) = delete;
	ValueWriter& operator = (const ValueWriter&) = delete;
	ValueWriter& operator = (ValueWriter&&) = delete;

	~ValueWriter() = default;

	template <typename V>
	void write(V&& value);
		/// Writes value, an array element, as the element. Leaves the document as before if it throws,
		/// and may then be called again. Throws Poco::IllegalStateException if a value was written or is
		/// being written. After Converter<T>::write() returns, a ValueWriter that has written no value
		/// throws Poco::IllegalStateException.

private:
	enum class State: unsigned char
	{
		EMPTY,   // no value is written
		WRITING, // write() runs
		WRITTEN  // the value is written
	};

	class WriteGuard
		// Sets the state to WRITING; the destructor sets it back to EMPTY unless it is WRITTEN.
	{
	public:
		WriteGuard() = delete;

		POCO_NODISCARD_CTOR explicit WriteGuard(State& state) noexcept;

		WriteGuard(const WriteGuard&) = delete;
		WriteGuard(WriteGuard&&) = delete;
		WriteGuard& operator = (const WriteGuard&) = delete;
		WriteGuard& operator = (WriteGuard&&) = delete;

		~WriteGuard();

	private:
		State& _state;
	};

	ValueWriter(Impl::WriteContext& context, ElementName name) noexcept;

	Impl::WriteContext& _context;
	ElementName _name;
	State _state = State::EMPTY;

	friend struct Impl::Access;
};


class SubDocument
	/// The document that an in-place callable receives, as in
	///     writeDocument(writer, [&](SubDocument& q) { q.add("owner", ownerId); });
	/// Its members are written into the enclosing document. Exists only during the call. Names are
	/// not checked for duplicates. add() and extend() leave the document as before if they throw,
	/// and throw Poco::IllegalStateException while the sub-document or a value nested in it is
	/// being written.
	///
	/// The parameter type of the callable is written out: a generic lambda (auto&) is not a value.
	///
	/// This class is not thread safe.
{
public:
	SubDocument() = delete;
	SubDocument(const SubDocument&) = delete;
	SubDocument(SubDocument&&) = delete;
	SubDocument& operator = (const SubDocument&) = delete;
	SubDocument& operator = (SubDocument&&) = delete;

	~SubDocument() = default;

	template <typename V>
	SubDocument& add(ElementName name, V&& value);
		/// Appends the member name with value, which satisfies IsValue; an empty std::optional or a
		/// false when() appends nothing.

	template <typename D>
	SubDocument& extend(D&& source);
		/// Appends the members that writing source as a value would write. A copied view is
		/// checked completely first.

private:
	explicit SubDocument(Impl::WriteContext& context) noexcept;

	Impl::WriteContext& _context;
	bool _writing = false;

	friend struct Impl::Access;
};


class SubArray
	/// The array that an in-place callable receives, as in
	///     query.add("$in", [&](SubArray& in) { for (const auto& item: items) if (item.valid) in.add(item.id); });
	/// As SubDocument; the elements are named "0", "1", ... in order, across the calls.
{
public:
	SubArray() = delete;
	SubArray(const SubArray&) = delete;
	SubArray(SubArray&&) = delete;
	SubArray& operator = (const SubArray&) = delete;
	SubArray& operator = (SubArray&&) = delete;

	~SubArray() = default;

	template <typename... V>
	SubArray& add(V&&... values);
		/// Appends values, at least one array element.

	template <typename A>
	SubArray& extend(A&& source);
		/// Appends the elements of source, renamed to continue the index: a range of array
		/// elements, arrayOf() or an ArrayView, which is checked completely first.

private:
	explicit SubArray(Impl::WriteContext& context) noexcept;

	Impl::WriteContext& _context;
	ArrayIndex _index;
	bool _writing = false;

	friend struct Impl::Access;
};


namespace Impl {


class Rollback
	/// Unless release() was called, the destructor truncates the writer to its size at the
	/// construction and restores the level of the context.
{
public:
	Rollback() = delete;

	POCO_NODISCARD_CTOR explicit Rollback(WriteContext& context) noexcept;

	Rollback(const Rollback&) = delete;
	Rollback(Rollback&&) = delete;
	Rollback& operator = (const Rollback&) = delete;
	Rollback& operator = (Rollback&&) = delete;

	~Rollback();

	void release() noexcept;
		/// Keeps what was written.

private:
	WriteContext& _context;
	std::size_t _size;
	int _level;
	bool _released = false;
};


class WritingFlag
	/// Sets a writing flag from its construction to its destruction.
{
public:
	WritingFlag() = delete;

	POCO_NODISCARD_CTOR explicit WritingFlag(bool& writing) noexcept;

	WritingFlag(const WritingFlag&) = delete;
	WritingFlag(WritingFlag&&) = delete;
	WritingFlag& operator = (const WritingFlag&) = delete;
	WritingFlag& operator = (WritingFlag&&) = delete;

	~WritingFlag();

private:
	bool& _writing;
};


} // namespace Impl


template <typename R, typename P>
[[nodiscard]] Impl::MappedRange<R, P> arrayOf(R&& range, P&& projection);
	/// The array of std::invoke(projection, element) for the elements of range, written when the
	/// value is written. range and projection are stored as forwarded: lvalues by reference,
	/// rvalues moved in.

template <typename V>
[[nodiscard]] Impl::Conditional<V> when(bool condition, V&& value);
	/// A member value, or a document source, that is written if condition is true and omitted
	/// otherwise. A callable without parameters that returns an array element or a document source
	/// is called only then. value is stored as forwarded.

template <std::size_t N>
[[nodiscard]] Impl::Filtered<DocumentView, N> filtered(DocumentView source, const NameFilter<N>& filter);
	/// The members of source that filter selects, in the order of source, as a document source.
	/// source is checked completely first; only the selected members count against MAX_DEPTH.
	/// source and filter are copied; the document of source must outlive the result.

template <typename D>
std::size_t writeDocument(Writer& writer, D&& source);
	/// Appends the document of the members of source, which satisfies IsDocumentSource, at the
	/// level 0 and returns its size; an empty std::optional or a false when() writes the empty
	/// document. Leaves writer as before if it throws. Throws Poco::IllegalStateException if an
	/// operation runs on writer, as from an in-place callable of another writeDocument() on it. An
	/// in-place callable writes through its SubDocument only: direct calls on writer and views of
	/// writer made in the callable are not checked.


//
// inlines
//
template <std::size_t N>
inline NameFilter<N>::NameFilter(const std::array<std::string_view, N>& names, Selection selection) noexcept:
	_names(names),
	_selection(selection)
{
}


template <std::size_t N>
inline bool NameFilter<N>::selects(std::string_view name) const noexcept
{
	const bool listed = std::ranges::find(_names, name) != _names.end();
	return listed == (_selection == Selection::ONLY);
}


template <typename... S>
NameFilter<sizeof...(S)> except(const S&... names)
{
	static_assert(sizeof...(S) > 0 && (std::is_convertible_v<const S&, std::string_view> && ...),
		"except() requires at least one name convertible to std::string_view");
	return NameFilter<sizeof...(S)>({std::string_view(names)...}, NameFilter<sizeof...(S)>::Selection::EXCEPT);
}


template <typename... S>
NameFilter<sizeof...(S)> only(const S&... names)
{
	static_assert(sizeof...(S) > 0 && (std::is_convertible_v<const S&, std::string_view> && ...),
		"only() requires at least one name convertible to std::string_view");
	return NameFilter<sizeof...(S)>({std::string_view(names)...}, NameFilter<sizeof...(S)>::Selection::ONLY);
}


inline ValueWriter::ValueWriter(Impl::WriteContext& context, ElementName name) noexcept:
	_context(context),
	_name(name)
{
}


template <typename V>
void ValueWriter::write(V&& value)
{
	static_assert(Impl::rejectNullopt<V>());
	static_assert(IsArrayElement<V&&>, "ValueWriter::write() requires an array element");
	if (_state != State::EMPTY)
		Impl::throwValueWriterUsed();
	Impl::writeGuarded<WriteGuard>(_context, _state, [&]
	{
		Impl::writeValue(_context, _name, std::forward<V>(value));
		_state = State::WRITTEN;
	});
}


inline ValueWriter::WriteGuard::WriteGuard(State& state) noexcept:
	_state(state)
{
	_state = State::WRITING;
}


inline ValueWriter::WriteGuard::~WriteGuard()
{
	if (_state == State::WRITING)
		_state = State::EMPTY;
}


inline SubDocument::SubDocument(Impl::WriteContext& context) noexcept:
	_context(context)
{
}


template <typename V>
SubDocument& SubDocument::add(ElementName name, V&& value)
{
	static_assert(Impl::rejectNullopt<V>());
	static_assert(IsValue<V&&>, "SubDocument::add() requires a value that satisfies IsValue; an in-place callable takes SubDocument& or SubArray&, not auto&");
	Impl::writeSubBuilder(_context, _writing, [&] { Impl::writeValue(_context, name, std::forward<V>(value)); });
	return *this;
}


template <typename D>
SubDocument& SubDocument::extend(D&& source)
{
	static_assert(IsDocumentSource<D&&>, "SubDocument::extend() requires a source that satisfies IsDocumentSource, such as a document literal or an in-place document callable, which takes SubDocument&, not auto&");
	if constexpr (IsDocumentSource<D&&>)
	{
		Impl::writeSubBuilder(_context, _writing, [&] { Impl::writeDocumentSource(_context, std::forward<D>(source)); });
	}
	return *this;
}


inline SubArray::SubArray(Impl::WriteContext& context) noexcept:
	_context(context)
{
}


template <typename... V>
SubArray& SubArray::add(V&&... values)
{
	static_assert((Impl::rejectNullopt<V>() && ...));
	static_assert(sizeof...(V) > 0 && (IsArrayElement<V&&> && ...), "SubArray::add() requires at least one array element; an in-place callable takes SubDocument& or SubArray&, not auto&");
	ArrayIndex index = _index;
	Impl::writeSubBuilder(_context, _writing, [&] { (Impl::writeArrayElement(_context, index, std::forward<V>(values)), ...); });
	_index = index;
	return *this;
}


template <typename A>
SubArray& SubArray::extend(A&& source)
{
	static_assert(Impl::isArraySource<A&&>(),
		"SubArray::extend() requires a range of array elements, arrayOf() or an ArrayView");
	ArrayIndex index = _index;
	Impl::writeSubBuilder(_context, _writing, [&] { Impl::writeArraySource(_context, index, std::forward<A>(source)); });
	_index = index;
	return *this;
}


namespace Impl {


//
// Checks
//
inline void reachLevel(int level)
	/// Throws Poco::InvalidArgumentException if the document reaches a level above MAX_DEPTH.
{
	if (level > MAX_DEPTH)
		throwNestingTooDeep();
}


inline void checkGuard(const WriteContext& context, std::span<const char> bytes)
	/// Throws Poco::InvalidArgumentException if bytes reach into the document being written.
{
	const std::less<const char*> less;
	if (less(bytes.data(), context.pGuardEnd) && less(context.pGuardBegin, bytes.data() + bytes.size()))
		throwRefersToDocument();
}


inline void checkComplete(const DocumentView& document)
	/// Throws Poco::DataFormatException if the size field or the terminator of document changed
	/// since the view was made.
{
	if (std::cmp_not_equal(loadInt32(document.data()), document.size()) || document.bytes().back() != '\0')
		throwViewChanged();
}


[[nodiscard]] inline int checkedDepth(const WriteContext& context, const DocumentView& document)
	/// Checks every element of document, a view that is copied, and returns its deepest nesting level.
{
	checkGuard(context, document.bytes());
	checkComplete(document);
	return documentDepth(document);
}


inline void checkCopy(WriteContext& context, const DocumentView& document, int base)
	/// Checks a view whose document is copied at the level base.
{
	reachLevel(base + checkedDepth(context, document));
}


template <typename S>
[[nodiscard]] DocumentView checkedSource(WriteContext& context, const S& source, int base)
	/// Returns the document of source, a DocumentView or an ArrayView, checked for a copy at the level base.
{
	if constexpr (std::is_same_v<S, ArrayView>)
	{
		return checkedSource(context, source.document(), base);
	}
	else
	{
		checkCopy(context, source, base);
		return source;
	}
}


//
// Writing
//


template <typename T, typename B>
void writeContainer(WriteContext& context, T& value, B&& begin)
	/// Appends value, of a kind written member by member, as the document or array that begin()
	/// starts at the next level and returns the start of.
{
	constexpr ValueKind KIND = valueKind<T&>();
	const int level = context.level + 1;
	reachLevel(level);
	const std::size_t start = begin();
	context.level = level;
	if constexpr (KIND == ValueKind::IN_PLACE_ARRAY)
	{
		SubArray array = Access::make<SubArray>(context);
		value(array);
	}
	else if constexpr (KIND == ValueKind::RANGE || KIND == ValueKind::MAPPED_RANGE)
	{
		ArrayIndex index;
		writeArraySource(context, index, value);
	}
	else
	{
		writeDocumentSource(context, value);
	}
	context.level = level - 1;
	context.writer.endDocument(start);
}


inline void writeElementView(WriteContext& context, ElementName name, const ElementView& element)
	/// Appends a copy of element; a document or an array is checked completely first.
{
	if (element.type() == ElementType::DOCUMENT || element.type() == ElementType::ARRAY)
		checkCopy(context, DocumentView(element.value()), context.level + 1);
	else
		checkGuard(context, element.value());
	context.writer.appendElement(name, element);
}


template <typename C>
void writeConditional(WriteContext& context, ElementName name, C& conditional)
	/// Appends the value of when() if its condition is true.
{
	if (!conditional.condition)
		return;
	if constexpr (std::remove_cv_t<C>::LAZY)
		writeValue(context, name, std::invoke(conditional.value));
	else
		writeValue(context, name, conditional.value);
}


template <typename U>
void writeConverted(WriteContext& context, ElementName name, const U& value)
	/// Appends the value that Converter<U>::write() writes.
{
	ValueWriter writer = Access::make<ValueWriter>(context, name);
	Converter<U>::write(writer, value);
	if (!Access::valueWritten(writer))
		throwNoValueWritten();
}


template <typename T, typename C, typename M>
void writeField(WriteContext& context, T& object, const Field<C, M>& field)
{
	static_assert(IsValue<decltype((object.*field.member))>, "every member of a Fields table must satisfy IsValue");
	writeValue(context, field.name, object.*field.member);
}


template <typename T>
void writeFields(WriteContext& context, T& object)
	/// Appends the members of object in the order of its Fields table.
{
	std::apply([&context, &object](const auto&... field) { (writeField(context, object, field), ...); },
		Fields<std::remove_cv_t<T>>::value);
}


template <typename T>
void writeValue(WriteContext& context, ElementName name, T&& value)
{
	constexpr ValueKind KIND = valueKind<T>();
	static_assert(KIND != ValueKind::NONE, "the type does not satisfy IsValue");
	if constexpr (KIND == ValueKind::SCALAR)
	{
		Access::appendTraitsValue(context.writer, name, writableValue(value));
	}
	else if constexpr (KIND == ValueKind::DOCUMENT_VIEW)
	{
		context.writer.appendDocument(name, checkedSource(context, value, context.level + 1));
	}
	else if constexpr (KIND == ValueKind::ARRAY_VIEW)
	{
		context.writer.appendArray(name, ArrayView(checkedSource(context, value, context.level + 1)));
	}
	else if constexpr (KIND == ValueKind::ELEMENT_VIEW)
	{
		writeElementView(context, name, value);
	}
	else if constexpr (KIND == ValueKind::OPTIONAL_VALUE)
	{
		if (value.has_value())
			writeValue(context, name, *value);
	}
	else if constexpr (KIND == ValueKind::CONDITIONAL)
	{
		writeConditional(context, name, value);
	}
	else if constexpr (KIND == ValueKind::VARIANT)
	{
		std::visit([&context, name](auto& alternative) { writeValue(context, name, alternative); }, value);
	}
	else if constexpr (KIND == ValueKind::CONVERTED)
	{
		writeValue(context, name, Converter<std::remove_cvref_t<T>>::convert(std::as_const(value)));
	}
	else if constexpr (KIND == ValueKind::CONVERTER_WRITE)
	{
		writeConverted(context, name, std::as_const(value));
	}
	else if constexpr (KIND == ValueKind::LITERAL_DOCUMENT || KIND == ValueKind::LITERAL_ARRAY)
	{
		constexpr ElementType TYPE = fixedElementType<T>().value();
		Access::appendElementHeader(context.writer, TYPE, name);
		writeLiteral<LiteralMode::VALUE>(context, value);
	}
	else if constexpr (fixedElementType<T>() == ElementType::ARRAY)
	{
		writeContainer(context, value, [&context, name] { return context.writer.beginArray(name); });
	}
	else
	{
		static_assert(fixedElementType<T>() == ElementType::DOCUMENT, "writeValue() misses a kind");
		writeContainer(context, value, [&context, name] { return context.writer.beginDocument(name); });
	}
}


template <typename T>
void writeValueBody(WriteContext& context, T&& value)
{
	constexpr ValueKind KIND = valueKind<T>();
	static_assert(fixedElementType<T>().has_value(), "writeValueBody() requires a type with a fixed element type");
	if constexpr (KIND == ValueKind::SCALAR)
		Access::appendBody(context.writer, writableValue(value));
	else if constexpr (KIND == ValueKind::DOCUMENT_VIEW)
		Access::appendBody(context.writer, checkedSource(context, value, context.level + 1));
	else if constexpr (KIND == ValueKind::ARRAY_VIEW)
		Access::appendBody(context.writer, ArrayView(checkedSource(context, value, context.level + 1)));
	else if constexpr (KIND == ValueKind::LITERAL_DOCUMENT || KIND == ValueKind::LITERAL_ARRAY)
		writeLiteral<LiteralMode::VALUE>(context, value);
	else
		writeContainer(context, value, [&context] { return context.writer.beginDocument(); });
}


template <typename T>
void writeArrayElement(WriteContext& context, ArrayIndex& index, T&& value)
{
	writeValue(context, index.elementName(), std::forward<T>(value));
	index.next();
}


template <typename D>
void writeDocumentSource(WriteContext& context, D&& source)
{
	using U = std::remove_cvref_t<D>;
	constexpr ValueKind KIND = valueKind<D>();
	if constexpr (IS_OPTIONAL<U>)
	{
		if (source.has_value())
			writeDocumentSource(context, *source);
	}
	else if constexpr (IS_CONDITIONAL<U>)
	{
		if (!source.condition)
			return;
		if constexpr (U::LAZY)
			writeDocumentSource(context, std::invoke(source.value));
		else
			writeDocumentSource(context, source.value);
	}
	else if constexpr (IS_NAME_PAIR<U>)
	{
		writeValue(context, ElementName(source.first), source.second);
	}
	else if constexpr (IS_FILTERED<U>)
	{
		writeFiltered(context, source.source, source.filter);
	}
	else if constexpr (KIND == ValueKind::FIELDS)
	{
		writeFields(context, source);
	}
	else if constexpr (KIND == ValueKind::PAIR_RANGE)
	{
		for (auto&& pair: source)
			writeValue(context, ElementName(pair.first), pair.second);
	}
	else if constexpr (KIND == ValueKind::IN_PLACE_DOCUMENT)
	{
		SubDocument document = Access::make<SubDocument>(context);
		source(document);
	}
	else if constexpr (KIND == ValueKind::CONVERTED)
	{
		writeDocumentSource(context, Converter<U>::convert(std::as_const(source)));
	}
	else if constexpr (KIND == ValueKind::LITERAL_DOCUMENT)
	{
		writeLiteral<LiteralMode::SPLICE>(context, source);
	}
	else
	{
		const DocumentView document = checkedSource(context, source, context.level);
		context.writer.appendRaw(document.bytes().subspan(INT32_SIZE, document.size() - MIN_DOCUMENT_SIZE));
	}
}


template <std::size_t N>
void writeFiltered(WriteContext& context, const DocumentView& source, const NameFilter<N>& filter)
{
	// The depth of the source bounds that of each member, so only near the limit is each member measured.
	const bool exact = context.level + checkedDepth(context, source) > MAX_DEPTH;
	for (const ElementView element: source)
	{
		if (!filter.selects(element.name()))
			continue;
		if (exact && element.isType<DocumentView>())
			reachLevel(context.level + 1 + documentDepth(DocumentView(element.value())));
		context.writer.appendElement(uncheckedName(element.name()), element);
	}
}


template <typename E, typename R>
void reserveArrayElements(WriteContext& context, const ArrayIndex& index, R& range)
	/// Reserves the capacity for the elements of range, of type E, from index on and the terminator
	/// of the array if range is sized and every value of E has the same size.
{
	constexpr std::optional<std::size_t> VALUE_SIZE = fixedValueSize<E>();
	if constexpr (std::ranges::sized_range<R> && VALUE_SIZE.has_value())
	{
		// Each element is its type, its name with a terminator and its value. The names are counted
		// only if a bound with the longest name for each does not fit.
		Writer& writer = context.writer;
		const std::size_t count = std::ranges::size(range);
		const std::size_t first = index.index();
		if (count * (2 + *VALUE_SIZE + decimalDigits(first + count)) + 1 > writer.capacity() - writer.size())
			writer.reserve(writer.size() + count * (1 + *VALUE_SIZE) + indexNamesSize(first, count) + 1);
	}
}


template <typename A>
void writeArraySource(WriteContext& context, ArrayIndex& index, A&& source)
{
	constexpr ValueKind KIND = valueKind<A>();
	if constexpr (KIND == ValueKind::RANGE)
	{
		// A proxy reference, as of std::vector<bool>, is written as the value type.
		using E = std::ranges::range_value_t<std::remove_reference_t<A>&>;
		reserveArrayElements<E>(context, index, source);
		for (auto&& element: source)
		{
			if constexpr (std::is_same_v<std::remove_cvref_t<decltype(element)>, E>)
				writeArrayElement(context, index, std::forward<decltype(element)>(element));
			else
				writeArrayElement(context, index, static_cast<E>(std::forward<decltype(element)>(element)));
		}
	}
	else if constexpr (KIND == ValueKind::MAPPED_RANGE)
	{
		using E = std::invoke_result_t<decltype((source.projection)), std::ranges::range_reference_t<decltype((source.range))>>;
		reserveArrayElements<E>(context, index, source.range);
		for (auto&& element: source.range)
			writeArrayElement(context, index, std::invoke(source.projection, std::forward<decltype(element)>(element)));
	}
	else
	{
		const DocumentView array = checkedSource(context, source, context.level);
		for (const ElementView element: array)
		{
			context.writer.appendElement(index.elementName(), element);
			index.next();
		}
	}
}


template <typename G, typename S, typename F>
void writeGuarded(WriteContext& context, S& state, F&& write)
{
	// A guard, not a catch block: MSVC runs a catch block on the stack of the throw, so a
	// rethrow at each of MAX_DEPTH nested values overflows the stack.
	const G guard(state);
	Rollback rollback(context);
	write();
	rollback.release();
}


template <typename F>
void writeSubBuilder(WriteContext& context, bool& writing, F&& write)
{
	if (writing)
		throwSubBuilderReentered();
	writeGuarded<WritingFlag>(context, writing, std::forward<F>(write));
}


//
// Access
//
template <typename T, typename... A>
inline T Access::make(A&&... arguments)
{
	return T(std::forward<A>(arguments)...);
}


template <typename V>
inline bool Access::valueWritten(const V& valueWriter) noexcept
{
	return valueWriter._state == V::State::WRITTEN;
}


//
// Rollback, WritingFlag
//
inline Rollback::Rollback(WriteContext& context) noexcept:
	_context(context),
	_size(context.writer.size()),
	_level(context.level)
{
}


inline Rollback::~Rollback()
{
	if (!_released)
	{
		_context.writer.truncate(_size);
		_context.level = _level;
	}
}


inline void Rollback::release() noexcept
{
	_released = true;
}


inline WritingFlag::WritingFlag(bool& writing) noexcept:
	_writing(writing)
{
	_writing = true;
}


inline WritingFlag::~WritingFlag()
{
	_writing = false;
}


} // namespace Impl


template <typename R, typename P>
Impl::MappedRange<R, P> arrayOf(R&& range, P&& projection)
{
	static_assert(IsProjection<R, P>, "arrayOf() requires an input range and a projection of its elements to array elements");
	return {std::forward<R>(range), std::forward<P>(projection)};
}


template <typename V>
Impl::Conditional<V> when(bool condition, V&& value)
{
	static_assert(IsArrayElement<V&&> || Impl::isOmittableSource<V&&>() || IsLazyValue<V>,
		"when() requires an array element, a document source, or a callable without parameters that returns one of them");
	return {condition, std::forward<V>(value)};
}


template <std::size_t N>
Impl::Filtered<DocumentView, N> filtered(DocumentView source, const NameFilter<N>& filter)
{
	return {source, filter};
}


template <typename D>
std::size_t writeDocument(Writer& writer, D&& source)
{
	static_assert(IsDocumentSource<D&&>, "writeDocument() requires a source that satisfies IsDocumentSource, such as a document literal or an in-place document callable, which takes SubDocument&, not auto&");
	if constexpr (IsDocumentSource<D&&>)
	{
		Impl::Operation operation(writer);
		Impl::WriteContext context = Impl::startContext(writer);
		const std::size_t start = writer.size();
		try
		{
			if constexpr (Impl::valueKind<D>() == Impl::ValueKind::LITERAL_DOCUMENT)
			{
				Impl::writeLiteralDocument(context, source);
			}
			else
			{
				const std::size_t offset = writer.beginDocument();
				Impl::writeDocumentSource(context, std::forward<D>(source));
				writer.endDocument(offset);
			}
		}
		catch (...)
		{
			// Cheaper than Impl::Rollback, which would also restore the context that ends here.
			writer.truncate(start);
			throw;
		}
		return writer.size() - start;
	}
}


} // namespace Poco::BSON


#endif // BSON_Builder_INCLUDED
