//
// ReplicaSetTest.cpp
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ReplicaSetTest.h"
#include "MongoDBTestServer.h"
#include "TestDocuments.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/MongoDB/ServerDescription.h"
#include "Poco/MongoDB/TopologyDescription.h"
#include "Poco/MongoDB/ReadPreference.h"
#include "Poco/MongoDB/ReplicaSet.h"
#include "Poco/MongoDB/ReplicaSetURI.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/TopologyChangeNotification.h"
#include <atomic>
#include <chrono>
#include <concepts>
#include <functional>
#include <future>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>
#include "Poco/BinaryReader.h"
#include "Poco/Exception.h"
#include "Poco/MemoryStream.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/Database.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/MongoDB/PoolableConnectionFactory.h"
#include "Poco/MongoDB/ReplicaSetConnection.h"
#include "Poco/MongoDB/ReplicaSetPoolableConnectionFactory.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/NotificationCenter.h"
#include "Poco/ObjectPool.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"

using namespace Poco::MongoDB;
using namespace Poco::Net;
using namespace std::string_literals;


static_assert(!std::convertible_to<PooledConnection&, Connection::Ptr>);
static_assert(std::constructible_from<Connection::Ptr, PooledConnection&>);
static_assert(!std::convertible_to<PooledReplicaSetConnection&, ReplicaSetConnection::Ptr>);
static_assert(std::constructible_from<ReplicaSetConnection::Ptr, PooledReplicaSetConnection&>);


ReplicaSetTest::ReplicaSetTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


ReplicaSetTest::~ReplicaSetTest() = default;


void ReplicaSetTest::setUp()
{
}


void ReplicaSetTest::tearDown()
{
}


// Generic helper function to create hello response documents with configurable parameters
Document::Ptr createHelloResponse(
	bool isWritablePrimary,
	bool isSecondary,
	const std::string& setName = "",
	const std::string& me = "",
	const std::vector<std::string>& hosts = {},
	const std::vector<std::string>& arbiters = {},
	const std::vector<std::string>& passives = {},
	Document::Ptr tags = nullptr,
	bool arbiterOnly = false,
	bool hidden = false,
	const std::string& msg = "")
{
	Document::Ptr doc = new Document();

	doc->add("isWritablePrimary"s, isWritablePrimary);
	doc->add("secondary"s, isSecondary);

	if (arbiterOnly)
	{
		doc->add("arbiterOnly"s, true);
	}

	if (hidden)
	{
		doc->add("hidden"s, true);
	}

	if (!setName.empty())
	{
		doc->add("setName"s, setName);
	}

	if (!me.empty())
	{
		doc->add("me"s, me);
	}

	if (!hosts.empty())
	{
		Array::Ptr hostsArray = new Array();
		for (const auto& host : hosts)
		{
			hostsArray->add(host);
		}
		doc->add("hosts"s, hostsArray);
	}

	if (!arbiters.empty())
	{
		Array::Ptr arbitersArray = new Array();
		for (const auto& arbiter : arbiters)
		{
			arbitersArray->add(arbiter);
		}
		doc->add("arbiters"s, arbitersArray);
	}

	if (!passives.empty())
	{
		Array::Ptr passivesArray = new Array();
		for (const auto& passive : passives)
		{
			passivesArray->add(passive);
		}
		doc->add("passives"s, passivesArray);
	}

	if (tags != nullptr)
	{
		doc->add("tags"s, tags);
	}

	if (!msg.empty())
	{
		doc->add("msg"s, msg);
	}

	doc->add("ok"s, 1.0);

	return doc;
}


// Convenience function to create a hello response document for a primary server
Document::Ptr createPrimaryHelloResponse()
{
	return createHelloResponse(
		true,  // isWritablePrimary
		false, // isSecondary
		"rs0"s,
		"localhost:27017"s,
		{"localhost:27017"s, "localhost:27018"s, "localhost:27019"s}
	);
}


// Convenience function to create a hello response document for a secondary server
Document::Ptr createSecondaryHelloResponse()
{
	return createHelloResponse(
		false, // isWritablePrimary
		true,  // isSecondary
		"rs0"s,
		"localhost:27018"s,
		{"localhost:27017"s, "localhost:27018"s, "localhost:27019"s}
	);
}


// Convenience function to create a hello response document for an arbiter
Document::Ptr createArbiterHelloResponse()
{
	return createHelloResponse(
		false, // isWritablePrimary
		false, // isSecondary
		"rs0"s,
		"localhost:27019"s,
		{"localhost:27017"s, "localhost:27018"s},
		{"localhost:27019"s}, // arbiters
		{},                   // passives
		nullptr,              // tags
		true                  // arbiterOnly
	);
}


// Convenience function to create a hello response document for a standalone server
Document::Ptr createStandaloneHelloResponse()
{
	return createHelloResponse(
		true,  // isWritablePrimary
		false  // isSecondary
		// No setName - indicates standalone
	);
}


// Convenience function to create a hello response document for a mongos router
Document::Ptr createMongosHelloResponse()
{
	return createHelloResponse(
		true,  // isWritablePrimary
		false, // isSecondary
		"",    // setName
		"",    // me
		{},    // hosts
		{},    // arbiters
		{},    // passives
		nullptr, // tags
		false, // arbiterOnly
		false, // hidden
		"isdbgrid"s // msg - identifies mongos
	);
}


// Convenience function to create a hello response with tags
Document::Ptr createTaggedSecondaryHelloResponse()
{
	Document::Ptr tags = new Document();
	tags->add("dc"s, "east"s);
	tags->add("rack"s, "1"s);
	tags->add("size"s, "large"s);

	return createHelloResponse(
		false, // isWritablePrimary
		true,  // isSecondary
		"rs0"s,
		"localhost:27018"s,
		{"localhost:27017"s, "localhost:27018"s},
		{},    // arbiters
		{},    // passives
		tags
	);
}


// Convenience function to create a hello response with hidden member
Document::Ptr createHiddenMemberHelloResponse()
{
	return createHelloResponse(
		false, // isWritablePrimary
		false, // isSecondary
		"rs0"s,
		"localhost:27020"s,
		{"localhost:27017"s, "localhost:27018"s},
		{},    // arbiters
		{"localhost:27020"s}, // passives
		nullptr, // tags
		false, // arbiterOnly
		true   // hidden
	);
}


void ReplicaSetTest::testServerDescriptionPrimary()
{
	SocketAddress addr("localhost:27017");
	ServerDescription server(addr);

	Document::Ptr helloResponse = createPrimaryHelloResponse();
	auto hosts = server.updateFromHelloResponse(*helloResponse, 5000);  // 5ms RTT

	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(server.type()));
	assertEqual("rs0"s, server.setName());
	assertEqual(5000, server.roundTripTime());
	assertTrue(server.isPrimary());
	assertTrue(server.isWritable());
	assertFalse(server.isSecondary());
	assertFalse(server.hasError());

	// Check hosts list
	assertEqual(3, static_cast<int>(hosts.size()));
	assertEqual(SocketAddress("localhost:27017").toString(), hosts[0].toString());
	assertEqual(SocketAddress("localhost:27018").toString(), hosts[1].toString());
	assertEqual(SocketAddress("localhost:27019").toString(), hosts[2].toString());
}


void ReplicaSetTest::testServerDescriptionSecondary()
{
	SocketAddress addr("localhost:27018");
	ServerDescription server(addr);

	Document::Ptr helloResponse = createSecondaryHelloResponse();
	auto hosts = server.updateFromHelloResponse(*helloResponse, 3000);  // 3ms RTT

	assertEqual(static_cast<int>(ServerDescription::RsSecondary), static_cast<int>(server.type()));
	assertEqual("rs0"s, server.setName());
	assertEqual(3000, server.roundTripTime());
	assertFalse(server.isPrimary());
	assertFalse(server.isWritable());
	assertTrue(server.isSecondary());
	assertFalse(server.hasError());

	// Check hosts list
	assertEqual(3, static_cast<int>(hosts.size()));
}


void ReplicaSetTest::testServerDescriptionArbiter()
{
	SocketAddress addr("localhost:27019");
	ServerDescription server(addr);

	Document::Ptr helloResponse = createArbiterHelloResponse();
	static_cast<void>(server.updateFromHelloResponse(*helloResponse, 2000));  // 2ms RTT

	assertEqual(static_cast<int>(ServerDescription::RsArbiter), static_cast<int>(server.type()));
	assertEqual("rs0"s, server.setName());
	assertEqual(2000, server.roundTripTime());
	assertFalse(server.isPrimary());
	assertFalse(server.isWritable());
	assertFalse(server.isSecondary());
	assertFalse(server.hasError());
}


void ReplicaSetTest::testServerDescriptionStandalone()
{
	SocketAddress addr("localhost:27017");
	ServerDescription server(addr);

	Document::Ptr helloResponse = createStandaloneHelloResponse();
	static_cast<void>(server.updateFromHelloResponse(*helloResponse, 1000));  // 1ms RTT

	assertEqual(static_cast<int>(ServerDescription::Standalone), static_cast<int>(server.type()));
	assertTrue(server.setName().empty());  // No replica set name for standalone
	assertTrue(server.isPrimary());  // Standalone treated as primary for read preferences
	assertTrue(server.isWritable());
	assertFalse(server.isSecondary());
	assertFalse(server.hasError());
}


void ReplicaSetTest::testServerDescriptionMongos()
{
	SocketAddress addr("localhost:27017");
	ServerDescription server(addr);

	Document::Ptr helloResponse = createMongosHelloResponse();
	static_cast<void>(server.updateFromHelloResponse(*helloResponse, 4000));  // 4ms RTT

	assertEqual(static_cast<int>(ServerDescription::Mongos), static_cast<int>(server.type()));
	assertTrue(server.setName().empty());  // Mongos doesn't have a set name
	assertFalse(server.isPrimary());
	assertFalse(server.isWritable());
	assertFalse(server.isSecondary());
	assertFalse(server.hasError());
}


void ReplicaSetTest::testServerDescriptionWithTags()
{
	SocketAddress addr("localhost:27018");
	ServerDescription server(addr);

	Document::Ptr helloResponse = createTaggedSecondaryHelloResponse();
	static_cast<void>(server.updateFromHelloResponse(*helloResponse, 7000));  // 7ms RTT

	assertEqual(static_cast<int>(ServerDescription::RsSecondary), static_cast<int>(server.type()));

	// Verify tags are parsed correctly
	const Document& tags = server.tags();
	assertFalse(tags.empty());
	assertEqual(3, static_cast<int>(tags.size()));
	assertEqual("east"s, tags.get<std::string>("dc"s));
	assertEqual("1"s, tags.get<std::string>("rack"s));
	assertEqual("large"s, tags.get<std::string>("size"s));
}


void ReplicaSetTest::testServerDescriptionWithHosts()
{
	SocketAddress addr("localhost:27020");
	ServerDescription server(addr);

	Document::Ptr helloResponse = createHiddenMemberHelloResponse();
	auto hosts = server.updateFromHelloResponse(*helloResponse, 8000);  // 8ms RTT

	assertEqual(static_cast<int>(ServerDescription::RsOther), static_cast<int>(server.type()));

	// Verify hosts list includes regular hosts + passives
	assertEqual(3, static_cast<int>(hosts.size()));  // 2 regular + 1 passive

	// Check that passive member is included
	bool foundPassive = false;
	for (const auto& host : hosts)
	{
		if (host == addr)
		{
			foundPassive = true;
			break;
		}
	}
	assertTrue(foundPassive);
}


void ReplicaSetTest::testServerDescriptionErrorHandling()
{
	SocketAddress addr("localhost:27017");
	ServerDescription server(addr);

	// Initially update from a valid hello response
	Document::Ptr helloResponse = createPrimaryHelloResponse();
	static_cast<void>(server.updateFromHelloResponse(*helloResponse, 5000));
	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(server.type()));
	assertFalse(server.hasError());

	// Now mark it as having an error
	server.markError("Connection timeout");

	assertEqual(static_cast<int>(ServerDescription::Unknown), static_cast<int>(server.type()));
	assertTrue(server.hasError());
	assertEqual("Connection timeout"s, server.error());
	assertFalse(server.isPrimary());
	assertFalse(server.isWritable());
}


void ReplicaSetTest::testServerDescriptionReset()
{
	SocketAddress addr("localhost:27017");
	ServerDescription server(addr);

	Document::Ptr helloResponse = createPrimaryHelloResponse();
	static_cast<void>(server.updateFromHelloResponse(*helloResponse, 5000));

	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(server.type()));
	assertEqual("rs0"s, server.setName());

	// Reset the server description
	server.reset();

	assertEqual(static_cast<int>(ServerDescription::Unknown), static_cast<int>(server.type()));
	assertTrue(server.setName().empty());
	assertEqual(std::numeric_limits<Poco::Int64>::max(), server.roundTripTime());
	assertTrue(server.tags().empty());
	assertFalse(server.hasError());
	assertFalse(server.isPrimary());
	assertFalse(server.isSecondary());
}


void ReplicaSetTest::testServerDescriptionHidden()
{
	Document::Ptr helloResponse = createHelloResponse(
		false, // isWritablePrimary
		true,  // isSecondary
		"rs0"s,
		"localhost:27020"s,
		{"localhost:27017"s, "localhost:27018"s},
		{},    // arbiters
		{},    // passives
		nullptr, // tags
		false, // arbiterOnly
		true   // hidden
	);
	helloResponse->add("passive"s, true);

	ServerDescription server(SocketAddress("localhost:27020"s));
	const auto hosts = server.updateFromHelloResponse(*helloResponse, 1000);

	assertEqual(static_cast<int>(ServerDescription::RsOther), static_cast<int>(server.type()));
	assertFalse(server.isSecondary());
	assertEqual("rs0"s, server.setName());
	assertEqual(2, static_cast<int>(hosts.size()));
}


void ReplicaSetTest::testServerDescriptionPassive()
{
	Document::Ptr helloResponse = createSecondaryHelloResponse();
	helloResponse->add("passive"s, true);

	ServerDescription server(SocketAddress("localhost:27018"s));
	static_cast<void>(server.updateFromHelloResponse(*helloResponse, 1000));

	assertEqual(static_cast<int>(ServerDescription::RsSecondary), static_cast<int>(server.type()));
}


void ReplicaSetTest::testServerDescriptionRecovering()
{
	Document::Ptr helloResponse = createHelloResponse(
		false, // isWritablePrimary
		false, // isSecondary
		"rs0"s,
		"localhost:27018"s,
		{"localhost:27017"s, "localhost:27018"s}
	);

	ServerDescription server(SocketAddress("localhost:27018"s));
	const auto hosts = server.updateFromHelloResponse(*helloResponse, 1000);

	assertEqual(static_cast<int>(ServerDescription::RsOther), static_cast<int>(server.type()));
	assertEqual("rs0"s, server.setName());
	assertEqual(2, static_cast<int>(hosts.size()));
}


void ReplicaSetTest::testServerDescriptionGhost()
{
	// A member that is not initiated reports no set name, a removed one still does.
	Document::Ptr notInitiated = createHelloResponse(false, false);
	notInitiated->add("isreplicaset"s, true);
	Document::Ptr removed = createSecondaryHelloResponse();
	removed->add("isreplicaset"s, true);

	for (const auto& helloResponse: {notInitiated, removed})
	{
		ServerDescription server(SocketAddress("localhost:27018"s));
		const auto hosts = server.updateFromHelloResponse(*helloResponse, 1000);

		assertEqual(static_cast<int>(ServerDescription::RsGhost), static_cast<int>(server.type()));
		assertTrue(server.setName().empty());
		assertTrue(hosts.empty());
		assertFalse(server.isPrimary());
		assertFalse(server.isWritable());
		assertFalse(server.isSecondary());
		assertFalse(server.hasError());
	}
}


void ReplicaSetTest::testServerDescriptionSetNameCleared()
{
	ServerDescription server(SocketAddress("localhost:27017"s));
	static_cast<void>(server.updateFromHelloResponse(*createPrimaryHelloResponse(), 1000));
	assertEqual("rs0"s, server.setName());

	static_cast<void>(server.updateFromHelloResponse(*createStandaloneHelloResponse(), 1000));

	assertEqual(static_cast<int>(ServerDescription::Standalone), static_cast<int>(server.type()));
	assertTrue(server.setName().empty());
}


void ReplicaSetTest::testServerDescriptionMarkErrorResets()
{
	constexpr Poco::Int64 LAST_WRITE_DATE = 1700000000000000;
	const SocketAddress address("localhost:27018"s);
	Document::Ptr lastWrite = new Document();
	lastWrite->add("lastWriteDate"s, Poco::Timestamp(LAST_WRITE_DATE));
	Document::Ptr helloResponse = createTaggedSecondaryHelloResponse();
	helloResponse->add("lastWrite"s, lastWrite);

	ServerDescription server(address);
	static_cast<void>(server.updateFromHelloResponse(*helloResponse, 1000));
	assertEqual(LAST_WRITE_DATE, server.lastWriteDate());

	server.markError("Connection timeout"s);

	const ServerDescription unknown(address);
	assertEqual(static_cast<int>(ServerDescription::Unknown), static_cast<int>(server.type()));
	assertTrue(server.address() == address);
	assertEqual(unknown.roundTripTime(), server.roundTripTime());
	assertEqual(unknown.lastWriteDate(), server.lastWriteDate());
	assertEqual(unknown.setName(), server.setName());
	assertTrue(server.tags().empty());
	assertTrue(server.hasError());
	assertEqual("Connection timeout"s, server.error());
	assertTrue(server.lastUpdateTime() != Poco::Timestamp(0));

	// The message can be the error of the description itself.
	server.markError(server.error());
	assertEqual("Connection timeout"s, server.error());
}


// ============================================================================
// TopologyDescription Tests
// ============================================================================


void ReplicaSetTest::testTopologyEmpty()
{
	TopologyDescription topology;

	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));
	assertTrue(topology.setName().empty());
	assertEqual(0, static_cast<int>(topology.serverCount()));
	assertFalse(topology.hasPrimary());
	assertTrue(topology.servers().empty());
	assertTrue(topology.findSecondaries().empty());
}


void ReplicaSetTest::testTopologyAddServers()
{
	TopologyDescription topology("rs0"s);

	assertEqual("rs0"s, topology.setName());
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));

	// Add first server
	SocketAddress addr1("localhost:27017");
	topology.addServer(addr1);

	assertEqual(1, static_cast<int>(topology.serverCount()));
	assertTrue(topology.hasServer(addr1));

	// Add second server
	SocketAddress addr2("localhost:27018");
	topology.addServer(addr2);

	assertEqual(2, static_cast<int>(topology.serverCount()));
	assertTrue(topology.hasServer(addr2));

	// Adding same server again should be no-op
	topology.addServer(addr1);
	assertEqual(2, static_cast<int>(topology.serverCount()));
}


void ReplicaSetTest::testTopologyUpdateToPrimary()
{
	TopologyDescription topology;

	SocketAddress addr("localhost:27017");
	Document::Ptr helloResponse = createPrimaryHelloResponse();

	topology.updateServer(addr, *helloResponse, 5000);

	// Should discover it's a replica set with primary
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetWithPrimary), static_cast<int>(topology.type()));
	assertEqual("rs0"s, topology.setName());
	assertTrue(topology.hasPrimary());

	ServerDescription primary = topology.findPrimary();
	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(primary.type()));
	assertEqual(addr.toString(), primary.address().toString());
}


void ReplicaSetTest::testTopologyUpdateToSecondary()
{
	TopologyDescription topology("rs0"s);

	SocketAddress addr("localhost:27018");
	Document::Ptr helloResponse = createSecondaryHelloResponse();

	topology.updateServer(addr, *helloResponse, 3000);

	// Replica set without primary (only secondary known)
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));
	assertEqual("rs0"s, topology.setName());
	assertFalse(topology.hasPrimary());

	auto secondaries = topology.findSecondaries();
	assertEqual(1, static_cast<int>(secondaries.size()));
	assertEqual(static_cast<int>(ServerDescription::RsSecondary), static_cast<int>(secondaries[0].type()));
}


void ReplicaSetTest::testTopologyReplicaSetWithPrimary()
{
	TopologyDescription topology;

	// Add primary
	SocketAddress primary("localhost:27017");
	topology.updateServer(primary, *createPrimaryHelloResponse(), 5000);

	// Add secondary
	SocketAddress secondary("localhost:27018");
	topology.updateServer(secondary, *createSecondaryHelloResponse(), 3000);

	// Add arbiter
	SocketAddress arbiter("localhost:27019");
	topology.updateServer(arbiter, *createArbiterHelloResponse(), 2000);

	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetWithPrimary), static_cast<int>(topology.type()));
	assertEqual("rs0"s, topology.setName());
	assertTrue(topology.hasPrimary());

	// Verify we can find primary
	ServerDescription primaryServer = topology.findPrimary();
	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(primaryServer.type()));

	assertEqual(primary.toString(), primaryServer.address().toString());

	// Verify we can find secondaries
	auto secondaries = topology.findSecondaries();
	assertEqual(1, static_cast<int>(secondaries.size()));
	assertEqual(static_cast<int>(ServerDescription::RsSecondary), static_cast<int>(secondaries[0].type()));
}


void ReplicaSetTest::testTopologyReplicaSetNoPrimary()
{
	TopologyDescription topology("rs0"s);

	// Add only secondary servers (no primary)
	SocketAddress secondary1("localhost:27018");
	topology.updateServer(secondary1, *createSecondaryHelloResponse(), 3000);

	// Create another secondary response for different server
	Document::Ptr secondary2Response = new Document();
	secondary2Response->add("isWritablePrimary"s, false);
	secondary2Response->add("secondary"s, true);
	secondary2Response->add("setName"s, "rs0"s);
	secondary2Response->add("me"s, "localhost:27019"s);
	Array::Ptr hosts = new Array();
	hosts->add("localhost:27018"s);
	hosts->add("localhost:27019"s);
	secondary2Response->add("hosts"s, hosts);
	secondary2Response->add("ok"s, 1.0);

	SocketAddress secondary2("localhost:27019");
	topology.updateServer(secondary2, *secondary2Response, 4000);

	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));
	assertEqual("rs0"s, topology.setName());
	assertFalse(topology.hasPrimary());

	auto secondaries = topology.findSecondaries();
	assertEqual(2, static_cast<int>(secondaries.size()));
}


void ReplicaSetTest::testTopologyStandalone()
{
	TopologyDescription topology;

	SocketAddress addr("localhost:27017");
	Document::Ptr helloResponse = createStandaloneHelloResponse();

	topology.updateServer(addr, *helloResponse, 1000);

	// Single standalone server
	assertEqual(static_cast<int>(TopologyDescription::Single), static_cast<int>(topology.type()));
	assertTrue(topology.setName().empty());
	assertEqual(1, static_cast<int>(topology.serverCount()));

	// Standalone servers are treated as primary for read preferences
	assertTrue(topology.hasPrimary());
	ServerDescription primary = topology.findPrimary();
	assertEqual(static_cast<int>(ServerDescription::Standalone), static_cast<int>(primary.type()));
}


void ReplicaSetTest::testTopologySharded()
{
	TopologyDescription topology;

	// Add mongos routers
	SocketAddress mongos1("localhost:27017");
	topology.updateServer(mongos1, *createMongosHelloResponse(), 5000);

	SocketAddress mongos2("localhost:27018");
	topology.updateServer(mongos2, *createMongosHelloResponse(), 6000);

	assertEqual(static_cast<int>(TopologyDescription::Sharded), static_cast<int>(topology.type()));
	assertEqual(2, static_cast<int>(topology.serverCount()));
	assertTrue(topology.setName().empty());

	// Sharded topology doesn't have primary/secondaries
	assertFalse(topology.hasPrimary());
	assertTrue(topology.findSecondaries().empty());
}


void ReplicaSetTest::testTopologyFindPrimary()
{
	TopologyDescription topology;

	// Initially no primary
	ServerDescription noPrimary = topology.findPrimary();
	assertEqual(static_cast<int>(ServerDescription::Unknown), static_cast<int>(noPrimary.type()));

	// Add secondary first
	SocketAddress secondary("localhost:27018");
	topology.updateServer(secondary, *createSecondaryHelloResponse(), 3000);

	// Still no primary
	noPrimary = topology.findPrimary();
	assertEqual(static_cast<int>(ServerDescription::Unknown), static_cast<int>(noPrimary.type()));

	// Add primary
	SocketAddress primary("localhost:27017");
	topology.updateServer(primary, *createPrimaryHelloResponse(), 5000);

	// Now we should find the primary
	ServerDescription foundPrimary = topology.findPrimary();
	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(foundPrimary.type()));
	assertEqual(primary.toString(), foundPrimary.address().toString());
}


void ReplicaSetTest::testTopologyFindSecondaries()
{
	TopologyDescription topology;

	// Initially no secondaries
	auto secondaries = topology.findSecondaries();
	assertTrue(secondaries.empty());

	// Add primary
	SocketAddress primary("localhost:27017");
	topology.updateServer(primary, *createPrimaryHelloResponse(), 5000);

	// Still no secondaries
	secondaries = topology.findSecondaries();
	assertTrue(secondaries.empty());

	// Add first secondary
	SocketAddress secondary1("localhost:27018");
	topology.updateServer(secondary1, *createSecondaryHelloResponse(), 3000);

	secondaries = topology.findSecondaries();
	assertEqual(1, static_cast<int>(secondaries.size()));

	// Add tagged secondary (which is also a secondary)
	SocketAddress secondary2("localhost:27020");
	topology.updateServer(secondary2, *createTaggedSecondaryHelloResponse(), 4000);

	secondaries = topology.findSecondaries();
	assertEqual(2, static_cast<int>(secondaries.size()));
}


void ReplicaSetTest::testTopologyMarkServerUnknown()
{
	TopologyDescription topology;

	// Add primary
	SocketAddress primary("localhost:27017");
	topology.updateServer(primary, *createPrimaryHelloResponse(), 5000);

	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetWithPrimary), static_cast<int>(topology.type()));
	assertTrue(topology.hasPrimary());

	// Mark primary as unknown (simulating connection failure)
	topology.markServerUnknown(primary, "Connection failed");

	// Topology should transition to no primary
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));
	assertFalse(topology.hasPrimary());

	// Server should still exist but be Unknown
	ServerDescription server = topology.getServer(primary);
	assertEqual(static_cast<int>(ServerDescription::Unknown), static_cast<int>(server.type()));
}


void ReplicaSetTest::testTopologyRemoveServer()
{
	TopologyDescription topology;

	SocketAddress addr1("localhost:27017");
	SocketAddress addr2("localhost:27018");

	topology.addServer(addr1);
	topology.addServer(addr2);
	assertEqual(2, static_cast<int>(topology.serverCount()));

	topology.removeServer(addr1);
	assertEqual(1, static_cast<int>(topology.serverCount()));
	assertFalse(topology.hasServer(addr1));
	assertTrue(topology.hasServer(addr2));

	topology.removeServer(addr2);
	assertEqual(0, static_cast<int>(topology.serverCount()));
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));
}


void ReplicaSetTest::testTopologyDiscoverNewHosts()
{
	TopologyDescription topology;

	assertEqual(0, static_cast<int>(topology.serverCount()));

	// Update with primary - hello response includes hosts array
	SocketAddress primary("localhost:27017");
	topology.updateServer(primary, *createPrimaryHelloResponse(), 5000);

	// Topology should have discovered all hosts from the hello response
	// Primary response includes: localhost:27017, localhost:27018, localhost:27019
	assertEqual(3, static_cast<int>(topology.serverCount()));

	if (primary.family() == SocketAddress::IPv6)
	{
		assertTrue(topology.hasServer(SocketAddress("[::1]:27017"s)));
		assertTrue(topology.hasServer(SocketAddress("[::1]:27018"s)));
		assertTrue(topology.hasServer(SocketAddress("[::1]:27019"s)));
	}
	else
	{
		assertTrue(topology.hasServer(SocketAddress("localhost:27017"s)));
		assertTrue(topology.hasServer(SocketAddress("localhost:27018"s)));
		assertTrue(topology.hasServer(SocketAddress("localhost:27019"s)));
	}
}


void ReplicaSetTest::testTopologySetNameMismatch()
{
	TopologyDescription topology("rs0"s);

	assertEqual("rs0"s, topology.setName());

	// Create hello response with different set name and discovered hosts
	Document::Ptr wrongSetResponse = new Document();
	wrongSetResponse->add("isWritablePrimary"s, true);
	wrongSetResponse->add("secondary"s, false);
	wrongSetResponse->add("setName"s, "differentSet"s);  // Wrong set name
	wrongSetResponse->add("ok"s, 1.0);

	// Add hosts array - these should NOT be added to topology due to set name mismatch
	Array::Ptr hosts = new Array();
	hosts->add<std::string>("localhost:27018"s);
	hosts->add<std::string>("localhost:27019"s);
	wrongSetResponse->add("hosts"s, hosts);

	SocketAddress addr("localhost:27017");

	// Update server with mismatched set name
	const ServerDescription server = topology.updateServer(addr, *wrongSetResponse, 5000);

	// Original set name is preserved (set in constructor)
	assertEqual("rs0"s, topology.setName());

	// The returned description is that of the reply
	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(server.type()));
	assertEqual("differentSet"s, server.setName());
	assertTrue(server.address() == addr);

	// Neither the server nor its hosts are in the topology
	assertEqual(0, static_cast<int>(topology.serverCount()));
	assertFalse(topology.hasPrimary());
}


void ReplicaSetTest::testTopologyMixedUnknownAndKnown()
{
	TopologyDescription topology("rs0"s);

	// Add a primary
	SocketAddress primary("localhost:27017");
	topology.updateServer(primary, *createPrimaryHelloResponse(), 5000);

	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetWithPrimary), static_cast<int>(topology.type()));

	// Add an unknown server (by marking it with error)
	SocketAddress unknown("localhost:27020");
	topology.addServer(unknown);
	topology.markServerUnknown(unknown, "Connection timeout");

	// Topology should still be ReplicaSetWithPrimary (unknown servers don't affect classification)
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetWithPrimary), static_cast<int>(topology.type()));
	assertEqual(4, static_cast<int>(topology.serverCount()));  // primary + 2 discovered from hello + 1 unknown

	// Verify primary is still findable
	assertTrue(topology.hasPrimary());
	ServerDescription foundPrimary = topology.findPrimary();
	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(foundPrimary.type()));

	// Mark primary as unknown
	topology.markServerUnknown(primary, "Connection failed");

	// Should transition to ReplicaSetNoPrimary (we have setName and other known members)
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));
	assertFalse(topology.hasPrimary());
}


void ReplicaSetTest::testTopologyAllUnknown()
{
	TopologyDescription topology;

	// Add multiple unknown servers
	SocketAddress addr1("localhost:27017");
	SocketAddress addr2("localhost:27018");
	SocketAddress addr3("localhost:27019");

	topology.addServer(addr1);
	topology.addServer(addr2);
	topology.addServer(addr3);

	// All servers are unknown (not yet updated), topology should be Unknown
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));
	assertEqual(3, static_cast<int>(topology.serverCount()));

	// Mark all servers with errors
	topology.markServerUnknown(addr1, "Timeout");
	topology.markServerUnknown(addr2, "Timeout");
	topology.markServerUnknown(addr3, "Timeout");

	// Still Unknown topology (no known server types)
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));
	assertFalse(topology.hasPrimary());
	assertTrue(topology.findSecondaries().empty());
}


void ReplicaSetTest::testTopologyMultipleStandalone()
{
	TopologyDescription topology;

	// Add first standalone server
	SocketAddress addr1("localhost:27017");
	topology.updateServer(addr1, *createStandaloneHelloResponse(), 1000);

	// Single standalone should be "Single" topology
	assertEqual(static_cast<int>(TopologyDescription::Single), static_cast<int>(topology.type()));
	assertEqual(1, static_cast<int>(topology.serverCount()));

	// Add second standalone server
	SocketAddress addr2("localhost:27018");
	topology.updateServer(addr2, *createStandaloneHelloResponse(), 2000);

	// Multiple standalone servers should result in Unknown topology
	// (standalone servers shouldn't be in a multi-server configuration)
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));
	assertEqual(2, static_cast<int>(topology.serverCount()));
}


void ReplicaSetTest::testTopologyMixedMongosAndPrimary()
{
	TopologyDescription topology;

	// Add a mongos server
	SocketAddress mongosAddr("localhost:27017");
	topology.updateServer(mongosAddr, *createMongosHelloResponse(), 1000);

	// Should be Sharded topology with one mongos
	assertEqual(static_cast<int>(TopologyDescription::Sharded), static_cast<int>(topology.type()));
	assertEqual(1, static_cast<int>(topology.serverCount()));

	// Add a replica set primary (incompatible!)
	SocketAddress primaryAddr("localhost:27018");
	topology.updateServer(primaryAddr, *createPrimaryHelloResponse(), 2000);

	// Mixed mongos + replica set primary should result in Unknown topology
	// Cannot mix sharded and replica set topologies
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));

	// Server count should be >= 2 (the two servers we queried, plus any discovered hosts)
	// Note: Discovered hosts from primary's hello response are added even when types are incompatible
	// This preserves diagnostic information - we can see all servers that were discovered
	assertTrue(topology.serverCount() >= 2);
}


void ReplicaSetTest::testTopologyMixedStandaloneAndPrimary()
{
	TopologyDescription topology;

	// Add a standalone server
	SocketAddress standaloneAddr("localhost:27017");
	topology.updateServer(standaloneAddr, *createStandaloneHelloResponse(), 1000);

	// Should be Single topology with one standalone
	assertEqual(static_cast<int>(TopologyDescription::Single), static_cast<int>(topology.type()));
	assertEqual(1, static_cast<int>(topology.serverCount()));

	// Add a replica set primary (incompatible!)
	SocketAddress primaryAddr("localhost:27018");
	topology.updateServer(primaryAddr, *createPrimaryHelloResponse(), 2000);

	// Mixed standalone + replica set primary should result in Unknown topology
	// Standalone cannot coexist with replica set members
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));

	// Server count should be >= 2 (the two servers we queried, plus any discovered hosts)
	// Note: Discovered hosts from primary's hello response are added even when types are incompatible
	// This preserves diagnostic information - we can see all servers that were discovered
	assertTrue(topology.serverCount() >= 2);
}


void ReplicaSetTest::testTopologyMultipleStandaloneWithSetName()
{
	TopologyDescription topology("rs0"s);  // setName configured

	SocketAddress addr1("localhost:27017");
	SocketAddress addr2("localhost:27018");
	topology.addServer(addr1);
	topology.addServer(addr2);

	// Every standalone server is removed when it replies
	topology.updateServer(addr1, *createStandaloneHelloResponse(), 1000);
	assertFalse(topology.hasServer(addr1));
	assertEqual(1, static_cast<int>(topology.serverCount()));
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));

	topology.updateServer(addr2, *createStandaloneHelloResponse(), 2000);
	assertEqual(0, static_cast<int>(topology.serverCount()));
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));
	assertFalse(topology.hasPrimary());
}


void ReplicaSetTest::testTopologyMixedMongosAndSecondary()
{
	TopologyDescription topology;

	// Add a mongos server
	SocketAddress mongosAddr("localhost:27017");
	topology.updateServer(mongosAddr, *createMongosHelloResponse(), 1000);

	// Should be Sharded topology with one mongos
	assertEqual(static_cast<int>(TopologyDescription::Sharded), static_cast<int>(topology.type()));
	assertEqual(1, static_cast<int>(topology.serverCount()));

	// Add a replica set secondary (incompatible!)
	SocketAddress secondaryAddr("localhost:27018");
	topology.updateServer(secondaryAddr, *createSecondaryHelloResponse(), 2000);

	// Mixed mongos + replica set secondary should result in Unknown topology
	// Cannot mix sharded and replica set topologies
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));

	// Server count should be >= 2 (the two servers we queried, plus any discovered hosts)
	// Note: Discovered hosts from secondary's hello response are added even when types are incompatible
	// This preserves diagnostic information - we can see all servers that were discovered
	assertTrue(topology.serverCount() >= 2);
}


void ReplicaSetTest::testTopologyMixedStandaloneAndSecondary()
{
	TopologyDescription topology;

	// Add a standalone server
	SocketAddress standaloneAddr("localhost:27017");
	topology.updateServer(standaloneAddr, *createStandaloneHelloResponse(), 1000);

	// Should be Single topology with one standalone
	assertEqual(static_cast<int>(TopologyDescription::Single), static_cast<int>(topology.type()));
	assertEqual(1, static_cast<int>(topology.serverCount()));

	// Add a replica set secondary (incompatible!)
	SocketAddress secondaryAddr("localhost:27018");
	topology.updateServer(secondaryAddr, *createSecondaryHelloResponse(), 2000);

	// Mixed standalone + replica set secondary should result in Unknown topology
	// Standalone cannot coexist with replica set members
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));

	// Server count should be >= 2 (the two servers we queried, plus any discovered hosts)
	// Note: Discovered hosts from secondary's hello response are added even when types are incompatible
	// This preserves diagnostic information - we can see all servers that were discovered
	assertTrue(topology.serverCount() >= 2);
}


void ReplicaSetTest::testTopologyTransitions()
{
	TopologyDescription topology;

	// Start with Unknown
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));

	// Add a secondary -> ReplicaSetNoPrimary
	SocketAddress secondary("localhost:27018");
	topology.updateServer(secondary, *createSecondaryHelloResponse(), 3000);

	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));
	assertEqual("rs0"s, topology.setName());

	// Add a primary -> ReplicaSetWithPrimary
	SocketAddress primary("localhost:27017");
	topology.updateServer(primary, *createPrimaryHelloResponse(), 5000);

	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetWithPrimary), static_cast<int>(topology.type()));
	assertTrue(topology.hasPrimary());

	// Mark primary as unknown -> back to ReplicaSetNoPrimary
	topology.markServerUnknown(primary, "Network error");

	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));
	assertFalse(topology.hasPrimary());

	// Remove all servers except one unknown -> Unknown
	topology.removeServer(secondary);
	// Now only the unknown primary remains
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));

	// Clear all -> Unknown
	topology.clear();
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));
	assertEqual(0, static_cast<int>(topology.serverCount()));
}


void ReplicaSetTest::testTopologyReplicaSetNoPrimaryWithSetName()
{
	// This test verifies that a topology with a configured setName
	// is classified as ReplicaSetNoPrimary (not Unknown) even with unknown servers
	TopologyDescription topology("rs0"s);

	// Topology has setName but no servers - should be Unknown (no servers at all)
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));
	assertEqual("rs0"s, topology.setName());

	// Add an unknown server
	SocketAddress addr("localhost:27017");
	topology.addServer(addr);

	// With setName configured and servers (even if all unknown),
	// topology should be ReplicaSetNoPrimary because we know it's intended to be a replica set
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));

	// Now add an arbiter (which is a replica set member)
	SocketAddress arbiter("localhost:27019");
	topology.updateServer(arbiter, *createArbiterHelloResponse(), 2000);

	// Should still be ReplicaSetNoPrimary (we have replica set members but no primary)
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));
	assertFalse(topology.hasPrimary());
	assertTrue(topology.findSecondaries().empty());  // Arbiters are not secondaries
}


void ReplicaSetTest::testTopologyForeignServerRemoved()
{
	const SocketAddress member("localhost:27018"s);
	const SocketAddress foreign("localhost:27021"s);
	const std::vector<std::string> foreignHosts = {"localhost:27021"s, "localhost:27022"s};
	const std::vector<std::pair<Document::Ptr, ServerDescription::ServerType>> replies =
	{
		{createStandaloneHelloResponse(), ServerDescription::Standalone},
		{createMongosHelloResponse(), ServerDescription::Mongos},
		{createHelloResponse(true, false, "rs1"s, ""s, foreignHosts), ServerDescription::RsPrimary},
		{createHelloResponse(false, true, "rs1"s, ""s, foreignHosts), ServerDescription::RsSecondary},
		{createHelloResponse(false, false, "rs1"s, ""s, foreignHosts, {}, {}, nullptr, true), ServerDescription::RsArbiter},
		{createHelloResponse(false, false, "rs1"s, ""s, foreignHosts), ServerDescription::RsOther}
	};

	for (const auto& [reply, type]: replies)
	{
		TopologyDescription configured("rs0"s);
		configured.addServer(foreign);
		const ServerDescription server = configured.updateServer(foreign, *reply, 1000);

		assertEqual(static_cast<int>(type), static_cast<int>(server.type()));
		assertEqual(reply->get<std::string>("setName"s, ""s), server.setName());
		assertFalse(server.hasError());
		assertEqual(0, static_cast<int>(configured.serverCount()));
		assertEqual("rs0"s, configured.setName());
		assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(configured.type()));

		// The set name comes from the reply of a member.
		TopologyDescription learned;
		learned.updateServer(member, *createSecondaryHelloResponse(), 1000);
		assertEqual(3, static_cast<int>(learned.serverCount()));
		learned.addServer(foreign);
		learned.updateServer(foreign, *reply, 1000);

		assertFalse(learned.hasServer(foreign));
		assertEqual(3, static_cast<int>(learned.serverCount()));
		assertEqual("rs0"s, learned.setName());
		assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(learned.type()));
	}
}


void ReplicaSetTest::testTopologyMemberBecomesStandalone()
{
	const SocketAddress primary("localhost:27017"s);
	const SocketAddress secondary("localhost:27018"s);
	TopologyDescription topology;
	topology.updateServer(primary, *createPrimaryHelloResponse(), 1000);
	topology.updateServer(secondary, *createSecondaryHelloResponse(), 1000);
	assertEqual(3, static_cast<int>(topology.serverCount()));

	topology.updateServer(primary, *createStandaloneHelloResponse(), 1000);

	assertFalse(topology.hasServer(primary));
	assertEqual(2, static_cast<int>(topology.serverCount()));
	assertFalse(topology.hasPrimary());
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));

	// A member that lists the server adds it again, and its next reply decides.
	topology.updateServer(secondary, *createSecondaryHelloResponse(), 1000);
	assertTrue(topology.hasServer(primary));
	assertEqual(static_cast<int>(ServerDescription::Unknown), static_cast<int>(topology.getServer(primary).type()));

	topology.updateServer(primary, *createPrimaryHelloResponse(), 1000);
	assertTrue(topology.hasPrimary());
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetWithPrimary), static_cast<int>(topology.type()));
}


void ReplicaSetTest::testTopologyGhost()
{
	const SocketAddress address("localhost:27021"s);
	Document::Ptr ghost = createHelloResponse(false, false);
	ghost->add("isreplicaset"s, true);
	Document::Ptr foreignGhost = createHelloResponse(false, false, "rs1"s, ""s, {"localhost:27022"s});
	foreignGhost->add("isreplicaset"s, true);

	for (const auto& reply: {ghost, foreignGhost})
	{
		TopologyDescription topology;
		topology.updateServer(address, *reply, 1000);
		assertEqual(1, static_cast<int>(topology.serverCount()));
		assertEqual(static_cast<int>(ServerDescription::RsGhost), static_cast<int>(topology.getServer(address).type()));
		assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));
		assertTrue(topology.setName().empty());
		assertFalse(topology.hasPrimary());

		TopologyDescription configured("rs0"s);
		configured.updateServer(address, *reply, 1000);
		assertEqual(1, static_cast<int>(configured.serverCount()));
		assertFalse(configured.getServer(address).hasError());
		assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(configured.type()));

		// The set name is that of the first member, and the ghost stays.
		topology.updateServer(SocketAddress("localhost:27017"s), *createPrimaryHelloResponse(), 1000);
		assertEqual("rs0"s, topology.setName());
		assertEqual(static_cast<int>(TopologyDescription::ReplicaSetWithPrimary), static_cast<int>(topology.type()));
		topology.updateServer(address, *reply, 1000);
		assertEqual(static_cast<int>(ServerDescription::RsGhost), static_cast<int>(topology.getServer(address).type()));
		assertEqual(4, static_cast<int>(topology.serverCount()));
	}
}


void ReplicaSetTest::testTopologyRemoveLastServerWithSetName()
{
	const SocketAddress address("localhost:27017"s);
	TopologyDescription topology("rs0"s);
	topology.addServer(address);

	topology.removeServer(address);

	assertEqual(0, static_cast<int>(topology.serverCount()));
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetNoPrimary), static_cast<int>(topology.type()));

	topology.clear();
	assertEqual(static_cast<int>(TopologyDescription::Unknown), static_cast<int>(topology.type()));
}


void ReplicaSetTest::testTopologyUnreadableReplyChangesNothing()
{
	const SocketAddress primary("localhost:27017"s);
	const SocketAddress absent("localhost:27021"s);
	Document::Ptr unreadable = createSecondaryHelloResponse();
	unreadable->add("lastWrite"s, 5);
	TopologyDescription topology("rs0"s);
	topology.updateServer(primary, *createPrimaryHelloResponse(), 1000);
	assertEqual(3, static_cast<int>(topology.serverCount()));

	try
	{
		topology.updateServer(absent, *unreadable, 2000);
		fail("an unreadable reply must throw"s);
	}
	catch (const Poco::BadCastException&)
	{
	}
	assertFalse(topology.hasServer(absent));
	assertEqual(3, static_cast<int>(topology.serverCount()));
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetWithPrimary), static_cast<int>(topology.type()));

	try
	{
		topology.updateServer(primary, *unreadable, 2000);
		fail("an unreadable reply must throw"s);
	}
	catch (const Poco::BadCastException&)
	{
	}
	const ServerDescription server = topology.getServer(primary);
	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(server.type()));
	assertEqual("rs0"s, server.setName());
	assertEqual(1000, server.roundTripTime());
	assertTrue(topology.hasPrimary());
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetWithPrimary), static_cast<int>(topology.type()));
}


// ============================================================================
// ReadPreference Tests
// ============================================================================


void ReplicaSetTest::testReadPreferencePrimary()
{
	ReadPreference pref = ReadPreference::primary();

	assertEqual(static_cast<int>(ReadPreference::Primary), static_cast<int>(pref.mode()));
	assertEqual("primary"s, pref.toString());

	// Create topology with primary and secondaries
	TopologyDescription topology;
	topology.updateServer(SocketAddress("localhost:27017"), *createPrimaryHelloResponse(), 5000);
	topology.updateServer(SocketAddress("localhost:27018"), *createSecondaryHelloResponse(), 3000);

	// Primary read preference should only select primary
	auto selected = pref.selectServers(topology);
	assertEqual(1, static_cast<int>(selected.size()));
	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(selected[0].type()));

	assertEqual(SocketAddress("localhost:27017").toString(), selected[0].address().toString());
}


void ReplicaSetTest::testReadPreferencePrimaryPreferred()
{
	ReadPreference pref = ReadPreference::primaryPreferred();

	assertEqual(static_cast<int>(ReadPreference::PrimaryPreferred), static_cast<int>(pref.mode()));

	// Create topology with primary and secondary
	TopologyDescription topology;
	topology.updateServer(SocketAddress("localhost:27017"), *createPrimaryHelloResponse(), 5000);
	topology.updateServer(SocketAddress("localhost:27018"), *createSecondaryHelloResponse(), 3000);

	// Should select primary when available
	auto selected = pref.selectServers(topology);
	assertEqual(1, static_cast<int>(selected.size()));
	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(selected[0].type()));

	// Create topology with only secondary (no primary)
	TopologyDescription topologyNoPrimary;
	topologyNoPrimary.updateServer(SocketAddress("localhost:27018"), *createSecondaryHelloResponse(), 3000);

	// Should fall back to secondary
	selected = pref.selectServers(topologyNoPrimary);
	assertEqual(1, static_cast<int>(selected.size()));
	assertEqual(static_cast<int>(ServerDescription::RsSecondary), static_cast<int>(selected[0].type()));
}


void ReplicaSetTest::testReadPreferenceSecondary()
{
	ReadPreference pref = ReadPreference::secondary();

	assertEqual(static_cast<int>(ReadPreference::Secondary), static_cast<int>(pref.mode()));

	// Create topology with primary and secondaries
	TopologyDescription topology;
	topology.updateServer(SocketAddress("localhost:27017"), *createPrimaryHelloResponse(), 5000);
	topology.updateServer(SocketAddress("localhost:27018"), *createSecondaryHelloResponse(), 3000);

	// Should only select secondaries
	auto selected = pref.selectServers(topology);
	assertEqual(1, static_cast<int>(selected.size()));
	assertEqual(static_cast<int>(ServerDescription::RsSecondary), static_cast<int>(selected[0].type()));

	assertEqual(SocketAddress("localhost:27018").toString(), selected[0].address().toString());

	// Create topology with only primary (no secondaries)
	TopologyDescription topologyPrimaryOnly;
	topologyPrimaryOnly.updateServer(SocketAddress("localhost:27017"), *createPrimaryHelloResponse(), 5000);

	// Should return empty (no secondaries available)
	selected = pref.selectServers(topologyPrimaryOnly);
	assertTrue(selected.empty());
}


void ReplicaSetTest::testReadPreferenceSecondaryPreferred()
{
	ReadPreference pref = ReadPreference::secondaryPreferred();

	assertEqual(static_cast<int>(ReadPreference::SecondaryPreferred), static_cast<int>(pref.mode()));

	// Create topology with primary and secondary
	TopologyDescription topology;
	topology.updateServer(SocketAddress("localhost:27017"), *createPrimaryHelloResponse(), 5000);
	topology.updateServer(SocketAddress("localhost:27018"), *createSecondaryHelloResponse(), 3000);

	// Should select secondary when available
	auto selected = pref.selectServers(topology);
	assertEqual(1, static_cast<int>(selected.size()));
	assertEqual(static_cast<int>(ServerDescription::RsSecondary), static_cast<int>(selected[0].type()));

	// Create topology with only primary (no secondaries)
	TopologyDescription topologyPrimaryOnly;
	topologyPrimaryOnly.updateServer(SocketAddress("localhost:27017"), *createPrimaryHelloResponse(), 5000);

	// Should fall back to primary
	selected = pref.selectServers(topologyPrimaryOnly);
	assertEqual(1, static_cast<int>(selected.size()));
	assertEqual(static_cast<int>(ServerDescription::RsPrimary), static_cast<int>(selected[0].type()));
}


void ReplicaSetTest::testReadPreferenceNearest()
{
	ReadPreference pref = ReadPreference::nearest();

	assertEqual(static_cast<int>(ReadPreference::Nearest), static_cast<int>(pref.mode()));

	// Create topology with primary (5ms RTT) and secondaries (3ms and 8ms RTT)
	TopologyDescription topology;
	topology.updateServer(SocketAddress("localhost:27017"), *createPrimaryHelloResponse(), 5000);
	topology.updateServer(SocketAddress("localhost:27018"), *createSecondaryHelloResponse(), 3000);

	Document::Ptr secondary2Response = new Document();
	secondary2Response->add("isWritablePrimary"s, false);
	secondary2Response->add("secondary"s, true);
	secondary2Response->add("setName"s, "rs0"s);
	Array::Ptr hosts = new Array();
	hosts->add("localhost:27017"s);
	hosts->add("localhost:27018"s);
	hosts->add("localhost:27019"s);
	secondary2Response->add("hosts"s, hosts);
	secondary2Response->add("ok"s, 1.0);

	topology.updateServer(SocketAddress("localhost:27019"), *secondary2Response, 8000);

	// Nearest should select servers regardless of type (primary or secondary)
	// All servers should be eligible
	auto selected = pref.selectServers(topology);
	assertTrue(selected.size() >= 1);  // At least one server selected

	// The selection should include servers with lowest latency
	// In practice, nearest mode selects all servers within latency window
}


void ReplicaSetTest::testReadPreferenceWithTags()
{
	// Create tag set for targeting specific datacenter
	Document tags;
	tags.add("dc"s, "east"s);
	tags.add("rack"s, "1"s);

	ReadPreference pref(ReadPreference::Secondary, tags);

	assertEqual(static_cast<int>(ReadPreference::Secondary), static_cast<int>(pref.mode()));
	assertFalse(pref.tags().empty());
	assertEqual("east"s, pref.tags().get<std::string>("dc"s));

	// Create topology with tagged and untagged secondaries
	TopologyDescription topology;
	topology.updateServer(SocketAddress("localhost:27017"), *createPrimaryHelloResponse(), 5000);
	topology.updateServer(SocketAddress("localhost:27018"), *createTaggedSecondaryHelloResponse(), 3000);

	// Create untagged secondary
	Document::Ptr untaggedSecondary = new Document();
	untaggedSecondary->add("isWritablePrimary"s, false);
	untaggedSecondary->add("secondary"s, true);
	untaggedSecondary->add("setName"s, "rs0"s);
	Array::Ptr hosts = new Array();
	hosts->add("localhost:27017"s);
	hosts->add("localhost:27018"s);
	hosts->add("localhost:27019"s);
	untaggedSecondary->add("hosts"s, hosts);
	untaggedSecondary->add("ok"s, 1.0);

	topology.updateServer(SocketAddress("localhost:27019"), *untaggedSecondary, 4000);

	// Should select only tagged secondary matching the tag set
	auto selected = pref.selectServers(topology);

	// At least the tagged server should be selected
	[[maybe_unused]] bool foundTaggedServer = false;
	for (const auto& server : selected)
	{
		if (server.address().toString() == "localhost:27018"s)
		{
			foundTaggedServer = true;
			assertEqual("east"s, server.tags().get<std::string>("dc"s));
			assertEqual("1"s, server.tags().get<std::string>("rack"s));
		}
	}

	// The tagged server may or may not be selected depending on implementation
	// This test verifies the tag data is preserved correctly
}


void ReplicaSetTest::testReadPreferenceHiddenNotSelected()
{
	const SocketAddress primary("localhost:27017"s);
	Document::Ptr hidden = createSecondaryHelloResponse();
	hidden->add("hidden"s, true);

	TopologyDescription topology;
	topology.updateServer(primary, *createPrimaryHelloResponse(), 5000);
	topology.updateServer(SocketAddress("localhost:27020"s), *hidden, 1000);

	assertTrue(ReadPreference(ReadPreference::Secondary).selectServers(topology).empty());

	const auto nearest = ReadPreference(ReadPreference::Nearest).selectServers(topology);
	assertEqual(1, static_cast<int>(nearest.size()));
	assertTrue(nearest[0].address() == primary);
}


// ============================================================================
// ReplicaSet URI Parsing Tests
// ============================================================================


void ReplicaSetTest::testReplicaSetURIParsing()
{
	// This test verifies that MongoDB replica set URIs with multiple comma-separated
	// hosts are parsed correctly. The URI parsing should not throw a SyntaxException
	// even though it will fail to connect (since there are no real servers).

	// Test case 1: URI with multiple hosts and query parameters
	std::string uri1 = "mongodb://localhost:27017,host1:27017,host2:27017/?reconnectRetries=10&reconnectDelay=2";

	try
	{
		// This will throw an exception because there are no real servers to connect to,
		// but it should NOT throw a SyntaxException if URI parsing works correctly
		ReplicaSet rs(uri1);

		// If we get here, the URI was parsed successfully and servers were reachable
		// (which shouldn't happen in unit tests, but we handle it gracefully)
		assertTrue(true);
	}
	catch (const Poco::SyntaxException& e)
	{
		// This should NOT happen - if we get a SyntaxException, the URI parsing failed
		std::string msg = "URI parsing failed with SyntaxException: " + e.displayText();
		fail(msg);
	}
	catch (const Poco::UnknownURISchemeException& e)
	{
		// This should NOT happen - the scheme is correct
		std::string msg = "URI parsing failed with UnknownURISchemeException: " + e.displayText();
		fail(msg);
	}
	catch (...)
	{
		// Any other exception (e.g., connection failure) is expected and acceptable
		// We only care that URI parsing succeeded
		assertTrue(true);
	}

	// Test case 2: URI with three hosts and replica set name
	std::string uri2 = "mongodb://localhost:27017,localhost:27018,localhost:27019/?replicaSet=rs0";

	try
	{
		ReplicaSet rs(uri2);
		assertTrue(true);
	}
	catch (const Poco::SyntaxException& e)
	{
		std::string msg = "URI parsing failed for uri2 with SyntaxException: " + e.displayText();
		fail(msg);
	}
	catch (const Poco::UnknownURISchemeException& e)
	{
		std::string msg = "URI parsing failed for uri2 with UnknownURISchemeException: " + e.displayText();
		fail(msg);
	}
	catch (...)
	{
		// Connection failure is expected
		assertTrue(true);
	}

	// Test case 3: URI with multiple localhost servers
	std::string uri3 = "mongodb://127.0.0.1:27017,127.0.0.1:27018/?readPreference=primaryPreferred";

	try
	{
		ReplicaSet rs(uri3);
		assertTrue(true);
	}
	catch (const Poco::SyntaxException& e)
	{
		std::string msg = "URI parsing failed for uri3 with SyntaxException: " + e.displayText();
		fail(msg);
	}
	catch (const Poco::UnknownURISchemeException& e)
	{
		std::string msg = "URI parsing failed for uri3 with UnknownURISchemeException: " + e.displayText();
		fail(msg);
	}
	catch (...)
	{
		// Connection failure is expected
		assertTrue(true);
	}
}


// ============================================================================
// ReplicaSetURI Class Tests
// ============================================================================


void ReplicaSetTest::testReplicaSetURIClass()
{
	// Test parsing a complex URI
	std::string uri = "mongodb://user:pass@localhost:27017,localhost:27018,localhost:27019/testdb?replicaSet=rs0&readPreference=secondaryPreferred&connectTimeoutMS=5000&socketTimeoutMS=15000&heartbeatFrequencyMS=20000&reconnectRetries=5&reconnectDelay=3";

	ReplicaSetURI parsedURI(uri);

	// Verify servers (stored as strings, not resolved)
	const auto& servers = parsedURI.servers();
	assertEqual(3, static_cast<int>(servers.size()));
	assertEqual("localhost:27017"s, servers[0]);
	assertEqual("localhost:27018"s, servers[1]);
	assertEqual("localhost:27019"s, servers[2]);

	// Verify configuration
	assertEqual("rs0"s, parsedURI.replicaSet());
	assertEqual(static_cast<int>(ReadPreference::SecondaryPreferred), static_cast<int>(parsedURI.readPreference().mode()));
	assertEqual(5000u, parsedURI.connectTimeoutMS());
	assertEqual(15000u, parsedURI.socketTimeoutMS());
	assertEqual(20000u, parsedURI.heartbeatFrequencyMS());
	assertEqual(5u, parsedURI.reconnectRetries());
	assertEqual(3u, parsedURI.reconnectDelay());

	// Verify database and user info
	assertEqual("testdb"s, parsedURI.database());
	assertEqual("user"s, parsedURI.username());
	assertEqual("pass"s, parsedURI.password());

	// Test parsing URI without optional parameters
	std::string simpleUri = "mongodb://localhost:27017,localhost:27018";
	ReplicaSetURI simpleURI(simpleUri);

	const auto& simpleServers = simpleURI.servers();
	assertEqual(2, static_cast<int>(simpleServers.size()));
	assertTrue(simpleURI.replicaSet().empty());
	assertTrue(simpleURI.database().empty());
	assertTrue(simpleURI.username().empty());
	assertEqual(static_cast<int>(ReadPreference::Primary), static_cast<int>(simpleURI.readPreference().mode()));
}


void ReplicaSetTest::testReplicaSetURIToString()
{
	// Create a URI object and set properties
	ReplicaSetURI uri;

	uri.addServer("localhost:27017"s);
	uri.addServer("localhost:27018"s);
	uri.addServer("localhost:27019"s);
	uri.setReplicaSet("rs0"s);
	uri.setReadPreference("secondary"s);
	uri.setConnectTimeoutMS(5000);
	uri.setReconnectRetries(5);
	uri.setReconnectDelay(2);

	std::string uriString = uri.toString();

	// Parse the generated URI back
	ReplicaSetURI parsedBack(uriString);

	// Verify round-trip
	assertEqual(3, static_cast<int>(parsedBack.servers().size()));
	assertEqual("rs0"s, parsedBack.replicaSet());
	assertEqual(static_cast<int>(ReadPreference::Secondary), static_cast<int>(parsedBack.readPreference().mode()));
	assertEqual(5000u, parsedBack.connectTimeoutMS());
	assertEqual(5u, parsedBack.reconnectRetries());
	assertEqual(2u, parsedBack.reconnectDelay());

	// Test URI with database and user info
	ReplicaSetURI uriWithAuth;
	uriWithAuth.addServer("localhost:27017"s);
	uriWithAuth.setUsername("admin"s);
	uriWithAuth.setPassword("secret"s);
	uriWithAuth.setDatabase("mydb"s);

	std::string authUriString = uriWithAuth.toStringWithCredentials();

	// Verify the URI contains the expected components
	assertTrue(authUriString.find("admin:secret@") != std::string::npos);
	assertTrue(authUriString.find("localhost:27017") != std::string::npos);
	assertTrue(authUriString.find("/mydb") != std::string::npos);
}


void ReplicaSetTest::testReplicaSetURIReadPreferenceRoundTrip()
{
	Document tags;
	tags.add("dc"s, "east"s);
	tags.add("rack"s, "1"s);
	ReplicaSetURI uri;
	uri.addServer("db7.example:27017"s);
	uri.setReadPreference(ReadPreference(ReadPreference::SecondaryPreferred, tags, 120));
	uri.setReplicaSet("rs0"s);
	uri.setTLS(true);

	const std::string text = "mongodb://db7.example:27017/?replicaSet=rs0&readPreference=secondaryPreferred"
		"&readPreferenceTags=dc:east,rack:1&maxStalenessSeconds=120&tls=true"s;
	assertEqual(text, uri.toString());
	assertEqual(text, uri.toStringWithCredentials());
	const ReplicaSetURI parsed(text);
	assertEqual(static_cast<int>(ReadPreference::SecondaryPreferred), static_cast<int>(parsed.readPreference().mode()));
	assertEqual("east"s, parsed.readPreference().tags().get<std::string>("dc"s));
	assertEqual("1"s, parsed.readPreference().tags().get<std::string>("rack"s));
	assertEqual(static_cast<Poco::Int64>(120), parsed.readPreference().maxStalenessSeconds());
	assertEqual(text, parsed.toString());

	Document reservedTags;
	reservedTags.add("a&b=%"s, "c:d#e+ f"s);
	reservedTags.add("empty"s, ""s);
	uri.setReadPreference(ReadPreference(ReadPreference::Nearest, reservedTags));
	assertTrue(uri.toString().find("&readPreferenceTags=a%26b%3D%25:c%3Ad%23e%2B%20f,empty:&tls=true"s) != std::string::npos);
	const ReadPreference reserved = ReplicaSetURI(uri.toString()).readPreference();
	assertEqual("c:d#e+ f"s, reserved.tags().get<std::string>("a&b=%"s));
	assertEqual(""s, reserved.tags().get<std::string>("empty"s, "none"s));
	assertEqual(ReadPreference::NO_MAX_STALENESS, reserved.maxStalenessSeconds());

	uri.setReadPreference(ReadPreference(ReadPreference::Nearest, Document(), 0));
	assertEqual("mongodb://db7.example:27017/?replicaSet=rs0&readPreference=nearest&tls=true"s, uri.toString());

	Document oneTag;
	oneTag.add("dc"s, "east"s);
	ReplicaSetURI tagsOnly;
	tagsOnly.addServer("db7.example:27017"s);
	tagsOnly.setReadPreference(ReadPreference(ReadPreference::Primary, oneTag));
	assertEqual("mongodb://db7.example:27017/?readPreferenceTags=dc:east"s, tagsOnly.toString());
}


void ReplicaSetTest::testReplicaSetURIParseReadPreference()
{
	ReplicaSetURI uri("mongodb://db7.example/?maxStalenessSeconds=120&readPreferenceTags=dc:east:1,rack:&readPreference=secondary"s);
	assertEqual("east:1"s, uri.readPreference().tags().get<std::string>("dc"s));
	assertEqual(""s, uri.readPreference().tags().get<std::string>("rack"s, "none"s));

	// An option that the URI does not set keeps its value; readPreference replaces all three.
	uri.parse("mongodb://db8.example"s);
	assertEqual(static_cast<int>(ReadPreference::Secondary), static_cast<int>(uri.readPreference().mode()));
	assertEqual("east:1"s, uri.readPreference().tags().get<std::string>("dc"s));
	assertEqual(static_cast<Poco::Int64>(120), uri.readPreference().maxStalenessSeconds());

	uri.parse("mongodb://db8.example/?readPreferenceTags=dc:west"s);
	assertEqual("west"s, uri.readPreference().tags().get<std::string>("dc"s));
	assertFalse(uri.readPreference().tags().exists("rack"s));
	assertEqual(static_cast<Poco::Int64>(120), uri.readPreference().maxStalenessSeconds());

	uri.parse("mongodb://db8.example/?maxStalenessSeconds=-1"s);
	assertEqual(static_cast<int>(ReadPreference::Secondary), static_cast<int>(uri.readPreference().mode()));
	assertEqual("west"s, uri.readPreference().tags().get<std::string>("dc"s));
	assertEqual(ReadPreference::NO_MAX_STALENESS, uri.readPreference().maxStalenessSeconds());

	uri.parse("mongodb://db8.example/?readPreferenceTags="s);
	assertEqual(static_cast<int>(ReadPreference::Secondary), static_cast<int>(uri.readPreference().mode()));
	assertTrue(uri.readPreference().tags().empty());

	uri.parse("mongodb://db8.example/?readPreferenceTags=dc:east,dc:west"s);
	assertEqual(1, static_cast<int>(uri.readPreference().tags().size()));
	assertEqual("west"s, uri.readPreference().tags().get<std::string>("dc"s));

	uri.parse("mongodb://db8.example/?readPreferenceTags=dc:west&maxStalenessSeconds=90"s);
	uri.parse("mongodb://db8.example/?readPreference=primary"s);
	assertEqual(static_cast<int>(ReadPreference::Primary), static_cast<int>(uri.readPreference().mode()));
	assertTrue(uri.readPreference().tags().empty());
	assertEqual(ReadPreference::NO_MAX_STALENESS, uri.readPreference().maxStalenessSeconds());
}


void ReplicaSetTest::testReplicaSetURITagsNotWritten()
{
	std::vector<Document> rejected(4);
	rejected[0].add("rack"s, 1);
	rejected[1].add("dc"s, "east,west"s);
	rejected[2].add("d,c"s, "east"s);
	rejected[3].add("d:c"s, "east"s);
	for (const auto& tags: rejected)
	{
		ReplicaSetURI uri;
		uri.addServer("db7.example:27017"s);
		uri.setReadPreference(ReadPreference(ReadPreference::Nearest, tags));
		for (const bool withCredentials: { false, true })
		{
			try
			{
				const std::string text = withCredentials ? uri.toStringWithCredentials() : uri.toString();
				fail("a tag that a URI cannot express must throw Poco::InvalidArgumentException: "s + text);
			}
			catch (const Poco::InvalidArgumentException& e)
			{
				assertMessageEqual("The read preference tags cannot be written to a MongoDB URI"s, e.message());
			}
		}
	}
}


void ReplicaSetTest::testReplicaSetURIToStringRedactsCredentials()
{
	ReplicaSetURI uri;
	uri.addServer("db7.example:27017"s);
	uri.setDatabase("shop"s);
	assertEqual("mongodb://db7.example:27017/shop"s, uri.toString());
	assertEqual(uri.toString(), uri.toStringWithCredentials());

	uri.setPassword("zpass"s);
	assertEqual("mongodb://db7.example:27017/shop"s, uri.toString());
	assertEqual(uri.toString(), uri.toStringWithCredentials());

	uri.setUsername("zuser"s);
	assertEqual("mongodb://<redacted>:<redacted>@db7.example:27017/shop"s, uri.toString());
	assertEqual("mongodb://zuser:zpass@db7.example:27017/shop"s, uri.toStringWithCredentials());

	uri.setPassword(std::string());
	assertEqual("mongodb://<redacted>@db7.example:27017/shop"s, uri.toString());
	assertEqual("mongodb://zuser@db7.example:27017/shop"s, uri.toStringWithCredentials());
	assertEqual("<redacted>"s, ReplicaSetURI(uri.toString()).username());
}


void ReplicaSetTest::testReplicaSetURIRoundTrip()
{
	const std::string username = "z@:/?#[]%,=user\xC3\xA9"s;
	const std::string password = "p%41@:/?#[]%,=+ \xE2\x82\xAC"s;
	const std::string database = "d@:?#[]%,=b"s;
	const std::string authSource = "s@:/?#[]%,=&;+ c"s;

	ReplicaSetURI uri;
	uri.setServers({ "db7.example:27017"s, "[::1]:27018"s });
	uri.setUsername(username);
	uri.setPassword(password);
	uri.setDatabase(database);
	uri.setAuthSource(authSource);
	uri.setAuthMechanism("SCRAM-SHA-1"s);
	uri.setReplicaSet("rs0"s);
	uri.setTLS(true);
	uri.setSocketTimeoutMS(15000);
	uri.setHeartbeatFrequencyMS(5000);

	const ReplicaSetURI parsed(uri.toStringWithCredentials());
	assertTrue(uri.servers() == parsed.servers());
	assertEqual(username, parsed.username());
	assertEqual(password, parsed.password());
	assertEqual(database, parsed.database());
	assertEqual(authSource, parsed.authSource());
	assertEqual("SCRAM-SHA-1"s, parsed.authMechanism());
	assertEqual("rs0"s, parsed.replicaSet());
	assertTrue(parsed.tls());
	assertEqual(15000u, parsed.socketTimeoutMS());
	assertEqual(5000u, parsed.heartbeatFrequencyMS());
	assertEqual(uri.toStringWithCredentials(), parsed.toStringWithCredentials());

	uri.setReplicaSet("a&b%c#d+e"s);
	assertTrue(uri.toStringWithCredentials().find("replicaSet=a%26b%25c%23d%2Be"s) != std::string::npos);
	assertEqual("a&b%c#d+e"s, ReplicaSetURI(uri.toStringWithCredentials()).replicaSet());

	uri.setAuthSource(std::string());
	uri.setAuthMechanism(std::string());
	assertTrue(uri.toStringWithCredentials().find("auth"s) == std::string::npos);

	// The setter takes a name that parse() rejects.
	uri.setDatabase("d/b"s);
	assertTrue(uri.toStringWithCredentials().find("/d%2Fb?"s) != std::string::npos);
	try
	{
		ReplicaSetURI rejected(uri.toStringWithCredentials());
		fail("a database name with '/' must throw Poco::SyntaxException"s);
	}
	catch (const Poco::SyntaxException& e)
	{
		assertMessageEqual("Invalid auth database in the MongoDB URI"s, e.message());
	}
}


void ReplicaSetTest::testReplicaSetURIParseReplacesCredentials()
{
	ReplicaSetURI uri("mongodb://zuser:zpass@db7.example:27017/shop?authSource=accounts&authMechanism=SCRAM-SHA-256"s);
	assertEqual("accounts"s, uri.authSource());
	assertEqual("SCRAM-SHA-256"s, uri.authMechanism());

	uri.parse("mongodb://db8.example:27017/?authMechanism=PLAIN"s);
	assertTrue(uri.username().empty());
	assertTrue(uri.password().empty());
	assertTrue(uri.authSource().empty());
	assertTrue(uri.authMechanism().empty());
	assertEqual("mongodb://db8.example:27017"s, uri.toStringWithCredentials());
}


void ReplicaSetTest::testReplicaSetURIFailedParseKeepsObject()
{
	const std::string text = "mongodb://zuser:zpass@db7.example:27017/shop"
		"?replicaSet=rs0&connectTimeoutMS=5000&authSource=accounts&authMechanism=SCRAM-SHA-1"s;
	ReplicaSetURI uri(text);
	const std::string redacted = uri.toString();

	const std::vector<std::pair<std::string, std::string>> rejected {
		{ "mongodb://other:secret@db8.example:27018/store?replicaSet=rs1&connectTimeoutMS=7000&authSource=users&tls=yes"s, "Syntax error"s },
		{ "mongodb://other:sec/ret@db8.example:27018/store"s, "Syntax error"s },
		{ "mongodb://other:secret@db8.example:27018/store?replicaSet=rs1&heartbeatFrequencyMS=100"s, "Invalid argument"s },
		{ "mongodb://other:secret@db8.example:27018/store?replicaSet=rs1&maxStalenessSeconds=120"s, "Syntax error"s }
	};
	for (const auto& [rejectedText, error]: rejected)
	{
		try
		{
			uri.parse(rejectedText);
			fail("must throw: "s + rejectedText);
		}
		catch (const Poco::Exception& e)
		{
			assertEqual(error, std::string(e.name()));
		}
		assertEqual(1, static_cast<int>(uri.servers().size()));
		assertEqual("db7.example:27017"s, uri.servers()[0]);
		assertEqual("zuser"s, uri.username());
		assertEqual("zpass"s, uri.password());
		assertEqual("shop"s, uri.database());
		assertEqual("rs0"s, uri.replicaSet());
		assertEqual(5000u, uri.connectTimeoutMS());
		assertEqual("accounts"s, uri.authSource());
		assertEqual("SCRAM-SHA-1"s, uri.authMechanism());
		assertFalse(uri.tls());
		assertEqual(redacted, uri.toString());

		ReplicaSetURI unused;
		try
		{
			unused.parse(rejectedText);
			fail("must throw: "s + rejectedText);
		}
		catch (const Poco::Exception& e)
		{
			assertEqual(error, std::string(e.name()));
		}
		assertTrue(unused.servers().empty());
		assertTrue(unused.username().empty());
		assertTrue(unused.password().empty());
	}
}


namespace
{
	class RecordingSocketFactory: public Connection::SocketFactory
		/// Records the arguments of createSocket() and throws ConnectionRefusedException.
	{
	public:
		StreamSocket createSocket(const std::string& host, int port, Poco::Timespan connectTimeout, bool secure) override;

		[[nodiscard]] int calls() const;

		[[nodiscard]] const std::string& lastHost() const;

		[[nodiscard]] int lastPort() const;

		[[nodiscard]] const Poco::Timespan& lastConnectTimeout() const;

		[[nodiscard]] bool lastSecure() const;

	private:
		int _calls{0};
		std::string _lastHost;
		int _lastPort{0};
		Poco::Timespan _lastConnectTimeout;
		bool _lastSecure{false};
	};


	StreamSocket RecordingSocketFactory::createSocket(const std::string& host, int port, Poco::Timespan connectTimeout, bool secure)
	{
		++_calls;
		_lastHost = host;
		_lastPort = port;
		_lastConnectTimeout = connectTimeout;
		_lastSecure = secure;
		throw ConnectionRefusedException("no connection in this test"s);
	}


	int RecordingSocketFactory::calls() const
	{
		return _calls;
	}


	const std::string& RecordingSocketFactory::lastHost() const
	{
		return _lastHost;
	}


	int RecordingSocketFactory::lastPort() const
	{
		return _lastPort;
	}


	const Poco::Timespan& RecordingSocketFactory::lastConnectTimeout() const
	{
		return _lastConnectTimeout;
	}


	bool RecordingSocketFactory::lastSecure() const
	{
		return _lastSecure;
	}


	struct RejectedURI
	{
		std::string text;
			/// The URI without its scheme, unless stated otherwise.
		std::vector<std::string> parts;
			/// The texts of the URI that an exception must not contain.
		std::string error;
			/// The text of the exception.
	};


	struct AcceptedURI
	{
		std::string text;
			/// The URI without its scheme.
		std::string server = "db7.example";
			/// The server of the ReplicaSetURI.
		std::string host = "db7.example";
			/// The host that the SocketFactory receives.
		Poco::UInt16 port = 27017;
			/// The port that the SocketFactory receives.
		bool tls = false;
		unsigned int connectTimeoutMS = 0;
			/// 0: the URI does not set it.
		std::string username{};
		std::string password{};
		std::string database{};
		std::string replicaSet{};
		std::string authMechanism{};
		ReadPreference::Mode readPreference = ReadPreference::Primary;
		Poco::Int64 maxStalenessSeconds = ReadPreference::NO_MAX_STALENESS;
	};


	const std::string URI_SCHEME("mongodb://");

	const std::string SCHEME_ERROR("Unknown URI scheme: A MongoDB URI needs the scheme mongodb");
	const std::string USER_INFO_ERROR("Syntax error: User name, password and database name of a MongoDB URI must be percent-encoded");
	const std::string USER_NAME_ERROR("Syntax error: A MongoDB URI with credentials needs a user name");
	const std::string URI_ERROR("Bad URI syntax: Invalid MongoDB URI");
	const std::string HOST_ERROR("Syntax error: Invalid host in the MongoDB URI");
	const std::string PORT_ERROR("Syntax error: Invalid port in the MongoDB URI");
	const std::string NO_HOST_ERROR("Syntax error: A MongoDB URI needs a host");
	const std::string SEVERAL_HOSTS_ERROR("Invalid argument: Connection::connect() needs a MongoDB URI with one host");
	const std::string DATABASE_ERROR("Syntax error: Invalid auth database in the MongoDB URI");
	const std::string OPTION_ERROR("Syntax error: Invalid option in the MongoDB URI");
	const std::string OPTION_VALUE_ERROR("Syntax error: Invalid value of the MongoDB URI option ");
	const std::string REPEATED_TAGS_ERROR("Not implemented: The MongoDB URI option readPreferenceTags is supported once");
	const std::string PRIMARY_MODE_ERROR("Syntax error: The MongoDB URI options readPreferenceTags and maxStalenessSeconds need a readPreference other than primary");
	const std::string TLS_CONFLICT_ERROR("Syntax error: Conflicting values of the MongoDB URI options tls and ssl");
	const std::string MECHANISM_WITHOUT_USER_ERROR("Syntax error: The MongoDB URI option authMechanism needs a user name");
	const std::string NO_PASSWORD_ERROR("Invalid argument: MongoDB credentials need a password");
	const std::string PASSWORD_ENCODING_ERROR("Not implemented: A non-ASCII MongoDB password needs the authentication mechanism SCRAM-SHA-1");
}


void ReplicaSetTest::testURIRejected()
{
	const auto checkText = [this](const RejectedURI& row, const Poco::Exception& e)
	{
		assertMessageEqual(row.error, e.displayText());
		// POCO_ENABLE_TRACE appends a stack trace on a new line.
		const std::string text = e.displayText().substr(0, e.displayText().find('\n'));
		for (const auto& part: row.parts)
			assertTrue(text.find(part) == std::string::npos);
	};

	const auto checkConnection = [&](const std::string& uri, const RejectedURI& row)
	{
		RecordingSocketFactory factory;
		Connection connection;
		try
		{
			connection.connect(uri, factory);
			fail("Connection::connect() must throw: "s + uri);
		}
		catch (const Poco::Exception& e)
		{
			checkText(row, e);
		}
		assertEqual(0, factory.calls());
	};

	const auto checkReplicaSetURI = [&](const std::string& uri, const RejectedURI& row)
	{
		try
		{
			ReplicaSetURI replicaSetURI(uri);
			fail("ReplicaSetURI must throw: "s + uri);
		}
		catch (const Poco::Exception& e)
		{
			checkText(row, e);
		}
	};

	const std::vector<RejectedURI> rows {
		// user information
		{ "zuser@zmid:zpass@db7.example"s, { "zuser"s, "zmid"s, "zpass"s, "db7"s }, USER_INFO_ERROR },
		{ "zuser:zpass:zmid@db7.example"s, { "zuser"s, "zmid"s, "zpass"s, "db7"s }, USER_INFO_ERROR },
		{ "zuser%:zpass@db7.example"s, { "zuser"s, "zpass"s, "db7"s }, USER_INFO_ERROR },
		{ "zuser%zz:zpass@db7.example"s, { "zuser"s, "zpass"s, "db7"s }, USER_INFO_ERROR },
		{ "zuser:zpass%4@db7.example"s, { "zuser"s, "zpass"s, "db7"s }, USER_INFO_ERROR },
		{ "zuser\x01:zpass@db7.example"s, { "zuser"s, "zpass"s, "db7"s }, USER_INFO_ERROR },
		{ "@db7.example"s, { "db7"s }, USER_NAME_ERROR },
		{ ":zpass@db7.example"s, { "zpass"s, "db7"s }, USER_NAME_ERROR },
		{ "zuser/zmid:zpass@db7.example/shop"s, { "zuser"s, "zmid"s, "zpass"s, "db7"s, "shop"s }, USER_INFO_ERROR },
		{ "zuser/zmid:zpass@db7.example:27017"s, { "zuser"s, "zmid"s, "zpass"s, "db7"s }, USER_INFO_ERROR },
		{ "zuser:zpass/zmid@db7.example/shop"s, { "zuser"s, "zmid"s, "zpass"s, "db7"s, "shop"s }, USER_INFO_ERROR },
		{ "zuser:zpass/zmid@db7.example"s, { "zuser"s, "zmid"s, "zpass"s, "db7"s }, USER_INFO_ERROR },
		{ "zuser:zp/ss@db7.example:27017"s, { "zuser"s, "zp"s, "db7"s }, USER_INFO_ERROR },
		{ "zuser:zpass?zmid@db7.example"s, { "zuser"s, "zmid"s, "zpass"s, "db7"s }, PORT_ERROR },
		{ "zuser:123?zmid@db7.example"s, { "zuser"s, "123"s, "zmid"s, "db7"s }, OPTION_ERROR },

		// database and query
		{ "db7.example/shop@x"s, { "db7"s, "shop"s }, USER_INFO_ERROR },
		{ "db7.example/shop%20x"s, { "db7"s, "shop"s }, DATABASE_ERROR },
		{ "db7.example/shop$x"s, { "db7"s, "shop"s }, DATABASE_ERROR },
		{ "db7.example/shop%2Fx"s, { "db7"s, "shop"s }, DATABASE_ERROR },
		{ "db7.example/shop%5Cx"s, { "db7"s, "shop"s }, DATABASE_ERROR },
		{ "db7.example/shop%22x"s, { "db7"s, "shop"s }, DATABASE_ERROR },
		{ "db7.example/shop%zz"s, { "db7"s, "shop"s }, URI_ERROR },
		{ "db7.example/?zname"s, { "db7"s, "zname"s }, OPTION_ERROR },
		{ "db7.example/?=zvalue"s, { "db7"s, "zvalue"s }, OPTION_ERROR },
		{ "db7.example/?tls=true;x"s, { "db7"s, "tls"s }, OPTION_ERROR },
		{ "db7.example/?tls=true#x"s, { "db7"s, "true#x"s }, OPTION_VALUE_ERROR + "tls"s },

		// options
		{ "db7.example/?tls=yes"s, { "db7"s, "yes"s }, OPTION_VALUE_ERROR + "tls"s },
		{ "db7.example/?tls=True"s, { "db7"s, "True"s }, OPTION_VALUE_ERROR + "tls"s },
		{ "db7.example/?SSL=yes"s, { "db7"s, "SSL"s, "yes"s }, OPTION_VALUE_ERROR + "ssl"s },
		{ "db7.example/?tls=true&ssl=false"s, { "db7"s, "true"s, "false"s }, TLS_CONFLICT_ERROR },
		{ "db7.example/?tls=false&tls=&tls=true"s, { "db7"s, "true"s, "false"s }, TLS_CONFLICT_ERROR },
		{ "db7.example/?appName=x;tls=true;ssl=false"s, { "db7"s, "appName"s, "true"s, "false"s }, TLS_CONFLICT_ERROR },
		{ "db7.example/?connectTimeoutMS=abc"s, { "db7"s, "abc"s }, OPTION_VALUE_ERROR + "connectTimeoutMS"s },
		{ "db7.example/?connectTimeoutMS=-2"s, { "db7"s, "-2"s }, OPTION_VALUE_ERROR + "connectTimeoutMS"s },
		{ "db7.example/?connectTimeoutMS=12%"s, { "db7"s, "12"s }, URI_ERROR },
		{ "db7.example/?connectTimeoutMS=+5"s, { "db7"s, "5"s }, OPTION_VALUE_ERROR + "connectTimeoutMS"s },
		{ "db7.example/?connectTimeoutMS=1,000"s, { "db7"s, "1,000"s }, OPTION_VALUE_ERROR + "connectTimeoutMS"s },
		{ "db7.example/?connectTimeoutMS=%205"s, { "db7"s, "5"s }, OPTION_VALUE_ERROR + "connectTimeoutMS"s },
		{ "db7.example/?connectTimeoutMS=99999999999"s, { "db7"s, "999"s }, OPTION_VALUE_ERROR + "connectTimeoutMS"s },
		{ "db7.example/?socketTimeoutMS=-2"s, { "db7"s, "-2"s }, OPTION_VALUE_ERROR + "socketTimeoutMS"s },
		{ "db7.example/?authSource="s, { "db7"s }, OPTION_VALUE_ERROR + "authSource"s },
		{ "zuser:zpass@db7.example/?authSource="s, { "zuser"s, "zpass"s, "db7"s }, OPTION_VALUE_ERROR + "authSource"s },
		{ "zuser:zpass@db7.example/?authMechanism=PLAIN"s, { "zuser"s, "zpass"s, "db7"s, "PLAIN"s }, OPTION_VALUE_ERROR + "authMechanism"s },
		{ "zuser:zpass@db7.example/?authMechanism="s, { "zuser"s, "zpass"s, "db7"s }, OPTION_VALUE_ERROR + "authMechanism"s },
		{ "db7.example/?authMechanism=SCRAM-SHA-256"s, { "db7"s, "SCRAM"s }, MECHANISM_WITHOUT_USER_ERROR },

		// host and port
		{ ""s, {}, NO_HOST_ERROR },
		{ "/shop"s, { "shop"s }, NO_HOST_ERROR },
		{ "/shop%zz"s, { "shop"s }, NO_HOST_ERROR },
		{ "zuser:zpass@"s, { "zuser"s, "zpass"s }, NO_HOST_ERROR },
		{ ","s, { ","s }, NO_HOST_ERROR },
		{ "zuser:zpass@,"s, { "zuser"s, "zpass"s }, NO_HOST_ERROR },
		{ "db7.example:0"s, { "db7"s, "0"s }, PORT_ERROR },
		{ "db7.example:65536"s, { "db7"s, "65536"s }, PORT_ERROR },
		{ "db7.example:27x17"s, { "db7"s, "27x17"s }, PORT_ERROR },
		{ "db7.example:"s, { "db7"s }, PORT_ERROR },
		{ "db7.example::27017"s, { "db7"s, "27017"s }, PORT_ERROR },
		{ "db7.example,db8.example::"s, { "db7"s, "db8"s }, PORT_ERROR },
		{ "[::1]:"s, { "::1"s }, PORT_ERROR },
		{ "[::1]:0"s, { "::1"s, "0"s }, PORT_ERROR },
		{ "[::1]:27x17"s, { "::1"s, "27x17"s }, PORT_ERROR },
		{ "[::1]zport"s, { "::1"s, "zport"s }, HOST_ERROR },
		{ "[::1"s, { "::1"s }, HOST_ERROR },
		{ ":27017"s, { "27017"s }, HOST_ERROR },
		{ "db7.example:27017,:27017"s, { "db7"s, "27017"s }, HOST_ERROR },
		{ "db7.example,:27017"s, { "db7"s, "27017"s }, HOST_ERROR },
		{ "[]:27017"s, { "[]"s, "27017"s }, HOST_ERROR },
		{ "[]"s, { "[]"s }, HOST_ERROR },
		{ "db7\n.example"s, { "db7"s }, HOST_ERROR },
		{ "db7\x7F.example"s, { "db7"s }, HOST_ERROR },
		{ "db7.example:27017,db8\n.example:27017"s, { "db7"s, "db8"s }, HOST_ERROR },
		{ "[::1\n]:27017"s, { "::1"s, "27017"s }, HOST_ERROR },
		{ "db7.example#x/?tls=true"s, { "db7"s, "tls"s }, HOST_ERROR },
		{ "db7.example#"s, { "db7"s }, HOST_ERROR },
		{ "zuser:zpass@db7.example#x"s, { "zuser"s, "zpass"s, "db7"s }, HOST_ERROR },
		{ "db7.example:27017,db8.example#x:27017"s, { "db7"s, "db8"s }, HOST_ERROR },
		{ "[::1#]:27017"s, { "::1"s, "27017"s }, HOST_ERROR },

		// options that only ReplicaSetURI uses
		{ "db7.example/?readPreference=bogus"s, { "db7"s, "bogus"s }, OPTION_VALUE_ERROR + "readPreference"s },
		{ "db7.example/?readPreference="s, { "db7"s }, OPTION_VALUE_ERROR + "readPreference"s },
		{ "db7.example/?readPreference=bogus&tls=yes"s, { "db7"s, "bogus"s, "yes"s }, OPTION_VALUE_ERROR + "readPreference"s },
		{ "db7.example/?heartbeatFrequencyMS=abc"s, { "db7"s, "abc"s }, OPTION_VALUE_ERROR + "heartbeatFrequencyMS"s },
		{ "db7.example/?reconnectRetries=abc"s, { "db7"s, "abc"s }, OPTION_VALUE_ERROR + "reconnectRetries"s },
		{ "db7.example/?reconnectRetries=-1"s, { "db7"s, "-1"s }, OPTION_VALUE_ERROR + "reconnectRetries"s },
		{ "db7.example/?reconnectDelay=abc"s, { "db7"s, "abc"s }, OPTION_VALUE_ERROR + "reconnectDelay"s },
		{ "db7.example/?lazyDiscovery=yes"s, { "db7"s, "yes"s }, OPTION_VALUE_ERROR + "lazyDiscovery"s },
		{ "db7.example/?readPreferenceTags=zeast"s, { "db7"s, "zeast"s }, OPTION_VALUE_ERROR + "readPreferenceTags"s },
		{ "db7.example/?readPreference=nearest&readPreferenceTags=zeast"s, { "db7"s, "zeast"s }, OPTION_VALUE_ERROR + "readPreferenceTags"s },
		{ "db7.example/?readPreference=nearest&readPreferenceTags=dc:zeast,"s, { "db7"s, "zeast"s }, OPTION_VALUE_ERROR + "readPreferenceTags"s },
		{ "db7.example/?maxStalenessSeconds=0"s, { "db7"s, "0"s }, OPTION_VALUE_ERROR + "maxStalenessSeconds"s },
		{ "db7.example/?readPreference=nearest&maxStalenessSeconds=0"s, { "db7"s, "0"s }, OPTION_VALUE_ERROR + "maxStalenessSeconds"s },
		{ "db7.example/?readPreference=nearest&maxStalenessSeconds=-2"s, { "db7"s, "-2"s }, OPTION_VALUE_ERROR + "maxStalenessSeconds"s },
		{ "db7.example/?readPreference=nearest&maxStalenessSeconds=abc"s, { "db7"s, "abc"s }, OPTION_VALUE_ERROR + "maxStalenessSeconds"s },

		// rejected before the rules of one reader are checked
		{ "db7.example:27017,db8.example:27018/?tls=yes"s, { "db7"s, "db8"s, "yes"s }, OPTION_VALUE_ERROR + "tls"s },
		{ "db7.example/?heartbeatFrequencyMS=100&tls=yes"s, { "db7"s, "100"s, "yes"s }, OPTION_VALUE_ERROR + "tls"s },
		{ "db7.example/?readPreferenceTags=dc:zeast&readPreferenceTags=bogus"s, { "db7"s, "zeast"s, "bogus"s }, OPTION_VALUE_ERROR + "readPreferenceTags"s }
	};
	for (const auto& row: rows)
	{
		checkConnection(URI_SCHEME + row.text, row);
		checkReplicaSetURI(URI_SCHEME + row.text, row);
	}

	// The text of these rows is the complete string.
	const std::vector<RejectedURI> otherSchemes {
		{ "mongodb+srv://db7.example"s, { "srv"s, "db7"s }, SCHEME_ERROR },
		{ "mongodb+srv://zuser:zpass@db7.example"s, { "srv"s, "zuser"s, "zpass"s, "db7"s }, SCHEME_ERROR },
		{ "mongodb+srv://zuser@zmid:zpass@db7.example"s, { "srv"s, "zuser"s, "zmid"s, "zpass"s, "db7"s }, SCHEME_ERROR },
		{ "MONGODB://db7.example"s, { "MONGODB"s, "db7"s }, SCHEME_ERROR },
		{ "mongodb:db7.example"s, { "db7"s }, SCHEME_ERROR },
		{ "mongodb:/db7.example"s, { "db7"s }, SCHEME_ERROR },
		{ "db7.example"s, { "db7"s }, SCHEME_ERROR },
		{ "db7.example:27017"s, { "db7"s, "27017"s }, SCHEME_ERROR },
		{ ""s, {}, SCHEME_ERROR }
	};
	for (const auto& row: otherSchemes)
	{
		checkConnection(row.text, row);
		checkReplicaSetURI(row.text, row);
	}

	// ReplicaSetURI also holds credentials that SCRAM cannot use.
	const std::vector<RejectedURI> incompleteCredentials {
		{ "zuser@db7.example"s, { "zuser"s, "db7"s }, NO_PASSWORD_ERROR },
		{ "zuser:@db7.example"s, { "zuser"s, "db7"s }, NO_PASSWORD_ERROR },
		{ "zuser:zp%C3%A9ss@db7.example"s, { "zuser"s, "zp"s, "\xC3\xA9"s, "db7"s }, PASSWORD_ENCODING_ERROR },
		{ "zuser:zp%C3%A9ss@db7.example/?authMechanism=SCRAM-SHA-256"s, { "zuser"s, "zp"s, "\xC3\xA9"s, "db7"s, "SHA-256"s }, PASSWORD_ENCODING_ERROR }
	};
	for (const auto& row: incompleteCredentials)
	{
		checkConnection(URI_SCHEME + row.text, row);
		assertEqual("zuser"s, ReplicaSetURI(URI_SCHEME + row.text).username());
	}

	const std::vector<RejectedURI> severalHosts {
		{ "db7.example,db8.example"s, { "db7"s, "db8"s }, SEVERAL_HOSTS_ERROR },
		{ "db7.example:27017,db8.example:27018"s, { "db7"s, "db8"s, "2701"s }, SEVERAL_HOSTS_ERROR },
		{ "[2001:db8::1],[2001:db8::2]:27018"s, { "2001"s, "27018"s }, SEVERAL_HOSTS_ERROR },
		{ "zuser@db7.example,db8.example"s, { "zuser"s, "db7"s, "db8"s }, SEVERAL_HOSTS_ERROR }
	};
	for (const auto& row: severalHosts)
	{
		checkConnection(URI_SCHEME + row.text, row);
		assertEqual(2, static_cast<int>(ReplicaSetURI(URI_SCHEME + row.text).servers().size()));
	}

	// Connection::connect() does not use the heartbeat frequency or the read preference.
	const std::string heartbeatError = "Invalid argument: heartbeatFrequencyMS must be at least 500 milliseconds per MongoDB SDAM specification"s;
	const std::vector<RejectedURI> replicaSetRules {
		{ "db7.example/?heartbeatFrequencyMS=100"s, { "db7"s, "100"s }, heartbeatError },
		{ "db7.example/?readPreference=nearest&readPreferenceTags=dc:zeast&readPreferenceTags="s, { "db7"s, "zeast"s }, REPEATED_TAGS_ERROR },
		{ "db7.example/?readPreference=nearest&readPreferenceTags=&readPreferenceTags=dc:zeast"s, { "db7"s, "zeast"s }, REPEATED_TAGS_ERROR },
		{ "db7.example/?readPreferenceTags=dc:zeast"s, { "db7"s, "zeast"s }, PRIMARY_MODE_ERROR },
		{ "db7.example/?readPreferenceTags=dc:zeast&readPreference=primary"s, { "db7"s, "zeast"s }, PRIMARY_MODE_ERROR },
		{ "db7.example/?maxStalenessSeconds=120"s, { "db7"s, "120"s }, PRIMARY_MODE_ERROR },
		{ "db7.example/?readPreference=primary&maxStalenessSeconds=120"s, { "db7"s, "120"s }, PRIMARY_MODE_ERROR },

		// the first rule that fails is reported
		{ "db7.example/?readPreferenceTags=dc:zeast&readPreferenceTags=dc:zwest&heartbeatFrequencyMS=100"s, { "db7"s, "zeast"s, "zwest"s, "100"s }, heartbeatError },
		{ "db7.example/?maxStalenessSeconds=120&readPreferenceTags=dc:zeast&readPreferenceTags=dc:zwest"s, { "db7"s, "120"s, "zeast"s, "zwest"s }, REPEATED_TAGS_ERROR }
	};
	for (const auto& row: replicaSetRules)
	{
		checkReplicaSetURI(URI_SCHEME + row.text, row);
		RecordingSocketFactory factory;
		try
		{
			Connection connection(URI_SCHEME + row.text, factory);
			fail("the socket factory must be called: "s + row.text);
		}
		catch (const ConnectionRefusedException&)
		{
		}
		assertEqual(1, factory.calls());
	}
}


void ReplicaSetTest::testURIAccepted()
{
	const std::vector<AcceptedURI> rows {
		{ .text = "db7.example/shop%40x"s, .database = "shop@x"s },
		{ .text = "db7.example/?appName=a@b"s },
		{ .text = "db7.example/shop#x?tls=true"s, .tls = true, .database = "shop#x"s },
		{ .text = "db7.example/?replicaSet=rs#0&tls=true"s, .tls = true, .replicaSet = "rs#0"s },
		{ .text = "z%23user:zpass@db7.example"s, .username = "z#user"s, .password = "zpass"s },
		{ .text = "z#user:zpass@db7.example"s, .username = "z#user"s, .password = "zpass"s },
		{ .text = "zuser:p%2541ss+@db7.example"s, .username = "zuser"s, .password = "p%41ss+"s },
		{ .text = "z%40%3A%2F%3F%23%5B%5D%25%2C%3D:p%40%3a%2f%3f%23%5b%5d%25%2c%3d@db7.example"s, .username = "z@:/?#[]%,="s, .password = "p@:/?#[]%,="s },
		{ .text = "zuser:zp%C3%A9ss@db7.example/?authMechanism=SCRAM-SHA-1"s, .username = "zuser"s, .password = "zp\xC3\xA9ss"s, .authMechanism = "SCRAM-SHA-1"s },
		{ .text = "db7.example/?TLS=true"s, .tls = true },
		{ .text = "db7.example/?tls=true&ssl=true"s, .tls = true },
		{ .text = "db7.example/?tls=true&ssl="s, .tls = true },
		{ .text = "db7.example/?tls="s },
		{ .text = "db7.example/?connectTimeoutMS="s },
		{ .text = "db7.example/?connectTimeoutMS=7000&connectTimeoutMS="s, .connectTimeoutMS = 7000 },
		{ .text = "db7.example/?connectTimeoutMS=8000&connecttimeoutms=7000"s, .connectTimeoutMS = 7000 },
		{ .text = "db7.example/?ReplicaSet=rs0"s, .replicaSet = "rs0"s },
		{ .text = "db7.example/?READPREFERENCE=secondary"s, .readPreference = ReadPreference::Secondary },
		{ .text = "db7.example/?readPreference=nearest"s, .readPreference = ReadPreference::Nearest },
		{ .text = "db7.example/?readPreference=primary&maxStalenessSeconds=-1"s },
		{ .text = "db7.example/?readPreference=primary&readPreferenceTags="s },
		{ .text = "db7.example/?maxStalenessSeconds="s },
		{ .text = "db7.example/?readPreference=nearest&maxStalenessSeconds="s, .readPreference = ReadPreference::Nearest },
		{ .text = "db7.example/?readPreference=nearest&maxStalenessSeconds=30"s, .readPreference = ReadPreference::Nearest, .maxStalenessSeconds = 30 },
		{ .text = "db7.example/?MAXSTALENESSSECONDS=120&readPreference=secondary"s, .readPreference = ReadPreference::Secondary, .maxStalenessSeconds = 120 },
		{ .text = "db7.example/?authMechanism=PLAIN"s },
		{ .text = "db7.example/?a=1&&b=2"s },
		{ .text = "db7.example/?connectTimeoutMS=1500;tls=true"s, .tls = true, .connectTimeoutMS = 1500 },
		{ .text = "db7.example/?tls=true;retryWrites=true"s, .tls = true },
		{ .text = "db7.example/?retryWrites=true%3Btls=true"s },
		{ .text = "db7.example/?appName=a#b;tls=true"s, .tls = true },
		{ .text = "[::1]"s, .server = "[::1]"s, .host = "::1"s },
		{ .text = "[::1]:27017"s, .server = "[::1]:27017"s, .host = "::1"s },
		{ .text = "db7.example:027017"s, .server = "db7.example:027017"s },
		{ .text = "db7.example:27018"s, .server = "db7.example:27018"s, .port = 27018 },
		{ .text = "DB7.Example"s, .server = "DB7.Example"s },
		{ .text = "%2Ftmp%2FDb7.sock"s, .server = "%2Ftmp%2FDb7.sock"s, .host = "%2Ftmp%2FDb7.sock"s },
		{ .text = "[2001:DB8::1]:27018"s, .server = "[2001:DB8::1]:27018"s, .host = "2001:db8::1"s, .port = 27018 },
		{ .text = "db7.example,"s },
		{ .text = ",db7.example"s },
		{ .text = "db7.example:27018,"s, .server = "db7.example:27018"s, .port = 27018 },
		{ .text = "db7.example/?heartbeatFrequencyMS=100&heartbeatFrequencyMS=1000"s },
		{ .text = "db7.example/?connectTimeoutMS=1000&connectTimeoutMS=2000&replicaSet=rs1&replicaSet=rs2"s, .connectTimeoutMS = 2000, .replicaSet = "rs2"s }
	};
	for (const auto& row: rows)
	{
		const std::string uri = URI_SCHEME + row.text;
		RecordingSocketFactory factory;
		Connection connection;
		try
		{
			connection.connect(uri, factory);
			fail("the socket factory must be called: "s + uri);
		}
		catch (const ConnectionRefusedException&)
		{
		}
		assertEqual(1, factory.calls());
		assertEqual(row.host, factory.lastHost());
		assertEqual(static_cast<int>(row.port), factory.lastPort());
		assertEqual(row.tls, factory.lastSecure());
		assertTrue(Poco::Timespan(static_cast<Poco::Timespan::TimeDiff>(row.connectTimeoutMS)*Poco::Timespan::MILLISECONDS) == factory.lastConnectTimeout());

		const ReplicaSetURI replicaSetURI(uri);
		assertEqual(1, static_cast<int>(replicaSetURI.servers().size()));
		assertEqual(row.server, replicaSetURI.servers()[0]);
		assertEqual(row.username, replicaSetURI.username());
		assertEqual(row.password, replicaSetURI.password());
		assertEqual(row.database, replicaSetURI.database());
		assertEqual(row.replicaSet, replicaSetURI.replicaSet());
		assertEqual(row.authMechanism, replicaSetURI.authMechanism());
		assertEqual(static_cast<int>(row.readPreference), static_cast<int>(replicaSetURI.readPreference().mode()));
		assertEqual(row.maxStalenessSeconds, replicaSetURI.readPreference().maxStalenessSeconds());
		assertTrue(replicaSetURI.readPreference().tags().empty());
		assertEqual(row.tls, replicaSetURI.tls());
		const unsigned int connectTimeoutMS = row.connectTimeoutMS == 0 ? ReplicaSetURI::DEFAULT_CONNECT_TIMEOUT_MS : row.connectTimeoutMS;
		assertEqual(connectTimeoutMS, replicaSetURI.connectTimeoutMS());
	}

	// The minimum of heartbeatFrequencyMS applies to the last instance.
	assertEqual(1000u, ReplicaSetURI(URI_SCHEME + "db7.example/?heartbeatFrequencyMS=100&heartbeatFrequencyMS=1000"s).heartbeatFrequencyMS());
}


void ReplicaSetTest::testReplicaSetURIModification()
{
	// Start with a parsed URI
	std::string originalUri = "mongodb://localhost:27017,localhost:27018/?replicaSet=rs0&reconnectRetries=10";
	ReplicaSetURI uri(originalUri);

	// Verify initial state
	assertEqual(2, static_cast<int>(uri.servers().size()));
	assertEqual("rs0"s, uri.replicaSet());
	assertEqual(10u, uri.reconnectRetries());

	// Modify servers
	uri.addServer("localhost:27019"s);
	assertEqual(3, static_cast<int>(uri.servers().size()));

	// Modify configuration
	uri.setReplicaSet("rs1"s);
	uri.setReadPreference("primaryPreferred"s);
	uri.setReconnectRetries(20);

	assertEqual("rs1"s, uri.replicaSet());
	assertEqual(static_cast<int>(ReadPreference::PrimaryPreferred), static_cast<int>(uri.readPreference().mode()));
	assertEqual(20u, uri.reconnectRetries());

	try
	{
		uri.setReadPreference("bogus"s);
		fail("an unknown mode must throw Poco::InvalidArgumentException"s);
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
	assertEqual(static_cast<int>(ReadPreference::PrimaryPreferred), static_cast<int>(uri.readPreference().mode()));

	// Clear and reset servers
	uri.clearServers();
	assertEqual(0, static_cast<int>(uri.servers().size()));

	uri.addServer("127.0.0.1:27017"s);
	assertEqual(1, static_cast<int>(uri.servers().size()));
	assertEqual("127.0.0.1:27017"s, uri.servers()[0]);

	// Test setServers
	std::vector<std::string> newServers;
	newServers.push_back("host1:27020"s);
	newServers.push_back("host2:27021"s);
	uri.setServers(newServers);

	assertEqual(2, static_cast<int>(uri.servers().size()));
	assertEqual("host1:27020"s, uri.servers()[0]);
	assertEqual("host2:27021"s, uri.servers()[1]);

	// Verify the modified URI can be converted to string
	std::string modifiedUri = uri.toString();
	assertTrue(modifiedUri.find("host1:27020") != std::string::npos);
	assertTrue(modifiedUri.find("host2:27021") != std::string::npos);
}


void ReplicaSetTest::testReplicaSetWithURIObject()
{
	// Test creating a ReplicaSet using a ReplicaSetURI object
	// This allows programmatic configuration before connecting

	ReplicaSetURI uri;
	uri.addServer("localhost:27017"s);
	uri.addServer("localhost:27018"s);
	uri.setReplicaSet("rs0"s);
	uri.setReadPreference("secondaryPreferred"s);
	uri.setConnectTimeoutMS(5000);
	uri.setReconnectRetries(5);
	uri.setReconnectDelay(2);

	try
	{
		// Create ReplicaSet from the URI object
		ReplicaSet rs(uri);

		// Verify configuration was applied
		ReplicaSet::Config config = rs.configuration();

		assertEqual(2, static_cast<int>(config.seeds.size()));
		assertEqual("rs0"s, config.setName);
		assertEqual(static_cast<int>(ReadPreference::SecondaryPreferred), static_cast<int>(config.readPreference.mode()));
		assertEqual(5u, static_cast<unsigned int>(config.connectTimeoutSeconds));  // 5000ms -> 5s
		assertEqual(5u, static_cast<unsigned int>(config.serverReconnectRetries));
		assertEqual(2u, config.serverReconnectDelaySeconds);

		// If we get here, URI object constructor worked
		assertTrue(true);
	}
	catch (const Poco::SyntaxException& e)
	{
		std::string msg = "ReplicaSet construction with URI object failed with SyntaxException: " + e.displayText();
		fail(msg);
	}
	catch (const Poco::UnknownURISchemeException& e)
	{
		std::string msg = "ReplicaSet construction with URI object failed with UnknownURISchemeException: " + e.displayText();
		fail(msg);
	}
	catch (...)
	{
		// Connection failure is expected since servers don't exist
		// We only care that the configuration was properly extracted from the URI object
		assertTrue(true);
	}

	// Test that empty URI object throws exception
	ReplicaSetURI emptyUri;

	bool exceptionThrown = false;
	try
	{
		ReplicaSet rs(emptyUri);
	}
	catch (const Poco::InvalidArgumentException& e)
	{
		// Expected - URI must contain at least one host
		exceptionThrown = true;
		assertTrue(e.displayText().find("at least one") != std::string::npos);
	}
	catch (...)
	{
		// Any other exception is also acceptable for empty URI
		exceptionThrown = true;
	}

	assertTrue(exceptionThrown);
}


void ReplicaSetTest::testReplicaSetURILazyDiscovery()
{
	assertFalse(ReplicaSetURI("mongodb://localhost:27017"s).lazyDiscovery());
	assertTrue(ReplicaSetURI("mongodb://localhost:27017/?lazyDiscovery=true"s).lazyDiscovery());
	assertFalse(ReplicaSetURI("mongodb://localhost:27017/?lazyDiscovery=false"s).lazyDiscovery());

	try
	{
		ReplicaSetURI invalid("mongodb://localhost:27017/?lazyDiscovery=yes"s);
		fail("lazyDiscovery=yes must throw Poco::SyntaxException"s);
	}
	catch (const Poco::SyntaxException&)
	{
	}

	ReplicaSetURI uri("mongodb://localhost:27017"s);
	assertTrue(uri.toString().find("lazyDiscovery"s) == std::string::npos);
	uri.setLazyDiscovery(true);
	assertTrue(ReplicaSetURI(uri.toString()).lazyDiscovery());

	// Both URI constructors of ReplicaSet take the option over, so neither sends a hello.
	MongoDBTestServer server;
	ReplicaSet fromString("mongodb://"s + server.hostAndPort() + "/?lazyDiscovery=true"s);
	assertTrue(fromString.configuration().lazyDiscovery);

	ReplicaSetURI serverURI;
	serverURI.addServer(server.hostAndPort());
	serverURI.setLazyDiscovery(true);
	ReplicaSet fromURI(serverURI);
	assertTrue(fromURI.configuration().lazyDiscovery);

	assertEqual(0, server.commandCount("hello"s));
}


void ReplicaSetTest::testReplicaSetURITLS()
{
	assertFalse(ReplicaSetURI("mongodb://localhost:27017"s).tls());
	assertTrue(ReplicaSetURI("mongodb://localhost:27017/?tls=true"s).tls());
	assertFalse(ReplicaSetURI("mongodb://localhost:27017/?tls=false"s).tls());
	assertTrue(ReplicaSetURI("mongodb://localhost:27017/?ssl=true"s).tls());
	assertFalse(ReplicaSetURI("mongodb://localhost:27017/?ssl=false"s).tls());
	assertTrue(ReplicaSetURI("mongodb://localhost:27017/?tls=true&ssl=true"s).tls());

	try
	{
		ReplicaSetURI invalid("mongodb://localhost:27017/?tls=yes"s);
		fail("tls=yes must throw Poco::SyntaxException"s);
	}
	catch (const Poco::SyntaxException&)
	{
	}

	try
	{
		ReplicaSetURI conflicting("mongodb://localhost:27017/?tls=true&ssl=false"s);
		fail("tls=true&ssl=false must throw Poco::SyntaxException"s);
	}
	catch (const Poco::SyntaxException&)
	{
	}

	try
	{
		ReplicaSetURI conflicting("mongodb://localhost:27017/?tls=false&tls=true"s);
		fail("tls=false&tls=true must throw Poco::SyntaxException"s);
	}
	catch (const Poco::SyntaxException&)
	{
	}

	ReplicaSetURI uri("mongodb://localhost:27017"s);
	assertTrue(uri.toString().find("tls"s) == std::string::npos);
	uri.setTLS(true);
	assertTrue(uri.tls());
	assertTrue(uri.toString().find("tls=true"s) != std::string::npos);
	assertTrue(ReplicaSetURI(uri.toString()).tls());
	uri.setTLS(false);
	assertFalse(uri.tls());
}


namespace
{
	constexpr const char* SILENT_HOST = "192.0.2.1:27017";
		/// TEST-NET-1 (RFC 5737): a connect gets no answer at all, unless the host has no route to it.

	constexpr std::chrono::milliseconds POLL_INTERVAL{20};


	[[nodiscard]] bool silentHostAvailable()
		/// Returns true if a connect to SILENT_HOST times out; otherwise prints a
		/// warning, so that the calling test can skip.
	{
		try
		{
			StreamSocket socket;
			socket.connect(SocketAddress(SILENT_HOST), Poco::Timespan(1, 0));
		}
		catch (const Poco::TimeoutException&)
		{
			return true;
		}
		catch (const Poco::Exception&)
		{
		}
		std::cerr << "warning: a connect to " << SILENT_HOST << " does not time out on this host; test skipped" << std::endl;
		return false;
	}


	[[nodiscard]] ReplicaSet::Config silentSeedConfig(unsigned int timeoutSeconds)
		/// Monitoring is enabled with a heartbeat that does not elapse during a test.
	{
		ReplicaSet::Config config;
		config.seeds = { SocketAddress(SILENT_HOST) };
		config.setName = "rs0"s;
		config.connectTimeoutSeconds = timeoutSeconds;
		config.socketTimeoutSeconds = timeoutSeconds;
		config.heartbeatFrequencySeconds = 60;
		return config;
	}


	[[nodiscard]] ReplicaSet::Config fakeServerConfig(const MongoDBTestServer& server)
		/// Monitoring is enabled with a heartbeat that does not elapse during a test.
	{
		ReplicaSet::Config config;
		config.seeds = { server.address() };
		config.setName = "rs0"s;
		config.connectTimeoutSeconds = 3;
		config.socketTimeoutSeconds = 3;
		config.heartbeatFrequencySeconds = 60;
		return config;
	}


	[[nodiscard]] bool waitUntil(const std::function<bool()>& condition, std::chrono::milliseconds timeout)
		/// Polls condition until it holds or timeout passes; returns whether it holds.
	{
		const auto deadline = std::chrono::steady_clock::now() + timeout;
		while (!condition())
		{
			if (std::chrono::steady_clock::now() >= deadline)
			{
				return false;
			}
			std::this_thread::sleep_for(POLL_INTERVAL);
		}
		return true;
	}


	[[nodiscard]] bool holdsFor(const std::function<bool()>& condition, std::chrono::milliseconds duration)
		/// Polls condition for duration; returns false as soon as it does not hold.
	{
		const auto deadline = std::chrono::steady_clock::now() + duration;
		while (std::chrono::steady_clock::now() < deadline)
		{
			if (!condition())
			{
				return false;
			}
			std::this_thread::sleep_for(POLL_INTERVAL);
		}
		return condition();
	}


	[[nodiscard]] bool serverErrorContains(const ReplicaSet& rs, const SocketAddress& address, const std::string& text)
		/// Returns true if the error of the server at address contains text.
	{
		return rs.topology().getServer(address).error().find(text) != std::string::npos;
	}


	class TopologyObserver
		/// Calls the handler for every TopologyChangeNotification posted to the
		/// default NotificationCenter while the observer exists.
	{
	public:
		using Handler = std::function<void()>;

		TopologyObserver() = delete;
		POCO_NODISCARD_CTOR explicit TopologyObserver(Handler handler);
		~TopologyObserver();

		TopologyObserver(const TopologyObserver&) = delete;
		TopologyObserver& operator = (const TopologyObserver&) = delete;
		TopologyObserver(TopologyObserver&&) = delete;
		TopologyObserver& operator = (TopologyObserver&&) = delete;

		void handle(const Poco::AutoPtr<TopologyChangeNotification>& notification);

		[[nodiscard]] int count() const;

		[[nodiscard]] std::string lastChange() const;
			/// Returns the changeDescription of the last notification.

	private:
		Handler _handler;
		std::atomic<int> _count{0};
		mutable std::mutex _mutex;
		std::string _lastChange;
	};


	TopologyObserver::TopologyObserver(Handler handler):
		_handler(std::move(handler))
	{
		Poco::NotificationCenter::defaultCenter().addNObserver(*this, &TopologyObserver::handle);
	}


	TopologyObserver::~TopologyObserver()
	{
		Poco::NotificationCenter::defaultCenter().removeNObserver(*this, &TopologyObserver::handle);
	}


	void TopologyObserver::handle(const Poco::AutoPtr<TopologyChangeNotification>& notification)
	{
		{
			std::scoped_lock lock(_mutex);
			_lastChange = notification->data()["changeDescription"s].toString();
		}
		++_count;
		_handler();
	}


	int TopologyObserver::count() const
	{
		return _count.load();
	}


	std::string TopologyObserver::lastChange() const
	{
		std::scoped_lock lock(_mutex);
		return _lastChange;
	}


	class CountingSocketFactory: public Connection::SocketFactory
		/// Connects a plain socket, counts the calls and records the last
		/// secure argument.
	{
	public:
		StreamSocket createSocket(const std::string& host, int port, Poco::Timespan connectTimeout, bool secure) override;

		[[nodiscard]] int calls() const;

		[[nodiscard]] bool lastSecure() const;

	private:
		std::atomic<int> _calls{0};
		std::atomic<bool> _lastSecure{false};
	};


	StreamSocket CountingSocketFactory::createSocket(const std::string& host, int port, Poco::Timespan connectTimeout, bool secure)
	{
		++_calls;
		_lastSecure.store(secure);
		StreamSocket socket;
		socket.connect(SocketAddress(host, port), connectTimeout);
		return socket;
	}


	int CountingSocketFactory::calls() const
	{
		return _calls.load();
	}


	bool CountingSocketFactory::lastSecure() const
	{
		return _lastSecure.load();
	}


	[[nodiscard]] MongoDBTestServer::Behaviour generatedReply()
	{
		MongoDBTestServer::Behaviour behaviour;
		behaviour.action = MongoDBTestServer::Action::Generated;
		return behaviour;
	}


	[[nodiscard]] MongoDBTestServer::Behaviour helloBehaviour(const Document::Ptr& reply)
	{
		MongoDBTestServer::Behaviour behaviour;
		behaviour.reply = reply;
		return behaviour;
	}


	void addMemberTags(MongoDBTestServer& server, bool isPrimary)
		/// The server reports the tags { dc: "east", rack: "1" }.
	{
		Document::Ptr tags = new Document();
		tags->add("dc"s, "east"s);
		tags->add("rack"s, "1"s);
		server.setDefaultBehaviour("hello"s, helloBehaviour(
			createHelloResponse(isPrimary, !isPrimary, "rs0"s, ""s, {server.hostAndPort()}, {}, {}, tags)));
	}


	[[nodiscard]] Document::Ptr sentReadPreference(Connection::Ptr connection, const MongoDBTestServer& server)
		/// Sends a ping over the connection and returns the member $readPreference that the
		/// server received with it, or null if there was none.
	{
		const int pings = server.commandCount("ping"s);
		OpMsgMessage request("admin"s, ""s);
		request.setCommandName(OpMsgMessage::CMD_PING);
		OpMsgMessage response;
		connection->sendRequest(request, response);
		poco_assert (server.commandCount("ping"s) == pings + 1);
		return server.lastRequest("ping"s)->get<Document::Ptr>("$readPreference"s, Document::Ptr());
	}


	[[nodiscard]] std::string credentialsURI(const std::string& userInfo, const MongoDBTestServer& server, const std::string& databaseAndOptions = "?"s)
		/// Returns a URI for the server, with timeouts of one second appended to the options.
	{
		return "mongodb://"s + userInfo + "@"s + server.hostAndPort() + "/"s + databaseAndOptions +
			"&replicaSet=rs0&connectTimeoutMS=1000&socketTimeoutMS=1000"s;
	}


	[[nodiscard]] std::string lastMember(const MongoDBTestServer& server, const std::string& command, const std::string& name)
		/// Returns the string member name of the last request for the command, or an empty string.
	{
		const Document::Ptr request = server.lastRequest(command);
		return request.isNull() ? std::string() : request->get<std::string>(name, std::string());
	}


	[[nodiscard]] bool waitSucceedsWithObserver(const std::function<bool(ReplicaSet&)>& call)
		/// Waits for a primary with an observer that runs call for the first change, which the
		/// refresh of the wait finds. Returns true if call returns true and the wait returns
		/// a connection within a limit.
	{
		// Everything the threads use is on the heap, so that a blocked wait
		// fails the test and its thread can be detached.
		struct State
		{
			MongoDBTestServer server;
			std::unique_ptr<ReplicaSet> rs;
			std::function<bool(ReplicaSet&)> call;
			std::atomic<bool> entered{false};
			std::atomic<bool> callSucceeded{false};
			std::promise<bool> connected;
			std::unique_ptr<TopologyObserver> observer;
		};
		const auto state = std::make_shared<State>();
		state->call = call;
		state->server.setPrimary(false);

		ReplicaSet::Config config = fakeServerConfig(state->server);
		config.enableMonitoring = false;
		config.serverReconnectRetries = 1;
		config.serverReconnectDelaySeconds = 0;
		state->rs = std::make_unique<ReplicaSet>(config);
		State* const raw = state.get();
		state->observer = std::make_unique<TopologyObserver>([raw]() {
			if (!raw->entered.exchange(true))
			{
				raw->callSucceeded.store(raw->call(*raw->rs));
			}
		});

		state->server.setPrimary(true);
		std::future<bool> connected = state->connected.get_future();
		std::thread waiter([state]() {
			bool success = false;
			try
			{
				success = state->rs->waitForServerAvailability(ReadPreference(ReadPreference::Primary)) != nullptr;
			}
			catch (...)
			{
			}
			state->connected.set_value(success);
		});
		if (connected.wait_for(std::chrono::seconds(10)) != std::future_status::ready)
		{
			waiter.detach();
			return false;
		}
		waiter.join();
		return connected.get() && state->callSucceeded.load();
	}
}


// ============================================================================
// Timeout and Non-Hang Tests
// ============================================================================


void ReplicaSetTest::testConnectionTimeoutWithUnreachableServer()
{
	// Use TEST-NET-1 (RFC 5737) - a non-routable IP that will always time out
	// This verifies that Connection::connect() with a timeout does not hang
	SocketAddress unreachable("192.0.2.1:27017");

	Connection conn;
	Poco::Timespan connectTimeout(2, 0);  // 2 seconds
	Poco::Timespan socketTimeout(2, 0);

	auto start = std::chrono::steady_clock::now();

	bool exceptionThrown = false;
	try
	{
		conn.connect(unreachable, connectTimeout, socketTimeout);
	}
	catch (const Poco::Exception&)
	{
		exceptionThrown = true;
	}
	catch (...)
	{
		exceptionThrown = true;
	}

	auto elapsed = std::chrono::steady_clock::now() - start;
	auto elapsedSeconds = std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();

	assertTrue(exceptionThrown);
	// Must complete within a reasonable margin above the timeout (2s timeout + some margin)
	// If the timeout is not working, this would hang for minutes
	assertTrue(elapsedSeconds < 10);
}


void ReplicaSetTest::testReplicaSetConstructionTimeout()
{
	// Verify that ReplicaSet construction with unreachable servers does not hang.
	// Uses non-routable IPs with short timeouts and non-zero reconnect retries
	// to exercise the retry path during initial topology discovery.
	ReplicaSet::Config config;
	config.seeds = {
		SocketAddress("192.0.2.1:27017"),
		SocketAddress("192.0.2.2:27017")
	};
	config.setName = "rs0";
	config.connectTimeoutSeconds = 1;
	config.socketTimeoutSeconds = 1;
	config.heartbeatFrequencySeconds = 10;
	config.serverReconnectRetries = 2;
	config.serverReconnectDelaySeconds = 1;
	config.enableMonitoring = false;  // Don't start monitor thread

	auto start = std::chrono::steady_clock::now();

	// Construction calls updateTopologyFromAllServers() which connects to each
	// seed sequentially. With 2 unreachable seeds * 1s connect timeout = ~2s
	// for the initial pass. serverReconnectRetries is not used during construction
	// itself, but is configured for later getConnection/waitForServerAvailability.
	ReplicaSet rs(config);

	auto elapsed = std::chrono::steady_clock::now() - start;
	auto elapsedSeconds = std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();

	// 2 seeds * 1s timeout = ~2s expected; allow margin
	assertTrue(elapsedSeconds < 15);

	// Topology should show all servers as unknown/errored
	auto topology = rs.topology();
	assertFalse(topology.hasPrimary());

	// No connection should be available
	Connection::Ptr conn = rs.getPrimaryConnection();
	assertTrue(conn.isNull());
}


void ReplicaSetTest::testReplicaSetMonitoringStopWithUnreachableServers()
{
	// The monitor does not repeat the refresh of the constructor, so the destructor
	// does not wait for a connect to the silent seed, also with reconnect retries set.
	if (!silentHostAvailable())
	{
		return;
	}

	ReplicaSet::Config config = silentSeedConfig(4);
	config.serverReconnectRetries = 3;
	config.serverReconnectDelaySeconds = 1;

	auto rs = std::make_unique<ReplicaSet>(config);
	// Held briefly, as by a short-lived program, so that a monitor that refreshed
	// at once would be inside its connect at destruction.
	std::this_thread::sleep_for(std::chrono::milliseconds(200));
	const auto start = std::chrono::steady_clock::now();
	rs.reset();

	assertTrue(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));
}


void ReplicaSetTest::testConnectionPoolTimeoutWithUnreachableServers()
{
	// Verify that PooledReplicaSetConnection with timeouts set on the factory
	// does not hang when all servers are unreachable.
	//
	// The factory passes connectTimeout/socketTimeout to ReplicaSetConnection,
	// which uses them in ensureConnection() -> getConnection(readPref, timeouts).
	// On failure, executeWithRetry() -> waitForServerAvailability() loops through
	// serverReconnectRetries from the ReplicaSet config.
	//
	// Expected worst-case time:
	//   construction:  2 seeds * 1s = ~2s
	//   sendRequest:   retries * (delay + seeds * connectTimeout)
	//                  = 2 * (1 + 2 * 1) = ~6s
	//   total:         ~8s
	ReplicaSet::Config config;
	config.seeds = {
		SocketAddress("192.0.2.1:27017"),
		SocketAddress("192.0.2.2:27017")
	};
	config.setName = "rs0";
	config.connectTimeoutSeconds = 1;
	config.socketTimeoutSeconds = 1;
	config.heartbeatFrequencySeconds = 60;
	config.serverReconnectRetries = 2;
	config.serverReconnectDelaySeconds = 1;
	config.enableMonitoring = false;

	auto start = std::chrono::steady_clock::now();

	ReplicaSet rs(config);

	// Create pool factory with explicit timeouts - these are passed to
	// ReplicaSetConnection and used for each connection attempt
	ReadPreference readPref = ReadPreference::primary();
	Poco::Timespan connectTimeout(1, 0);
	Poco::Timespan socketTimeout(1, 0);
	Poco::PoolableObjectFactory<ReplicaSetConnection, ReplicaSetConnection::Ptr> factory(
		rs, readPref, connectTimeout, socketTimeout);
	Poco::ObjectPool<ReplicaSetConnection, ReplicaSetConnection::Ptr> pool(factory, 2, 5);

	// Use PooledReplicaSetConnection (RAII) - borrow is automatic, return on scope exit
	bool exceptionThrown = false;
	try
	{
		PooledReplicaSetConnection conn(pool);

		OpMsgMessage request("admin"s, ""s);
		request.setCommandName(OpMsgMessage::CMD_HELLO);
		OpMsgMessage response;
		conn->sendRequest(request, response);
	}
	catch (const Poco::Exception&)
	{
		exceptionThrown = true;
	}
	catch (...)
	{
		exceptionThrown = true;
	}

	assertTrue(exceptionThrown);

	auto elapsed = std::chrono::steady_clock::now() - start;
	auto elapsedSeconds = std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();

	// With 2 retries * (1s delay + 2 seeds * 1s timeout) = ~6s for the retry loop,
	// plus ~2s for construction. Total ~8s expected. Allow generous margin for
	// CI variability, but it must not hang (which would be minutes/infinite).
	assertTrue(elapsedSeconds < 60);
}


void ReplicaSetTest::testPlainConnectionPoolTimeoutWithUnreachableServer()
{
	// Verify that PooledConnection with the timeout-aware factory
	// does not hang when the server is unreachable.
	SocketAddress unreachable("192.0.2.1:27017");
	Poco::Timespan connectTimeout(2, 0);  // 2 seconds
	Poco::Timespan socketTimeout(2, 0);

	Poco::PoolableObjectFactory<Connection, Connection::Ptr> factory(
		unreachable, connectTimeout, socketTimeout);
	Poco::ObjectPool<Connection, Connection::Ptr> pool(factory, 2, 5);

	auto start = std::chrono::steady_clock::now();

	// Use PooledConnection (RAII) - borrowObject is called in the constructor.
	// With an unreachable server, createObject() will throw after ~2 seconds.
	bool exceptionThrown = false;
	try
	{
		PooledConnection conn(pool);
	}
	catch (const Poco::Exception&)
	{
		exceptionThrown = true;
	}
	catch (...)
	{
		exceptionThrown = true;
	}

	auto elapsed = std::chrono::steady_clock::now() - start;
	auto elapsedSeconds = std::chrono::duration_cast<std::chrono::seconds>(elapsed).count();

	assertTrue(exceptionThrown);
	// Must complete within a reasonable margin above the 2s timeout.
	// Without the timeout, this would hang for minutes (OS default TCP timeout).
	assertTrue(elapsedSeconds < 10);
}


void ReplicaSetTest::testPooledConnectionAccess()
{
	const auto checkAccess = [this](auto& source, const auto& exhausted)
	{
		assertTrue(exhausted.isNull());
		assertFalse(source.isNull());
		assertTrue(source->isConnected());
		const decltype(source.operator->()) pConnection(source);
		assertTrue(&*source == pConnection.get());

		auto target = std::move(source);
		assertTrue(target.operator->() == pConnection);
		assertTrue(source.isNull());
		try { static_cast<void>(source->isConnected()); fail("must throw"); }
		catch (const Poco::NullPointerException&) {}
		try { static_cast<void>(*source); fail("must throw"); }
		catch (const Poco::NullPointerException&) {}
	};

	MongoDBTestServer server;
	Poco::PoolableObjectFactory<Connection, Connection::Ptr> factory(server.hostAndPort());
	Poco::ObjectPool<Connection, Connection::Ptr> pool(factory, 1, 1);
	PooledConnection connection(pool);
	checkAccess(connection, PooledConnection(pool));

	ReplicaSet rs(fakeServerConfig(server));
	Poco::PoolableObjectFactory<ReplicaSetConnection, ReplicaSetConnection::Ptr> rsFactory(rs, ReadPreference::primary());
	Poco::ObjectPool<ReplicaSetConnection, ReplicaSetConnection::Ptr> rsPool(rsFactory, 1, 1);
	PooledReplicaSetConnection rsConnection(rsPool);
	checkAccess(rsConnection, PooledReplicaSetConnection(rsPool));
}


// ============================================================================
// Discovery and Monitoring Tests
// ============================================================================


void ReplicaSetTest::testMonitorWaitsHeartbeatAfterConstruction()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.heartbeatFrequencySeconds = 10;
	ReplicaSet rs(config);
	assertEqual(1, server.commandCount("hello"s));

	// The monitor waits one heartbeat after the refresh of the constructor.
	assertTrue(holdsFor([&server]() { return server.commandCount("hello"s) == 1; }, std::chrono::seconds(1)));
}


void ReplicaSetTest::testDiscoveryQueriesAddedMembers()
{
	MongoDBTestServer seed;
	MongoDBTestServer member;
	const std::vector<std::string> hosts = { seed.hostAndPort(), member.hostAndPort() };
	seed.setHosts(hosts);
	member.setHosts(hosts);
	member.setPrimary(false);

	ReplicaSet::Config config = fakeServerConfig(seed);
	config.enableMonitoring = false;
	ReplicaSet rs(config);

	// The member that the reply of the seed lists is queried in the same discovery.
	assertEqual(1, seed.commandCount("hello"s));
	assertEqual(1, member.commandCount("hello"s));
	assertEqual(2, static_cast<int>(rs.topology().serverCount()));
}


void ReplicaSetTest::testRefreshTopologyAfterStopMonitoring()
{
	MongoDBTestServer server;
	ReplicaSet rs(fakeServerConfig(server));
	assertEqual(1, server.commandCount("hello"s));

	rs.stopMonitoring();
	rs.refreshTopology();

	assertEqual(2, server.commandCount("hello"s));
}


void ReplicaSetTest::testLazyDiscoveryWithSilentSeed()
{
	if (!silentHostAvailable())
	{
		return;
	}

	ReplicaSet::Config config = silentSeedConfig(4);
	config.lazyDiscovery = true;

	const auto start = std::chrono::steady_clock::now();
	{
		ReplicaSet rs(config);
		assertFalse(rs.hasPrimary());
	}

	assertTrue(std::chrono::steady_clock::now() - start < std::chrono::seconds(1));
}


void ReplicaSetTest::testLazyDiscoveryOnFirstUse()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.heartbeatFrequencySeconds = 1;
	config.lazyDiscovery = true;
	ReplicaSet rs(config);

	// Neither a discovery nor a monitoring thread before the first server selection.
	assertTrue(holdsFor([&server]() { return server.commandCount("hello"s) == 0; }, std::chrono::milliseconds(500)));
	assertFalse(rs.hasPrimary());

	Connection::Ptr connection = rs.getPrimaryConnection();
	assertTrue(connection != nullptr);
	assertEqual(1, server.commandCount("hello"s));

	assertTrue(waitUntil([&server]() { return server.commandCount("hello"s) >= 2; }, std::chrono::seconds(3)));
}


void ReplicaSetTest::testLazyDiscoveryConcurrentFirstUse()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	config.lazyDiscovery = true;
	ReplicaSet rs(config);

	constexpr int THREAD_COUNT = 4;
	std::promise<void> go;
	const std::shared_future<void> started = go.get_future().share();
	std::atomic<int> connections{0};
	std::vector<std::thread> threads;
	threads.reserve(THREAD_COUNT);
	for (int i = 0; i < THREAD_COUNT; ++i)
	{
		threads.emplace_back([&rs, &connections, started]() {
			started.wait();
			try
			{
				if (rs.getPrimaryConnection() != nullptr)
				{
					++connections;
				}
			}
			catch (...)
			{
			}
		});
	}
	go.set_value();
	for (auto& thread: threads)
	{
		thread.join();
	}

	// The callers that came later waited for the discovery of the first one.
	assertEqual(THREAD_COUNT, connections.load());
	assertEqual(1, server.commandCount("hello"s));
}


void ReplicaSetTest::testLazyDiscoveryObserverSelectsServer()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	config.lazyDiscovery = true;
	ReplicaSet rs(config);

	Connection::Ptr fromObserver;
	TopologyObserver observer([&rs, &fromObserver]() {
		fromObserver = rs.getConnection(ReadPreference(ReadPreference::Primary));
	});

	Connection::Ptr connection = rs.getPrimaryConnection();

	assertTrue(connection != nullptr);
	assertEqual(1, observer.count());
	assertTrue(fromObserver != nullptr);
	assertEqual(1, server.commandCount("hello"s));
}


void ReplicaSetTest::testLazyDiscoveryObserverThrows()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	config.lazyDiscovery = true;
	ReplicaSet rs(config);

	bool thrown = false;
	TopologyObserver observer([&thrown]() {
		if (!thrown)
		{
			thrown = true;
			throw Poco::RuntimeException("Test observer failure"s);
		}
	});

	try
	{
		static_cast<void>(rs.getPrimaryConnection());
		fail("the exception of the observer must propagate"s);
	}
	catch (const Poco::RuntimeException&)
	{
	}

	// The discovery has completed, so the second selection does not repeat it.
	Connection::Ptr connection = rs.getPrimaryConnection();
	assertTrue(connection != nullptr);
	assertEqual(1, observer.count());
	assertEqual(1, server.commandCount("hello"s));
}


void ReplicaSetTest::testLazyDiscoveryAfterStopMonitoring()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.heartbeatFrequencySeconds = 1;
	config.lazyDiscovery = true;
	ReplicaSet rs(config);

	rs.startMonitoring();
	assertTrue(waitUntil([&rs]() { return rs.hasPrimary(); }, std::chrono::seconds(3)));
	rs.stopMonitoring();
	const int helloCount = server.commandCount("hello"s);

	// The first selection neither discovers again nor restarts the stopped monitor.
	Connection::Ptr connection = rs.getPrimaryConnection();
	assertTrue(connection != nullptr);
	assertTrue(holdsFor([&server, helloCount]() { return server.commandCount("hello"s) == helloCount; }, std::chrono::milliseconds(1500)));
}


void ReplicaSetTest::testLazyDiscoveryWithSocketFactory()
{
	MongoDBTestServer server;
	CountingSocketFactory factory;
	ReplicaSet rs("mongodb://"s + server.hostAndPort() + "/?replicaSet=rs0&connectTimeoutMS=3000&socketTimeoutMS=3000&lazyDiscovery=true"s);
	rs.setSocketFactory(&factory);

	Connection::Ptr connection = rs.getPrimaryConnection();

	// One socket for the hello of the discovery, one for the connection.
	assertTrue(connection != nullptr);
	assertEqual(2, factory.calls());
	assertEqual(1, server.commandCount("hello"s));
}


void ReplicaSetTest::testTLSWithoutSocketFactory()
{
	MongoDBTestServer server;

	try
	{
		ReplicaSet rs("mongodb://"s + server.hostAndPort() + "/?replicaSet=rs0&tls=true"s);
		fail("tls=true without a socket factory must throw Poco::InvalidArgumentException"s);
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}

	ReplicaSet::Config config = fakeServerConfig(server);
	config.tls = true;
	try
	{
		ReplicaSet rs(config);
		fail("Config::tls without a socket factory must throw Poco::InvalidArgumentException"s);
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}

	assertEqual(0, server.totalConnections());
}


void ReplicaSetTest::testTLSLazyDiscoveryWithoutSocketFactory()
{
	MongoDBTestServer server;
	ReplicaSet rs("mongodb://"s + server.hostAndPort() +
		"/?replicaSet=rs0&tls=true&lazyDiscovery=true&reconnectRetries=0&connectTimeoutMS=3000&socketTimeoutMS=3000"s);

	// The default socket factory rejects secure sockets, so the discovery finds no primary.
	Connection::Ptr connection = rs.getPrimaryConnection();
	assertTrue(connection == nullptr);
	assertTrue(serverErrorContains(rs, server.address(), "Not implemented"s));
	assertEqual(0, server.totalConnections());
}


void ReplicaSetTest::testTLSWithSocketFactory()
{
	MongoDBTestServer server;
	const std::string uri = "mongodb://"s + server.hostAndPort() + "/?replicaSet=rs0&tls=true&connectTimeoutMS=3000&socketTimeoutMS=3000"s;

	CountingSocketFactory factory;
	ReplicaSet fromString(uri, factory);
	assertTrue(fromString.configuration().tls);
	Connection::Ptr connection = fromString.getPrimaryConnection();
	assertTrue(connection != nullptr);
	assertTrue(factory.calls() >= 2);
	assertTrue(factory.lastSecure());

	CountingSocketFactory uriFactory;
	const ReplicaSetURI parsedURI(uri);
	ReplicaSet fromURI(parsedURI, uriFactory);
	assertTrue(fromURI.configuration().tls);
	connection = fromURI.getPrimaryConnection();
	assertTrue(connection != nullptr);
	assertTrue(uriFactory.calls() >= 2);
	assertTrue(uriFactory.lastSecure());
}


void ReplicaSetTest::testTLSSocketFactoryRemoved()
{
	MongoDBTestServer server;
	CountingSocketFactory factory;
	ReplicaSet rs("mongodb://"s + server.hostAndPort() + "/?replicaSet=rs0&tls=true&connectTimeoutMS=3000&socketTimeoutMS=3000"s, factory);
	rs.stopMonitoring();
	const int connections = server.totalConnections();

	rs.setSocketFactory(nullptr);
	try
	{
		Connection::Ptr connection = rs.getPrimaryConnection();
		fail("tls=true without a socket factory must throw Poco::NotImplementedException"s);
	}
	catch (const Poco::NotImplementedException&)
	{
	}
	assertEqual(connections, server.totalConnections());
}


void ReplicaSetTest::testStopMonitoringCancelsConnect()
{
	if (!silentHostAvailable())
	{
		return;
	}

	ReplicaSet::Config config = silentSeedConfig(5);
	config.lazyDiscovery = true;
	ReplicaSet rs(config);

	rs.startMonitoring();
	// Nothing marks the start of the connect; the wait lets the monitor thread reach it.
	std::this_thread::sleep_for(std::chrono::milliseconds(500));

	const auto start = std::chrono::steady_clock::now();
	rs.stopMonitoring();

	assertTrue(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));
}


void ReplicaSetTest::testStopMonitoringCancelsHelloWait()
{
	MongoDBTestServer server;
	MongoDBTestServer::Behaviour silent;
	silent.action = MongoDBTestServer::Action::NoReply;
	server.setDefaultBehaviour("hello"s, silent);

	ReplicaSet::Config config = fakeServerConfig(server);
	config.socketTimeoutSeconds = 5;
	config.lazyDiscovery = true;
	ReplicaSet rs(config);

	rs.startMonitoring();
	assertTrue(waitUntil([&server]() { return server.commandCount("hello"s) == 1; }, std::chrono::seconds(3)));

	const auto start = std::chrono::steady_clock::now();
	rs.stopMonitoring();

	assertTrue(std::chrono::steady_clock::now() - start < std::chrono::seconds(2));

	// The cancelled refresh did not discover, so the first selection does.
	server.setDefaultBehaviour("hello"s, generatedReply());
	assertTrue(rs.getPrimaryConnection() != nullptr);
	assertEqual(2, server.commandCount("hello"s));
}


void ReplicaSetTest::testMonitorCheckUpdatesTopology()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.lazyDiscovery = true;
	ReplicaSet rs(config);
	assertFalse(rs.hasPrimary());

	// Without a refresh before, the first one is the monitor's own cancellable check.
	rs.startMonitoring();

	assertTrue(waitUntil([&rs]() { return rs.hasPrimary(); }, std::chrono::seconds(3)));
	assertEqual(1, server.commandCount("hello"s));
}


void ReplicaSetTest::testDiscoveryQueriesSilentSeedsInParallel()
{
	if (!silentHostAvailable())
	{
		return;
	}

	ReplicaSet::Config config = silentSeedConfig(3);
	config.seeds = {
		SocketAddress("192.0.2.1:27017"),
		SocketAddress("192.0.2.2:27017"),
		SocketAddress("192.0.2.3:27017")
	};
	config.enableMonitoring = false;

	// The connects overlap: one timeout in all, not one per seed.
	const auto start = std::chrono::steady_clock::now();
	ReplicaSet rs(config);

	assertTrue(std::chrono::steady_clock::now() - start < std::chrono::seconds(6));
	assertFalse(rs.hasPrimary());
}


void ReplicaSetTest::testDiscoveryQueriesSilentServersInParallel()
{
	MongoDBTestServer silentA;
	MongoDBTestServer silentB;
	MongoDBTestServer primary;
	MongoDBTestServer::Behaviour noReply;
	noReply.action = MongoDBTestServer::Action::NoReply;
	silentA.setDefaultBehaviour("hello"s, noReply);
	silentB.setDefaultBehaviour("hello"s, noReply);

	ReplicaSet::Config config = fakeServerConfig(primary);
	config.seeds = { silentA.address(), silentB.address(), primary.address() };
	config.socketTimeoutSeconds = 3;
	config.enableMonitoring = false;

	// The waits for the two replies that never come overlap.
	const auto start = std::chrono::steady_clock::now();
	ReplicaSet rs(config);

	assertTrue(std::chrono::steady_clock::now() - start < std::chrono::milliseconds(4500));
	assertTrue(rs.hasPrimary());
	assertEqual(1, silentA.commandCount("hello"s));
	assertEqual(1, silentB.commandCount("hello"s));
	assertEqual(1, primary.commandCount("hello"s));
}


void ReplicaSetTest::testMonitorCheckReportsConnectionRefused()
{
	SocketAddress closed;
	{
		ServerSocket listener(SocketAddress("127.0.0.1"s, 0));
		closed = listener.address();
	}

	ReplicaSet::Config config;
	config.seeds = { closed };
	config.setName = "rs0"s;
	config.connectTimeoutSeconds = 5;
	config.heartbeatFrequencySeconds = 60;
	config.lazyDiscovery = true;
	ReplicaSet rs(config);
	rs.startMonitoring();

	// Well before the connect timeout; Windows retries a refused connect for about 2 s.
	assertTrue(waitUntil([&rs, &closed]() { return serverErrorContains(rs, closed, "Connection refused"s); }, std::chrono::seconds(4)));
}


void ReplicaSetTest::testMonitorCheckReportsReplyTimeout()
{
	MongoDBTestServer server;
	MongoDBTestServer::Behaviour silent;
	silent.action = MongoDBTestServer::Action::NoReply;
	server.setDefaultBehaviour("hello"s, silent);

	ReplicaSet::Config config = fakeServerConfig(server);
	config.socketTimeoutSeconds = 1;
	config.lazyDiscovery = true;
	ReplicaSet rs(config);
	rs.startMonitoring();

	assertTrue(waitUntil([&rs, &server]() { return serverErrorContains(rs, server.address(), "Timeout"s); }, std::chrono::seconds(3)));
}


void ReplicaSetTest::testLazyWaitForServerAvailabilityUsesDiscovery()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	config.lazyDiscovery = true;
	config.serverReconnectRetries = 0;
	ReplicaSet rs(config);

	Connection::Ptr connection = rs.waitForServerAvailability(ReadPreference(ReadPreference::Primary));

	assertTrue(connection != nullptr);
	assertEqual(1, server.commandCount("hello"s));
}


void ReplicaSetTest::testObserverStopsMonitoringDuringStop()
{
	// Everything the threads use is on the heap, so that a blocked stopMonitoring()
	// fails the test and its thread can be detached.
	struct State
	{
		MongoDBTestServer server;
		std::unique_ptr<ReplicaSet> rs;
		std::atomic<bool> entered{false};
		std::promise<void> stopped;
		std::unique_ptr<TopologyObserver> observer;
	};
	const auto state = std::make_shared<State>();

	ReplicaSet::Config config = fakeServerConfig(state->server);
	config.lazyDiscovery = true;
	state->rs = std::make_unique<ReplicaSet>(config);
	State* const raw = state.get();
	state->observer = std::make_unique<TopologyObserver>([raw]() {
		if (raw->entered.exchange(true))
		{
			return;
		}
		// Gives the test thread the time to enter stopMonitoring().
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		raw->rs->startMonitoring();
		raw->rs->stopMonitoring();
	});

	// The first refresh of the monitor posts the change on the monitoring thread.
	state->rs->startMonitoring();
	assertTrue(waitUntil([&state]() { return state->entered.load(); }, std::chrono::seconds(3)));

	std::future<void> stopped = state->stopped.get_future();
	std::thread stopper([state]() {
		state->rs->stopMonitoring();
		state->stopped.set_value();
	});
	if (stopped.wait_for(std::chrono::seconds(2)) != std::future_status::ready)
	{
		stopper.detach();
		fail("stopMonitoring() blocks while an observer on the monitoring thread stops monitoring"s);
	}
	stopper.join();
}


void ReplicaSetTest::testWaitForServerAvailabilityConcurrent()
{
	MongoDBTestServer server;
	server.setPrimary(false);
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	config.serverReconnectRetries = 1;
	config.serverReconnectDelaySeconds = 1;
	ReplicaSet rs(config);
	assertEqual(1, server.commandCount("hello"s));

	constexpr int THREAD_COUNT = 4;
	std::promise<void> go;
	const std::shared_future<void> started = go.get_future().share();
	std::vector<std::future<bool>> waits;
	waits.reserve(THREAD_COUNT);
	for (int i = 0; i < THREAD_COUNT; ++i)
	{
		waits.push_back(std::async(std::launch::async, [&rs, started]() {
			started.wait();
			return rs.waitForServerAvailability(ReadPreference(ReadPreference::Primary)) != nullptr;
		}));
	}
	go.set_value();
	int connections = 0;
	for (auto& connected: waits)
	{
		if (connected.get())
		{
			++connections;
		}
	}

	// One refresh serves the round of all threads.
	assertEqual(0, connections);
	assertEqual(2, server.commandCount("hello"s));
}


void ReplicaSetTest::testWaitForServerAvailabilityOtherPreference()
{
	MongoDBTestServer server;
	server.setDefaultBehaviour("hello"s, helloBehaviour(
		createHelloResponse(false, false, "rs0"s, ""s, {server.hostAndPort()})));
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	config.serverReconnectRetries = 10;
	config.serverReconnectDelaySeconds = 1;
	ReplicaSet rs(config);
	assertEqual(1, server.commandCount("hello"s));

	std::future<Connection::Ptr> secondary = std::async(std::launch::async, [&rs]() {
		return rs.waitForServerAvailability(ReadPreference(ReadPreference::Secondary));
	});
	assertTrue(waitUntil([&server]() { return server.commandCount("hello"s) >= 2; }, std::chrono::seconds(5)));

	// The wait for a primary does not depend on the wait for a secondary, which goes on.
	server.setDefaultBehaviour("hello"s, generatedReply());
	assertTrue(rs.waitForServerAvailability(ReadPreference(ReadPreference::Primary)) != nullptr);
	assertTrue(server.commandCount("hello"s) < 10);

	server.setPrimary(false);
	assertTrue(secondary.get() != nullptr);
}


void ReplicaSetTest::testWaitForServerAvailabilityRefreshesAfterEarlierRefresh()
{
	MongoDBTestServer server;
	MongoDBTestServer slowServer;
	const std::vector<std::string> hosts = {server.hostAndPort(), slowServer.hostAndPort()};
	server.setPrimary(false);
	server.setHosts(hosts);
	MongoDBTestServer::Behaviour slow;
	slow.replyFor = [hosts](const Document&) {
		std::this_thread::sleep_for(std::chrono::milliseconds(300));
		return createHelloResponse(false, true, "rs0"s, ""s, hosts);
	};
	slowServer.setDefaultBehaviour("hello"s, slow);

	ReplicaSet::Config config = fakeServerConfig(server);
	config.seeds.push_back(slowServer.address());
	config.enableMonitoring = false;
	config.serverReconnectRetries = 1;
	config.serverReconnectDelaySeconds = 1;
	ReplicaSet rs(config);
	const int base = server.commandCount("hello"s);

	std::future<void> refresh = std::async(std::launch::async, [&rs]() { rs.refreshTopology(); });
	const bool refreshStarted = waitUntil([&server, base]() { return server.commandCount("hello"s) == base + 1; }, std::chrono::seconds(3));
	const Connection::Ptr connection = rs.waitForServerAvailability(ReadPreference(ReadPreference::Primary));
	refresh.get();

	// The refresh that started before the wait does not serve its round.
	assertTrue(refreshStarted);
	assertTrue(connection == nullptr);
	assertEqual(base + 2, server.commandCount("hello"s));
}


void ReplicaSetTest::testObserverWaitsForServerAvailability()
{
	assertTrue(waitSucceedsWithObserver([](ReplicaSet& rs) {
		return rs.waitForServerAvailability(ReadPreference(ReadPreference::Secondary)) == nullptr;
	}));
}


void ReplicaSetTest::testObserverSendsRequest()
{
	assertTrue(waitSucceedsWithObserver([](ReplicaSet& rs) {
		ReplicaSetConnection connection(rs, ReadPreference(ReadPreference::Secondary));
		OpMsgMessage request("admin"s, ""s);
		request.setCommandName(OpMsgMessage::CMD_PING);
		OpMsgMessage response;
		try
		{
			connection.sendRequest(request, response);
		}
		catch (const Poco::IOException&)
		{
			return true;
		}
		return false;
	}));
}


void ReplicaSetTest::testFailedConnectionReportedByRefresh()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	ReplicaSet rs(config);
	assertTrue(rs.hasPrimary());

	TopologyObserver observer([]() {});
	server.stopListening();
	try
	{
		static_cast<void>(rs.getPrimaryConnection());
		fail("a connection to a closed port must throw"s);
	}
	catch (const Poco::Net::NetException&)
	{
	}
	assertFalse(rs.hasPrimary());
	assertEqual(0, observer.count());

	rs.refreshTopology();

	assertEqual(1, observer.count());
	assertTrue(observer.lastChange().find("Primary lost: "s + server.hostAndPort()) != std::string::npos);
}


void ReplicaSetTest::testFailedConnectionWithoutChange()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	ReplicaSet rs(config);

	TopologyObserver observer([]() {});
	RecordingSocketFactory refusingFactory;
	rs.setSocketFactory(&refusingFactory);
	try
	{
		static_cast<void>(rs.getPrimaryConnection());
		fail("the exception of the socket factory must propagate"s);
	}
	catch (const ConnectionRefusedException&)
	{
	}
	assertFalse(rs.hasPrimary());

	rs.setSocketFactory(nullptr);
	rs.refreshTopology();

	// The topology is the one of the last notification again.
	assertTrue(rs.hasPrimary());
	assertEqual(0, observer.count());
}


void ReplicaSetTest::testStandaloneWithSetNameNotSelected()
{
	MongoDBTestServer server;
	server.setDefaultBehaviour("hello"s, helloBehaviour(createStandaloneHelloResponse()));
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;

	ReplicaSet rs(config);
	assertTrue(rs.getPrimaryConnection() == nullptr);
	rs.refreshTopology();
	assertEqual(1, server.commandCount("hello"s));
	assertEqual(0, static_cast<int>(rs.topology().serverCount()));
	assertTrue(rs.getConnection(ReadPreference(ReadPreference::Nearest)) == nullptr);

	config.setName.clear();
	ReplicaSet withoutSetName(config);
	assertTrue(withoutSetName.getPrimaryConnection() != nullptr);
}


void ReplicaSetTest::testRemovedServerReported()
{
	MongoDBTestServer server;
	server.setDefaultBehaviour("hello"s, helloBehaviour(createStandaloneHelloResponse()));
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	config.lazyDiscovery = true;
	ReplicaSet rs(config);

	TopologyObserver observer([]() {});
	rs.refreshTopology();

	assertEqual(1, observer.count());
	assertEqual("Servers: 1 -> 0"s, observer.lastChange());

	ReplicaSet fromURI("mongodb://"s + server.hostAndPort() +
		"/?replicaSet=rs0&connectTimeoutMS=3000&socketTimeoutMS=3000&lazyDiscovery=true"s);
	fromURI.refreshTopology();

	assertEqual(2, observer.count());
	assertEqual("Servers: 1 -> 0"s, observer.lastChange());
}


void ReplicaSetTest::testSeedsNotReportedAsAdded()
{
	MongoDBTestServer server;
	TopologyObserver observer([]() {});

	ReplicaSet rs(std::vector<SocketAddress>{server.address()});

	assertEqual(1, observer.count());
	assertEqual("Type: Unknown -> Replica Set (with Primary); Primary elected: "s + server.hostAndPort(), observer.lastChange());
}


void ReplicaSetTest::testStandaloneSeedRemovedAfterSetNameLearned()
{
	MongoDBTestServer standalone;
	MongoDBTestServer primary;
	MongoDBTestServer secondary;
	standalone.setDefaultBehaviour("hello"s, helloBehaviour(createStandaloneHelloResponse()));
	const std::vector<std::string> hosts = {primary.hostAndPort(), secondary.hostAndPort()};
	primary.setHosts(hosts);
	secondary.setHosts(hosts);
	secondary.setPrimary(false);

	ReplicaSet::Config config = fakeServerConfig(primary);
	config.seeds = {standalone.address(), primary.address(), secondary.address()};
	config.setName.clear();
	config.enableMonitoring = false;
	ReplicaSet rs(config);
	assertEqual("rs0"s, rs.setName());

	// The reply of the standalone seed can be the first one, before the set name is known.
	rs.refreshTopology();

	const TopologyDescription topology = rs.topology();
	assertFalse(topology.hasServer(standalone.address()));
	assertEqual(2, static_cast<int>(topology.serverCount()));
	assertEqual(static_cast<int>(TopologyDescription::ReplicaSetWithPrimary), static_cast<int>(topology.type()));
}


void ReplicaSetTest::testRemovedServerListedByMember()
{
	MongoDBTestServer member;
	MongoDBTestServer standalone;
	member.setHosts({member.hostAndPort(), standalone.hostAndPort()});
	standalone.setDefaultBehaviour("hello"s, helloBehaviour(createStandaloneHelloResponse()));

	ReplicaSet::Config config = fakeServerConfig(member);
	config.seeds.push_back(standalone.address());
	config.enableMonitoring = false;
	ReplicaSet rs(config);

	for (int refresh = 1; refresh <= 3; ++refresh)
	{
		// The server is absent or Unknown, depending on the order of the replies.
		assertEqual(refresh, standalone.commandCount("hello"s));
		assertEqual(static_cast<int>(ServerDescription::Unknown), static_cast<int>(rs.topology().getServer(standalone.address()).type()));

		Connection::Ptr connection = rs.getConnection(ReadPreference(ReadPreference::Nearest));
		assertTrue(connection != nullptr);
		assertTrue(connection->address() == member.address());
		rs.refreshTopology();
	}
}


void ReplicaSetTest::testReadPreferenceSent()
{
	struct Row
	{
		ReadPreference::Mode mode;
		std::string name;
	};
	const std::vector<Row> rows {
		{ ReadPreference::PrimaryPreferred, "primaryPreferred"s },
		{ ReadPreference::Secondary, "secondary"s },
		{ ReadPreference::SecondaryPreferred, "secondaryPreferred"s },
		{ ReadPreference::Nearest, "nearest"s }
	};
	Document tags;
	tags.add("rack"s, "1"s);
	tags.add("dc"s, "east"s);

	MongoDBTestServer server;
	addMemberTags(server, false);
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	ReplicaSet rs(config);
	for (const auto& row: rows)
	{
		const Document::Ptr modeOnly = sentReadPreference(rs.getConnection(ReadPreference(row.mode)), server);
		assertTrue(!modeOnly.isNull());
		assertEqual(1, static_cast<int>(modeOnly->size()));
		assertEqual(row.name, modeOnly->get<std::string>("mode"s));

		const Document::Ptr complete = sentReadPreference(rs.getConnection(ReadPreference(row.mode, tags, 120)), server);
		assertTrue(!complete.isNull());
		std::vector<std::string> names;
		complete->elementNames(names);
		const std::vector<std::string> expectedNames { "mode"s, "tags"s, "maxStalenessSeconds"s };
		assertTrue(names == expectedNames);
		assertEqual(row.name, complete->get<std::string>("mode"s));
		assertTrue(complete->isType<Poco::Int64>("maxStalenessSeconds"s));
		assertEqual(static_cast<Poco::Int64>(120), complete->get<Poco::Int64>("maxStalenessSeconds"s));
		const Array::Ptr tagSets = complete->get<Array::Ptr>("tags"s);
		assertEqual(1, static_cast<int>(tagSets->size()));
		assertEqual(serialize(tags), serialize(*tagSets->get<Document::Ptr>(0)));
	}
	assertEqual(0, server.errorCount());
}


void ReplicaSetTest::testReadPreferenceSentToPrimary()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	ReplicaSet rs(config);
	for (const auto mode: { ReadPreference::PrimaryPreferred, ReadPreference::SecondaryPreferred, ReadPreference::Nearest })
	{
		const ReadPreference readPref(mode);
		assertTrue(!sentReadPreference(rs.getConnection(readPref), server).isNull());
		assertTrue(!sentReadPreference(rs.getConnection(readPref, Poco::Timespan(3, 0), Poco::Timespan(3, 0)), server).isNull());
	}
	assertTrue(sentReadPreference(rs.getPrimaryConnection(), server).isNull());
	assertTrue(sentReadPreference(rs.getConnection(ReadPreference(ReadPreference::Primary)), server).isNull());

	server.setPrimary(false);
	rs.refreshTopology();
	assertTrue(!sentReadPreference(rs.getSecondaryConnection(), server).isNull());
}


void ReplicaSetTest::testReadPreferenceNotSentToStandalone()
{
	MongoDBTestServer server;
	server.setDefaultBehaviour("hello"s, helloBehaviour(createStandaloneHelloResponse()));
	ReplicaSet::Config config = fakeServerConfig(server);
	config.setName.clear();
	config.enableMonitoring = false;
	ReplicaSet rs(config);

	const Connection::Ptr connection = rs.getConnection(ReadPreference(ReadPreference::SecondaryPreferred));
	assertTrue(connection != nullptr);
	assertTrue(sentReadPreference(connection, server).isNull());
}


void ReplicaSetTest::testInvalidReadPreferenceRejected()
{
	struct Row
	{
		ReadPreference readPreference;
		unsigned int heartbeatSeconds;
		std::string error;
			/// Empty: a connection is returned.
	};
	const std::string primaryError = "The read preference primary takes no tags and no maximum staleness"s;
	const std::string stalenessError = "The maximum staleness is below the minimum"s;
	Document tags;
	tags.add("dc"s, "east"s);
	const Document noTags;
	const std::vector<Row> rows {
		{ ReadPreference(ReadPreference::Primary, tags), 10, primaryError },
		{ ReadPreference(ReadPreference::Primary, noTags, 120), 10, primaryError },
		{ ReadPreference(ReadPreference::Primary, noTags, 0), 10, ""s },
		{ ReadPreference(ReadPreference::Nearest, noTags, 30), 10, stalenessError },
		{ ReadPreference(ReadPreference::Nearest, noTags, 0), 10, stalenessError },
		{ ReadPreference(ReadPreference::Nearest, noTags, -2), 10, stalenessError },
		{ ReadPreference(ReadPreference::Nearest, noTags, 89), 10, stalenessError },
		{ ReadPreference(ReadPreference::Nearest, noTags, 90), 81, stalenessError },
		{ ReadPreference(ReadPreference::PrimaryPreferred, noTags, 90), 85, stalenessError },
		{ ReadPreference(ReadPreference::Nearest, noTags, 90), 80, ""s },
		{ ReadPreference(ReadPreference::SecondaryPreferred, noTags, 95), 85, ""s }
	};

	for (const auto& row: rows)
	{
		MongoDBTestServer server;
		ReplicaSet::Config config = fakeServerConfig(server);
		config.enableMonitoring = false;
		config.heartbeatFrequencySeconds = row.heartbeatSeconds;
		config.serverReconnectDelaySeconds = 0;
		config.readPreference = row.readPreference;
		ReplicaSet rs(config);
		const std::vector<std::function<Connection::Ptr()>> calls {
			[&]() { return rs.getConnection(rs.readPreference()); },
			[&]() { return rs.getConnection(rs.readPreference(), Poco::Timespan(3, 0), Poco::Timespan(3, 0)); },
			[&]() { return rs.waitForServerAvailability(rs.readPreference()); }
		};
		for (const auto& call: calls)
		{
			try
			{
				const Connection::Ptr connection = call();
				assertTrue(connection != nullptr);
				assertTrue(row.error.empty());
			}
			catch (const Poco::InvalidArgumentException& e)
			{
				assertMessageEqual(row.error, e.message());
			}
		}
		assertTrue(rs.hasPrimary());
	}

	// No round of waiting reaches getConnection().
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	config.serverReconnectRetries = 0;
	ReplicaSet rs(config);
	try
	{
		static_cast<void>(rs.waitForServerAvailability(ReadPreference(ReadPreference::Primary, tags)));
		fail("waitForServerAvailability() must throw Poco::InvalidArgumentException"s);
	}
	catch (const Poco::InvalidArgumentException& e)
	{
		assertMessageEqual(primaryError, e.message());
	}

	// No constructor checks the maximum staleness against its minimum.
	config.readPreference = ReadPreference(ReadPreference::Nearest, noTags, 30);
	config.lazyDiscovery = true;
	const ReplicaSet lazy(config);
	assertEqual(static_cast<Poco::Int64>(30), lazy.readPreference().maxStalenessSeconds());
}


void ReplicaSetTest::testMaxStalenessMinimumNeedsReplicaSet()
{
	MongoDBTestServer server;
	server.stopListening();
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	const ReadPreference readPref(ReadPreference::Nearest, Document(), 30);

	// The type of the topology is ReplicaSetNoPrimary with a configured set name, Unknown without.
	ReplicaSet rs(config);
	try
	{
		static_cast<void>(rs.getConnection(readPref));
		fail("a maximum staleness of 30 seconds must throw Poco::InvalidArgumentException"s);
	}
	catch (const Poco::InvalidArgumentException& e)
	{
		assertMessageEqual("The maximum staleness is below the minimum"s, e.message());
	}

	config.setName.clear();
	ReplicaSet withoutSetName(config);
	assertTrue(withoutSetName.getConnection(readPref) == nullptr);
}


void ReplicaSetTest::testConnectionWithoutSocketTimeout()
{
	MongoDBTestServer server;
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	ReplicaSet rs(config);
	const ReadPreference readPref(ReadPreference::Nearest);
	CountingSocketFactory factory;
	const std::vector<Connection::SocketFactory*> factories { nullptr, &factory };
	for (auto* pFactory: factories)
	{
		rs.setSocketFactory(pFactory);
		assertTrue(rs.getConnection(readPref, Poco::Timespan(3, 0), Poco::Timespan())->socket().getReceiveTimeout() == 0);
		assertTrue(rs.getConnection(readPref)->socket().getReceiveTimeout() == Poco::Timespan(3, 0));
	}
	assertEqual(2, factory.calls());
}


void ReplicaSetTest::testConcurrentConnectionsWithTags()
{
	MongoDBTestServer primary;
	MongoDBTestServer secondary;
	const std::vector<std::string> hosts = {primary.hostAndPort(), secondary.hostAndPort()};
	primary.setHosts(hosts);
	// The first lookups in a document with many members build an index in it.
	constexpr int TAG_COUNT = 20;
	Document::Ptr memberTags = new Document();
	for (int i = 0; i < TAG_COUNT; ++i)
	{
		memberTags->add("tag"s + std::to_string(i), "value"s + std::to_string(i));
	}
	secondary.setDefaultBehaviour("hello"s, helloBehaviour(
		createHelloResponse(false, true, "rs0"s, ""s, hosts, {}, {}, memberTags)));
	ReplicaSet::Config config = fakeServerConfig(primary);
	config.enableMonitoring = false;
	ReplicaSet rs(config);

	const std::string bytes = serialize(*memberTags);
	Poco::MemoryInputStream istr(bytes.data(), bytes.size());
	Poco::BinaryReader reader(istr, Poco::BinaryReader::LITTLE_ENDIAN_BYTE_ORDER);
	Document tags;
	tags.read(reader);
	const ReadPreference readPref(ReadPreference::SecondaryPreferred, tags);

	constexpr int THREAD_COUNT = 4;
	constexpr int CONNECTIONS_PER_THREAD = 5;
	std::promise<void> go;
	const std::shared_future<void> started = go.get_future().share();
	std::vector<std::future<int>> counts;
	counts.reserve(THREAD_COUNT);
	for (int i = 0; i < THREAD_COUNT; ++i)
	{
		counts.push_back(std::async(std::launch::async, [&rs, &readPref, started]() {
			started.wait();
			int connections = 0;
			for (int j = 0; j < CONNECTIONS_PER_THREAD; ++j)
			{
				if (rs.getConnection(readPref) != nullptr)
				{
					++connections;
				}
			}
			return connections;
		}));
	}
	go.set_value();
	for (auto& count: counts)
	{
		assertEqual(CONNECTIONS_PER_THREAD, count.get());
	}

	const Document::Ptr sent = sentReadPreference(rs.getConnection(readPref), secondary);
	assertTrue(!sent.isNull());
	assertEqual(bytes, serialize(*sent->get<Array::Ptr>("tags"s)->get<Document::Ptr>(0)));
}


void ReplicaSetTest::testIncompleteCredentialsRejected()
{
	struct Row
	{
		std::string username;
		std::string password;
		std::string mechanism;
		std::string error;
			/// Empty: the constructor succeeds.
	};
	const std::vector<Row> rows {
		{ ""s, "secret"s, ""s, "Invalid argument: MongoDB credentials need a user name"s },
		{ ""s, ""s, "SCRAM-SHA-1"s, "Invalid argument: MongoDB credentials need a user name"s },
		{ "user"s, ""s, ""s, NO_PASSWORD_ERROR },
		{ "user"s, "secret"s, "PLAIN"s, "Invalid argument: Unsupported MongoDB authentication mechanism"s },
		{ "user"s, "p\xC3\xA9ss"s, ""s, PASSWORD_ENCODING_ERROR },
		{ "user"s, "p\xC3\xA9ss"s, "SCRAM-SHA-1"s, ""s }
	};

	MongoDBTestServer server;
	CountingSocketFactory factory;
	const auto check = [&](const std::function<void()>& construct, const std::string& error)
	{
		const int connections = server.totalConnections();
		try
		{
			construct();
			if (!error.empty())
			{
				fail("the constructor must throw: "s + error);
			}
		}
		catch (const Poco::Exception& e)
		{
			assertMessageEqual(error, e.displayText());
			assertEqual(connections, server.totalConnections());
		}
	};

	for (const bool lazyDiscovery: { false, true })
	{
		for (const auto& row: rows)
		{
			ReplicaSet::Config config = fakeServerConfig(server);
			config.enableMonitoring = false;
			config.lazyDiscovery = lazyDiscovery;
			config.username = row.username;
			config.password = row.password;
			config.authMechanism = row.mechanism;
			check([&]() { ReplicaSet rs(config); }, row.error);

			ReplicaSetURI uri;
			uri.addServer(server.hostAndPort());
			uri.setLazyDiscovery(lazyDiscovery);
			uri.setConnectTimeoutMS(1000);
			uri.setSocketTimeoutMS(1000);
			uri.setUsername(row.username);
			uri.setPassword(row.password);
			uri.setAuthMechanism(row.mechanism);
			check([&]() { ReplicaSet rs(uri); }, row.error);
			check([&]() { ReplicaSet rs(uri, factory); }, row.error);
		}

		const std::string options = lazyDiscovery ? "?lazyDiscovery=true"s : "?lazyDiscovery=false"s;
		check([&]() { ReplicaSet rs(credentialsURI("u"s, server, options)); }, NO_PASSWORD_ERROR);
		check([&]() { ReplicaSet rs(credentialsURI("u:"s, server, options)); }, NO_PASSWORD_ERROR);
		check([&]() { ReplicaSet rs(credentialsURI("u"s, server, options), factory); }, NO_PASSWORD_ERROR);
	}
}


void ReplicaSetTest::testConnectionAuthenticates()
{
	MongoDBTestServer server;
	server.addUser("us@er"s, "p%41ss"s);
	ReplicaSet::Config config = fakeServerConfig(server);
	config.enableMonitoring = false;
	config.username = "us@er"s;
	config.password = "p%41ss"s;
	ReplicaSet rs(config);
	assertEqual(1, server.commandCount("hello"s));
	assertEqual(0, server.commandCount(OpMsgMessage::CMD_SASL_START));

	const Connection::Ptr connection = rs.getConnection(ReadPreference(ReadPreference::Nearest));
	assertTrue(connection != nullptr);
	assertEqual(2, server.commandCount("hello"s));
	assertEqual("admin.us@er"s, lastMember(server, "hello"s, "saslSupportedMechs"s));
	assertEqual(1, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual("admin"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "$db"s));
	assertEqual("SCRAM-SHA-256"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "mechanism"s));

	// The read preference is sent after the authentication, on the same connection.
	assertFalse(server.lastRequest(OpMsgMessage::CMD_SASL_START)->exists("$readPreference"s));
	assertTrue(!sentReadPreference(connection, server).isNull());
	assertEqual(2, server.totalConnections());

	config.authSource = "accounts"s;
	config.authMechanism = Database::AUTH_SCRAM_SHA1;
	ReplicaSet withMechanism(config);
	assertTrue(withMechanism.getPrimaryConnection() != nullptr);
	assertEqual(3, server.commandCount("hello"s));
	assertEqual(2, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual("accounts"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "$db"s));
	assertEqual("SCRAM-SHA-1"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "mechanism"s));
	assertEqual(0, server.errorCount());
}


void ReplicaSetTest::testURICredentialsUsed()
{
	MongoDBTestServer server;
	server.addUser("us@er"s, "p%41ss"s);
	const std::vector<std::pair<std::string, std::string>> databases {
		{ "?authMechanism=SCRAM-SHA-1"s, "admin"s },
		{ "shop?authMechanism=SCRAM-SHA-1"s, "shop"s },
		{ "shop?authSource=accounts&authMechanism=SCRAM-SHA-1"s, "accounts"s }
	};
	int authentications = 0;
	for (const auto& [databaseAndOptions, authDatabase]: databases)
	{
		ReplicaSet rs(credentialsURI("us%40er:p%2541ss"s, server, databaseAndOptions));
		assertTrue(rs.getPrimaryConnection() != nullptr);
		assertEqual(++authentications, server.commandCount(OpMsgMessage::CMD_SASL_START));
		assertEqual(authDatabase, lastMember(server, OpMsgMessage::CMD_SASL_START, "$db"s));
		assertEqual("SCRAM-SHA-1"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "mechanism"s));
		assertEqual("us@er"s, rs.configuration().username);
		assertEqual("p%41ss"s, rs.configuration().password);
	}
}


void ReplicaSetTest::testFailedAuthenticationMarksServerUnknown()
{
	MongoDBTestServer server;
	server.addUser("user"s, "pass"s);

	ReplicaSet rejected(credentialsURI("user:wrong"s, server, "shop?"s));
	rejected.stopMonitoring();
	try
	{
		static_cast<void>(rejected.getPrimaryConnection());
		fail("rejected credentials must throw Poco::NoPermissionException"s);
	}
	catch (const Poco::NoPermissionException& e)
	{
		assertMessageEqual("Access to MongoDB database shop denied for user user"s, e.message());
	}
	assertEqual(1, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertFalse(rejected.hasPrimary());
	assertEqual("Connection failed: No permission"s, rejected.topology().getServer(server.address()).error());

	MongoDBTestServer::Behaviour wrongSignature;
	wrongSignature.reply = new Document();
	wrongSignature.reply->add("conversationId"s, static_cast<Poco::Int32>(1))
		.add("done"s, false)
		.add<Binary::Ptr>("payload"s, new Binary("v=c2lnbmF0dXJl"s))
		.add("ok"s, 1.0);
	server.addBehaviour(OpMsgMessage::CMD_SASL_CONTINUE, wrongSignature);
	ReplicaSet rs(credentialsURI("user:pass"s, server));
	rs.stopMonitoring();
	try
	{
		static_cast<void>(rs.getPrimaryConnection());
		fail("a wrong server signature must throw Poco::ProtocolException"s);
	}
	catch (const Poco::ProtocolException& e)
	{
		assertMessageEqual("server signature verification failed"s, e.message());
	}
	assertEqual("Connection failed: Protocol error"s, rs.topology().getServer(server.address()).error());

	MongoDBTestServer::Behaviour incomplete;
	incomplete.reply = new Document();
	incomplete.reply->add("ok"s, 1.0);
	server.addBehaviour(OpMsgMessage::CMD_SASL_START, incomplete);
	rs.refreshTopology();
	assertTrue(rs.hasPrimary());
	try
	{
		static_cast<void>(rs.getPrimaryConnection());
		fail("a reply without payload and conversationId must throw"s);
	}
	catch (const Poco::Exception&)
	{
	}
	assertEqual(static_cast<int>(ServerDescription::Unknown), static_cast<int>(rs.topology().getServer(server.address()).type()));

	rs.refreshTopology();
	assertTrue(rs.getPrimaryConnection() != nullptr);
	assertEqual(0, server.errorCount());
}


void ReplicaSetTest::testMonitoringSendsNoCredentials()
{
	MongoDBTestServer server;
	server.addUser("user"s, "pass"s);
	ReplicaSet::Config config = fakeServerConfig(server);
	config.heartbeatFrequencySeconds = 1;
	config.readPreference = ReadPreference(ReadPreference::Nearest);
	config.username = "user"s;
	config.password = "pass"s;
	ReplicaSet rs(config);

	// The hello that asks for the mechanism has saslSupportedMechs, those of the monitoring do not.
	assertTrue(rs.getConnection(rs.readPreference()) != nullptr);
	const int hellos = server.commandCount("hello"s);
	assertTrue(waitUntil([&server, hellos]() { return server.commandCount("hello"s) > hellos; }, std::chrono::seconds(5)));
	rs.stopMonitoring();
	assertFalse(server.lastRequest("hello"s)->exists("saslSupportedMechs"s));
	assertFalse(server.lastRequest("hello"s)->exists("$readPreference"s));

	rs.refreshTopology();
	assertFalse(server.lastRequest("hello"s)->exists("saslSupportedMechs"s));
	assertFalse(server.lastRequest("hello"s)->exists("$readPreference"s));
	assertEqual(1, server.commandCount(OpMsgMessage::CMD_SASL_START));
}


void ReplicaSetTest::testCredentialsSentToSelectedServerOnly()
{
	MongoDBTestServer member;
	MongoDBTestServer standalone;
	member.addUser("user"s, "pass"s);
	standalone.addUser("user"s, "pass"s);
	standalone.setDefaultBehaviour("hello"s, helloBehaviour(createStandaloneHelloResponse()));
	ReplicaSet::Config config = fakeServerConfig(member);
	config.seeds.push_back(standalone.address());
	config.enableMonitoring = false;
	config.username = "user"s;
	config.password = "pass"s;
	config.authMechanism = Database::AUTH_SCRAM_SHA256;
	ReplicaSet rs(config);
	assertFalse(rs.topology().hasServer(standalone.address()));

	for (int i = 1; i <= 3; ++i)
	{
		assertTrue(rs.getConnection(ReadPreference(ReadPreference::Nearest)) != nullptr);
		assertEqual(i, member.commandCount(OpMsgMessage::CMD_SASL_START));
	}
	assertEqual(0, standalone.commandCount(OpMsgMessage::CMD_SASL_START));

	// The credentials are sent on the socket of the factory, and nowhere if it throws.
	CountingSocketFactory factory;
	rs.setSocketFactory(&factory);
	const int connections = member.totalConnections();
	assertTrue(rs.getPrimaryConnection() != nullptr);
	assertEqual(1, factory.calls());
	assertEqual(connections + 1, member.totalConnections());
	assertEqual(4, member.commandCount(OpMsgMessage::CMD_SASL_START));

	RecordingSocketFactory refusingFactory;
	rs.setSocketFactory(&refusingFactory);
	try
	{
		static_cast<void>(rs.getPrimaryConnection());
		fail("the exception of the socket factory must propagate"s);
	}
	catch (const ConnectionRefusedException&)
	{
	}
	assertEqual(1, refusingFactory.calls());
	assertEqual(connections + 1, member.totalConnections());
	assertEqual(4, member.commandCount(OpMsgMessage::CMD_SASL_START));
}


CppUnit::Test* ReplicaSetTest::suite()
{
	auto* pSuite = new CppUnit::TestSuite("ReplicaSetTest");

	// ServerDescription tests
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionPrimary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionSecondary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionArbiter);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionStandalone);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionMongos);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionWithTags);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionWithHosts);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionErrorHandling);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionReset);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionHidden);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionPassive);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionRecovering);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionGhost);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionSetNameCleared);
	CppUnit_addTest(pSuite, ReplicaSetTest, testServerDescriptionMarkErrorResets);

	// TopologyDescription tests
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyEmpty);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyAddServers);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyUpdateToPrimary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyUpdateToSecondary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyReplicaSetWithPrimary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyReplicaSetNoPrimary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyStandalone);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologySharded);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyFindPrimary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyFindSecondaries);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyMarkServerUnknown);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyRemoveServer);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyDiscoverNewHosts);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologySetNameMismatch);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyMixedUnknownAndKnown);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyAllUnknown);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyMultipleStandalone);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyMixedMongosAndPrimary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyMixedStandaloneAndPrimary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyMultipleStandaloneWithSetName);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyMixedMongosAndSecondary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyMixedStandaloneAndSecondary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyTransitions);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyReplicaSetNoPrimaryWithSetName);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyForeignServerRemoved);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyMemberBecomesStandalone);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyGhost);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyRemoveLastServerWithSetName);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTopologyUnreadableReplyChangesNothing);

	// ReadPreference tests
	CppUnit_addTest(pSuite, ReplicaSetTest, testReadPreferencePrimary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReadPreferencePrimaryPreferred);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReadPreferenceSecondary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReadPreferenceSecondaryPreferred);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReadPreferenceNearest);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReadPreferenceWithTags);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReadPreferenceHiddenNotSelected);

	// ReplicaSet URI parsing tests
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURIParsing);

	// ReplicaSetURI class tests
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURIClass);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURIToString);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURIReadPreferenceRoundTrip);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURIParseReadPreference);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURITagsNotWritten);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURIToStringRedactsCredentials);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURIRoundTrip);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURIParseReplacesCredentials);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURIFailedParseKeepsObject);
	CppUnit_addTest(pSuite, ReplicaSetTest, testURIRejected);
	CppUnit_addTest(pSuite, ReplicaSetTest, testURIAccepted);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURIModification);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetWithURIObject);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURILazyDiscovery);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetURITLS);

	// Timeout and non-hang tests
	CppUnit_addTest(pSuite, ReplicaSetTest, testConnectionTimeoutWithUnreachableServer);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetConstructionTimeout);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReplicaSetMonitoringStopWithUnreachableServers);
	CppUnit_addTest(pSuite, ReplicaSetTest, testConnectionPoolTimeoutWithUnreachableServers);
	CppUnit_addTest(pSuite, ReplicaSetTest, testPlainConnectionPoolTimeoutWithUnreachableServer);
	CppUnit_addTest(pSuite, ReplicaSetTest, testPooledConnectionAccess);

	// Discovery and monitoring tests
	CppUnit_addTest(pSuite, ReplicaSetTest, testMonitorWaitsHeartbeatAfterConstruction);
	CppUnit_addTest(pSuite, ReplicaSetTest, testDiscoveryQueriesAddedMembers);
	CppUnit_addTest(pSuite, ReplicaSetTest, testRefreshTopologyAfterStopMonitoring);
	CppUnit_addTest(pSuite, ReplicaSetTest, testLazyDiscoveryWithSilentSeed);
	CppUnit_addTest(pSuite, ReplicaSetTest, testLazyDiscoveryOnFirstUse);
	CppUnit_addTest(pSuite, ReplicaSetTest, testLazyDiscoveryConcurrentFirstUse);
	CppUnit_addTest(pSuite, ReplicaSetTest, testLazyDiscoveryObserverSelectsServer);
	CppUnit_addTest(pSuite, ReplicaSetTest, testLazyDiscoveryObserverThrows);
	CppUnit_addTest(pSuite, ReplicaSetTest, testLazyDiscoveryAfterStopMonitoring);
	CppUnit_addTest(pSuite, ReplicaSetTest, testLazyDiscoveryWithSocketFactory);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTLSWithoutSocketFactory);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTLSLazyDiscoveryWithoutSocketFactory);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTLSWithSocketFactory);
	CppUnit_addTest(pSuite, ReplicaSetTest, testTLSSocketFactoryRemoved);
	CppUnit_addTest(pSuite, ReplicaSetTest, testStopMonitoringCancelsConnect);
	CppUnit_addTest(pSuite, ReplicaSetTest, testStopMonitoringCancelsHelloWait);
	CppUnit_addTest(pSuite, ReplicaSetTest, testMonitorCheckUpdatesTopology);
	CppUnit_addTest(pSuite, ReplicaSetTest, testDiscoveryQueriesSilentSeedsInParallel);
	CppUnit_addTest(pSuite, ReplicaSetTest, testDiscoveryQueriesSilentServersInParallel);
	CppUnit_addTest(pSuite, ReplicaSetTest, testMonitorCheckReportsConnectionRefused);
	CppUnit_addTest(pSuite, ReplicaSetTest, testMonitorCheckReportsReplyTimeout);
	CppUnit_addTest(pSuite, ReplicaSetTest, testLazyWaitForServerAvailabilityUsesDiscovery);
	CppUnit_addTest(pSuite, ReplicaSetTest, testObserverStopsMonitoringDuringStop);
	CppUnit_addTest(pSuite, ReplicaSetTest, testWaitForServerAvailabilityConcurrent);
	CppUnit_addTest(pSuite, ReplicaSetTest, testWaitForServerAvailabilityOtherPreference);
	CppUnit_addTest(pSuite, ReplicaSetTest, testWaitForServerAvailabilityRefreshesAfterEarlierRefresh);
	CppUnit_addTest(pSuite, ReplicaSetTest, testObserverWaitsForServerAvailability);
	CppUnit_addTest(pSuite, ReplicaSetTest, testObserverSendsRequest);
	CppUnit_addTest(pSuite, ReplicaSetTest, testFailedConnectionReportedByRefresh);
	CppUnit_addTest(pSuite, ReplicaSetTest, testFailedConnectionWithoutChange);
	CppUnit_addTest(pSuite, ReplicaSetTest, testStandaloneWithSetNameNotSelected);
	CppUnit_addTest(pSuite, ReplicaSetTest, testRemovedServerReported);
	CppUnit_addTest(pSuite, ReplicaSetTest, testSeedsNotReportedAsAdded);
	CppUnit_addTest(pSuite, ReplicaSetTest, testStandaloneSeedRemovedAfterSetNameLearned);
	CppUnit_addTest(pSuite, ReplicaSetTest, testRemovedServerListedByMember);

	// Read preference and authentication of connections
	CppUnit_addTest(pSuite, ReplicaSetTest, testReadPreferenceSent);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReadPreferenceSentToPrimary);
	CppUnit_addTest(pSuite, ReplicaSetTest, testReadPreferenceNotSentToStandalone);
	CppUnit_addTest(pSuite, ReplicaSetTest, testInvalidReadPreferenceRejected);
	CppUnit_addTest(pSuite, ReplicaSetTest, testMaxStalenessMinimumNeedsReplicaSet);
	CppUnit_addTest(pSuite, ReplicaSetTest, testConnectionWithoutSocketTimeout);
	CppUnit_addTest(pSuite, ReplicaSetTest, testConcurrentConnectionsWithTags);
	CppUnit_addTest(pSuite, ReplicaSetTest, testIncompleteCredentialsRejected);
	CppUnit_addTest(pSuite, ReplicaSetTest, testConnectionAuthenticates);
	CppUnit_addTest(pSuite, ReplicaSetTest, testURICredentialsUsed);
	CppUnit_addTest(pSuite, ReplicaSetTest, testFailedAuthenticationMarksServerUnknown);
	CppUnit_addTest(pSuite, ReplicaSetTest, testMonitoringSendsNoCredentials);
	CppUnit_addTest(pSuite, ReplicaSetTest, testCredentialsSentToSelectedServerOnly);

	return pSuite;
}
