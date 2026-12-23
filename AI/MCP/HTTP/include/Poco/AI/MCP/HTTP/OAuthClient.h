//
// OAuthClient.h
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  OAuthClient
//
// Definition of the OAuthClient class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCPHTTP_OAuthClient_INCLUDED
#define AIMCPHTTP_OAuthClient_INCLUDED


#include "Poco/AI/MCP/HTTP/HTTP.h"
#include "Poco/AI/MCP/HTTP/HTTPClient.h"
#include "Poco/JSON/Object.h"
#include "Poco/Clock.h"
#include "Poco/Exception.h"
#include "Poco/Mutex.h"
#include "Poco/Timestamp.h"
#include "Poco/Types.h"
#include "Poco/URI.h"
#include <chrono>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <vector>


namespace Poco::AI::MCP::HTTP {


POCO_DECLARE_EXCEPTION(AIMCPHTTP_API, OAuthException, Poco::RuntimeException)
	/// An authorization that did not get the client a token: the server or
	/// the authorization server answered what the client must not go on
	/// with, the authorization server refused the request, or the user did.


class AIMCPHTTP_API OAuthClient
	/// Gets the access tokens an MCP client needs for an MCP server that
	/// asks for authorization, as the authorization part of MCP revision
	/// 2026-07-28 has it for the Streamable HTTP transport: the client side
	/// of OAuth 2.1 with the authorization code grant and PKCE. An
	/// HTTPClient that is given an OAuthClient sends its token with every
	/// request. It calls renew() before each, which replaces a token that
	/// has expired, and authorize() when the server answers 401, or 403 for
	/// a token whose scope does not suffice.
	///
	/// authorize() then does the following:
	///
	///   - It reads the protected resource metadata of the server (RFC
	///     9728), from the URL the WWW-Authenticate header of the answer
	///     names, or else from the well-known URLs of the endpoint, first
	///     the one with its query. If the URL that gave the metadata before
	///     (Tokens::resourceMetadataURL) is out of order, and the client has
	///     a refresh token, the authorization ends and leaves it: the next
	///     URL may have the metadata of another resource. After forget(), or
	///     without a refresh token, the client goes on to that URL. The
	///     resource the metadata names must be the endpoint, or one it lies
	///     under, with no parameter in its query that the endpoint lacks.
	///     Metadata without a resource is taken as that of the endpoint,
	///     although RFC 9728, section 3.3, has a client refuse it.
	///   - It reads the metadata of the first authorization server the
	///     resource names (RFC 8414, or OpenID Connect Discovery), whose
	///     issuer must be the one the resource named, and which must support
	///     PKCE with S256. The client drops the tokens it has if they are
	///     from another authorization server, and a client id it registered
	///     itself with another one, whatever comes of the authorization: a
	///     refresh token goes to no server but its issuer.
	///   - It gets a client id: one the application registered beforehand
	///     with that authorization server, or the URL of the application's
	///     client id metadata document where the server takes those, or one
	///     from dynamic client registration (RFC 7591). The registration
	///     names the scopes the client asks for and the others the metadata
	///     of the resource lists, as a server may hold the client to them;
	///     if the server refuses it, those the client asks for, or none. The
	///     client registers with a secret only where the server lists the
	///     ways to name oneself to its token endpoint, and all need one. The
	///     client registers itself again when it needs a scope it did not
	///     name, or another redirect URI than the one it named. It goes on
	///     using the old client id, for which alone its refresh token is
	///     good, until it has tokens for the new one. The client also
	///     registers itself again if the token endpoint does not know the
	///     client id from its registration any more. The
	///     authorization endpoint only shows the user an error page then:
	///     after an authorization the browser did not come back from, the
	///     client registers itself again as well, ever more rarely while
	///     that goes on, unless it has a refresh token for the client id.
	///   - It asks for a refresh of the tokens it has, where it has a
	///     refresh token. If it has none, or the authorization server
	///     refuses it, it has the authorization handler of the application
	///     take the user to the authorization server, checks the state and
	///     the issuer (RFC 9207) of the answer, and trades the authorization
	///     code for tokens. A refresh that fails without being refused, as
	///     with a server that is out of order for a moment, ends the
	///     authorization and leaves the refresh token for the next one. An
	///     answer with the status 400 or 401 refuses it also without an
	///     error code, one with 403 only with one.
	///
	/// Every request to the authorization server names the MCP server as
	/// the resource the token is for (RFC 8707), as the metadata names it. A
	/// server may name itself with the query of the endpoint, which then
	/// goes to the authorization server and into the authorization URL: a
	/// key for the MCP server belongs in a header, which a request hook of
	/// the HTTPClient adds, and not in the query. The scopes asked for are
	/// those the server names in its WWW-Authenticate header, or else those
	/// its metadata lists; for a token whose scope did not suffice, those of
	/// the token as well. A request for the openid scope has a nonce, which
	/// some servers require; the client does not use the ID token.
	///
	/// The MCP endpoint must be an https URL, or an http URL of the local
	/// host: a token is not sent in the clear. The URLs the client reads and
	/// posts to come from the server and from the authorization server: each
	/// must be an https URL, or, for an endpoint on the local host, an http
	/// URL of the local host.
	///
	/// The client checks the address a URL leads to, resolving a host name.
	/// For an endpoint elsewhere it refuses a loopback or unspecified address
	/// (127.0.0.0/8, 0.0.0.0/8, ::1, ::), and an address of a private network
	/// unless the endpoint is an address there or Params::privateNetwork is
	/// set. An IPv6 address that carries an IPv4 address is checked as that
	/// one: IPv4-mapped, IPv4-compatible and IPv4-translated
	/// (::ffff:0:0:0/96) addresses, and those of 6to4 (2002::/16) and NAT64
	/// (64:ff9b::/96). The client looks a name up once for a request, and
	/// connects to an address that it has checked. Through a proxy or a
	/// session factory of the application, the proxy or the factory decides
	/// where a name leads, also one that the client cannot resolve. A request
	/// to the local host goes without a proxy. The client follows no
	/// redirects.
	///
	/// Params::timeout bounds each request as a whole, from the lookup of the
	/// name to the end of the connection. As a lookup cannot be ended, it
	/// runs on a thread of its own: if it takes too long, the request ends
	/// with a Poco::TimeoutException, and the thread ends when the lookup
	/// does. Until then other requests to the same host wait for the same
	/// lookup, and start none.
	///
	/// NOTE: A request can take longer where a step has a limit of its own,
	/// or none. A session that looks a name up by itself does so without a
	/// limit: that of a proxy, and that of the host if a session factory of
	/// the application made the session. Each step of opening a tunnel
	/// through a proxy may take as long as the timeout.
	///
	/// The tokens are kept in memory, and so is the client id the client got
	/// by registering itself. An application that keeps them longer reads
	/// them with tokens() and registeredClient(), and gives them back, with
	/// all their members, with setTokens() and setRegisteredClient(): a
	/// refresh token is good for the client id it was issued to only. Tokens
	/// are secrets, and so is the secret of a client.
	///
	/// A client serves one MCP endpoint. Its methods may be called from any
	/// thread; one authorization or renewal runs at a time, and a request
	/// that was refused with a token another request has replaced meanwhile
	/// gets the new one without another authorization. forget(), setTokens()
	/// and setRegisteredClient() do not wait for an authorization or a
	/// renewal that has begun, and win over it: what it gets is thrown away,
	/// and it ends with an OAuthException.
{
public:
	static constexpr std::size_t DEFAULT_MAX_RESPONSE_SIZE = 256*1024;
		/// The default limit of an answer, in bytes.

	static constexpr std::chrono::seconds DEFAULT_TIMEOUT{30};
		/// The default time a request may take.

	static constexpr std::chrono::seconds MAX_EXPIRES{366*24*3600};
		/// The longest lifetime the client accepts for a token; a longer one
		/// is cut to this.

	using AuthorizationHandler = std::function<std::string (const std::string& authorizationURL)>;
		/// Takes the user to the authorization URL, in a browser, and returns
		/// the URL the authorization server sent the browser to in the end:
		/// the redirect URI of the client, with the query the authorization
		/// server added. The application listens on its redirect URI for it,
		/// or has the user paste the URL. An exception of the handler ends
		/// the authorization.
		///
		/// The URL begins with the text of a server: it may hold quotes, a
		/// "$(" and other characters that a shell acts on. A handler that
		/// starts a program for the browser passes the URL as an argument,
		/// as Poco::Process::launch() does, and never within the command
		/// line of a shell.

	struct Registration
		/// A client the application registered with an authorization server
		/// beforehand, or that the client registered itself.
	{
		std::string issuer;
			/// The authorization server the client id belongs to; it is
			/// used with no other.

		std::string clientId;

		std::string clientSecret;
			/// Empty for a public client.

		std::string tokenEndpointAuthMethod;
			/// How the client names itself to the token endpoint:
			/// client_secret_basic, client_secret_post or none. When empty,
			/// a client with a secret uses the first of the two that the
			/// authorization server supports, and one without uses none.

		std::string scope = {};
			/// The scopes the client named when it registered itself,
			/// separated by spaces; empty if it named none, or if the
			/// application registered it.

		std::string redirectURI = {};
			/// The redirect URI the client named when it registered itself;
			/// empty if it is not known, or if the application registered
			/// the client.
	};

	struct Tokens
		/// What an authorization server issued.
	{
		std::string accessToken;

		std::string refreshToken;
			/// Empty if the server issued none.

		std::string scope;
			/// The scopes of the access token, separated by spaces, as far
			/// as the client knows them.

		std::string issuer;
			/// The authorization server that issued the tokens.

		Poco::Timestamp expires;
			/// When the access token expires; meaningful if expiring is set.

		bool expiring = false;
			/// Whether the authorization server said when the token expires.

		std::string resourceMetadataURL = {};
			/// The URL that gave the protected resource metadata of the MCP
			/// server when the client got the tokens; empty if it is not
			/// known. It may have the query of the endpoint, and so a key
			/// that is part of it.
	};

	struct Params
		/// The settings of a client.
	{
		std::string clientName = "POCO MCP Client";
			/// The name a user is shown for the client, for dynamic client
			/// registration.

		std::string redirectURI;
			/// Where the authorization server sends the browser of the user
			/// when it is done: an http URL of the local host the
			/// application listens on, or an https URL. Required. A client
			/// that registers itself does so as a native application with
			/// the former, and as a web application with the latter.
			///
			/// An authorization server may take only the very URI that the
			/// client registered. An application that listens on another
			/// free port in each run has the client register itself again
			/// for the first sign-in of a run, also when it gives the client
			/// back its client id; until then the client renews its tokens
			/// with that one.

		std::string clientMetadataURL;
			/// The https URL of the client id metadata document of the
			/// application, which is its client id at authorization servers
			/// that take such documents; empty for none.

		std::vector<Registration> registrations;
			/// The clients the application registered beforehand, each with
			/// its authorization server.

		bool dynamicRegistration = true;
			/// Whether the client may register itself with an authorization
			/// server that offers it and knows the client in no other way.

		bool refreshTokens = true;
			/// Whether the client asks for the offline_access scope where
			/// the authorization server lists it, to get a refresh token.
			/// If the MCP server names no scope, neither in its challenge
			/// nor in its metadata, it is the only scope the client asks
			/// for, and can replace those the authorization server grants
			/// by default. An application that needs these sets this to
			/// false.

		bool consentPrompt = true;
			/// Whether a request for the offline_access scope, or for a wider
			/// scope when the MCP server has refused a token for its scope,
			/// also has prompt=consent, with which the authorization server
			/// asks the user for consent every time. Without it an OpenID
			/// provider may ignore the offline_access scope and issue no
			/// refresh token (OpenID Connect Core, section 11), and a server
			/// that remembers what the user has granted may ask them nothing
			/// and issue a token of the scope they granted before: the
			/// request that needs the wider one then fails. Some servers
			/// refuse the prompt, for example where only an administrator
			/// may consent; this must be false for them.

		bool privateNetwork = false;
			/// Whether the URLs the server and the authorization server name may
			/// lead to a private network (10.0.0.0/8, 172.16.0.0/12,
			/// 192.168.0.0/16, 100.64.0.0/10, 169.254.0.0/16, 198.18.0.0/15,
			/// 64:ff9b:1::/48, fc00::/7, fe80::/10, fec0::/10) for an endpoint
			/// whose host is not an address there. It never opens the local
			/// host to an endpoint elsewhere. A client must have it in a
			/// network that reaches the IPv4 hosts of the Internet by
			/// addresses of 64:ff9b:1::/48 (NAT64, RFC 8215).

		bool requireIssuer = false;
			/// Whether the client refuses an authorization response without
			/// the issuer (RFC 9207) also from an authorization server whose
			/// metadata does not announce the issuer parameter.

		std::size_t maxResponseSize = DEFAULT_MAX_RESPONSE_SIZE;
			/// The limit of an answer of the server or the authorization
			/// server to the client, in bytes.

		std::chrono::milliseconds timeout = DEFAULT_TIMEOUT;
			/// How long a request of the client may take, with the lookup of
			/// its host. The time the user takes is the handler's.

		HTTPClient::SessionFactory sessionFactory;
			/// Makes the sessions of the requests; createClientSession()
			/// when empty.
	};

	OAuthClient() = delete;

	OAuthClient(const Poco::URI& endpoint, const Params& params, AuthorizationHandler handler);
		/// Creates a client for the MCP endpoint.
		///
		/// Throws Poco::InvalidArgumentException if the endpoint or the
		/// redirect URI is neither an https URL nor an http URL of the local
		/// host, the client metadata URL is given and is no https URL with a
		/// path, or the handler is empty.

	OAuthClient(const OAuthClient&) = delete;
	OAuthClient(OAuthClient&&) = delete;
	OAuthClient& operator = (const OAuthClient&) = delete;
	OAuthClient& operator = (OAuthClient&&) = delete;

	~OAuthClient();
		/// Destroys the client.

	[[nodiscard]] const Poco::URI& endpoint() const;
		/// Returns the MCP endpoint the client gets tokens for.

	[[nodiscard]] std::string accessToken() const;
		/// Returns the access token to send, or an empty string if the
		/// client has none, or one that has expired.

	void authorize(int status, const std::string& challenge, const std::string& refusedToken = std::string(), bool refusedAgain = false);
		/// Gets tokens, for a request the MCP server answered with the
		/// status, 401 or 403, and the WWW-Authenticate headers that are the
		/// challenge, joined with commas; empty if the answer had none.
		/// A 403 with error="insufficient_scope" asks for a token of a wider
		/// scope; another 403 throws an OAuthException.
		/// refusedToken is the access token the request was sent with, empty
		/// for none: if the client has another one by now, which another
		/// request got, a 401 needs no new authorization, and a token the
		/// server refuses although the client just got it with its refresh
		/// token has the user asked.
		/// refusedAgain says that the server had refused the request before,
		/// and that it was sent again after an authorization. If the client
		/// by then has a token that has not expired and that the user has
		/// signed in for, for this request or for another, a further sign-in
		/// would bring one like it: the authorization fails, unless the server
		/// asks for a scope that the user was not asked for.
		///
		/// Each refused request begins an authorization of its own, one after
		/// the other, also after one that failed: with an authorization
		/// server that does not answer, each waits for those before it, and
		/// then for the timeout. A request whose token has expired can take
		/// the timeout twice, first in renew() and then here. Only renew()
		/// pauses after a failure.
		///
		/// Throws OAuthException if the authorization fails, if forget(),
		/// setTokens() or setRegisteredClient() is called before it is done,
		/// or if forget() has dropped the refused token, and passes on the
		/// exceptions of the requests it makes and of the handler.

	void renew();
		/// Gets a new access token with the refresh token if the access token
		/// has expired, or if the client has a refresh token only. Does
		/// nothing otherwise, and never asks the user. An HTTPClient calls it
		/// before every request, since a server that also serves requests
		/// without a token does not ask for one: it would answer the request
		/// as that of a user who is not signed in.
		///
		/// A renewal that fails is no error: the request goes out without a
		/// token, and if the server then asks for one, authorize() does the
		/// rest. The client drops a refresh token that the authorization
		/// server refuses. It keeps one whose renewal failed for another
		/// reason, and does not try again for a minute, so that an
		/// authorization server that is out of order does not hold up every
		/// request.
		///
		/// The client reads the resource metadata from the URL that gave it
		/// before (Tokens::resourceMetadataURL), so that it renews the token
		/// for the resource it was issued for. If that is a well-known URL of
		/// the endpoint, and does not have the metadata, the client goes on
		/// to the others. Metadata that names another authorization server
		/// than the issuer of the tokens ends the renewal, which leaves the
		/// tokens: only authorize() drops them then.
		///
		/// The renewal as a whole takes no longer than Params::timeout, with
		/// the wait for an authorization or a renewal that another thread
		/// has begun.
		///
		/// Throws OAuthException if forget(), setTokens() or
		/// setRegisteredClient() is called before it is done.

	void accepted(const std::string& accessToken);
		/// Tells the client that the MCP server served a request with the
		/// access token. A token the server took and refuses later is
		/// renewed with the refresh token like any other; only one it never
		/// took after a refresh has the user asked.

	[[nodiscard]] Tokens tokens() const;
		/// Returns the tokens the client has; empty ones if it has none.

	void setTokens(const Tokens& tokens);
		/// Gives the client tokens it got earlier. A refresh token is used
		/// with the authorization server that is its issuer, and with no
		/// other: tokens without their issuer are not refreshed. Ends an
		/// authorization or a renewal that has begun.
		///
		/// The client takes the resourceMetadataURL of the tokens as the URL
		/// that gave it the resource metadata before. The rules for the URLs a
		/// server names hold for it: a renewal with a URL the client must not
		/// go to fails, and leaves the tokens. For tokens without that URL,
		/// the client goes to the one that gave it the metadata the last time,
		/// or else to the well-known URLs, where it may find the metadata of
		/// another resource, for which the refresh token is not good.

	[[nodiscard]] Registration registeredClient() const;
		/// Returns the client id the client got by registering itself with
		/// an authorization server; an empty registration if it has none. It
		/// may be another one after an authorization.

	void setRegisteredClient(const Registration& registration);
		/// Gives the client a client id it got by registering itself
		/// earlier, with the scopes and the redirect URI it named then:
		/// without them it does not register itself again when it needs
		/// others. The client id is used with the authorization server that
		/// is its issuer, and the client registers itself again if that
		/// server knows the client id no more. An application that ends after an
		/// authorization the browser did not come back from does not give
		/// the client id back in its next run, as the server may not know
		/// it. Ends an authorization or a renewal that has begun.

	void forget();
		/// Drops the tokens, and the client id the client registered itself.
		/// Ends an authorization or a renewal that has begun, also one that
		/// waits for another, so that none of them signs the user in again.
		/// Nor does a request that is on its way with the dropped token, or
		/// with the one before it: it ends with an OAuthException if the
		/// server refuses it.

private:
	struct Challenge;
	struct Server;
	struct Flow;
	struct Held;
	struct Attempt;

	[[nodiscard]] bool replaced(const Challenge& challenge, bool insufficient, const std::string& refusedToken) const;
	void requireNewScope(const Challenge& challenge) const;
		/// Throws if the client has a token that has not expired and that the
		/// user signed in for, and the server asks for no scope that they were
		/// not asked for then.
	[[nodiscard]] bool renewable() const;
		/// Returns true if renew() has something to do. Called with _mutex
		/// locked.
	[[nodiscard]] Poco::Clock requestDeadline(const Flow& flow) const;
		/// Returns when a request that begins with this call must be done, the
		/// lookup of its host included.
	[[nodiscard]] Held discover(Flow& flow, const Challenge& challenge, const std::string& refusedToken);
		/// Finds the authorization server, the resource and the scopes, and
		/// sets them in the flow. Returns what the client has for that
		/// server.
	[[nodiscard]] Poco::JSON::Object::Ptr resourceMetadata(Flow& flow, const Challenge& challenge) const;
		/// Reads the metadata of the server, and sets its URL in the flow.
	[[nodiscard]] Server serverMetadata(const Flow& flow, const std::string& issuer) const;
	void requireCurrent(const Flow& flow) const;
		/// Throws if forget(), setTokens() or setRegisteredClient() has been
		/// called since the flow began. Called with _mutex locked.
	void hold(const Tokens& tokens);
		/// Takes the tokens as those of the client. Called with _mutex locked.
	[[nodiscard]] Held heldFor(const Flow& flow, const std::string& refusedToken);
	[[nodiscard]] Registration registration(const Flow& flow, const std::string& scope, const std::string& redirectURI);
		/// Returns the client id for the authorization server, and registers
		/// the client if it has none, one the server may not know, or one
		/// that was registered without a scope of the request, or with
		/// another redirect URI; both are empty for a refresh.
	[[nodiscard]] Registration registerClient(const Flow& flow);
	void unregister(const Flow& flow, const Registration& client);
		/// Drops a client id the authorization server does not know, if the
		/// client registered itself to get it.
	[[nodiscard]] bool refresh(const Flow& flow, const Registration& client, const Tokens& held);
	[[nodiscard]] std::string scopesFor(const std::vector<std::string>& requested, const Challenge& challenge, const Poco::JSON::Object::Ptr& pResource, const Server& server) const;
	void authorizeUser(const Flow& flow, const Registration& client);
	[[nodiscard]] Poco::URI authorizationURL(const Flow& flow, const Registration& client, const Attempt& attempt) const;
	[[nodiscard]] std::string authorizationCode(const std::string& answer, const Flow& flow, const Attempt& attempt);
	[[nodiscard]] bool requestTokens(const Flow& flow, const Registration& client, const std::map<std::string, std::string>& grant, const std::string& scope, std::string& refusal);

	const Poco::URI _endpoint;
	const Params _params;
	const AuthorizationHandler _handler;
	mutable Poco::FastMutex _mutex;
	Poco::FastMutex _flowMutex;
	std::string _metadataURL;
		/// The URL that gave the resource metadata the last time, or that
		/// came with the tokens of the application; empty for none.
	Poco::UInt64 _generation = 0;
		/// Counts what the application changes. An authorization or a renewal
		/// keeps its result only if the count is still that of its beginning.
	Tokens _tokens;
	Registration _registered;
	Registration _widened;
		/// The client id of a registration with more scopes, or with another
		/// redirect URI. It takes the place of _registered with the first
		/// tokens issued to it: until then the refresh token is good for the
		/// old one only.
	unsigned _unanswered = 0;
		/// How many times in a row the user was sent to the authorization
		/// server, and the browser did not come back with its answer.
	std::string _refreshed;
	std::string _signedIn;
		/// The access token the user signed in for the last time; empty if a
		/// refresh has replaced it.
	std::string _replaced;
		/// The access token before the present one: a request may still be on
		/// its way with it.
	std::vector<std::string> _forgotten;
		/// The access tokens that forget() dropped the last time: the present
		/// one and the one before.
	Poco::Clock _nextRenewal = 0;
		/// renew() does nothing before that time: the last renewal failed.
	std::vector<std::string> _requestedScopes;
};


//
// inlines
//
inline const Poco::URI& OAuthClient::endpoint() const
{
	return _endpoint;
}


} // namespace Poco::AI::MCP::HTTP


#endif // AIMCPHTTP_OAuthClient_INCLUDED
