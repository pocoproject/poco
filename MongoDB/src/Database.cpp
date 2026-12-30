//
// Database.cpp
//
// Library: MongoDB
// Package: MongoDB
// Module:  Database
//
// Copyright (c) 2012-2025, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/MongoDB/Database.h"
#include "Poco/MongoDB/Array.h"
#include "Poco/MongoDB/Binary.h"
#include "Poco/Base64Decoder.h"
#include "Poco/Base64Encoder.h"
#include "Poco/DigestEngine.h"
#include "Poco/Exception.h"
#include "Poco/Format.h"
#include "Poco/HMACEngine.h"
#include "Poco/MD5Engine.h"
#include "Poco/MemoryStream.h"
#include "Poco/NumberParser.h"
#include "Poco/PBKDF2Engine.h"
#include "Poco/RandomStream.h"
#include "Poco/SHA1Engine.h"
#include "Poco/SHA2Engine.h"
#include "Poco/StreamCopier.h"
#include "Poco/String.h"
#include <algorithm>
#include <map>
#include <optional>
#include <sstream>
#include <utility>

using namespace std::string_literals;


namespace Poco::MongoDB {


const std::string Database::AUTH_SCRAM_SHA1("SCRAM-SHA-1");
const std::string Database::AUTH_SCRAM_SHA256("SCRAM-SHA-256");


namespace
{
	// The MongoDB driver authentication specification requires a client to
	// reject a SCRAM iteration count of the server below this value.
	constexpr unsigned MIN_SCRAM_ITERATIONS = 4096;

	std::map<std::string, std::string> parseKeyValueList(const std::string& str)
	{
		std::map<std::string, std::string> kvm;
		std::string::size_type pos = 0;
		while (pos < str.size())
		{
			// Find key-value separators using find() instead of character-by-character iteration
			std::string::size_type eqPos = str.find('=', pos);
			if (eqPos == std::string::npos)
				break;

			std::string::size_type commaPos = str.find(',', eqPos);
			if (commaPos == std::string::npos)
				commaPos = str.length();

			// Extract key and value using substr (single allocation each)
			std::string key = str.substr(pos, eqPos - pos);
			std::string value = str.substr(eqPos + 1, commaPos - eqPos - 1);

			kvm[std::move(key)] = std::move(value);
			pos = commaPos + 1;
		}
		return kvm;
	}

	std::string decodeBase64(const std::string& base64)
	{
		Poco::MemoryInputStream istr(base64.data(), base64.size());
		Poco::Base64Decoder decoder(istr);
		std::string result;
		Poco::StreamCopier::copyToString(decoder, result);
		return result;
	}

	std::string encodeBase64(const std::string& data)
	{
		std::ostringstream ostr;
		Poco::Base64Encoder encoder(ostr);
		encoder.rdbuf()->setLineLength(0);
		encoder << data;
		encoder.close();
		return ostr.str();
	}

	std::string digestToBinaryString(Poco::DigestEngine& engine)
	{
		Poco::DigestEngine::Digest d = engine.digest();
		return { reinterpret_cast<const char*>(&d[0]), d.size() };
	}

	std::string digestToHexString(Poco::DigestEngine& engine)
	{
		Poco::DigestEngine::Digest d = engine.digest();
		return Poco::DigestEngine::digestToHex(d);
	}

	std::string digestToBase64(Poco::DigestEngine& engine)
	{
		return encodeBase64(digestToBinaryString(engine));
	}

	std::string hashCredentials(const std::string& username, const std::string& password)
	{
		Poco::MD5Engine md5;
		md5.update(username);
		md5.update(std::string(":mongo:"));
		md5.update(password);
		return digestToHexString(md5);
	}

	std::string createNonce()
	{
		constexpr std::size_t NONCE_SIZE = 16;
		Poco::DigestEngine::Digest nonce(NONCE_SIZE);
		Poco::RandomBuf::fillFromSystem(nonce.data(), nonce.size());
		return Poco::DigestEngine::digestToHex(nonce);
	}

	bool isAsciiOnly(const std::string& s) noexcept
	{
		return std::all_of(s.begin(), s.end(),
			[](char c) { return static_cast<unsigned char>(c) <= 0x7F; });
	}


	[[nodiscard]] std::string escapeSaslName(const std::string& name)
		/// Escapes '=' and ',' of a user name for a SCRAM message (RFC 5802, section 5.1).
	{
		return Poco::replace(Poco::replace(name, "="s, "=3D"s), ","s, "=2C"s);
	}


	[[nodiscard]] bool replyAccepted(const OpMsgMessage& response)
		/// Returns false if the server rejected the credentials.
		/// Throws Poco::ProtocolException for any other error reply.
	{
		if (response.responseOk())
			return true;

		constexpr Poco::Int32 AUTHENTICATION_FAILED = 18;
		const Poco::Int32 code = response.body().get<Poco::Int32>("code"s, 0);
		if (code == AUTHENTICATION_FAILED)
			return false;
		throw Poco::ProtocolException(response.body().get<std::string>("errmsg"s, "MongoDB command failed"s), code);
	}


	[[nodiscard]] std::optional<std::string> negotiateMechanism(const Database& db, Connection& connection, const std::string& username)
		/// Returns the mechanism for the user, or no value if the server rejected the user.
	{
		Poco::SharedPtr<OpMsgMessage> pRequest = db.createOpMsgMessage();
		pRequest->setCommandName(OpMsgMessage::CMD_HELLO);
		pRequest->body().add("saslSupportedMechs"s, db.name() + "."s + username);

		OpMsgMessage response;
		connection.sendRequest(*pRequest, response);
		if (!replyAccepted(response))
			return std::nullopt;

		const Array::Ptr pMechanisms = response.body().get<Array::Ptr>("saslSupportedMechs"s, Array::Ptr());
		if (!pMechanisms.isNull())
		{
			for (std::size_t i = 0; i < pMechanisms->size(); ++i)
			{
				if (pMechanisms->get<std::string>(i, std::string()) == Database::AUTH_SCRAM_SHA256)
					return Database::AUTH_SCRAM_SHA256;
			}
		}
		return Database::AUTH_SCRAM_SHA1;
	}

	template <class HashEngine>
	bool runScramAuth(
		Database& db,
		Connection& connection,
		const std::string& username,
		const std::string& password,
		const std::string& mechanism,
		bool legacyMongoCrPasswordHash,
		Poco::UInt32 dkLen)
	{
		std::string clientNonce(createNonce());
		std::string clientFirstMsg = Poco::format("n=%s,r=%s", escapeSaslName(username), clientNonce);

		Poco::SharedPtr<OpMsgMessage> pCommand = db.createOpMsgMessage("$cmd");
		pCommand->setCommandName(OpMsgMessage::CMD_SASL_START);
		pCommand->body()
			.add<std::string>("mechanism", mechanism)
			.add<Binary::Ptr>("payload", new Binary(Poco::format("n,,%s", clientFirstMsg)))
			.add<bool>("autoAuthorize", true);

		OpMsgMessage response;
		connection.sendRequest(*pCommand, response);

		Int32 conversationId = 0;
		std::string serverFirstMsg;

		if (!replyAccepted(response))
		{
			return false;
		}
		{
			Document::Ptr pDoc = new Document(response.body());
			Binary::Ptr pPayload = pDoc->get<Binary::Ptr>("payload");
			serverFirstMsg = pPayload->toRawString();
			conversationId = pDoc->get<Int32>("conversationId");
		}

		std::map<std::string, std::string> kvm = parseKeyValueList(serverFirstMsg);
		const std::string serverNonce = kvm["r"];
		const std::string salt = decodeBase64(kvm["s"]);
		const unsigned iterations = Poco::NumberParser::parseUnsigned(kvm["i"]);
		if (iterations < MIN_SCRAM_ITERATIONS)
			throw Poco::ProtocolException(Poco::format("server SCRAM iteration count %u is below the minimum of %u", iterations, MIN_SCRAM_ITERATIONS));
		if (serverNonce.size() <= clientNonce.size() || !serverNonce.starts_with(clientNonce))
			throw Poco::ProtocolException("server SCRAM nonce does not extend the client nonce");

		// SCRAM-SHA-1 path (MongoDB legacy): hash the credential as MD5 hex
		//   of "username:mongo:password" before passing to PBKDF2. SCRAM-SHA-256
		//   uses the password directly (after SASLprep, which is a no-op for
		//   ASCII input).
		std::string preprocessedPassword = legacyMongoCrPasswordHash
			? hashCredentials(username, password)
			: password;

		Poco::PBKDF2Engine<Poco::HMACEngine<HashEngine>> pbkdf2(salt, iterations, dkLen);
		pbkdf2.update(preprocessedPassword);
		std::string saltedPassword = digestToBinaryString(pbkdf2);

		std::string clientFinalNoProof = Poco::format("c=biws,r=%s", serverNonce);
		std::string authMessage = Poco::format("%s,%s,%s", clientFirstMsg, serverFirstMsg, clientFinalNoProof);

		Poco::HMACEngine<HashEngine> hmacKey(saltedPassword);
		hmacKey.update(std::string("Client Key"));
		std::string clientKey = digestToBinaryString(hmacKey);

		HashEngine h;
		h.update(clientKey);
		std::string storedKey = digestToBinaryString(h);

		Poco::HMACEngine<HashEngine> hmacSig(storedKey);
		hmacSig.update(authMessage);
		std::string clientSignature = digestToBinaryString(hmacSig);

		std::string clientProof(clientKey);
		for (std::size_t i = 0; i < clientProof.size(); i++)
		{
			clientProof[i] ^= clientSignature[i];
		}

		std::string clientFinal = Poco::format("%s,p=%s", clientFinalNoProof, encodeBase64(clientProof));

		pCommand = db.createOpMsgMessage("$cmd");
		pCommand->setCommandName(OpMsgMessage::CMD_SASL_CONTINUE);
		pCommand->body()
			.add<Poco::Int32>("conversationId", conversationId)
			.add<Binary::Ptr>("payload", new Binary(clientFinal));

		std::string serverSecondMsg;
		connection.sendRequest(*pCommand, response);

		if (!replyAccepted(response))
		{
			return false;
		}
		{
			Document::Ptr pDoc = new Document(response.body());
			Binary::Ptr pPayload = pDoc->get<Binary::Ptr>("payload");
			serverSecondMsg = pPayload->toRawString();
		}

		Poco::HMACEngine<HashEngine> hmacSKey(saltedPassword);
		hmacSKey.update(std::string("Server Key"));
		std::string serverKey = digestToBinaryString(hmacSKey);

		Poco::HMACEngine<HashEngine> hmacSSig(serverKey);
		hmacSSig.update(authMessage);
		std::string serverSignature = digestToBase64(hmacSSig);

		kvm = parseKeyValueList(serverSecondMsg);
		std::string serverSignatureReceived = kvm["v"];

		if (!Poco::DigestEngine::constantTimeEquals(serverSignature, serverSignatureReceived))
			throw Poco::ProtocolException("server signature verification failed");

		pCommand = db.createOpMsgMessage("$cmd");
		pCommand->setCommandName(OpMsgMessage::CMD_SASL_CONTINUE);
		pCommand->body()
			.add<Poco::Int32>("conversationId", conversationId)
			.add<Binary::Ptr>("payload", new Binary);

		connection.sendRequest(*pCommand, response);
		return replyAccepted(response);
	}


	Document::Ptr keysFromIndexedFields(const Database::IndexedFields& indexedFields)
	{
		Document::Ptr keys = new Document();
		for (const auto& [name, ascending]: indexedFields)
		{
			keys->add(name, ascending ? 1 : -1);
		}
		return keys;
	}
} // namespace


Database::Database(const std::string& db):
	_dbname(db)
{
}


Database::~Database() = default;


bool Database::authenticate(Connection& connection, const std::string& username, const std::string& password, const std::string& method)
{
	if (username.empty()) throw Poco::InvalidArgumentException("empty username");
	if (password.empty()) throw Poco::InvalidArgumentException("empty password");

	std::string mechanism = method;
	if (mechanism.empty())
	{
		const std::optional<std::string> negotiated = negotiateMechanism(*this, connection, username);
		if (!negotiated.has_value())
			return false;
		mechanism = *negotiated;
	}

	if (mechanism == AUTH_SCRAM_SHA1)
		return authSCRAM(connection, username, password);
	else if (mechanism == AUTH_SCRAM_SHA256)
		return authSCRAM256(connection, username, password);
	else
		throw Poco::InvalidArgumentException("authentication method", method);
}


bool Database::authSCRAM(Connection& connection, const std::string& username, const std::string& password)
{
	constexpr bool kLegacyMongoCrPasswordHash = true;
	constexpr Poco::UInt32 kSHA1DigestLen = 20;
	return runScramAuth<Poco::SHA1Engine>(
		*this, connection, username, password, AUTH_SCRAM_SHA1,
		kLegacyMongoCrPasswordHash, kSHA1DigestLen);
}


bool Database::authSCRAM256(Connection& connection, const std::string& username, const std::string& password)
{
	if (!isAsciiOnly(password))
		throw Poco::NotImplementedException(
			"SCRAM-SHA-256 with non-ASCII passwords requires SASLprep (RFC 4013), "
			"which is not yet implemented. Use SCRAM-SHA-1 or an ASCII password.");

	constexpr bool kLegacyMongoCrPasswordHash = false;
	constexpr Poco::UInt32 kSHA256DigestLen = 32;
	return runScramAuth<Poco::SHA2Engine256>(
		*this, connection, username, password, AUTH_SCRAM_SHA256,
		kLegacyMongoCrPasswordHash, kSHA256DigestLen);
}


Document::Ptr Database::queryBuildInfo(Connection& connection) const
{
	Poco::SharedPtr<Poco::MongoDB::OpMsgMessage> request = createOpMsgMessage();
	request->setCommandName(OpMsgMessage::CMD_BUILD_INFO);

	Poco::MongoDB::OpMsgMessage response;
	connection.sendRequest(*request, response);

	Document::Ptr buildInfo;
	if (response.responseOk())
	{
		buildInfo = new Document(response.body());
	}
	else
	{
		throw Poco::ProtocolException("Didn't get a response from the buildInfo command");
	}
	return buildInfo;
}


Document::Ptr Database::queryServerHello(Connection& connection) const
{
	Poco::SharedPtr<Poco::MongoDB::OpMsgMessage> request = createOpMsgMessage();
	request->setCommandName(OpMsgMessage::CMD_HELLO);

	Poco::MongoDB::OpMsgMessage response;
	connection.sendRequest(*request, response);

	Document::Ptr hello;
	if (response.responseOk())
	{
		hello = new Document(response.body());
	}
	else
	{
		throw Poco::ProtocolException("Didn't get a response from the hello command");
	}
	return hello;
}


Int64 Database::count(Connection& connection, const std::string& collectionName) const
{
	Poco::SharedPtr<OpMsgMessage> request = createOpMsgMessage(collectionName);
	request->setCommandName(OpMsgMessage::CMD_AGGREGATE);

	Array::Ptr pipeline = new Array();
	Document::Ptr countStage = new Document();
	countStage->add("$count"s, "n"s);
	pipeline->add(countStage);
	request->body().add("pipeline"s, pipeline);
	request->body().addNewDocument("cursor"s);

	OpMsgMessage response;
	connection.sendRequest(*request, response);

	if (!response.responseOk()) return -1;

	// aggregate returns a cursor; the first batch holds { n: <Int64> }.
	const auto& body = response.body();
	Document::Ptr cursor = body.get<Document::Ptr>("cursor", Document::Ptr());
	if (cursor == nullptr) return -1;

	Array::Ptr firstBatch = cursor->get<Array::Ptr>("firstBatch", Array::Ptr());
	if (firstBatch == nullptr || firstBatch->size() == 0) return 0;

	Document::Ptr first = firstBatch->get<Document::Ptr>(0, Document::Ptr());
	if (first == nullptr || !first->exists("n")) return 0;
	return first->getInteger("n");
}


Poco::MongoDB::Document::Ptr Database::createIndex(
	Connection& connection,
	const std::string& collection,
	const IndexedFields& indexedFields,
	const std::string &indexName,
	unsigned long options,
	int expirationSeconds,
	int version)
{
	return createIndex(connection, collection, indexedFields, indexName,
		Document::Ptr(), options, expirationSeconds, version);
}


Poco::MongoDB::Document::Ptr Database::createIndex(
	Connection& connection,
	const std::string& collection,
	const IndexedFields& indexedFields,
	const std::string& indexName,
	Document::Ptr extraOptions,
	unsigned long options,
	int expirationSeconds,
	int version)
{
// https://www.mongodb.com/docs/manual/reference/command/createIndexes/

	MongoDB::Document::Ptr keys = keysFromIndexedFields(indexedFields);

	MongoDB::Document::Ptr index = new MongoDB::Document();
	index->add("key"s, keys);
	index->add("ns"s, _dbname + '.' + collection);
	if (!indexName.empty())
	{
		index->add("name"s, indexName);
	}

	if (options & INDEX_UNIQUE) {
		index->add("unique"s, true);
	}
	if (options & INDEX_SPARSE) {
		index->add("sparse"s, true);
	}
	if (options & INDEX_HIDDEN) {
		index->add("hidden"s, true);
	}
	if (expirationSeconds > 0) {
		index->add("expireAfterSeconds"s, static_cast<Poco::Int32>(expirationSeconds));
	}
	if (version > 0) {
		index->add("v"s, static_cast<Poco::Int32>(version));
	}

	if (extraOptions != nullptr)
	{
		std::vector<std::string> names;
		extraOptions->elementNames(names);
		for (const auto& name: names)
		{
			Element::Ptr element = extraOptions->get(name);
			if (element != nullptr) index->addElement(element);
		}
	}

	MongoDB::Array::Ptr indexes = new MongoDB::Array();
	indexes->add(index);

	auto request = createOpMsgMessage(collection);
	request->setCommandName(OpMsgMessage::CMD_CREATE_INDEXES);
	request->body().add("indexes", indexes);

	OpMsgMessage response;
	connection.sendRequest(*request, response);

	MongoDB::Document::Ptr result = new MongoDB::Document(response.body());

	return result;
}


Poco::MongoDB::Document::Ptr Database::dropIndex(
	Connection& connection,
	const std::string& collection,
	const std::string& indexName)
{
// https://www.mongodb.com/docs/manual/reference/command/dropIndexes/

	auto request = createOpMsgMessage(collection);
	request->setCommandName(OpMsgMessage::CMD_DROP_INDEXES);
	request->body().add("index"s, indexName);

	OpMsgMessage response;
	connection.sendRequest(*request, response);

	return new MongoDB::Document(response.body());
}


Poco::MongoDB::Document::Ptr Database::dropIndex(
	Connection& connection,
	const std::string& collection,
	const IndexedFields& indexedFields)
{
// https://www.mongodb.com/docs/manual/reference/command/dropIndexes/

	auto request = createOpMsgMessage(collection);
	request->setCommandName(OpMsgMessage::CMD_DROP_INDEXES);
	request->body().add("index"s, keysFromIndexedFields(indexedFields));

	OpMsgMessage response;
	connection.sendRequest(*request, response);

	return new MongoDB::Document(response.body());
}


Poco::MongoDB::Document::Ptr Database::dropAllIndexes(
	Connection& connection,
	const std::string& collection)
{
	return dropIndex(connection, collection, "*"s);
}


} // namespace Poco::MongoDB
