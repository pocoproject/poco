//
// RequestStateSigner.cpp
//
// Library: AI/MCP
// Package: Core
// Module:  RequestStateSigner
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/RequestStateSigner.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/JSON/JSONException.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Base64Decoder.h"
#include "Poco/Base64Encoder.h"
#include "Poco/DigestEngine.h"
#include "Poco/Exception.h"
#include "Poco/HMACEngine.h"
#include "Poco/NumberFormatter.h"
#include "Poco/RandomStream.h"
#include "Poco/SHA2Engine.h"
#include "Poco/StreamCopier.h"
#include "Poco/Timestamp.h"
#include <algorithm>
#include <chrono>
#include <sstream>
#include <typeinfo>


namespace Poco::AI::MCP {


namespace
{
	const std::string STATE_MEMBER("state");
	const std::string EXPIRES_MEMBER("expires");
	constexpr char SEPARATOR = '.';

	constexpr std::chrono::milliseconds MAX_LIFETIME = std::chrono::hours(100*366*24);
		/// The longest lifetime of a state, a hundred years: its end, in
		/// microseconds, does not overflow.


	[[nodiscard]] std::string encode(const std::string& text)
		/// The text in base64 with the URL alphabet, without padding.
	{
		std::ostringstream stream;
		Poco::Base64Encoder encoder(stream, Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING);
		encoder << text;
		encoder.close();
		return stream.str();
	}


	[[nodiscard]] std::string decode(const std::string& encoded)
	{
		std::istringstream stream(encoded);
		Poco::Base64Decoder decoder(stream, Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING);
		std::string text;
		Poco::StreamCopier::copyToString(decoder, text);
		return text;
	}


	[[noreturn]] void refuse()
		/// One answer to every state that is not good, which tells a client
		/// nothing about what was wrong with it.
	{
		throw RequestRefusedException("The request state is not valid", static_cast<int>(Response::ErrorCode::INVALID_PARAMS));
	}
}


RequestStateSigner::RequestStateSigner(const std::string& key, std::chrono::milliseconds lifetime):
	_key(key),
	_lifetime(std::clamp(lifetime, std::chrono::milliseconds::zero(), MAX_LIFETIME))
{
	if (key.size() < MIN_KEY_SIZE)
	{
		throw Poco::InvalidArgumentException("A request state signer needs a key of at least " + Poco::NumberFormatter::format(MIN_KEY_SIZE) + " bytes");
	}
}


RequestStateSigner::~RequestStateSigner() = default;


std::string RequestStateSigner::sign(const Poco::JSON::Object::Ptr& state, const std::string& purpose, const RequestContext& context) const
{
	if (state == nullptr)
	{
		throw Poco::InvalidArgumentException("A request state to sign must not be null");
	}
	Poco::JSON::Object::Ptr pPayload = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pPayload->set(STATE_MEMBER, state);
	pPayload->set(EXPIRES_MEMBER, (Poco::Timestamp() + _lifetime).epochMicroseconds());
	std::ostringstream text;
	pPayload->stringify(text);
	const std::string payload = encode(text.str());
	return signature(payload, purpose, context) + SEPARATOR + payload;
}


Poco::JSON::Object::Ptr RequestStateSigner::verify(const std::string& requestState, const std::string& purpose, const RequestContext& context) const
{
	if (requestState.empty()) return Poco::JSON::Object::Ptr();

	// The signature is checked before anything of the state is read: what
	// comes from the client is parsed only once it is known to be ours.
	const std::string::size_type separator = requestState.find(SEPARATOR);
	if (separator == std::string::npos) refuse();
	const std::string payload = requestState.substr(separator + 1);
	if (!Poco::DigestEngine::constantTimeEquals(requestState.substr(0, separator), signature(payload, purpose, context))) refuse();

	Poco::Dynamic::Var parsed;
	try
	{
		Poco::JSON::Parser parser;
		parsed = parser.parse(decode(payload));
	}
	catch (const Poco::JSON::JSONException&)
	{
		refuse();
	}
	if (parsed.type() != typeid(Poco::JSON::Object::Ptr)) refuse();
	const Poco::JSON::Object::Ptr pPayload = parsed.extract<Poco::JSON::Object::Ptr>();
	const Poco::Dynamic::Var expires = pPayload->get(EXPIRES_MEMBER);
	if (!pPayload->isObject(STATE_MEMBER) || !expires.isInteger()) refuse();
	if (Poco::Timestamp().epochMicroseconds() >= expires.convert<Poco::Timestamp::TimeVal>()) refuse();
	return pPayload->getObject(STATE_MEMBER);
}


std::string RequestStateSigner::generateKey()
{
	// A key is made of the random source of the system only.
	std::string key(KEY_SIZE, '\0');
	Poco::RandomBuf::fillFromSystem(key.data(), key.size());
	return key;
}


std::string RequestStateSigner::signature(const std::string& payload, const std::string& purpose, const RequestContext& context) const
{
	// The length of every part goes in as well: no two triples of purpose,
	// principal and payload give the same input.
	Poco::HMACEngine<Poco::SHA2Engine256> hmac(_key);
	for (const std::string* pPart: {&purpose, &context.identity.principal, &payload})
	{
		hmac.update(Poco::NumberFormatter::format(pPart->size()));
		hmac.update(':');
		hmac.update(*pPart);
	}
	return Poco::DigestEngine::digestToHex(hmac.digest());
}


} // namespace Poco::AI::MCP
