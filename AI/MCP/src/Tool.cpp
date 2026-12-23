//
// Tool.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  Tool
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/Message.h"
#include "JSONCopy.h"
#include "Poco/JSON/Array.h"
#include "Poco/Exception.h"
#include "Poco/String.h"
#include <set>
#include <typeinfo>


namespace Poco::AI::MCP {


namespace
{
	[[nodiscard]] std::string optionalString(const Poco::JSON::Object::Ptr& pObject, const std::string& key)
	{
		const Poco::Dynamic::Var value = pObject->get(key);
		return value.isString() ? value.extract<std::string>() : std::string();
	}


	[[nodiscard]] bool hasAnnotation(const Poco::Dynamic::Var& value)
		/// Returns true if an x-mcp-header annotation sits anywhere in value.
	{
		if (value.type() == typeid(Poco::JSON::Object::Ptr))
		{
			const Poco::JSON::Object::Ptr& pObject = value.extract<Poco::JSON::Object::Ptr>();
			if (pObject == nullptr) return false;
			for (const std::string& key: pObject->getNames())
			{
				if (key == "x-mcp-header" || hasAnnotation(pObject->get(key))) return true;
			}
		}
		else if (value.type() == typeid(Poco::JSON::Array::Ptr))
		{
			const Poco::JSON::Array::Ptr& pArray = value.extract<Poco::JSON::Array::Ptr>();
			if (pArray == nullptr) return false;
			for (const auto& element: *pArray)
			{
				if (hasAnnotation(element)) return true;
			}
		}
		else if (value.type() == typeid(Poco::JSON::Object) || value.type() == typeid(Poco::JSON::Array))
		{
			// The copy of an object or array held by value holds pointers.
			return hasAnnotation(copyValue(value));
		}
		return false;
	}


	[[nodiscard]] bool isToken(const std::string& name)
		/// Returns true if name is a token of HTTP: a header name.
	{
		static const std::string SPECIALS("!#$%&'*+-.^_`|~");
		if (name.empty()) return false;
		for (const char c: name)
		{
			const bool alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
			if (!alnum && SPECIALS.find(c) == std::string::npos) return false;
		}
		return true;
	}


	[[nodiscard]] std::size_t lengthOf(const std::vector<std::string>& path)
		/// The bytes the names of a path have together.
	{
		std::size_t length = 0;
		for (const std::string& name: path) length += name.size();
		return length;
	}


	void collectAnnotations(const Poco::JSON::Object::Ptr& pSchema, std::vector<std::string>& path, std::set<std::string, Poco::CILess>& names, std::vector<Tool::HeaderAnnotation>& annotations)
		/// Collects the x-mcp-header annotations of a schema object reached
		/// from the root through properties keys only, and their names.
	{
		for (const std::string& key: pSchema->getNames())
		{
			const Poco::Dynamic::Var value = pSchema->get(key);
			const Poco::JSON::Object::Ptr pProperties = key == "properties" ? Impl::objectMember(pSchema, key) : Poco::JSON::Object::Ptr();
			if (key == "x-mcp-header")
			{
				if (path.empty())
				{
					throw Poco::DataFormatException("x-mcp-header at the root of the input schema");
				}
				if (!value.isString() || !isToken(value.extract<std::string>()))
				{
					throw Poco::DataFormatException("x-mcp-header that is not a header name");
				}
				if (value.extract<std::string>().size() > Tool::MAX_ANNOTATION_NAME)
				{
					throw Poco::DataFormatException("x-mcp-header whose name is longer than " + std::to_string(Tool::MAX_ANNOTATION_NAME) + " characters");
				}
				const Poco::Dynamic::Var type = pSchema->get("type");
				const std::string typeName = type.isString() ? type.extract<std::string>() : std::string();
				if (typeName != "string" && typeName != "integer" && typeName != "boolean")
				{
					throw Poco::DataFormatException("x-mcp-header on a parameter that is not a string, an integer or a boolean");
				}
				// A definition may come from an untrusted server. Every
				// annotation gets a copy of its path, so without the limits a
				// small definition with many of them below a long name takes
				// many times its size.
				if (annotations.size() >= Tool::MAX_HEADER_ANNOTATIONS)
				{
					throw Poco::DataFormatException("more than " + std::to_string(Tool::MAX_HEADER_ANNOTATIONS) + " x-mcp-header annotations");
				}
				if (lengthOf(path) > Tool::MAX_ANNOTATION_PATH)
				{
					throw Poco::DataFormatException("x-mcp-header on a parameter whose path is longer than " + std::to_string(Tool::MAX_ANNOTATION_PATH) + " bytes");
				}
				const std::string& name = value.extract<std::string>();
				if (!names.insert(name).second)
				{
					throw Poco::DataFormatException("x-mcp-header name used twice", name);
				}
				annotations.push_back(Tool::HeaderAnnotation{name, path, typeName});
			}
			else if (pProperties != nullptr)
			{
				for (const std::string& property: pProperties->getNames())
				{
					const Poco::JSON::Object::Ptr pProperty = Impl::objectMember(pProperties, property);
					if (pProperty == nullptr) continue;
					path.push_back(property);
					collectAnnotations(pProperty, path, names, annotations);
					path.pop_back();
				}
			}
			else if (hasAnnotation(value))
			{
				// Below items, the composition and conditional keywords and $ref,
				// a parameter is not statically reachable.
				throw Poco::DataFormatException("x-mcp-header on a parameter that is not reached through properties alone");
			}
		}
	}
}


Poco::JSON::Object::Ptr Tool::toObject() const
{
	Poco::JSON::Object::Ptr pObject = new Poco::JSON::Object;
	pObject->set("name", name);
	if (!title.empty()) pObject->set("title", title);
	if (!description.empty()) pObject->set("description", description);
	if (inputSchema != nullptr)
	{
		pObject->set("inputSchema", copyObject(*inputSchema));
	}
	else
	{
		Poco::JSON::Object::Ptr pSchema = new Poco::JSON::Object;
		pSchema->set("type", "object");
		pObject->set("inputSchema", pSchema);
	}
	if (outputSchema != nullptr) pObject->set("outputSchema", copyObject(*outputSchema));
	if (annotations != nullptr) pObject->set("annotations", copyObject(*annotations));
	return pObject;
}


std::vector<Tool::HeaderAnnotation> Tool::headerAnnotations() const
{
	std::vector<HeaderAnnotation> found;
	if (inputSchema == nullptr) return found;
	std::vector<std::string> path;
	std::set<std::string, Poco::CILess> names;
	collectAnnotations(inputSchema, path, names, found);
	return found;
}


Tool Tool::fromObject(const Poco::JSON::Object::Ptr& object)
{
	if (object == nullptr)
	{
		throw Poco::DataFormatException("Tool is not an object");
	}
	const Poco::Dynamic::Var name = object->get("name");
	if (!name.isString() || name.extract<std::string>().empty())
	{
		throw Poco::DataFormatException("Tool without a name");
	}
	const Poco::JSON::Object::Ptr pInputSchema = Impl::objectMember(object, "inputSchema");
	if (pInputSchema == nullptr)
	{
		throw Poco::DataFormatException("Tool without an input schema object", name.extract<std::string>());
	}
	Tool tool;
	tool.name = name.extract<std::string>();
	tool.title = optionalString(object, "title");
	tool.description = optionalString(object, "description");
	tool.inputSchema = pInputSchema;
	tool.outputSchema = Impl::objectMember(object, "outputSchema");
	tool.annotations = Impl::objectMember(object, "annotations");
	return tool;
}


} // namespace Poco::AI::MCP
