//
// Literal.h
//
// Library: BSON
// Package: BSON
// Module:  Literal
//
// Definition of the BSON literals: Literal, BoundLiteral and the _bson operator.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_Literal_INCLUDED
#define BSON_Literal_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/ArrayIndex.h"
#include "Poco/BSON/Builder.h"
#include "Poco/BSON/ElementName.h"
#include "Poco/BSON/FixedString.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/LiteralEvent.h"
#include "Poco/BSON/LiteralParser.h"
#include "Poco/BSON/LiteralPlanner.h"
#include "Poco/BSON/Value.h"
#include "Poco/BSON/WriteContext.h"
#include "Poco/BSON/Writer.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <ranges>
#include <span>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>


namespace Poco::BSON {


namespace Impl {
	// Used by the BSON literals: no part of the public interface.


struct InvalidLiteral
	/// The type of a malformed literal, after its error is reported. It is accepted wherever a
	/// literal is, so that the error is the only one.
{
	InvalidLiteral() = default;

	template <typename... A>
	[[nodiscard]] constexpr InvalidLiteral operator () (A&&...) const noexcept;
};


template <FixedString S, LiteralSyntax SYNTAX>
[[nodiscard]] consteval auto parseLiteral();
	/// Returns the parser of S in SYNTAX, with the capacities that S needs.

template <FixedString S>
inline constexpr auto PARSED_LITERAL = parseLiteral<S, LiteralSyntax::LITERAL>();
	/// The parse of S; used in constant expressions only.


} // namespace Impl


template <Impl::FixedString S>
class Literal
	/// The type of "..."_bson: empty; the text, its parse and its plans are in the type.
{
public:
	static_assert(Impl::PARSED_LITERAL<S>.error() == Impl::LiteralError::NONE,
		"a BSON literal type requires valid literal text: use the _bson operator, which reports the error with its line and column");

	Literal() = default;

	static constexpr Impl::LiteralForm FORM = Impl::PARSED_LITERAL<S>.form();
		/// Whether the literal is a document or an array.

	static constexpr std::size_t PLACEHOLDERS = Impl::PARSED_LITERAL<S>.placeholders().size();
		/// The number of ? placeholders.

	[[nodiscard]] constexpr Literal operator () () const noexcept;
		/// Returns the literal, which must have no placeholders.

	template <typename... A>
	[[nodiscard]] constexpr BoundLiteral<Literal, A...> operator () (A&&... arguments) const;
		/// Binds the arguments to the placeholders in order; their number must equal PLACEHOLDERS.
		/// Lvalues are referred to, rvalues moved in; the arguments are checked where the literal
		/// is written.
};


template <typename L, typename... A>
class BoundLiteral
	/// A literal with its arguments, std::tuple<A...>, at least one: A is T& for an lvalue, T for
	/// an rvalue. A bound literal must not outlive the lvalues it refers to.
{
public:
	BoundLiteral() = delete;

	BoundLiteral(const BoundLiteral&) = default;
	BoundLiteral(BoundLiteral&&) noexcept(std::is_nothrow_move_constructible_v<std::tuple<A...>>) = default;

	BoundLiteral& operator = (const BoundLiteral&) = delete;
	BoundLiteral& operator = (BoundLiteral&&) = delete;
		// Deleted: std::tuple<T&> assigns through the references, not to them.

	~BoundLiteral() = default;

private:
	constexpr explicit BoundLiteral(A&&... arguments);

	std::tuple<A...> _arguments;

	friend L;
	friend struct Impl::Access;
};


template <typename B>
concept IsDocumentLiteral = Impl::LiteralTraits<std::remove_cvref_t<B>>::IS_LITERAL &&
	Impl::LiteralTraits<std::remove_cvref_t<B>>::IS_DOCUMENT;
	/// A Literal or BoundLiteral of the document form.

template <typename B>
concept IsArrayLiteral = Impl::LiteralTraits<std::remove_cvref_t<B>>::IS_LITERAL &&
	!Impl::LiteralTraits<std::remove_cvref_t<B>>::IS_DOCUMENT;
	/// A Literal or BoundLiteral of the array form.


inline namespace Literals {


template <Impl::FixedString S>
consteval auto operator ""_bson();
	/// Returns the Literal of the text S. A malformed text does not compile; the error, line and
	/// column are the template arguments of Impl::reportLiteralError() in the message.


} // namespace Literals


namespace Impl {


//
// Plans
//
template <typename T>
[[nodiscard]] constexpr ArgumentInfo argumentInfo();
	/// Returns the ArgumentInfo of an argument of type T, as it is read when written.

template <std::size_t I, typename... A>
using ArgumentType = decltype(std::get<I>(std::declval<const std::tuple<A...>&>()));
	/// The type of argument I of a BoundLiteral with the arguments A, as it is written.

template <FixedString S, LiteralMode MODE, typename... A>
[[nodiscard]] consteval auto buildPlan();
	/// Returns the plan of S in MODE for the arguments A, in arrays of the capacities of planCapacities().

template <FixedString S, LiteralMode MODE, typename... A>
[[nodiscard]] consteval auto planLiteral();
	/// Returns the plan of S in MODE for the arguments A, in arrays of its size.

template <FixedString S, LiteralMode MODE, typename... A>
inline constexpr auto LITERAL_PLAN = planLiteral<S, MODE, A...>();
	/// The plan of S in MODE for the arguments A; used in constant expressions only.

template <FixedString S, LiteralMode MODE, typename... A>
inline constexpr auto LITERAL_PLAN_TEXT = LITERAL_PLAN<S, MODE, A...>.text;
	/// The text of the plan, the only part of a literal that is used at run time.


template <FixedString S>
struct LiteralTraits<Literal<S>>
{
	static constexpr auto TEXT = S;
		/// The text of the literal.
	static constexpr bool IS_LITERAL = true;
	static constexpr bool IS_DOCUMENT = Literal<S>::FORM == LiteralForm::DOCUMENT;
	static constexpr std::optional<std::size_t> FIXED_SIZE = LITERAL_PLAN<S, LiteralMode::VALUE>.constantSize;
};


template <FixedString S, typename... A>
struct LiteralTraits<BoundLiteral<Literal<S>, A...>>
{
	static constexpr auto TEXT = S;
		/// The text of the literal.
	static constexpr bool IS_LITERAL = true;
	static constexpr bool IS_DOCUMENT = Literal<S>::FORM == LiteralForm::DOCUMENT;
	static constexpr std::optional<std::size_t> FIXED_SIZE = LITERAL_PLAN<S, LiteralMode::VALUE, A...>.constantSize;
};


template <>
struct LiteralTraits<InvalidLiteral>
{
	static constexpr bool IS_LITERAL = true;
	static constexpr bool IS_DOCUMENT = true;
	static constexpr std::optional<std::size_t> FIXED_SIZE = std::nullopt;
};


//
// Argument checks
//
template <std::size_t PLACEHOLDERS, std::size_t ARGUMENTS>
consteval void checkPlaceholderCount();
	/// Fails the compilation unless the numbers are equal.

template <std::size_t ARGUMENT, std::size_t LINE, std::size_t COLUMN, bool VALID>
consteval void checkValueArgument();
	/// Fails the compilation unless VALID; ARGUMENT counts from 1.

template <std::size_t ARGUMENT, std::size_t LINE, std::size_t COLUMN, bool LITERAL_RANGE, bool VALID>
consteval void checkMemberArgument();
	/// Fails the compilation if LITERAL_RANGE or unless VALID; ARGUMENT counts from 1.

template <FixedString S, typename... A>
[[nodiscard]] consteval bool checkArguments();
	/// Fails the compilation unless A are the arguments of the placeholders of S; returns true otherwise.


template <FixedString S, LiteralMode MODE, typename... A>
void writePlan(WriteContext& context, const std::tuple<A...>& arguments, int base);
	/// Appends the literal S with arguments in MODE, its outermost document or array at the level base.

template <LiteralMode MODE, typename B>
void writeLiteralAt(WriteContext& context, const B& literal, int base);
	/// Appends literal, a Literal or BoundLiteral, in MODE, its outermost document or array at the level base.

template <LiteralMode MODE>
void writeLiteralAt(WriteContext& context, const InvalidLiteral& literal, int base);
	/// Appends nothing: the error of the literal is reported.


//
// inlines
//
template <typename... A>
constexpr InvalidLiteral InvalidLiteral::operator () (A&&...) const noexcept
{
	return {};
}


template <FixedString S, LiteralSyntax SYNTAX>
consteval auto parseLiteral()
{
	constexpr CountingLiteralParser COUNTED(S.view(), SYNTAX);
	return LiteralParser<COUNTED.used()>(COUNTED);
}


template <typename T>
constexpr ArgumentInfo argumentInfo()
{
	constexpr ValueKind KIND = valueKind<T>();
	constexpr std::optional<ElementType> TYPE = fixedElementType<T>();
	constexpr std::optional<std::size_t> SIZE = fixedValueSize<T>();
	ArgumentInfo info;
	info.omittable = KIND == ValueKind::OPTIONAL_VALUE || KIND == ValueKind::CONDITIONAL;
	if (!info.omittable)
	{
		info.type = TYPE;
		info.size = SIZE;
	}
	if (KIND == ValueKind::LITERAL_DOCUMENT && SIZE.has_value())
		info.membersSize = *SIZE - MIN_DOCUMENT_SIZE;
	return info;
}


template <FixedString S, LiteralMode MODE, typename... A>
consteval auto buildPlan()
{
	constexpr PlanCapacities CAPACITIES = planCapacities(PARSED_LITERAL<S>.used());
	std::array<ArgumentInfo, sizeof...(A)> arguments;
	[&arguments]<std::size_t... I>(std::index_sequence<I...>)
	{
		((arguments[I] = argumentInfo<ArgumentType<I, A...>>()), ...);
	}(std::index_sequence_for<A...>{});
	return LiteralPlanner<CAPACITIES>::plan(PARSED_LITERAL<S>.bytes(), PARSED_LITERAL<S>.events(), arguments, MODE);
}


template <FixedString S, LiteralMode MODE, typename... A>
consteval auto planLiteral()
{
	constexpr auto BUILT = buildPlan<S, MODE, A...>();
	LiteralPlan<BUILT.textSize, BUILT.stepCount> plan;
	std::ranges::copy_n(BUILT.text.begin(), BUILT.textSize, plan.text.begin());
	std::ranges::copy_n(BUILT.steps.begin(), BUILT.stepCount, plan.steps.begin());
	plan.textSize = BUILT.textSize;
	plan.stepCount = BUILT.stepCount;
	plan.marks = BUILT.marks;
	plan.indexes = BUILT.indexes;
	plan.constantSize = BUILT.constantSize;
	return plan;
}


template <std::size_t PLACEHOLDERS, std::size_t ARGUMENTS>
consteval void checkPlaceholderCount()
{
	static_assert(PLACEHOLDERS == ARGUMENTS, "the number of ARGUMENTS of a BSON literal differs from its number of ? PLACEHOLDERS");
}


template <std::size_t ARGUMENT, std::size_t LINE, std::size_t COLUMN, bool VALID>
consteval void checkValueArgument()
{
	static_assert(VALID, "the ARGUMENT of the value placeholder at LINE and COLUMN of a BSON literal does not satisfy IsValue; an in-place "
		"callable takes SubDocument& or SubArray&, not auto&");
}


template <std::size_t ARGUMENT, std::size_t LINE, std::size_t COLUMN, bool LITERAL_RANGE, bool VALID>
consteval void checkMemberArgument()
{
	static_assert(!LITERAL_RANGE, "the ARGUMENT of the member placeholder at LINE and COLUMN of a BSON literal is a range of "
		"literals, which repeats their names: members with names known at run time come from a range of pairs or an in-place "
		"document callable");
	static_assert(LITERAL_RANGE || VALID, "the ARGUMENT of the member placeholder at LINE and COLUMN of a BSON literal does not "
		"satisfy IsDocumentSource; an in-place document callable takes SubDocument&, not auto&");
}


template <typename T>
[[nodiscard]] consteval bool isLiteralRange()
	/// Returns true for a range of literals.
{
	using R = std::remove_reference_t<T>&;
	if constexpr (std::ranges::input_range<R>)
		return LiteralTraits<std::remove_cvref_t<std::ranges::range_value_t<R>>>::IS_LITERAL;
	else
		return false;
}


template <FixedString S, std::size_t I>
[[nodiscard]] consteval bool isMemberPlaceholder()
	/// Returns true if placeholder I of S is a member placeholder.
{
	for (const LiteralEvent& event: PARSED_LITERAL<S>.events())
	{
		if ((event.kind == LiteralEvent::Kind::VALUE || event.kind == LiteralEvent::Kind::MEMBERS) && event.index == I)
			return event.kind == LiteralEvent::Kind::MEMBERS;
	}
	return false;
}


template <FixedString S, std::size_t I, typename T>
[[nodiscard]] consteval bool checkArgument()
	/// Fails the compilation unless T is an argument of placeholder I of S; returns true otherwise.
{
	static_assert(rejectNullopt<T>());
	if constexpr (std::is_same_v<std::remove_cvref_t<T>, std::nullopt_t>)
	{
		return false;
	}
	else
	{
		// The position of a placeholder costs a pass over the text: computed for an error only.
		if constexpr (isMemberPlaceholder<S, I>())
		{
			constexpr bool LITERAL_RANGE = isLiteralRange<T>();
			constexpr bool VALID = isDocumentSource<T>();
			if constexpr (LITERAL_RANGE || !VALID)
			{
				constexpr LiteralPosition POSITION = literalPosition(S.view(), PARSED_LITERAL<S>.placeholders()[I]);
				checkMemberArgument<I + 1, POSITION.line, POSITION.column, LITERAL_RANGE, VALID>();
			}
			return VALID;
		}
		else
		{
			constexpr bool VALID = isValue<T>();
			if constexpr (!VALID)
			{
				constexpr LiteralPosition POSITION = literalPosition(S.view(), PARSED_LITERAL<S>.placeholders()[I]);
				checkValueArgument<I + 1, POSITION.line, POSITION.column, VALID>();
			}
			return VALID;
		}
	}
}


template <FixedString S, typename... A>
consteval bool checkArguments()
{
	constexpr std::size_t PLACEHOLDERS = PARSED_LITERAL<S>.placeholders().size();
	checkPlaceholderCount<PLACEHOLDERS, sizeof...(A)>();
	if constexpr (PLACEHOLDERS != sizeof...(A))
	{
		return false;
	}
	else
	{
		return []<std::size_t... I>(std::index_sequence<I...>)
		{
			return (checkArgument<S, I, ArgumentType<I, A...>>() && ...);
		}(std::index_sequence_for<A...>{});
	}
}


template <typename V, typename F>
void writePresent(V& value, F&& write)
	/// Calls write() with the content of value, a std::optional or when() of a value, if it has one.
{
	if constexpr (IS_OPTIONAL<std::remove_cvref_t<V>>)
	{
		if (value.has_value())
			write(*value);
	}
	else if (value.condition)
	{
		if constexpr (std::remove_cvref_t<V>::LAZY)
			write(std::invoke(value.value));
		else
			write(value.value);
	}
}


template <FixedString S, LiteralMode MODE, typename... A>
void writePlan(WriteContext& context, const std::tuple<A...>& arguments, int base)
{
	if constexpr (checkArguments<S, A...>())
	{
		// Copies, so that the plan and the parse have no storage, also without optimisation.
		constexpr int DEPTH = PARSED_LITERAL<S>.maxDepth();
		constexpr std::size_t MARKS = LITERAL_PLAN<S, MODE, A...>.marks;
		constexpr std::size_t INDEXES = LITERAL_PLAN<S, MODE, A...>.indexes;
		constexpr std::size_t STEPS = LITERAL_PLAN<S, MODE, A...>.stepCount;
		reachLevel(base + DEPTH);
		const int level = context.level;
		[[maybe_unused]] std::array<std::size_t, MARKS> starts {};
		[[maybe_unused]] std::array<ArrayIndex, INDEXES> indexes;
		[[maybe_unused]] const char* pText = LITERAL_PLAN_TEXT<S, MODE, A...>.data();
		// One function per plan: each step is expanded in place.
		const auto writeSteps = [&]<std::size_t BEGIN, std::size_t... I>(std::index_sequence<I...>)
		{
			([&]
			{
				constexpr PlanStep STEP = LITERAL_PLAN<S, MODE, A...>.steps[BEGIN + I];
				if constexpr (STEP.kind == PlanStepKind::COPY)
				{
					context.writer.appendRaw(std::span<const char>(pText + STEP.offset, STEP.length));
				}
				else if constexpr (STEP.kind == PlanStepKind::MARK)
				{
					starts[STEP.slot] = context.writer.size() - STEP.offset;
				}
				else if constexpr (STEP.kind == PlanStepKind::END)
				{
					context.writer.endDocument(starts[STEP.slot]);
				}
				else if constexpr (STEP.kind == PlanStepKind::INDEX)
				{
					context.writer.appendRaw(indexes[STEP.slot].name());
					context.writer.appendByte('\0');
					indexes[STEP.slot].next();
				}
				else
				{
					context.level = base + STEP.level;
					auto&& argument = std::get<STEP.argument>(arguments);
					const auto writeNamed = [&](auto&& value)
					{
						if constexpr (STEP.indexed)
						{
							writeValue(context, indexes[STEP.slot].elementName(), value);
							indexes[STEP.slot].next();
						}
						else
						{
							writeValue(context, uncheckedName(std::string_view(pText + STEP.offset, STEP.length)), value);
						}
					};
					if constexpr (STEP.kind == PlanStepKind::VALUE)
						writeNamed(argument);
					else if constexpr (STEP.kind == PlanStepKind::VALUE_BODY)
						writeValueBody(context, argument);
					else if constexpr (STEP.kind == PlanStepKind::OMITTABLE)
						writePresent(argument, writeNamed);
					else
						writeDocumentSource(context, argument);
				}
			}(), ...);
		};
		// Longer plans in chunks: Clang 16 limits a fold expression to 256 operands.
		constexpr std::size_t CHUNK = 128;
		if constexpr (STEPS <= CHUNK)
		{
			writeSteps.template operator()<0>(std::make_index_sequence<STEPS>{});
		}
		else
		{
			[&]<std::size_t... C>(std::index_sequence<C...>)
			{
				(writeSteps.template operator()<C * CHUNK>(std::make_index_sequence<STEPS - C * CHUNK < CHUNK ? STEPS - C * CHUNK : CHUNK>{}), ...);
			}(std::make_index_sequence<(STEPS + CHUNK - 1) / CHUNK>{});
		}
		context.level = level;
	}
}


template <LiteralMode MODE, typename B>
void writeLiteralAt(WriteContext& context, const B& literal, int base)
{
	writePlan<LiteralTraits<B>::TEXT, MODE>(context, Access::literalArguments(literal), base);
}


template <LiteralMode MODE>
void writeLiteralAt(WriteContext&, const InvalidLiteral&, int)
{
}


template <typename B>
void writeLiteralDocument(WriteContext& context, const B& literal)
{
	writeLiteralAt<LiteralMode::VALUE>(context, literal, 0);
}


template <LiteralMode MODE, typename B>
void writeLiteral(WriteContext& context, const B& literal)
{
	writeLiteralAt<MODE>(context, literal, MODE == LiteralMode::VALUE ? context.level + 1 : context.level);
}


template <typename B>
inline decltype(auto) Access::literalArguments(const B& literal) noexcept
{
	if constexpr (std::is_same_v<B, Literal<LiteralTraits<B>::TEXT>>)
		return std::tuple<>();
	else
		return (literal._arguments);
}


} // namespace Impl


template <Impl::FixedString S>
constexpr Literal<S> Literal<S>::operator () () const noexcept
{
	Impl::checkPlaceholderCount<PLACEHOLDERS, 0>();
	return *this;
}


template <Impl::FixedString S>
template <typename... A>
constexpr BoundLiteral<Literal<S>, A...> Literal<S>::operator () (A&&... arguments) const
{
	Impl::checkPlaceholderCount<PLACEHOLDERS, sizeof...(A)>();
	return BoundLiteral<Literal, A...>(std::forward<A>(arguments)...);
}


template <typename L, typename... A>
constexpr BoundLiteral<L, A...>::BoundLiteral(A&&... arguments):
	_arguments(std::forward<A>(arguments)...)
{
}


inline namespace Literals {


template <Impl::FixedString S>
consteval auto operator ""_bson()
{
	constexpr Impl::LiteralError CODE = Impl::PARSED_LITERAL<S>.error();
	if constexpr (CODE == Impl::LiteralError::NONE)
	{
		return Literal<S>();
	}
	else
	{
		constexpr Impl::LiteralPosition POSITION = Impl::literalPosition(S.view(), Impl::PARSED_LITERAL<S>.errorOffset());
		Impl::reportLiteralError<CODE, POSITION.line, POSITION.column>();
		return Impl::InvalidLiteral();
	}
}


} // namespace Literals


} // namespace Poco::BSON


#endif // BSON_Literal_INCLUDED
