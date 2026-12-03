//
// OAuthClient.cpp
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  OAuthClient
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/HTTP/OAuthClient.h"
#include "Poco/AI/MCP/HTTP/Body.h"
#include "Watchdog.h"
#include "Poco/Net/DNS.h"
#include "Poco/Net/HostEntry.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/ProxyConfig.h"
#include "Poco/JSON/Array.h"
#include "Poco/Base64Encoder.h"
#include "Poco/RandomStream.h"
#include "Poco/SHA2Engine.h"
#include "Poco/String.h"
#include <algorithm>
#include <memory>
#include <sstream>
#include <utility>


namespace Poco::AI::MCP::HTTP {


POCO_IMPLEMENT_EXCEPTION(OAuthException, Poco::RuntimeException, "MCP authorization failed")


struct OAuthClient::Challenge
	/// What the WWW-Authenticate header of the MCP server asks for.
{
	std::string resourceMetadata;
		/// The URL of the protected resource metadata, if the header names it.
	std::string scope;
		/// The scopes the request needs, if the header names them.
	std::string error;
};


struct OAuthClient::Server
	/// What the client needs of the metadata of an authorization server.
{
	std::string issuer;
	std::string authorizationEndpoint;
	std::string tokenEndpoint;
	std::string registrationEndpoint;
	std::vector<std::string> authMethods;
		/// The ways a client may name itself to the token endpoint, if the
		/// server lists them.
	std::vector<std::string> scopes;
	bool clientMetadataDocuments = false;
		/// The server takes the URL of a client id metadata document as a
		/// client id.
	bool issuerInResponse = false;
		/// The server says it adds its issuer to its authorization responses.
};


struct OAuthClient::Refusal
	/// The answer of a token endpoint that refuses a grant.
{
	std::string error;
		/// The error code of the answer; empty if it has none.
	std::string reason;
		/// The answer, for an exception.
};


namespace
{
	constexpr std::size_t VERIFIER_BYTES = 32;
	constexpr std::size_t STATE_BYTES = 16;
	constexpr std::size_t ERROR_EXCERPT = 200;
	const std::string AUTH_BASIC("client_secret_basic");
	const std::string AUTH_POST("client_secret_post");
	const std::string AUTH_NONE("none");
	const std::string OFFLINE_ACCESS("offline_access");


	struct Answer
		/// The answer to a request of the client.
	{
		int status = 0;
		std::string body;
	};


	struct Network
		/// An address range: the address of the network and its mask.
	{
		Poco::Net::IPAddress address;
		Poco::Net::IPAddress mask;
	};


	[[nodiscard]] Network network(const std::string& address, unsigned prefix)
	{
		const Poco::Net::IPAddress parsed = Poco::Net::IPAddress::parse(address);
		return Network{parsed, Poco::Net::IPAddress(prefix, parsed.family())};
	}


	[[nodiscard]] const std::vector<Network>& localNetworks()
		/// The addresses of the machine itself: this host and loopback. An
		/// IPv6 address of the local host is one of them after unmapped().
	{
		static const std::vector<Network> networks = {network("0.0.0.0", 8), network("127.0.0.0", 8)};
		return networks;
	}


	[[nodiscard]] const std::vector<Network>& privateNetworks()
		/// The private, shared and link-local address ranges.
	{
		static const std::vector<Network> networks = {
			network("10.0.0.0", 8),
			network("172.16.0.0", 12),
			network("192.168.0.0", 16),
			network("100.64.0.0", 10),
			network("169.254.0.0", 16),
#if defined(POCO_HAVE_IPv6)
			network("fc00::", 7),
			network("fe80::", 10),
			network("fec0::", 10)
#endif
		};
		return networks;
	}


	[[nodiscard]] Poco::Net::IPAddress unmapped(const Poco::Net::IPAddress& address)
		/// The IPv4 address that an IPv4-mapped or IPv4-compatible IPv6
		/// address carries; the address itself otherwise.
	{
		// Both tests are true for every IPv4 address.
		if (!address.isV6() || !(address.isIPv4Mapped() || address.isIPv4Compatible())) return address;
		const Poco::Net::IPAddress::RawIPv6 bytes = address.toV6Bytes();
		return Poco::Net::IPAddress(bytes.data() + Poco::Net::IPAddress::IPv6Size - Poco::Net::IPAddress::IPv4Size, Poco::Net::IPAddress::IPv4Size);
	}


	[[nodiscard]] bool within(const Poco::Net::IPAddress& address, const std::vector<Network>& networks)
	{
		// Without the scope of an IPv6 address: the masks have none, and
		// masking an address of another scope throws.
		const Poco::Net::IPAddress unscoped(address.addr(), address.length());
		return std::ranges::any_of(networks, [&unscoped](const Network& network)
		{
			return unscoped.family() == network.address.family() && (unscoped & network.mask) == network.address;
		});
	}


	[[nodiscard]] std::vector<Poco::Net::IPAddress> addresses(const std::string& host)
		/// The address a host is written as, or else the addresses its name
		/// resolves to; none for a name that does not resolve.
	{
		Poco::Net::IPAddress address;
		if (Poco::Net::IPAddress::tryParse(host, address)) return {address};
		try
		{
			return Poco::Net::DNS::hostByName(host).addresses();
		}
		catch (const Poco::Net::DNSException&)
		{
			return {};
		}
	}


	[[nodiscard]] bool isLocalHost(const std::string& host)
		/// Returns true for localhost and a loopback address, by the text
		/// alone: an answer of the name service does not make a host local.
	{
		Poco::Net::IPAddress address;
		return Poco::icompare(host, "localhost") == 0 || (Poco::Net::IPAddress::tryParse(host, address) && address.isLoopback());
	}


	[[nodiscard]] bool namesLocalHost(const std::string& host)
		/// Returns true for localhost and the names under it, with or
		/// without the dot of the root.
	{
		std::string name = Poco::toLower(host);
		if (!name.empty() && name.back() == '.') name.pop_back();
		return name == "localhost" || name.ends_with(".localhost");
	}


	bool isSecure(const Poco::URI& uri)
		/// Returns true for an https URL, and for an http URL of the local
		/// host.
	{
		if (uri.getHost().empty()) return false;
		return uri.getScheme() == "https" || (uri.getScheme() == "http" && isLocalHost(uri.getHost()));
	}


	std::string formEncode(const std::string& text)
		/// The text as a value of application/x-www-form-urlencoded data.
	{
		std::string encoded;
		Poco::URI::encode(text, "!#$&'()*+,/:;=?@[]%", encoded);
		return encoded;
	}


	std::string form(const std::map<std::string, std::string>& fields)
	{
		std::string text;
		for (const auto& field: fields)
		{
			if (!text.empty()) text += '&';
			text += formEncode(field.first) + '=' + formEncode(field.second);
		}
		return text;
	}


	std::string base64(const std::string& bytes, int options)
	{
		std::ostringstream stream;
		Poco::Base64Encoder encoder(stream, options);
		encoder.rdbuf()->setLineLength(0);
		encoder << bytes;
		encoder.close();
		return stream.str();
	}


	std::string base64URL(const std::string& bytes)
	{
		return base64(bytes, Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING);
	}


	std::string randomText(std::size_t bytes)
		/// Random bytes, in base64 with the URL alphabet.
	{
		// What an authorization rests on is made of the random source of
		// the system only.
		std::string random(bytes, '\0');
		Poco::RandomInputStream stream(Poco::RandomBuf::SOURCE_SYSTEM);
		stream.read(random.data(), static_cast<std::streamsize>(random.size()));
		if (stream.gcount() != static_cast<std::streamsize>(random.size()))
		{
			throw Poco::IOException("Cannot read random bytes for an authorization request");
		}
		return base64URL(random);
	}


	std::string sha256(const std::string& text)
	{
		Poco::SHA2Engine256 engine;
		engine.update(text);
		const Poco::DigestEngine::Digest& digest = engine.digest();
		return std::string(digest.begin(), digest.end());
	}


	std::vector<std::string> words(const std::string& text)
		/// The scopes of a scope string, each once, in their order.
	{
		std::vector<std::string> result;
		std::istringstream stream(text);
		std::string word;
		while (stream >> word)
		{
			if (std::find(result.begin(), result.end(), word) == result.end()) result.push_back(word);
		}
		return result;
	}


	std::vector<std::string> strings(const Poco::JSON::Object::Ptr& pObject, const std::string& name)
		/// The strings of an array member; none without the member.
	{
		std::vector<std::string> result;
		if (!pObject->isArray(name)) return result;
		for (const Poco::Dynamic::Var& value: *pObject->getArray(name))
		{
			if (value.isString()) result.push_back(value.extract<std::string>());
		}
		return result;
	}


	std::string text(const Poco::JSON::Object::Ptr& pObject, const std::string& name)
		/// A string member; empty without it.
	{
		const Poco::Dynamic::Var value = pObject->get(name);
		return value.isString() ? value.extract<std::string>() : std::string();
	}


	bool contains(const std::vector<std::string>& list, const std::string& value)
	{
		return std::find(list.begin(), list.end(), value) != list.end();
	}


	bool lifetime(const Poco::Dynamic::Var& expiresIn, Poco::Int64& seconds)
		/// The lifetime of a token as its answer states it: a number of
		/// seconds that is not negative. One beyond belief, which may be
		/// more than a signed number holds, is taken as the longest the
		/// client believes; anything else states none.
	{
		if (!expiresIn.isInteger() || expiresIn.isBoolean()) return false;
		if (!expiresIn.isSigned())
		{
			const Poco::UInt64 stated = expiresIn.convert<Poco::UInt64>();
			seconds = stated > static_cast<Poco::UInt64>(OAuthClient::MAX_EXPIRES_SECONDS) ? OAuthClient::MAX_EXPIRES_SECONDS : static_cast<Poco::Int64>(stated);
			return true;
		}
		const Poco::Int64 stated = expiresIn.convert<Poco::Int64>();
		if (stated < 0) return false;
		seconds = std::min<Poco::Int64>(stated, OAuthClient::MAX_EXPIRES_SECONDS);
		return true;
	}


	Answer send(const OAuthClient::Params& params, const std::string& method, const Poco::URI& uri, const std::string& body, const std::string& contentType, const std::string& authorization)
		/// Sends a request to the server or the authorization server, on a
		/// session of its own, and reads the answer, which is limited in
		/// size, and in time as a whole: an answer that trickles in does not
		/// hold the client. A redirect is an answer like any other: the
		/// client goes nowhere it was not told to go by the metadata it
		/// checked.
	{
		const Poco::Timestamp deadline = Poco::Timestamp() + params.timeout.totalMicroseconds();
		const auto left = [&deadline]()
		{
			const Poco::Timespan remaining(deadline - Poco::Timestamp());
			if (remaining.totalMilliseconds() <= 0)
			{
				throw Poco::TimeoutException("No answer to a request of the authorization within the timeout");
			}
			return std::max(remaining, Poco::Timespan(0, 1000));
		};
		std::unique_ptr<Poco::Net::HTTPClientSession> pSession = params.sessionFactory ? params.sessionFactory(uri) : createClientSession(uri);
		poco_check_ptr (pSession.get());
		// A proxy cannot reach the client's own machine.
		if (isLocalHost(uri.getHost())) pSession->setProxyConfig(Poco::Net::ProxyConfig());
		pSession->setTimeout(left());
		pSession->setKeepAlive(false);
		std::string path = uri.getPathAndQuery();
		if (path.empty()) path = "/";
		Poco::Net::HTTPRequest request(method, path, Poco::Net::HTTPMessage::HTTP_1_1);
		request.setHost(uri.getHost(), uri.getPort());
		request.set("Accept", "application/json");
		if (!authorization.empty()) request.set("Authorization", authorization);
		if (method == Poco::Net::HTTPRequest::HTTP_POST)
		{
			request.setContentType(contentType);
			request.setContentLength(static_cast<std::streamsize>(body.size()));
		}

		// The session bounds each read and write by itself; the watchdog
		// bounds the request as a whole, from its head to the end of the
		// answer.
		std::unique_ptr<Watchdog> pWatchdog;
		try
		{
			std::ostream& out = pSession->sendRequest(request);
			pWatchdog = std::make_unique<Watchdog>(pSession->socket(), deadline);
			if (method == Poco::Net::HTTPRequest::HTTP_POST) out << body;
			out.flush();
			Poco::Net::HTTPResponse response;
			std::istream& in = pSession->receiveResponse(response);
			Answer answer;
			answer.status = static_cast<int>(response.getStatus());
			answer.body = Impl::readBody(in, params.maxResponseSize, [&pSession, &left]()
			{
				const Poco::Timespan remaining = left();
				if (pSession->connected()) pSession->socket().setReceiveTimeout(remaining);
			});
			// A body that broke off reads as a shorter one, which is not
			// the answer: the watchdog, the session or the length the
			// answer promised tells.
			if (pWatchdog->fired())
			{
				throw Poco::TimeoutException("No answer to a request of the authorization within the timeout");
			}
			if (Impl::brokeOff(*pSession, response, answer.body.size()))
			{
				if (pSession->networkException() != nullptr) pSession->networkException()->rethrow();
				throw Poco::IOException("The answer to a request of the authorization broke off", uri.getHost());
			}
			return answer;
		}
		catch (const Poco::IOException&)
		{
			if (pWatchdog != nullptr && pWatchdog->fired())
			{
				throw Poco::TimeoutException("No answer to a request of the authorization within the timeout");
			}
			throw;
		}
	}


	Poco::JSON::Object::Ptr document(const OAuthClient::Params& params, const Poco::URI& uri)
		/// The JSON object at a URL, or null if there is none.
	{
		try
		{
			const Answer answer = send(params, Poco::Net::HTTPRequest::HTTP_GET, uri, std::string(), std::string(), std::string());
			if (answer.status != static_cast<int>(Poco::Net::HTTPResponse::HTTP_OK)) return Poco::JSON::Object::Ptr();
			return Impl::parseObject(answer.body);
		}
		catch (const Poco::DataFormatException&)
		{
			// More than a metadata document holds.
			return Poco::JSON::Object::Ptr();
		}
	}


	std::string failure(const Answer& answer)
		/// What an authorization server says went wrong, for an exception.
	{
		const Poco::JSON::Object::Ptr pError = Impl::parseObject(answer.body);
		std::string reason = "HTTP " + std::to_string(answer.status);
		if (pError != nullptr && !text(pError, "error").empty())
		{
			reason += ": " + Impl::excerpt(text(pError, "error"), ERROR_EXCERPT);
			if (!text(pError, "error_description").empty()) reason += " (" + Impl::excerpt(text(pError, "error_description"), ERROR_EXCERPT) + ")";
		}
		return reason;
	}


	std::map<std::string, std::string> bearerChallenge(const std::string& header)
		/// The parameters of the Bearer challenge of the WWW-Authenticate
		/// headers of an answer, by their names in lower case; none without
		/// such a challenge. A header holds challenges, each the name of its
		/// scheme and then its parameters, name=value with a value that is
		/// quoted or not, all separated by commas: a name without a value
		/// begins the next challenge, and what is quoted is no name.
	{
		std::map<std::string, std::string> parameters;
		bool bearer = false;
		std::string::size_type pos = 0;
		while (pos < header.size())
		{
			while (pos < header.size() && (header[pos] == ' ' || header[pos] == '\t' || header[pos] == ',')) ++pos;
			const std::string::size_type start = pos;
			while (pos < header.size() && header[pos] != '=' && header[pos] != ',' && header[pos] != ' ' && header[pos] != '\t' && header[pos] != '"') ++pos;
			const std::string name = Poco::toLower(header.substr(start, pos - start));
			std::string::size_type next = pos;
			while (next < header.size() && (header[next] == ' ' || header[next] == '\t')) ++next;
			if (next >= header.size() || header[next] != '=')
			{
				// The scheme of a challenge. A quote that begins no value is
				// passed over, so that the scan goes on.
				if (!name.empty()) bearer = name == "bearer";
				else if (pos < header.size()) ++pos;
				continue;
			}
			pos = next + 1;
			while (pos < header.size() && (header[pos] == ' ' || header[pos] == '\t')) ++pos;
			std::string value;
			if (pos < header.size() && header[pos] == '"')
			{
				++pos;
				while (pos < header.size() && header[pos] != '"')
				{
					if (header[pos] == '\\' && pos + 1 < header.size()) ++pos;
					value += header[pos++];
				}
				if (pos < header.size()) ++pos;
			}
			else
			{
				while (pos < header.size() && header[pos] != ',' && header[pos] != ' ' && header[pos] != '\t') value += header[pos++];
			}
			// The first value of a name counts.
			if (bearer && !name.empty()) parameters.emplace(name, value);
		}
		return parameters;
	}


	bool covers(const Poco::URI& resource, const Poco::URI& endpoint)
		/// Returns true if the resource of the metadata of a server is the
		/// endpoint, or one the endpoint lies under: the same origin, and
		/// the path of the resource, by whole segments, at the start of
		/// that of the endpoint.
	{
		if (resource.getScheme() != endpoint.getScheme() || Poco::icompare(resource.getHost(), endpoint.getHost()) != 0 || resource.getPort() != endpoint.getPort())
		{
			return false;
		}
		std::string under = resource.getPath();
		std::string path = endpoint.getPath();
		if (under.empty() || under.back() != '/') under += '/';
		if (path.empty() || path.back() != '/') path += '/';
		return path.compare(0, under.size(), under) == 0;
	}
}


OAuthClient::OAuthClient(const Poco::URI& endpoint, const Params& params, AuthorizationHandler handler):
	_endpoint(endpoint),
	_params(params),
	_handler(std::move(handler))
{
	if (!_handler)
	{
		throw Poco::InvalidArgumentException("An OAuth client needs an authorization handler");
	}
	if (!isSecure(_endpoint))
	{
		// A token is not sent in the clear.
		throw Poco::InvalidArgumentException("The MCP endpoint of an OAuth client must be an https URL or an http URL of the local host", _endpoint.toString());
	}
	Poco::URI redirect;
	try
	{
		redirect = Poco::URI(_params.redirectURI);
	}
	catch (const Poco::SyntaxException&)
	{
		throw Poco::InvalidArgumentException("The redirect URI of an OAuth client is not a URL", _params.redirectURI);
	}
	if (!isSecure(redirect))
	{
		throw Poco::InvalidArgumentException("The redirect URI of an OAuth client must be an https URL or an http URL of the local host", _params.redirectURI);
	}
	if (!_params.clientMetadataURL.empty())
	{
		Poco::URI document;
		try
		{
			document = Poco::URI(_params.clientMetadataURL);
		}
		catch (const Poco::SyntaxException&)
		{
			throw Poco::InvalidArgumentException("The client metadata URL of an OAuth client is not a URL", _params.clientMetadataURL);
		}
		if (document.getScheme() != "https" || document.getPath().empty() || document.getPath() == "/")
		{
			throw Poco::InvalidArgumentException("The client metadata URL of an OAuth client must be an https URL with a path", _params.clientMetadataURL);
		}
	}
}


OAuthClient::~OAuthClient() = default;


std::string OAuthClient::accessToken() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (_tokens.expiring && _tokens.expires <= Poco::Timestamp()) return std::string();
	return _tokens.accessToken;
}


OAuthClient::Tokens OAuthClient::tokens() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _tokens;
}


void OAuthClient::setTokens(const Tokens& tokens)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_tokens = tokens;
	_requestedScopes = words(tokens.scope);
	// Nothing is known of what the server made of these.
	_refreshed.clear();
}


OAuthClient::Registration OAuthClient::registeredClient() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _registered;
}


void OAuthClient::setRegisteredClient(const Registration& registration)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_registered = registration;
}


void OAuthClient::accepted(const std::string& accessToken)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (_refreshed == accessToken) _refreshed.clear();
}


bool OAuthClient::unregister(const Registration& client)
{
	// Only what the client registered itself can be registered again.
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (_registered.clientId.empty() || _registered.issuer != client.issuer || _registered.clientId != client.clientId) return false;
	_registered = Registration();
	return true;
}


void OAuthClient::forget()
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_tokens = Tokens();
	_registered = Registration();
	_requestedScopes.clear();
	_refreshed.clear();
}


bool OAuthClient::allowed(const Poco::URI& uri) const
{
	// A server elsewhere must not send the client to this machine or into a
	// private network it is not on.
	if (isLocalHost(_endpoint.getHost())) return isSecure(uri);
	if (uri.getScheme() != "https" || uri.getHost().empty() || namesLocalHost(uri.getHost())) return false;
	Poco::Net::IPAddress endpointAddress;
	const bool privateAllowed = _params.privateNetwork
		|| (Poco::Net::IPAddress::tryParse(_endpoint.getHost(), endpointAddress) && within(unmapped(endpointAddress), privateNetworks()));
	return std::ranges::none_of(addresses(uri.getHost()), [privateAllowed](const Poco::Net::IPAddress& address)
	{
		const Poco::Net::IPAddress plain = unmapped(address);
		return within(plain, localNetworks()) || (!privateAllowed && within(plain, privateNetworks()));
	});
}


Poco::URI OAuthClient::locate(const std::string& url, const std::string& what) const
{
	// A URL the server or the authorization server names, which the client
	// goes to only if it may.
	Poco::URI uri;
	try
	{
		uri = Poco::URI(url);
	}
	catch (const Poco::SyntaxException&)
	{
		throw OAuthException(what + " is not a URL", Impl::excerpt(url, ERROR_EXCERPT));
	}
	if (!allowed(uri))
	{
		throw OAuthException(what + " is not a URL the client goes to for this endpoint: it must be https, and of the local host or a private network only for an endpoint there", Impl::excerpt(url, ERROR_EXCERPT));
	}
	return uri;
}


void OAuthClient::authorize(int status, const std::string& challenge, const std::string& refusedToken)
{
	Poco::FastMutex::ScopedLock flow(_flowMutex);

	const std::map<std::string, std::string> parameters = bearerChallenge(challenge);
	const auto parameter = [&parameters](const std::string& name)
	{
		const auto it = parameters.find(name);
		return it != parameters.end() ? it->second : std::string();
	};
	Challenge asked;
	asked.resourceMetadata = parameter("resource_metadata");
	asked.scope = parameter("scope");
	asked.error = parameter("error");
	const bool insufficient = status == static_cast<int>(Poco::Net::HTTPResponse::HTTP_FORBIDDEN);
	if (insufficient && asked.error != "insufficient_scope")
	{
		// Not a matter of scopes: another token would be refused as well.
		throw OAuthException("The MCP server refuses the request", asked.error.empty() ? std::string("HTTP 403") : Impl::excerpt(asked.error, ERROR_EXCERPT));
	}
	{
		// Another request has got a new token while this one waited: it is
		// good for this request as well, if it has the scopes this one
		// lacked.
		Poco::FastMutex::ScopedLock lock(_mutex);
		const bool expired = _tokens.expiring && _tokens.expires <= Poco::Timestamp();
		if (!_tokens.accessToken.empty() && !expired && _tokens.accessToken != refusedToken)
		{
			bool sufficient = true;
			if (insufficient)
			{
				const std::vector<std::string> granted = words(_tokens.scope);
				for (const std::string& scope: words(asked.scope)) sufficient = sufficient && contains(granted, scope);
			}
			if (sufficient) return;
		}
	}

	// The server names its authorization server, and what it is itself.
	const Poco::JSON::Object::Ptr pResource = resourceMetadata(asked);
	const std::vector<std::string> issuers = strings(pResource, "authorization_servers");
	if (issuers.empty())
	{
		throw OAuthException("The metadata of the MCP server names no authorization server");
	}
	const Server server = serverMetadata(issuers.front());
	std::string resource = text(pResource, "resource");
	if (resource.empty())
	{
		// The endpoint, without what names no resource and may be a secret.
		Poco::URI canonical(_endpoint);
		canonical.setUserInfo(std::string());
		canonical.setQuery(std::string());
		canonical.setFragment(std::string());
		resource = canonical.toString();
	}

	Tokens held;
	std::vector<std::string> requested;
	bool refreshedInVain = false;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (_tokens.issuer != server.issuer)
		{
			// The tokens are those of another authorization server, which the
			// server has left, or of none the client knows: they are of no
			// use with this one, and a refresh token is not shown to it.
			_tokens = Tokens();
			_requestedScopes.clear();
			_refreshed.clear();
		}
		if (!_registered.issuer.empty() && _registered.issuer != server.issuer) _registered = Registration();
		held = _tokens;
		requested = _requestedScopes;
		// The server refuses the very token the last refresh got: another
		// refresh would get one like it.
		refreshedInVain = !refusedToken.empty() && refusedToken == _refreshed;
	}
	Registration client = registration(server);

	// A token that has expired, or that the server takes no more, is
	// renewed without the user where the client has a refresh token. A
	// token of too small a scope needs the user, and so does one the server
	// refuses right after its renewal.
	if (!insufficient && !refreshedInVain && !held.refreshToken.empty())
	{
		Refusal refusal;
		if (refresh(server, client, resource, held, refusal)) return;
		// The authorization server knows the client no more, which
		// registered itself: it registers again before the user is asked.
		if (refusal.error == "invalid_client" && unregister(client)) client = registration(server);
	}

	// The scopes the server asks for now, with those asked for before, so
	// that a new token does not lose what the old one had; or else those the
	// server lists as the ones a client needs.
	std::vector<std::string> scopes(requested);
	std::vector<std::string> wanted = words(asked.scope);
	if (wanted.empty() && scopes.empty()) wanted = strings(pResource, "scopes_supported");
	for (const std::string& scope: wanted)
	{
		if (!contains(scopes, scope)) scopes.push_back(scope);
	}
	if (_params.refreshTokens && contains(server.scopes, OFFLINE_ACCESS) && !contains(scopes, OFFLINE_ACCESS))
	{
		scopes.push_back(OFFLINE_ACCESS);
	}
	authorizeUser(server, client, resource, Poco::cat(std::string(" "), scopes.begin(), scopes.end()));
}


Poco::JSON::Object::Ptr OAuthClient::resourceMetadata(const Challenge& challenge) const
{
	// From the URL the server names, or else from the well-known URL for the
	// path of the endpoint, and then from that of its host.
	std::vector<Poco::URI> candidates;
	if (!challenge.resourceMetadata.empty())
	{
		candidates.push_back(locate(challenge.resourceMetadata, "The resource metadata URL of the MCP server"));
	}
	else
	{
		const std::string wellKnown("/.well-known/oauth-protected-resource");
		Poco::URI base(_endpoint);
		base.setQuery(std::string());
		base.setFragment(std::string());
		if (!_endpoint.getPath().empty() && _endpoint.getPath() != "/")
		{
			Poco::URI withPath(base);
			withPath.setPath(wellKnown + _endpoint.getPath());
			candidates.push_back(withPath);
		}
		base.setPath(wellKnown);
		candidates.push_back(base);
	}
	for (const Poco::URI& candidate: candidates)
	{
		const Poco::JSON::Object::Ptr pMetadata = document(_params, candidate);
		if (pMetadata == nullptr) continue;

		// A token is asked for the resource the metadata names: metadata for
		// another resource would have the client ask for a token that is
		// good elsewhere.
		const std::string resource = text(pMetadata, "resource");
		if (!resource.empty())
		{
			Poco::URI named;
			try
			{
				named = Poco::URI(resource);
			}
			catch (const Poco::SyntaxException&)
			{
				throw OAuthException("The metadata of the MCP server names a resource that is not a URL", Impl::excerpt(resource, ERROR_EXCERPT));
			}
			if (!covers(named, _endpoint))
			{
				throw OAuthException("The metadata of the MCP server is for another resource", Impl::excerpt(resource, ERROR_EXCERPT));
			}
		}
		return pMetadata;
	}
	throw OAuthException("The MCP server has no protected resource metadata");
}


OAuthClient::Server OAuthClient::serverMetadata(const std::string& issuer) const
{
	const Poco::URI base = locate(issuer, "The authorization server of the MCP server");
	std::string path = base.getPath();
	if (path == "/") path.clear();

	// OAuth 2.0 metadata first, then OpenID Connect Discovery; for an issuer
	// with a path, with the path behind the well-known part, and then the
	// well-known part behind the path.
	std::vector<std::string> paths;
	paths.push_back("/.well-known/oauth-authorization-server" + path);
	paths.push_back("/.well-known/openid-configuration" + path);
	if (!path.empty()) paths.push_back(path + "/.well-known/openid-configuration");

	for (const std::string& candidate: paths)
	{
		Poco::URI uri(base);
		uri.setPath(candidate);
		uri.setQuery(std::string());
		uri.setFragment(std::string());
		const Poco::JSON::Object::Ptr pMetadata = document(_params, uri);
		if (pMetadata == nullptr) continue;

		// The metadata is that of the issuer the client asked for: one that
		// names another could send the client to endpoints of its choice.
		Server server;
		server.issuer = text(pMetadata, "issuer");
		if (server.issuer != issuer)
		{
			throw OAuthException("The metadata of the authorization server names another issuer", Impl::excerpt(server.issuer, ERROR_EXCERPT));
		}
		server.authorizationEndpoint = text(pMetadata, "authorization_endpoint");
		server.tokenEndpoint = text(pMetadata, "token_endpoint");
		server.registrationEndpoint = text(pMetadata, "registration_endpoint");
		if (server.authorizationEndpoint.empty() || server.tokenEndpoint.empty())
		{
			throw OAuthException("The metadata of the authorization server lacks an endpoint");
		}
		(void) locate(server.authorizationEndpoint, "The authorization endpoint");
		(void) locate(server.tokenEndpoint, "The token endpoint");
		// Without PKCE an authorization code that someone else got hold of
		// could be traded for a token.
		if (!contains(strings(pMetadata, "code_challenge_methods_supported"), "S256"))
		{
			throw OAuthException("The authorization server does not support PKCE with S256");
		}
		server.authMethods = strings(pMetadata, "token_endpoint_auth_methods_supported");
		server.scopes = strings(pMetadata, "scopes_supported");
		const Poco::Dynamic::Var documents = pMetadata->get("client_id_metadata_document_supported");
		server.clientMetadataDocuments = documents.isBoolean() && documents.extract<bool>();
		const Poco::Dynamic::Var issuerInResponse = pMetadata->get("authorization_response_iss_parameter_supported");
		server.issuerInResponse = issuerInResponse.isBoolean() && issuerInResponse.extract<bool>();
		return server;
	}
	throw OAuthException("The authorization server has no metadata", Impl::excerpt(issuer, ERROR_EXCERPT));
}


OAuthClient::Registration OAuthClient::registration(const Server& server)
{
	// A client the application registered with this authorization server
	// comes first; one registered with another is of no use here.
	for (const Registration& known: _params.registrations)
	{
		if (known.issuer == server.issuer) return known;
	}
	if (server.clientMetadataDocuments && !_params.clientMetadataURL.empty())
	{
		Registration document;
		document.issuer = server.issuer;
		document.clientId = _params.clientMetadataURL;
		document.tokenEndpointAuthMethod = AUTH_NONE;
		return document;
	}
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (_registered.issuer == server.issuer && !_registered.clientId.empty()) return _registered;
	}
	if (!_params.dynamicRegistration || server.registrationEndpoint.empty())
	{
		throw OAuthException("The client is not registered with the authorization server, and cannot register itself", Impl::excerpt(server.issuer, ERROR_EXCERPT));
	}

	Poco::JSON::Array::Ptr pRedirects = new Poco::JSON::Array;
	pRedirects->add(_params.redirectURI);
	Poco::JSON::Array::Ptr pGrants = new Poco::JSON::Array;
	pGrants->add(std::string("authorization_code"));
	pGrants->add(std::string("refresh_token"));
	Poco::JSON::Array::Ptr pResponses = new Poco::JSON::Array;
	pResponses->add(std::string("code"));
	Poco::JSON::Object::Ptr pRequest = new Poco::JSON::Object;
	pRequest->set("client_name", _params.clientName);
	pRequest->set("redirect_uris", pRedirects);
	pRequest->set("grant_types", pGrants);
	pRequest->set("response_types", pResponses);
	// A client on the machine of its user, which keeps no secret.
	pRequest->set("application_type", "native");
	pRequest->set("token_endpoint_auth_method", AUTH_NONE);
	std::ostringstream body;
	pRequest->stringify(body);

	const Answer answer = send(_params, Poco::Net::HTTPRequest::HTTP_POST, locate(server.registrationEndpoint, "The registration endpoint"), body.str(), "application/json", std::string());
	const Poco::JSON::Object::Ptr pRegistered = Impl::parseObject(answer.body);
	if ((answer.status != static_cast<int>(Poco::Net::HTTPResponse::HTTP_OK) && answer.status != static_cast<int>(Poco::Net::HTTPResponse::HTTP_CREATED))
		|| pRegistered == nullptr || text(pRegistered, "client_id").empty())
	{
		throw OAuthException("The authorization server did not register the client", failure(answer));
	}
	Registration registered;
	registered.issuer = server.issuer;
	registered.clientId = text(pRegistered, "client_id");
	registered.clientSecret = text(pRegistered, "client_secret");
	registered.tokenEndpointAuthMethod = text(pRegistered, "token_endpoint_auth_method");
	Poco::FastMutex::ScopedLock lock(_mutex);
	_registered = registered;
	return registered;
}


bool OAuthClient::refresh(const Server& server, const Registration& client, const std::string& resource, const Tokens& held, Refusal& refusal)
{
	// With the refresh token the authorization began with, whose issuer was
	// checked: not with one the application has given the client meanwhile.
	std::map<std::string, std::string> grant;
	grant["grant_type"] = "refresh_token";
	grant["refresh_token"] = held.refreshToken;
	grant["resource"] = resource;
	if (requestTokens(server, client, grant, held.scope, refusal)) return true;

	// The authorization server refuses the refresh token: it is of no use
	// any more, and the user is asked again. Any other failure, an
	// authorization server that is down for a moment, leaves the refresh
	// token as good as it was, and ends the request with its exception.
	Poco::FastMutex::ScopedLock lock(_mutex);
	_tokens = Tokens();
	_refreshed.clear();
	return false;
}


void OAuthClient::authorizeUser(const Server& server, const Registration& client, const std::string& resource, const std::string& scope)
{
	// The verifier stays with the client, which proves with it at the token
	// endpoint that the code is its own; the state tells the answer to this
	// request from any other.
	const std::string verifier = randomText(VERIFIER_BYTES);
	const std::string state = randomText(STATE_BYTES);
	Poco::URI authorization = locate(server.authorizationEndpoint, "The authorization endpoint");
	authorization.addQueryParameter("response_type", "code");
	authorization.addQueryParameter("client_id", client.clientId);
	authorization.addQueryParameter("redirect_uri", _params.redirectURI);
	authorization.addQueryParameter("state", state);
	authorization.addQueryParameter("code_challenge", base64URL(sha256(verifier)));
	authorization.addQueryParameter("code_challenge_method", "S256");
	authorization.addQueryParameter("resource", resource);
	if (!scope.empty()) authorization.addQueryParameter("scope", scope);
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		for (const std::string& word: words(scope))
		{
			if (!contains(_requestedScopes, word)) _requestedScopes.push_back(word);
		}
	}

	const std::string answer = _handler(authorization.toString());
	Poco::URI redirected;
	try
	{
		redirected = Poco::URI(answer);
	}
	catch (const Poco::SyntaxException&)
	{
		throw OAuthException("The answer of the authorization is not a URL");
	}
	const Poco::URI expected(_params.redirectURI);
	if (redirected.getScheme() != expected.getScheme() || Poco::icompare(redirected.getHost(), expected.getHost()) != 0
		|| redirected.getPort() != expected.getPort() || redirected.getPath() != expected.getPath())
	{
		throw OAuthException("The answer of the authorization did not come to the redirect URI of the client");
	}
	std::map<std::string, std::string> query;
	for (const auto& parameter: redirected.getQueryParameters()) query.emplace(parameter.first, parameter.second);

	// An answer to another request, or one made up, is none.
	if (query.count("state") == 0 || query["state"] != state)
	{
		throw OAuthException("The answer of the authorization does not belong to the request");
	}
	// The issuer of the answer is the authorization server the client went
	// to, compared as the strings they are: an answer of another server
	// would have the client take its code, or its error, to this one.
	if (query.count("iss") > 0 ? query["iss"] != server.issuer : server.issuerInResponse)
	{
		throw OAuthException("The answer of the authorization is not from the authorization server of the request");
	}
	if (query.count("error") > 0)
	{
		std::string reason = Impl::excerpt(query["error"], ERROR_EXCERPT);
		if (query.count("error_description") > 0) reason += " (" + Impl::excerpt(query["error_description"], ERROR_EXCERPT) + ")";
		throw OAuthException("The authorization server refused the authorization", reason);
	}
	if (query.count("code") == 0 || query["code"].empty())
	{
		throw OAuthException("The answer of the authorization has no code");
	}

	std::map<std::string, std::string> grant;
	grant["grant_type"] = "authorization_code";
	grant["code"] = query["code"];
	grant["redirect_uri"] = _params.redirectURI;
	grant["code_verifier"] = verifier;
	grant["resource"] = resource;
	Refusal refusal;
	if (!requestTokens(server, client, grant, scope, refusal))
	{
		// A client that registered itself and that the authorization server
		// knows no more registers again with the next authorization.
		if (refusal.error == "invalid_client") (void) unregister(client);
		throw OAuthException("The authorization server issued no token", refusal.reason);
	}
}


bool OAuthClient::requestTokens(const Server& server, const Registration& client, const std::map<std::string, std::string>& grant, const std::string& scope, Refusal& refusal)
{
	// How the client names itself: as it was registered, or else with its
	// secret in the Authorization header if it has one and the server takes
	// that, in the body if the server takes only that, and by its id alone
	// without a secret.
	std::string method = client.tokenEndpointAuthMethod;
	if (method.empty())
	{
		if (client.clientSecret.empty()) method = AUTH_NONE;
		else if (server.authMethods.empty() || contains(server.authMethods, AUTH_BASIC)) method = AUTH_BASIC;
		else if (contains(server.authMethods, AUTH_POST)) method = AUTH_POST;
		else method = AUTH_BASIC;
	}
	std::map<std::string, std::string> fields(grant);
	std::string authorization;
	if (method == AUTH_BASIC)
	{
		authorization = "Basic " + base64(formEncode(client.clientId) + ':' + formEncode(client.clientSecret), 0);
	}
	else if (method == AUTH_POST)
	{
		fields["client_id"] = client.clientId;
		fields["client_secret"] = client.clientSecret;
	}
	else if (method == AUTH_NONE)
	{
		fields["client_id"] = client.clientId;
	}
	else
	{
		throw OAuthException("The client cannot name itself to the token endpoint as it is registered to", Impl::excerpt(method, ERROR_EXCERPT));
	}

	const Answer answer = send(_params, Poco::Net::HTTPRequest::HTTP_POST, locate(server.tokenEndpoint, "The token endpoint"), form(fields), "application/x-www-form-urlencoded", authorization);
	const Poco::JSON::Object::Ptr pTokens = Impl::parseObject(answer.body);
	if (answer.status != static_cast<int>(Poco::Net::HTTPResponse::HTTP_OK) || pTokens == nullptr)
	{
		// The authorization server refuses the grant: the code or the
		// refresh token is good no more, the server knows the client no
		// more, or the grant is not good for what was asked. The same
		// request would be refused again. A server that asks the client to
		// wait, or that is out of order, refuses nothing.
		const bool refused = answer.status >= 400 && answer.status < 500
			&& answer.status != static_cast<int>(Poco::Net::HTTPResponse::HTTP_REQUEST_TIMEOUT)
			&& answer.status != static_cast<int>(Poco::Net::HTTPResponse::HTTP_TOO_MANY_REQUESTS);
		if (refused)
		{
			refusal.error = pTokens != nullptr ? text(pTokens, "error") : std::string();
			refusal.reason = failure(answer);
			return false;
		}
		throw OAuthException("The authorization server issued no token", failure(answer));
	}
	Tokens tokens;
	tokens.accessToken = text(pTokens, "access_token");
	if (tokens.accessToken.empty() || Poco::icompare(text(pTokens, "token_type"), "Bearer") != 0)
	{
		throw OAuthException("The authorization server issued no bearer token");
	}
	tokens.refreshToken = text(pTokens, "refresh_token");
	tokens.scope = text(pTokens, "scope").empty() ? scope : text(pTokens, "scope");
	tokens.issuer = server.issuer;
	Poco::Int64 seconds = 0;
	if (lifetime(pTokens->get("expires_in"), seconds))
	{
		tokens.expiring = true;
		tokens.expires = Poco::Timestamp() + seconds*Poco::Timestamp::resolution();
	}

	Poco::FastMutex::ScopedLock lock(_mutex);
	// A refresh that issues no new refresh token leaves the old one good.
	if (tokens.refreshToken.empty() && grant.count("refresh_token") > 0) tokens.refreshToken = grant.at("refresh_token");
	_tokens = tokens;
	// The token a refresh got is remembered until the server takes it; one
	// the user was asked for is none a refresh got.
	_refreshed = grant.count("refresh_token") > 0 ? tokens.accessToken : std::string();
	return true;
}


} // namespace Poco::AI::MCP::HTTP
