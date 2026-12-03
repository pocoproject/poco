//
// InputMethods.h
//
// Library: AI/MCP
// Package: Core
// Module:  InputMethods
//
// The input request methods that server and client share, a private header.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_InputMethods_INCLUDED
#define AIMCP_InputMethods_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include <string>


namespace Poco::AI::MCP {


[[nodiscard]] bool takesInput(const std::string& method);
	/// Returns true for the methods a server may answer with an
	/// input_required result: tools/call, resources/read and prompts/get.

[[nodiscard]] std::string inputCapability(const std::string& method);
	/// Returns the client capability an input request of the method needs
	/// (elicitation, sampling or roots), or empty for any other method.


} // namespace Poco::AI::MCP


#endif // AIMCP_InputMethods_INCLUDED
