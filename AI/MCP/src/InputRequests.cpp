//
// InputRequests.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  InputRequests
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/InputRequests.h"
#include "InputMethods.h"
#include "JSONCopy.h"
#include <string>
#include <typeinfo>


namespace Poco::AI::MCP {


namespace
{
	const std::string ELICITATION_METHOD("elicitation/create");
	const std::string SAMPLING_METHOD("sampling/createMessage");
	const std::string ROOTS_METHOD("roots/list");


	[[nodiscard]] Poco::JSON::Object::Ptr copyRequests(const Poco::JSON::Object::Ptr& pRequests)
		/// A deep copy of the requests; null for none.
	{
		return pRequests != nullptr ? copyObject(*pRequests) : Poco::JSON::Object::Ptr();
	}
}


InputRequests::InputRequests() = default;


InputRequests::InputRequests(const InputRequests& other):
	_pRequests(copyRequests(other._pRequests))
{
}


InputRequests::InputRequests(InputRequests&& other) noexcept = default;


InputRequests::~InputRequests() = default;


InputRequests& InputRequests::operator = (const InputRequests& other)
{
	if (&other != this)
	{
		_pRequests = copyRequests(other._pRequests);
	}
	return *this;
}


InputRequests& InputRequests::operator = (InputRequests&& other) noexcept = default;


InputRequests& InputRequests::elicit(const std::string& key, const std::string& message, const Poco::JSON::Object::Ptr& requestedSchema)
{
	if (requestedSchema == nullptr)
	{
		throw Poco::InvalidArgumentException("An elicitation request needs a schema", key);
	}
	Poco::JSON::Object::Ptr pParams = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pParams->set("message", message);
	pParams->set("requestedSchema", requestedSchema);
	return add(key, ELICITATION_METHOD, pParams);
}


InputRequests& InputRequests::sample(const std::string& key, const Poco::JSON::Object::Ptr& params)
{
	if (params == nullptr)
	{
		throw Poco::InvalidArgumentException("A sampling request needs params", key);
	}
	return add(key, SAMPLING_METHOD, params);
}


InputRequests& InputRequests::listRoots(const std::string& key)
{
	return add(key, ROOTS_METHOD, nullptr);
}


InputRequests& InputRequests::add(const std::string& key, const std::string& method, const Poco::JSON::Object::Ptr& params)
{
	if (key.empty())
	{
		throw Poco::InvalidArgumentException("An input request needs a key");
	}
	if (_pRequests != nullptr && _pRequests->has(key))
	{
		throw Poco::InvalidArgumentException("An input request with this key exists already", key);
	}
	if (inputCapability(method).empty())
	{
		throw Poco::InvalidArgumentException("A server may not ask a client for " + method, key);
	}
	Poco::JSON::Object::Ptr pRequest = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pRequest->set("method", method);
	if (params != nullptr) pRequest->set("params", copyObject(*params));
	if (_pRequests == nullptr) _pRequests = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	_pRequests->set(key, pRequest);
	return *this;
}


bool InputRequests::empty() const
{
	return _pRequests == nullptr || _pRequests->size() == 0;
}


Poco::JSON::Object::Ptr InputRequests::missingCapabilities(const Poco::JSON::Object::Ptr& clientCapabilities) const
{
	if (_pRequests == nullptr) return Poco::JSON::Object::Ptr();
	Poco::JSON::Object::Ptr pMissing = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	for (const std::string& key: _pRequests->getNames())
	{
		const Poco::JSON::Object::Ptr pRequest = _pRequests->getObject(key);
		const std::string method = pRequest->getValue<std::string>("method");
		const Poco::JSON::Object::Ptr pParams = pRequest->isObject("params") ? pRequest->getObject("params") : Poco::JSON::Object::Ptr();
		const std::string capability = inputCapability(method);
		const Poco::JSON::Object::Ptr pDeclared = (clientCapabilities != nullptr && clientCapabilities->isObject(capability))
			? clientCapabilities->getObject(capability) : Poco::JSON::Object::Ptr();

		// The part of the capability the request needs; empty for none.
		std::string feature;
		bool supported = pDeclared != nullptr;
		if (method == ELICITATION_METHOD)
		{
			const Poco::Dynamic::Var mode = pParams != nullptr ? pParams->get("mode") : Poco::Dynamic::Var();
			feature = mode.isString() ? mode.extract<std::string>() : std::string("form");
			// A client that declares elicitation without a mode takes forms.
			supported = pDeclared != nullptr && (pDeclared->isObject(feature) || (feature == "form" && !pDeclared->isObject("url")));
		}
		else if (method == SAMPLING_METHOD && pParams != nullptr && (pParams->has("tools") || pParams->has("toolChoice")))
		{
			feature = "tools";
			supported = pDeclared != nullptr && pDeclared->isObject(feature);
		}
		if (supported) continue;

		if (!pMissing->isObject(capability)) pMissing->set(capability, Poco::JSON::Object::Ptr(new Poco::JSON::Object));
		if (!feature.empty()) pMissing->getObject(capability)->set(feature, Poco::JSON::Object::Ptr(new Poco::JSON::Object));
	}
	return pMissing->size() > 0 ? pMissing : Poco::JSON::Object::Ptr();
}


Poco::JSON::Object::Ptr InputRequests::toObject() const
{
	if (_pRequests == nullptr) return new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	return copyObject(*_pRequests);
}


InputRequiredException::InputRequiredException(const InputRequests& requests, const std::string& requestState):
	Poco::Exception("Input required"),
	_requests(requests),
	_requestState(requestState)
{
}


InputRequiredException::InputRequiredException(const std::string& requestState):
	Poco::Exception("Input required"),
	_requestState(requestState)
{
}


InputRequiredException::InputRequiredException(const InputRequiredException& exc) = default;


InputRequiredException::~InputRequiredException() noexcept = default;


InputRequiredException& InputRequiredException::operator = (const InputRequiredException& exc) = default;


const char* InputRequiredException::name() const noexcept
{
	return "Input required";
}


const char* InputRequiredException::className() const noexcept
{
	return typeid(*this).name();
}


Poco::Exception* InputRequiredException::clone() const
{
	return new InputRequiredException(*this);
}


void InputRequiredException::rethrow() const
{
	throw *this;
}


} // namespace Poco::AI::MCP
