//
// MongoDBTestServer.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "MongoDBTestServer.h"
#include "Poco/Base64Decoder.h"
#include "Poco/Base64Encoder.h"
#include "Poco/ByteOrder.h"
#include "Poco/DigestEngine.h"
#include "Poco/HMACEngine.h"
#include "Poco/MD5Engine.h"
#include "Poco/MemoryStream.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/MongoDB/MessageHeader.h"
#include "Poco/MongoDB/MongoDB.h"
#include "Poco/Net/SocketStream.h"
#include "Poco/PBKDF2Engine.h"
#include "Poco/SHA1Engine.h"
#include "Poco/SHA2Engine.h"
#include "Poco/StringTokenizer.h"
#include "Poco/Timespan.h"
#include <cstddef>
#include <cstring>
#include <iostream>
#include <iterator>
#include <sstream>


using Poco::MongoDB::Array;
using Poco::MongoDB::Binary;
using Poco::MongoDB::Document;
using Poco::MongoDB::OpMsgMessage;
using Poco::Net::PollSet;
using Poco::Net::Socket;
using Poco::Net::SocketAddress;
using Poco::Net::SocketOutputStream;
using Poco::Net::StreamSocket;

using namespace std::string_literals;


namespace
{
	const Poco::Timespan POLL_TIMEOUT(0, 20000);
	const Poco::Timespan CLIENT_SOCKET_TIMEOUT(2, 0);
	const std::chrono::seconds PARTIAL_MESSAGE_DEADLINE(2);
	// header plus the flag bits: the OP_MSG minimum
	const Poco::Int32 MIN_MESSAGE_LENGTH = Poco::MongoDB::MessageHeader::MSG_HEADER_SIZE + 4;
	const Poco::Int32 MAX_MESSAGE_LENGTH = Poco::MongoDB::MAX_MESSAGE_SIZE_BYTES;

	// SCRAM as defined in RFC 5802, with the password digest of MongoDB for SCRAM-SHA-1.
	const std::string SCRAM_SHA_1("SCRAM-SHA-1");
	constexpr unsigned SCRAM_ITERATIONS = 4096;
	const std::string SCRAM_SALT("salt of the server");
	const std::string SCRAM_SERVER_NONCE("ServerNoncePart");
	const std::string GS2_HEADER("n,,");
	constexpr Poco::Int32 AUTHENTICATION_FAILED = 18;


	[[nodiscard]] std::string digestOf(Poco::DigestEngine& engine, const std::string& data)
	{
		engine.update(data);
		const Poco::DigestEngine::Digest& digest = engine.digest();
		return std::string(digest.begin(), digest.end());
	}


	[[nodiscard]] std::string scramHash(const std::string& mechanism, const std::string& data)
	{
		if (mechanism == SCRAM_SHA_1)
		{
			Poco::SHA1Engine sha1;
			return digestOf(sha1, data);
		}
		Poco::SHA2Engine256 sha256;
		return digestOf(sha256, data);
	}


	[[nodiscard]] std::string scramHMAC(const std::string& mechanism, const std::string& key, const std::string& data)
	{
		if (mechanism == SCRAM_SHA_1)
		{
			Poco::HMACEngine<Poco::SHA1Engine> hmac(key);
			return digestOf(hmac, data);
		}
		Poco::HMACEngine<Poco::SHA2Engine256> hmac(key);
		return digestOf(hmac, data);
	}


	[[nodiscard]] std::string saltedPassword(const std::string& mechanism, const std::string& user, const std::string& password)
	{
		if (mechanism == SCRAM_SHA_1)
		{
			Poco::MD5Engine md5;
			md5.update(user + ":mongo:"s + password);
			Poco::PBKDF2Engine<Poco::HMACEngine<Poco::SHA1Engine>> pbkdf2(SCRAM_SALT, SCRAM_ITERATIONS);
			return digestOf(pbkdf2, Poco::DigestEngine::digestToHex(md5.digest()));
		}
		Poco::PBKDF2Engine<Poco::HMACEngine<Poco::SHA2Engine256>> pbkdf2(SCRAM_SALT, SCRAM_ITERATIONS);
		return digestOf(pbkdf2, password);
	}


	[[nodiscard]] std::string toBase64(const std::string& data)
	{
		std::ostringstream ostr;
		Poco::Base64Encoder encoder(ostr);
		encoder.rdbuf()->setLineLength(0);
		encoder << data;
		encoder.close();
		return ostr.str();
	}


	[[nodiscard]] std::string fromBase64(const std::string& text)
	{
		std::istringstream istr(text);
		Poco::Base64Decoder decoder(istr);
		return std::string(std::istreambuf_iterator<char>(decoder), std::istreambuf_iterator<char>());
	}


	[[nodiscard]] std::optional<std::vector<std::string>> attributeValues(const std::string& message, const std::string& names)
		/// Returns the values of a SCRAM message whose attributes are exactly those of names,
		/// in this order, or no value for any other message.
	{
		const Poco::StringTokenizer attributes(message, ","s);
		if (attributes.count() != names.size())
			return std::nullopt;

		std::vector<std::string> values;
		for (std::size_t i = 0; i < names.size(); ++i)
		{
			if (!attributes[i].starts_with(names[i] + "="s))
				return std::nullopt;
			values.push_back(attributes[i].substr(2));
		}
		return values;
	}


	[[nodiscard]] std::optional<std::string> decodeSaslName(const std::string& text)
		/// Returns the user name of the attribute n, or no value if it has a '=' that
		/// does not start one of the two escape sequences.
	{
		std::string name;
		std::string::size_type pos = 0;
		while (pos < text.size())
		{
			if (text[pos] != '=')
			{
				name += text[pos++];
				continue;
			}
			const std::string escape = text.substr(pos, 3);
			if (escape == "=2C"s)
				name += ',';
			else if (escape == "=3D"s)
				name += '=';
			else
				return std::nullopt;
			pos += escape.size();
		}
		return name;
	}


	[[nodiscard]] Document::Ptr authenticationFailed()
	{
		return MongoDBTestServer::errorReply(AUTHENTICATION_FAILED, "AuthenticationFailed"s, "Authentication failed."s);
	}


	[[nodiscard]] Document::Ptr saslReply(Poco::Int32 conversationId, bool done, const std::string& payload)
	{
		Document::Ptr doc = new Document();
		doc->add("conversationId"s, conversationId);
		doc->add("done"s, done);
		doc->add<Binary::Ptr>("payload"s, new Binary(payload));
		doc->add("ok"s, 1.0);
		return doc;
	}
}


MongoDBTestServer::MongoDBTestServer():
	_listener(SocketAddress("127.0.0.1"s, 0)),
	_port(_listener.address().port()),
	_setName("rs0"s)
{
	_hosts.push_back(hostAndPort());
	_me = hostAndPort();
	_pollSet.add(_listener, PollSet::POLL_READ);
	_thread = std::thread([this]() { run(); });
}


MongoDBTestServer::~MongoDBTestServer()
{
	_stop = true;
	_thread.join();
}


SocketAddress MongoDBTestServer::address() const
{
	return SocketAddress("127.0.0.1"s, _port);
}


std::string MongoDBTestServer::hostAndPort() const
{
	return "127.0.0.1:"s + std::to_string(_port);
}


void MongoDBTestServer::setPrimary(bool primary)
{
	std::lock_guard<std::mutex> lock(_mutex);
	_primary = primary;
}


void MongoDBTestServer::setSetName(const std::string& setName)
{
	std::lock_guard<std::mutex> lock(_mutex);
	_setName = setName;
}


void MongoDBTestServer::setHosts(const std::vector<std::string>& hosts)
{
	std::lock_guard<std::mutex> lock(_mutex);
	_hosts = hosts;
}


void MongoDBTestServer::setMe(const std::string& me)
{
	std::lock_guard<std::mutex> lock(_mutex);
	_me = me;
}


void MongoDBTestServer::addUser(const std::string& name, const std::string& password, const std::vector<std::string>& mechanisms)
{
	std::map<std::string, Credentials> credentials;
	for (const auto& mechanism: mechanisms)
	{
		const std::string salted = saltedPassword(mechanism, name, password);
		const std::string clientKey = scramHMAC(mechanism, salted, "Client Key"s);
		credentials[mechanism] = Credentials{SCRAM_SALT, scramHash(mechanism, clientKey), scramHMAC(mechanism, salted, "Server Key"s)};
	}

	std::lock_guard<std::mutex> lock(_mutex);
	_users[name] = credentials;
}


void MongoDBTestServer::addBehaviour(const std::string& command, const Behaviour& behaviour, int times)
{
	std::lock_guard<std::mutex> lock(_mutex);
	auto& queue = _scripts[command];
	for (int i = 0; i < times; ++i)
		queue.push_back(behaviour);
}


void MongoDBTestServer::setDefaultBehaviour(const std::string& command, const Behaviour& behaviour)
{
	std::lock_guard<std::mutex> lock(_mutex);
	_defaults[command] = behaviour;
}


int MongoDBTestServer::commandCount(const std::string& command) const
{
	std::lock_guard<std::mutex> lock(_mutex);
	auto it = _commandCounts.find(command);
	return it != _commandCounts.end() ? it->second : 0;
}


Document::Ptr MongoDBTestServer::lastRequest(const std::string& command) const
{
	std::lock_guard<std::mutex> lock(_mutex);
	auto it = _lastRequests.find(command);
	return it != _lastRequests.end() ? it->second : Document::Ptr();
}


Document::Vector MongoDBTestServer::lastDocuments(const std::string& command) const
{
	std::lock_guard<std::mutex> lock(_mutex);
	auto it = _lastDocuments.find(command);
	return it != _lastDocuments.end() ? it->second : Document::Vector();
}


int MongoDBTestServer::totalConnections() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _totalConnections;
}


int MongoDBTestServer::errorCount() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _errorCount;
}


std::string MongoDBTestServer::lastError() const
{
	std::lock_guard<std::mutex> lock(_mutex);
	return _lastError;
}


void MongoDBTestServer::recordError(const std::string& where)
{
	{
		std::lock_guard<std::mutex> lock(_mutex);
		++_errorCount;
		_lastError = where;
	}
	std::cerr << "MongoDBTestServer: "s << where << std::endl;
}


void MongoDBTestServer::stopListening()
{
	std::unique_lock<std::mutex> lock(_mutex);
	_stopListeningRequested = true;
	_controlDone.wait(lock, [this]() { return !_stopListeningRequested; });
}


void MongoDBTestServer::closeConnections()
{
	std::unique_lock<std::mutex> lock(_mutex);
	_closeConnectionsRequested = true;
	_controlDone.wait(lock, [this]() { return !_closeConnectionsRequested; });
}


Document::Ptr MongoDBTestServer::errorReply(Poco::Int32 code, const std::string& codeName, const std::string& errmsg)
{
	Document::Ptr doc = new Document();
	doc->add("ok"s, 0.0);
	doc->add("errmsg"s, errmsg);
	doc->add("code"s, code);
	doc->add("codeName"s, codeName);
	return doc;
}


Document::Ptr MongoDBTestServer::cursorReply(const std::string& ns, Poco::Int64 cursorId, const std::vector<Document::Ptr>& batch, bool firstBatch)
{
	Document::Ptr doc = new Document();
	Document& cursor = doc->addNewDocument("cursor"s);
	Array& docs = cursor.addNewArray(firstBatch ? "firstBatch"s : "nextBatch"s);
	for (const auto& d: batch)
		docs.add(d);
	cursor.add("id"s, cursorId);
	cursor.add("ns"s, ns);
	doc->add("ok"s, 1.0);
	return doc;
}


void MongoDBTestServer::run()
{
	// An exception escaping a std::thread terminates the process, so each step is guarded.
	while (!_stop)
	{
		try
		{
			pollOnce();
		}
		catch (const std::exception& e)
		{
			recordError("pollOnce: "s + e.what());
		}
		catch (...)
		{
			recordError("pollOnce: unknown exception"s);
		}
		try
		{
			closeStalledClients();
		}
		catch (const std::exception& e)
		{
			recordError("closeStalledClients: "s + e.what());
		}
		catch (...)
		{
			recordError("closeStalledClients: unknown exception"s);
		}
		try
		{
			processControlRequests();
		}
		catch (const std::exception& e)
		{
			recordError("processControlRequests: "s + e.what());
		}
		catch (...)
		{
			recordError("processControlRequests: unknown exception"s);
		}
	}

	try
	{
		while (!_clients.empty())
			closeClient(_clients.begin()->first);
		if (_listening)
		{
			_listening = false;
			_pollSet.clear();
			_listener.close();
		}
	}
	catch (const std::exception& e)
	{
		recordError("run/shutdown: "s + e.what());
	}
	catch (...)
	{
		recordError("run/shutdown: unknown exception"s);
	}
}


void MongoDBTestServer::pollOnce()
{
	if (!_listening && _clients.empty())
	{
		// Some PollSet implementations return at once for an empty set.
		std::this_thread::sleep_for(std::chrono::microseconds(POLL_TIMEOUT.totalMicroseconds()));
		return;
	}

	const PollSet::SocketModeMap ready = _pollSet.poll(POLL_TIMEOUT);
	for (const auto& entry: ready)
	{
		if (_listening && entry.first == _listener)
		{
			acceptClient();
			continue;
		}
		auto it = _clients.find(entry.first);
		if (it == _clients.end())
			continue;
		bool keep = false;
		try
		{
			keep = handleClient(it->second);
		}
		catch (const std::exception& e)
		{
			recordError("handleClient: "s + e.what());
		}
		catch (...)
		{
			recordError("handleClient: unknown exception"s);
		}
		if (!keep)
			closeClient(entry.first);
	}
}


void MongoDBTestServer::acceptClient()
{
	StreamSocket socket;
	try
	{
		socket = _listener.acceptConnection();
	}
	catch (const std::exception& e)
	{
		recordError("acceptClient/accept: "s + e.what());
		return;
	}
	catch (...)
	{
		recordError("acceptClient/accept: unknown exception"s);
		return;
	}

	try
	{
		// Safety nets only; stalled messages are bounded by PARTIAL_MESSAGE_DEADLINE.
		socket.setReceiveTimeout(CLIENT_SOCKET_TIMEOUT);
		socket.setSendTimeout(CLIENT_SOCKET_TIMEOUT);
		// Polled before it is known as a client, so that a failure here leaves no client that is never read.
		_pollSet.add(socket, PollSet::POLL_READ);
		_clients.emplace(socket, Client{socket, std::string(), std::nullopt});
		std::lock_guard<std::mutex> lock(_mutex);
		++_totalConnections;
	}
	catch (const std::exception& e)
	{
		discardClient(socket);
		recordError("acceptClient: "s + e.what());
	}
	catch (...)
	{
		discardClient(socket);
		recordError("acceptClient: unknown exception"s);
	}
}


void MongoDBTestServer::discardClient(const StreamSocket& socket)
{
	// A socket that was polled but never registered would be reported readable
	// forever without a reader; the socket itself closes with its last copy.
	try
	{
		_pollSet.remove(socket);
	}
	catch (...)
	{
	}
}


bool MongoDBTestServer::handleClient(Client& client)
{
	// Reads only what is available, so a partial message never blocks the server thread.
	const int available = client.socket.available();
	if (available <= 0)
		return false;
	const std::size_t oldSize = client.buffer.size();
	client.buffer.resize(oldSize + static_cast<std::size_t>(available));
	const int received = client.socket.receiveBytes(&client.buffer[oldSize], available);
	if (received <= 0)
		return false;
	client.buffer.resize(oldSize + static_cast<std::size_t>(received));

	bool consumed = false;
	while (client.buffer.size() >= sizeof(Poco::Int32))
	{
		Poco::Int32 length = 0;
		std::memcpy(&length, client.buffer.data(), sizeof(length));
		length = Poco::ByteOrder::fromLittleEndian(length);
		if (length < MIN_MESSAGE_LENGTH || length > MAX_MESSAGE_LENGTH)
			return false;
		if (client.buffer.size() < static_cast<std::size_t>(length))
			break;

		OpMsgMessage request;
		{
			Poco::MemoryInputStream in(client.buffer.data(), length);
			request.read(in);
		}
		client.buffer.erase(0, static_cast<std::size_t>(length));
		consumed = true;
		if (!dispatch(client, request))
			return false;
	}

	if (client.buffer.empty())
		client.partialSince.reset();
	else if (consumed || !client.partialSince.has_value())
		client.partialSince = std::chrono::steady_clock::now();
	return true;
}


bool MongoDBTestServer::dispatch(Client& client, const OpMsgMessage& request)
{
	std::vector<std::string> names;
	request.body().elementNames(names);
	const std::string command = names.empty() ? std::string() : names.front();

	{
		// A copy, because the request is parsed again for the next message; the elements are shared.
		std::lock_guard<std::mutex> lock(_mutex);
		_lastRequests[command] = new Document(request.body());
		_lastDocuments[command] = request.responseDocuments();
	}

	const Behaviour behaviour = nextBehaviour(command, request.body());
	switch (behaviour.action)
	{
	case Action::Reply:
		{
			OpMsgMessage response;
			if (behaviour.replyFor)
				response.body() = *behaviour.replyFor(request.body());
			else if (behaviour.reply.isNull())
				response.body().add("ok"s, 1.0);
			else
				response.body() = *behaviour.reply;
			SocketOutputStream out(client.socket);
			response.send(out);
			out.flush();
			// SocketOutputStream reports write failures through the stream state only.
			return out.good();
		}
	case Action::RawReply:
	case Action::RawReplyAndClose:
		{
			SocketOutputStream out(client.socket);
			out.write(behaviour.raw.data(), static_cast<std::streamsize>(behaviour.raw.size()));
			out.flush();
			return out.good() && behaviour.action == Action::RawReply;
		}
	case Action::NoReply:
	case Action::Generated: // replaced by nextBehaviour()
		return true;
	case Action::CloseConnection:
		return false;
	}
	return true;
}


void MongoDBTestServer::closeClient(const Socket& socket)
{
	auto it = _clients.find(socket);
	if (it == _clients.end())
		return;
	try
	{
		_pollSet.remove(it->second.socket);
	}
	catch (const std::exception& e)
	{
		recordError("closeClient/remove: "s + e.what());
	}
	catch (...)
	{
		recordError("closeClient/remove: unknown exception"s);
	}
	try
	{
		it->second.socket.close();
	}
	catch (const std::exception& e)
	{
		recordError("closeClient/close: "s + e.what());
	}
	catch (...)
	{
		recordError("closeClient/close: unknown exception"s);
	}
	_clients.erase(it);
}


void MongoDBTestServer::closeStalledClients()
{
	const auto now = std::chrono::steady_clock::now();
	std::vector<Socket> stalled;
	for (const auto& entry: _clients)
	{
		const auto& since = entry.second.partialSince;
		if (since.has_value() && now - *since > PARTIAL_MESSAGE_DEADLINE)
			stalled.push_back(entry.first);
	}
	for (const auto& socket: stalled)
		closeClient(socket);
}


void MongoDBTestServer::processControlRequests()
{
	std::unique_lock<std::mutex> lock(_mutex);
	const bool stopListening = _stopListeningRequested;
	const bool closeConnections = _closeConnectionsRequested;
	if (!stopListening && !closeConnections)
		return;
	lock.unlock();

	if (stopListening && _listening)
	{
		_listening = false;
		try
		{
			_pollSet.remove(_listener);
		}
		catch (const std::exception& e)
		{
			recordError("processControlRequests/remove: "s + e.what());
		}
		catch (...)
		{
			recordError("processControlRequests/remove: unknown exception"s);
		}
		try
		{
			_listener.close();
		}
		catch (const std::exception& e)
		{
			recordError("processControlRequests/close: "s + e.what());
		}
		catch (...)
		{
			recordError("processControlRequests/close: unknown exception"s);
		}
	}
	if (closeConnections)
	{
		while (!_clients.empty())
			closeClient(_clients.begin()->first);
	}

	// Marked done even when an action failed, so that the caller never waits forever.
	lock.lock();
	if (stopListening)
		_stopListeningRequested = false;
	if (closeConnections)
		_closeConnectionsRequested = false;
	_controlDone.notify_all();
}


MongoDBTestServer::Behaviour MongoDBTestServer::nextBehaviour(const std::string& command, const Document& request)
{
	std::lock_guard<std::mutex> lock(_mutex);
	++_commandCounts[command];

	auto script = _scripts.find(command);
	if (script != _scripts.end() && !script->second.empty())
	{
		Behaviour behaviour = script->second.front();
		script->second.pop_front();
		return behaviour.action == Action::Generated ? generatedBehaviour(command, request) : behaviour;
	}
	auto def = _defaults.find(command);
	if (def != _defaults.end())
	{
		return def->second.action == Action::Generated ? generatedBehaviour(command, request) : def->second;
	}

	return generatedBehaviour(command, request);
}


MongoDBTestServer::Behaviour MongoDBTestServer::generatedBehaviour(const std::string& command, const Document& request)
{
	// Called with _mutex held.
	Behaviour behaviour;
	if (command == "hello"s || command == "isMaster"s)
		behaviour.reply = helloReply(request);
	else if (command == "saslStart"s)
		behaviour.reply = saslStartReply(request);
	else if (command == "saslContinue"s)
		behaviour.reply = saslContinueReply(request);
	return behaviour;
}


Document::Ptr MongoDBTestServer::helloReply(const Document& request) const
{
	// Called with _mutex held.
	Document::Ptr doc = new Document();
	doc->add("ok"s, 1.0);
	doc->add("isWritablePrimary"s, _primary);
	doc->add("secondary"s, !_primary);
	doc->add("setName"s, _setName);
	Array& hosts = doc->addNewArray("hosts"s);
	for (const auto& host: _hosts)
		hosts.add(host);
	doc->add("me"s, _me);
	doc->add("minWireVersion"s, static_cast<Poco::Int32>(0));
	doc->add("maxWireVersion"s, static_cast<Poco::Int32>(21));

	// "<database>.<user name>"; a database name has no dot.
	const std::string account = request.get<std::string>("saslSupportedMechs"s, std::string());
	auto user = _users.find(account.substr(account.find('.') + 1));
	if (user != _users.end())
	{
		Array& mechanisms = doc->addNewArray("saslSupportedMechs"s);
		for (const auto& entry: user->second)
			mechanisms.add(entry.first);
	}
	return doc;
}


Document::Ptr MongoDBTestServer::saslStartReply(const Document& request)
{
	// Called with _mutex held.
	const std::string clientFirst = request.get<Binary::Ptr>("payload"s)->toRawString();
	if (!clientFirst.starts_with(GS2_HEADER))
		return authenticationFailed();

	Exchange exchange;
	exchange.clientFirstBare = clientFirst.substr(GS2_HEADER.size());
	const auto attributes = attributeValues(exchange.clientFirstBare, "nr"s);
	if (!attributes.has_value())
		return authenticationFailed();

	const std::optional<std::string> name = decodeSaslName(attributes->at(0));
	if (!name.has_value())
		return authenticationFailed();

	auto user = _users.find(*name);
	if (user == _users.end())
		return authenticationFailed();

	exchange.mechanism = request.get<std::string>("mechanism"s);
	auto credentials = user->second.find(exchange.mechanism);
	if (credentials == user->second.end())
		return authenticationFailed();

	exchange.credentials = credentials->second;
	exchange.nonce = attributes->at(1) + SCRAM_SERVER_NONCE;
	exchange.serverFirst = "r="s + exchange.nonce + ",s="s + toBase64(exchange.credentials.salt) + ",i="s + std::to_string(SCRAM_ITERATIONS);
	const Poco::Int32 conversationId = ++_lastConversationId;
	_exchanges[conversationId] = exchange;
	return saslReply(conversationId, false, exchange.serverFirst);
}


Document::Ptr MongoDBTestServer::saslContinueReply(const Document& request)
{
	// Called with _mutex held.
	const Poco::Int32 conversationId = request.get<Poco::Int32>("conversationId"s);
	auto it = _exchanges.find(conversationId);
	if (it == _exchanges.end())
		return authenticationFailed();

	Exchange& exchange = it->second;
	const std::string clientFinal = request.get<Binary::Ptr>("payload"s)->toRawString();
	if (exchange.proofAccepted)
	{
		_exchanges.erase(it);
		return clientFinal.empty() ? saslReply(conversationId, true, std::string()) : authenticationFailed();
	}

	const auto attributes = attributeValues(clientFinal, "crp"s);
	if (!attributes.has_value() || attributes->at(0) != toBase64(GS2_HEADER) || attributes->at(1) != exchange.nonce)
	{
		_exchanges.erase(it);
		return authenticationFailed();
	}

	const std::string clientFinalWithoutProof = clientFinal.substr(0, clientFinal.rfind(",p="s));
	const std::string authMessage = exchange.clientFirstBare + ","s + exchange.serverFirst + ","s + clientFinalWithoutProof;
	// The proof is ClientKey XOR ClientSignature; StoredKey is the hash of ClientKey.
	std::string clientKey = fromBase64(attributes->at(2));
	const std::string clientSignature = scramHMAC(exchange.mechanism, exchange.credentials.storedKey, authMessage);
	clientKey.resize(clientSignature.size());
	for (std::size_t i = 0; i < clientKey.size(); ++i)
		clientKey[i] ^= clientSignature[i];
	if (scramHash(exchange.mechanism, clientKey) != exchange.credentials.storedKey)
	{
		_exchanges.erase(it);
		return authenticationFailed();
	}

	exchange.proofAccepted = true;
	return saslReply(conversationId, false, "v="s + toBase64(scramHMAC(exchange.mechanism, exchange.credentials.serverKey, authMessage)));
}
