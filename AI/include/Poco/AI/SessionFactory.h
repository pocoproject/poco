//
// SessionFactory.h
//
// Library: AI
// Package: Core
// Module:  SessionFactory
//
// The default session factory of the providers, which makes the sessions when
// a caller supplies no LLMProvider::SessionFactory. It is the one of the MCP
// HTTP transport.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AI_SessionFactory_INCLUDED
#define AI_SessionFactory_INCLUDED


#include "Poco/AI/AI.h"
#include "Poco/AI/MCP/HTTP/SessionFactory.h"


namespace Poco::AI {


using Poco::AI::MCP::HTTP::createClientSession;
	/// The default session factory; see
	/// Poco::AI::MCP::HTTP::createClientSession(). An https endpoint needs
	/// Poco::Net::HTTPSSessionInstantiator registered by the application.


} // namespace Poco::AI


#endif // AI_SessionFactory_INCLUDED
