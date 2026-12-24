//
// SessionFactory.cpp
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  SessionFactory
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/HTTP/SessionFactory.h"
#include "Authorization.h"
#include "Poco/Net/HTTPSessionFactory.h"
#include "Poco/Net/ProxyConfig.h"
#include "Poco/Exception.h"
#include "Poco/String.h"
#include <string>


namespace Poco::AI::MCP::HTTP {


std::unique_ptr<Poco::Net::HTTPClientSession> createClientSession(const Poco::URI& uri)
{
	if (Poco::icompare(uri.getScheme(), std::string("http")) == 0)
	{
		auto pSession = std::make_unique<Poco::Net::HTTPClientSession>(uri.getHost(), uri.getPort());
		// The constructor applied the global proxy; the factory's replaces it only when set.
		if (!Poco::Net::HTTPSessionFactory::defaultFactory().getProxyConfig().host.empty())
		{
			pSession->setProxyConfig(Poco::Net::HTTPSessionFactory::defaultFactory().getProxyConfig());
		}
		return pSession;
	}
	return std::unique_ptr<Poco::Net::HTTPClientSession>(Poco::Net::HTTPSessionFactory::defaultFactory().createClientSession(uri));
}


namespace Impl {


std::unique_ptr<Poco::Net::HTTPClientSession> newSession(const HTTPClient::SessionFactory& factory, const Poco::URI& uri)
{
	std::unique_ptr<Poco::Net::HTTPClientSession> pSession =
		factory != nullptr ? factory(uri) : createClientSession(uri);
	if (pSession == nullptr)
	{
		throw Poco::NullPointerException("The session factory returned no session", uri.getHost());
	}
	// A proxy would take the local host for itself; a connected session
	// keeps its connection.
	if (!pSession->connected() && isLocalHost(uri.getHost())) pSession->setProxyConfig(Poco::Net::ProxyConfig());
	return pSession;
}


} // namespace Impl


} // namespace Poco::AI::MCP::HTTP
