//
// Client.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  Client
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/Client.h"
#include "Poco/AI/MCP/InputRequests.h"
#include "Poco/AI/MCP/MCPException.h"
#include "InputMethods.h"
#include "Poco/JSON/Array.h"
#include "Poco/Exception.h"
#include "Poco/NumberFormatter.h"
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <utility>


namespace Poco::AI::MCP {


namespace
{
	using Id = Request::Id;
	using ErrorCode = Response::ErrorCode;

	constexpr std::chrono::milliseconds DEFAULT_TIMEOUT = std::chrono::seconds(60);
		/// The timeout of a client that sets no other.
	constexpr long CANCEL_POLL_MILLISECONDS = 50;
		/// How often a call that waits for another one asks whether it is
		/// cancelled.


	[[nodiscard]] MCPException errorOf(const Poco::JSON::Object::Ptr& pResponse, const std::string& method)
		/// The exception for an error reply; an error member that is not a
		/// JSON-RPC error object, or whose code is not an int, breaks the
		/// protocol.
	{
		const Poco::JSON::Object::Ptr pError = pResponse->isObject("error") ? pResponse->getObject("error") : Poco::JSON::Object::Ptr();
		const std::string notAnError("The error reply to " + method + " is not a JSON-RPC error object");
		if (pError == nullptr || !pError->get("message").isString())
		{
			throw Poco::ProtocolException(notAnError);
		}
		const Poco::Dynamic::Var code = pError->get("code");
		if (!code.isInteger())
		{
			throw Poco::ProtocolException(notAnError);
		}
		Poco::Int64 value = 0;
		try
		{
			value = code.convert<Poco::Int64>();
		}
		catch (const Poco::Exception&)
		{
			throw Poco::ProtocolException(notAnError, "its code is out of range");
		}
		if (value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max())
		{
			throw Poco::ProtocolException(notAnError, "its code is out of range");
		}
		std::string message = pError->getValue<std::string>("message");
		if (pError->has("data") && !pError->isNull("data"))
		{
			message += " " + pError->get("data").toString();
		}
		return MCPException(message, static_cast<int>(value));
	}


	[[nodiscard]] bool implementsRevision(const Poco::JSON::Object::Ptr& pResponse)
		/// Returns true if the reply is the error of a server that refuses
		/// the revision of a request, and lists this client's revision among
		/// those it implements.
	{
		if (!pResponse->isObject("error")) return false;
		const Poco::JSON::Object::Ptr pError = pResponse->getObject("error");
		const Poco::Dynamic::Var code = pError->get("code");
		if (!code.isInteger() || code != static_cast<int>(ErrorCode::UNSUPPORTED_PROTOCOL_VERSION)) return false;
		if (!pError->isObject("data") || !pError->getObject("data")->isArray("supported")) return false;
		for (const Poco::Dynamic::Var& revision: *pError->getObject("data")->getArray("supported"))
		{
			if (revision.isString() && revision.extract<std::string>() == PROTOCOL_VERSION) return true;
		}
		return false;
	}


	[[nodiscard]] Poco::JSON::Object::Ptr resultOf(const Poco::JSON::Object::Ptr& pResponse, const std::string& method)
		/// The result object of a reply.
	{
		if (pResponse->has("error"))
		{
			throw errorOf(pResponse, method);
		}
		if (!pResponse->has("result"))
		{
			throw Poco::ProtocolException("The reply to " + method + " has neither a result nor an error");
		}
		if (!pResponse->isObject("result"))
		{
			throw Poco::ProtocolException("The reply to " + method + " has no result object");
		}
		return pResponse->getObject("result");
	}


	[[nodiscard]] std::size_t valueCount(const Poco::Dynamic::Var& value)
		/// The number of JSON values in value, with value itself. The parser
		/// limits how deep they are nested.
	{
		std::size_t count = 1;
		if (value.type() == typeid(Poco::JSON::Object::Ptr))
		{
			const auto& pObject = value.extract<Poco::JSON::Object::Ptr>();
			if (pObject == nullptr) return count;
			for (const auto& [name, member]: *pObject) count += valueCount(member);
		}
		else if (value.type() == typeid(Poco::JSON::Array::Ptr))
		{
			const auto& pArray = value.extract<Poco::JSON::Array::Ptr>();
			if (pArray == nullptr) return count;
			for (const auto& element: *pArray) count += valueCount(element);
		}
		return count;
	}


	[[nodiscard]] bool covers(const std::string& capability, const Poco::JSON::Object::Ptr& pDeclaration, const std::string& method, const Poco::JSON::Object::Ptr& pParams)
		/// Returns true if the declaration of the capability covers the input
		/// request, by the rule of InputRequests::missingCapabilities().
	{
		Poco::JSON::Object::Ptr pCapabilities = new Poco::JSON::Object;
		pCapabilities->set(capability, pDeclaration);
		// The key plays no part here. That of the server may be empty, which
		// add() refuses.
		return InputRequests().add(method, method, pParams).missingCapabilities(pCapabilities) == nullptr;
	}


	[[nodiscard]] Client::CancelCheck lasting(const Client::CancelCheck& cancelled)
		/// The check for one call, whatever number of requests it takes: asks
		/// cancelled, one thread at a time, until that returns true or throws,
		/// and returns true from then on.
	{
		if (cancelled == nullptr) return cancelled;
		struct State
		{
			Poco::FastMutex mutex;
			bool isCancelled = false;
		};
		return [cancelled, pState = std::make_shared<State>()]()
		{
			Poco::FastMutex::ScopedLock lock(pState->mutex);
			if (pState->isCancelled) return true;
			try
			{
				pState->isCancelled = cancelled();
			}
			catch (...)
			{
				pState->isCancelled = true;
			}
			return pState->isCancelled;
		};
	}
}


Client::Client():
	_clientInfo(Implementation::library()),
	_timeout(DEFAULT_TIMEOUT)
{
}


Client::~Client() = default;


void Client::setClientInfo(const Implementation& info)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_clientInfo = info;
}


Implementation Client::getClientInfo() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _clientInfo;
}


void Client::setTimeout(std::chrono::milliseconds timeout)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_timeout = timeout;
}


std::chrono::milliseconds Client::getTimeout() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _timeout;
}


void Client::setInputHandler(const std::string& capability, const Poco::JSON::Object::Ptr& declaration, InputHandler handler)
{
	if (capability != "elicitation" && capability != "sampling" && capability != "roots")
	{
		throw Poco::InvalidArgumentException("Not a capability a client answers input requests with", capability);
	}
	// A handler that is replaced or withdrawn ends after the lock: what it
	// holds may take its time to end, or ask the client.
	Input input{declaration != nullptr ? declaration : Poco::JSON::Object::Ptr(new Poco::JSON::Object), std::move(handler)};
	decltype(_inputs)::node_type withdrawn;
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (input.handler == nullptr)
	{
		withdrawn = _inputs.extract(capability);
		return;
	}
	std::swap(_inputs[capability], input);
}


void Client::setMaxPages(int maxPages)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_maxPages = maxPages;
}


int Client::getMaxPages() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _maxPages;
}


void Client::setMaxListValues(std::size_t maxValues)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_maxListValues = maxValues;
}


std::size_t Client::getMaxListValues() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _maxListValues;
}


void Client::setMaxInputRounds(int maxRounds)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_maxInputRounds = maxRounds;
}


int Client::getMaxInputRounds() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _maxInputRounds;
}


Id Client::nextId()
{
	return Id(_nextId++);
}


bool Client::isReply(const Poco::JSON::Object::Ptr& message, const Id& id)
{
	if (message == nullptr || message->has("method")) return false;
	const Poco::Dynamic::Var messageId = message->get("id");
	if (messageId.isEmpty()) return message->has("error");
	return sameId(messageId, id);
}


bool Client::isCallCancelled() const noexcept
{
	try
	{
		return _cancelled != nullptr && _cancelled();
	}
	catch (...)
	{
		return true;
	}
}


Poco::JSON::Object::Ptr Client::cancelNotification(const Id& id, const std::string& reason)
{
	Poco::JSON::Object::Ptr pParams = new Poco::JSON::Object;
	pParams->set("requestId", id);
	pParams->set("reason", reason);
	return Request::makeNotification("notifications/cancelled", pParams);
}


void Client::toolsListed(std::vector<Tool>& /*tools*/)
{
}


Poco::JSON::Object::Ptr Client::call(const std::string& method, const Poco::JSON::Object::Ptr& params)
{
	return call(method, params, CancelCheck());
}


Poco::JSON::Object::Ptr Client::call(const std::string& method, const Poco::JSON::Object::Ptr& params, const CancelCheck& cancelled)
{
	// The capabilities of the client are those it has input handlers for.
	std::map<std::string, Input> inputs;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		inputs = _inputs;
	}
	Poco::JSON::Object::Ptr pParams = requestParams(method, params, inputs);

	const int maxRounds = getMaxInputRounds();
	bool revisionRefused = false;
	if (cancelled == nullptr) _callMutex.lock();
	else
	{
		// The call before this one may take long. Until it ends, _cancelled is
		// its check.
		while (!_callMutex.tryLock(CANCEL_POLL_MILLISECONDS))
		{
			if (cancelled()) throw CallCancelledException(method);
		}
	}
	Poco::FastMutex::ScopedLock lock(_callMutex, std::adopt_lock);
	_cancelled = cancelled;
	// The function is the caller's: it is not kept after the call.
	const struct Reset
	{
		CancelCheck& check;
		~Reset() { check = nullptr; }
	} reset{_cancelled};
	for (int round = 1;; ++round)
	{
		Poco::JSON::Object::Ptr pResponse = sendRequest(method, pParams);
		// A server that refuses the revision names those it implements; retry once if
		// this client's revision is among them.
		if (!revisionRefused && implementsRevision(pResponse))
		{
			revisionRefused = true;
			pResponse = sendRequest(method, pParams);
		}
		const Poco::JSON::Object::Ptr pResult = resultOf(pResponse, method);
		const Poco::Dynamic::Var resultType = pResult->get("resultType");
		if (resultType.isEmpty() || (resultType.isString() && resultType.extract<std::string>() == "complete"))
		{
			return pResult;
		}
		if (!resultType.isString() || resultType.extract<std::string>() != "input_required" || !takesInput(method))
		{
			throw Poco::ProtocolException("The reply to " + method + " has a result type this client does not handle", resultType.toString());
		}
		if (pResult->has("inputRequests") && !pResult->isObject("inputRequests"))
		{
			throw Poco::ProtocolException("The inputRequests of the reply to " + method + " are not an object");
		}
		if (round >= maxRounds)
		{
			throw Poco::ProtocolException("The server still asks to send " + method + " again after " + Poco::NumberFormatter::format(round) + " rounds");
		}
		// The answers to the requests of this result go with the next round,
		// and with no other; a result that asks for nothing is a request to
		// send again.
		pParams->remove("inputResponses");
		const Poco::JSON::Object::Ptr pRequests = pResult->isObject("inputRequests") ? pResult->getObject("inputRequests") : Poco::JSON::Object::Ptr();
		if (pRequests != nullptr && pRequests->size() > 0)
		{
			pParams->set("inputResponses", answer(method, pRequests, inputs));
		}
		const Poco::Dynamic::Var state = pResult->get("requestState");
		if (state.isString()) pParams->set("requestState", state);
		else if (state.isEmpty()) pParams->remove("requestState");
		else throw Poco::ProtocolException("The requestState of the reply to " + method + " is not a string");
	}
}


Poco::JSON::Object::Ptr Client::requestParams(const std::string& method, const Poco::JSON::Object::Ptr& params, const std::map<std::string, Input>& inputs) const
{
	Poco::JSON::Object::Ptr pParams = params != nullptr ? Poco::JSON::Object::Ptr(new Poco::JSON::Object(*params)) : Poco::JSON::Object::Ptr(new Poco::JSON::Object);
	Poco::JSON::Object::Ptr pMeta;
	if (pParams->has("_meta"))
	{
		const Poco::JSON::Object::Ptr pGiven = Impl::objectMember(pParams, "_meta");
		if (pGiven == nullptr)
		{
			throw Poco::InvalidArgumentException("The _meta member of the params of " + method + " must be an object");
		}
		pMeta = new Poco::JSON::Object(*pGiven);
	}
	else pMeta = new Poco::JSON::Object;
	Poco::JSON::Object::Ptr pCapabilities = new Poco::JSON::Object;
	for (const auto& input: inputs)
	{
		pCapabilities->set(input.first, input.second.declaration);
	}
	pMeta->set(META_PROTOCOL_VERSION, PROTOCOL_VERSION);
	pMeta->set(META_CLIENT_CAPABILITIES, pCapabilities);
	const Implementation clientInfo = getClientInfo();
	if (!clientInfo.empty())
	{
		pMeta->set(META_CLIENT_INFO, clientInfo.toObject());
	}
	else pMeta->remove(META_CLIENT_INFO);
	pParams->set("_meta", pMeta);
	return pParams;
}


Poco::JSON::Object::Ptr Client::sendRequest(const std::string& method, const Poco::JSON::Object::Ptr& params)
{
	Poco::JSON::Object::Ptr pResponse;
	if (isCallCancelled()) throw CallCancelledException(method);
	try
	{
		pResponse = exchange(Request::make(nextId(), method, params));
	}
	catch (...)
	{
		if (isCallCancelled()) throw CallCancelledException(method);
		throw;
	}
	if (pResponse == nullptr)
	{
		throw Poco::ProtocolException("No reply to " + method);
	}
	return pResponse;
}


Poco::JSON::Object::Ptr Client::answer(const std::string& method, const Poco::JSON::Object::Ptr& pRequests, const std::map<std::string, Input>& inputs) const
{
	Poco::JSON::Object::Ptr pResponses = new Poco::JSON::Object;
	for (const std::string& key: pRequests->getNames())
	{
		// The user is not asked for a call that is given up, maybe while the
		// request before this one was answered.
		if (isCallCancelled()) throw CallCancelledException(method);
		const Poco::JSON::Object::Ptr pRequest = pRequests->isObject(key) ? pRequests->getObject(key) : Poco::JSON::Object::Ptr();
		const Poco::Dynamic::Var requested = pRequest != nullptr ? pRequest->get("method") : Poco::Dynamic::Var();
		if (!requested.isString())
		{
			throw Poco::ProtocolException("The input request " + key + " of the reply to " + method + " has no method");
		}
		const Poco::JSON::Object::Ptr pParams = pRequest->isObject("params") ? pRequest->getObject("params") : Poco::JSON::Object::Ptr();
		const auto it = inputs.find(inputCapability(requested.extract<std::string>()));
		if (it == inputs.end() || !covers(it->first, it->second.declaration, requested.extract<std::string>(), pParams))
		{
			// The client declared no capability for it, so the server
			// must not ask.
			throw Poco::ProtocolException("The server asks for input this client does not declare it can give, to complete " + method, requested.extract<std::string>());
		}
		const Poco::JSON::Object::Ptr pAnswer = it->second.handler(requested.extract<std::string>(), pParams);
		if (pAnswer == nullptr)
		{
			throw Poco::ProtocolException("The input handler has no answer to " + requested.extract<std::string>() + ", to complete " + method);
		}
		pResponses->set(key, pAnswer);
	}
	return pResponses;
}


std::vector<Poco::JSON::Object::Ptr> Client::listAll(const std::string& method, const std::string& key, const CancelCheck& cancelled)
{
	const int maxPages = getMaxPages();
	const std::size_t maxValues = getMaxListValues();
	std::size_t values = 0;
	std::vector<Poco::JSON::Object::Ptr> items;
	Poco::Dynamic::Var cursor;
	for (int page = 0;; ++page)
	{
		if (page >= maxPages)
		{
			throw Poco::ProtocolException(method + " returns more pages than the limit of " + Poco::NumberFormatter::format(maxPages));
		}
		Poco::JSON::Object::Ptr pParams = new Poco::JSON::Object;
		// An empty string is a valid cursor too.
		if (cursor.isString()) pParams->set("cursor", cursor);
		const Poco::JSON::Object::Ptr pResult = call(method, pParams, cancelled);
		if (!pResult->isArray(key))
		{
			throw Poco::ProtocolException("The result of " + method + " has no " + key + " array");
		}
		const Poco::JSON::Array::Ptr pItems = pResult->getArray(key);
		for (std::size_t i = 0; i < pItems->size(); ++i)
		{
			const Poco::JSON::Object::Ptr pItem = pItems->getObject(static_cast<unsigned>(i));
			if (pItem != nullptr) items.push_back(pItem);
		}
		cursor = pResult->get("nextCursor");
		if (!cursor.isString()) break;
		values += valueCount(pItems);
		if (maxValues > 0 && values > maxValues)
		{
			throw Poco::ProtocolException(method + " returns pages with more values than the limit of " + Poco::NumberFormatter::format(maxValues));
		}
	}
	return items;
}


ServerDescription Client::discover()
{
	const Poco::JSON::Object::Ptr pResult = call("server/discover");
	ServerDescription description;
	if (!pResult->isArray("supportedVersions"))
	{
		throw Poco::ProtocolException("The result of server/discover has no supportedVersions array");
	}
	const Poco::JSON::Array::Ptr pVersions = pResult->getArray("supportedVersions");
	description.supportedVersions.reserve(pVersions->size());
	for (const auto& version: *pVersions)
	{
		if (!version.isString())
		{
			throw Poco::ProtocolException("The supportedVersions of server/discover are not all strings");
		}
		description.supportedVersions.push_back(version.extract<std::string>());
	}
	description.capabilities = pResult->isObject("capabilities") ? pResult->getObject("capabilities") : Poco::JSON::Object::Ptr(new Poco::JSON::Object);
	description.instructions = pResult->optValue<std::string>("instructions", "");
	const Poco::JSON::Object::Ptr pMeta = pResult->isObject("_meta") ? pResult->getObject("_meta") : Poco::JSON::Object::Ptr();
	if (pMeta != nullptr && pMeta->isObject(META_SERVER_INFO))
	{
		description.serverInfo = Implementation::fromObject(pMeta->getObject(META_SERVER_INFO));
	}
	if (std::find(description.supportedVersions.begin(), description.supportedVersions.end(), PROTOCOL_VERSION) == description.supportedVersions.end())
	{
		std::string supported;
		for (const std::string& version: description.supportedVersions)
		{
			if (!supported.empty()) supported += ", ";
			supported += version;
		}
		throw MCPException(std::string("The server does not implement protocol revision ") + PROTOCOL_VERSION, "it implements " + (supported.empty() ? std::string("none") : supported), static_cast<int>(ErrorCode::UNSUPPORTED_PROTOCOL_VERSION));
	}
	return description;
}


std::vector<Tool> Client::listTools()
{
	return listTools(CancelCheck());
}


std::vector<Tool> Client::listTools(const CancelCheck& cancelled)
{
	std::vector<Tool> tools;
	for (const Poco::JSON::Object::Ptr& pItem: listAll("tools/list", "tools", cancelled))
	{
		try
		{
			tools.push_back(Tool::fromObject(pItem));
		}
		catch (const Poco::DataFormatException&)
		{
		}
	}
	toolsListed(tools);
	return tools;
}


ToolResult Client::callTool(const std::string& name, const Poco::JSON::Object::Ptr& arguments)
{
	return callTool(name, arguments, CancelCheck());
}


ToolResult Client::callTool(const std::string& name, const Poco::JSON::Object::Ptr& arguments, const CancelCheck& cancelled)
{
	Poco::JSON::Object::Ptr pParams = new Poco::JSON::Object;
	pParams->set("name", name);
	pParams->set("arguments", arguments != nullptr ? arguments : Poco::JSON::Object::Ptr(new Poco::JSON::Object));
	const CancelCheck check = lasting(cancelled);
	try
	{
		return ToolResult::fromObject(call("tools/call", pParams, check));
	}
	catch (const MCPException& exc)
	{
		if (exc.code() != static_cast<int>(ErrorCode::HEADER_MISMATCH)) throw;
	}
	// A transport that carries arguments in headers the tool's definition
	// names (Streamable HTTP) had a definition that is missing or out of date:
	// listed again, the tool is called once more.
	static_cast<void>(listTools(check));
	return ToolResult::fromObject(call("tools/call", pParams, check));
}


std::vector<Resource> Client::listResources()
{
	std::vector<Resource> resources;
	for (const Poco::JSON::Object::Ptr& pItem: listAll("resources/list", "resources"))
	{
		try
		{
			resources.push_back(Resource::fromObject(pItem));
		}
		catch (const Poco::DataFormatException&)
		{
		}
	}
	return resources;
}


std::vector<ResourceContents> Client::readResource(const std::string& uri)
{
	Poco::JSON::Object::Ptr pParams = new Poco::JSON::Object;
	pParams->set("uri", uri);
	const Poco::JSON::Object::Ptr pResult = call("resources/read", pParams);
	if (!pResult->isArray("contents"))
	{
		throw Poco::ProtocolException("The result of resources/read has no contents array");
	}
	std::vector<ResourceContents> contents;
	const Poco::JSON::Array::Ptr pContents = pResult->getArray("contents");
	contents.reserve(pContents->size());
	for (std::size_t i = 0; i < pContents->size(); ++i)
	{
		contents.push_back(ResourceContents::fromObject(pContents->getObject(static_cast<unsigned>(i))));
	}
	return contents;
}


std::vector<Prompt> Client::listPrompts()
{
	std::vector<Prompt> prompts;
	for (const Poco::JSON::Object::Ptr& pItem: listAll("prompts/list", "prompts"))
	{
		try
		{
			prompts.push_back(Prompt::fromObject(pItem));
		}
		catch (const Poco::DataFormatException&)
		{
		}
	}
	return prompts;
}


Poco::JSON::Object::Ptr Client::getPrompt(const std::string& name, const Poco::JSON::Object::Ptr& arguments)
{
	Poco::JSON::Object::Ptr pParams = new Poco::JSON::Object;
	pParams->set("name", name);
	if (arguments != nullptr) pParams->set("arguments", arguments);
	const Poco::JSON::Object::Ptr pResult = call("prompts/get", pParams);
	if (!pResult->isArray("messages"))
	{
		throw Poco::ProtocolException("The result of prompts/get has no messages array");
	}
	return pResult;
}


} // namespace Poco::AI::MCP
