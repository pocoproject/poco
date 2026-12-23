//
// DatabaseTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "DatabaseTest.h"
#include "MongoDBTestServer.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/Database.h"
#include "Poco/MongoDB/Document.h"
#include "Poco/Timespan.h"
#include <string>


using namespace Poco::MongoDB;
using namespace std::string_literals;


namespace
{
	const Poco::Timespan CONNECT_TIMEOUT(1, 0);
	const Poco::Timespan SOCKET_TIMEOUT(1, 0);
	constexpr unsigned MIN_ITERATIONS = 4096;


	[[nodiscard]] std::string clientNonce(const Document& saslStart)
		/// Returns the r= attribute of the client-first-message "n,,n=<user>,r=<nonce>".
	{
		const std::string payload = saslStart.get<Binary::Ptr>("payload"s)->toRawString();
		const std::string::size_type pos = payload.find(",r="s);
		poco_assert (pos != std::string::npos);
		return payload.substr(pos + 3);
	}


	[[nodiscard]] MongoDBTestServer::Behaviour serverFirstMessage(unsigned iterations, bool extendClientNonce)
		/// Replies to saslStart with a server-first-message that announces the given
		/// iteration count; the server nonce extends the client nonce, or is unrelated.
	{
		MongoDBTestServer::Behaviour behaviour;
		behaviour.replyFor = [iterations, extendClientNonce](const Document& request)
		{
			const std::string nonce = extendClientNonce ? clientNonce(request) + "3rfcNHYJY1ZVvWVs7j"s : "3rfcNHYJY1ZVvWVs7j"s;
			Document::Ptr pReply = new Document;
			pReply->add("conversationId"s, Poco::Int32(1))
				.add("done"s, false)
				.add<Binary::Ptr>("payload"s, new Binary(Poco::format("r=%s,s=c2FsdA==,i=%u", nonce, iterations)))
				.add("ok"s, 1.0);
			return pReply;
		};
		return behaviour;
	}


	[[nodiscard]] MongoDBTestServer::Behaviour authenticationFailed()
	{
		MongoDBTestServer::Behaviour behaviour;
		behaviour.reply = MongoDBTestServer::errorReply(18, "AuthenticationFailed"s, "Authentication failed."s);
		return behaviour;
	}
}


DatabaseTest::DatabaseTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


DatabaseTest::~DatabaseTest() = default;


void DatabaseTest::testSCRAMRefusesLowIterationCount()
{
	for (const std::string& mechanism: { Database::AUTH_SCRAM_SHA1, Database::AUTH_SCRAM_SHA256 })
	{
		MongoDBTestServer server;
		server.addBehaviour(OpMsgMessage::CMD_SASL_START, serverFirstMessage(MIN_ITERATIONS - 1, true));
		server.setDefaultBehaviour(OpMsgMessage::CMD_SASL_CONTINUE, authenticationFailed());

		Connection connection;
		connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
		Database db("admin"s);
		try
		{
			db.authenticate(connection, "user"s, "pass"s, mechanism);
			fail("too few iterations - must throw");
		}
		catch (Poco::ProtocolException& exc)
		{
			assertMessageEqual ("server SCRAM iteration count 4095 is below the minimum of 4096", exc.message());
		}
		assertEqual (1, server.commandCount(OpMsgMessage::CMD_SASL_START));
		assertEqual (0, server.commandCount(OpMsgMessage::CMD_SASL_CONTINUE));
		assertEqual (0, server.errorCount());
	}
}


void DatabaseTest::testSCRAMRefusesForeignServerNonce()
{
	MongoDBTestServer server;
	server.addBehaviour(OpMsgMessage::CMD_SASL_START, serverFirstMessage(MIN_ITERATIONS, false));
	server.setDefaultBehaviour(OpMsgMessage::CMD_SASL_CONTINUE, authenticationFailed());

	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	Database db("admin"s);
	try
	{
		db.authenticate(connection, "user"s, "pass"s, Database::AUTH_SCRAM_SHA256);
		fail("server nonce does not extend the client nonce - must throw");
	}
	catch (Poco::ProtocolException& exc)
	{
		assertMessageEqual ("server SCRAM nonce does not extend the client nonce", exc.message());
	}
	assertEqual (1, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual (0, server.commandCount(OpMsgMessage::CMD_SASL_CONTINUE));
	assertEqual (0, server.errorCount());
}


void DatabaseTest::testSCRAMAcceptsMinimumIterationCount()
{
	MongoDBTestServer server;
	server.addBehaviour(OpMsgMessage::CMD_SASL_START, serverFirstMessage(MIN_ITERATIONS, true));
	server.setDefaultBehaviour(OpMsgMessage::CMD_SASL_CONTINUE, authenticationFailed());

	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	Database db("admin"s);
	assertFalse (db.authenticate(connection, "user"s, "pass"s, Database::AUTH_SCRAM_SHA256));
	assertEqual (1, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual (1, server.commandCount(OpMsgMessage::CMD_SASL_CONTINUE));
	assertEqual (0, server.errorCount());

	Document::Ptr pClientFinal = server.lastRequest(OpMsgMessage::CMD_SASL_CONTINUE);
	assertTrue (!pClientFinal.isNull());
	assertEqual (1, pClientFinal->get<Poco::Int32>("conversationId"s));
	assertTrue (pClientFinal->get<Binary::Ptr>("payload"s)->toRawString().starts_with("c=biws,r="s));
}


void DatabaseTest::testCreateIndexSendsVersionAsV()
{
	MongoDBTestServer server;
	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	Database db("db"s);
	const Database::IndexedFields fields { { "lastname"s, true } };
	const Document::Ptr pResult = db.createIndex(connection, "players"s, fields, "lastname_1"s, 0, 0, 2);
	assertEqual (1, static_cast<int>(pResult->getInteger("ok"s)));

	const Document::Ptr pRequest = server.lastRequest(OpMsgMessage::CMD_CREATE_INDEXES);
	assertTrue (!pRequest.isNull());
	const Array::Ptr pIndexes = pRequest->get<Array::Ptr>("indexes"s, nullptr);
	assertTrue (!pIndexes.isNull());
	const Document::Ptr pIndex = pIndexes->get<Document::Ptr>(0, nullptr);
	assertTrue (!pIndex.isNull());
	assertEqual (2, pIndex->get<Poco::Int32>("v"s, 0));
	assertFalse (pIndex->exists("version"s));
	assertEqual (0, server.errorCount());
}


void DatabaseTest::setUp()
{
}


void DatabaseTest::tearDown()
{
}


CppUnit::Test* DatabaseTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("DatabaseTest"s);

	CppUnit_addTest(pSuite, DatabaseTest, testSCRAMRefusesLowIterationCount);
	CppUnit_addTest(pSuite, DatabaseTest, testSCRAMRefusesForeignServerNonce);
	CppUnit_addTest(pSuite, DatabaseTest, testSCRAMAcceptsMinimumIterationCount);
	CppUnit_addTest(pSuite, DatabaseTest, testCreateIndexSendsVersionAsV);

	return pSuite;
}
