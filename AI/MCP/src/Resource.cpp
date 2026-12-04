//
// Resource.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  Resource
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/Resource.h"
#include "Poco/Ascii.h"
#include "Poco/Exception.h"
#include "Poco/URI.h"
#include <set>


namespace Poco::AI::MCP {


namespace
{
	std::string optionalString(const Poco::JSON::Object::Ptr& pObject, const std::string& key)
	{
		const Poco::Dynamic::Var value = pObject->get(key);
		return value.isString() ? value.extract<std::string>() : std::string();
	}


	std::string requiredString(const Poco::JSON::Object::Ptr& pObject, const std::string& key, const std::string& what)
	{
		const Poco::Dynamic::Var value = pObject->get(key);
		if (!value.isString())
		{
			throw Poco::DataFormatException(what + " without a string " + key);
		}
		return value.extract<std::string>();
	}


	void checkObject(const Poco::JSON::Object::Ptr& pObject, const std::string& what)
	{
		if (pObject == nullptr)
		{
			throw Poco::DataFormatException(what + " is not an object");
		}
	}


	struct TemplatePart
		/// A piece of a URI template: text, or an expression.
	{
		std::string text;
			/// The text, or the name of the variable of an expression.
		bool expression = false;
		bool reserved = false;
			/// An expression of the form {+name}.
	};


	bool isVariableName(const std::string& name)
	{
		if (name.empty()) return false;
		for (const char c: name)
		{
			if (!Poco::Ascii::isAlphaNumeric(c) && c != '_' && c != '.') return false;
		}
		return true;
	}


	std::vector<TemplatePart> parseTemplate(const std::string& uriTemplate)
		/// Splits a URI template into its pieces.
	{
		std::vector<TemplatePart> parts;
		std::set<std::string> names;
		std::size_t pos = 0;
		while (pos < uriTemplate.size())
		{
			const std::size_t open = uriTemplate.find('{', pos);
			const std::size_t textEnd = open == std::string::npos ? uriTemplate.size() : open;
			if (uriTemplate.find('}', pos) < textEnd)
			{
				throw Poco::DataFormatException("URI template with a closing brace that closes no expression", uriTemplate);
			}
			if (textEnd > pos)
			{
				TemplatePart text;
				text.text = uriTemplate.substr(pos, textEnd - pos);
				parts.push_back(text);
			}
			if (open == std::string::npos) break;

			const std::size_t close = uriTemplate.find('}', open);
			if (close == std::string::npos)
			{
				throw Poco::DataFormatException("URI template with an expression that is not closed", uriTemplate);
			}
			TemplatePart expression;
			expression.expression = true;
			expression.text = uriTemplate.substr(open + 1, close - open - 1);
			if (!expression.text.empty() && expression.text[0] == '+')
			{
				expression.reserved = true;
				expression.text.erase(0, 1);
			}
			if (!isVariableName(expression.text))
			{
				throw Poco::DataFormatException("URI template with an expression that is not {name} or {+name}", uriTemplate);
			}
			if (!names.insert(expression.text).second)
			{
				throw Poco::DataFormatException("URI template with a variable used twice", uriTemplate);
			}
			if (!parts.empty() && parts.back().expression)
			{
				throw Poco::DataFormatException("URI template with two expressions without text between them", uriTemplate);
			}
			parts.push_back(expression);
			pos = close + 1;
		}
		return parts;
	}
}


Poco::JSON::Object::Ptr Resource::toObject() const
{
	Poco::JSON::Object::Ptr pObject = new Poco::JSON::Object;
	pObject->set("uri", uri);
	pObject->set("name", name);
	if (!title.empty()) pObject->set("title", title);
	if (!description.empty()) pObject->set("description", description);
	if (!mimeType.empty()) pObject->set("mimeType", mimeType);
	return pObject;
}


Resource Resource::fromObject(const Poco::JSON::Object::Ptr& object)
{
	checkObject(object, "Resource");
	Resource resource;
	resource.uri = requiredString(object, "uri", "Resource");
	resource.name = requiredString(object, "name", "Resource");
	resource.title = optionalString(object, "title");
	resource.description = optionalString(object, "description");
	resource.mimeType = optionalString(object, "mimeType");
	return resource;
}


Poco::JSON::Object::Ptr ResourceContents::toObject() const
{
	Poco::JSON::Object::Ptr pObject = new Poco::JSON::Object;
	pObject->set("uri", uri);
	if (!mimeType.empty()) pObject->set("mimeType", mimeType);
	if (binary || !blob.empty())
	{
		pObject->set("blob", blob);
	}
	else
	{
		pObject->set("text", text);
	}
	return pObject;
}


ResourceContents ResourceContents::fromObject(const Poco::JSON::Object::Ptr& object)
{
	checkObject(object, "Resource contents");
	ResourceContents contents;
	contents.uri = requiredString(object, "uri", "Resource contents");
	contents.mimeType = optionalString(object, "mimeType");
	const Poco::Dynamic::Var text = object->get("text");
	const Poco::Dynamic::Var blob = object->get("blob");
	if (text.isString())
	{
		contents.text = text.extract<std::string>();
	}
	else if (blob.isString())
	{
		contents.blob = blob.extract<std::string>();
		contents.binary = true;
	}
	else
	{
		throw Poco::DataFormatException("Resource contents without text or blob");
	}
	return contents;
}


std::vector<std::string> ResourceTemplate::variables() const
{
	std::vector<std::string> names;
	for (const TemplatePart& part: parseTemplate(uriTemplate))
	{
		if (part.expression) names.push_back(part.text);
	}
	return names;
}


bool ResourceTemplate::match(const std::string& uri, std::map<std::string, std::string>& values) const
{
	const std::vector<TemplatePart> parts = parseTemplate(uriTemplate);
	std::map<std::string, std::string> matched;
	std::size_t pos = 0;
	for (std::size_t i = 0; i < parts.size(); ++i)
	{
		const TemplatePart& part = parts[i];
		if (!part.expression)
		{
			if (uri.compare(pos, part.text.size(), part.text) != 0) return false;
			pos += part.text.size();
			continue;
		}

		// The value ends where the text behind the expression comes first;
		// before the last text of the template, where that text ends the
		// URI. One pass, without trying other ends: the URI comes from the
		// client, and may be long.
		std::size_t end = uri.size();
		if (i + 1 < parts.size())
		{
			const std::string& next = parts[i + 1].text;
			if (i + 2 == parts.size())
			{
				if (uri.size() < pos + next.size() || uri.compare(uri.size() - next.size(), next.size(), next) != 0) return false;
				end = uri.size() - next.size();
			}
			else
			{
				end = uri.find(next, pos + 1);
				if (end == std::string::npos) return false;
			}
		}
		if (end <= pos) return false;
		std::string value = uri.substr(pos, end - pos);
		if (!part.reserved)
		{
			// A slash of the value is escaped in the URI (RFC 6570, simple
			// string expansion); one that is written out ends a segment.
			if (value.find('/') != std::string::npos) return false;
			try
			{
				std::string decoded;
				Poco::URI::decode(value, decoded);
				value = decoded;
			}
			catch (const Poco::SyntaxException&)
			{
				// A percent sign that starts no escape.
				return false;
			}
		}
		matched[part.text] = value;
		pos = end;
	}
	if (pos != uri.size()) return false;
	values = matched;
	return true;
}


Poco::JSON::Object::Ptr ResourceTemplate::toObject() const
{
	Poco::JSON::Object::Ptr pObject = new Poco::JSON::Object;
	pObject->set("uriTemplate", uriTemplate);
	pObject->set("name", name);
	if (!title.empty()) pObject->set("title", title);
	if (!description.empty()) pObject->set("description", description);
	if (!mimeType.empty()) pObject->set("mimeType", mimeType);
	return pObject;
}


ResourceTemplate ResourceTemplate::fromObject(const Poco::JSON::Object::Ptr& object)
{
	checkObject(object, "Resource template");
	ResourceTemplate resourceTemplate;
	resourceTemplate.uriTemplate = requiredString(object, "uriTemplate", "Resource template");
	resourceTemplate.name = requiredString(object, "name", "Resource template");
	resourceTemplate.title = optionalString(object, "title");
	resourceTemplate.description = optionalString(object, "description");
	resourceTemplate.mimeType = optionalString(object, "mimeType");
	return resourceTemplate;
}


Poco::JSON::Object::Ptr Prompt::toObject() const
{
	Poco::JSON::Object::Ptr pObject = new Poco::JSON::Object;
	pObject->set("name", name);
	if (!title.empty()) pObject->set("title", title);
	if (!description.empty()) pObject->set("description", description);
	if (!arguments.empty())
	{
		Poco::JSON::Array::Ptr pArguments = new Poco::JSON::Array;
		for (const PromptArgument& argument: arguments)
		{
			Poco::JSON::Object::Ptr pArgument = new Poco::JSON::Object;
			pArgument->set("name", argument.name);
			if (!argument.title.empty()) pArgument->set("title", argument.title);
			if (!argument.description.empty()) pArgument->set("description", argument.description);
			pArgument->set("required", argument.required);
			pArguments->add(pArgument);
		}
		pObject->set("arguments", pArguments);
	}
	return pObject;
}


Prompt Prompt::fromObject(const Poco::JSON::Object::Ptr& object)
{
	checkObject(object, "Prompt");
	Prompt prompt;
	prompt.name = requiredString(object, "name", "Prompt");
	prompt.title = optionalString(object, "title");
	prompt.description = optionalString(object, "description");
	if (object->isArray("arguments"))
	{
		const Poco::JSON::Array::Ptr pArguments = object->getArray("arguments");
		for (std::size_t i = 0; i < pArguments->size(); ++i)
		{
			const Poco::JSON::Object::Ptr pArgument = pArguments->getObject(static_cast<unsigned>(i));
			checkObject(pArgument, "Prompt argument");
			PromptArgument argument;
			argument.name = requiredString(pArgument, "name", "Prompt argument");
			argument.title = optionalString(pArgument, "title");
			argument.description = optionalString(pArgument, "description");
			const Poco::Dynamic::Var required = pArgument->get("required");
			argument.required = required.isBoolean() && required.extract<bool>();
			prompt.arguments.push_back(argument);
		}
	}
	return prompt;
}


} // namespace Poco::AI::MCP
