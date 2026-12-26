//
// ChatSettings.cpp
//
// Library: AI
// Package: Chat
// Module:  ChatSettings
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/ChatSettings.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/JSON/Array.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/Exception.h"
#include "Poco/StringTokenizer.h"
#include <algorithm>
#include <chrono>
#include <limits>
#include <utility>


namespace Poco::AI {


namespace
{
	[[nodiscard]] std::string stringMember(const Poco::JSON::Object::Ptr& pObject, const std::string& name)
	{
		const Poco::Dynamic::Var value = pObject->get(name);
		if (value.isEmpty()) return std::string();
		if (!value.isString()) throw Poco::DataFormatException("Not a string", name);
		return value.extract<std::string>();
	}


	[[nodiscard]] int intMember(const Poco::JSON::Object::Ptr& pObject, const std::string& name)
	{
		const Poco::Dynamic::Var value = pObject->get(name);
		if (value.isEmpty()) return 0;
		if (!value.isInteger()) throw Poco::DataFormatException("Not an integer", name);
		try
		{
			return value.convert<int>();
		}
		catch (const Poco::RangeException&)
		{
			throw Poco::DataFormatException("Out of range", name);
		}
	}


	[[nodiscard]] bool boolMember(const Poco::JSON::Object::Ptr& pObject, const std::string& name, bool defaultValue)
	{
		const Poco::Dynamic::Var value = pObject->get(name);
		if (value.isEmpty()) return defaultValue;
		if (!value.isBoolean()) throw Poco::DataFormatException("Not a boolean", name);
		return value.extract<bool>();
	}


	[[nodiscard]] std::vector<std::string> stringsMember(const Poco::JSON::Object::Ptr& pObject, const std::string& name)
		/// An array of strings, or the comma-separated items of one string.
	{
		std::vector<std::string> result;
		if (!pObject->has(name) || pObject->get(name).isEmpty()) return result;
		const Poco::Dynamic::Var value = pObject->get(name);
		if (value.isString())
		{
			const Poco::StringTokenizer items(value.extract<std::string>(), ",", Poco::StringTokenizer::TOK_TRIM | Poco::StringTokenizer::TOK_IGNORE_EMPTY);
			result.assign(items.begin(), items.end());
			return result;
		}
		const Poco::JSON::Array::Ptr pArray = Poco::AI::MCP::Impl::arrayMember(pObject, name);
		if (pArray == nullptr) throw Poco::DataFormatException("Not an array", name);
		for (std::size_t i = 0; i < pArray->size(); ++i)
		{
			const Poco::Dynamic::Var element = pArray->get(static_cast<unsigned>(i));
			if (!element.isString()) throw Poco::DataFormatException("Not a string", name);
			result.push_back(element.extract<std::string>());
		}
		return result;
	}


	[[nodiscard]] Poco::JSON::Object::Ptr objectMember(const Poco::JSON::Object::Ptr& pObject, const std::string& name)
	{
		const Poco::JSON::Object::Ptr pMember = Poco::AI::MCP::Impl::objectMember(pObject, name);
		if (pMember == nullptr && !pObject->get(name).isEmpty()) throw Poco::DataFormatException("Not an object", name);
		return pMember;
	}


	[[nodiscard]] int secondsOf(std::chrono::milliseconds duration)
		/// The whole seconds, as many as intMember() takes at most.
	{
		constexpr std::chrono::seconds MAX_SECONDS{std::numeric_limits<int>::max()};
		return static_cast<int>(std::clamp(std::chrono::duration_cast<std::chrono::seconds>(duration), -MAX_SECONDS, MAX_SECONDS).count());
	}


	[[nodiscard]] Poco::JSON::Array::Ptr toArray(const std::vector<std::string>& strings)
	{
		Poco::JSON::Array::Ptr pArray = new Poco::JSON::Array;
		for (const std::string& text: strings) pArray->add(text);
		return pArray;
	}
}


const std::vector<std::string>& ProviderSettings::kinds()
{
	static const std::vector<std::string> KINDS = {"anthropic", "openai", "openai-responses", "ollama"};
	return KINDS;
}


std::string ProviderSettings::effectiveKind() const
{
	if (!kind.empty()) return kind;
	const std::vector<std::string>& known = kinds();
	return std::find(known.begin(), known.end(), name) != known.end() ? name : std::string("openai-compatible");
}


bool ProviderSettings::isKind(const std::string& kind)
{
	const std::vector<std::string>& known = kinds();
	return kind == "openai-compatible" || std::find(known.begin(), known.end(), kind) != known.end();
}


std::string ProviderSettings::defaultBaseUrl(const std::string& kind)
{
	if (kind == "anthropic") return "https://api.anthropic.com/v1";
	if (kind == "openai" || kind == "openai-responses") return "https://api.openai.com/v1";
	if (kind == "ollama") return "http://127.0.0.1:11434/v1";
	return std::string();
}


bool ProviderSettings::usesApiKey(const std::string& kind)
{
	return !keyVariable(kind).empty();
}


bool ProviderSettings::usesServers(const std::string& kind)
{
	return kind == "ollama";
}


std::string ProviderSettings::keyVariable(const std::string& kind)
{
	if (kind == "anthropic") return "ANTHROPIC_API_KEY";
	if (kind == "openai" || kind == "openai-responses") return "OPENAI_API_KEY";
	return std::string();
}


Poco::JSON::Object::Ptr ProviderSettings::toJSON() const
{
	Poco::JSON::Object::Ptr pEntry = new Poco::JSON::Object;
	pEntry->set("name", name);
	if (!kind.empty()) pEntry->set("kind", kind);
	pEntry->set("enabled", enabled);
	pEntry->set("baseUrl", baseUrl);
	pEntry->set("servers", toArray(servers));
	pEntry->set("models", toArray(models));
	pEntry->set("maxTokens", maxTokens);
	pEntry->set("timeout", secondsOf(timeout));
	pEntry->set("probeTimeout", secondsOf(probeTimeout));
	pEntry->set("tools", tools);
	if (requestMembers != nullptr) pEntry->set("requestMembers", requestMembers);
	pEntry->set("apiKey", apiKey);
	return pEntry;
}


ProviderSettings ProviderSettings::fromJSON(const Poco::JSON::Object::Ptr& pObject)
{
	ProviderSettings entry;
	if (pObject == nullptr) return entry;
	entry.name = stringMember(pObject, "name");
	entry.kind = stringMember(pObject, "kind");
	entry.enabled = boolMember(pObject, "enabled", entry.enabled);
	entry.baseUrl = stringMember(pObject, "baseUrl");
	entry.servers = stringsMember(pObject, "servers");
	entry.models = stringsMember(pObject, "models");
	entry.maxTokens = intMember(pObject, "maxTokens");
	entry.timeout = std::chrono::seconds(intMember(pObject, "timeout"));
	entry.probeTimeout = std::chrono::seconds(intMember(pObject, "probeTimeout"));
	entry.tools = boolMember(pObject, "tools", entry.tools);
	entry.requestMembers = objectMember(pObject, "requestMembers");
	entry.apiKey = stringMember(pObject, "apiKey");
	return entry;
}


Poco::JSON::Object::Ptr ChatSettings::toJSON() const
{
	Poco::JSON::Object::Ptr pObject = new Poco::JSON::Object;
	pObject->set("provider", provider);
	pObject->set("model", model);
	Poco::JSON::Array::Ptr pProviders = new Poco::JSON::Array;
	for (const ProviderSettings& settings: providers)
	{
		pProviders->add(settings.toJSON());
	}
	pObject->set("providers", pProviders);
	return pObject;
}


ChatSettings ChatSettings::fromJSON(const Poco::JSON::Object::Ptr& pObject)
{
	ChatSettings settings;
	if (pObject == nullptr) return settings;
	settings.provider = stringMember(pObject, "provider");
	settings.model = stringMember(pObject, "model");
	if (!pObject->has("providers") || pObject->get("providers").isEmpty()) return settings;
	const Poco::JSON::Array::Ptr pProviders = Poco::AI::MCP::Impl::arrayMember(pObject, "providers");
	if (pProviders == nullptr) throw Poco::DataFormatException("Not an array", "providers");
	for (std::size_t i = 0; i < pProviders->size(); ++i)
	{
		if (!pProviders->isObject(static_cast<unsigned>(i))) throw Poco::DataFormatException("Not an object", "providers");
		ProviderSettings entry = ProviderSettings::fromJSON(pProviders->getObject(static_cast<unsigned>(i)));
		settings.providers.push_back(std::move(entry));
	}
	return settings;
}


} // namespace Poco::AI
