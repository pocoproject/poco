//
// Fixtures.h
//
// The tools, resources and prompts that the MCP conformance test suite
// (https://github.com/modelcontextprotocol/conformance) asks of a server
// under test, for protocol revision 2026-07-28.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Fixtures_INCLUDED
#define Fixtures_INCLUDED


#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/RequestStateSigner.h"


namespace ConformanceFixtures {


void registerAll(Poco::AI::MCP::Server& server, const Poco::AI::MCP::RequestStateSigner& signer);
	/// Registers the fixtures with the server: one of everything a server
	/// built on the POCO AI MCP library can offer. The tools that keep a
	/// request state sign it with the signer, which lives as long as the
	/// server serves requests.


} // namespace ConformanceFixtures


#endif // Fixtures_INCLUDED
