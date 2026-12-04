//
// InputMethods.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  InputMethods
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "InputMethods.h"


namespace Poco::AI::MCP {


bool takesInput(const std::string& method)
{
	return method == "tools/call" || method == "resources/read" || method == "prompts/get";
}


std::string inputCapability(const std::string& method)
{
	if (method == "elicitation/create") return "elicitation";
	if (method == "sampling/createMessage") return "sampling";
	if (method == "roots/list") return "roots";
	return std::string();
}


} // namespace Poco::AI::MCP
