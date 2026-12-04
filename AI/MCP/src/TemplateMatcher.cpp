//
// TemplateMatcher.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  TemplateMatcher
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "TemplateMatcher.h"
#include "Poco/Ascii.h"
#include "Poco/Exception.h"
#include "Poco/URI.h"
#include <set>
#include <utility>


namespace Poco::AI::MCP {


namespace
{
	[[nodiscard]] bool isVariableName(const std::string& name)
	{
		if (name.empty()) return false;
		for (const char c: name)
		{
			if (!Poco::Ascii::isAlphaNumeric(c) && c != '_' && c != '.') return false;
		}
		return true;
	}
}


TemplateMatcher::TemplateMatcher(const std::string& uriTemplate)
{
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
			Part text;
			text.text = uriTemplate.substr(pos, textEnd - pos);
			_parts.push_back(text);
		}
		if (open == std::string::npos) break;

		const std::size_t close = uriTemplate.find('}', open);
		if (close == std::string::npos)
		{
			throw Poco::DataFormatException("URI template with an expression that is not closed", uriTemplate);
		}
		Part expression;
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
		if (!_parts.empty() && _parts.back().expression)
		{
			throw Poco::DataFormatException("URI template with two expressions without text between them", uriTemplate);
		}
		_parts.push_back(expression);
		pos = close + 1;
	}
}


std::optional<std::map<std::string, std::string>> TemplateMatcher::match(const std::string& uri) const
{
	std::map<std::string, std::string> values;
	std::size_t pos = 0;
	for (std::size_t i = 0; i < _parts.size(); ++i)
	{
		const Part& part = _parts[i];
		if (!part.expression)
		{
			if (uri.compare(pos, part.text.size(), part.text) != 0) return std::nullopt;
			pos += part.text.size();
			continue;
		}

		// The value ends at the first match of the next text, or of the last text at the end of
		// the URI. One pass, no backtracking: the URI comes from the client and may be long.
		std::size_t end = uri.size();
		if (i + 1 < _parts.size())
		{
			const std::string& next = _parts[i + 1].text;
			if (i + 2 == _parts.size())
			{
				if (uri.size() < pos + next.size() || uri.compare(uri.size() - next.size(), next.size(), next) != 0) return std::nullopt;
				end = uri.size() - next.size();
			}
			else
			{
				end = uri.find(next, pos + 1);
				if (end == std::string::npos) return std::nullopt;
			}
		}
		if (end <= pos) return std::nullopt;
		std::string value = uri.substr(pos, end - pos);
		if (!part.reserved)
		{
			// Simple string expansion (RFC 6570) escapes a slash; a literal one ends a segment.
			if (value.find('/') != std::string::npos) return std::nullopt;
			try
			{
				std::string decoded;
				Poco::URI::decode(value, decoded);
				value = std::move(decoded);
			}
			catch (const Poco::SyntaxException&)
			{
				// A percent sign that starts no escape.
				return std::nullopt;
			}
		}
		values[part.text] = std::move(value);
		pos = end;
	}
	if (pos != uri.size()) return std::nullopt;
	return values;
}


std::vector<std::string> TemplateMatcher::variables() const
{
	std::vector<std::string> names;
	for (const Part& part: _parts)
	{
		if (part.expression) names.push_back(part.text);
	}
	return names;
}


} // namespace Poco::AI::MCP
