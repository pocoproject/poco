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
#include "Poco/AI/MCP/HTTP/SessionFactory.h"
#include "Poco/AI/MCP/HTTP/Watchdog.h"
#include "Authorization.h"
#include "Poco/AI/MCP/Timeout.h"
#include "Poco/Net/DNS.h"
#include "Poco/Net/HostEntry.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/JSON/Array.h"
#include "Poco/Ascii.h"
#include "Poco/Base64Encoder.h"
#include "Poco/DigestEngine.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/NumberFormatter.h"
#include "Poco/RandomStream.h"
#include "Poco/SHA2Engine.h"
#include "Poco/String.h"
#include "Poco/StringTokenizer.h"
#include "Poco/Thread.h"
#include "Poco/Timespan.h"
#include <algorithm>
#include <bit>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <istream>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <ostream>
#include <set>
#include <sstream>
#include <system_error>
#include <thread>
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
	std::string description;
		/// The description of the error, if the header has one.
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


struct OAuthClient::Flow
	/// One authorization or renewal, from its beginning to its tokens.
{
	Poco::UInt64 generation = 0;
		/// The generation of what the client holds when it began.
	std::optional<Poco::Clock> deadline;
		/// When a renewal must be done. An authorization has none, as it
		/// takes as long as its user takes: each of its requests has its own.
	std::string metadataURL;
		/// The URL that gave the resource metadata.
	Server server;
	std::string resource;
		/// The resource the token is for.
	std::string scope;
		/// The scopes to ask the user for.
	std::string registrationScope;
		/// Those and the others the resource lists, which the client may
		/// come to ask for.
	bool consent = false;
		/// The authorization server is to ask the user for consent.
	Poco::UInt64 refreshBlocked = 0;
		/// What _refreshBlocked was when an authorization began.
};


struct OAuthClient::Held
	/// What the client has for an authorization server when an
	/// authorization begins.
{
	Tokens tokens;
	std::vector<std::string> requestedScopes;
	bool refreshedInVain = false;
		/// The server refuses the very token the last refresh got: another
		/// refresh would get one like it.
};


struct OAuthClient::Attempt
	/// One request of an authorization to the user.
{
	std::string verifier;
		/// The PKCE code verifier.
	std::string state;
};


namespace
{
	constexpr std::size_t VERIFIER_BYTES = 32;
	constexpr std::size_t STATE_BYTES = 16;
	constexpr std::size_t NONCE_BYTES = 16;
	const std::string AUTH_BASIC("client_secret_basic");
	const std::string AUTH_POST("client_secret_post");
	const std::string AUTH_NONE("none");
	const std::string OFFLINE_ACCESS("offline_access");
	const std::string OPENID("openid");
	const std::vector<std::string> REFUSAL_ERRORS = {
		"access_denied", "invalid_client", "invalid_grant", "invalid_request", "invalid_scope", "invalid_target",
		"unauthorized_client", "unsupported_grant_type"
	};
		/// The error codes of RFC 6749 and RFC 8707 that refuse a grant.
	const std::vector<std::string> PASSING_ERRORS = {
		"fatal_error", "internal_error", "quota_exceeded", "rate_limit_exceeded", "ratelimited", "request_timeout",
		"server_error", "service_unavailable", "slow_down", "temporarily_unavailable", "too_many_requests"
	};
		/// The error codes of a trouble that passes: those of RFC 6749 and
		/// RFC 8628, and some that servers have of their own.
	const std::vector<std::string> UNKNOWN_CLIENT_ERRORS = {"invalid_client", "unauthorized_client"};
		/// The error codes of a token endpoint that does not know the client
		/// id: that of RFC 6749, and one that some MCP servers use in its
		/// place.
	const std::string WELL_KNOWN_RESOURCE_PATH("/.well-known/oauth-protected-resource");
	const Poco::Timespan SHORTEST_WAIT(0, 1000);
		/// The least time a read is given: a timeout of zero would wait
		/// without a limit.
	constexpr long LOCK_POLL_MILLISECONDS = 10;
	const Poco::Timespan RENEWAL_PAUSE(60, 0);
		/// How long after a renewal that failed no other is tried: an
		/// authorization server that is out of order must not hold up every
		/// request.


	struct Host
		/// What the lookup of a host gave.
	{
		std::vector<Poco::Net::IPAddress> addresses;
		std::shared_ptr<const Poco::Exception> pFailure;
			/// The exception of a lookup that failed.
	};


	struct Request
		/// A request of the client to the server or the authorization server.
	{
		std::string method = Poco::Net::HTTPRequest::HTTP_GET;
		Poco::URI uri;
		std::optional<Host> host;
			/// The host of the URL, if its addresses were checked.
		std::string body;
			/// The body of a POST request.
		std::string contentType;
		std::string authorization;
			/// The Authorization header; empty for none.
	};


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
		/// The private, shared, benchmarking (RFC 2544), link-local and local
		/// NAT64 (RFC 8215) address ranges.
	{
		static const std::vector<Network> networks = {
			network("10.0.0.0", 8),
			network("172.16.0.0", 12),
			network("192.168.0.0", 16),
			network("100.64.0.0", 10),
			network("169.254.0.0", 16),
			network("198.18.0.0", 15),
			network("64:ff9b:1::", 48),
			network("fc00::", 7),
			network("fe80::", 10),
			network("fec0::", 10)
		};
		return networks;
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


	[[nodiscard]] Poco::Net::IPAddress unmapped(const Poco::Net::IPAddress& address)
		/// The IPv4 address that an IPv6 address carries; the address itself
		/// if it carries none.
	{
		// In its last bytes: IPv4-compatible and IPv4-mapped (RFC 4291, section
		// 2.5.5), IPv4-translated (RFC 2765, section 2.1) and NAT64 (RFC 6052,
		// section 2.1). Behind the prefix: 6to4 (RFC 3056, section 2).
		static const std::vector<Network> IN_LAST_BYTES = {network("::", 96), network("::ffff:0:0", 96), network("::ffff:0:0:0", 96), network("64:ff9b::", 96)};
		static const std::vector<Network> SIX_TO_FOUR = {network("2002::", 16)};
		constexpr std::size_t SIX_TO_FOUR_OFFSET = 2;

		std::size_t offset = Poco::Net::IPAddress::IPv6Size - Poco::Net::IPAddress::IPv4Size;
		if (within(address, SIX_TO_FOUR)) offset = SIX_TO_FOUR_OFFSET;
		else if (!within(address, IN_LAST_BYTES)) return address;
		const Poco::Net::IPAddress::RawIPv6 bytes = address.toV6Bytes();
		return Poco::Net::IPAddress(&bytes[offset], Poco::Net::IPAddress::IPv4Size);
	}


	[[nodiscard]] bool namesLocalHost(const std::string& host)
		/// Returns true for localhost and the names under it, with or
		/// without the dot of the root.
	{
		std::string name = Poco::toLower(host);
		if (!name.empty() && name.back() == '.') name.pop_back();
		return name == "localhost" || name.ends_with(".localhost");
	}


	[[nodiscard]] bool isSecure(const Poco::URI& uri)
		/// Returns true for an https URL, and for an http URL of the local
		/// host.
	{
		if (uri.getHost().empty()) return false;
		return uri.getScheme() == "https" || (uri.getScheme() == "http" && isLocalHost(uri.getHost()));
	}


	[[nodiscard]] std::string formEncode(const std::string& text)
		/// The text as a value of application/x-www-form-urlencoded data.
	{
		std::string encoded;
		Poco::URI::encode(text, "!#$&'()*+,/:;=?@[]%", encoded);
		return encoded;
	}


	[[nodiscard]] std::string form(const std::map<std::string, std::string>& fields)
	{
		std::string text;
		for (const auto& field: fields)
		{
			if (!text.empty()) text += '&';
			text += formEncode(field.first) + '=' + formEncode(field.second);
		}
		return text;
	}


	[[nodiscard]] std::string base64(const std::string& bytes, int options)
	{
		std::ostringstream stream;
		Poco::Base64Encoder encoder(stream, options);
		encoder.rdbuf()->setLineLength(0);
		encoder << bytes;
		encoder.close();
		return stream.str();
	}


	[[nodiscard]] std::string base64URL(const std::string& bytes)
	{
		return base64(bytes, Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING);
	}


	[[nodiscard]] std::string randomText(std::size_t bytes)
		/// Random bytes, in base64 with the URL alphabet.
	{
		// What an authorization rests on is made of the random source of
		// the system only.
		std::string random(bytes, '\0');
		Poco::RandomBuf::fillFromSystem(random.data(), random.size());
		return base64URL(random);
	}


	[[nodiscard]] std::string sha256(const std::string& text)
	{
		Poco::SHA2Engine256 engine;
		engine.update(text);
		const Poco::DigestEngine::Digest& digest = engine.digest();
		return std::string(digest.begin(), digest.end());
	}


	[[nodiscard]] std::vector<std::string> words(const std::string& text)
		/// The scopes of a scope string, each once, in their order.
	{
		std::vector<std::string> result;
		std::set<std::string> seen;
		std::istringstream stream(text);
		std::string word;
		while (stream >> word)
		{
			if (seen.insert(word).second) result.push_back(word);
		}
		return result;
	}


	[[nodiscard]] std::vector<std::string> strings(const Poco::JSON::Object::Ptr& pObject, const std::string& name)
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


	[[nodiscard]] std::string text(const Poco::JSON::Object::Ptr& pObject, const std::string& name)
		/// A string member; empty without it.
	{
		const Poco::Dynamic::Var value = pObject->get(name);
		return value.isString() ? value.extract<std::string>() : std::string();
	}


	[[nodiscard]] bool contains(const std::vector<std::string>& list, const std::string& value)
	{
		return std::find(list.begin(), list.end(), value) != list.end();
	}


	[[nodiscard]] bool containsAll(const std::vector<std::string>& list, const std::vector<std::string>& wanted)
		/// Returns true if list has every scope of wanted. Both may come from
		/// a server, which names as many as its answer holds.
	{
		const std::set<std::string> listed(list.begin(), list.end());
		return std::ranges::all_of(wanted, [&listed](const std::string& scope) { return listed.contains(scope); });
	}


	[[nodiscard]] std::string scopeOf(std::vector<std::string> scopes, const std::vector<std::string>& more)
		/// The scopes, and those of more that are not among them, separated
		/// by spaces.
	{
		std::set<std::string> listed(scopes.begin(), scopes.end());
		for (const std::string& scope: more)
		{
			if (listed.insert(scope).second) scopes.push_back(scope);
		}
		return Poco::cat(std::string(" "), scopes.begin(), scopes.end());
	}


	[[nodiscard]] bool lifetime(const Poco::Dynamic::Var& expiresIn, Poco::Int64& seconds)
		/// The lifetime of a token as its answer states it: a number of
		/// seconds greater than zero. One beyond belief, which may be more
		/// than a signed number holds, is taken as the longest the client
		/// believes; anything else states none. That goes for zero too: a
		/// token that is of no use from the start would not have been issued.
	{
		if (!expiresIn.isInteger() || expiresIn.isBoolean()) return false;
		if (!expiresIn.isSigned())
		{
			const Poco::UInt64 stated = expiresIn.convert<Poco::UInt64>();
			if (stated == 0) return false;
			seconds = stated > static_cast<Poco::UInt64>(OAuthClient::MAX_EXPIRES.count()) ? OAuthClient::MAX_EXPIRES.count() : static_cast<Poco::Int64>(stated);
			return true;
		}
		const Poco::Int64 stated = expiresIn.convert<Poco::Int64>();
		if (stated <= 0) return false;
		seconds = std::min<Poco::Int64>(stated, OAuthClient::MAX_EXPIRES.count());
		return true;
	}


	[[nodiscard]] Poco::Timespan timeLeft(const Poco::Clock& deadline, const std::string& host)
		/// The time a request to the host has left until its deadline, at
		/// least the shortest wait. Throws a TimeoutException when none is
		/// left.
	{
		const Poco::Timespan remaining(deadline - Poco::Clock());
		if (remaining.totalMilliseconds() <= 0)
		{
			throw Poco::TimeoutException("No answer to a request of the authorization within the timeout", host);
		}
		return std::max(remaining, SHORTEST_WAIT);
	}


	[[nodiscard]] Host resolved(const std::string& name)
		/// What the name service has for a name, however long it takes.
	{
		Host host;
		try
		{
			host.addresses = Poco::Net::DNS::hostByName(name).addresses();
		}
		catch (const Poco::Exception& exc)
		{
			host.pFailure.reset(exc.clone());
		}
#if defined(POCO_SOCKETADDRESS_PREFER_IPv4)
		// The first address is the one of a SocketAddress for the name.
		std::ranges::stable_sort(host.addresses, {}, &Poco::Net::IPAddress::family);
#endif
		return host;
	}


	struct Lookup
		/// The lookup of a name, on a thread of its own: it takes as long as
		/// the name service takes, and cannot be ended. The thread uses
		/// nothing but this, and ends when the lookup does, whether or not
		/// anyone waits for it.
	{
		std::mutex mutex;
		std::condition_variable ended;
		bool done = false;
		Host host;
	};


	[[nodiscard]] std::shared_ptr<Lookup> startLookup(const std::string& name)
		/// Starts the lookup of a name. Throws a SystemException if it gets no
		/// thread.
	{
		const std::shared_ptr<Lookup> pLookup = std::make_shared<Lookup>();
		try
		{
			std::thread([pLookup, name]()
			{
				Host host;
				try
				{
					host = resolved(name);
				}
				catch (...)
				{
					// The request that needs an address says that there is none.
				}
				{
					std::scoped_lock lock(pLookup->mutex);
					pLookup->host = std::move(host);
					pLookup->done = true;
				}
				pLookup->ended.notify_all();
			}).detach();
		}
		catch (const std::system_error& exc)
		{
			throw Poco::SystemException("Cannot start the lookup of a host", exc.what());
		}
		return pLookup;
	}


	[[nodiscard]] Host lookUp(const std::string& name, const Poco::Clock& deadline)
		/// The address a host is written as, or else what the lookup of its
		/// name gives. Throws a TimeoutException if that is not there by the
		/// deadline.
	{
		if (Poco::Net::IPAddress address; Poco::Net::IPAddress::tryParse(name, address)) return Host{{address}, nullptr};

		// While a name service does not answer, a request after the other may
		// ask for the same name: they share the lookup that is under way.
		static std::mutex mutex;
		static std::map<std::string, std::shared_ptr<Lookup>> lookups;
		std::shared_ptr<Lookup> pLookup;
		{
			std::scoped_lock lock(mutex);
			std::erase_if(lookups, [](const auto& entry)
			{
				std::scoped_lock lookupLock(entry.second->mutex);
				return entry.second->done;
			});
			const auto it = lookups.find(name);
			pLookup = it != lookups.end() ? it->second : startLookup(name);
			lookups[name] = pLookup;
		}
		std::unique_lock lock(pLookup->mutex);
		if (!pLookup->ended.wait_for(lock, std::chrono::microseconds(timeLeft(deadline, name).totalMicroseconds()), [&pLookup]() { return pLookup->done; }))
		{
			throw Poco::TimeoutException("No answer to the lookup of a host of the authorization within the timeout", name);
		}
		return pLookup->host;
	}


	[[nodiscard]] std::unique_ptr<Poco::Net::HTTPClientSession> session(const OAuthClient::Params& params, const Poco::URI& uri)
		/// A session of its own for a request to uri, without keep-alive.
	{
		std::unique_ptr<Poco::Net::HTTPClientSession> pSession = Impl::newSession(params.sessionFactory, uri);
		pSession->setKeepAlive(false);
		return pSession;
	}


	void setAddress(Poco::Net::HTTPClientSession& session, const Request& request, const Poco::Clock& deadline)
		/// Has a session that would look the host of the request up connect
		/// to the address that was checked. The session would wait for the
		/// name service without a limit, and might get another address.
	{
		const std::string& name = request.uri.getHost();
		const bool usesProxy = !session.getProxyHost().empty() && !session.bypassProxy();
		if (session.connected() || usesProxy || session.getHost() != name) return;
		const Host host = request.host.has_value() ? *request.host : lookUp(name, deadline);
		if (host.pFailure != nullptr) host.pFailure->rethrow();
		if (host.addresses.empty()) throw Poco::Net::HostNotFoundException("No address found for host", name);
		// The one that the session would connect to by itself.
		session.setResolvedAddress(host.addresses.front());
	}


	[[nodiscard]] Poco::Net::HTTPRequest head(const Request& request)
		/// The head of the HTTP request for request.
	{
		const Poco::URI& uri = request.uri;
		Poco::Net::HTTPRequest httpRequest(request.method, requestTarget(uri), Poco::Net::HTTPMessage::HTTP_1_1);
		httpRequest.setHost(uri.getHost(), uri.getPort());
		httpRequest.set("Accept", "application/json");
		if (!request.authorization.empty()) httpRequest.set("Authorization", request.authorization);
		if (request.method == Poco::Net::HTTPRequest::HTTP_POST)
		{
			httpRequest.setContentType(request.contentType);
			httpRequest.setContentLength(static_cast<std::streamsize>(request.body.size()));
		}
		return httpRequest;
	}


	[[nodiscard]] Answer send(const OAuthClient::Params& params, const Request& request, const Poco::Clock& deadline)
		/// Sends a request on a session of its own and reads the answer,
		/// limited in size and by the deadline. A redirect is returned, not
		/// followed.
	{
		const Poco::URI& uri = request.uri;
		// The session bounds each step by itself; the watchdog bounds the
		// request as a whole. It outlives the session, which over TLS waits
		// for the server when it ends.
		std::unique_ptr<Impl::Watchdog> pWatchdog;
		std::unique_ptr<Poco::Net::HTTPClientSession> pSession = session(params, uri);
		if (params.sessionFactory == nullptr) setAddress(*pSession, request, deadline);
		pSession->setTimeout(timeLeft(deadline, uri.getHost()));
		const bool post = request.method == Poco::Net::HTTPRequest::HTTP_POST;
		Poco::Net::HTTPRequest httpRequest = head(request);

		pWatchdog = std::make_unique<Impl::Watchdog>(pSession->socket(), deadline);
		try
		{
			std::ostream& out = pSession->sendRequest(httpRequest);
			// In a tunnel through a proxy the session has another socket.
			pWatchdog = std::make_unique<Impl::Watchdog>(pSession->socket(), deadline);
			// A body whose time is over is not sent: the server would act on
			// it, and its answer, perhaps with a refresh token, would be lost.
			pSession->setTimeout(timeLeft(deadline, uri.getHost()));
			if (post) out << request.body;
			out.flush();
			Poco::Net::HTTPResponse response;
			std::istream& in = pSession->receiveResponse(response);
			Answer answer;
			answer.status = static_cast<int>(response.getStatus());
			answer.body = Impl::readBody(in, params.maxResponseSize, [&pSession, &deadline, &uri]()
			{
				const Poco::Timespan remaining = timeLeft(deadline, uri.getHost());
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
		catch (const Poco::TimeoutException&)
		{
			// The time limit of the socket ends with the watchdog, and may
			// come first: its exception has no text.
			throw Poco::TimeoutException("No answer to a request of the authorization within the timeout", uri.getHost());
		}
		catch (const Poco::Net::ConnectionRefusedException& exc)
		{
			// Its text is the address alone.
			throw Poco::Net::ConnectionRefusedException("Cannot connect for a request of the authorization", uri.getHost() + " (" + exc.message() + ')');
		}
		catch (const Poco::IOException&)
		{
			if (pWatchdog->fired())
			{
				throw Poco::TimeoutException("No answer to a request of the authorization within the timeout", uri.getHost());
			}
			throw;
		}
	}


	[[nodiscard]] std::string shown(const Poco::URI& uri)
		/// The redacted URL for an exception, with "?..." for its query.
	{
		return Impl::excerpt(redacted(uri), ERROR_EXCERPT) + (uri.getRawQuery().empty() ? "" : "?...");
	}


	[[nodiscard]] std::string shown(const std::string& text)
		/// A text that is not a URL, up to its query.
	{
		return Impl::excerpt(text.substr(0, text.find('?')), ERROR_EXCERPT);
	}


	[[nodiscard]] bool isPassing(int status)
		/// Returns true if the server is out of order, or asks the client to
		/// come back later.
	{
		return status >= static_cast<int>(Poco::Net::HTTPResponse::HTTP_INTERNAL_SERVER_ERROR)
			|| status == static_cast<int>(Poco::Net::HTTPResponse::HTTP_REQUEST_TIMEOUT)
			|| status == static_cast<int>(Poco::Net::HTTPResponse::HTTP_TOO_MANY_REQUESTS);
	}


	[[nodiscard]] bool mayLeadTo(const std::vector<Poco::Net::IPAddress>& addresses, const OAuthClient::Params& params, const Poco::URI& endpoint)
		/// Returns true if a URL that a server elsewhere names may lead to a
		/// host with these addresses: the server must not send the client to
		/// this machine, or into a private network it is not on.
	{
		Poco::Net::IPAddress endpointAddress;
		const bool privateAllowed = params.privateNetwork
			|| (Poco::Net::IPAddress::tryParse(endpoint.getHost(), endpointAddress) && within(unmapped(endpointAddress), privateNetworks()));
		return std::ranges::none_of(addresses, [privateAllowed](const Poco::Net::IPAddress& address)
		{
			const Poco::Net::IPAddress plain = unmapped(address);
			return within(plain, localNetworks()) || (!privateAllowed && within(plain, privateNetworks()));
		});
	}


	[[nodiscard]] Request locate(const OAuthClient::Params& params, const Poco::URI& endpoint, const std::string& url, const std::string& what, const Poco::Clock& deadline)
		/// A request to a URL that the server or the authorization server
		/// names, which the client goes to only if it may. The lookup of its
		/// host must be done by the deadline. The text says what the URL is,
		/// for an exception.
	{
		Request request;
		try
		{
			request.uri = Poco::URI(url);
		}
		catch (const Poco::SyntaxException&)
		{
			throw OAuthException(what + " is not a URL", shown(url));
		}
		const std::string& host = request.uri.getHost();
		bool allowed = false;
		if (isLocalHost(endpoint.getHost())) allowed = isSecure(request.uri);
		else if (request.uri.getScheme() == "https" && !host.empty() && !namesLocalHost(host))
		{
			request.host = lookUp(host, deadline);
			allowed = mayLeadTo(request.host->addresses, params, endpoint);
		}
		if (!allowed)
		{
			throw OAuthException(what + " is not a URL the client goes to for this endpoint: it must be https, of the local host only for an endpoint there, and of a private network only for an endpoint there or with Params::privateNetwork set", shown(request.uri));
		}
		return request;
	}


	struct Misses
		/// The URLs that gave no metadata.
	{
		std::string text;
			/// Each URL and the reason, separated by "; ".
		bool passing = false;
			/// The last of them may have the metadata later.
	};


	[[nodiscard]] Poco::JSON::Object::Ptr document(const OAuthClient::Params& params, const Request& request, const Poco::Clock& deadline, Misses& misses)
		/// The JSON object at the URL of a request, or null; then the URL is
		/// one of the misses.
	{
		misses.passing = false;
		Poco::JSON::Object::Ptr pDocument;
		std::string reason;
		try
		{
			const Answer answer = send(params, request, deadline);
			misses.passing = isPassing(answer.status);
			if (answer.status == static_cast<int>(Poco::Net::HTTPResponse::HTTP_NOT_FOUND)) reason = "no metadata (HTTP 404)";
			else if (answer.status != static_cast<int>(Poco::Net::HTTPResponse::HTTP_OK)) reason = "HTTP " + Poco::NumberFormatter::format(answer.status);
			else
			{
				pDocument = Impl::parseObject(answer.body);
				if (pDocument == nullptr) reason = "not a JSON object";
			}
		}
		catch (const Poco::DataFormatException&)
		{
			// More than a metadata document holds.
			reason = "over the size limit";
		}
		if (pDocument == nullptr)
		{
			if (!misses.text.empty()) misses.text += "; ";
			misses.text += shown(request.uri) + ": " + reason;
		}
		return pDocument;
	}


	[[nodiscard]] std::string failure(const Answer& answer)
		/// What an authorization server says went wrong, for an exception.
	{
		const Poco::JSON::Object::Ptr pError = Impl::parseObject(answer.body);
		std::string reason = "HTTP " + Poco::NumberFormatter::format(answer.status);
		if (pError != nullptr && !text(pError, "error").empty())
		{
			reason += ": " + errorText(text(pError, "error"), text(pError, "error_description"));
		}
		return reason;
	}


	[[nodiscard]] std::string refusedPart(const std::string& error, const std::string& scope, const std::string& resource)
		/// What the client asked for that the error code of the authorization
		/// server is about, for an exception; empty if it is about neither.
	{
		if (error == "invalid_target") return "; the client asked for the resource " + shown(Poco::URI(resource));
		if (error != "invalid_scope") return std::string();
		return scope.empty() ? "; the client asked for no scope" : "; the client asked for the scope " + Impl::excerpt(scope, ERROR_EXCERPT);
	}


	[[nodiscard]] bool isClientError(int status)
		/// Returns true for a 4xx status, except those that ask the client
		/// to try again.
	{
		return status >= static_cast<int>(Poco::Net::HTTPResponse::HTTP_BAD_REQUEST)
			&& status < static_cast<int>(Poco::Net::HTTPResponse::HTTP_INTERNAL_SERVER_ERROR)
			&& !isPassing(status);
	}


	[[nodiscard]] bool refusesGrant(int status, const std::string& error)
		/// Returns true if an answer of a token endpoint, with its status and
		/// its error code, refuses the grant: the code or the refresh token is
		/// good no more, the server knows the client no more, or the grant is
		/// not good for what was asked. The same request would be refused
		/// again. A server that is out of order or asks the client to wait
		/// refuses nothing, and neither does the page of a gateway before it,
		/// unless it has one of the two statuses of RFC 6749, section 5.2: a
		/// server may refuse with these and leave out the error code.
	{
		if (contains(PASSING_ERRORS, error)) return false;
		switch (status)
		{
		case Poco::Net::HTTPResponse::HTTP_OK:
			// Some servers refuse with this status, and the error code tells.
			return !error.empty();
		case Poco::Net::HTTPResponse::HTTP_BAD_REQUEST:
		case Poco::Net::HTTPResponse::HTTP_UNAUTHORIZED:
			return true;
		case Poco::Net::HTTPResponse::HTTP_FORBIDDEN:
			// Some servers refuse with this status, also with codes of their
			// own. A gateway mostly has a sentence, and many a web framework
			// the name of the status.
			return !error.empty() && error.find(' ') == std::string::npos && Poco::icompare(error, Poco::Net::HTTPResponse::HTTP_REASON_FORBIDDEN) != 0;
		default:
			return isClientError(status) && contains(REFUSAL_ERRORS, error);
		}
	}


	[[nodiscard]] bool mayRefuseGrant(int status, const std::string& error)
		/// Returns true if an answer for which refusesGrant() returns false
		/// may refuse the grant all the same: a 403 without an error code, or
		/// with a sentence in its place, comes from a gateway or from the
		/// authorization server.
	{
		return status == static_cast<int>(Poco::Net::HTTPResponse::HTTP_FORBIDDEN) && !contains(PASSING_ERRORS, error);
	}


	[[nodiscard]] OAuthException unknownMethod(const std::string& method)
		/// The exception for a client registered with a method to name itself
		/// to the token endpoint that is not implemented here.
	{
		return OAuthException("The client cannot name itself to the token endpoint as it is registered to", Impl::excerpt(method, ERROR_EXCERPT));
	}


	void requireKnownMethod(const std::string& method)
		/// Throws an OAuthException unless clientAuthorization() takes the
		/// method.
	{
		if (!method.empty() && method != AUTH_BASIC && method != AUTH_POST && method != AUTH_NONE) throw unknownMethod(method);
	}


	[[nodiscard]] std::string clientAuthorization(const OAuthClient::Registration& client, const std::vector<std::string>& serverMethods, std::map<std::string, std::string>& fields)
		/// Names the client to the token endpoint: returns the Authorization
		/// header, empty for none, and adds the fields the body needs.
	{
		std::string method = client.tokenEndpointAuthMethod;
		if (method.empty())
		{
			if (client.clientSecret.empty()) method = AUTH_NONE;
			else if (contains(serverMethods, AUTH_POST) && !contains(serverMethods, AUTH_BASIC)) method = AUTH_POST;
			else method = AUTH_BASIC;
		}
		if (method == AUTH_BASIC)
		{
			return "Basic " + base64(formEncode(client.clientId) + ':' + formEncode(client.clientSecret), 0);
		}
		if (method == AUTH_POST)
		{
			fields["client_id"] = client.clientId;
			fields["client_secret"] = client.clientSecret;
			return std::string();
		}
		if (method == AUTH_NONE)
		{
			fields["client_id"] = client.clientId;
			return std::string();
		}
		throw unknownMethod(method);
	}


	[[nodiscard]] OAuthClient::Tokens issuedTokens(const Poco::JSON::Object::Ptr& pTokens, const std::string& issuer, const std::string& scope)
		/// The tokens of the answer of a token endpoint, with the scope asked
		/// for where the answer names none.
	{
		OAuthClient::Tokens tokens;
		tokens.accessToken = text(pTokens, "access_token");
		if (tokens.accessToken.empty() || Poco::icompare(text(pTokens, "token_type"), "Bearer") != 0)
		{
			throw OAuthException("The authorization server issued no bearer token");
		}
		tokens.refreshToken = text(pTokens, "refresh_token");
		tokens.scope = text(pTokens, "scope").empty() ? scope : text(pTokens, "scope");
		tokens.issuer = issuer;
		Poco::Int64 seconds = 0;
		if (lifetime(pTokens->get("expires_in"), seconds))
		{
			tokens.expiring = true;
			tokens.expires = Poco::Timestamp() + seconds*Poco::Timestamp::resolution();
		}
		return tokens;
	}


	[[nodiscard]] bool isUsable(const OAuthClient::Tokens& tokens)
		/// Returns true if there is an access token that has not expired.
	{
		return !tokens.accessToken.empty() && !(tokens.expiring && tokens.expires <= Poco::Timestamp());
	}


	[[nodiscard]] Poco::Timestamp secretExpiry(const Poco::Dynamic::Var& expiresAt)
		/// When the secret of a registration expires as its answer states it:
		/// in seconds since the epoch, or zero for never (RFC 7591, section
		/// 3.2.1). Zero also for anything else, and for a time that is over or
		/// that a Timestamp does not hold: a secret that is of no use from the
		/// start would not have been issued.
	{
		constexpr Poco::Int64 LATEST = Poco::Timestamp::TIMEVAL_MAX/Poco::Timestamp::resolution();
		const Poco::Timestamp never(0);
		if (!expiresAt.isInteger() || expiresAt.isBoolean()) return never;
		if (!expiresAt.isSigned() && expiresAt.convert<Poco::UInt64>() > static_cast<Poco::UInt64>(LATEST)) return never;
		const Poco::Int64 seconds = expiresAt.convert<Poco::Int64>();
		if (seconds <= 0 || seconds > LATEST) return never;
		const Poco::Timestamp expires(seconds*Poco::Timestamp::resolution());
		return expires > Poco::Timestamp() ? expires : never;
	}


	[[nodiscard]] std::string registrationMethod(const std::vector<std::string>& serverMethods)
		/// How a client that registers itself is to name itself to the token
		/// endpoint: without a secret, unless the server lists the ways it
		/// takes and that is none of them. Such a server may register a client
		/// without a secret all the same, and refuse it the tokens once the
		/// user has signed in. A secret goes into the body where the server
		/// takes it there: some servers that list both ways refuse a request
		/// with the header if its body does not name the client as well.
	{
		if (serverMethods.empty() || contains(serverMethods, AUTH_NONE)) return AUTH_NONE;
		if (contains(serverMethods, AUTH_POST)) return AUTH_POST;
		return contains(serverMethods, AUTH_BASIC) ? AUTH_BASIC : AUTH_NONE;
	}


	[[nodiscard]] std::string registrationDocument(const OAuthClient::Params& params, const std::string& method, const std::string& scope)
		/// The client metadata of a dynamic registration, as JSON text; it
		/// names no scopes if scope is empty.
	{
		Poco::JSON::Array::Ptr pRedirects = new Poco::JSON::Array;
		pRedirects->add(params.redirectURI);
		Poco::JSON::Array::Ptr pGrants = new Poco::JSON::Array;
		pGrants->add(std::string("authorization_code"));
		pGrants->add(std::string("refresh_token"));
		Poco::JSON::Array::Ptr pResponses = new Poco::JSON::Array;
		pResponses->add(std::string("code"));
		Poco::JSON::Object::Ptr pRequest = new Poco::JSON::Object;
		pRequest->set("client_name", params.clientName);
		pRequest->set("redirect_uris", pRedirects);
		pRequest->set("grant_types", pGrants);
		pRequest->set("response_types", pResponses);
		// OpenID Connect Registration, section 2: the redirect URI of a native
		// client is an http URL of the local host, and never an https URL.
		pRequest->set("application_type", Poco::URI(params.redirectURI).getScheme() == "https" ? "web" : "native");
		pRequest->set("token_endpoint_auth_method", method);
		if (!scope.empty()) pRequest->set("scope", scope);
		std::ostringstream body;
		pRequest->stringify(body);
		return body.str();
	}


	[[nodiscard]] bool isSame(const OAuthClient::Registration& first, const OAuthClient::Registration& second)
		/// Returns true if both have the same client id at the same
		/// authorization server.
	{
		return first.issuer == second.issuer && first.clientId == second.clientId;
	}


	[[nodiscard]] bool hasExpired(const OAuthClient::Registration& client)
		/// Returns true if the client names itself to the token endpoint with
		/// a secret that is known to have expired.
	{
		return !client.clientSecret.empty() && client.tokenEndpointAuthMethod != AUTH_NONE
			&& client.secretExpires != Poco::Timestamp(0) && client.secretExpires <= Poco::Timestamp();
	}


	[[nodiscard]] bool mayAskFor(const OAuthClient::Registration& client, const std::string& scope, const std::string& redirectURI)
		/// Returns true if the client named the scopes and the redirect URI
		/// when it registered itself, or if it is not known to have named
		/// others, and if its secret is good for the code of a user who signs
		/// in. The redirect URI is empty for a request without one, a refresh:
		/// that has no other client id to go to, and its answer tells whether
		/// the secret is good.
	{
		if (!redirectURI.empty() && hasExpired(client)) return false;
		if (!redirectURI.empty() && !client.redirectURI.empty() && client.redirectURI != redirectURI) return false;
		const std::vector<std::string> registered = words(client.scope);
		return registered.empty() || containsAll(registered, words(scope));
	}


	[[nodiscard]] std::string pathOf(const Poco::URI& uri)
		/// The path of an http or https URL. An empty one is the same as "/"
		/// (RFC 3986, section 6.2.3), which is what a browser asks for.
	{
		return uri.getPath().empty() ? std::string("/") : uri.getPath();
	}


	[[nodiscard]] std::vector<std::string> segments(const Poco::URI& uri)
		/// The decoded segments of the path of a URL, without empty ones at
		/// its end. "%2F" is part of a segment, and no slash between two.
	{
		std::vector<std::string> result;
		for (const std::string& segment: Poco::StringTokenizer(uri.getRawPath(), "/"))
		{
			Poco::URI::decode(segment, result.emplace_back());
		}
		while (!result.empty() && result.back().empty()) result.pop_back();
		return result;
	}


	[[nodiscard]] Poco::URI::QueryParameters parametersOf(const Poco::URI& uri)
		/// The decoded parameters in the query of a URL. A percent sign that
		/// begins no escape stands for itself, as it does for a browser.
	{
		const std::string& raw = uri.getRawQuery();
		std::string query;
		for (std::size_t i = 0; i < raw.size(); ++i)
		{
			query += raw[i];
			const bool isEscape = i + 2 < raw.size() && Poco::Ascii::isHexDigit(raw[i + 1]) && Poco::Ascii::isHexDigit(raw[i + 2]);
			if (raw[i] == '%' && !isEscape) query += "25";
		}
		Poco::URI escaped;
		escaped.setRawQuery(query);
		return escaped.getQueryParameters();
	}


	[[nodiscard]] bool hasParametersOf(const Poco::URI& uri, const Poco::URI& other)
		/// Returns true if every parameter in the query of the other URL is
		/// also one of uri.
	{
		const Poco::URI::QueryParameters parameters = parametersOf(uri);
		return std::ranges::all_of(parametersOf(other), [&parameters](const auto& parameter)
		{
			return std::ranges::find(parameters, parameter) != parameters.end();
		});
	}


	[[nodiscard]] bool covers(const Poco::URI& resource, const Poco::URI& endpoint)
		/// Returns true if the resource of the metadata of a server is the
		/// endpoint, or one the endpoint lies under: the same origin, the
		/// path of the resource, by whole segments, at the start of that of
		/// the endpoint, and no parameter in its query that the endpoint
		/// lacks. The endpoint may have more, such as a key.
	{
		if (resource.getScheme() != endpoint.getScheme() || Poco::icompare(resource.getHost(), endpoint.getHost()) != 0 || resource.getPort() != endpoint.getPort())
		{
			return false;
		}
		if (!hasParametersOf(endpoint, resource)) return false;
		const std::vector<std::string> under = segments(resource);
		const std::vector<std::string> path = segments(endpoint);
		return under.size() <= path.size() && std::equal(under.begin(), under.end(), path.begin());
	}
}


OAuthClient::OAuthClient(const Poco::URI& endpoint, const Params& params, AuthorizationHandler handler):
	_endpoint(endpoint),
	_params(params),
	_handler(std::move(handler))
{
	if (_handler == nullptr)
	{
		throw Poco::InvalidArgumentException("An OAuth client needs an authorization handler");
	}
	if (!isSecure(_endpoint))
	{
		// A token is not sent in the clear.
		throw Poco::InvalidArgumentException("The MCP endpoint of an OAuth client must be an https URL or an http URL of the local host", redacted(_endpoint));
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
	return isUsable(_tokens) ? _tokens.accessToken : std::string();
}


OAuthClient::Tokens OAuthClient::tokens() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _tokens;
}


void OAuthClient::setTokens(const Tokens& tokens)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	++_generation;
	hold(tokens);
	if (!tokens.resourceMetadataURL.empty()) _metadataURL = tokens.resourceMetadataURL;
	_requestedScopes = words(tokens.scope);
	// Nothing is known of what the server made of these.
	_refreshed.clear();
}


void OAuthClient::hold(const Tokens& tokens)
{
	if (tokens.accessToken != _tokens.accessToken) _replaced = _tokens.accessToken;
	_tokens = tokens;
	_nextRenewal = 0;
	_refreshBlocked = 0;
	// A server may issue the same token again.
	std::erase(_forgotten, tokens.accessToken);
}


OAuthClient::Registration OAuthClient::registeredClient() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _registered;
}


void OAuthClient::setRegisteredClient(const Registration& registration)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	++_generation;
	_registered = registration;
	_widened = Registration();
	_unanswered = 0;
}


void OAuthClient::accepted(const std::string& accessToken)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (_refreshed == accessToken) _refreshed.clear();
}


void OAuthClient::unregister(const Flow& flow, const Registration& client)
{
	// Only what the client registered itself can be registered again.
	Poco::FastMutex::ScopedLock lock(_mutex);
	requireCurrent(flow);
	if (isSame(_registered, client)) _registered = Registration();
	if (isSame(_widened, client)) _widened = Registration();
}


void OAuthClient::forget()
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	++_generation;
	if (!_tokens.accessToken.empty()) _forgotten = {_tokens.accessToken, _replaced};
	_tokens = Tokens();
	_registered = Registration();
	_widened = Registration();
	_unanswered = 0;
	_requestedScopes.clear();
	_refreshed.clear();
	_signedIn.clear();
}


void OAuthClient::requireCurrent(const Flow& flow) const
{
	if (_generation != flow.generation)
	{
		throw OAuthException("The authorization has ended", "the application has dropped or replaced the tokens or the client id");
	}
}


void OAuthClient::authorize(int status, const std::string& challenge, const std::string& refusedToken, bool refusedAgain)
{
	// Before the wait for another authorization: a request that waits when
	// the user signs out must not have the user sign in again, nor must one
	// that was on its way then.
	Flow flow;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (!refusedToken.empty() && contains(_forgotten, refusedToken))
		{
			throw OAuthException("The authorization has ended", "the application has dropped the token of the request");
		}
		flow.generation = _generation;
		flow.refreshBlocked = _refreshBlocked;
	}
	Poco::FastMutex::ScopedLock flowLock(_flowMutex);

	const std::map<std::string, std::string> parameters = bearerChallenge(challenge);
	Challenge asked;
	asked.resourceMetadata = challengeParameter(parameters, "resource_metadata");
	asked.scope = challengeParameter(parameters, "scope");
	asked.error = challengeParameter(parameters, "error");
	asked.description = challengeParameter(parameters, "error_description");
	const bool insufficient = status == static_cast<int>(Poco::Net::HTTPResponse::HTTP_FORBIDDEN);
	if (insufficient && asked.error != "insufficient_scope")
	{
		// Not a matter of scopes: another token would be refused as well.
		throw OAuthException("The MCP server refuses the request", asked.error.empty() ? std::string("HTTP 403") : Impl::excerpt(asked.error, ERROR_EXCERPT));
	}
	if (replaced(asked, insufficient, refusedToken)) return;
	if (refusedAgain) requireNewScope(asked, insufficient);
	const Held held = discover(flow, asked, refusedToken);
	// Some servers refuse a token for its scope with 401. For one that has
	// expired that status says nothing about the scope.
	const bool widening = insufficient || (isUsable(held.tokens) && !containsAll(words(held.tokens.scope), words(asked.scope)));
	flow.consent = _params.consentPrompt && (widening || contains(words(flow.scope), OFFLINE_ACCESS));

	// A token that has expired, or that the server takes no more, is
	// renewed without the user where the client has a refresh token. A
	// token of too small a scope needs the user, and so does one the server
	// refuses right after its renewal.
	const bool refreshable = !insufficient && !held.refreshedInVain && !held.tokens.refreshToken.empty();
	if (refreshable && refresh(flow, registration(flow, std::string(), std::string()), held.tokens)) return;
	authorizeUser(flow, registration(flow, flow.scope, _params.redirectURI));
}


void OAuthClient::renew()
{
	Flow flow;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		if (!renewable()) return;
		flow.generation = _generation;
	}
	const Poco::Clock deadline = Poco::Clock() + MCP::Impl::timespanOf(_params.timeout).totalMicroseconds();
	flow.deadline = deadline;
	const auto isNeeded = [this, &flow]()
	{
		// Another request may have brought a token meanwhile.
		Poco::FastMutex::ScopedLock lock(_mutex);
		requireCurrent(flow);
		return renewable();
	};
	try
	{
		// A timed lock would wait until a time of the wall clock, which may
		// be set meanwhile.
		while (!_flowMutex.tryLock())
		{
			static_cast<void>(timeLeft(deadline, _endpoint.getHost()));
			Poco::Thread::sleep(LOCK_POLL_MILLISECONDS);
			if (!isNeeded()) return;
		}
		const Poco::FastMutex::ScopedLock flowLock(_flowMutex, std::adopt_lock);
		if (!isNeeded()) return;
		const Held held = discover(flow, Challenge(), std::string());
		if (!held.tokens.refreshToken.empty()) static_cast<void>(refresh(flow, registration(flow, std::string(), std::string()), held.tokens));
	}
	catch (const std::exception&)
	{
		// The request goes out without a token. If the server wants one, its
		// answer starts an authorization, which tells what is wrong.
		Poco::FastMutex::ScopedLock lock(_mutex);
		requireCurrent(flow);
		_nextRenewal = Poco::Clock() + RENEWAL_PAUSE.totalMicroseconds();
	}
}


bool OAuthClient::renewable() const
{
	return !isUsable(_tokens) && !_tokens.refreshToken.empty() && !_tokens.issuer.empty() && _nextRenewal <= Poco::Clock();
}


Poco::Clock OAuthClient::requestDeadline(const Flow& flow) const
{
	return flow.deadline.value_or(Poco::Clock() + MCP::Impl::timespanOf(_params.timeout).totalMicroseconds());
}


OAuthClient::Held OAuthClient::discover(Flow& flow, const Challenge& challenge, const std::string& refusedToken)
{
	// The server names its authorization server, and what it is itself.
	const Poco::JSON::Object::Ptr pResource = resourceMetadata(flow, challenge);
	const std::vector<std::string> issuers = strings(pResource, "authorization_servers");
	if (issuers.empty())
	{
		throw OAuthException("The metadata of the MCP server names no authorization server");
	}
	flow.server = serverMetadata(flow, issuers.front());
	flow.resource = text(pResource, "resource");
	// Metadata that names none: the endpoint without its query, which may
	// hold a secret.
	if (flow.resource.empty()) flow.resource = redacted(_endpoint);

	const Held held = heldFor(flow, refusedToken);
	flow.scope = scopesFor(held.requestedScopes, challenge, pResource, flow.server);
	flow.registrationScope = scopeOf(words(flow.scope), strings(pResource, "scopes_supported"));
	return held;
}


bool OAuthClient::replaced(const Challenge& challenge, bool insufficient, const std::string& refusedToken) const
{
	// A token another request got meanwhile serves, if it has the scopes this one lacked.
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (!isUsable(_tokens) || _tokens.accessToken == refusedToken) return false;
	if (!insufficient) return true;
	return containsAll(words(_tokens.scope), words(challenge.scope));
}


void OAuthClient::requireNewScope(const Challenge& challenge, bool insufficient) const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	// It may be another than the refused one: the user may have signed in for
	// another request since, and that token lacks the scope as well.
	if (_signedIn.empty() || _tokens.accessToken != _signedIn) return;
	const std::vector<std::string> wanted = words(challenge.scope);
	if (!containsAll(_requestedScopes, wanted)) return;
	const std::vector<std::string> granted = words(_tokens.scope);
	const std::set<std::string> held(granted.begin(), granted.end());
	std::vector<std::string> missing;
	std::ranges::copy_if(wanted, std::back_inserter(missing), [&held](const std::string& scope) { return !held.contains(scope); });
	// A token that has expired needs another, unless the server refused the
	// request for a scope that it lacks: the user was asked for that scope.
	if (!isUsable(_tokens) && (!insufficient || missing.empty())) return;
	// An authorization server that remembers what the user has granted may
	// have asked them nothing: with the prompt it does.
	if (!missing.empty() && _params.consentPrompt && !_consentAsked) return;
	const std::string reason = challenge.error.empty() ? std::string() : errorText(challenge.error, challenge.description);
	if (missing.empty()) throw OAuthException("The MCP server does not take the token the user has signed in for", reason);
	const std::string scopes = Impl::excerpt(scopeOf(missing, {}), ERROR_EXCERPT);
	throw OAuthException("The authorization server did not grant a scope the MCP server asks for", reason.empty() ? scopes : scopes + ": " + reason);
}


OAuthClient::Held OAuthClient::heldFor(const Flow& flow, const std::string& refusedToken)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	requireCurrent(flow);
	if (_tokens.issuer != flow.server.issuer)
	{
		// A renewal leaves the tokens: the metadata may be that of another
		// resource while the URL of the right one is out of order. If the
		// server has moved, the authorization it asks for drops them.
		if (flow.deadline) throw OAuthException("The tokens are from another authorization server");

		// Tokens of another authorization server are of no use here, and their
		// refresh token must not be shown to this one.
		_tokens = Tokens();
		_requestedScopes.clear();
		_refreshed.clear();
	}
	if (!_registered.issuer.empty() && _registered.issuer != flow.server.issuer) _registered = Registration();
	_metadataURL = flow.metadataURL;
	Held held;
	held.tokens = _tokens;
	held.requestedScopes = _requestedScopes;
	held.refreshedInVain = !refusedToken.empty() && refusedToken == _refreshed;
	return held;
}


std::string OAuthClient::scopesFor(const std::vector<std::string>& requested, const Challenge& challenge, const Poco::JSON::Object::Ptr& pResource, const Server& server) const
{
	// The scopes the server asks for now, with those asked for before, so
	// that a new token does not lose what the old one had; or else those the
	// server lists as the ones a client needs.
	std::vector<std::string> wanted = words(challenge.scope);
	if (wanted.empty() && requested.empty()) wanted = strings(pResource, "scopes_supported");
	if (_params.refreshTokens && contains(server.scopes, OFFLINE_ACCESS)) wanted.push_back(OFFLINE_ACCESS);
	return scopeOf(requested, wanted);
}


Poco::JSON::Object::Ptr OAuthClient::resourceMetadata(Flow& flow, const Challenge& challenge) const
{
	std::string last;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		last = _metadataURL;
	}
	const auto isLast = [&last](const Request& request) { return request.uri.toString() == last; };
	Poco::Clock deadline = requestDeadline(flow);

	// From the URL the server names, or else from the well-known URL for the
	// path and the query of the endpoint (RFC 9728, section 3.1), then from
	// that without the query, which may not name a resource, and then from
	// that of its host. An escape in the path is part of the name: "%2F" is
	// no slash.
	std::vector<Request> candidates;
	if (!challenge.resourceMetadata.empty())
	{
		candidates.push_back(locate(_params, _endpoint, challenge.resourceMetadata, "The resource metadata URL of the MCP server", deadline));
	}
	else
	{
		const bool hasPath = pathOf(_endpoint) != "/";
		Request wellKnown;
		wellKnown.uri = _endpoint;
		// No request has it, and the tokens must not have the password in it.
		wellKnown.uri.setUserInfo(std::string());
		wellKnown.uri.setFragment(std::string());
		wellKnown.uri.setRawPath(hasPath ? WELL_KNOWN_RESOURCE_PATH + _endpoint.getRawPath() : WELL_KNOWN_RESOURCE_PATH);
		candidates.push_back(wellKnown);
		if (!wellKnown.uri.getRawQuery().empty())
		{
			wellKnown.uri.setQuery(std::string());
			candidates.push_back(wellKnown);
		}
		if (hasPath)
		{
			wellKnown.uri.setPath(WELL_KNOWN_RESOURCE_PATH);
			candidates.push_back(wellKnown);
		}
	}
	if (flow.deadline && !last.empty())
	{
		// No answer of the server names a URL for a renewal. The one that gave
		// the metadata the last time has that of the resource the tokens are
		// for. If it is no well-known URL, the server had named it, and may
		// have the metadata of another resource at those.
		const auto it = std::ranges::find_if(candidates, isLast);
		if (it != candidates.end()) std::rotate(candidates.begin(), it, it + 1);
		else candidates = {locate(_params, _endpoint, last, "The resource metadata URL of the tokens", deadline)};
	}
	Misses misses;
	for (const Request& candidate: candidates)
	{
		const Poco::JSON::Object::Ptr pMetadata = document(_params, candidate, deadline, misses);
		deadline = requestDeadline(flow);
		// The URL that gave the metadata the last time will have it again. The
		// next one may have that of another resource, for which the refresh
		// token the client has is not good.
		if (misses.passing && isLast(candidate) && !tokens().refreshToken.empty()) break;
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
				throw OAuthException("The metadata of the MCP server names a resource that is not a URL", shown(resource));
			}
			if (!covers(named, _endpoint))
			{
				throw OAuthException("The metadata of the MCP server is for another resource", shown(named));
			}
		}
		flow.metadataURL = candidate.uri.toString();
		return pMetadata;
	}
	throw OAuthException("Cannot read the protected resource metadata of the MCP server", misses.text);
}


OAuthClient::Server OAuthClient::serverMetadata(const Flow& flow, const std::string& issuer) const
{
	Poco::Clock deadline = requestDeadline(flow);
	Request request = locate(_params, _endpoint, issuer, "The authorization server of the MCP server", deadline);
	// RFC 8414, section 3.1, leaves a slash at the end of the issuer out of
	// the well-known URLs. It stays part of the name of the issuer.
	std::string path = request.uri.getRawPath();
	while (!path.empty() && path.back() == '/') path.pop_back();

	// OAuth 2.0 metadata first, then OpenID Connect Discovery; for an issuer
	// with a path, with the path behind the well-known part, and then the
	// well-known part behind the path.
	std::vector<std::string> paths;
	paths.push_back("/.well-known/oauth-authorization-server" + path);
	paths.push_back("/.well-known/openid-configuration" + path);
	if (!path.empty()) paths.push_back(path + "/.well-known/openid-configuration");

	Misses misses;
	for (const std::string& candidate: paths)
	{
		request.uri.setRawPath(candidate);
		request.uri.setQuery(std::string());
		request.uri.setFragment(std::string());
		const Poco::JSON::Object::Ptr pMetadata = document(_params, request, deadline, misses);
		deadline = requestDeadline(flow);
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
		static_cast<void>(locate(
			_params, _endpoint, server.authorizationEndpoint, "The authorization endpoint", deadline));
		static_cast<void>(locate(_params, _endpoint, server.tokenEndpoint, "The token endpoint", deadline));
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
	throw OAuthException("Cannot read the metadata of the authorization server", misses.text);
}


OAuthClient::Registration OAuthClient::registration(const Flow& flow, const std::string& scope, const std::string& redirectURI)
{
	const Server& server = flow.server;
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
	Registration registered;
	{
		// An authorization server that does not know a client id shows the
		// user an error page (RFC 6749, section 4.1.2.1): where the browser
		// did not come back the last time, the client registers itself
		// again. It does so ever more rarely as long as that goes on, for
		// an application may have no user to ask, and not while it holds a
		// refresh token, which is good for this client id only. A server may
		// also hold a client to the scopes it named (RFC 7591, section 2).
		Poco::FastMutex::ScopedLock lock(_mutex);
		requireCurrent(flow);
		const bool unanswered = std::has_single_bit(_unanswered);
		if (_registered.issuer == server.issuer) registered = _registered;
		if (!registered.clientId.empty() && mayAskFor(registered, scope, redirectURI))
		{
			if (!unanswered || !_tokens.refreshToken.empty()) return registered;
		}
		else if (!_widened.clientId.empty() && _widened.issuer == server.issuer && mayAskFor(_widened, scope, redirectURI))
		{
			registered = _widened;
			if (!unanswered) return registered;
		}
	}
	try
	{
		return registerClient(flow);
	}
	catch (const Poco::Exception&)
	{
		// With a secret that has expired the user would sign in for nothing.
		if (registered.clientId.empty() || hasExpired(registered)) throw;
		// The server may know the client id, and the user only have closed
		// the browser; and it may grant scopes the client did not name, or
		// take another port of the local host (RFC 8252, section 7.3).
		return registered;
	}
}


OAuthClient::Registration OAuthClient::registerClient(const Flow& flow)
{
	const Server& server = flow.server;
	if (!_params.dynamicRegistration || server.registrationEndpoint.empty())
	{
		throw OAuthException("The client is not registered with the authorization server, and cannot register itself", Impl::excerpt(server.issuer, ERROR_EXCERPT));
	}

	Poco::Clock deadline = requestDeadline(flow);
	Request request = locate(_params, _endpoint, server.registrationEndpoint, "The registration endpoint", deadline);
	request.method = Poco::Net::HTTPRequest::HTTP_POST;
	request.contentType = "application/json";
	// Some servers hold a client to the scopes it registered, so it names all
	// it may come to ask for. Others refuse a registration that names scopes,
	// or one of these.
	std::vector<std::string> scopes{flow.registrationScope};
	if (scopes.back() != flow.scope) scopes.push_back(flow.scope);
	if (!scopes.back().empty()) scopes.push_back(std::string());
	const std::string method = registrationMethod(server.authMethods);
	Registration registered;
	Answer answer;
	for (const std::string& scope: scopes)
	{
		registered.scope = scope;
		request.body = registrationDocument(_params, method, scope);
		answer = send(_params, request, deadline);
		if (!isClientError(answer.status)) break;
		deadline = requestDeadline(flow);
	}
	const Poco::JSON::Object::Ptr pRegistered = Impl::parseObject(answer.body);
	if ((answer.status != static_cast<int>(Poco::Net::HTTPResponse::HTTP_OK) && answer.status != static_cast<int>(Poco::Net::HTTPResponse::HTTP_CREATED))
		|| pRegistered == nullptr || text(pRegistered, "client_id").empty())
	{
		throw OAuthException("The authorization server did not register the client", failure(answer));
	}
	registered.issuer = server.issuer;
	registered.redirectURI = _params.redirectURI;
	registered.clientId = text(pRegistered, "client_id");
	registered.clientSecret = text(pRegistered, "client_secret");
	registered.secretExpires = secretExpiry(pRegistered->get("client_secret_expires_at"));
	registered.tokenEndpointAuthMethod = text(pRegistered, "token_endpoint_auth_method");
	// A server that gives the client a secret, and does not say where it goes,
	// has registered the client as it asked to be.
	if (registered.tokenEndpointAuthMethod.empty() && !registered.clientSecret.empty() && method != AUTH_NONE) registered.tokenEndpointAuthMethod = method;
	Poco::FastMutex::ScopedLock lock(_mutex);
	requireCurrent(flow);
	const bool inUse = !_registered.clientId.empty() && !_tokens.refreshToken.empty();
	(inUse ? _widened : _registered) = registered;
	return registered;
}


bool OAuthClient::refresh(const Flow& flow, const Registration& client, const Tokens& held)
{
	// With the refresh token the authorization began with, whose issuer was
	// checked: not with one the application has given the client meanwhile.
	std::map<std::string, std::string> grant;
	grant["grant_type"] = "refresh_token";
	grant["refresh_token"] = held.refreshToken;
	grant["resource"] = flow.resource;
	std::string refusal;
	if (requestTokens(flow, client, grant, held.scope, refusal)) return true;

	// The authorization server refuses the refresh token: it is of no use
	// any more, and the user is asked again. Any other failure, an
	// authorization server that is down for a moment, leaves the refresh
	// token as good as it was, and ends the request with its exception.
	Poco::FastMutex::ScopedLock lock(_mutex);
	requireCurrent(flow);
	_tokens = Tokens();
	_refreshed.clear();
	return false;
}


void OAuthClient::authorizeUser(const Flow& flow, const Registration& client)
{
	// The user would sign in for nothing.
	requireKnownMethod(client.tokenEndpointAuthMethod);
	// The verifier stays with the client, which proves with it at the token
	// endpoint that the code is its own; the state tells the answer to this
	// request from any other.
	Attempt attempt;
	attempt.verifier = randomText(VERIFIER_BYTES);
	attempt.state = randomText(STATE_BYTES);
	const std::string url = authorizationURL(flow, client, attempt).toString();
	{
		// A user who has signed out is not sent to sign in.
		Poco::FastMutex::ScopedLock lock(_mutex);
		requireCurrent(flow);
		++_unanswered;
	}
	const std::string answer = _handler(url);

	std::map<std::string, std::string> grant;
	grant["grant_type"] = "authorization_code";
	grant["code"] = authorizationCode(answer, flow, attempt);
	grant["redirect_uri"] = _params.redirectURI;
	grant["code_verifier"] = attempt.verifier;
	grant["resource"] = flow.resource;
	{
		// The tokens would be thrown away.
		Poco::FastMutex::ScopedLock lock(_mutex);
		requireCurrent(flow);
	}
	std::string refusal;
	if (!requestTokens(flow, client, grant, flow.scope, refusal))
	{
		throw OAuthException("The authorization server issued no token", refusal);
	}
}


Poco::URI OAuthClient::authorizationURL(const Flow& flow, const Registration& client, const Attempt& attempt) const
{
	Poco::URI authorization = locate(_params, _endpoint, flow.server.authorizationEndpoint, "The authorization endpoint", requestDeadline(flow)).uri;
	authorization.addQueryParameter("response_type", "code");
	authorization.addQueryParameter("client_id", client.clientId);
	authorization.addQueryParameter("redirect_uri", _params.redirectURI);
	authorization.addQueryParameter("state", attempt.state);
	authorization.addQueryParameter("code_challenge", base64URL(sha256(attempt.verifier)));
	authorization.addQueryParameter("code_challenge_method", "S256");
	authorization.addQueryParameter("resource", flow.resource);
	if (!flow.scope.empty()) authorization.addQueryParameter("scope", flow.scope);
	const std::vector<std::string> scopes = words(flow.scope);
	if (flow.consent) authorization.addQueryParameter("prompt", "consent");
	// Optional with this grant (OpenID Connect Core, section 3.1.2.1), but some
	// servers refuse a request without it.
	if (contains(scopes, OPENID)) authorization.addQueryParameter("nonce", randomText(NONCE_BYTES));
	return authorization;
}


std::string OAuthClient::authorizationCode(const std::string& answer, const Flow& flow, const Attempt& attempt)
{
	const Server& server = flow.server;
	Poco::URI redirected;
	Poco::URI::QueryParameters parameters;
	try
	{
		redirected = Poco::URI(answer);
		parameters = redirected.getQueryParameters();
	}
	catch (const Poco::SyntaxException&)
	{
		// Without the text of the exception, which may hold the code.
		throw OAuthException("The answer of the authorization is not a URL");
	}
	const Poco::URI expected(_params.redirectURI);
	if (redirected.getScheme() != expected.getScheme() || Poco::icompare(redirected.getHost(), expected.getHost()) != 0
		|| redirected.getPort() != expected.getPort() || pathOf(redirected) != pathOf(expected))
	{
		throw OAuthException("The answer of the authorization did not come to the redirect URI of the client");
	}
	std::map<std::string, std::string> query;
	for (const auto& parameter: parameters) query.emplace(parameter.first, parameter.second);

	// An answer to another request, or one made up, is none.
	if (!query.contains("state") || query.at("state") != attempt.state)
	{
		throw OAuthException("The answer of the authorization does not belong to the request");
	}
	// The issuer of the answer is the authorization server the client went
	// to, compared as the strings they are: an answer of another server
	// would have the client take its code, or its error, to this one.
	const auto issuer = query.find("iss");
	if (issuer == query.end() && (server.issuerInResponse || _params.requireIssuer))
	{
		throw OAuthException("The answer of the authorization does not name its issuer",
			server.issuerInResponse ? "the metadata of the authorization server says that it does" : "Params::requireIssuer is set");
	}
	if (issuer != query.end() && issuer->second != server.issuer)
	{
		throw OAuthException("The answer of the authorization is not from the authorization server of the request", Impl::excerpt(issuer->second, ERROR_EXCERPT));
	}
	{
		// Whether with a code or with an error, the authorization server
		// answered, and knows the client id.
		Poco::FastMutex::ScopedLock lock(_mutex);
		_unanswered = 0;
	}
	if (query.contains("error"))
	{
		const std::string error = query.at("error");
		const std::string description = query.contains("error_description") ? query.at("error_description") : std::string();
		throw OAuthException("The authorization server refused the authorization", errorText(error, description) + refusedPart(error, flow.scope, flow.resource));
	}
	if (!query.contains("code") || query.at("code").empty())
	{
		throw OAuthException("The answer of the authorization has no code");
	}
	return query.at("code");
}


bool OAuthClient::blockedAgain(const Flow& flow, bool blocked)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	requireCurrent(flow);
	if (!blocked)
	{
		_refreshBlocked = 0;
		return false;
	}
	// Not for a renewal: the authorization that may follow it at once would
	// ask the user for what may pass in a moment.
	if (flow.deadline) return false;
	// The number, as the count may have begun again since the flow began: the
	// answer that the flow knows of was then for other tokens.
	if (_refreshBlocked != 0 && _refreshBlocked == flow.refreshBlocked) return true;
	if (_refreshBlocked == 0) _refreshBlocked = ++_blockedRefreshes;
	return false;
}


bool OAuthClient::requestTokens(const Flow& flow, const Registration& client, const std::map<std::string, std::string>& grant, const std::string& scope, std::string& refusal)
{
	std::map<std::string, std::string> fields(grant);
	const Poco::Clock deadline = requestDeadline(flow);
	Request request = locate(_params, _endpoint, flow.server.tokenEndpoint, "The token endpoint", deadline);
	request.method = Poco::Net::HTTPRequest::HTTP_POST;
	request.authorization = clientAuthorization(client, flow.server.authMethods, fields);
	request.body = form(fields);
	request.contentType = "application/x-www-form-urlencoded";
	const Answer answer = send(_params, request, deadline);
	const Poco::JSON::Object::Ptr pTokens = Impl::parseObject(answer.body);
	const std::string error = pTokens != nullptr ? text(pTokens, "error") : std::string();
	const bool refreshed = grant.contains("refresh_token");
	const bool refused = refusesGrant(answer.status, error);
	const bool refusedAgain = refreshed && blockedAgain(flow, !refused && mayRefuseGrant(answer.status, error));
	if (answer.status != static_cast<int>(Poco::Net::HTTPResponse::HTTP_OK) || pTokens == nullptr || !error.empty())
	{
		// A refresh names no scope.
		const std::string reason = failure(answer) + refusedPart(error, refreshed ? std::string() : scope, flow.resource);
		if (refused || refusedAgain)
		{
			if (contains(UNKNOWN_CLIENT_ERRORS, error)) unregister(flow, client);
			refusal = reason;
			return false;
		}
		throw OAuthException("The authorization server issued no token", reason);
	}
	Tokens tokens = issuedTokens(pTokens, flow.server.issuer, scope);
	tokens.resourceMetadataURL = flow.metadataURL;

	Poco::FastMutex::ScopedLock lock(_mutex);
	requireCurrent(flow);
	// A refresh that issues no new refresh token leaves the old one good.
	if (tokens.refreshToken.empty() && refreshed) tokens.refreshToken = grant.at("refresh_token");
	hold(tokens);
	if (isSame(_widened, client)) _registered = std::exchange(_widened, Registration());
	// The next authorization asks for these scopes again, also when the server granted fewer.
	if (!refreshed)
	{
		_requestedScopes = words(scope);
		_consentAsked = flow.consent;
	}
	// The token a refresh got is remembered until the server takes it; one
	// the user was asked for is none a refresh got.
	_refreshed = refreshed ? tokens.accessToken : std::string();
	_signedIn = refreshed ? std::string() : tokens.accessToken;
	return true;
}


} // namespace Poco::AI::MCP::HTTP
