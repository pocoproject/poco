//
// LiteralPlanner.h
//
// Library: BSON
// Package: BSON
// Module:  LiteralPlanner
//
// The constexpr planner that turns a parsed BSON literal into the steps that write it.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef BSON_LiteralPlanner_INCLUDED
#define BSON_LiteralPlanner_INCLUDED


#include "Poco/BSON/BSON.h"
#include "Poco/BSON/FixedString.h"
#include "Poco/BSON/Format.h"
#include "Poco/BSON/LiteralEvent.h"
#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <span>


namespace Poco::BSON::Impl {
	// Used by the BSON literals: no part of the public interface.


struct ArgumentInfo
	/// What a plan needs to know of the argument of a placeholder.
{
	bool omittable = false;
		/// A std::optional or when() of a value, written only if present.
	std::optional<ElementType> type;
		/// The element type of every value of the argument.
	std::optional<std::size_t> size;
		/// The size of every value of the argument.
	std::optional<std::size_t> membersSize;
		/// The size of the members of every value, as a member source.
};


enum class PlanStepKind: unsigned char
	/// What a step of a plan writes.
{
	COPY,       /// constant bytes of the plan text
	MARK,       /// records the start of a container whose size is known at run time
	END,        /// the terminator and the size of that container
	INDEX,      /// the current name of a renumbered array, then advances its index
	VALUE,      /// a value with its element header
	VALUE_BODY, /// a value after its element header
	OMITTABLE,  /// a std::optional or when() of a value with its element header, if present
	MEMBERS     /// the members of a member source
};


struct PlanStep
	/// A step of a plan.
{
	PlanStepKind kind = PlanStepKind::COPY;
	std::size_t offset = 0;   /// COPY: in the plan text; MARK: of the size field, back from the end of the bytes; VALUE, OMITTABLE: of the name in the plan text
	std::size_t length = 0;   /// COPY: of the bytes; VALUE, OMITTABLE: of the name
	std::size_t slot = 0;     /// MARK, END: the start of the container; INDEX and indexed names: the index of the array
	std::size_t argument = 0; /// VALUE, VALUE_BODY, OMITTABLE, MEMBERS: the placeholder
	int level = 0;            /// VALUE, VALUE_BODY, OMITTABLE, MEMBERS: the level of the container in the literal
	bool indexed = false;     /// VALUE, OMITTABLE: the name is the current one of the array slot
};


template <std::size_t TEXT, std::size_t STEPS>
struct LiteralPlan
	/// The steps that write a literal and the text they copy.
{
	std::array<char, TEXT> text {};
	std::array<PlanStep, STEPS> steps {};
	std::size_t textSize = 0;
	std::size_t stepCount = 0;
	std::size_t marks = 0;                   /// the containers whose sizes are known at run time
	std::size_t indexes = 0;                 /// the renumbered arrays
	std::optional<std::size_t> constantSize; /// the size of the bytes written, if every value has it
};


struct PlanCapacities
	/// The capacities of a LiteralPlanner.
{
	std::size_t text = 0;       /// the bytes of the plan text
	std::size_t steps = 0;
	std::size_t containers = 0; /// the documents and arrays
};


[[nodiscard]] constexpr PlanCapacities planCapacities(const LiteralCapacities& parsed) noexcept;
	/// Returns the capacities of a LiteralPlanner for a parse that used parsed (LiteralParser::used()).


template <PlanCapacities C>
class LiteralPlanner
	/// Turns the events of a parsed literal and the arguments of its placeholders into the plan that
	/// writes it. The size field of a container whose parts all have a fixed size is constant.
	/// An array with an omittable element gets the names of all its elements at run time.
	/// constexpr, also at run time with the capacities of planCapacities().
{
public:
	LiteralPlanner() = delete;

	[[nodiscard]] static constexpr LiteralPlan<C.text, C.steps> plan(std::span<const char> bytes, std::span<const LiteralEvent> events,
		std::span<const ArgumentInfo> arguments, LiteralMode mode);
		/// Returns the plan of the parse bytes and events for the arguments of the placeholders. A
		/// literal without placeholders in the mode VALUE is one COPY of its BSON.

private:
	struct Container
		// What the plan writes for a document or array of the literal.
	{
		std::size_t size = 0;      // if it is constant
		bool dynamic = false;      // the size is known at run time
		bool renumbered = false;   // the element names are written at run time
		std::size_t mark = 0;      // the slot of the start, if dynamic
		std::size_t index = 0;     // the slot of the ArrayIndex, if renumbered
		std::size_t sizeField = 0; // the size field in the plan text, if dynamic
	};

	[[nodiscard]] constexpr ArgumentInfo argument(std::size_t placeholder) const noexcept;
	[[nodiscard]] constexpr Container& current() noexcept;
	[[nodiscard]] constexpr bool skipped(const LiteralEvent& event) const noexcept;
		// Returns true for the outermost document in the mode SPLICE.

	constexpr LiteralPlanner(LiteralPlan<C.text, C.steps>& plan, std::span<const char> bytes, std::span<const LiteralEvent> events,
		std::span<const ArgumentInfo> arguments, LiteralMode mode);
		// Builds the plan in plan, which is empty.

	constexpr void measure(const LiteralEvent& event);
	constexpr void addSize(std::size_t size) noexcept;
	constexpr void assignSlots() noexcept;
	constexpr void emit(const LiteralEvent& event);
	constexpr void emitOpen(const LiteralEvent& event);
	constexpr void emitClose(const LiteralEvent& event);
	constexpr void emitElement(const LiteralEvent& event);
	constexpr void emitValue(const LiteralEvent& event);
	constexpr void appendText(std::span<const char> bytes);
	constexpr void appendText(char c);
	constexpr void flush();
		// Adds a COPY of the text since the last one and the MARK steps of its size fields.
	constexpr void addStep(const PlanStep& step);

	LiteralPlan<C.text, C.steps>& _plan;
	std::span<const char> _bytes;
	std::span<const ArgumentInfo> _arguments;
	LiteralMode _mode = LiteralMode::VALUE;
	std::array<Container, C.containers> _containers {};
	std::size_t _containerCount = 0;
	std::array<std::size_t, MAX_LITERAL_DEPTH + 1> _open {};
		// The containers that enclose the current event, outermost first.
	std::size_t _depth = 0;
	std::array<std::size_t, MAX_LITERAL_DEPTH + 1> _pendingMarks {};
		// The dynamic containers whose size fields are in the text that is not copied yet.
	std::size_t _pendingMarkCount = 0;
	std::size_t _pending = 0;
		// The start of the text that is not copied yet.
	LiteralEvent _element;
		// The ELEMENT event of the current value placeholder.
};


//
// inlines
//
constexpr PlanCapacities planCapacities(const LiteralCapacities& parsed) noexcept
{
	// The text holds at most the parsed bytes and the size field and terminator of each container;
	// each event adds at most a COPY, a MARK and one more step.
	return {.text = parsed.bytes + MIN_DOCUMENT_SIZE * parsed.containers, .steps = 3 * parsed.events + 1, .containers = parsed.containers};
}


template <PlanCapacities C>
constexpr LiteralPlan<C.text, C.steps> LiteralPlanner<C>::plan(std::span<const char> bytes, std::span<const LiteralEvent> events,
	std::span<const ArgumentInfo> arguments, LiteralMode mode)
{
	LiteralPlan<C.text, C.steps> result{};
	LiteralPlanner{result, bytes, events, arguments, mode};
	return result;
}


template <PlanCapacities C>
constexpr LiteralPlanner<C>::LiteralPlanner(LiteralPlan<C.text, C.steps>& plan, std::span<const char> bytes, std::span<const LiteralEvent> events,
	std::span<const ArgumentInfo> arguments, LiteralMode mode):
	_plan(plan),
	_bytes(bytes),
	_arguments(arguments),
	_mode(mode)
{
	for (const LiteralEvent& event: events)
		measure(event);
	assignSlots();
	for (const LiteralEvent& event: events)
		emit(event);
	flush();
	if (_mode == LiteralMode::VALUE && _containerCount > 0 && !_containers[0].dynamic)
		_plan.constantSize = _containers[0].size;
}


template <PlanCapacities C>
constexpr ArgumentInfo LiteralPlanner<C>::argument(std::size_t placeholder) const noexcept
{
	// An argument count that differs is reported by checkArguments(); the plan is not written then.
	return placeholder < _arguments.size() ? _arguments[placeholder] : ArgumentInfo{};
}


template <PlanCapacities C>
constexpr typename LiteralPlanner<C>::Container& LiteralPlanner<C>::current() noexcept
{
	return _containers[_open[_depth - 1]];
}


template <PlanCapacities C>
constexpr bool LiteralPlanner<C>::skipped(const LiteralEvent& event) const noexcept
{
	return _mode == LiteralMode::SPLICE && event.level == 0;
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::measure(const LiteralEvent& event)
{
	switch (event.kind)
	{
	case LiteralEvent::Kind::OPEN:
		_containers[event.index].size = MIN_DOCUMENT_SIZE;
		_containerCount = std::max(_containerCount, event.index + 1);
		_open[_depth++] = event.index;
		break;
	case LiteralEvent::Kind::CLOSE:
	{
		const Container& container = _containers[_open[--_depth]];
		if (_depth == 0)
			break;
		if (container.dynamic)
			current().dynamic = true;
		else
			addSize(container.size);
		break;
	}
	case LiteralEvent::Kind::VALUE:
	{
		const ArgumentInfo info = argument(event.index);
		if (info.omittable)
		{
			current().dynamic = true;
			if (event.array)
				current().renumbered = true;
		}
		else if (info.size.has_value())
		{
			addSize(*info.size);
		}
		else
		{
			current().dynamic = true;
		}
		break;
	}
	case LiteralEvent::Kind::MEMBERS:
	{
		const ArgumentInfo info = argument(event.index);
		if (info.membersSize.has_value())
			addSize(*info.membersSize);
		else
			current().dynamic = true;
		break;
	}
	case LiteralEvent::Kind::ELEMENT:
	case LiteralEvent::Kind::BYTES:
		addSize(event.length);
		break;
	default:
		break;
	}
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::addSize(std::size_t size) noexcept
{
	current().size += size;
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::assignSlots() noexcept
{
	for (std::size_t i = 0; i < _containerCount; ++i)
	{
		Container& container = _containers[i];
		if (container.dynamic)
			container.mark = _plan.marks++;
		if (container.renumbered)
			container.index = _plan.indexes++;
	}
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::emit(const LiteralEvent& event)
{
	switch (event.kind)
	{
	case LiteralEvent::Kind::OPEN:
		emitOpen(event);
		break;
	case LiteralEvent::Kind::CLOSE:
		emitClose(event);
		break;
	case LiteralEvent::Kind::ELEMENT:
		emitElement(event);
		break;
	case LiteralEvent::Kind::BYTES:
		appendText(_bytes.subspan(event.offset, event.length));
		break;
	case LiteralEvent::Kind::VALUE:
		emitValue(event);
		break;
	case LiteralEvent::Kind::MEMBERS:
		flush();
		addStep({.kind = PlanStepKind::MEMBERS, .argument = event.index, .level = event.level});
		break;
	default:
		break;
	}
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::emitOpen(const LiteralEvent& event)
{
	_open[_depth++] = event.index;
	if (skipped(event))
		return;
	Container& container = _containers[event.index];
	std::size_t size = container.size;
	if (container.dynamic)
	{
		_pendingMarks[_pendingMarkCount++] = event.index;
		container.sizeField = _plan.textSize;
		size = 0;
	}
	forEachLittleEndianByte(size, INT32_SIZE, [this](char byte) { appendText(byte); });
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::emitClose(const LiteralEvent& event)
{
	--_depth;
	if (skipped(event))
		return;
	const Container& container = _containers[event.index];
	if (container.dynamic)
	{
		flush();
		addStep({.kind = PlanStepKind::END, .slot = container.mark});
	}
	else
	{
		appendText('\0');
	}
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::emitElement(const LiteralEvent& event)
{
	// The type of a value placeholder is 0; emitValue() writes its element.
	if (_bytes[event.offset] == 0)
	{
		_element = event;
	}
	else if (current().renumbered)
	{
		appendText(_bytes[event.offset]);
		flush();
		addStep({.kind = PlanStepKind::INDEX, .slot = current().index});
	}
	else
	{
		appendText(_bytes.subspan(event.offset, event.length));
	}
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::emitValue(const LiteralEvent& event)
{
	const ArgumentInfo info = argument(event.index);
	const Container& container = current();
	PlanStep step{.kind = info.omittable ? PlanStepKind::OMITTABLE : PlanStepKind::VALUE, .argument = event.index, .level = event.level};
	if (!info.omittable && info.type.has_value())
	{
		appendText(static_cast<char>(*info.type));
		if (container.renumbered)
		{
			flush();
			addStep({.kind = PlanStepKind::INDEX, .slot = container.index});
		}
		else
		{
			appendText(_bytes.subspan(_element.offset + 1, _element.length - 1));
		}
		step.kind = PlanStepKind::VALUE_BODY;
	}
	flush();
	if (step.kind != PlanStepKind::VALUE_BODY)
	{
		if (container.renumbered)
		{
			step.indexed = true;
			step.slot = container.index;
		}
		else
		{
			// The name, without the type and the terminator of the element, is in the text for the step, not copied.
			step.offset = _plan.textSize;
			step.length = _element.length - 2;
			appendText(_bytes.subspan(_element.offset + 1, step.length));
			_pending = _plan.textSize;
		}
	}
	addStep(step);
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::appendText(std::span<const char> bytes)
{
	for (const char c: bytes)
		appendText(c);
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::appendText(char c)
{
	_plan.text[_plan.textSize++] = c;
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::flush()
{
	if (_plan.textSize == _pending)
		return;
	addStep({.kind = PlanStepKind::COPY, .offset = _pending, .length = _plan.textSize - _pending});
	for (std::size_t i = 0; i < _pendingMarkCount; ++i)
	{
		const Container& container = _containers[_pendingMarks[i]];
		addStep({.kind = PlanStepKind::MARK, .offset = _plan.textSize - container.sizeField, .slot = container.mark});
	}
	_pendingMarkCount = 0;
	_pending = _plan.textSize;
}


template <PlanCapacities C>
constexpr void LiteralPlanner<C>::addStep(const PlanStep& step)
{
	_plan.steps[_plan.stepCount++] = step;
}


} // namespace Poco::BSON::Impl


#endif // BSON_LiteralPlanner_INCLUDED
