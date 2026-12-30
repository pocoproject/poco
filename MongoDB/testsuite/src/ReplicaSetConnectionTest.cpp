//
// ReplicaSetConnectionTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//

//
// This suite verifies the re-send rules of ReplicaSetConnection, the cursor
// release of OpMsgCursor::kill(), ReplicaSet socket factory dispatch and
// timeouts, the TCP_NODELAY option of Connection sockets, and the checks of the
// first SCRAM message of the server in Database::authenticate(). It needs no real
// MongoDB server: the transport tests
// run against one or two instances of the in-process MongoDBTestServer, whose
// replies are scripted per command (an error reply, no reply at all, a raw byte
// sequence, or a closed connection).
//
// Counting conventions: constructing the ReplicaSet sends one hello per server
// and each topology refresh sends one more, so the expected hello count is the
// number of refreshes plus one. ReplicaSetConnection makes max(serverCount, 5)
// attempts, which is MAX_ATTEMPTS for the topologies used here. CONNECT_TIMEOUT
// and SOCKET_TIMEOUT bound every test that waits for a reply that never comes;
// such a test is named "...AfterNoReply", because the socket timeout surfaces as
// a Poco::IOException from the header read, not as a Poco::TimeoutException.
//


#include "ReplicaSetConnectionTest.h"
#include "MongoDBTestServer.h"
#include "TestDocuments.h"
#include "CppUnit/CppUnitException.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BSON/DocumentView.h"
#include "Poco/BSON/Writer.h"
#include "Poco/BinaryWriter.h"
#include "Poco/Buffer.h"
#include "Poco/Exception.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/Connection.h"
#include "Poco/MongoDB/Database.h"
#include "Poco/MongoDB/MessageHeader.h"
#include "Poco/MongoDB/OpMsgCursor.h"
#include "Poco/MongoDB/OpMsgMessage.h"
#include "Poco/MongoDB/ReadPreference.h"
#include "Poco/MongoDB/ReplicaSet.h"
#include "Poco/MongoDB/ReplicaSetConnection.h"
#include "Poco/MongoDB/ReplicaSetPoolableConnectionFactory.h"
#include "Poco/MongoDB/TopologyDescription.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/ObjectPool.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Timespan.h"
#include "Poco/UUID.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <thread>
#include <vector>


using namespace Poco::MongoDB;
using namespace std::string_literals;


namespace
{
	const int MAX_ATTEMPTS = 5; // ReplicaSetConnection makes max(serverCount, 5) attempts; each refresh adds one hello per server
	const Poco::Timespan CONNECT_TIMEOUT(1, 0);
	const Poco::Timespan SOCKET_TIMEOUT(1, 0);
	const Poco::Timespan LARGE_MESSAGE_TIMEOUT(30, 0); // a slow Debug build under load needs more than SOCKET_TIMEOUT
	const Poco::Int64 CURSOR_ID = 42;
	constexpr Poco::Int32 CURSOR_NOT_FOUND = 43;
	constexpr Poco::Int32 SHUTDOWN_IN_PROGRESS = 91;
	constexpr Poco::Int32 PRIMARY_STEPPED_DOWN = 189;
	constexpr Poco::Int32 NO_SUCH_TRANSACTION = 251;
	// The codes that mean that the member is not the primary, recovers or shuts down.
	constexpr std::array<Poco::Int32, 8> STATE_CHANGE_CODES
		{ SHUTDOWN_IN_PROGRESS, PRIMARY_STEPPED_DOWN, 10058, 10107, 11600, 11602, 13435, 13436 };
	// Network errors between servers do not mean that the member changed its state.
	constexpr std::array<Poco::Int32, 4> NETWORK_ERROR_CODES { 6, 7, 89, 9001 };

	using Action = MongoDBTestServer::Action;
	using Servers = std::vector<MongoDBTestServer*>;

	// Constructing the ReplicaSet sends one hello per server; each topology refresh adds one more per server.
	ReplicaSet::Config makeConfig(const Servers& servers)
	{
		ReplicaSet::Config config;
		for (const auto* server: servers)
			config.seeds.push_back(server->address());
		config.setName = "rs0"s;
		config.enableMonitoring = false;
		config.connectTimeoutSeconds = 1;
		config.socketTimeoutSeconds = 1;
		config.serverReconnectRetries = 0;
		config.serverReconnectDelaySeconds = 0;
		return config;
	}

	class RecordingSocketFactory: public Connection::SocketFactory
		/// Records factory arguments and the returned plain loopback socket.
		/// Leaves socket timeouts unset unless a test supplies one.
	{
	public:
		Poco::Net::StreamSocket createSocket(const std::string& host, int port,
			Poco::Timespan connectTimeout, bool secure) override
		{
			++calls;
			lastHost = host;
			lastPort = port;
			lastConnectTimeout = connectTimeout;
			secureRequested = secure;
			if (fail)
				throw Poco::IOException("Test socket factory failure");

			// Plain loopback transport suffices to test factory dispatch.
			Poco::Net::StreamSocket socket;
			if (connectTimeout > 0)
				socket.connect(Poco::Net::SocketAddress(host, port), connectTimeout);
			else
				socket.connect(Poco::Net::SocketAddress(host, port));
			if (socketTimeout > 0)
			{
				socket.setSendTimeout(socketTimeout);
				socket.setReceiveTimeout(socketTimeout);
			}
			lastSocket = socket;
			return socket;
		}

		int calls = 0;
		std::string lastHost;
		int lastPort = 0;
		Poco::Timespan lastConnectTimeout;
		Poco::Timespan socketTimeout;
		Poco::Net::StreamSocket lastSocket;
		bool secureRequested = false;
		bool fail = false;
	};

	class Fixture
		/// Owns the test servers, the ReplicaSet, the ReplicaSetConnection and the
		/// last reply.
		///
		/// The servers are listening before setup runs, and setup runs before the
		/// ReplicaSet discovers the topology, so a test can decide there what the
		/// initial hello replies say. With more than one server, every server
		/// reports all of them in its hello reply. With configTimeouts, the
		/// connection is built without explicit timeouts and uses the ones the
		/// ReplicaSet is configured with, otherwise socketTimeout.
	{
	public:
		using Setup = std::function<void(const Servers&)>;

		explicit Fixture(std::size_t serverCount = 1,
			ReadPreference::Mode mode = ReadPreference::Primary,
			const Setup& setup = Setup(),
			bool configTimeouts = false,
			Poco::Timespan socketTimeout = SOCKET_TIMEOUT):
			_servers(serverCount)
		{
			std::vector<std::string> hosts;
			for (auto& server: _servers)
			{
				_pointers.push_back(&server);
				hosts.push_back(server.hostAndPort());
			}
			if (serverCount > 1)
			{
				for (auto* server: _pointers)
					server->setHosts(hosts);
			}
			if (setup != nullptr)
				setup(_pointers);

			_replicaSet = std::make_unique<ReplicaSet>(makeConfig(_pointers));
			_connection = configTimeouts
				? std::make_unique<ReplicaSetConnection>(*_replicaSet, ReadPreference(mode))
				: std::make_unique<ReplicaSetConnection>(*_replicaSet,
					ReadPreference(mode), CONNECT_TIMEOUT, socketTimeout);
		}

		MongoDBTestServer& server(std::size_t index = 0) { return *_pointers[index]; }
		ReplicaSet& replicaSet() { return *_replicaSet; }
		ReplicaSetConnection& connection() { return *_connection; }
		OpMsgMessage& response() { return _response; }

		OpMsgMessage& send(OpMsgMessage& request)
			/// Sends request and returns the reply, which stays available after a failure.
		{
			_connection->sendRequest(request, _response);
			return _response;
		}

	private:
		std::vector<MongoDBTestServer> _servers;
		Servers _pointers;
		OpMsgMessage _response;
		std::unique_ptr<ReplicaSet> _replicaSet;
		std::unique_ptr<ReplicaSetConnection> _connection;
	};

	struct Request: public OpMsgMessage
		/// A request with the command name already set.
	{
		explicit Request(const std::string& command,
			const std::string& db = "db"s, const std::string& collection = "c"s):
			OpMsgMessage(db, collection)
		{
			setCommandName(command);
		}
	};

	struct InsertRequest: public Request
		/// An insert of a single document.
	{
		InsertRequest(): Request(OpMsgMessage::CMD_INSERT)
		{
			Document::Ptr doc = new Document();
			doc->add("_id"s, 1);
			addDocument(*doc);
		}
	};

	struct AggregateRequest: public Request
		/// An aggregate over the given pipeline stages.
	{
		explicit AggregateRequest(const std::vector<Document::Ptr>& stages):
			Request(OpMsgMessage::CMD_AGGREGATE)
		{
			Array& pipeline = body().addNewArray("pipeline"s);
			for (const auto& stage: stages)
				pipeline.add(stage);
		}
	};

	Document::Ptr matchStage()
	{
		Document::Ptr stage = new Document();
		stage->addNewDocument("$match"s);
		return stage;
	}

	Document::Ptr outStage()
	{
		Document::Ptr stage = new Document();
		stage->add("$out"s, "x"s);
		return stage;
	}

	Document::Ptr mergeStage()
	{
		Document::Ptr stage = new Document();
		stage->addNewDocument("$merge"s).add("into"s, "x"s);
		return stage;
	}

	void scriptAction(MongoDBTestServer& server, const std::string& command, Action action, int times = 1)
	{
		MongoDBTestServer::Behaviour behaviour;
		behaviour.action = action;
		server.addBehaviour(command, behaviour, times);
	}

	void scriptReply(MongoDBTestServer& server, const std::string& command,
		const Document::Ptr& reply, int times = 1)
	{
		MongoDBTestServer::Behaviour behaviour;
		behaviour.reply = reply;
		server.addBehaviour(command, behaviour, times);
	}

	void scriptError(MongoDBTestServer& server, const std::string& command, Poco::Int32 code,
		const std::string& codeName, const std::string& errmsg = std::string(), int times = 1)
	{
		scriptReply(server, command, MongoDBTestServer::errorReply(code, codeName, errmsg), times);
	}

	[[nodiscard]] Document::Ptr writeReply(Poco::Int32 n)
		/// Returns { ok: 1.0, n }.
	{
		Document::Ptr reply = new Document();
		reply->add("ok"s, 1.0);
		reply->add("n"s, n);
		return reply;
	}

	void addWriteError(Document& reply, Poco::Int32 code)
	{
		Document::Ptr writeError = new Document();
		writeError->add("index"s, static_cast<Poco::Int32>(0));
		writeError->add("code"s, code);
		writeError->add("errmsg"s, "write error"s);
		reply.addNewArray("writeErrors"s).add(writeError);
	}

	void addWriteConcernError(Document& reply, Poco::Int32 code)
	{
		Document& writeConcernError = reply.addNewDocument("writeConcernError"s);
		writeConcernError.add("code"s, code);
		writeConcernError.add("errmsg"s, "write concern error"s);
	}

	void scriptRaw(MongoDBTestServer& server, const std::string& command, const std::string& raw,
		Action action = Action::RawReply)
	{
		MongoDBTestServer::Behaviour behaviour;
		behaviour.action = action;
		behaviour.raw = raw;
		server.addBehaviour(command, behaviour);
	}

	void scriptCursor(MongoDBTestServer& server)
		/// find opens cursor CURSOR_ID with one document; killCursors releases it by default.
	{
		Document::Ptr doc = new Document();
		doc->add("_id"s, 1);
		scriptReply(server, "find"s, MongoDBTestServer::cursorReply("db.c"s, CURSOR_ID, { doc }));

		MongoDBTestServer::Behaviour killed;
		killed.reply = new Document();
		killed.reply->addNewArray("cursorsKilled"s).add(CURSOR_ID);
		killed.reply->add("ok"s, 1.0);
		server.setDefaultBehaviour("killCursors"s, killed);
	}

	void scriptSaslStart(MongoDBTestServer& server, const std::string& serverFirstMessage)
		/// saslStart answers with serverFirstMessage as the first SCRAM message of the server.
	{
		Document::Ptr reply = new Document();
		reply->add("conversationId"s, static_cast<Poco::Int32>(1));
		reply->add("done"s, false);
		reply->add<Binary::Ptr>("payload"s, new Binary(serverFirstMessage));
		reply->add("ok"s, 1.0);
		scriptReply(server, OpMsgMessage::CMD_SASL_START, reply);
	}

	void writeHeader(Poco::BinaryWriter& writer, Poco::Int32 messageLength)
	{
		writer << messageLength << static_cast<Poco::Int32>(0) << static_cast<Poco::Int32>(0)
			<< static_cast<Poco::Int32>(Poco::MongoDB::MessageHeader::OP_MSG);
	}

	[[nodiscard]] std::string bytesOf(const Poco::BSON::Writer& writer)
	{
		const std::span<const char> bytes = writer.bytes();
		return {bytes.data(), bytes.size()};
	}

	[[nodiscard]] std::string rawDocument(Poco::Int32 id, const std::string& data = std::string())
		/// Returns { _id: id, data: data }, without data if it is empty.
	{
		Poco::BSON::Writer writer;
		const std::size_t start = writer.beginDocument();
		writer.appendInt32("_id", id);
		if (!data.empty())
			writer.appendString("data", data);
		writer.endDocument(start);
		return bytesOf(writer);
	}

	[[nodiscard]] std::string rawPipeline(bool withCommand, const std::string& writeStage)
		/// Returns { aggregate: "c", pipeline: [ { $match: {} }, { <writeStage>: "x" } ] },
		/// without aggregate unless withCommand and without the last stage if writeStage is empty.
	{
		Poco::BSON::Writer writer;
		const std::size_t start = writer.beginDocument();
		if (withCommand)
			writer.appendString("aggregate", "c");
		const std::size_t pipeline = writer.beginArray("pipeline");
		const std::size_t match = writer.beginDocument("0");
		writer.endDocument(writer.beginDocument("$match"));
		writer.endDocument(match);
		if (!writeStage.empty())
		{
			const std::size_t stage = writer.beginDocument("1");
			writer.appendString(writeStage, "x");
			writer.endDocument(stage);
		}
		writer.endDocument(pipeline);
		writer.endDocument(start);
		return bytesOf(writer);
	}

	[[nodiscard]] OpMsgMessage rawAggregate(bool viaCommandName, const std::string& writeStage)
		/// Returns an aggregate whose pipeline is appended with appendBody(); without
		/// viaCommandName, the raw body names the command as well.
	{
		OpMsgMessage request("db"s, "c"s);
		if (viaCommandName)
			request.setCommandName(OpMsgMessage::CMD_AGGREGATE);
		request.appendBody(view(rawPipeline(!viaCommandName, writeStage)));
		return request;
	}

	[[nodiscard]] std::string malformedNestedBody(const std::string& name, Poco::BSON::ElementType type)
		/// Returns { <name>: [ "x" ], ok: 1.0 }, or with { "0": "x" } for the type DOCUMENT, whose
		/// string states a length past the end of the nested value: this has a valid frame, its
		/// element is malformed.
	{
		std::ostringstream nested;
		Poco::BinaryWriter nestedWriter(nested, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		nestedWriter << static_cast<Poco::Int32>(14) << '\x02' << '0' << '\0'
			<< static_cast<Poco::Int32>(100) << 'x' << '\0' << '\0';
		nestedWriter.flush();

		Poco::BSON::Writer writer;
		const std::size_t start = writer.beginDocument();
		writer.appendByte(static_cast<char>(type));
		writer.appendRaw({ name.c_str(), name.size() + 1 });
		writer.appendRaw(nested.str());
		writer.appendDouble("ok", 1.0);
		writer.endDocument(start);
		return bytesOf(writer);
	}

	[[nodiscard]] int countElements(const Document::Ptr& body, const std::string& name)
	{
		std::vector<std::string> names;
		body->elementNames(names);
		return static_cast<int>(std::ranges::count(names, name));
	}


	[[nodiscard]] std::string lastElement(const Document::Ptr& body)
		/// Returns the name of the last element of body.
	{
		std::vector<std::string> names;
		body->elementNames(names);
		return names.empty() ? std::string() : names.back();
	}


	void setSecondary(const Servers& servers)
	{
		for (auto* server: servers)
			server->setPrimary(false);
	}


	[[nodiscard]] ReplicaSet::Config makeConfigWithCredentials(MongoDBTestServer& server, const std::string& password)
		/// The server knows the user "user" with the password "pass".
	{
		server.addUser("user"s, "pass"s);
		auto config = makeConfig({&server});
		config.username = "user"s;
		config.password = password;
		config.authMechanism = Database::AUTH_SCRAM_SHA256;
		config.serverReconnectRetries = 1;
		return config;
	}


	[[nodiscard]] Document sessionAndApiElements()
		/// Returns the elements of the first command of a transaction with the Stable API,
		/// and maxTimeMS.
	{
		Document elements;
		elements.addNewDocument("lsid"s).add("id"s, Binary::Ptr(new Binary(Poco::UUID("550e8400-e29b-41d4-a716-446655440000"s))));
		elements.add("txnNumber"s, static_cast<Poco::Int64>(7));
		elements.add("autocommit"s, false);
		elements.add("startTransaction"s, true);
		elements.addNewDocument("readConcern"s).add("level"s, "snapshot"s);
		elements.add("maxTimeMS"s, 500);
		elements.add("apiVersion"s, "1"s);
		elements.add("apiStrict"s, true);
		elements.add("apiDeprecationErrors"s, false);
		return elements;
	}


	[[nodiscard]] std::string differentElement(const Document::Ptr& request, const Document& elements, const std::set<std::string>& repeated)
		/// Returns the name of the first of elements that request does not hold as expected: once,
		/// with the same type and value, if it is in repeated, otherwise not at all; empty if there is none.
	{
		std::vector<std::string> names;
		elements.elementNames(names);
		for (const std::string& name: names)
		{
			if (countElements(request, name) != (repeated.contains(name) ? 1 : 0))
				return name;
			if (repeated.contains(name) && (request->get(name)->type() != elements.get(name)->type() ||
				request->get(name)->toString() != elements.get(name)->toString()))
				return name;
		}
		return {};
	}


	[[nodiscard]] Document::Ptr cursorReplyWithoutNamespace(Poco::Int64 cursorId, bool firstBatch)
	{
		Document::Ptr reply = MongoDBTestServer::cursorReply(std::string(), cursorId, {}, firstBatch);
		reply->get<Document::Ptr>("cursor"s)->remove("ns"s);
		return reply;
	}

	[[nodiscard]] std::vector<Document::Ptr> idBatch(Poco::Int32 first, Poco::Int32 count, const std::string& data = std::string())
		/// Returns count documents { _id: first + i[, data] }.
	{
		std::vector<Document::Ptr> batch;
		for (Poco::Int32 i = first; i < first + count; ++i)
		{
			Document::Ptr doc = new Document();
			doc->add("_id"s, i);
			if (!data.empty())
				doc->add("data"s, data);
			batch.push_back(doc);
		}
		return batch;
	}

	[[nodiscard]] int readCursor(OpMsgCursor& cursor, ReplicaSetConnection& connection)
		/// Counts the documents of all batches with a loop on OpMsgCursor::isActive();
		/// stops after ten calls of next().
	{
		int count = 0;
		OpMsgMessage& response = cursor.next(connection);
		for (int calls = 1; cursor.isActive() && calls < 10; ++calls)
		{
			count += static_cast<int>(response.responseDocuments().size());
			response = cursor.next(connection);
		}
		return count;
	}

	template <class E, class F>
	void expectThrows(F&& function, const std::string& message)
		/// Runs function and requires it to throw E. Any other exception propagates.
	{
		try
		{
			function();
		}
		catch (const E&)
		{
			return;
		}
		throw CppUnit::CppUnitException("fail: "s + message);
	}
}


ReplicaSetConnectionTest::ReplicaSetConnectionTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


ReplicaSetConnectionTest::~ReplicaSetConnectionTest() = default;


void ReplicaSetConnectionTest::setUp()
{
}


void ReplicaSetConnectionTest::tearDown()
{
}


void ReplicaSetConnectionTest::testServerHelloAndPing()
{
	Fixture fx;
	assertTrue(fx.replicaSet().topology().hasPrimary());

	Request request(OpMsgMessage::CMD_PING, "admin"s, ""s);
	assertTrue(fx.send(request).responseOk());
	assertEqual(1, fx.server().commandCount("ping"s));
	assertTrue(fx.server().commandCount("hello"s) >= 1);
	// Nothing threw on the server thread, so the counts above describe the whole exchange.
	assertEqual(0, fx.server().errorCount());
	assertTrue(fx.server().lastError().empty());
}


void ReplicaSetConnectionTest::testScriptedErrorReply()
{
	MongoDBTestServer server;
	scriptError(server, "find"s, 2, "BadValue"s, "bad"s);

	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	Request request(OpMsgMessage::CMD_FIND, "test"s, "coll"s);
	OpMsgMessage response;
	connection.sendRequest(request, response);

	assertFalse(response.responseOk());
	assertEqual(2, response.body().get<Poco::Int32>("code"s, 0));
	assertEqual(1, server.commandCount("find"s));
}


void ReplicaSetConnectionTest::testNoReplyTimesOut()
{
	MongoDBTestServer server;
	scriptAction(server, "find"s, Action::NoReply);

	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, Poco::Timespan(0, 300000));
	Request request(OpMsgMessage::CMD_FIND, "test"s, "coll"s);
	OpMsgMessage response;
	try
	{
		connection.sendRequest(request, response);
		fail("sendRequest must time out"s);
	}
	catch (const Poco::IOException& e)
	{
		assertTrue(dynamic_cast<const Poco::TimeoutException*>(e.nested()) != nullptr);
	}

	assertEqual(1, server.commandCount("find"s));
	assertFalse(connection.isConnected());
}


void ReplicaSetConnectionTest::testCloseConnectionAndStopListening()
{
	MongoDBTestServer server;
	scriptAction(server, "find"s, Action::CloseConnection);

	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	Request request(OpMsgMessage::CMD_FIND, "test"s, "coll"s);
	OpMsgMessage response;
	expectThrows<Poco::IOException>([&]() { connection.sendRequest(request, response); },
		"sendRequest must fail on a closed connection"s);

	server.stopListening();
	Poco::Net::StreamSocket socket;
	try
	{
		socket.connect(server.address(), CONNECT_TIMEOUT);
		fail("connect must be refused"s);
	}
	catch (const Poco::Net::NetException&)
	{
	}
	catch (const Poco::TimeoutException&)
	{
		// On Windows, a refused loopback connect keeps retrying until the timeout instead of failing at once.
	}
}


void ReplicaSetConnectionTest::testPartialMessageDoesNotStall()
{
	MongoDBTestServer server;

	Request ping(OpMsgMessage::CMD_PING, "admin"s, ""s);
	std::ostringstream encoded;
	ping.send(encoded);
	const std::string header = encoded.str().substr(0, 10);

	Poco::Net::StreamSocket stalled;
	stalled.connect(server.address(), CONNECT_TIMEOUT);
	assertEqual(static_cast<int>(header.size()), stalled.sendBytes(header.data(), static_cast<int>(header.size())));

	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	Request request(OpMsgMessage::CMD_PING, "admin"s, ""s);
	OpMsgMessage response;
	connection.sendRequest(request, response);
	assertTrue(response.responseOk());

	// The receive timeout is longer than the server's deadline for incomplete messages.
	stalled.setReceiveTimeout(Poco::Timespan(3, 0));
	char buffer[16];
	try
	{
		assertEqual(0, stalled.receiveBytes(buffer, sizeof(buffer)));
	}
	catch (const Poco::TimeoutException&)
	{
		fail("the server must close a client with an incomplete message"s);
	}
	catch (const Poco::Net::NetException&)
	{
	}
}


void ReplicaSetConnectionTest::testFindServerErrorBounded()
{
	Fixture fx;
	scriptError(fx.server(), "find"s, 6, "HostUnreachable"s, "host unreachable"s, MAX_ATTEMPTS * 4);

	Request request(OpMsgMessage::CMD_FIND);
	try
	{
		fx.send(request);
		fail("sendRequest must stop after the attempt limit"s);
	}
	catch (const Poco::IOException& e)
	{
		assertTrue(e.displayText().find("HostUnreachable"s) != std::string::npos);
	}

	assertEqual(6, fx.response().body().get<Poco::Int32>("code"s, 0));
	assertEqual(MAX_ATTEMPTS, fx.server().commandCount("find"s));
	assertEqual(MAX_ATTEMPTS + 1, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testFindNoReplyBounded()
{
	Fixture fx;
	scriptAction(fx.server(), "find"s, Action::NoReply, MAX_ATTEMPTS + 3);

	Request request(OpMsgMessage::CMD_FIND);
	expectThrows<Poco::IOException>([&]() { fx.send(request); },
		"sendRequest must stop after the attempt limit"s);

	assertEqual(MAX_ATTEMPTS, fx.server().commandCount("find"s));
	assertEqual(MAX_ATTEMPTS + 1, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testFindSucceedsAfterServerErrors()
{
	Fixture fx;
	scriptError(fx.server(), "find"s, 189, "PrimarySteppedDown"s, "primary stepped down"s, MAX_ATTEMPTS - 1);

	Request request(OpMsgMessage::CMD_FIND);
	assertTrue(fx.send(request).responseOk());
	// The successful reply replaces the error replies of the earlier attempts.
	assertFalse(fx.response().body().exists("code"s));
	assertFalse(fx.response().body().exists("errmsg"s));
	assertEqual(MAX_ATTEMPTS, fx.server().commandCount("find"s));
	assertEqual(MAX_ATTEMPTS, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testFindResentAfterNoReply()
{
	Fixture fx;
	scriptAction(fx.server(), "find"s, Action::NoReply);

	Request request(OpMsgMessage::CMD_FIND);
	const int before = fx.server().totalConnections();
	assertTrue(fx.send(request).responseOk());
	assertEqual(2, fx.server().commandCount("find"s));
	assertEqual(2, fx.server().commandCount("hello"s));
	// The first attempt, the refresh hello and the re-send each open a connection.
	assertEqual(before + 3, fx.server().totalConnections());
}


void ReplicaSetConnectionTest::testInsertNotResentAfterNoReply()
{
	Fixture fx;
	scriptAction(fx.server(), "insert"s, Action::NoReply);

	InsertRequest request;
	expectThrows<Poco::IOException>([&]() { fx.send(request); },
		"an insert must not be sent again when no reply arrives"s);

	assertEqual(1, fx.server().commandCount("insert"s));
	assertEqual(2, fx.server().commandCount("hello"s));
	assertFalse(fx.connection().isConnected());
}


void ReplicaSetConnectionTest::testInsertNotResentAfterConnectionClosed()
{
	Fixture fx;
	scriptAction(fx.server(), "insert"s, Action::CloseConnection);

	InsertRequest request;
	expectThrows<Poco::IOException>([&]() { fx.send(request); },
		"an insert must not be sent again after the connection is lost"s);

	assertEqual(1, fx.server().commandCount("insert"s));
	assertEqual(2, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testInsertResentAfterNotWritablePrimary()
{
	// Before discovery: only server 0 is the primary.
	Fixture fx(2, ReadPreference::Primary, [](const Servers& servers) { servers[1]->setPrimary(false); });

	// Monitoring is off, so the topology still has the first server as the primary.
	fx.server(0).setPrimary(false);
	fx.server(1).setPrimary(true);
	scriptError(fx.server(0), "insert"s, 10107, "NotWritablePrimary"s, "not primary"s);

	InsertRequest request;
	assertTrue(fx.send(request).responseOk());
	assertEqual(1, fx.server(0).commandCount("insert"s));
	assertEqual(1, fx.server(1).commandCount("insert"s));
	assertEqual(2, fx.server(0).commandCount("hello"s));
	assertEqual(2, fx.server(1).commandCount("hello"s));
}


void ReplicaSetConnectionTest::testInsertNotResentAfterStateChange()
{
	Fixture fx;
	scriptError(fx.server(), "insert"s, 11602, "InterruptedDueToReplStateChange"s, "state change"s);

	InsertRequest request;
	expectThrows<Poco::IOException>([&]() { fx.send(request); },
		"an insert that may have been executed must not be sent again"s);

	assertEqual(11602, fx.response().body().get<Poco::Int32>("code"s, 0));
	assertEqual(1, fx.server().commandCount("insert"s));
	assertEqual(2, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testWriteErrorsReplyReturned()
{
	Document::Ptr reply = new Document();
	reply->add("ok"s, 1.0);
	reply->add("n"s, 0);
	Document::Ptr writeError = new Document();
	writeError->add("index"s, 0);
	writeError->add("code"s, 11000);
	writeError->add("errmsg"s, "E11000 duplicate key"s);
	reply->addNewArray("writeErrors"s).add(writeError);

	Fixture fx;
	scriptReply(fx.server(), "insert"s, reply);

	InsertRequest request;
	assertTrue(fx.send(request).responseOk());
	assertTrue(fx.response().body().exists("writeErrors"s));
	assertEqual(1, fx.server().commandCount("insert"s));
	assertEqual(1, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testWriteConcernErrorReturned()
{
	Document::Ptr reply = new Document();
	reply->add("ok"s, 1.0);
	reply->add("n"s, 1);
	Document& wce = reply->addNewDocument("writeConcernError"s);
	wce.add("code"s, 64);
	wce.add("codeName"s, "WriteConcernFailed"s);
	wce.add("errmsg"s, "waiting for replication timed out"s);

	Fixture fx;
	scriptReply(fx.server(), "insert"s, reply);

	InsertRequest request;
	assertTrue(fx.send(request).responseOk());
	assertTrue(fx.response().body().exists("writeConcernError"s));
	assertEqual(1, fx.server().commandCount("insert"s));
	assertEqual(1, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testStateChangeInWriteConcernErrorDropsConnection()
{
	Fixture fx;

	int count = 0;
	for (const Poco::Int32 code: STATE_CHANGE_CODES)
	{
		// The reply to a write that a step-down interrupts can have the code in both fields.
		Document::Ptr reply = writeReply(0);
		addWriteError(*reply, code);
		addWriteConcernError(*reply, code);
		scriptReply(fx.server(), "insert"s, reply);
		++count;

		InsertRequest request;
		loop_1_assert(code, fx.send(request).responseOk());
		const Document& body = fx.response().body();
		loop_1_assert(code, body.exists("writeErrors"s));
		loop_1_assert(code, body.get<Document::Ptr>("writeConcernError"s)->get<Poco::Int32>("code"s) == code);
		// Not sent again; one refresh.
		loop_1_assert(code, fx.server().commandCount("insert"s) == count);
		loop_1_assert(code, fx.server().commandCount("hello"s) == count + 1);
		loop_1_assert(code, !fx.connection().isConnected());
	}
}


void ReplicaSetConnectionTest::testStateChangeInWriteConcernErrorOfFailedCommand()
{
	Document::Ptr reply = MongoDBTestServer::errorReply(NO_SUCH_TRANSACTION, "NoSuchTransaction"s);
	addWriteConcernError(*reply, SHUTDOWN_IN_PROGRESS);

	Fixture fx;
	scriptReply(fx.server(), "commitTransaction"s, reply);

	Request request("commitTransaction"s, "admin"s, ""s);
	assertFalse(fx.send(request).responseOk());
	assertEqual(NO_SUCH_TRANSACTION, fx.response().body().get<Poco::Int32>("code"s));
	assertEqual(1, fx.server().commandCount("commitTransaction"s));
	assertEqual(2, fx.server().commandCount("hello"s));
	assertFalse(fx.connection().isConnected());
}


void ReplicaSetConnectionTest::testRequestsAfterStateChangeReachNewPrimary()
{
	// Before discovery: only server 0 is the primary.
	Fixture fx(2, ReadPreference::Primary, [](const Servers& servers) { servers[1]->setPrimary(false); });

	fx.server(0).setPrimary(false);
	fx.server(1).setPrimary(true);
	Document::Ptr reply = writeReply(1);
	addWriteConcernError(*reply, PRIMARY_STEPPED_DOWN);
	scriptReply(fx.server(0), "insert"s, reply);
	// The one-way request gets no reply.
	scriptAction(fx.server(1), "insert"s, Action::NoReply);

	InsertRequest interrupted;
	assertTrue(fx.send(interrupted).responseOk());

	// The former primary would drop a one-way request without a report.
	InsertRequest oneWay;
	fx.connection().sendRequest(oneWay);
	InsertRequest answered;
	assertTrue(fx.send(answered).responseOk());

	// The server reads the requests of a connection in their order, so both have arrived.
	assertEqual(1, fx.server(0).commandCount("insert"s));
	assertEqual(2, fx.server(1).commandCount("insert"s));
	assertEqual(2, fx.server(0).commandCount("hello"s));
	assertEqual(2, fx.server(1).commandCount("hello"s));
}


void ReplicaSetConnectionTest::testStateChangeInWriteErrorsIgnored()
{
	Fixture fx;

	for (const Poco::Int32 code: STATE_CHANGE_CODES)
	{
		Document::Ptr reply = writeReply(0);
		addWriteError(*reply, code);
		scriptReply(fx.server(), "insert"s, reply);

		InsertRequest request;
		loop_1_assert(code, fx.send(request).responseOk());
		loop_1_assert(code, fx.response().body().exists("writeErrors"s));
		loop_1_assert(code, fx.server().commandCount("hello"s) == 1);
		loop_1_assert(code, fx.connection().isConnected());
	}
}


void ReplicaSetConnectionTest::testOtherWriteConcernErrorsKeepConnection()
{
	std::vector<Document::Ptr> replies;
	for (const Poco::Int32 code: NETWORK_ERROR_CODES)
	{
		replies.push_back(writeReply(1));
		addWriteConcernError(*replies.back(), code);
	}
	replies.push_back(writeReply(1));
	replies.back()->addNewDocument("writeConcernError"s).add("errmsg"s, "no code"s);
	replies.push_back(writeReply(1));
	replies.back()->add("writeConcernError"s, "not a document"s);

	Fixture fx;
	int count = 0;
	for (const auto& reply: replies)
	{
		scriptReply(fx.server(), "insert"s, reply);
		++count;

		InsertRequest request;
		loop_1_assert(count, fx.send(request).responseOk());
		loop_1_assert(count, fx.response().body().exists("writeConcernError"s));
		loop_1_assert(count, fx.server().commandCount("insert"s) == count);
		loop_1_assert(count, fx.server().commandCount("hello"s) == 1);
		loop_1_assert(count, fx.connection().isConnected());
	}
}


void ReplicaSetConnectionTest::testUnusableErrorCodeReturned()
{
	// A state-change code in the lower 32 bits.
	constexpr Poco::Int64 tooLarge = (Poco::Int64{1} << 32) + SHUTDOWN_IN_PROGRESS;
	constexpr double outOfRange = 1e300;
	Document::Ptr written = writeReply(1);
	written->addNewDocument("writeConcernError"s).add("code"s, tooLarge);
	Document::Ptr failed = new Document();
	failed->add("ok"s, 0.0);
	failed->add("code"s, outOfRange);

	Fixture fx;
	scriptReply(fx.server(), "insert"s, written);
	scriptRaw(fx.server(), "insert"s,
		opMsg(bodySection(malformedNestedBody("writeConcernError"s, Poco::BSON::ElementType::DOCUMENT))));
	scriptReply(fx.server(), "insert"s, failed);

	// The check of the code must not turn a reply into an exception.
	InsertRequest request;
	assertTrue(fx.send(request).responseOk());
	assertTrue(fx.send(request).responseOk());
	assertFalse(fx.send(request).responseOk());
	assertEqual(3, fx.server().commandCount("insert"s));
	assertEqual(1, fx.server().commandCount("hello"s));
	assertTrue(fx.connection().isConnected());
}


void ReplicaSetConnectionTest::testCursorLostAfterStateChange()
{
	// Before discovery: only server 0 is the primary.
	Fixture fx(2, ReadPreference::Primary, [](const Servers& servers) { servers[1]->setPrimary(false); });
	scriptCursor(fx.server(0));

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertEqual(CURSOR_ID, cursor.cursorID());

	fx.server(0).setPrimary(false);
	fx.server(1).setPrimary(true);
	Document::Ptr reply = writeReply(1);
	addWriteConcernError(*reply, PRIMARY_STEPPED_DOWN);
	scriptReply(fx.server(0), "insert"s, reply);
	scriptError(fx.server(1), "getMore"s, CURSOR_NOT_FOUND, "CursorNotFound"s, "cursor not found"s);
	InsertRequest request;
	assertTrue(fx.send(request).responseOk());

	// The new primary does not have the cursor.
	assertFalse(cursor.next(fx.connection()).responseOk());
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());
	assertEqual(0, fx.server(0).commandCount("getMore"s));
	assertEqual(1, fx.server(1).commandCount("getMore"s));
}


void ReplicaSetConnectionTest::testGetMoreNotResentAfterNoReply()
{
	Fixture fx;
	scriptCursor(fx.server());
	scriptAction(fx.server(), "getMore"s, Action::NoReply);

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);

	OpMsgMessage& first = cursor.next(fx.connection());
	assertTrue(first.responseOk());
	assertEqual(1, static_cast<int>(first.responseDocuments().size()));
	expectThrows<Poco::IOException>([&]() { cursor.next(fx.connection()); },
		"getMore must not be sent again when no reply arrives"s);

	assertEqual(1, fx.server().commandCount("getMore"s));
	assertEqual(2, fx.server().commandCount("hello"s));

	cursor.kill(fx.connection());
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());
}


void ReplicaSetConnectionTest::testGetMoreNotResentAfterNotPrimary()
{
	Fixture fx;
	scriptCursor(fx.server());
	scriptError(fx.server(), "getMore"s, 13435, "NotPrimaryNoSecondaryOk"s, "not primary"s);

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);

	assertTrue(cursor.next(fx.connection()).responseOk());
	expectThrows<Poco::IOException>([&]() { cursor.next(fx.connection()); },
		"getMore must not be sent again"s);

	assertEqual(1, fx.server().commandCount("getMore"s));
	assertEqual(2, fx.server().commandCount("hello"s));

	cursor.kill(fx.connection());
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());
}


void ReplicaSetConnectionTest::testKillCursorsNotResent()
{
	Fixture fx;
	scriptCursor(fx.server());
	scriptAction(fx.server(), "killCursors"s, Action::CloseConnection);

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);

	assertTrue(cursor.next(fx.connection()).responseOk());
	expectThrows<Poco::IOException>([&]() { cursor.kill(fx.connection()); },
		"killCursors must report the connection loss"s);

	assertEqual(1, fx.server().commandCount("killCursors"s));
	assertEqual(2, fx.server().commandCount("hello"s));
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());

	// The cursor is already released, so a second kill() must be a no-op.
	cursor.kill(fx.connection());
	assertEqual(1, fx.server().commandCount("killCursors"s));
}


void ReplicaSetConnectionTest::testKillAcceptsCursorNotFound()
{
	MongoDBTestServer::Behaviour notFound;
	notFound.reply = new Document();
	notFound.reply->addNewArray("cursorsKilled"s);
	notFound.reply->addNewArray("cursorsNotFound"s).add(CURSOR_ID);
	notFound.reply->addNewArray("cursorsAlive"s);
	notFound.reply->addNewArray("cursorsUnknown"s);
	notFound.reply->add("ok"s, 1.0);

	Fixture fx;
	scriptCursor(fx.server());
	fx.server().setDefaultBehaviour("killCursors"s, notFound);

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);

	assertTrue(cursor.next(fx.connection()).responseOk());
	cursor.kill(fx.connection());

	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());
}


void ReplicaSetConnectionTest::testKillWithUnconfirmedReplyReleasesCursor()
{
	MongoDBTestServer::Behaviour unconfirmed;
	unconfirmed.reply = new Document();
	unconfirmed.reply->addNewArray("cursorsKilled"s);
	unconfirmed.reply->addNewArray("cursorsNotFound"s);
	unconfirmed.reply->add("ok"s, 1.0);

	Fixture fx;
	scriptCursor(fx.server());
	fx.server().setDefaultBehaviour("killCursors"s, unconfirmed);

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);

	assertTrue(cursor.next(fx.connection()).responseOk());
	expectThrows<Poco::ProtocolException>([&]() { cursor.kill(fx.connection()); },
		"kill() must report an unconfirmed reply"s);

	assertEqual(1, fx.server().commandCount("killCursors"s));
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());
}


void ReplicaSetConnectionTest::testAggregateWithOutputStageNotResent()
{
	Fixture fx;
	scriptAction(fx.server(), "aggregate"s, Action::CloseConnection, 2);

	AggregateRequest outRequest({ matchStage(), outStage() });
	expectThrows<Poco::IOException>([&]() { fx.send(outRequest); },
		"aggregate with $out must not be sent again"s);

	AggregateRequest mergeRequest({ matchStage(), mergeStage() });
	expectThrows<Poco::IOException>([&]() { fx.send(mergeRequest); },
		"aggregate with $merge must not be sent again"s);

	assertEqual(2, fx.server().commandCount("aggregate"s));
	assertEqual(3, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testAggregateResentAfterConnectionLoss()
{
	Fixture fx;
	scriptAction(fx.server(), "aggregate"s, Action::CloseConnection);

	AggregateRequest request({ matchStage() });
	assertTrue(fx.send(request).responseOk());
	assertEqual(2, fx.server().commandCount("aggregate"s));
	assertEqual(2, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testConnectFailureRetriedOnSecondServer()
{
	Fixture fx(2, ReadPreference::PrimaryPreferred,
		[](const Servers& servers) { servers[1]->setPrimary(false); });
	fx.server(0).stopListening();

	Request request(OpMsgMessage::CMD_FIND);
	assertTrue(fx.send(request).responseOk());
	assertEqual(0, fx.server(0).commandCount("find"s));
	assertEqual(1, fx.server(1).commandCount("find"s));
	assertEqual(1, fx.server(0).commandCount("hello"s));
	assertEqual(1, fx.server(1).commandCount("hello"s));
}


void ReplicaSetConnectionTest::testStaleConnectionFindRecoversInsertFails()
{
	Fixture fx;

	Request find(OpMsgMessage::CMD_FIND);
	assertTrue(fx.send(find).responseOk());

	fx.server().closeConnections();
	int before = fx.server().totalConnections();
	assertTrue(fx.send(find).responseOk());
	// The request written to the closed connection does not reach the server.
	assertEqual(2, fx.server().commandCount("find"s));
	assertEqual(2, fx.server().commandCount("hello"s));
	// The refresh hello and the re-send; the stale connection is reused for the first attempt.
	assertEqual(before + 2, fx.server().totalConnections());

	fx.server().closeConnections();
	before = fx.server().totalConnections();
	InsertRequest insert;
	expectThrows<Poco::IOException>([&]() { fx.send(insert); },
		"an insert must not be sent again on a new connection"s);
	assertEqual(0, fx.server().commandCount("insert"s));
	assertEqual(3, fx.server().commandCount("hello"s));
	// Only the refresh hello; no re-send.
	assertEqual(before + 1, fx.server().totalConnections());
}


void ReplicaSetConnectionTest::testMalformedReplyNotResent()
{
	// messageLength 16 is below the OP_MSG minimum of 20.
	std::ostringstream raw;
	Poco::BinaryWriter writer(raw, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writeHeader(writer, 16);
	writer.flush();

	Fixture fx;
	scriptRaw(fx.server(), "find"s, raw.str());

	Request request(OpMsgMessage::CMD_FIND);
	expectThrows<Poco::DataFormatException>([&]() { fx.send(request); },
		"a malformed reply must be reported"s);

	assertEqual(1, fx.server().commandCount("find"s));
	assertEqual(1, fx.server().commandCount("hello"s));
	// A malformed message makes Connection close the socket.
	assertFalse(fx.connection().isConnected());
}


void ReplicaSetConnectionTest::testUnsupportedElementTypeNotResent()
{
	// Body { x: undefined }: BSON type 0x06 is not implemented by Document::readValue.
	std::ostringstream body;
	Poco::BinaryWriter writer(body, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writer << static_cast<Poco::Int32>(8) << '\x06' << 'x' << '\0' << '\0';
	writer.flush();

	Fixture fx;
	scriptRaw(fx.server(), "find"s, opMsg(bodySection(body.str())));

	Request request(OpMsgMessage::CMD_FIND);
	expectThrows<Poco::NotImplementedException>([&]() { fx.send(request); },
		"an unsupported element type must be reported"s);

	assertEqual(1, fx.server().commandCount("find"s));
	assertEqual(1, fx.server().commandCount("hello"s));
	// NotImplementedException is thrown after the whole reply was read, so the socket stays in sync.
	assertTrue(fx.connection().isConnected());
}


void ReplicaSetConnectionTest::testKillCursorsNotResentAfterNotPrimary()
{
	Fixture fx;
	scriptCursor(fx.server());
	scriptError(fx.server(), "killCursors"s, 13435, "NotPrimaryNoSecondaryOk"s, "not primary"s);

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);

	assertTrue(cursor.next(fx.connection()).responseOk());
	expectThrows<Poco::IOException>([&]() { cursor.kill(fx.connection()); },
		"killCursors must not be sent again"s);

	assertEqual(1, fx.server().commandCount("killCursors"s));
	assertEqual(2, fx.server().commandCount("hello"s));

	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());
}


void ReplicaSetConnectionTest::testNoSuitableServer()
{
	Fixture fx(1, ReadPreference::Primary, [](const Servers& servers) { servers[0]->setPrimary(false); });

	Request request(OpMsgMessage::CMD_FIND);
	try
	{
		fx.send(request);
		fail("sendRequest must fail without a primary"s);
	}
	catch (const Poco::IOException& e)
	{
		assertTrue(e.displayText().find("No suitable server found in replica set"s) != std::string::npos);
	}

	assertEqual(0, fx.server().commandCount("find"s));
	assertEqual(1, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testFindResentAfterNotExecutedReply()
{
	Fixture fx;
	scriptError(fx.server(), "find"s, 13436, "NotPrimaryOrSecondary"s, "not primary or secondary"s);

	Request request(OpMsgMessage::CMD_FIND);
	assertTrue(fx.send(request).responseOk());
	assertEqual(2, fx.server().commandCount("find"s));
	assertEqual(2, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testInsertResentAfterLegacyNotPrimary()
{
	Fixture fx;
	scriptError(fx.server(), "insert"s, 10058, "LegacyNotPrimary"s, "legacy not primary"s);

	InsertRequest request;
	assertTrue(fx.send(request).responseOk());
	assertEqual(2, fx.server().commandCount("insert"s));
	assertEqual(2, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testCountResentAfterNoReply()
{
	Fixture fx;
	scriptAction(fx.server(), "count"s, Action::NoReply);

	Request request(OpMsgMessage::CMD_COUNT);
	const int before = fx.server().totalConnections();
	assertTrue(fx.send(request).responseOk());
	assertEqual(2, fx.server().commandCount("count"s));
	assertEqual(2, fx.server().commandCount("hello"s));
	// The first attempt, the refresh hello and the re-send each open a connection.
	assertEqual(before + 3, fx.server().totalConnections());
}


void ReplicaSetConnectionTest::testNoSuitableServerAfterErrorReply()
{
	Fixture fx;
	scriptError(fx.server(), "find"s, 10107, "NotWritablePrimary"s);
	fx.server().setPrimary(false);

	Request request(OpMsgMessage::CMD_FIND);
	try
	{
		fx.send(request);
		fail("sendRequest must fail when no primary is left"s);
	}
	catch (const Poco::IOException& e)
	{
		assertTrue(e.displayText().find("No suitable server found in replica set"s) != std::string::npos);
		// The error reply that ended the first attempt is nested in it.
		assertTrue(e.nested() != nullptr);
		assertTrue(e.nested()->displayText().find("MongoDB server error"s) != std::string::npos);
	}

	assertEqual(10107, fx.response().body().get<Poco::Int32>("code"s, 0));
	assertEqual(1, fx.server().commandCount("find"s));
	assertEqual(2, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testNoSuitableServerAfterNoReply()
{
	Fixture fx;
	scriptAction(fx.server(), "find"s, Action::NoReply);
	fx.server().setPrimary(false);

	Request request(OpMsgMessage::CMD_FIND);
	try
	{
		fx.send(request);
		fail("sendRequest must fail when no primary is left"s);
	}
	catch (const Poco::IOException& e)
	{
		assertTrue(e.displayText().find("No suitable server found in replica set"s) != std::string::npos);
		assertTrue(e.nested() != nullptr);
		// The lost reply is nested as the I/O failure it is, whatever the socket layer calls it.
		assertTrue(dynamic_cast<const Poco::IOException*>(e.nested()) != nullptr);
	}

	assertEqual(1, fx.server().commandCount("find"s));
	assertEqual(2, fx.server().commandCount("hello"s));
}



void ReplicaSetConnectionTest::testUnlistedErrorReplyReturned()
{
	Fixture fx;
	scriptError(fx.server(), "find"s, 2, "BadValue"s, "bad"s);

	// BadValue is not one of the listed errors, so the reply is returned, not thrown.
	Request request(OpMsgMessage::CMD_FIND);
	assertFalse(fx.send(request).responseOk());
	assertEqual(2, fx.response().body().get<Poco::Int32>("code"s, 0));
	assertEqual(1, fx.server().commandCount("find"s));
	// No re-send and no topology refresh.
	assertEqual(1, fx.server().commandCount("hello"s));
	assertTrue(fx.connection().isConnected());
}


void ReplicaSetConnectionTest::testCodelessErrorReplyReturned()
{
	Document::Ptr reply = new Document();
	reply->add("ok"s, 0.0);
	reply->add("errmsg"s, "no code"s);

	Fixture fx;
	scriptReply(fx.server(), "find"s, reply);

	// A failed reply without a code cannot be classified, so it is returned as it is.
	Request request(OpMsgMessage::CMD_FIND);
	assertFalse(fx.send(request).responseOk());
	assertFalse(fx.response().body().exists("code"s));
	assertEqual(1, fx.server().commandCount("find"s));
	// No re-send and no topology refresh.
	assertEqual(1, fx.server().commandCount("hello"s));
	assertTrue(fx.connection().isConnected());
}


void ReplicaSetConnectionTest::testCursorRequestsCarryCursorId()
{
	Fixture fx;
	scriptCursor(fx.server());
	scriptReply(fx.server(), "getMore"s, MongoDBTestServer::cursorReply("db.c"s, 0, {}, false));

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertTrue(cursor.next(fx.connection()).responseOk());

	// getMore names the cursor the find reply opened.
	const Document::Ptr getMore = fx.server().lastRequest("getMore"s);
	assertTrue(!getMore.isNull());
	assertEqual(CURSOR_ID, getMore->get<Poco::Int64>("getMore"s, 0));

	// A second cursor, because the reply with id 0 released the first one.
	scriptCursor(fx.server());
	OpMsgCursor second("db"s, "c"s);
	second.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertTrue(second.next(fx.connection()).responseOk());
	second.kill(fx.connection());

	// killCursors names that cursor and no other.
	const Document::Ptr killCursors = fx.server().lastRequest("killCursors"s);
	assertTrue(!killCursors.isNull());
	const Array::Ptr cursors = killCursors->get<Array::Ptr>("cursors"s, nullptr);
	assertTrue(!cursors.isNull());
	assertEqual(1, static_cast<int>(cursors->size()));
	assertEqual(CURSOR_ID, cursors->get<Poco::Int64>(0, -1));
}


void ReplicaSetConnectionTest::testAttemptBoundScalesWithServerCount()
{
	// Six servers allow six attempts; the floor of five alone would allow five.
	const std::size_t serverCount = 6;
	Fixture fx(serverCount, ReadPreference::Nearest,
		[](const Servers& servers)
		{
			for (auto* server: servers)
				server->setPrimary(false);
		});
	for (std::size_t i = 0; i < serverCount; ++i)
		scriptError(fx.server(i), "find"s, 6, "HostUnreachable"s, "host unreachable"s, 8);

	Request request(OpMsgMessage::CMD_FIND);
	expectThrows<Poco::IOException>([&]() { fx.send(request); },
		"sendRequest must stop after the attempt limit"s);

	// Every attempt reached one of the servers, wherever selection sent it.
	int attempts = 0;
	for (std::size_t i = 0; i < serverCount; ++i)
		attempts += fx.server(i).commandCount("find"s);
	assertEqual(static_cast<int>(serverCount), attempts);
}


void ReplicaSetConnectionTest::testSafeReadsResentAndOtherCommandsNot()
{
	Fixture fx;

	const std::vector<std::string> safeReads {
		"find"s, "count"s, "distinct"s, "listCollections"s, "listIndexes"s, "listDatabases"s,
		"explain"s, "hello"s, "isMaster"s, "ismaster"s, "ping"s, "buildInfo"s
	};
	for (const auto& command: safeReads)
	{
		scriptAction(fx.server(), command, Action::CloseConnection);
		const int before = fx.server().commandCount(command);
		Request request(command);
		// A read without side effects is sent again after the connection is lost.
		if (!fx.send(request).responseOk())
			fail("a safe read must succeed after the connection was closed: "s + command);
		// The lost attempt and the re-send; for hello the refresh in between sends one more.
		const int expected = before + (command == "hello"s ? 3 : 2);
		if (fx.server().commandCount(command) != expected)
			fail("a safe read must be sent again: "s + command);
	}

	const std::vector<std::string> otherCommands { "update"s, "delete"s, "findAndModify"s };
	for (const auto& command: otherCommands)
	{
		scriptAction(fx.server(), command, Action::CloseConnection);
		Request request(command);
		// A command that may already have been executed is reported instead.
		expectThrows<Poco::IOException>([&]() { fx.send(request); },
			"a command with side effects must not be sent again: "s + command);
		if (fx.server().commandCount(command) != 1)
			fail("a command with side effects must be sent once: "s + command);
	}
}


void ReplicaSetConnectionTest::testCursorFollowsResentFind()
{
	Fixture fx(2, ReadPreference::PrimaryPreferred,
		[](const Servers& servers) { servers[1]->setPrimary(false); });

	// The ping opens the connection to the primary, which then stops answering.
	Request ping(OpMsgMessage::CMD_PING, "admin"s, ""s);
	assertTrue(fx.send(ping).responseOk());
	fx.server(0).stopListening();
	scriptAction(fx.server(0), "find"s, Action::CloseConnection);
	scriptCursor(fx.server(1));
	scriptReply(fx.server(1), "getMore"s, MongoDBTestServer::cursorReply("db.c"s, CURSOR_ID, {}, false));

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	// The find is re-sent to the secondary once the refresh marks the primary unknown.
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertTrue(cursor.next(fx.connection()).responseOk());
	cursor.kill(fx.connection());

	// The cursor stays on the server that opened it.
	assertEqual(1, fx.server(0).commandCount("find"s));
	assertEqual(0, fx.server(0).commandCount("getMore"s));
	assertEqual(0, fx.server(0).commandCount("killCursors"s));
	assertEqual(1, fx.server(1).commandCount("find"s));
	assertEqual(1, fx.server(1).commandCount("getMore"s));
	assertEqual(1, fx.server(1).commandCount("killCursors"s));

	// Both follow-up requests name the cursor that server 1 opened.
	const Document::Ptr getMore = fx.server(1).lastRequest("getMore"s);
	assertTrue(!getMore.isNull());
	assertEqual(CURSOR_ID, getMore->get<Poco::Int64>("getMore"s, 0));
	const Document::Ptr killCursors = fx.server(1).lastRequest("killCursors"s);
	assertTrue(!killCursors.isNull());
	const Array::Ptr cursors = killCursors->get<Array::Ptr>("cursors"s, nullptr);
	assertTrue(!cursors.isNull());
	assertEqual(CURSOR_ID, cursors->get<Poco::Int64>(0, -1));
}


void ReplicaSetConnectionTest::testGetMoreCursorNotFoundReturned()
{
	Fixture fx;
	scriptCursor(fx.server());
	scriptError(fx.server(), "getMore"s, 43, "CursorNotFound"s, "cursor not found"s);

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertTrue(cursor.next(fx.connection()).responseOk());

	// CursorNotFound is not a listed error, so next() returns the reply instead of throwing.
	assertFalse(cursor.next(fx.connection()).responseOk());
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());
	// The error reply is the last batch: the next call sends nothing and ends the cursor.
	assertTrue(cursor.isActive());
	assertFalse(cursor.next(fx.connection()).responseOk());
	assertFalse(cursor.isActive());
	assertEqual(1, fx.server().commandCount("getMore"s));

	// The cursor is already released, so kill() sends nothing.
	cursor.kill(fx.connection());
	assertEqual(0, fx.server().commandCount("killCursors"s));
	// The connection was kept, so there was no refresh.
	assertEqual(1, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testCursorSingleBatchNotResent()
{
	Fixture fx;
	scriptReply(fx.server(), "find"s, MongoDBTestServer::cursorReply("db.c"s, 0, idBatch(0, 3)));

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertEqual(3, readCursor(cursor, fx.connection()));
	assertFalse(cursor.isActive());
	assertEqual(1, fx.server().commandCount("find"s));
}


void ReplicaSetConnectionTest::testCursorLastBatchProcessed()
{
	Fixture fx;
	scriptCursor(fx.server());
	scriptReply(fx.server(), "getMore"s, MongoDBTestServer::cursorReply("db.c"s, 0, idBatch(2, 2), false));

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertEqual(3, readCursor(cursor, fx.connection()));
	assertFalse(cursor.isActive());
	assertEqual(1, fx.server().commandCount("find"s));
	assertEqual(1, fx.server().commandCount("getMore"s));
}


void ReplicaSetConnectionTest::testCursorRunsNewQueryAfterEnd()
{
	Fixture fx;
	scriptReply(fx.server(), "find"s, MongoDBTestServer::cursorReply("db.c"s, 0, idBatch(0, 3)), 4);

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertEqual(3, readCursor(cursor, fx.connection()));
	assertTrue(cursor.query().commandName().empty());

	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertEqual(3, readCursor(cursor, fx.connection()));
	assertEqual(2, fx.server().commandCount("find"s));

	// kill() after the last batch ends the cursor as the next call of next() would.
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertTrue(cursor.next(fx.connection()).responseOk());
	cursor.kill(fx.connection());
	assertFalse(cursor.isActive());
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertEqual(3, readCursor(cursor, fx.connection()));
	assertEqual(4, fx.server().commandCount("find"s));
	assertEqual(0, fx.server().commandCount("killCursors"s));
}


void ReplicaSetConnectionTest::testCursorRunsNewQueryAfterLastBatch()
{
	Fixture fx;
	scriptCursor(fx.server());
	scriptReply(fx.server(), "getMore"s, MongoDBTestServer::cursorReply("db.c"s, 0, idBatch(2, 2), false));
	scriptReply(fx.server(), "find"s, MongoDBTestServer::cursorReply("db.c"s, 0, idBatch(0, 3)), 2);

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());

	// The command is set before the call of next() that would end the cursor: after the last
	// getMore, then after a single batch.
	for (Poco::Int32 limit: { 3, 4 })
	{
		cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
		cursor.query().body().add("limit"s, limit);
		assertEqual(3, static_cast<int>(cursor.next(fx.connection()).responseDocuments().size()));
		const Document::Ptr find = fx.server().lastRequest("find"s);
		assertTrue(!find.isNull());
		assertEqual(limit, find->get<Poco::Int32>("limit"s, 0));
		// The query that was sent stays readable until the next call.
		assertEqual(limit, cursor.query().body().get<Poco::Int32>("limit"s, 0));
	}

	assertTrue(cursor.isActive());
	assertTrue(cursor.next(fx.connection()).bodyView().empty());
	assertFalse(cursor.isActive());
	assertTrue(cursor.query().body().empty());
	assertEqual(3, fx.server().commandCount("find"s));
	assertEqual(1, fx.server().commandCount("getMore"s));
}


void ReplicaSetConnectionTest::testCursorKillWithoutBatch()
{
	Connection closed;
	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	expectThrows<Poco::IOException>([&]() { cursor.next(closed); },
		"next() must fail on a closed connection"s);
	assertTrue(cursor.isActive());

	// kill() sends nothing, so it does not throw.
	cursor.kill(closed);
	assertFalse(cursor.isActive());
	assertTrue(cursor.next(closed).bodyView().empty());
}


void ReplicaSetConnectionTest::testOneWayRequestDelivered()
{
	Fixture fx;

	InsertRequest request;
	fx.connection().sendRequest(request);

	// A one-way request is not answered, so its arrival shows only in the server's count.
	for (int i = 0; i < 200 && fx.server().commandCount("insert"s) < 1; ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	assertEqual(1, fx.server().commandCount("insert"s));
	assertEqual(1, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testReadResponseWithoutConnection()
{
	Fixture fx;

	// Nothing was sent yet, so no connection can carry a reply.
	expectThrows<Poco::IOException>([&]() { fx.connection().readResponse(fx.response()); },
		"readResponse must fail without a connection"s);
	assertEqual(0, fx.server().commandCount("ping"s));
	assertEqual(1, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testReconnectAfterConnectionClosed()
{
	Fixture fx;
	Request ping(OpMsgMessage::CMD_PING, "admin"s, ""s);
	assertTrue(fx.send(ping).responseOk());

	fx.server().closeConnections();
	const int before = fx.server().totalConnections();

	// reconnect() selects a server again and opens a connection to it.
	fx.connection().reconnect();
	assertTrue(fx.connection().isConnected());

	// The second ping travels over the new connection, which the server has accepted by then.
	assertTrue(fx.send(ping).responseOk());
	assertEqual(2, fx.server().commandCount("ping"s));
	assertEqual(before + 1, fx.server().totalConnections());
}


void ReplicaSetConnectionTest::testKillWithForeignIdReleasesCursor()
{
	MongoDBTestServer::Behaviour foreign;
	foreign.reply = new Document();
	foreign.reply->addNewArray("cursorsKilled"s).add(CURSOR_ID + 1);
	foreign.reply->addNewArray("cursorsNotFound"s);
	foreign.reply->add("ok"s, 1.0);

	Fixture fx;
	scriptCursor(fx.server());
	fx.server().setDefaultBehaviour("killCursors"s, foreign);

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertTrue(cursor.next(fx.connection()).responseOk());

	// A reply that confirms another cursor does not confirm this one.
	expectThrows<Poco::ProtocolException>([&]() { cursor.kill(fx.connection()); },
		"kill() must report a reply that names another cursor"s);
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());
	assertEqual(1, fx.server().commandCount("killCursors"s));
}


void ReplicaSetConnectionTest::testFindResentAfterNoReplyWithConfigTimeouts()
{
	// No explicit timeouts: the configured socket timeout must end the first attempt.
	Fixture fx(1, ReadPreference::Primary, Fixture::Setup(), true);
	scriptAction(fx.server(), "find"s, Action::NoReply);

	Request request(OpMsgMessage::CMD_FIND);
	assertTrue(fx.send(request).responseOk());
	assertEqual(2, fx.server().commandCount("find"s));
	assertEqual(2, fx.server().commandCount("hello"s));
}


void ReplicaSetConnectionTest::testSocketTimeoutFallsBackToConfig()
{
	Fixture fx;
	// The three-argument constructor leaves the socket timeout at 0, which must
	// fall back to the configured one instead of leaving the attempt unbounded.
	ReplicaSetConnection connection(fx.replicaSet(), ReadPreference(ReadPreference::Primary), CONNECT_TIMEOUT);
	scriptAction(fx.server(), "find"s, Action::NoReply);

	std::mutex mutex;
	std::condition_variable finished;
	bool done = false;
	bool watchdogFired = false;
	// Without the fallback the first attempt never returns; closing the connection
	// turns that into an exception, so the test fails instead of hanging.
	std::thread watchdog([&]()
	{
		std::unique_lock lock(mutex);
		if (!finished.wait_for(lock, std::chrono::seconds(4), [&done]() { return done; }))
		{
			watchdogFired = true;
			fx.server().closeConnections();
		}
	});

	Request request(OpMsgMessage::CMD_FIND);
	OpMsgMessage response;
	std::exception_ptr failure;
	try
	{
		connection.sendRequest(request, response);
	}
	catch (...)
	{
		failure = std::current_exception();
	}

	{
		std::scoped_lock lock(mutex);
		done = true;
	}
	finished.notify_one();
	watchdog.join();

	if (failure != nullptr)
		std::rethrow_exception(failure);
	// The configured socket timeout ended the first attempt, not the watchdog.
	assertFalse(watchdogFired);
	assertTrue(response.responseOk());
	assertEqual(2, fx.server().commandCount("find"s));
}


void ReplicaSetConnectionTest::testHandBuiltBodyClassifiedByFirstElement()
{
	Fixture fx;
	scriptAction(fx.server(), "find"s, Action::CloseConnection);
	scriptAction(fx.server(), "update"s, Action::CloseConnection);

	// Without setCommandName() the first body element names the command.
	OpMsgMessage find("db"s, "c"s);
	find.body().add("find"s, "c"s);
	assertTrue(fx.send(find).responseOk());
	assertEqual(2, fx.server().commandCount("find"s));

	OpMsgMessage update("db"s, "c"s);
	update.body().add("update"s, "c"s);
	expectThrows<Poco::IOException>([&]() { fx.send(update); },
		"a hand-built update must not be sent again"s);
	assertEqual(1, fx.server().commandCount("update"s));
}


void ReplicaSetConnectionTest::testRawInsertDelivered()
{
	constexpr int documents = 1000;
	Fixture fx;

	Request request(OpMsgMessage::CMD_INSERT);
	for (Poco::Int32 i = 0; i < documents; ++i)
		request.addDocument(view(rawDocument(i)));
	assertTrue(fx.send(request).responseOk());

	const Document::Vector received = fx.server().lastDocuments("insert"s);
	assertEqual(documents, static_cast<int>(received.size()));
	for (Poco::Int32 i = 0; i < documents; ++i)
		assertEqual(i, received[static_cast<std::size_t>(i)]->get<Poco::Int32>("_id"s));
}


void ReplicaSetConnectionTest::testRawFindReplyViews()
{
	Fixture fx;
	scriptReply(fx.server(), "find"s, MongoDBTestServer::cursorReply("db.c"s, 0, idBatch(0, 3)));

	Request request(OpMsgMessage::CMD_FIND);
	const OpMsgMessage& reply = fx.send(request);
	assertTrue(reply.responseOk());
	const std::span<const Poco::BSON::DocumentView> views = reply.documentViews();
	assertEqual(3, static_cast<int>(views.size()));
	for (Poco::Int32 i = 0; i < 3; ++i)
		assertEqual(i, views[static_cast<std::size_t>(i)].get<Poco::Int32>("_id"));
}


void ReplicaSetConnectionTest::testRawAggregateWithOutputStageNotResent()
{
	Fixture fx;
	int sent = 0;
	for (const bool viaCommandName: { true, false })
	{
		for (const std::string& stage: { "$out"s, "$merge"s })
		{
			scriptAction(fx.server(), "aggregate"s, Action::CloseConnection);
			OpMsgMessage closed = rawAggregate(viaCommandName, stage);
			expectThrows<Poco::IOException>([&]() { fx.send(closed); },
				"a raw aggregate with "s + stage + " must not be sent again after the connection is lost"s);

			scriptError(fx.server(), "aggregate"s, 11602, "InterruptedDueToReplStateChange"s);
			OpMsgMessage failover = rawAggregate(viaCommandName, stage);
			expectThrows<Poco::IOException>([&]() { fx.send(failover); },
				"a raw aggregate with "s + stage + " must not be sent again after a state change"s);

			sent += 2;
			assertEqual(sent, fx.server().commandCount("aggregate"s));
		}
	}
}


void ReplicaSetConnectionTest::testRawAggregateWithoutOutputStageResent()
{
	Fixture fx;
	int sent = 0;
	for (const bool viaCommandName: { true, false })
	{
		scriptAction(fx.server(), "aggregate"s, Action::CloseConnection);
		OpMsgMessage closed = rawAggregate(viaCommandName, ""s);
		assertTrue(fx.send(closed).responseOk());

		scriptError(fx.server(), "aggregate"s, 11602, "InterruptedDueToReplStateChange"s);
		OpMsgMessage failover = rawAggregate(viaCommandName, ""s);
		assertTrue(fx.send(failover).responseOk());

		sent += 4;
		assertEqual(sent, fx.server().commandCount("aggregate"s));
	}
}


void ReplicaSetConnectionTest::testResendPolicyReadsBodyOfThisCall()
{
	Fixture fx(2, ReadPreference::PrimaryPreferred,
		[](const Servers& servers) { servers[1]->setPrimary(false); });

	// Sent as a find first, so that the message still holds the find body until it is sent again.
	Request request(OpMsgMessage::CMD_FIND);
	Connection direct;
	direct.connect(fx.server(1).address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	OpMsgMessage response;
	direct.sendRequest(request, response);
	assertTrue(response.responseOk());

	request.setCommandName(OpMsgMessage::CMD_AGGREGATE);
	request.appendBody(view(rawPipeline(false, "$out"s)));

	// The first attempt fails in server selection, the second after sending.
	fx.server(0).stopListening();
	scriptAction(fx.server(1), "aggregate"s, Action::CloseConnection);
	expectThrows<Poco::IOException>([&]() { fx.send(request); },
		"an aggregate with $out must not be sent again"s);
	assertEqual(0, fx.server(0).commandCount("aggregate"s));
	assertEqual(1, fx.server(1).commandCount("aggregate"s));
}


void ReplicaSetConnectionTest::testRejectedRequestLeavesConnectionOpen()
{
	Fixture fx;
	Request ping(OpMsgMessage::CMD_PING, "admin"s, ""s);
	assertTrue(fx.send(ping).responseOk());
	const int connections = fx.server().totalConnections();

	Request oneWayPing(OpMsgMessage::CMD_PING, "admin"s, ""s);
	expectThrows<Poco::InvalidArgumentException>([&]() { fx.connection().sendRequest(oneWayPing); },
		"a one-way request must be a write command"s);

	// The raw writeConcern conflicts with the one that a one-way request adds.
	InsertRequest insert;
	Poco::BSON::Writer& writer = insert.bodyWriter();
	const std::size_t writeConcern = writer.beginDocument("writeConcern");
	writer.appendInt32("w", 1);
	writer.endDocument(writeConcern);
	expectThrows<Poco::InvalidArgumentException>([&]() { fx.connection().sendRequest(insert); },
		"a one-way request with its own writeConcern must be rejected"s);

	assertTrue(fx.connection().isConnected());
	assertTrue(fx.send(ping).responseOk());
	assertEqual(2, fx.server().commandCount("ping"s));
	assertEqual(0, fx.server().commandCount("insert"s));
	assertEqual(connections, fx.server().totalConnections());
}


void ReplicaSetConnectionTest::testOneWayRequestWithResponseNotSent()
{
	Fixture fx;
	Request ping(OpMsgMessage::CMD_PING, "admin"s, ""s);
	assertTrue(fx.send(ping).responseOk());
	const int connections = fx.server().totalConnections();

	OpMsgMessage oneWayPing("admin"s, ""s, OpMsgMessage::MSG_MORE_TO_COME);
	oneWayPing.setCommandName(OpMsgMessage::CMD_PING);
	expectThrows<Poco::InvalidArgumentException>([&]() { fx.send(oneWayPing); },
		"a one-way request must be rejected with a response"s);
	assertTrue(fx.response().bodyView().empty());

	assertTrue(fx.connection().isConnected());
	assertTrue(fx.send(ping).responseOk());
	assertEqual(2, fx.server().commandCount("ping"s));
	assertEqual(1, fx.server().commandCount("hello"s));
	assertEqual(connections, fx.server().totalConnections());
}


void ReplicaSetConnectionTest::testLargeRequestAndReply()
{
	// 20 documents of 1 MiB each: the message is larger than BSON_MAX_DOCUMENT_SIZE
	// and needs many partial receives.
	constexpr int documents = 20;
	const std::string data(1024 * 1024, 'x');
	Fixture fx(1, ReadPreference::Primary, Fixture::Setup(), false, LARGE_MESSAGE_TIMEOUT);

	Request insert(OpMsgMessage::CMD_INSERT);
	for (Poco::Int32 i = 0; i < documents; ++i)
		insert.addDocument(view(rawDocument(i, data)));
	assertTrue(fx.send(insert).responseOk());
	const Document::Vector received = fx.server().lastDocuments("insert"s);
	assertEqual(documents, static_cast<int>(received.size()));
	assertTrue(received.back()->get<std::string>("data"s) == data);

	scriptReply(fx.server(), "find"s, MongoDBTestServer::cursorReply("db.c"s, 0, idBatch(0, documents, data)));

	Request find(OpMsgMessage::CMD_FIND);
	const OpMsgMessage& reply = fx.send(find);
	assertTrue(reply.responseOk());
	const std::shared_ptr<const Poco::Buffer<char>> replyBytes = reply.receivedBytes();
	assertTrue(replyBytes != nullptr);
	assertTrue(replyBytes->size() > static_cast<std::size_t>(documents) * data.size());
	const std::span<const Poco::BSON::DocumentView> views = reply.documentViews();
	assertEqual(documents, static_cast<int>(views.size()));
	assertEqual(documents - 1, views.back().get<Poco::Int32>("_id"));
	assertTrue(views.back().get<std::string_view>("data") == data);
}


void ReplicaSetConnectionTest::testTruncatedReplyNotResent()
{
	// The header states 100 bytes; the server closes the connection after 21.
	std::ostringstream raw;
	Poco::BinaryWriter writer(raw, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writeHeader(writer, 100);
	writer << static_cast<Poco::UInt32>(0) << '\0';
	writer.flush();

	Fixture fx;
	scriptRaw(fx.server(), "insert"s, raw.str(), Action::RawReplyAndClose);

	InsertRequest request;
	expectThrows<Poco::IOException>([&]() { fx.send(request); },
		"a truncated reply must be reported"s);

	assertEqual(1, fx.server().commandCount("insert"s));
	assertFalse(fx.connection().isConnected());
}


void ReplicaSetConnectionTest::testMalformedSectionNotResent()
{
	// The body states 100 bytes in a section of 5.
	std::ostringstream body;
	Poco::BinaryWriter writer(body, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writer << static_cast<Poco::Int32>(100) << '\0';
	writer.flush();

	Fixture fx;
	scriptRaw(fx.server(), "find"s, opMsg(bodySection(body.str())));

	Request request(OpMsgMessage::CMD_FIND);
	expectThrows<Poco::DataFormatException>([&]() { fx.send(request); },
		"a malformed section must be reported"s);

	assertEqual(1, fx.server().commandCount("find"s));
	assertFalse(fx.connection().isConnected());
}


void ReplicaSetConnectionTest::testCursorGetMoreAndKillCarryNoRawElements()
{
	Fixture fx;
	scriptCursor(fx.server());
	scriptReply(fx.server(), "getMore"s, MongoDBTestServer::cursorReply("db.c"s, CURSOR_ID, {}, false));

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	cursor.query().bodyWriter().appendString("comment", "raw");
	cursor.setBatchSize(2);
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertEqual(CURSOR_ID, cursor.cursorID());
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertEqual(CURSOR_ID, cursor.cursorID());
	cursor.kill(fx.connection());
	assertFalse(cursor.isActive());

	const Document::Ptr find = fx.server().lastRequest("find"s);
	assertTrue(!find.isNull());
	assertEqual(1, countElements(find, "comment"s));
	assertEqual(1, countElements(find, "batchSize"s));

	const Document::Ptr getMore = fx.server().lastRequest("getMore"s);
	assertTrue(!getMore.isNull());
	assertEqual(0, countElements(getMore, "comment"s));
	assertEqual(1, countElements(getMore, "batchSize"s));

	const Document::Ptr killCursors = fx.server().lastRequest("killCursors"s);
	assertTrue(!killCursors.isNull());
	assertEqual(0, countElements(killCursors, "comment"s));
	assertEqual(0, countElements(killCursors, "batchSize"s));
}


void ReplicaSetConnectionTest::testCursorRepeatsSessionAndApiElements()
{
	const std::set<std::string> inGetMore { "lsid"s, "txnNumber"s, "autocommit"s, "apiVersion"s, "apiStrict"s, "apiDeprecationErrors"s };
	const std::set<std::string> inKillCursors { "apiVersion"s, "apiStrict"s, "apiDeprecationErrors"s };
	const Document elements = sessionAndApiElements();
	const std::string elementBytes = serialize(elements);

	for (const bool raw: { false, true })
	{
		Fixture fx;
		scriptCursor(fx.server());
		scriptReply(fx.server(), "getMore"s, MongoDBTestServer::cursorReply("db.c"s, CURSOR_ID, {}, false), 2);

		OpMsgCursor cursor("db"s, "c"s);
		cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
		for (const Poco::BSON::ElementView element: view(elementBytes))
		{
			if (raw)
				cursor.query().bodyWriter().appendElement(element.name(), element);
			else
				cursor.query().body().addElement(elements.get(std::string(element.name())));
		}
		assertTrue(cursor.next(fx.connection()).responseOk());

		// The second getMore takes the elements from the first one.
		for (int count = 1; count <= 2; ++count)
		{
			assertTrue(cursor.next(fx.connection()).responseOk());
			assertEqual(count, fx.server().commandCount("getMore"s));
			assertEqual(""s, differentElement(fx.server().lastRequest("getMore"s), elements, inGetMore));
		}

		cursor.kill(fx.connection());
		assertEqual(1, fx.server().commandCount("killCursors"s));
		assertEqual(""s, differentElement(fx.server().lastRequest("killCursors"s), elements, inKillCursors));
	}
}


void ReplicaSetConnectionTest::testCursorNewQueryDropsRepeatedElements()
{
	Fixture fx;
	scriptCursor(fx.server());
	scriptCursor(fx.server());
	scriptReply(fx.server(), "getMore"s, MongoDBTestServer::cursorReply("db.c"s, 0, {}, false), 2);
	const Document elements = sessionAndApiElements();

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	cursor.query().appendBody(view(serialize(elements)));
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());

	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertEqual(2, fx.server().commandCount("getMore"s));
	assertEqual(""s, differentElement(fx.server().lastRequest("getMore"s), elements, {}));
}


void ReplicaSetConnectionTest::testCursorUsesNamespaceOfReply()
{
	Fixture fx;
	for (int i = 0; i < 2; ++i)
	{
		scriptReply(fx.server(), "find"s, MongoDBTestServer::cursorReply("db.$cmd.aggregate"s, CURSOR_ID, {}));
		scriptReply(fx.server(), "find"s, cursorReplyWithoutNamespace(CURSOR_ID, true));
	}
	scriptReply(fx.server(), "getMore"s, MongoDBTestServer::cursorReply("db.other"s, CURSOR_ID, {}, false));
	scriptReply(fx.server(), "getMore"s, cursorReplyWithoutNamespace(CURSOR_ID, false));
	scriptReply(fx.server(), "getMore"s, cursorReplyWithoutNamespace(0, false), 3);
	// For the reply to killCursors; the reply to find that it adds is not used.
	scriptCursor(fx.server());

	OpMsgCursor cursor("db"s, "c"s);
	const auto sentCollection = [&](const std::string& command, const std::string& element)
	{
		assertTrue(cursor.next(fx.connection()).responseOk());
		return fx.server().lastRequest(command)->get<std::string>(element);
	};

	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertEqual("c"s, sentCollection("find"s, "find"s));
	assertEqual("$cmd.aggregate"s, sentCollection("getMore"s, "collection"s));
	assertEqual("other"s, sentCollection("getMore"s, "collection"s));
	// The reply before this one had no namespace.
	assertEqual("other"s, sentCollection("getMore"s, "collection"s));
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());

	// A new query after the last batch.
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertEqual("c"s, sentCollection("find"s, "find"s));
	assertEqual("c"s, sentCollection("getMore"s, "collection"s));
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());

	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertEqual("c"s, sentCollection("find"s, "find"s));
	cursor.kill(fx.connection());
	assertEqual("$cmd.aggregate"s, fx.server().lastRequest("killCursors"s)->get<std::string>("killCursors"s));

	// A new query after kill().
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertEqual("c"s, sentCollection("find"s, "find"s));
	assertEqual("c"s, sentCollection("getMore"s, "collection"s));
	assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());
	assertEqual("c"s, cursor.query().collectionName());
}


void ReplicaSetConnectionTest::testCursorKeepsCollectionWithoutUsableNamespace()
{
	Fixture fx;
	scriptReply(fx.server(), "find"s, MongoDBTestServer::cursorReply("db.first"s, CURSOR_ID, {}));
	const Document::Ptr numberAsNamespace = MongoDBTestServer::cursorReply("db.other"s, CURSOR_ID, {}, false);
	// Replaces the string namespace of the reply.
	numberAsNamespace->get<Document::Ptr>("cursor"s)->add("ns"s, 7);
	scriptReply(fx.server(), "getMore"s, numberAsNamespace);
	for (const std::string& ns: { "nodot"s, "db.a.b"s, "db.last"s })
		scriptReply(fx.server(), "getMore"s, MongoDBTestServer::cursorReply(ns, CURSOR_ID, {}, false));
	// For the reply to killCursors; the reply to find that it adds is not used.
	scriptCursor(fx.server());

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertTrue(cursor.next(fx.connection()).responseOk());

	// Each getMore names the collection of the last reply with a namespace that has a dot.
	for (const std::string& collection: { "first"s, "first"s, "first"s, "a.b"s })
	{
		assertTrue(cursor.next(fx.connection()).responseOk());
		assertEqual(collection, fx.server().lastRequest("getMore"s)->get<std::string>("collection"s));
	}

	cursor.kill(fx.connection());
	assertEqual("last"s, fx.server().lastRequest("killCursors"s)->get<std::string>("killCursors"s));
}


void ReplicaSetConnectionTest::testKillWithMalformedReplyReleasesCursor()
{
	Fixture fx;
	// In cursorsKilled the confirmation fails; in another element the error text does.
	for (const std::string& name: { "cursorsKilled"s, "comment"s })
	{
		scriptCursor(fx.server());
		scriptRaw(fx.server(), "killCursors"s, opMsg(bodySection(malformedNestedBody(name, Poco::BSON::ElementType::ARRAY))));

		OpMsgCursor cursor("db"s, "c"s);
		cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
		assertTrue(cursor.next(fx.connection()).responseOk());

		expectThrows<Poco::DataFormatException>([&]() { cursor.kill(fx.connection()); },
			"kill() must report a malformed element in "s + name);
		assertFalse(cursor.isActive());
		assertEqual(static_cast<Poco::Int64>(0), cursor.cursorID());
	}
	assertEqual(2, fx.server().commandCount("killCursors"s));
}


void ReplicaSetConnectionTest::testCursorRequestsCarryReadPreference()
{
	Fixture fx(1, ReadPreference::Secondary, setSecondary);
	scriptCursor(fx.server());
	scriptReply(fx.server(), "getMore"s, MongoDBTestServer::cursorReply("db.c"s, CURSOR_ID, {}, false));

	OpMsgCursor cursor("db"s, "c"s);
	cursor.query().setCommandName(OpMsgMessage::CMD_FIND);
	assertTrue(cursor.next(fx.connection()).responseOk());
	assertFalse(cursor.query().body().exists("$readPreference"s));
	assertTrue(cursor.next(fx.connection()).responseOk());
	cursor.kill(fx.connection());

	for (const std::string& command: { "find"s, "getMore"s, "killCursors"s })
	{
		assertEqual(1, fx.server().commandCount(command));
		const Document::Ptr request = fx.server().lastRequest(command);
		assertEqual(1, countElements(request, "$readPreference"s));
		assertEqual("$readPreference"s, lastElement(request));
		assertEqual("secondary"s, request->get<Document::Ptr>("$readPreference"s)->get<std::string>("mode"s));
	}
}


void ReplicaSetConnectionTest::testSentBodyShowsReadPreference()
{
	Fixture fx(1, ReadPreference::Secondary, setSecondary);
	Request request(OpMsgMessage::CMD_FIND);
	request.body().add("limit"s, 1);
	const std::string body = serialize(request.body());

	// The second request does not repeat the element of the first.
	for (int count = 1; count <= 2; ++count)
	{
		assertTrue(fx.send(request).responseOk());
		assertEqual(count, fx.server().commandCount("find"s));
		assertEqual(1, countElements(fx.server().lastRequest("find"s), "$readPreference"s));
		assertTrue(request.bodyView().exists("$readPreference"));
		assertEqual(body, serialize(request.body()));
	}

	// The element belongs to the connection, not to the request.
	Connection connection;
	connection.connect(fx.server().address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	connection.sendRequest(request, fx.response());
	assertEqual(3, fx.server().commandCount("find"s));
	assertEqual(0, countElements(fx.server().lastRequest("find"s), "$readPreference"s));
}


void ReplicaSetConnectionTest::testOtherRequestsCarryReadPreference()
{
	Fixture fx(1, ReadPreference::Secondary, setSecondary);

	OpMsgMessage raw = rawAggregate(false, ""s);
	assertTrue(fx.send(raw).responseOk());
	Document::Ptr aggregate = fx.server().lastRequest("aggregate"s);
	assertTrue(!aggregate.isNull());
	assertEqual(1, countElements(aggregate, "pipeline"s));
	std::vector<std::string> names;
	aggregate->elementNames(names);
	assertEqual("aggregate"s, names.front());
	assertEqual("$readPreference"s, names.back());

	Document::Ptr count = new Document();
	count->add("n"s, static_cast<Poco::Int32>(3));
	scriptReply(fx.server(), "aggregate"s, MongoDBTestServer::cursorReply("db.c"s, 0, { count }));
	Connection::Ptr connection = fx.replicaSet().getConnection(ReadPreference(ReadPreference::Secondary));
	assertEqual(static_cast<Poco::Int64>(3), Database("db"s).count(*connection, "c"s));
	assertEqual(2, fx.server().commandCount("aggregate"s));
	aggregate = fx.server().lastRequest("aggregate"s);
	assertEqual("$readPreference"s, lastElement(aggregate));

	InsertRequest insert;
	fx.connection().sendRequest(insert);
	// The reply read after the ping shows that the server has processed the one-way request.
	Request ping(OpMsgMessage::CMD_PING, "admin"s, ""s);
	assertTrue(fx.send(ping).responseOk());
	assertEqual(1, fx.server().commandCount("insert"s));
	assertEqual("$readPreference"s, lastElement(fx.server().lastRequest("insert"s)));
	assertEqual(1, static_cast<int>(fx.server().lastDocuments("insert"s).size()));
	assertEqual(0, fx.server().errorCount());
}


void ReplicaSetConnectionTest::testReadPreferenceOfRequestKept()
{
	Fixture fx(1, ReadPreference::Secondary, setSecondary);
	Request request(OpMsgMessage::CMD_FIND);
	request.body().addNewDocument("$readPreference"s).add("mode"s, "nearest"s);
	assertTrue(fx.send(request).responseOk());
	assertEqual(2, countElements(fx.server().lastRequest("find"s), "$readPreference"s));
}


void ReplicaSetConnectionTest::testRejectedCredentialsNotSentAgain()
{
	MongoDBTestServer server;
	ReplicaSet replicaSet(makeConfigWithCredentials(server, "wrong"s));
	ReplicaSetConnection connection(replicaSet, ReadPreference(ReadPreference::Primary));
	Request request(OpMsgMessage::CMD_FIND);
	OpMsgMessage response;
	expectThrows<Poco::NoPermissionException>([&]() { connection.sendRequest(request, response); },
		"rejected credentials must be reported"s);

	assertEqual(1, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual(0, server.commandCount("find"s));
	assertFalse(connection.isConnected());
	const ServerDescription description = replicaSet.topology().getServer(server.address());
	assertEqual(static_cast<int>(ServerDescription::Unknown), static_cast<int>(description.type()));
	assertEqual("Connection failed: No permission"s, description.error());
}


void ReplicaSetConnectionTest::testRejectedCredentialsReportedByPooledConnection()
{
	MongoDBTestServer server;
	ReplicaSet replicaSet(makeConfigWithCredentials(server, "wrong"s));
	Poco::PoolableObjectFactory<ReplicaSetConnection, ReplicaSetConnection::Ptr> factory(
		replicaSet, ReadPreference(ReadPreference::Primary));
	Poco::ObjectPool<ReplicaSetConnection, ReplicaSetConnection::Ptr> pool(factory, 1, 1);

	PooledReplicaSetConnection connection(pool);
	assertEqual(1, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertFalse(connection->isConnected());

	Request request(OpMsgMessage::CMD_FIND);
	OpMsgMessage response;
	expectThrows<Poco::NoPermissionException>([&]() { connection->sendRequest(request, response); },
		"the first request must report rejected credentials"s);
	assertEqual(2, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual(0, server.commandCount("find"s));
}


void ReplicaSetConnectionTest::testAuthenticationErrorSentAgain()
{
	MongoDBTestServer server;
	ReplicaSet replicaSet(makeConfigWithCredentials(server, "pass"s));
	ReplicaSetConnection connection(replicaSet, ReadPreference(ReadPreference::Primary));
	Request request(OpMsgMessage::CMD_FIND);
	OpMsgMessage response;

	scriptError(server, OpMsgMessage::CMD_SASL_START, 91, "ShutdownInProgress"s, "The server is in quiesce mode."s);
	const int connections = server.totalConnections();
	connection.sendRequest(request, response);
	assertTrue(response.responseOk());
	assertEqual(2, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual(1, server.commandCount("find"s));
	// Two connections of the request and one of the refresh between them.
	assertEqual(connections + 3, server.totalConnections());

	scriptError(server, OpMsgMessage::CMD_SASL_START, 91, "ShutdownInProgress"s, "The server is in quiesce mode."s, MAX_ATTEMPTS);
	ReplicaSetConnection failing(replicaSet, ReadPreference(ReadPreference::Primary));
	try
	{
		failing.sendRequest(request, response);
		fail("the error reply of the last attempt must be reported"s);
	}
	catch (const Poco::ProtocolException& e)
	{
		assertMessageEqual("The server is in quiesce mode."s, e.message());
		assertEqual(91, e.code());
	}
	assertEqual(2 + MAX_ATTEMPTS, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual(1, server.commandCount("find"s));
}


void ReplicaSetConnectionTest::testMalformedAuthenticationReplyNotSentAgain()
{
	MongoDBTestServer server;
	ReplicaSet replicaSet(makeConfigWithCredentials(server, "pass"s));
	ReplicaSetConnection connection(replicaSet, ReadPreference(ReadPreference::Primary));
	Request request(OpMsgMessage::CMD_FIND);
	OpMsgMessage response;

	// The reply has no payload and no conversationId.
	Document::Ptr reply = new Document();
	reply->add("ok"s, 1.0);
	scriptReply(server, OpMsgMessage::CMD_SASL_START, reply, MAX_ATTEMPTS);
	try
	{
		connection.sendRequest(request, response);
		fail("a reply without payload and conversationId must throw"s);
	}
	catch (const Poco::IOException& e)
	{
		fail("the exception must not be a Poco::IOException: "s + e.displayText());
	}
	catch (const Poco::Exception&)
	{
	}
	assertEqual(1, server.commandCount(OpMsgMessage::CMD_SASL_START));
	assertEqual(0, server.commandCount("find"s));
	assertFalse(connection.isConnected());
}


void ReplicaSetConnectionTest::testCustomSocketFactoryDiscovery()
{
	MongoDBTestServer server;
	RecordingSocketFactory factory;
	auto config = makeConfig({&server});
	config.socketFactory = &factory;
	config.connectTimeoutSeconds = 2;
	config.socketTimeoutSeconds = 3;
	ReplicaSet replicaSet(config);

	assertEqual(1, factory.calls);
	assertTrue(factory.secureRequested);
	assertEqual("127.0.0.1"s, factory.lastHost);
	assertEqual(static_cast<int>(server.address().port()), factory.lastPort);
	assertEqual(Poco::Timespan(2, 0).totalMicroseconds(), factory.lastConnectTimeout.totalMicroseconds());
	assertTrue(replicaSet.hasPrimary());
	assertEqual(1, server.commandCount("hello"s));

	replicaSet.refreshTopology();
	assertEqual(2, factory.calls);
	assertTrue(factory.secureRequested);
	assertEqual(2, server.commandCount("hello"s));
	assertTrue(replicaSet.hasPrimary());
	assertEqual(0, server.errorCount());
}


void ReplicaSetConnectionTest::testCustomSocketFactoryConnections()
{
	MongoDBTestServer server;
	RecordingSocketFactory factory;
	auto config = makeConfig({&server});
	config.connectTimeoutSeconds = 2;
	config.socketTimeoutSeconds = 3;
	ReplicaSet replicaSet(config);
	replicaSet.setSocketFactory(&factory);

	auto connection = replicaSet.getPrimaryConnection();
	assertTrue (!connection.isNull());
	assertEqual(1, factory.calls);
	assertTrue(factory.secureRequested);
	assertEqual(Poco::Timespan(2, 0).totalMicroseconds(), factory.lastConnectTimeout.totalMicroseconds());
	Request request("ping"s);
	OpMsgMessage response;
	assertEqual(Poco::Timespan(3, 0).totalMicroseconds(), factory.lastSocket.getSendTimeout().totalMicroseconds());
	assertEqual(Poco::Timespan(3, 0).totalMicroseconds(), factory.lastSocket.getReceiveTimeout().totalMicroseconds());
	connection->sendRequest(request, response);
	assertTrue(response.responseOk());

	const Poco::Timespan timeout(0, 250000);
	connection = replicaSet.getConnection(ReadPreference(ReadPreference::Primary), timeout, Poco::Timespan(5, 0));
	assertTrue (!connection.isNull());
	assertEqual(2, factory.calls);
	assertTrue(factory.secureRequested);
	assertEqual(timeout.totalMicroseconds(), factory.lastConnectTimeout.totalMicroseconds());
	assertEqual("127.0.0.1"s, factory.lastHost);
	assertEqual(static_cast<int>(server.address().port()), factory.lastPort);
	assertEqual(Poco::Timespan(5, 0).totalMicroseconds(), factory.lastSocket.getSendTimeout().totalMicroseconds());
	assertEqual(Poco::Timespan(5, 0).totalMicroseconds(), factory.lastSocket.getReceiveTimeout().totalMicroseconds());
	connection->sendRequest(request, response);
	assertTrue(response.responseOk());
	// A zero socket timeout leaves any factory-supplied timeout unchanged.
	factory.socketTimeout = SOCKET_TIMEOUT;
	connection = replicaSet.getConnection(ReadPreference(ReadPreference::Primary), timeout, Poco::Timespan());
	assertTrue (!connection.isNull());
	assertEqual(SOCKET_TIMEOUT.totalMicroseconds(), factory.lastSocket.getSendTimeout().totalMicroseconds());
	assertEqual(SOCKET_TIMEOUT.totalMicroseconds(), factory.lastSocket.getReceiveTimeout().totalMicroseconds());
	connection->sendRequest(request, response);
	assertTrue(response.responseOk());
	assertEqual(3, server.commandCount("ping"s));
	assertEqual(0, server.errorCount());
}


void ReplicaSetConnectionTest::testCustomSocketFactoryFailure()
{
	MongoDBTestServer server;
	RecordingSocketFactory factory;
	factory.fail = true;
	ReplicaSet replicaSet(makeConfig({&server}));
	replicaSet.setSocketFactory(&factory);

	expectThrows<Poco::IOException>([&]() { static_cast<void>(replicaSet.getPrimaryConnection()); },
		"the factory exception must propagate"s);
	assertEqual(1, factory.calls);
	assertTrue(factory.secureRequested);
	assertFalse(replicaSet.hasPrimary());
	assertTrue(replicaSet.topology().servers().front().error().find(Poco::IOException().what()) != std::string::npos);
}


void ReplicaSetConnectionTest::testCustomSocketFactoryIPv6()
{
	RecordingSocketFactory factory;
	factory.fail = true;
	ReplicaSet::Config config;
	config.seeds.emplace_back("::1", 27017);
	config.enableMonitoring = false;
	config.socketFactory = &factory;
	config.connectTimeoutSeconds = 0;
	ReplicaSet replicaSet(config);

	// The throwing factory avoids needing an IPv6 listener on the test host.
	assertEqual(1, factory.calls);
	assertTrue(factory.secureRequested);
	assertEqual("::1"s, factory.lastHost);
	assertEqual(27017, factory.lastPort);
	assertEqual(Poco::Timespan().totalMicroseconds(), factory.lastConnectTimeout.totalMicroseconds());
	assertFalse(replicaSet.hasPrimary());
	assertTrue(replicaSet.topology().servers().front().error().find(Poco::IOException().what()) != std::string::npos);
}


void ReplicaSetConnectionTest::testCustomSocketFactoryMonitoringTimeout()
{
	MongoDBTestServer server;
	RecordingSocketFactory factory;
	auto config = makeConfig({&server});
	config.socketFactory = &factory;
	// The monitor checks one heartbeat after the constructor's discovery.
	config.heartbeatFrequencySeconds = 1;
	auto replicaSet = std::make_unique<ReplicaSet>(config);
	scriptAction(server, "hello"s, Action::NoReply);
	replicaSet->startMonitoring();

	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
	while (server.commandCount("hello"s) < 2 && std::chrono::steady_clock::now() < deadline)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	const bool monitorRequestedHello = server.commandCount("hello"s) >= 2;

	std::mutex mutex;
	std::condition_variable finished;
	bool done = false;
	bool watchdogFired = false;
	// Closing stalled sockets bounds the test if destruction cannot join the monitor.
	std::thread watchdog([&]()
	{
		std::unique_lock lock(mutex);
		if (!finished.wait_for(lock, std::chrono::seconds(3), [&done]() { return done; }))
		{
			watchdogFired = true;
			server.closeConnections();
		}
	});
	replicaSet.reset();
	{
		std::scoped_lock lock(mutex);
		done = true;
	}
	finished.notify_one();
	watchdog.join();

	assertTrue(monitorRequestedHello);
	assertFalse(watchdogFired);
	assertEqual(2, server.commandCount("hello"s));
	assertEqual(0, server.errorCount());
}


void ReplicaSetConnectionTest::testCreatedSocketsSetNoDelay()
{
	MongoDBTestServer server;

	Connection connection(server.address());
	assertTrue(connection.socket().getNoDelay());

	Connection withTimeouts;
	withTimeouts.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	assertTrue(withTimeouts.socket().getNoDelay());

	Connection::SocketFactory defaultFactory;
	Connection fromDefaultFactory("mongodb://"s + server.address().toString(), defaultFactory);
	assertTrue(fromDefaultFactory.socket().getNoDelay());

	ReplicaSet replicaSet(makeConfig({&server}));
	Connection::Ptr primary = replicaSet.getPrimaryConnection();
	assertTrue(!primary.isNull());
	assertTrue(primary->socket().getNoDelay());
}


void ReplicaSetConnectionTest::testCallerAndFactorySocketsUnchanged()
{
	MongoDBTestServer server;

	Poco::Net::StreamSocket socket(server.address());
	Connection connection(socket);
	assertFalse(socket.getNoDelay());

	RecordingSocketFactory factory;
	Connection fromFactory("mongodb://"s + server.address().toString(), factory);
	assertEqual(1, factory.calls);
	assertFalse(factory.lastSocket.getNoDelay());
}


void ReplicaSetConnectionTest::testUnixSocketConnection()
{
#if defined(POCO_HAS_UNIX_SOCKET)
	Poco::TemporaryFile socketFile;
	const Poco::Net::SocketAddress address(Poco::Net::SocketAddress::UNIX_LOCAL, socketFile.path());
	Poco::Net::ServerSocket listener(address);

	// Setting TCP_NODELAY on a UNIX domain socket fails.
	Connection connection(address);
	assertTrue(connection.isConnected());
#endif
}


void ReplicaSetConnectionTest::testScramRejectsLowIterationCount()
{
	MongoDBTestServer server;
	scriptSaslStart(server, "r=nonce,s=c2FsdA==,i=1"s);

	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	Database db("admin"s);
	try
	{
		static_cast<void>(db.authenticate(connection, "alice"s, "secret"s, Database::AUTH_SCRAM_SHA256));
		fail("authenticate must reject the iteration count"s);
	}
	catch (const Poco::ProtocolException& e)
	{
		assertTrue(e.message().find("iteration count"s) != std::string::npos);
	}
	assertEqual(0, server.commandCount(OpMsgMessage::CMD_SASL_CONTINUE));
}


void ReplicaSetConnectionTest::testScramRejectsForeignNonce()
{
	MongoDBTestServer server;
	scriptSaslStart(server, "r=nonce,s=c2FsdA==,i=4096"s);

	Connection connection;
	connection.connect(server.address(), CONNECT_TIMEOUT, SOCKET_TIMEOUT);
	Database db("admin"s);
	expectThrows<Poco::ProtocolException>(
		[&]() { static_cast<void>(db.authenticate(connection, "alice"s, "secret"s, Database::AUTH_SCRAM_SHA256)); },
		"authenticate must reject a nonce that does not extend the client nonce"s);
	assertEqual(0, server.commandCount(OpMsgMessage::CMD_SASL_CONTINUE));
}


CppUnit::Test* ReplicaSetConnectionTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ReplicaSetConnectionTest"s);

	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testServerHelloAndPing);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testScriptedErrorReply);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testNoReplyTimesOut);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCloseConnectionAndStopListening);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testPartialMessageDoesNotStall);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testFindServerErrorBounded);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testFindNoReplyBounded);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testFindSucceedsAfterServerErrors);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testFindResentAfterNoReply);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testInsertNotResentAfterNoReply);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testInsertNotResentAfterConnectionClosed);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testInsertResentAfterNotWritablePrimary);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testInsertNotResentAfterStateChange);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testWriteErrorsReplyReturned);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testWriteConcernErrorReturned);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testStateChangeInWriteConcernErrorDropsConnection);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testStateChangeInWriteConcernErrorOfFailedCommand);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testRequestsAfterStateChangeReachNewPrimary);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testStateChangeInWriteErrorsIgnored);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testOtherWriteConcernErrorsKeepConnection);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testUnusableErrorCodeReturned);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorLostAfterStateChange);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testGetMoreNotResentAfterNoReply);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testGetMoreNotResentAfterNotPrimary);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testKillCursorsNotResent);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testKillAcceptsCursorNotFound);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testKillWithUnconfirmedReplyReleasesCursor);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testAggregateWithOutputStageNotResent);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testAggregateResentAfterConnectionLoss);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testConnectFailureRetriedOnSecondServer);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testStaleConnectionFindRecoversInsertFails);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testMalformedReplyNotResent);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testUnsupportedElementTypeNotResent);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testKillCursorsNotResentAfterNotPrimary);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testNoSuitableServer);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testFindResentAfterNotExecutedReply);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testInsertResentAfterLegacyNotPrimary);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCountResentAfterNoReply);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testNoSuitableServerAfterErrorReply);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testNoSuitableServerAfterNoReply);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testUnlistedErrorReplyReturned);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCodelessErrorReplyReturned);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorRequestsCarryCursorId);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testAttemptBoundScalesWithServerCount);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testSafeReadsResentAndOtherCommandsNot);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorFollowsResentFind);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testGetMoreCursorNotFoundReturned);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorSingleBatchNotResent);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorLastBatchProcessed);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorRunsNewQueryAfterEnd);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorRunsNewQueryAfterLastBatch);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorKillWithoutBatch);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testOneWayRequestDelivered);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testReadResponseWithoutConnection);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testReconnectAfterConnectionClosed);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testKillWithForeignIdReleasesCursor);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testFindResentAfterNoReplyWithConfigTimeouts);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testSocketTimeoutFallsBackToConfig);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testHandBuiltBodyClassifiedByFirstElement);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testRawInsertDelivered);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testRawFindReplyViews);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testRawAggregateWithOutputStageNotResent);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testRawAggregateWithoutOutputStageResent);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testResendPolicyReadsBodyOfThisCall);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testRejectedRequestLeavesConnectionOpen);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testOneWayRequestWithResponseNotSent);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testLargeRequestAndReply);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testTruncatedReplyNotResent);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testMalformedSectionNotResent);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorGetMoreAndKillCarryNoRawElements);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorRepeatsSessionAndApiElements);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorNewQueryDropsRepeatedElements);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorUsesNamespaceOfReply);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorKeepsCollectionWithoutUsableNamespace);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testKillWithMalformedReplyReleasesCursor);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCursorRequestsCarryReadPreference);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testSentBodyShowsReadPreference);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testOtherRequestsCarryReadPreference);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testReadPreferenceOfRequestKept);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testRejectedCredentialsNotSentAgain);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testRejectedCredentialsReportedByPooledConnection);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testAuthenticationErrorSentAgain);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testMalformedAuthenticationReplyNotSentAgain);

	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCustomSocketFactoryDiscovery);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCustomSocketFactoryConnections);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCustomSocketFactoryFailure);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCustomSocketFactoryIPv6);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCustomSocketFactoryMonitoringTimeout);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCreatedSocketsSetNoDelay);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testCallerAndFactorySocketsUnchanged);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testUnixSocketConnection);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testScramRejectsLowIterationCount);
	CppUnit_addTest(pSuite, ReplicaSetConnectionTest, testScramRejectsForeignNonce);

	return pSuite;
}
