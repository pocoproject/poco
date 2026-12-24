//
// Authorization.cpp
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  Authorization
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Authorization.h"
#include "Poco/AI/MCP/HTTP/Body.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/String.h"


namespace Poco::AI::MCP::HTTP {


std::map<std::string, std::string> bearerChallenge(const std::string& header)
{
	std::map<std::string, std::string> parameters;
	bool bearer = false;
	std::string::size_type pos = 0;
	while (pos < header.size())
	{
		while (pos < header.size() && (header[pos] == ' ' || header[pos] == '\t' || header[pos] == ',')) ++pos;
		const std::string::size_type start = pos;
		while (pos < header.size() && header[pos] != '=' && header[pos] != ',' && header[pos] != ' ' && header[pos] != '\t' && header[pos] != '"') ++pos;
		const std::string name = Poco::toLower(header.substr(start, pos - start));
		std::string::size_type next = pos;
		while (next < header.size() && (header[next] == ' ' || header[next] == '\t')) ++next;
		if (next >= header.size() || header[next] != '=')
		{
			// A scheme name. A stray quote is skipped so that the scan goes on.
			if (bearer && !name.empty()) break;
			if (!name.empty()) bearer = name == "bearer";
			else if (pos < header.size()) ++pos;
			continue;
		}
		pos = next + 1;
		while (pos < header.size() && (header[pos] == ' ' || header[pos] == '\t')) ++pos;
		std::string value;
		if (pos < header.size() && header[pos] == '"')
		{
			++pos;
			while (pos < header.size() && header[pos] != '"')
			{
				if (header[pos] == '\\' && pos + 1 < header.size()) ++pos;
				value += header[pos++];
			}
			if (pos < header.size()) ++pos;
		}
		else
		{
			while (pos < header.size() && header[pos] != ',' && header[pos] != ' ' && header[pos] != '\t') value += header[pos++];
		}
		// The first value of a name counts.
		if (bearer && !name.empty()) parameters.emplace(name, value);
	}
	return parameters;
}


std::string challengeParameter(const std::map<std::string, std::string>& parameters, const std::string& name)
{
	const auto it = parameters.find(name);
	return it != parameters.end() ? it->second : std::string();
}


std::string errorText(const std::string& error, const std::string& description)
{
	std::string text = Impl::excerpt(error, ERROR_EXCERPT);
	if (!description.empty()) text += " (" + Impl::excerpt(description, ERROR_EXCERPT) + ")";
	return text;
}


bool isLocalHost(const std::string& host)
{
	Poco::Net::IPAddress address;
	return Poco::icompare(host, "localhost") == 0 || (Poco::Net::IPAddress::tryParse(host, address) && address.isLoopback());
}


std::string redacted(const Poco::URI& uri)
{
	Poco::URI plain(uri);
	plain.setUserInfo(std::string());
	plain.setQuery(std::string());
	plain.setFragment(std::string());
	return plain.toString();
}


std::string requestTarget(const Poco::URI& uri)
{
	const std::string target = uri.getPathAndQuery();
	return target.starts_with('/') ? target : '/' + target;
}


} // namespace Poco::AI::MCP::HTTP
