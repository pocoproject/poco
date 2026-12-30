//
// ToolInput.h
//
// Library: AI
// Package: Providers
// Module:  ToolInput
//
// Parsing of the arguments of a tool call as a model returns them.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AI_ToolInput_INCLUDED
#define AI_ToolInput_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/ParseHandler.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/String.h"
#include <exception>
#include <string>
#include <typeinfo>


namespace Poco::AI {


[[nodiscard]] inline bool parseToolInput(const std::string& json, Poco::JSON::Object::Ptr& pInput)
	/// Parses the arguments of a tool call, which a model returns as JSON
	/// text, keeping the order of their members, so that the turn goes back
	/// as it came. No text and JSON null both stand for no arguments, an
	/// empty object. Returns false, with pInput empty, when the text is
	/// anything but a JSON object of at most DEFAULT_MAX_MESSAGE_VALUES
	/// values: a tool must not run on arguments the model did not give. A
	/// call of an answer that was cut before the arguments has no text
	/// either; the agent loop runs no tool call of such an answer.
{
	pInput = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	const std::string text = Poco::trim(json);
	if (text.empty() || text == "null") return true;
	try
	{
		Poco::JSON::Parser parser(new Poco::JSON::ParseHandler(true));
		parser.setValueLimit(Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES);
		const Poco::Dynamic::Var parsed = parser.parse(text);
		if (parsed.type() != typeid(Poco::JSON::Object::Ptr) || parsed.extract<Poco::JSON::Object::Ptr>() == nullptr) return false;
		pInput = parsed.extract<Poco::JSON::Object::Ptr>();
		return true;
	}
	catch (const std::exception&)
	{
		return false;
	}
}


} // namespace Poco::AI


#endif // AI_ToolInput_INCLUDED
