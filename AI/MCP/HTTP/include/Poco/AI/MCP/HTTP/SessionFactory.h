//
// SessionFactory.h
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  SessionFactory
//
// The default session factory of the HTTP client transport, which makes the
// sessions when a caller supplies no HTTPClient::SessionFactory.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCPHTTP_SessionFactory_INCLUDED
#define AIMCPHTTP_SessionFactory_INCLUDED


#include "Poco/AI/MCP/HTTP/HTTP.h"
#include "Poco/AI/MCP/HTTP/HTTPClient.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/URI.h"
#include <memory>


namespace Poco::AI::MCP::HTTP {


[[nodiscard]] AIMCPHTTP_API std::unique_ptr<Poco::Net::HTTPClientSession> createClientSession(const Poco::URI& uri);
	/// The default session factory.
	///
	/// For an http URI it creates a plain Poco::Net::HTTPClientSession, with
	/// the proxy configuration of Poco::Net::HTTPSessionFactory::defaultFactory()
	/// when that is set, and the global one otherwise.
	/// For every other scheme it asks that factory, which needs a registered
	/// instantiator: for https, the application calls
	/// Poco::Net::HTTPSSessionInstantiator::registerInstantiator() once
	/// (from NetSSL_OpenSSL or NetSSL_Win, its choice), so this library
	/// never links a TLS implementation itself.
	///
	/// Throws Poco::UnknownURISchemeException when no instantiator is
	/// registered for the scheme.


namespace Impl {
	// Internal to the AI libraries, which share this helper: it is no part
	// of the public interface and may change.


[[nodiscard]] AIMCPHTTP_API std::unique_ptr<Poco::Net::HTTPClientSession> newSession(const HTTPClient::SessionFactory& factory, const Poco::URI& uri);
	/// A session for requests to uri from the factory, or from
	/// createClientSession() without one. For the local host, a session the
	/// factory has not connected goes there without its proxy.
	///
	/// Throws Poco::NullPointerException if the factory returns no session.


} // namespace Impl


} // namespace Poco::AI::MCP::HTTP


#endif // AIMCPHTTP_SessionFactory_INCLUDED
