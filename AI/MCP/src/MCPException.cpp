//
// MCPException.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  MCPException
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Message.h"
#include <typeinfo>


namespace Poco::AI::MCP {


POCO_IMPLEMENT_EXCEPTION(MCPException, Poco::RuntimeException, "MCP error")
POCO_IMPLEMENT_EXCEPTION(MessageTooLargeException, MCPException, "MCP message too large")
POCO_IMPLEMENT_EXCEPTION(UnreadableMessageException, MCPException, "MCP message unreadable")
POCO_IMPLEMENT_EXCEPTION(CallCancelledException, Poco::RuntimeException, "MCP call cancelled")
POCO_IMPLEMENT_EXCEPTION(RequestRefusedException, MCPException, "MCP request refused")


MissingCapabilityException::MissingCapabilityException(const std::string& capability):
	MCPException("Missing required client capability: " + capability, static_cast<int>(Response::ErrorCode::MISSING_REQUIRED_CLIENT_CAPABILITY)),
	_capability(capability)
{
}


MissingCapabilityException::MissingCapabilityException(const MissingCapabilityException& exc) = default;


MissingCapabilityException::~MissingCapabilityException() noexcept = default;


MissingCapabilityException& MissingCapabilityException::operator = (const MissingCapabilityException& exc) = default;


const char* MissingCapabilityException::name() const noexcept
{
	return "Missing client capability";
}


const char* MissingCapabilityException::className() const noexcept
{
	return typeid(*this).name();
}


Poco::Exception* MissingCapabilityException::clone() const
{
	return new MissingCapabilityException(*this);
}


void MissingCapabilityException::rethrow() const
{
	throw *this;
}


} // namespace Poco::AI::MCP
