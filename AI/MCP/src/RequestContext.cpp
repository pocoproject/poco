//
// RequestContext.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  RequestContext
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Message.h"
#include <cmath>


namespace Poco::AI::MCP {


bool RequestContext::hasCapability(const std::string& name) const
{
	return clientCapabilities != nullptr && clientCapabilities->isObject(name);
}


void RequestContext::requireCapability(const std::string& name) const
{
	if (!hasCapability(name))
	{
		throw MissingCapabilityException(name);
	}
}


Poco::JSON::Object::Ptr RequestContext::inputResponse(const std::string& key) const
{
	if (inputResponses == nullptr || !inputResponses->isObject(key)) return Poco::JSON::Object::Ptr();
	return inputResponses->getObject(key);
}


void RequestContext::progress(double progress, double total, const std::string& message) const
{
	// A value that is no number has no place in JSON.
	if (!notify || progressToken.isEmpty() || !std::isfinite(progress)) return;
	Poco::JSON::Object::Ptr pParams = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pParams->set("progressToken", progressToken);
	pParams->set("progress", progress);
	if (std::isfinite(total) && total > 0) pParams->set("total", total);
	if (!message.empty()) pParams->set("message", message);
	notify(Request::makeNotification("notifications/progress", pParams));
}


} // namespace Poco::AI::MCP
