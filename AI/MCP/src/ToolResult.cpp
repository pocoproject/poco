//
// ToolResult.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  ToolResult
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/AI/MCP/Message.h"
#include "JSONCopy.h"
#include "Poco/Exception.h"


namespace Poco::AI::MCP {


namespace
{
	[[nodiscard]] bool isBlock(const Poco::JSON::Object::Ptr& pBlock)
	{
		return pBlock != nullptr && pBlock->get("type").isString();
	}


	[[nodiscard]] Poco::JSON::Array::Ptr copyContent(const Poco::JSON::Array::Ptr& pContent)
		/// A deep copy of the content blocks; null for a result that was moved
		/// from.
	{
		return pContent != nullptr ? copyArray(*pContent) : Poco::JSON::Array::Ptr();
	}


	[[nodiscard]] Poco::Dynamic::Var nullAsEmpty(const Poco::Dynamic::Var& value)
		/// Returns the value, or an empty Var for a null pointer to an object or
		/// an array: both are JSON null, but only an empty Var is seen as such.
	{
		const bool isNull =
			(value.type() == typeid(Poco::JSON::Object::Ptr) && value.extract<Poco::JSON::Object::Ptr>().isNull()) ||
			(value.type() == typeid(Poco::JSON::Array::Ptr) && value.extract<Poco::JSON::Array::Ptr>().isNull());
		return isNull ? Poco::Dynamic::Var() : value;
	}
}


ToolResult::ToolResult():
	_pContent(new Poco::JSON::Array)
{
}


ToolResult::ToolResult(const ToolResult& other):
	_pContent(copyContent(other._pContent)),
	_structuredContent(copyValue(other._structuredContent)),
	_hasStructuredContent(other._hasStructuredContent),
	_isError(other._isError)
{
}


ToolResult::ToolResult(ToolResult&& other) noexcept = default;


ToolResult::~ToolResult() = default;


ToolResult& ToolResult::operator = (const ToolResult& other)
{
	if (&other != this)
	{
		*this = ToolResult(other);
	}
	return *this;
}


ToolResult& ToolResult::operator = (ToolResult&& other) noexcept = default;


ToolResult ToolResult::error(const std::string& text)
{
	ToolResult result;
	result.addText(Impl::withoutTrace(text)).setError();
	return result;
}


ToolResult& ToolResult::addText(const std::string& text)
{
	Poco::JSON::Object::Ptr pBlock = new Poco::JSON::Object;
	pBlock->set("type", "text");
	pBlock->set("text", text);
	_pContent->add(pBlock);
	return *this;
}


ToolResult& ToolResult::addImage(const std::string& data, const std::string& mimeType)
{
	Poco::JSON::Object::Ptr pBlock = new Poco::JSON::Object;
	pBlock->set("type", "image");
	pBlock->set("data", data);
	pBlock->set("mimeType", mimeType);
	_pContent->add(pBlock);
	return *this;
}


ToolResult& ToolResult::addAudio(const std::string& data, const std::string& mimeType)
{
	Poco::JSON::Object::Ptr pBlock = new Poco::JSON::Object;
	pBlock->set("type", "audio");
	pBlock->set("data", data);
	pBlock->set("mimeType", mimeType);
	_pContent->add(pBlock);
	return *this;
}


ToolResult& ToolResult::addResourceLink(const std::string& uri, const std::string& name, const std::string& mimeType)
{
	Poco::JSON::Object::Ptr pBlock = new Poco::JSON::Object;
	pBlock->set("type", "resource_link");
	pBlock->set("uri", uri);
	pBlock->set("name", name);
	if (!mimeType.empty()) pBlock->set("mimeType", mimeType);
	_pContent->add(pBlock);
	return *this;
}


ToolResult& ToolResult::addResource(const ResourceContents& contents)
{
	Poco::JSON::Object::Ptr pBlock = new Poco::JSON::Object;
	pBlock->set("type", "resource");
	pBlock->set("resource", contents.toObject());
	_pContent->add(pBlock);
	return *this;
}


ToolResult& ToolResult::addContent(const Poco::JSON::Object::Ptr& block)
{
	if (!isBlock(block))
	{
		throw Poco::InvalidArgumentException("A content block needs a string type");
	}
	_pContent->add(block);
	return *this;
}


ToolResult& ToolResult::setError(bool isError)
{
	_isError = isError;
	return *this;
}


ToolResult& ToolResult::setStructuredContent(const Poco::Dynamic::Var& structured)
{
	_structuredContent = nullAsEmpty(structured);
	_hasStructuredContent = true;
	return *this;
}


ToolResult& ToolResult::removeStructuredContent()
{
	_structuredContent.clear();
	_hasStructuredContent = false;
	return *this;
}


Poco::JSON::Object::Ptr ToolResult::toObject() const
{
	if (_pContent == nullptr)
	{
		throw Poco::NullPointerException("Tool result that was moved from");
	}
	Poco::JSON::Object::Ptr pObject = new Poco::JSON::Object;
	pObject->set("content", _pContent);
	if (_hasStructuredContent)
	{
		pObject->set("structuredContent", _structuredContent);
	}
	pObject->set("isError", _isError);
	return pObject;
}


ToolResult ToolResult::fromObject(const Poco::JSON::Object::Ptr& object)
{
	if (object == nullptr)
	{
		throw Poco::DataFormatException("Tool result is not an object");
	}
	const Poco::JSON::Array::Ptr pContent = Impl::arrayMember(object, "content");
	if (pContent == nullptr)
	{
		throw Poco::DataFormatException("Tool result without a content array");
	}
	for (std::size_t i = 0; i < pContent->size(); ++i)
	{
		if (!isBlock(pContent->getObject(static_cast<unsigned>(i))))
		{
			throw Poco::DataFormatException("Tool result content block without a string type");
		}
	}
	const Poco::Dynamic::Var isError = object->get("isError");
	if (!isError.isEmpty() && !isError.isBoolean())
	{
		throw Poco::DataFormatException("Tool result with an isError that is not a boolean");
	}

	ToolResult result;
	result._pContent = pContent;
	result._structuredContent = nullAsEmpty(object->get("structuredContent"));
	result._hasStructuredContent = object->has("structuredContent");
	result._isError = !isError.isEmpty() && isError.extract<bool>();
	return result;
}


} // namespace Poco::AI::MCP
