//
// TemplateMatcher.h
//
// Library: AI/MCP
// Package: Core
// Module:  TemplateMatcher
//
// The parsed URI template of a resource template, a private header.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCP_TemplateMatcher_INCLUDED
#define AIMCP_TemplateMatcher_INCLUDED


#include "Poco/AI/MCP/MCP.h"
#include <map>
#include <optional>
#include <string>
#include <vector>


namespace Poco::AI::MCP {


class TemplateMatcher
	/// A URI template of the forms ResourceTemplate describes, parsed once.
{
public:
	explicit TemplateMatcher(const std::string& uriTemplate);
		/// Parses the template. Throws Poco::DataFormatException for a
		/// template that is not valid (see ResourceTemplate::variables()).

	~TemplateMatcher() = default;

	TemplateMatcher() = delete;

	[[nodiscard]] std::optional<std::map<std::string, std::string>> match(const std::string& uri) const;
		/// Returns the variable values if the URI matches, else nothing.

	[[nodiscard]] std::vector<std::string> variables() const;
		/// Returns the names of the variables, in the order of the template.

private:
	struct Part
		/// A piece of the template: text, or an expression.
	{
		std::string text;
			/// The text, or the name of the variable of an expression.
		bool expression = false;
		bool reserved = false;
			/// An expression of the form {+name}.
	};

	std::vector<Part> _parts;
};


} // namespace Poco::AI::MCP


#endif // AIMCP_TemplateMatcher_INCLUDED
