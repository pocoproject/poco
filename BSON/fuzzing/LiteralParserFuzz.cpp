//
// LiteralParserFuzz.cpp
//
// Parses arbitrary bytes as the text of a BSON literal with Impl::LiteralParser,
// as a literal and as a read pattern, with capacities for any input up to
// MAX_INPUT_SIZE bytes. A parse must use no more than CountingLiteralParser states
// for the text, and the plan of an accepted document literal without placeholders
// must be one copy of a document that passes validate().
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/LiteralEvent.h"
#include "Poco/BSON/LiteralParser.h"
#include "Poco/BSON/LiteralPlanner.h"
#include "Poco/BSON/Validator.h"
#include "Poco/Exception.h"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>


using Poco::BSON::Impl::LiteralCapacities;
using Poco::BSON::Impl::LiteralError;
using Poco::BSON::Impl::LiteralForm;
using Poco::BSON::Impl::LiteralMode;
using Poco::BSON::Impl::LiteralSyntax;


namespace
{
	constexpr std::size_t MAX_INPUT_SIZE = 4096;
	constexpr LiteralCapacities CAPACITIES = {.bytes = 8 * MAX_INPUT_SIZE, .events = 2 * MAX_INPUT_SIZE, .placeholders = MAX_INPUT_SIZE,
		.containers = MAX_INPUT_SIZE};
		// Above what any input up to MAX_INPUT_SIZE needs.

	using Parser = Poco::BSON::Impl::LiteralParser<CAPACITIES>;
	using Planner = Poco::BSON::Impl::LiteralPlanner<Poco::BSON::Impl::planCapacities(CAPACITIES)>;


	[[noreturn]] void fail(const char* reason)
	{
		std::cerr << reason << '\n';
		std::abort();
	}


	[[nodiscard]] bool fits(const LiteralCapacities& used, const LiteralCapacities& capacities)
	{
		return used.bytes <= capacities.bytes && used.events <= capacities.events &&
			used.placeholders <= capacities.placeholders && used.containers <= capacities.containers;
	}


	void check(std::string_view text, LiteralSyntax syntax)
	{
		const LiteralCapacities capacities = Poco::BSON::Impl::CountingLiteralParser(text, syntax).used();
		const auto parser = std::make_unique<Parser>(text, syntax);
		if (!fits(parser->used(), capacities))
			fail("the parse uses more than CountingLiteralParser states");
		if (fits(capacities, CAPACITIES) && parser->capacityExceeded())
			fail("the parse exceeds capacities that CountingLiteralParser states as enough");

		if (syntax == LiteralSyntax::READ_PATTERN || parser->error() != LiteralError::NONE || parser->capacityExceeded() ||
			parser->form() != LiteralForm::DOCUMENT || !parser->placeholders().empty())
			return;
		const auto plan = Planner::plan(parser->bytes(), parser->events(), {}, LiteralMode::VALUE);
		if (plan.stepCount != 1)
			fail("the plan of a literal without placeholders is not one copy");
		try
		{
			Poco::BSON::validate(Poco::BSON::DocumentView(plan.text.data(), plan.textSize));
		}
		catch (const Poco::Exception&)
		{
			fail("an accepted document literal is not a valid BSON document");
		}
	}
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > MAX_INPUT_SIZE) return 0;

	const std::string_view text(reinterpret_cast<const char*>(data), size);
	check(text, LiteralSyntax::LITERAL);
	check(text, LiteralSyntax::READ_PATTERN);
	return 0;
}
