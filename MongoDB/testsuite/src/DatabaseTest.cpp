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
#include <vector>


using namespace Poco::MongoDB;
using namespace std::string_literals;


namespace
{
	const Poco::Timespan CONNECT_TIMEOUT(1, 0);
	const Poco::Timespan SOCKET_TIMEOUT(1, 0);
	const std::string URI_TIMEOUTS("connectTimeoutMS="s + std::to_string(CONNECT_TIMEOUT.totalMilliseconds())
		+ "&socketTimeoutMS="s + std::to_string(SOCKET_TIMEOUT.totalMilliseconds()));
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
			pReply->add("conversationId"s, static_cast<Poco::Int32>(1))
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


	[[nodiscard]] MongoDBTestServer::Behaviour shutdownInProgress()
	{
		MongoDBTestServer::Behaviour behaviour;
		behaviour.reply = MongoDBTestServer::errorReply(91, "ShutdownInProgress"s, "The server is in quiesce mode."s);
		return behaviour;
	}


	[[nodiscard]] MongoDBTestServer::Behaviour generatedReply()
	{
		MongoDBTestServer::Behaviour behaviour;
		behaviour.action = MongoDBTestServer::Action::Generated;
		return behaviour;
	}


	[[nodiscard]] MongoDBTestServer::Behaviour helloWithMechanisms(const std::vector<std::string>& mechanisms)
		/// Replies to hello with the given array saslSupportedMechs.
	{
		MongoDBTestServer::Behaviour behaviour;
		behaviour.reply = new Document;
		Array& array = behaviour.reply->addNewArray("saslSupportedMechs"s);
		for (const auto& mechanism: mechanisms)
			array.add(mechanism);
		behaviour.reply->add("ok"s, 1.0);
		return behaviour;
	}


	[[nodiscard]] std::string lastMember(const MongoDBTestServer& server, const std::string& command, const std::string& name)
		/// Returns the string member name of the last request for the command, or an empty string.
	{
		const Document::Ptr pRequest = server.lastRequest(command);
		return pRequest.isNull() ? std::string() : pRequest->get<std::string>(name, std::string());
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
			static_cast<void>(db.authenticate(connection, "user"s, "pass"s, mechanism));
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
		static_cast<void>(db.authenticate(connection, "user"s, "pass"s, Database::AUTH_SCRAM_SHA256));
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


void DatabaseTest::testAuthenticateEscapesUserName()
{
	for (const std::string& mechanism: { Database::AUTH_SCRAM_SHA1, Database::AUTH_SCRAM_SHA256 })
	{
		MongoDBTestServer server;
		server.addUser("a,b=c"s, "secret"s);
		Connection connection;
		connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
		Database db("admin"s);

		assertTrue (db.authenticate(connection, "a,b=c"s, "secret"s, mechanism));
		assertEqual (1, server.commandCount(OpMsgMessage::CMD_SASL_START));
		assertEqual (2, server.commandCount(OpMsgMessage::CMD_SASL_CONTINUE));

		assertFalse (db.authenticate(connection, "a,b=c"s, "Secret"s, mechanism));
		assertFalse (db.authenticate(connection, "a"s, "secret"s, mechanism));
		assertTrue (connection.isConnected());
		assertEqual (0, server.errorCount());
	}
}


void DatabaseTest::testAuthenticateErrorReplies()
{
	struct Step
	{
		std::string command;
		int repliesBefore;
	};
	const std::vector<Step> steps {
		{ OpMsgMessage::CMD_SASL_START, 0 },
		{ OpMsgMessage::CMD_SASL_CONTINUE, 0 },
		{ OpMsgMessage::CMD_SASL_CONTINUE, 1 }
	};
	MongoDBTestServer::Behaviour errorWithoutDetails;
	errorWithoutDetails.reply = new Document;
	errorWithoutDetails.reply->add("ok"s, 0.0);

	for (const auto& step: steps)
	{
		MongoDBTestServer server;
		server.addUser("user"s, "pass"s);
		Connection connection;
		connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
		Database db("admin"s);

		server.addBehaviour(step.command, generatedReply(), step.repliesBefore);
		server.addBehaviour(step.command, authenticationFailed());
		assertFalse (db.authenticate(connection, "user"s, "pass"s, Database::AUTH_SCRAM_SHA256));

		server.addBehaviour(step.command, generatedReply(), step.repliesBefore);
		server.addBehaviour(step.command, shutdownInProgress());
		try
		{
			static_cast<void>(db.authenticate(connection, "user"s, "pass"s, Database::AUTH_SCRAM_SHA256));
			fail("error reply other than rejected credentials - must throw"s);
		}
		catch (const Poco::ProtocolException& exc)
		{
			assertMessageEqual ("The server is in quiesce mode."s, exc.message());
			assertEqual (91, exc.code());
		}

		server.addBehaviour(step.command, generatedReply(), step.repliesBefore);
		server.addBehaviour(step.command, errorWithoutDetails);
		try
		{
			static_cast<void>(db.authenticate(connection, "user"s, "pass"s, Database::AUTH_SCRAM_SHA256));
			fail("error reply without errmsg and code - must throw"s);
		}
		catch (const Poco::ProtocolException& exc)
		{
			assertMessageEqual ("MongoDB command failed"s, exc.message());
			assertEqual (0, exc.code());
		}

		assertTrue (db.authenticate(connection, "user"s, "pass"s, Database::AUTH_SCRAM_SHA256));
		assertEqual (0, server.errorCount());
	}
}


void DatabaseTest::testAuthenticateNegotiatesMechanism()
{
	MongoDBTestServer server;
	server.addUser("a,b=c"s, "secret"s);
	server.addUser("old"s, "secret"s, { "SCRAM-SHA-1"s });
	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	Database db("accounts"s);

	assertTrue (db.authenticate(connection, "a,b=c"s, "secret"s));
	assertEqual (1, server.commandCount(OpMsgMessage::CMD_HELLO));
	assertEqual ("accounts.a,b=c"s, lastMember(server, OpMsgMessage::CMD_HELLO, "saslSupportedMechs"s));
	assertEqual ("accounts"s, lastMember(server, OpMsgMessage::CMD_HELLO, "$db"s));
	assertEqual ("SCRAM-SHA-256"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "mechanism"s));

	assertTrue (db.authenticate(connection, "old"s, "secret"s));
	assertEqual ("SCRAM-SHA-1"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "mechanism"s));

	// No member for an unknown user.
	const int saslStarts = server.commandCount(OpMsgMessage::CMD_SASL_START);
	assertFalse (db.authenticate(connection, "nobody"s, "secret"s));
	assertEqual (saslStarts + 1, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual ("SCRAM-SHA-1"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "mechanism"s));

	server.addBehaviour(OpMsgMessage::CMD_HELLO, helloWithMechanisms({ "PLAIN"s }));
	assertTrue (db.authenticate(connection, "a,b=c"s, "secret"s));
	assertEqual ("SCRAM-SHA-1"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "mechanism"s));

	server.addBehaviour(OpMsgMessage::CMD_HELLO, helloWithMechanisms({ "PLAIN"s, "SCRAM-SHA-256"s }));
	assertTrue (db.authenticate(connection, "a,b=c"s, "secret"s));
	assertEqual ("SCRAM-SHA-256"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "mechanism"s));
	assertEqual (5, server.commandCount(OpMsgMessage::CMD_HELLO));

	assertTrue (db.authenticate(connection, "a,b=c"s, "secret"s, Database::AUTH_SCRAM_SHA1));
	assertEqual (5, server.commandCount(OpMsgMessage::CMD_HELLO));
	assertEqual (0, server.errorCount());
}


void DatabaseTest::testAuthenticateHelloErrorReply()
{
	MongoDBTestServer server;
	server.addUser("user"s, "pass"s);
	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	Database db("admin"s);

	server.addBehaviour(OpMsgMessage::CMD_HELLO, shutdownInProgress());
	try
	{
		static_cast<void>(db.authenticate(connection, "user"s, "pass"s));
		fail("error reply to hello - must throw"s);
	}
	catch (const Poco::ProtocolException& exc)
	{
		assertMessageEqual ("The server is in quiesce mode."s, exc.message());
		assertEqual (91, exc.code());
	}

	server.addBehaviour(OpMsgMessage::CMD_HELLO, authenticationFailed());
	assertFalse (db.authenticate(connection, "user"s, "pass"s));
	assertEqual (0, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual (0, server.errorCount());
}


void DatabaseTest::testAuthenticateNonASCIIPassword()
{
	const std::string password = "p\xC3\xA9ncil"s;
	MongoDBTestServer server;
	server.addUser("both"s, password);
	server.addUser("old"s, password, { "SCRAM-SHA-1"s });
	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	Database db("admin"s);

	try
	{
		static_cast<void>(db.authenticate(connection, "both"s, password));
		fail("SCRAM-SHA-256 with a non-ASCII password - must throw"s);
	}
	catch (const Poco::NotImplementedException&)
	{
	}
	assertEqual (1, server.commandCount(OpMsgMessage::CMD_HELLO));
	assertEqual (0, server.commandCount(OpMsgMessage::CMD_SASL_START));

	assertTrue (db.authenticate(connection, "old"s, password));
	assertEqual (1, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual (0, server.errorCount());
}


void DatabaseTest::testConnectURIAuthenticates()
{
	MongoDBTestServer server;
	server.addUser("us@er"s, "p%41ss"s);
	Connection::SocketFactory factory;
	const std::string uri = "mongodb://us%40er:p%2541ss@"s + server.hostAndPort() + "/?"s + URI_TIMEOUTS;

	Connection negotiating(uri, factory);
	assertTrue (negotiating.isConnected());
	assertEqual (1, server.commandCount(OpMsgMessage::CMD_HELLO));
	assertEqual ("admin.us@er"s, lastMember(server, OpMsgMessage::CMD_HELLO, "saslSupportedMechs"s));
	assertEqual ("SCRAM-SHA-256"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "mechanism"s));

	Connection withMechanism(uri + "&AuthMechanism=SCRAM-SHA-1"s, factory);
	assertTrue (withMechanism.isConnected());
	assertEqual (1, server.commandCount(OpMsgMessage::CMD_HELLO));
	assertEqual ("SCRAM-SHA-1"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "mechanism"s));

	assertEqual (2, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual (0, server.errorCount());
}


void DatabaseTest::testConnectURIAuthenticationDatabase()
{
	MongoDBTestServer server;
	server.addUser("user"s, "pass"s);
	Connection::SocketFactory factory;
	const std::string uri = "mongodb://user:pass@"s + server.hostAndPort();

	Connection connection(uri + "/?"s + URI_TIMEOUTS, factory);
	assertEqual ("admin"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "$db"s));

	connection.connect(uri + "/shop?"s + URI_TIMEOUTS, factory);
	assertEqual ("shop"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "$db"s));

	connection.connect(uri + "/shop?authSource=user%2Daccounts&"s + URI_TIMEOUTS, factory);
	assertEqual ("user-accounts"s, lastMember(server, OpMsgMessage::CMD_HELLO, "$db"s));
	assertEqual ("user-accounts"s, lastMember(server, OpMsgMessage::CMD_SASL_START, "$db"s));

	// Neither a database nor authSource asks for an authentication.
	connection.connect("mongodb://"s + server.hostAndPort() + "/shop?authSource=accounts&"s + URI_TIMEOUTS, factory);
	assertTrue (connection.isConnected());
	assertEqual (3, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual (0, server.errorCount());
}


void DatabaseTest::testConnectURIFailedAuthenticationDisconnects()
{
	MongoDBTestServer server;
	server.addUser("user"s, "pass"s);
	Connection::SocketFactory factory;
	Connection connection;

	try
	{
		connection.connect("mongodb://user:wrong@"s + server.hostAndPort() + "/?"s + URI_TIMEOUTS, factory);
		fail("rejected credentials - must throw"s);
	}
	catch (const Poco::NoPermissionException& exc)
	{
		assertMessageEqual ("Access to MongoDB database admin denied for user user"s, exc.message());
	}
	assertFalse (connection.isConnected());

	MongoDBTestServer::Behaviour wrongSignature;
	wrongSignature.reply = new Document;
	wrongSignature.reply->add("conversationId"s, static_cast<Poco::Int32>(1))
		.add("done"s, false)
		.add<Binary::Ptr>("payload"s, new Binary("v=c2lnbmF0dXJl"s))
		.add("ok"s, 1.0);
	server.addBehaviour(OpMsgMessage::CMD_SASL_CONTINUE, wrongSignature);
	try
	{
		connection.connect("mongodb://user:pass@"s + server.hostAndPort() + "/?"s + URI_TIMEOUTS, factory);
		fail("wrong server signature - must throw"s);
	}
	catch (const Poco::ProtocolException& exc)
	{
		assertMessageEqual ("server signature verification failed"s, exc.message());
	}
	assertFalse (connection.isConnected());

	server.addBehaviour(OpMsgMessage::CMD_SASL_START, shutdownInProgress());
	try
	{
		connection.connect("mongodb://user:pass@"s + server.hostAndPort() + "/?"s + URI_TIMEOUTS, factory);
		fail("error reply other than rejected credentials - must throw"s);
	}
	catch (const Poco::ProtocolException& exc)
	{
		assertEqual (91, exc.code());
	}
	assertFalse (connection.isConnected());

	connection.connect("mongodb://user:pass@"s + server.hostAndPort() + "/?"s + URI_TIMEOUTS, factory);
	assertTrue (connection.isConnected());
	assertEqual (0, server.errorCount());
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
	CppUnit_addTest(pSuite, DatabaseTest, testAuthenticateEscapesUserName);
	CppUnit_addTest(pSuite, DatabaseTest, testAuthenticateErrorReplies);
	CppUnit_addTest(pSuite, DatabaseTest, testAuthenticateNegotiatesMechanism);
	CppUnit_addTest(pSuite, DatabaseTest, testAuthenticateHelloErrorReply);
	CppUnit_addTest(pSuite, DatabaseTest, testAuthenticateNonASCIIPassword);
	CppUnit_addTest(pSuite, DatabaseTest, testConnectURIAuthenticates);
	CppUnit_addTest(pSuite, DatabaseTest, testConnectURIAuthenticationDatabase);
	CppUnit_addTest(pSuite, DatabaseTest, testConnectURIFailedAuthenticationDisconnects);
	CppUnit_addTest(pSuite, DatabaseTest, testCreateIndexSendsVersionAsV);

	return pSuite;
}
