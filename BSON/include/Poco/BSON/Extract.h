//
// Extract.h
//
// Library: BSON
// Package: BSON
// Module:  Extract
//
// Definition of extract(), which reads members of a BSON document into variables.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_Extract_INCLUDED
#define BSON_Extract_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/Binary.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/FixedString.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/Literal.h"
#include "Poco/BSON/LiteralParser.h"
#include "Poco/BSON/Writer.h"
#include "Poco/DateTime.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <limits>
#include <optional>
#include <ranges>
#include <ratio>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>


namespace Poco::BSON {


namespace Impl {
	// Used by the inline functions of Extract.h: no part of the public interface.


enum class TargetKind: unsigned char
	/// How extract() fills a variable of a type.
{
	NONE,               /// not a target
	BOOL,
	INTEGER,            /// an integer other than a character type, up to 64 bits
	FLOATING_POINT,     /// double, float
	DATE_TIME,          /// Poco::DateTime
	TIME_POINT,         /// a time point of the system clock with an integral representation
	EXTRACTED,          /// another type that ElementView::extract<T>() returns, other than std::span
	ELEMENT_VIEW,
	BYTES,              /// a resizable contiguous range of std::byte or unsigned char
	VECTOR,
	FIELDS,
	OPTIONAL_VALUE
};


template <typename T>
[[nodiscard]] consteval TargetKind targetKind();
	/// Returns how extract() fills a variable of type T.


template <typename T>
struct NamedTarget
	/// The argument of a member placeholder of a read pattern, which member() returns.
{
	std::string_view name;
	T& target;
};


} // namespace Impl


template <typename T>
concept IsExtractTarget = Impl::targetKind<T>() != Impl::TargetKind::NONE;
	/// A variable that extract() fills, of the type T of an lvalue that is not const: bool, an
	/// integer other than a character type, double, float, Poco::DateTime, a time point of the
	/// system clock with an integral representation, a type that ElementView::extract<T>() returns
	/// other than std::span, ElementView, a resizable contiguous range of unsigned char or
	/// std::byte, a type with Fields, which may contain itself, or a std::vector or std::optional
	/// of these. A number or a datetime is read only if the target holds it exactly; a std::optional
	/// also takes an absent or null member, which resets it.


template <typename B>
	requires IsDocumentLiteral<const B&>
void extract(const DocumentView& document, const B& pattern);
	/// Fills the targets bound to pattern, a read pattern, from the first members of document
	/// with their names:
	///     extract(view, R"({"name": ?, "static": {"size": ?, "created": ?}, ?})"_bson(
	///         name, size, created, member(key, value)));
	/// A read pattern is a document literal whose member values are ? or read patterns: a value ?
	/// takes a non-const lvalue of a type that satisfies IsExtractTarget, a member ? the result of
	/// member(). A nested read pattern reads a sub-document, which may be absent or null only if
	/// it has targets and all of them are std::optional. The targets are filled in order; those
	/// filled before an exception keep their values. String and view targets refer to the bytes of
	/// document.
	///
	/// Throws Poco::NotFoundException for a missing member or sub-document that is not optional,
	/// Poco::BadCastException for a member that its target does not accept, Poco::RangeException
	/// for a value that its target cannot hold exactly, and Poco::DataFormatException and
	/// Poco::NotImplementedException as DocumentView does.


template <typename T>
	requires (Impl::targetKind<T>() == Impl::TargetKind::FIELDS)
void extract(const DocumentView& document, T& object);
	/// Fills object, of a type with Fields, by the names of its table from the members of
	/// document, as extract() of a read pattern fills its targets.


template <typename T>
[[nodiscard]] Impl::NamedTarget<T> member(std::string_view name, T& target) noexcept;
	/// Returns the argument of a member placeholder of a read pattern: target, of a type that
	/// satisfies IsExtractTarget, is filled from the first member name. The result refers to name
	/// and target.


//
// inlines
//
namespace Impl {


//
// Target kinds
//
template <typename T>
inline constexpr bool IS_VECTOR = false;

template <typename E, typename A>
inline constexpr bool IS_VECTOR<std::vector<E, A>> = true;


[[nodiscard]] constexpr bool isAssigned(TargetKind kind) noexcept
	/// Returns true for the kinds whose variable is assigned the value of the member.
{
	return kind == TargetKind::BOOL || kind == TargetKind::INTEGER || kind == TargetKind::FLOATING_POINT ||
		kind == TargetKind::DATE_TIME || kind == TargetKind::TIME_POINT || kind == TargetKind::EXTRACTED ||
		kind == TargetKind::ELEMENT_VIEW;
}


template <typename T>
[[nodiscard]] consteval bool isByteContainer()
	/// Returns true for a resizable contiguous range of std::byte or unsigned char.
{
	if constexpr (isByteRange<T&>())
		return std::ranges::contiguous_range<T> && std::ranges::sized_range<T> && requires (T& range, std::size_t size) { range.resize(size); };
	else
		return false;
}


template <typename T>
[[nodiscard]] consteval bool isElementTarget()
	/// Returns true for a target of a kind that a std::vector target may hold.
{
	constexpr TargetKind KIND = targetKind<T>();
	return isAssigned(KIND) || KIND == TargetKind::BYTES || KIND == TargetKind::FIELDS;
}


template <typename T>
consteval TargetKind targetKind()
{
	if constexpr (std::is_const_v<T> || std::is_volatile_v<T> || std::is_reference_v<T>)
		return TargetKind::NONE;
	else if constexpr (std::is_same_v<T, bool>)
		return TargetKind::BOOL;
	else if constexpr (std::is_integral_v<T>)
		return std::is_void_v<IntegerType<T>> ? TargetKind::NONE : TargetKind::INTEGER;
	else if constexpr (std::is_same_v<T, double> || std::is_same_v<T, float>)
		return TargetKind::FLOATING_POINT;
	else if constexpr (std::is_same_v<T, Poco::DateTime>)
		return TargetKind::DATE_TIME;
	else if constexpr (IS_TIME_POINT<T>)
		return TargetKind::TIME_POINT;
	else if constexpr (std::is_same_v<T, ElementView>)
		return TargetKind::ELEMENT_VIEW;
	else if constexpr (HAS_VALUE_TRAITS<T> && !std::is_same_v<T, std::span<const unsigned char>>)
		return TargetKind::EXTRACTED;
	else if constexpr (isByteContainer<T>())
		return TargetKind::BYTES;
	else if constexpr (IS_VECTOR<T>)
		return isElementTarget<typename T::value_type>() ? TargetKind::VECTOR : TargetKind::NONE;
	else if constexpr (IS_OPTIONAL<T>)
		return targetKind<typename T::value_type>() == TargetKind::NONE || targetKind<typename T::value_type>() == TargetKind::OPTIONAL_VALUE
			? TargetKind::NONE
			: TargetKind::OPTIONAL_VALUE;
	else if constexpr (valueKind<T>() == ValueKind::FIELDS)
		return TargetKind::FIELDS;
	else
		return TargetKind::NONE;
}


//
// Reading
//
template <typename R, typename N, typename E>
void findMembers(const DocumentView& document, const R& targets, N nameOf, E elementOf)
	/// Sets elementOf(target), which is empty, to the first member of document named nameOf(target) for every
	/// target of targets, in one pass that ends when every target has its member.
{
	std::size_t missing = std::ranges::size(targets);
	if (missing == 0)
		return;
	document.forEach([&targets, &nameOf, &elementOf, &missing](const ElementView& member)
	{
		for (const auto& target: targets)
		{
			std::optional<ElementView>& element = elementOf(target);
			if (!element.has_value() && nameOf(target) == member.name())
			{
				element = member;
				--missing;
			}
		}
		// Ends the pass before the next member is read.
		return missing != 0;
	});
}


[[nodiscard]] inline DocumentView documentOf(const ElementView& element)
	/// Returns the document of element. Throws Poco::BadCastException unless element is a DOCUMENT.
{
	if (element.type() != ElementType::DOCUMENT)
		throwBadCast(element, "a document");
	return DocumentView(element.value());
}


template <typename T>
[[nodiscard]] T timePointValue(const ElementView& element)
	/// Returns the DATE_TIME element as the time point T, truncated toward zero. Throws
	/// Poco::RangeException if the duration of T cannot hold it.
{
	using Duration = typename T::duration;
	using Factor = std::ratio_divide<std::milli, typename Duration::period>;
	if (element.type() != ElementType::DATE_TIME)
		throwBadCast(element, ValueTraits<Poco::Timestamp>::DESCRIPTION);
	const Poco::Int64 milliseconds = loadInt64(element.value().data());
	// Checked before the conversion, which multiplies by Factor::num.
	if (milliseconds > std::numeric_limits<Poco::Int64>::max() / Factor::num ||
		milliseconds < std::numeric_limits<Poco::Int64>::lowest() / Factor::num)
		throwOutOfRange(element, milliseconds);
	const Poco::Int64 count = std::chrono::duration_cast<std::chrono::duration<Poco::Int64, typename Duration::period>>(
		std::chrono::duration<Poco::Int64, std::milli>(milliseconds)).count();
	if (!std::in_range<typename Duration::rep>(count))
		throwOutOfRange(element, milliseconds);
	return T(Duration(static_cast<typename Duration::rep>(count)));
}


template <typename T>
[[nodiscard]] T elementValue(const ElementView& element)
	/// Returns the value of element for a target of type T whose variable is assigned.
{
	constexpr TargetKind KIND = targetKind<T>();
	if constexpr (KIND == TargetKind::INTEGER)
	{
		// convert() would truncate a DOUBLE.
		if (element.type() != ElementType::INT32 && element.type() != ElementType::INT64)
			throwBadCast(element, "an integer");
		return element.convert<T>();
	}
	else if constexpr (KIND == TargetKind::FLOATING_POINT || KIND == TargetKind::DATE_TIME)
	{
		return element.convert<T>();
	}
	else if constexpr (KIND == TargetKind::TIME_POINT)
	{
		return timePointValue<T>(element);
	}
	else if constexpr (KIND == TargetKind::ELEMENT_VIEW)
	{
		return element;
	}
	else
	{
		static_assert(KIND == TargetKind::BOOL || KIND == TargetKind::EXTRACTED, "elementValue() misses a kind");
		return element.extract<T>();
	}
}


template <typename T>
void readFields(const DocumentView& document, T& object, int depth);
	/// Fills object by the names of its Fields table from the members of document, at depth.


template <typename T>
void readValue(const ElementView& element, T& variable, int depth)
	/// Fills variable, a target other than std::optional, from element of a document at depth.
{
	constexpr TargetKind KIND = targetKind<T>();
	if constexpr (isAssigned(KIND))
	{
		variable = elementValue<T>(element);
	}
	else if constexpr (KIND == TargetKind::BYTES)
	{
		if (element.type() == ElementType::BINARY && element.binarySubtype() != Binary::SUBTYPE_GENERIC)
			throwBadCast(element, "binary data of the generic subtype");
		const auto data = element.extract<std::span<const unsigned char>>();
		variable.resize(data.size());
		// unsigned char may alias the bytes of std::byte.
		std::ranges::copy(data, reinterpret_cast<unsigned char*>(std::ranges::data(variable)));
	}
	else if constexpr (KIND == TargetKind::VECTOR)
	{
		using E = typename T::value_type;
		const ArrayView array = element.extract<ArrayView>();
		const int itemDepth = nestedDepth(depth);
		variable.clear();
		for (const ElementView item: array)
		{
			if constexpr (isAssigned(targetKind<E>()))
				variable.push_back(elementValue<E>(item));
			else
				readValue(item, variable.emplace_back(), itemDepth);
		}
	}
	else
	{
		static_assert(KIND == TargetKind::FIELDS, "readValue() misses a kind");
		const DocumentView document = documentOf(element);
		readFields(document, variable, nestedDepth(depth));
	}
}


template <typename T>
void readMember(const std::optional<ElementView>& element, std::string_view name, T& variable, int depth)
	/// Fills variable from element, the first member name of a document at depth, or handles its absence.
{
	if constexpr (targetKind<T>() == TargetKind::OPTIONAL_VALUE)
	{
		using V = typename T::value_type;
		if (!element.has_value() || element->type() == ElementType::NULL_VALUE)
			variable.reset();
		else if constexpr (isAssigned(targetKind<V>()))
			variable = elementValue<V>(*element);
		else
			readValue(*element, variable.emplace(), depth);
	}
	else
	{
		if (!element.has_value())
			throwNotFound(name);
		readValue(*element, variable, depth);
	}
}


template <typename T, typename C, typename M>
void readField(const std::optional<ElementView>& element, const Field<C, M>& field, T& object, int depth)
{
	static_assert(IsExtractTarget<M>, "every member of a Fields table that extract() reads must satisfy IsExtractTarget");
	readMember(element, field.name.view(), object.*field.member, depth);
}


template <typename T>
void readFields(const DocumentView& document, T& object, int depth)
{
	const auto& table = Fields<T>::value;
	constexpr std::size_t COUNT = std::tuple_size_v<std::remove_cvref_t<decltype(table)>>;
	const std::array<std::string_view, COUNT> names = std::apply([](const auto&... field) { return std::array{field.name.view()...}; }, table);
	std::array<std::optional<ElementView>, COUNT> elements{};
	findMembers(document, std::views::iota(std::size_t{0}, COUNT), [&names](std::size_t index) { return names[index]; },
		[&elements](std::size_t index) -> std::optional<ElementView>& { return elements[index]; });
	std::size_t index = 0;
	std::apply([&elements, &index, &object, depth](const auto&... field) { (readField(elements[index++], field, object, depth), ...); }, table);
}


//
// Read patterns
//
template <FixedString S>
inline constexpr auto PARSED_READ_PATTERN = parseLiteral<S, LiteralSyntax::READ_PATTERN>();
	/// The parse of S as a read pattern; used in constant expressions only.


template <FixedString S>
[[nodiscard]] consteval auto readPatternText()
	/// Returns the bytes of the parse of S as a read pattern: the element headers with the names.
{
	std::array<char, PARSED_READ_PATTERN<S>.bytes().size()> text{};
	std::ranges::copy(PARSED_READ_PATTERN<S>.bytes(), text.begin());
	return text;
}


template <FixedString S>
inline constexpr auto READ_PATTERN_TEXT = readPatternText<S>();
	/// The names of the read pattern S, the only part of it that is used at run time.


[[nodiscard]] constexpr std::size_t nextReadEntry(std::span<const LiteralEvent> events, std::size_t entry) noexcept
	/// Returns the event after the member of a read pattern that starts at the event entry: a
	/// MEMBERS, or an ELEMENT with its VALUE or its nested read pattern.
{
	if (events[entry].kind == LiteralEvent::Kind::MEMBERS)
		return entry + 1;
	const LiteralEvent& value = events[entry + 1];
	// The CLOSE of a nested read pattern is length events after its OPEN.
	return value.kind == LiteralEvent::Kind::OPEN ? entry + value.length + 2 : entry + 2;
}


template <FixedString S, std::size_t OPEN>
[[nodiscard]] consteval std::size_t readEntryCount()
	/// Returns the number of members of the read pattern of S whose OPEN event is at OPEN.
{
	const std::span<const LiteralEvent> events = PARSED_READ_PATTERN<S>.events();
	std::size_t count = 0;
	for (std::size_t entry = OPEN + 1; events[entry].kind != LiteralEvent::Kind::CLOSE; entry = nextReadEntry(events, entry))
		++count;
	return count;
}


template <FixedString S, std::size_t OPEN>
[[nodiscard]] consteval std::array<std::size_t, readEntryCount<S, OPEN>()> readEntries()
	/// Returns the events at which the members of the read pattern of S whose OPEN event is at OPEN start.
{
	const std::span<const LiteralEvent> events = PARSED_READ_PATTERN<S>.events();
	std::array<std::size_t, readEntryCount<S, OPEN>()> entries{};
	std::size_t entry = OPEN + 1;
	for (std::size_t& start: entries)
	{
		start = entry;
		entry = nextReadEntry(events, entry);
	}
	return entries;
}


template <FixedString S, std::size_t OPEN>
inline constexpr auto READ_ENTRIES = readEntries<S, OPEN>();
	/// The members of a read pattern of S; used in constant expressions only.


template <typename T>
inline constexpr bool IS_NAMED_TARGET = false;

template <typename T>
inline constexpr bool IS_NAMED_TARGET<NamedTarget<T>> = true;


template <typename T>
	requires (!IS_NAMED_TARGET<std::remove_const_t<T>>)
[[nodiscard]] T& readTarget(T& target) noexcept
	/// Returns target, the argument of a value placeholder.
{
	return target;
}


template <typename T>
[[nodiscard]] T& readTarget(const NamedTarget<T>& target) noexcept
	/// Returns the target of the argument of a member placeholder.
{
	return target.target;
}


template <std::size_t I, typename... A>
using ReadTargetType = std::remove_reference_t<decltype(readTarget(std::declval<ArgumentType<I, A...>>()))>;
	/// The type of the target of argument I of a read pattern with the arguments A.


template <FixedString S, std::size_t ENTRY>
[[nodiscard]] consteval std::size_t readEntryArgument()
	/// Returns the placeholder of the member of S that starts at the event ENTRY, which is not a nested read pattern.
{
	const std::span<const LiteralEvent> events = PARSED_READ_PATTERN<S>.events();
	return events[ENTRY].kind == LiteralEvent::Kind::MEMBERS ? events[ENTRY].index : events[ENTRY + 1].index;
}


template <FixedString S, std::size_t ENTRY>
[[nodiscard]] consteval bool isReadGroup()
	/// Returns true if the member of S that starts at the event ENTRY is a nested read pattern, whose OPEN follows.
{
	const std::span<const LiteralEvent> events = PARSED_READ_PATTERN<S>.events();
	return events[ENTRY].kind == LiteralEvent::Kind::ELEMENT && events[ENTRY + 1].kind == LiteralEvent::Kind::OPEN;
}


template <FixedString S, std::size_t OPEN, typename... A>
[[nodiscard]] consteval bool isOptionalGroup();
	/// Returns true if the read pattern of S whose OPEN event is at OPEN has targets and, with the
	/// arguments A, all of them are std::optional, at every level.


template <FixedString S, std::size_t OPEN>
[[nodiscard]] consteval bool hasReadTargets()
	/// Returns true if the read pattern of S whose OPEN event is at OPEN has a placeholder, at any level.
{
	const std::span<const LiteralEvent> events = PARSED_READ_PATTERN<S>.events();
	return std::ranges::any_of(events.subspan(OPEN + 1, events[OPEN].length - 1),
		[](const LiteralEvent& event) { return event.kind == LiteralEvent::Kind::VALUE || event.kind == LiteralEvent::Kind::MEMBERS; });
}


template <FixedString S, std::size_t ENTRY, typename... A>
[[nodiscard]] consteval bool isOptionalEntry()
	/// Returns true if the member of S that starts at the event ENTRY has a std::optional target, or is a group
	/// that is optional or has no targets.
{
	if constexpr (isReadGroup<S, ENTRY>())
		return !hasReadTargets<S, ENTRY + 1>() || isOptionalGroup<S, ENTRY + 1, A...>();
	else
		return IS_OPTIONAL<std::remove_const_t<ReadTargetType<readEntryArgument<S, ENTRY>(), A...>>>;
}


template <FixedString S, std::size_t OPEN, typename... A>
consteval bool isOptionalGroup()
{
	return []<std::size_t... I>(std::index_sequence<I...>)
	{
		return hasReadTargets<S, OPEN>() && (isOptionalEntry<S, READ_ENTRIES<S, OPEN>[I], A...>() && ...);
	}(std::make_index_sequence<READ_ENTRIES<S, OPEN>.size()>());
}


template <std::size_t ARGUMENT, std::size_t LINE, std::size_t COLUMN, bool VALID>
consteval void checkValueTarget()
	/// Fails the compilation unless VALID; ARGUMENT counts from 1.
{
	static_assert(VALID, "the ARGUMENT of the value placeholder at LINE and COLUMN of a read pattern is not a non-const lvalue of a type that satisfies IsExtractTarget");
}


template <std::size_t ARGUMENT, std::size_t LINE, std::size_t COLUMN, bool VALID>
consteval void checkMemberTarget()
	/// Fails the compilation unless VALID; ARGUMENT counts from 1.
{
	static_assert(VALID, "the ARGUMENT of the member placeholder at LINE and COLUMN of a read pattern is not a result of member()");
}


template <FixedString S, std::size_t I, typename A>
[[nodiscard]] consteval bool checkTarget()
	/// Fails the compilation unless A, as bound, is an argument of placeholder I of the read pattern S; returns true otherwise.
{
	// The position of a placeholder costs a pass over the text: computed for an error only.
	if constexpr (isMemberPlaceholder<S, I>())
	{
		constexpr bool VALID = IS_NAMED_TARGET<std::remove_cvref_t<A>>;
		if constexpr (!VALID)
		{
			constexpr LiteralPosition POSITION = literalPosition(S.view(), PARSED_READ_PATTERN<S>.placeholders()[I]);
			checkMemberTarget<I + 1, POSITION.line, POSITION.column, VALID>();
		}
		return VALID;
	}
	else
	{
		constexpr bool VALID = std::is_lvalue_reference_v<A> && IsExtractTarget<std::remove_reference_t<A>>;
		if constexpr (!VALID)
		{
			constexpr LiteralPosition POSITION = literalPosition(S.view(), PARSED_READ_PATTERN<S>.placeholders()[I]);
			checkValueTarget<I + 1, POSITION.line, POSITION.column, VALID>();
		}
		return VALID;
	}
}


template <FixedString S, typename... A>
[[nodiscard]] consteval bool checkTargets()
	/// Fails the compilation unless S is a read pattern and A, as bound, are the arguments of its placeholders;
	/// returns true otherwise.
{
	constexpr LiteralError CODE = PARSED_READ_PATTERN<S>.error();
	if constexpr (CODE != LiteralError::NONE)
	{
		constexpr LiteralPosition POSITION = literalPosition(S.view(), PARSED_READ_PATTERN<S>.errorOffset());
		reportLiteralError<CODE, POSITION.line, POSITION.column>();
		return false;
	}
	else
	{
		constexpr std::size_t PLACEHOLDERS = PARSED_READ_PATTERN<S>.placeholders().size();
		checkPlaceholderCount<PLACEHOLDERS, sizeof...(A)>();
		if constexpr (PLACEHOLDERS != sizeof...(A))
		{
			return false;
		}
		else
		{
			return []<std::size_t... I>(std::index_sequence<I...>)
			{
				return (checkTarget<S, I, std::tuple_element_t<I, std::tuple<A...>>>() && ...);
			}(std::index_sequence_for<A...>{});
		}
	}
}


template <FixedString S, std::size_t ENTRY, typename... A>
[[nodiscard]] std::string_view readEntryName(const std::tuple<A...>& arguments) noexcept
	/// Returns the name of the member of S that starts at the event ENTRY.
{
	constexpr LiteralEvent EVENT = PARSED_READ_PATTERN<S>.events()[ENTRY];
	if constexpr (EVENT.kind == LiteralEvent::Kind::MEMBERS)
	{
		return std::get<EVENT.index>(arguments).name;
	}
	else
	{
		// Without the type and the terminator of the element header.
		return std::string_view(READ_PATTERN_TEXT<S>.data(), READ_PATTERN_TEXT<S>.size()).substr(EVENT.offset + 1, EVENT.length - 2);
	}
}


template <FixedString S, std::size_t OPEN, typename... A>
void resetGroup(const std::tuple<A...>& arguments)
	/// Resets the targets of the optional group of S whose OPEN event is at OPEN.
{
	[&]<std::size_t... I>(std::index_sequence<I...>)
	{
		([&]
		{
			constexpr std::size_t ENTRY = READ_ENTRIES<S, OPEN>[I];
			if constexpr (isReadGroup<S, ENTRY>())
				resetGroup<S, ENTRY + 1>(arguments);
			else
				readTarget(std::get<readEntryArgument<S, ENTRY>()>(arguments)).reset();
		}(), ...);
	}(std::make_index_sequence<READ_ENTRIES<S, OPEN>.size()>());
}


template <FixedString S, std::size_t OPEN, typename... A>
void readGroup(const DocumentView& document, const std::tuple<A...>& arguments, int depth);
	/// Fills the targets of the read pattern of S whose OPEN event is at OPEN from the members of document at depth.


template <FixedString S, std::size_t OPEN, typename... A>
void readGroupMember(const std::optional<ElementView>& element, std::string_view name, const std::tuple<A...>& arguments, int depth)
	/// Fills the targets of the nested read pattern of S whose OPEN event is at OPEN from element, the first member
	/// name of a document at depth, or handles its absence.
{
	if constexpr (isOptionalGroup<S, OPEN, A...>())
	{
		if (!element.has_value() || element->type() == ElementType::NULL_VALUE)
		{
			resetGroup<S, OPEN>(arguments);
			return;
		}
	}
	else if (!element.has_value())
	{
		throwNotFound(name);
	}
	readGroup<S, OPEN>(documentOf(*element), arguments, nestedDepth(depth));
}


template <FixedString S, std::size_t ENTRY, typename... A>
void readEntry(const std::optional<ElementView>& element, std::string_view name, const std::tuple<A...>& arguments, int depth)
	/// Fills the targets of the member of S that starts at the event ENTRY from element, the first member name of a
	/// document at depth.
{
	if constexpr (isReadGroup<S, ENTRY>())
		readGroupMember<S, ENTRY + 1>(element, name, arguments, depth);
	else
		readMember(element, name, readTarget(std::get<readEntryArgument<S, ENTRY>()>(arguments)), depth);
}


template <FixedString S, std::size_t OPEN, typename... A>
void readGroup(const DocumentView& document, const std::tuple<A...>& arguments, int depth)
{
	constexpr std::size_t COUNT = READ_ENTRIES<S, OPEN>.size();
	const std::array<std::string_view, COUNT> names = [&]<std::size_t... I>(std::index_sequence<I...>)
	{
		return std::array<std::string_view, COUNT>{readEntryName<S, READ_ENTRIES<S, OPEN>[I]>(arguments)...};
	}(std::make_index_sequence<COUNT>());
	std::array<std::optional<ElementView>, COUNT> elements{};
	findMembers(document, std::views::iota(std::size_t{0}, COUNT), [&names](std::size_t index) { return names[index]; },
		[&elements](std::size_t index) -> std::optional<ElementView>& { return elements[index]; });
	[&]<std::size_t... I>(std::index_sequence<I...>)
	{
		(readEntry<S, READ_ENTRIES<S, OPEN>[I]>(elements[I], names[I], arguments, depth), ...);
	}(std::make_index_sequence<COUNT>());
}


template <FixedString S, typename... A>
void readPattern(const DocumentView& document, const std::tuple<A...>& arguments)
	/// Fills the targets arguments of the read pattern S from the members of document.
{
	if constexpr (checkTargets<S, A...>())
		readGroup<S, 0>(document, arguments, 0);
}


template <typename B>
void readLiteral(const DocumentView& document, const B& pattern)
	/// Fills the targets of pattern, a Literal or BoundLiteral, from the members of document.
{
	readPattern<LiteralTraits<B>::TEXT>(document, Access::literalArguments(pattern));
}


inline void readLiteral(const DocumentView&, const InvalidLiteral&)
	/// Reads nothing: the error of the literal is reported.
{
}


} // namespace Impl


template <typename B>
	requires IsDocumentLiteral<const B&>
void extract(const DocumentView& document, const B& pattern)
{
	Impl::readLiteral(document, pattern);
}


template <typename T>
	requires (Impl::targetKind<T>() == Impl::TargetKind::FIELDS)
void extract(const DocumentView& document, T& object)
{
	Impl::readFields(document, object, 0);
}


template <typename T>
Impl::NamedTarget<T> member(std::string_view name, T& target) noexcept
{
	static_assert(IsExtractTarget<T>, "member() requires a target that extract() fills: a non-const lvalue of a type that satisfies IsExtractTarget");
	return {name, target};
}


} // namespace Poco::BSON


#endif // BSON_Extract_INCLUDED
