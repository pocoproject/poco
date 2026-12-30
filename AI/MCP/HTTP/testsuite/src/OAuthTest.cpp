//
// OAuthTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "OAuthTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/AI/MCP/HTTP/HTTPClient.h"
#include "Poco/AI/MCP/HTTP/OAuthClient.h"
#include "Poco/AI/MCP/HTTP/ServerTransport.h"
#include "Poco/Net/DNS.h"
#include "Poco/Net/HostEntry.h"
#include "Poco/Net/HTMLForm.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPServer.h"
#include "Poco/Net/HTTPServerParams.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerRequestImpl.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPSessionFactory.h"
#include "Poco/Net/HTTPSessionInstantiator.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/ProxyConfig.h"
#include "Poco/Net/ServerSocket.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Net/StreamSocket.h"
#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
#include "Poco/Net/Context.h"
#include "Poco/Net/HTTPSClientSession.h"
#endif
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Base64Decoder.h"
#include "Poco/Base64Encoder.h"
#include "Poco/Bugcheck.h"
#include "Poco/Clock.h"
#include "Poco/DigestEngine.h"
#include "Poco/Event.h"
#include "Poco/Exception.h"
#include "Poco/Mutex.h"
#include "Poco/NumberFormatter.h"
#include "Poco/SHA2Engine.h"
#include "Poco/StreamCopier.h"
#include "Poco/Thread.h"
#include "Poco/ThreadPool.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/URI.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>


#if POCO_OS == POCO_OS_LINUX
#include "TestResolver_LINUX.cpp"
#endif


using Poco::AI::MCP::Server;
using Poco::AI::MCP::ToolResult;
using Poco::AI::MCP::HTTP::HTTPClient;
using Poco::AI::MCP::HTTP::OAuthClient;
using Poco::AI::MCP::HTTP::OAuthException;
using Poco::AI::MCP::HTTP::ServerTransport;
using Poco::JSON::Object;
using namespace std::chrono_literals;


namespace
{
	const std::string REDIRECT("http://127.0.0.1:9/callback");
	const std::string METADATA_URL("https://client.example.com/metadata.json");
	constexpr long MAX_WAIT_MILLISECONDS = 10000;
		/// The most a test waits for what comes soon if all is well.
	constexpr long MAX_HOLD_MILLISECONDS = 30000;
		/// The most the test host or a user waits for the test, which ends
		/// that wait.
	constexpr std::chrono::milliseconds SHORT_TIMEOUT{300};
		/// The timeout of a request that has to end with it.
	constexpr std::chrono::milliseconds MIXED_TIMEOUT{500};
		/// The timeout when some requests have to end with it and others are
		/// served in that time.


	[[nodiscard]] Object::Ptr parse(const std::string& json)
	{
		Poco::JSON::Parser parser;
		return parser.parse(json).extract<Object::Ptr>();
	}


	[[nodiscard]] std::string base64URL(const std::string& bytes)
	{
		std::ostringstream stream;
		Poco::Base64Encoder encoder(stream, Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING);
		encoder << bytes;
		encoder.close();
		return stream.str();
	}


	[[nodiscard]] std::string challengeOf(const std::string& verifier)
	{
		Poco::SHA2Engine256 engine;
		engine.update(verifier);
		const Poco::DigestEngine::Digest& digest = engine.digest();
		return base64URL(std::string(digest.begin(), digest.end()));
	}


	using Fields = std::map<std::string, std::string>;


	[[nodiscard]] std::string credentials(const std::string& authorization)
		/// The client id and the secret of a Basic Authorization header, with
		/// a colon between them; empty for another header.
	{
		const std::string scheme("Basic ");
		if (!authorization.starts_with(scheme)) return std::string();
		std::istringstream encoded(authorization.substr(scheme.size()));
		Poco::Base64Decoder decoder(encoded);
		std::string decoded;
		Poco::StreamCopier::copyToString(decoder, decoded);
		return decoded;
	}


	[[nodiscard]] std::string authMethodOf(const Fields& tokenRequest)
		/// How a token request names its client, in the words of the metadata
		/// of an authorization server.
	{
		if (!tokenRequest.at("authorization").empty()) return "client_secret_basic";
		return tokenRequest.contains("client_secret") ? "client_secret_post" : "none";
	}


	[[nodiscard]] bool includes(const std::string& scopes, const std::string& wanted)
		/// Returns true if a scope string has all the scopes of another.
	{
		std::istringstream stream(wanted);
		std::string scope;
		while (stream >> scope)
		{
			if ((" " + scopes + " ").find(" " + scope + " ") == std::string::npos) return false;
		}
		return true;
	}


	struct Settings
		/// How the test host behaves: an MCP server that asks for
		/// authorization, and its authorization server.
	{
		std::string issuerPath;
			/// The path of the issuer; empty for the host itself.
		std::vector<std::string> metadataPaths = {"/.well-known/oauth-authorization-server"};
			/// Where the metadata of the authorization server is served.
		bool namesMetadata = true;
			/// The 401 answer names the resource metadata URL.
		std::vector<std::string> resourceMetadataPaths = {"/.well-known/oauth-protected-resource/mcp"};
		std::string resource;
			/// The resource of the resource metadata; the endpoint when empty.
		std::map<std::string, std::string> resources;
			/// The resource by the path of the resource metadata, in place of
			/// that one.
		std::string issuerOfMetadata;
			/// The issuer the server metadata names; the issuer when empty.
		std::string authorizationServer;
			/// The authorization server the resource names; the issuer when empty.
		std::string authorizationEndpoint;
		std::string tokenEndpoint;
		std::string registrationEndpoint;
			/// The endpoints the server metadata names; those of the host when empty.
		std::string challengeMethods = "[\"S256\"]";
			/// code_challenge_methods_supported, as a JSON array; none when empty.
		bool clientMetadataDocuments = false;
		bool registration = true;
		bool registersClientId = true;
			/// The answer of the registration has the client id; an empty one otherwise.
		int registrationStatus = 0;
			/// The status with which the server refuses every registration;
			/// zero when it takes them.
		int scopedRegistrationStatus = 0;
			/// The same for a registration that names scopes.
		std::string registrableScopes;
			/// The scopes a registration may name, separated by spaces; the
			/// server refuses one with another scope. Any when empty.
		bool anyPort = false;
			/// The authorization server also takes the redirect URI of a
			/// client with another port than the client registered.
		bool registeredScopesOnly = false;
			/// The authorization server grants a client only the scopes it
			/// has registered.
		std::string registeredSecret;
		std::string registeredAuthMethod;
		std::string secretExpiresAt;
			/// The client_secret_expires_at of a registration, as JSON text;
			/// none when empty.
		std::string authMethods;
			/// token_endpoint_auth_methods_supported, as a JSON array. The
			/// token endpoint refuses a client that names itself in another
			/// way than one of these, or than registeredAuthMethod; it takes
			/// any when empty.
		bool needsClientIdField = false;
			/// The token endpoint refuses a request whose body does not name
			/// the client, also if the Authorization header does.
		std::string challengeScope = "read";
		std::string scopesSupported;
			/// scopes_supported of the resource, as a JSON array.
		std::string serverScopes;
			/// scopes_supported of the authorization server, as a JSON array.
		std::string requiredScope;
			/// A scope a request needs, which the token must have: the
			/// server answers with scopeStatus otherwise.
		int scopeStatus = 403;
		bool forbidden = false;
			/// The server answers 403 without naming a scope.
		bool anonymous = false;
			/// The MCP endpoint also serves requests without a token.
		bool advertisesIssuer = false;
		std::string issuerInResponse = "none";
			/// none, right or wrong.
		std::string redirectError;
		bool wrongState = false;
		bool noState = false;
		bool noCode = false;
		std::string redirectTo;
		int expiresIn = -1;
		bool refreshTokens = false;
		bool reissuesToken = false;
			/// Every access token is the first one.
		bool offlineAccessOnly = false;
			/// The user gets a refresh token only for the offline_access
			/// scope together with prompt=consent, as from an OpenID
			/// provider.
		bool remembersConsent = false;
			/// The authorization server asks the user what they grant a
			/// client the first time, and with prompt=consent; otherwise it
			/// grants the client the same again.
		bool refreshFails = false;
		std::string grantedScope;
			/// The scope of every token, whatever was asked for; the scope
			/// asked for when empty.
		std::string challenge;
			/// The WWW-Authenticate header of a 401 answer, as it is, in
			/// place of the one the host makes; %BASE% stands for the URL
			/// of the host.
		std::string firstChallenge;
			/// A WWW-Authenticate header that comes before that one.
		int tokenStatus = 0;
			/// The status of the answer of the token endpoint when it is
			/// out of order; zero when it works.
		std::string tokenAnswer = "{\"error\":\"temporarily_unavailable\"}";
			/// The body of that answer.
		bool refusesRefreshed = false;
			/// The MCP endpoint takes no token that a refresh issued.
		std::string expiresInText;
			/// The expires_in of a token answer, as JSON text.
		bool trickles = false;
			/// Metadata answers come one byte every 100 ms after their status line.
		int delay = 0;
			/// How long every answer takes that is not one of the MCP
			/// endpoint, in milliseconds.
		std::map<std::string, int> metadataStatus;
			/// The status of GET answers by path, or by path and query, with an
			/// empty object, in place of the metadata or a 404.
		std::string tokenType = "Bearer";
		bool issuesAccessToken = true;
			/// The answer of the token endpoint names an access token.
		bool refusesEveryToken = false;
			/// The MCP endpoint takes no token at all.
		int refreshStatus = 400;
		std::string refreshError = "invalid_grant";
			/// How the token endpoint refuses a refresh token that fails.
		std::string unknownClientError = "invalid_client";
			/// How it refuses a client id it does not know.
		bool namesResource = true;
			/// The resource metadata names its resource.
		bool cutsMetadata = false;
			/// The metadata comes whole, and shorter than its Content-Length
			/// says.
		bool keepsConnection = false;
			/// The host leaves it to the client to end the connection after
			/// the metadata.
	};


	class AuthorizationHost
		/// An HTTP server on an ephemeral 127.0.0.1 port that is an MCP
		/// endpoint behind a bearer token, the metadata of that resource,
		/// and an authorization server; it also stands in for the user and
		/// the browser, with authorize().
	{
	public:
		AuthorizationHost();

		AuthorizationHost(const AuthorizationHost&) = delete;
		AuthorizationHost(AuthorizationHost&&) = delete;
		AuthorizationHost& operator = (const AuthorizationHost&) = delete;
		AuthorizationHost& operator = (AuthorizationHost&&) = delete;

		~AuthorizationHost();

		[[nodiscard]] std::string base() const;

		[[nodiscard]] std::string endpoint() const;

		[[nodiscard]] std::string issuer() const;

		[[nodiscard]] std::string authorize(const std::string& authorizationURL);
			/// What a browser brings back from the authorization server: the
			/// redirect URI with the code, or what the settings ask for.
			/// Throws a TimeoutException, as a handler that waits in vain, if
			/// the server does not know the client id, or if the client did
			/// not register the redirect URI: it does not send the browser
			/// back then (RFC 6749, section 4.1.2.1).

		void set(const std::function<void (Settings&)>& change);
			/// Changes the settings, which the threads of the server read.

		void revoke(const std::string& token);
			/// Has the MCP endpoint take a token no more.

		void addClient(const std::string& clientId);
			/// Has the authorization server know a client that somebody
			/// registered beforehand.

		void forgetClient(const std::string& clientId);
			/// Has the authorization server know a client no more.

		[[nodiscard]] OAuthClient::AuthorizationHandler handler();

		[[nodiscard]] std::shared_ptr<OAuthClient> oauth(OAuthClient::Params params = OAuthClient::Params());

		Settings settings;
		Server server;
		Poco::FastMutex mutex;
		std::vector<Fields> authorizations;
			/// The authorization requests, in their order.
		std::vector<Fields> tokenRequests;
			/// The token requests, with the Authorization header as the
			/// field "authorization".
		std::vector<std::string> bearers;
			/// The tokens of the requests to the MCP endpoint; empty for a
			/// request without one.
		std::vector<std::string> fetched;
			/// The paths of the GET requests as they were sent, with their
			/// queries, in their order.
		std::vector<std::string> authorizationHeaders;
			/// The Authorization headers of requests not to the MCP endpoint;
			/// empty for a request without one.
		int registrations = 0;
		std::vector<std::string> registrationRequests;
			/// The bodies of the registration requests, in their order; also
			/// of those the server refused.
		std::function<void ()> onRegister;
			/// Called while a client waits for the answer to its
			/// registration; set before the requests begin.
		std::function<void ()> onToken;
			/// Called while a client waits for the answer of the token
			/// endpoint; set before the requests begin.
		std::function<void ()> onRefuse;
			/// Called for every request the MCP endpoint refuses; set before
			/// the requests begin.

	private:
		class Handler: public Poco::Net::HTTPRequestHandler
		{
		public:
			Handler() = delete;
			explicit Handler(AuthorizationHost& host);

			void handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response) override;

		private:
			AuthorizationHost& _host;
		};

		class Factory: public Poco::Net::HTTPRequestHandlerFactory
		{
		public:
			Factory() = delete;
			explicit Factory(AuthorizationHost& host);

			[[nodiscard]] Poco::Net::HTTPRequestHandler* createRequestHandler(const Poco::Net::HTTPServerRequest&) override;

		private:
			AuthorizationHost& _host;
		};

		static void send(Poco::Net::HTTPServerResponse& response, int status, const std::string& json);

		void trickle(Poco::Net::HTTPServerRequest& request, const std::string& json);
			/// Sends the status line, then the rest one byte every 100 ms, less
			/// than a read of the client waits, until done or the host stops.

		[[nodiscard]] std::string resourceMetadata(const std::string& path) const;
			/// The resource metadata at a path. Called with mutex locked.

		[[nodiscard]] std::string serverMetadata() const;

		void handle(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response);

		void registerClient(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response);

		void issueToken(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response);

		void serve(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response);

		[[nodiscard]] bool knows(const std::string& clientId) const;
			/// Returns true if the authorization server knows a client id.
			/// Called with mutex locked.

		[[nodiscard]] bool sendsBack(const std::string& clientId, const std::string& redirectURI) const;
			/// Returns true if the authorization server sends the browser to
			/// the redirect URI for a client. Called with mutex locked.

		Poco::UInt16 _port = 0;
		Poco::Event _released{Poco::Event::EVENT_MANUALRESET};
		std::set<std::string> _revoked;
		Poco::ThreadPool _threadPool;
		std::unique_ptr<Poco::Net::HTTPServer> _pServer;
		ServerTransport _transport;
		std::map<std::string, Fields> _clients;
			/// The scopes, the secret and the redirect URI of each registered
			/// client, and what the user granted it.
		std::map<std::string, Fields> _codes;
		std::map<std::string, std::string> _tokens;
		std::map<std::string, Fields> _refreshTokens;
			/// The client id, the scope and the resource of each refresh token.
		int _issued = 0;
	};


	AuthorizationHost::AuthorizationHost()
	{
		server.registerTool("echo", "Echo.", nullptr, [](const Object::Ptr& pArgs)
		{
			ToolResult result;
			result.addText(pArgs->optValue<std::string>("message", ""));
			return result;
		});
		Poco::Net::ServerSocket socket(Poco::Net::SocketAddress("127.0.0.1", 0));
		_port = socket.address().port();
		Poco::Net::HTTPServerParams::Ptr pParams = new Poco::Net::HTTPServerParams;
		pParams->setAutoDecodeHeaders(false);
		_pServer = std::make_unique<Poco::Net::HTTPServer>(new Factory(*this), _threadPool, socket, pParams);
		_pServer->start();
	}


	AuthorizationHost::~AuthorizationHost()
	{
		_released.set();
		_pServer->stopAll(true);
		// The threads of the server outlive it: no handler may use the
		// members of the host after they are gone.
		_threadPool.joinAll();
	}


	std::string AuthorizationHost::base() const
	{
		return "http://127.0.0.1:" + std::to_string(_port);
	}


	std::string AuthorizationHost::endpoint() const
	{
		return base() + "/mcp";
	}


	std::string AuthorizationHost::issuer() const
	{
		return base() + settings.issuerPath;
	}


	std::string AuthorizationHost::authorize(const std::string& authorizationURL)
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		const Poco::URI uri(authorizationURL);
		Fields request;
		for (const auto& parameter: uri.getQueryParameters()) request[parameter.first] = parameter.second;
		authorizations.push_back(request);
		if (!sendsBack(request["client_id"], request["redirect_uri"])) throw Poco::TimeoutException("The browser did not come back");
		if (settings.remembersConsent)
		{
			Fields& client = _clients[request["client_id"]];
			if (!client.contains("granted") || request["prompt"] == "consent") client["granted"] = request["scope"];
			request["scope"] = client["granted"];
		}
		const std::string code = "code-" + std::to_string(authorizations.size());
		_codes[code] = request;

		Poco::URI redirect(settings.redirectTo.empty() ? request["redirect_uri"] : settings.redirectTo);
		std::string error = settings.redirectError;
		if (settings.registeredScopesOnly && !includes(_clients[request["client_id"]]["scope"], request["scope"])) error = "invalid_scope";
		// Not every OpenID provider goes without a nonce.
		if (includes(request["scope"], "openid") && request["nonce"].empty()) error = "invalid_request";
		if (error.empty())
		{
			if (!settings.noCode) redirect.addQueryParameter("code", code);
		}
		else
		{
			redirect.addQueryParameter("error", error);
			redirect.addQueryParameter("error_description", "refused by the test");
		}
		if (!settings.noState) redirect.addQueryParameter("state", settings.wrongState ? "another" : request["state"]);
		if (settings.issuerInResponse == "right") redirect.addQueryParameter("iss", issuer());
		else if (settings.issuerInResponse == "wrong") redirect.addQueryParameter("iss", issuer() + "/");
		return redirect.toString();
	}


	void AuthorizationHost::set(const std::function<void (Settings&)>& change)
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		change(settings);
	}


	void AuthorizationHost::revoke(const std::string& token)
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		_revoked.insert(token);
	}


	void AuthorizationHost::addClient(const std::string& clientId)
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		_clients[clientId] = Fields();
	}


	void AuthorizationHost::forgetClient(const std::string& clientId)
	{
		Poco::FastMutex::ScopedLock lock(mutex);
		_clients.erase(clientId);
	}


	OAuthClient::AuthorizationHandler AuthorizationHost::handler()
	{
		return [this](const std::string& url) { return authorize(url); };
	}


	std::shared_ptr<OAuthClient> AuthorizationHost::oauth(OAuthClient::Params params)
	{
		if (params.redirectURI.empty()) params.redirectURI = REDIRECT;
		return std::make_shared<OAuthClient>(Poco::URI(endpoint()), params, handler());
	}


	AuthorizationHost::Handler::Handler(AuthorizationHost& host):
		_host(host)
	{
	}


	void AuthorizationHost::Handler::handleRequest(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		_host.handle(request, response);
	}


	AuthorizationHost::Factory::Factory(AuthorizationHost& host):
		_host(host)
	{
	}


	Poco::Net::HTTPRequestHandler* AuthorizationHost::Factory::createRequestHandler(const Poco::Net::HTTPServerRequest&)
	{
		return new Handler(_host);
	}


	void AuthorizationHost::send(Poco::Net::HTTPServerResponse& response, int status, const std::string& json)
	{
		response.setStatus(static_cast<Poco::Net::HTTPResponse::HTTPStatus>(status));
		response.setContentType("application/json");
		response.sendBuffer(json.data(), json.size());
	}


	void AuthorizationHost::trickle(Poco::Net::HTTPServerRequest& request, const std::string& json)
	{
		Poco::Net::StreamSocket socket = static_cast<Poco::Net::HTTPServerRequestImpl&>(request).detachSocket();
		const std::string statusLine("HTTP/1.1 200 OK\r\n");
		const std::string rest = "Content-Type: application/json\r\nContent-Length: " + std::to_string(json.size()) + "\r\n\r\n" + json;
		try
		{
			socket.sendBytes(statusLine.data(), static_cast<int>(statusLine.size()));
			for (const char c: rest)
			{
				if (_released.tryWait(100) || socket.sendBytes(&c, 1) != 1) return;
			}
		}
		catch (const Poco::Exception&)
		{
			// The client has closed the connection.
		}
	}


	std::string AuthorizationHost::resourceMetadata(const std::string& path) const
	{
		std::string resource = settings.resource.empty() ? endpoint() : settings.resource;
		if (settings.resources.contains(path)) resource = settings.resources.at(path);
		std::string json = "{\"authorization_servers\":[\"" + (settings.authorizationServer.empty() ? issuer() : settings.authorizationServer) + "\"]";
		if (settings.namesResource) json += ",\"resource\":\"" + resource + "\"";
		if (!settings.scopesSupported.empty()) json += ",\"scopes_supported\":" + settings.scopesSupported;
		return json + "}";
	}


	std::string AuthorizationHost::serverMetadata() const
	{
		std::string json = "{\"issuer\":\"" + (settings.issuerOfMetadata.empty() ? issuer() : settings.issuerOfMetadata) + "\"";
		json += ",\"authorization_endpoint\":\"" + (settings.authorizationEndpoint.empty() ? base() + "/authorize" : settings.authorizationEndpoint) + "\"";
		json += ",\"token_endpoint\":\"" + (settings.tokenEndpoint.empty() ? base() + "/token" : settings.tokenEndpoint) + "\"";
		if (settings.registration) json += ",\"registration_endpoint\":\"" + (settings.registrationEndpoint.empty() ? base() + "/register" : settings.registrationEndpoint) + "\"";
		if (!settings.challengeMethods.empty()) json += ",\"code_challenge_methods_supported\":" + settings.challengeMethods;
		if (settings.clientMetadataDocuments) json += ",\"client_id_metadata_document_supported\":true";
		if (settings.advertisesIssuer) json += ",\"authorization_response_iss_parameter_supported\":true";
		if (!settings.authMethods.empty()) json += ",\"token_endpoint_auth_methods_supported\":" + settings.authMethods;
		if (!settings.serverScopes.empty()) json += ",\"scopes_supported\":" + settings.serverScopes;
		return json + "}";
	}


	void AuthorizationHost::handle(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		const std::string path = Poco::URI(request.getURI()).getRawPath();
		if (path != "/mcp")
		{
			int delay = 0;
			{
				Poco::FastMutex::ScopedLock lock(mutex);
				authorizationHeaders.push_back(request.get("Authorization", ""));
				delay = settings.delay;
			}
			if (delay > 0) _released.tryWait(delay);
		}
		if (request.getMethod() == "GET")
		{
			std::string json;
			bool trickles = false;
			bool cut = false;
			int status = 0;
			bool keeps = false;
			{
				Poco::FastMutex::ScopedLock lock(mutex);
				keeps = settings.keepsConnection;
				trickles = settings.trickles;
				cut = settings.cutsMetadata;
				for (const std::string& served: {path, request.getURI()})
				{
					if (settings.metadataStatus.contains(served)) status = settings.metadataStatus.at(served);
				}
				fetched.push_back(request.getURI());
				for (const std::string& served: settings.resourceMetadataPaths)
				{
					if (path == served || request.getURI() == served) json = resourceMetadata(served);
				}
				for (const std::string& served: settings.metadataPaths)
				{
					if (path == served) json = serverMetadata();
				}
			}
			if (trickles) trickle(request, json);
			else if (status != 0) send(response, status, "{}");
			else if (json.empty()) send(response, 404, "{}");
			else if (cut || keeps)
			{
				// All of the document, and then the connection closed
				// before the length the answer promised, or not at all.
				response.setContentType("application/json");
				response.setContentLength(static_cast<std::streamsize>(json.size() + (cut ? 16 : 0)));
				std::ostream& out = response.send();
				out << json;
				out.flush();
				if (keeps) _released.tryWait(MAX_HOLD_MILLISECONDS);
			}
			else send(response, 200, json);
		}
		else if (path == "/register") registerClient(request, response);
		else if (path == "/token") issueToken(request, response);
		else if (path == "/mcp") serve(request, response);
		else send(response, 404, "{}");
	}


	void AuthorizationHost::registerClient(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		std::string body;
		Poco::StreamCopier::copyToString(request.stream(), body);
		if (onRegister != nullptr) onRegister();
		const Object::Ptr pClient = parse(body);
		const std::string scope = pClient->optValue<std::string>("scope", "");
		int refusal = 0;
		{
			Poco::FastMutex::ScopedLock lock(mutex);
			registrationRequests.push_back(body);
			refusal = settings.registrationStatus;
			if (refusal == 0 && !scope.empty()) refusal = settings.scopedRegistrationStatus;
			if (!settings.registrableScopes.empty() && !includes(settings.registrableScopes, scope)) refusal = 400;
		}
		// OpenID Connect Registration, section 2, has a server check this.
		const std::string redirectURI = pClient->getArray("redirect_uris")->getElement<std::string>(0);
		const Poco::URI redirect(redirectURI);
		if ((pClient->getValue<std::string>("application_type") == "native") != (redirect.getScheme() == "http")) refusal = 400;
		if (refusal != 0)
		{
			send(response, refusal, "{\"error\":\"invalid_client_metadata\"}");
			return;
		}
		std::string json;
		{
			Poco::FastMutex::ScopedLock lock(mutex);
			const std::string clientId = "dynamic-" + std::to_string(++registrations);
			// A client that is to name itself with a secret gets one.
			std::string secret = settings.registeredSecret;
			const std::string method = settings.registeredAuthMethod.empty() ? pClient->getValue<std::string>("token_endpoint_auth_method") : settings.registeredAuthMethod;
			if (secret.empty() && method != "none") secret = "secret-of-" + clientId;
			_clients[clientId] = Fields{{"scope", scope}, {"client_secret", secret}, {"redirect_uri", redirectURI}};
			json = "{\"client_id\":\"" + (settings.registersClientId ? clientId : std::string()) + "\"";
			if (!secret.empty()) json += ",\"client_secret\":\"" + secret + "\"";
			if (!settings.registeredAuthMethod.empty()) json += ",\"token_endpoint_auth_method\":\"" + settings.registeredAuthMethod + "\"";
			if (!settings.secretExpiresAt.empty()) json += ",\"client_secret_expires_at\":" + settings.secretExpiresAt;
			json += "}";
		}
		send(response, 201, json);
	}


	void AuthorizationHost::issueToken(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		Poco::Net::HTMLForm form(request, request.stream());
		Fields fields;
		for (const auto& field: form) fields[field.first] = field.second;
		fields["authorization"] = request.get("Authorization", "");
		if (onToken != nullptr) onToken();

		Poco::FastMutex::ScopedLock lock(mutex);
		tokenRequests.push_back(fields);
		if (settings.tokenStatus != 0)
		{
			send(response, settings.tokenStatus, settings.tokenAnswer);
			return;
		}
		if (settings.needsClientIdField && !fields.contains("client_id"))
		{
			send(response, 401, "{\"error\":\"unauthorized_client\"}");
			return;
		}
		const std::string method = authMethodOf(fields);
		const std::string authenticated = credentials(fields["authorization"]);
		const std::string client = authenticated.empty() ? fields["client_id"] : authenticated.substr(0, authenticated.find(':'));
		const std::string secret = authenticated.empty() ? fields["client_secret"] : authenticated.substr(authenticated.find(':') + 1);
		if (!knows(client) || secret != _clients[client]["client_secret"])
		{
			send(response, 401, "{\"error\":\"" + settings.unknownClientError + "\"}");
			return;
		}
		if (!settings.authMethods.empty() && method != settings.registeredAuthMethod && settings.authMethods.find('"' + method + '"') == std::string::npos)
		{
			send(response, 403, "{\"error\":\"unauthorized_client\"}");
			return;
		}
		std::string scope;
		bool offlineAccess = true;
		if (fields["grant_type"] == "authorization_code")
		{
			const auto it = _codes.find(fields["code"]);
			// The code is traded once, by the one that has the verifier
			// of its challenge.
			if (it == _codes.end() || client != it->second["client_id"] || challengeOf(fields["code_verifier"]) != it->second["code_challenge"] || fields["redirect_uri"] != it->second["redirect_uri"])
			{
				send(response, 400, "{\"error\":\"invalid_grant\",\"error_description\":\"the code is not good\"}");
				return;
			}
			scope = it->second["scope"];
			offlineAccess = includes(scope, "offline_access") && it->second["prompt"] == "consent";
			_codes.erase(it);
		}
		else if (fields["grant_type"] == "refresh_token")
		{
			const auto it = _refreshTokens.find(fields["refresh_token"]);
			// It is good for the client it was issued to (RFC 6749,
			// section 6).
			if (settings.refreshFails || it == _refreshTokens.end() || client != it->second["client_id"])
			{
				send(response, settings.refreshStatus, "{\"error\":\"" + settings.refreshError + "\"}");
				return;
			}
			// And for its resource (RFC 8707, section 2.2).
			if (fields["resource"] != it->second["resource"])
			{
				send(response, 400, "{\"error\":\"invalid_target\"}");
				return;
			}
			scope = it->second["scope"];
		}
		else
		{
			send(response, 400, "{\"error\":\"unsupported_grant_type\"}");
			return;
		}
		if (!settings.grantedScope.empty()) scope = settings.grantedScope;
		++_issued;
		const std::string token = "token-" + std::to_string(settings.reissuesToken ? 1 : _issued);
		_tokens[token] = scope;
		std::string json = "{\"token_type\":\"" + settings.tokenType + "\"";
		if (settings.issuesAccessToken) json += ",\"access_token\":\"" + token + "\"";
		if (!scope.empty()) json += ",\"scope\":\"" + scope + "\"";
		if (settings.expiresIn >= 0) json += ",\"expires_in\":" + std::to_string(settings.expiresIn);
		if (!settings.expiresInText.empty()) json += ",\"expires_in\":" + settings.expiresInText;
		if (settings.refusesRefreshed && fields["grant_type"] == "refresh_token") _revoked.insert(token);
		if (settings.refreshTokens && (offlineAccess || !settings.offlineAccessOnly))
		{
			const std::string refreshToken = "refresh-" + std::to_string(_issued);
			_refreshTokens[refreshToken] = Fields{{"client_id", client}, {"scope", scope}, {"resource", fields["resource"]}};
			json += ",\"refresh_token\":\"" + refreshToken + "\"";
		}
		send(response, 200, json + "}");
	}


	void AuthorizationHost::serve(Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response)
	{
		const std::string authorization = request.get("Authorization", "");
		const std::string bearer = authorization.starts_with("Bearer ") ? authorization.substr(7) : std::string();
		int status = 0;
		std::string challenge;
		std::string firstChallenge;
		{
			Poco::FastMutex::ScopedLock lock(mutex);
			firstChallenge = settings.firstChallenge;
			bearers.push_back(bearer);
			const auto it = _tokens.find(bearer);
			const bool anonymous = settings.anonymous && bearer.empty();
			const std::string metadata = settings.namesMetadata ? "resource_metadata=\"" + base() + settings.resourceMetadataPaths.front() + "\"" : std::string();
			if (!anonymous && (it == _tokens.end() || _revoked.contains(bearer) || settings.refusesEveryToken))
			{
				status = 401;
				challenge = "Bearer " + metadata;
				if (!settings.challengeScope.empty()) challenge += std::string(metadata.empty() ? "" : ", ") + "scope=\"" + settings.challengeScope + "\"";
				if (!settings.challenge.empty())
				{
					challenge = settings.challenge;
					const std::string::size_type at = challenge.find("%BASE%");
					if (at != std::string::npos) challenge.replace(at, 6, base());
				}
			}
			else if (settings.forbidden)
			{
				status = 403;
			}
			else if (!anonymous && !includes(it->second, settings.requiredScope))
			{
				status = settings.scopeStatus;
				challenge = "Bearer error=\"insufficient_scope\", error_description=\"the token lacks a scope\", scope=\"" + settings.requiredScope + "\", " + metadata;
			}
		}
		if (status != 0)
		{
			// The request is refused before its body is read.
			std::string body;
			Poco::StreamCopier::copyToString(request.stream(), body);
			if (!firstChallenge.empty()) response.add("WWW-Authenticate", firstChallenge);
			if (!challenge.empty()) response.add("WWW-Authenticate", challenge);
			send(response, status, "{}");
			if (onRefuse != nullptr) onRefuse();
			return;
		}
		_transport.handle(server, request, response);
	}


	bool AuthorizationHost::knows(const std::string& clientId) const
	{
		return _clients.contains(clientId) || (settings.clientMetadataDocuments && clientId == METADATA_URL);
	}


	bool AuthorizationHost::sendsBack(const std::string& clientId, const std::string& redirectURI) const
	{
		if (!knows(clientId)) return false;
		const auto it = _clients.find(clientId);
		// Of a client that somebody registered beforehand it is not known.
		if (it == _clients.end() || !it->second.contains("redirect_uri")) return true;
		const std::string registered = it->second.at("redirect_uri");
		if (!settings.anyPort) return registered == redirectURI;
		Poco::URI moved(registered);
		moved.setPort(Poco::URI(redirectURI).getPort());
		return moved.toString() == redirectURI;
	}


	[[nodiscard]] std::string echo(HTTPClient& client, const std::string& message)
	{
		Object::Ptr pArgs = new Object;
		pArgs->set("message", message);
		return client.callTool("echo", pArgs).content().getObject(0)->getValue<std::string>("text");
	}


	[[nodiscard]] bool served(HTTPClient& client)
		/// Returns true if the server serves a request of the client, and
		/// false if it ends with an exception.
	{
		try
		{
			return client.listTools().size() == 1;
		}
		catch (const Poco::Exception&)
		{
			return false;
		}
	}


	[[nodiscard]] bool refused(AuthorizationHost& host, const OAuthClient::Params& params = OAuthClient::Params())
		/// Returns true if a request of a client ends with the exception of
		/// an authorization that failed.
	{
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth(params));
		try
		{
			static_cast<void>(client.listTools());
			return false;
		}
		catch (const OAuthException&)
		{
			return true;
		}
	}


	void expire(OAuthClient& client)
		/// Has the access token of a client expire.
	{
		OAuthClient::Tokens tokens = client.tokens();
		tokens.expiring = true;
		tokens.expires = Poco::Timestamp() - Poco::Timespan(1, 0);
		client.setTokens(tokens);
	}


	void expireSecret(OAuthClient& client)
		/// Has the secret of a client expire; a client without one gets one.
	{
		OAuthClient::Registration registration = client.registeredClient();
		if (registration.clientSecret.empty()) registration.clientSecret = "not used";
		registration.secretExpires = Poco::Timestamp() - Poco::Timespan(1, 0);
		client.setRegisteredClient(registration);
	}


	[[nodiscard]] std::shared_ptr<OAuthClient> expiredClient(AuthorizationHost& host, const OAuthClient::Params& params = OAuthClient::Params())
		/// A client that is signed in and has a refresh token, and whose
		/// access token has expired.
	{
		host.set([](Settings& settings) { settings.refreshTokens = true; });
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth(params);
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		expire(*pOAuth);
		return pOAuth;
	}


	[[nodiscard]] std::shared_ptr<OAuthClient> laterClient(AuthorizationHost& host, const OAuthClient& client, const OAuthClient::Params& params = OAuthClient::Params())
		/// The client of a later run, with what the application has kept of
		/// another one.
	{
		const std::shared_ptr<OAuthClient> pLater = host.oauth(params);
		pLater->setTokens(client.tokens());
		pLater->setRegisteredClient(client.registeredClient());
		return pLater;
	}


	struct Refreshes
		/// What came of two authorizations at a time.
	{
		int failures = 0;
		std::size_t signIns = 0;
		std::size_t tokenRequests = 0;
		std::string refreshToken;
	};


	[[nodiscard]] Refreshes refreshAtOnce(bool blockedBefore, int milliseconds)
		/// Two authorizations refresh a token, and each gets a 403 without an
		/// error code; with blockedBefore another one got it before them. The
		/// second begins while the first waits for its answer. Nothing tells
		/// when it waits for the first: it has some milliseconds until then.
	{
		std::atomic<bool> refreshing{false};
		Poco::Event firstRefreshes(Poco::Event::EVENT_MANUALRESET);
		Poco::Event secondWaits(Poco::Event::EVENT_MANUALRESET);
		AuthorizationHost host;
		host.set([](Settings& settings)
		{
			settings.refreshTokens = true;
			settings.reissuesToken = true;
			settings.refreshFails = true;
			settings.refreshStatus = 403;
			settings.refreshError.clear();
		});
		host.onToken = [&refreshing, &firstRefreshes, &secondWaits]()
		{
			if (!refreshing) return;
			firstRefreshes.set();
			secondWaits.tryWait(MAX_WAIT_MILLISECONDS);
		};
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		std::atomic<int> failures{0};
		const auto authorize = [&pOAuth, &failures]()
		{
			try
			{
				pOAuth->authorize(401, "Bearer scope=\"read\"", "token-1");
			}
			catch (const Poco::Exception&)
			{
				++failures;
			}
		};
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		if (blockedBefore) authorize();
		failures = 0;
		refreshing = true;
		std::thread first(authorize);
		const bool refreshes = firstRefreshes.tryWait(MAX_WAIT_MILLISECONDS);
		Poco::Event secondBegins;
		std::thread second([&authorize, &secondBegins]()
		{
			secondBegins.set();
			authorize();
		});
		const bool begins = secondBegins.tryWait(MAX_WAIT_MILLISECONDS);
		Poco::Thread::sleep(milliseconds);
		secondWaits.set();
		first.join();
		second.join();
		if (!refreshes || !begins) throw Poco::TimeoutException("The authorizations did not begin");
		Refreshes result;
		result.failures = failures;
		result.refreshToken = pOAuth->tokens().refreshToken;
		Poco::FastMutex::ScopedLock lock(host.mutex);
		result.signIns = host.authorizations.size();
		result.tokenRequests = host.tokenRequests.size();
		return result;
	}


	const std::string REMOTE_ENDPOINT("https://mcp.example.com/mcp");

	const std::vector<std::string> LOCAL_HOSTS = {
		"localhost.", "LOCALHOST.", "foo.localhost", "127.1", "127.0.1", "2130706433", "0x7f000001", "0177.0.0.1",
		"127.0.0.2", "0.0.0.0", "0", "00", "0x0", "0.0", "0.0.0", "0.1.2.3", "[0:0:0:0:0:0:0:1]", "[::ffff:127.0.0.1]",
		"[::ffff:7f00:1]", "[::]", "[::ffff:0.0.0.0]", "[::127.0.0.1]", "[::ffff:0:127.0.0.1]", "[::ffff:0:0.0.0.0]",
		"[64:ff9b::127.0.0.1]", "[64:ff9b::]", "[2002:7f00:1::]", "[2002:7fff:ffff:1::c000:201]", "[2002::1]"
	};
		/// Hosts of URLs that lead to the client's own machine.

	const std::vector<std::string> PRIVATE_HOSTS = {
		"10.0.0.1", "172.16.0.1", "172.31.255.254", "192.168.1.1", "100.64.0.1", "100.127.255.254", "169.254.169.254",
		"[fd00::1]", "[fc00::1]", "[fe80::1]", "[fec0::1]", "[::ffff:10.0.0.1]", "[::ffff:a9fe:a9fe]", "012.0.0.1",
		"167772161", "0xa9fea9fe", "198.18.0.1", "198.19.255.254", "[::ffff:0:10.0.0.1]", "[64:ff9b::192.168.1.1]",
		"[64:ff9b::a9fe:a9fe]", "[2002:a00:1::1]", "[2002:c612:1:ffff::c000:201]", "[64:ff9b:1::1]", "[64:ff9b:1:ffff::c000:201]"
	};
		/// Hosts of URLs that lead to a private network.


	[[nodiscard]] OAuthClient::Params recording(std::vector<std::string>& hosts, const std::string& served = std::string(), const std::string& base = std::string())
		/// Params whose session factory records each host and connects nowhere,
		/// except that the served host goes to base, unrecorded.
	{
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		params.sessionFactory = [&hosts, served, base](const Poco::URI& uri)
		{
			if (!served.empty() && uri.getHost() == served)
			{
				const Poco::URI target(base);
				return std::make_unique<Poco::Net::HTTPClientSession>(target.getHost(), target.getPort());
			}
			hosts.push_back(uri.getHost());
			throw Poco::IOException("The test connects nowhere", uri.toString());
		};
		return params;
	}


	[[nodiscard]] bool reaches(const std::string& endpoint, const std::string& host, bool privateNetwork = false)
		/// Returns true if the client goes to resource metadata named at the host.
	{
		std::vector<std::string> hosts;
		OAuthClient::Params params = recording(hosts);
		params.privateNetwork = privateNetwork;
		OAuthClient client(Poco::URI(endpoint), params, [](const std::string&) { return std::string(); });
		try
		{
			client.authorize(401, "Bearer resource_metadata=\"https://" + host + ":8443/metadata\"");
		}
		catch (const OAuthException&)
		{
		}
		catch (const Poco::IOException&)
		{
			// Only the session factory may throw it.
			if (hosts.empty()) throw;
		}
		return !hosts.empty();
	}


	class DefaultSessions
		/// Makes the sessions for https URLs of the clients without a session
		/// factory, as long as it exists. The sessions record the address
		/// they are to connect to, and speak http with the test host.
	{
	public:
		DefaultSessions() = delete;
		POCO_NODISCARD_CTOR explicit DefaultSessions(const AuthorizationHost& host);
		~DefaultSessions();
			/// Leaves the default session factory without a proxy.

		DefaultSessions(const DefaultSessions&) = delete;
		DefaultSessions(DefaultSessions&&) = delete;
		DefaultSessions& operator = (const DefaultSessions&) = delete;
		DefaultSessions& operator = (DefaultSessions&&) = delete;

		[[nodiscard]] std::unique_ptr<Poco::Net::HTTPClientSession> create(const Poco::URI& uri, const Poco::Net::ProxyConfig& proxyConfig);

		std::vector<std::string> targets;
			/// The addresses, in the order of the connections.
		std::vector<Poco::Timespan> timeouts;
			/// The timeouts of the sessions, in the same order.
		int lookups = 0;
			/// How many of the sessions looked their host up by themselves.
		std::function<void (Poco::Net::HTTPClientSession&)> onCreate;
			/// Called with each session, before the client gets it.

	private:
		class Session: public Poco::Net::HTTPClientSession
		{
		public:
			Session() = delete;
			Session(const Poco::URI& uri, DefaultSessions& sessions);

		protected:
			void connect(const Poco::Net::SocketAddress& address) override;

		private:
			DefaultSessions& _sessions;
		};

		class Instantiator: public Poco::Net::HTTPSessionInstantiator
		{
		public:
			Instantiator() = delete;
			explicit Instantiator(DefaultSessions& sessions);

			[[nodiscard]] Poco::Net::HTTPClientSession* createClientSession(const Poco::URI& uri) override;

		private:
			DefaultSessions& _sessions;
		};

		const Poco::Net::SocketAddress _host;
	};


	DefaultSessions::DefaultSessions(const AuthorizationHost& host):
		_host("127.0.0.1", Poco::URI(host.base()).getPort())
	{
		Poco::Net::HTTPSessionFactory::defaultFactory().registerProtocol("https", new Instantiator(*this));
	}


	DefaultSessions::~DefaultSessions()
	{
		Poco::Net::HTTPSessionFactory::defaultFactory().setProxyConfig(Poco::Net::ProxyConfig());
		Poco::Net::HTTPSessionFactory::defaultFactory().unregisterProtocol("https");
	}


	std::unique_ptr<Poco::Net::HTTPClientSession> DefaultSessions::create(const Poco::URI& uri, const Poco::Net::ProxyConfig& proxyConfig)
	{
		std::unique_ptr<Poco::Net::HTTPClientSession> pSession = std::make_unique<Session>(uri, *this);
		pSession->setProxyConfig(proxyConfig);
		if (onCreate != nullptr) onCreate(*pSession);
		return pSession;
	}


	DefaultSessions::Session::Session(const Poco::URI& uri, DefaultSessions& sessions):
		Poco::Net::HTTPClientSession(uri.getHost(), uri.getPort()),
		_sessions(sessions)
	{
	}


	void DefaultSessions::Session::connect(const Poco::Net::SocketAddress& address)
	{
		_sessions.targets.push_back(address.toString());
		_sessions.timeouts.push_back(getTimeout());
		if (getProxyHost().empty() && !getResolvedAddress().has_value()) ++_sessions.lookups;
		Poco::Net::HTTPClientSession::connect(_sessions._host);
	}


	DefaultSessions::Instantiator::Instantiator(DefaultSessions& sessions):
		_sessions(sessions)
	{
	}


	Poco::Net::HTTPClientSession* DefaultSessions::Instantiator::createClientSession(const Poco::URI& uri)
	{
		return _sessions.create(uri, getProxyConfig()).release();
	}


	void nameHosts(AuthorizationHost& host, const std::string& resource, const std::string& authorizationServer)
		/// Has the test host name itself by other URLs: the MCP server as the
		/// resource, and the authorization server as that one.
	{
		host.set([&resource, &authorizationServer](Settings& settings)
		{
			settings.resource = resource;
			settings.authorizationServer = authorizationServer;
			settings.issuerOfMetadata = authorizationServer;
			settings.authorizationEndpoint = authorizationServer + "/authorize";
			settings.tokenEndpoint = authorizationServer + "/token";
			settings.registrationEndpoint = authorizationServer + "/register";
		});
	}


	// The time that a session has for a step of its own; the requests have
	// less.
	const Poco::Timespan OWN_TIME(3, 0);


	class SlowSession: public Poco::Net::HTTPClientSession
		/// A session that takes time for more than the exchange with the
		/// host, or in another way.
	{
	public:
		enum class Step
		{
			NONE,   /// It is like any other.
			LOOKUP, /// It finds the host when the time of the request is over.
			TUNNEL, /// It has another socket when it is connected, as in a tunnel through a proxy.
			ANSWER, /// Its socket waits for the answer for less time than the request has.
			END     /// It waits for the host when it ends, as over TLS.
		};

		SlowSession() = delete;
		SlowSession(const Poco::URI& uri, Step step, std::string* pSent = nullptr);
			/// Creates a session that adds what it sends to a text, if any.
		~SlowSession() override;

		SlowSession(const SlowSession&) = delete;
		SlowSession(SlowSession&&) = delete;
		SlowSession& operator = (const SlowSession&) = delete;
		SlowSession& operator = (SlowSession&&) = delete;

	protected:
		void connect(const Poco::Net::SocketAddress& address) override;
		[[nodiscard]] int get() override;
		int write(const char* buffer, std::streamsize length) override;

	private:
		const Step _step;
		std::string* const _pSent;
	};


	SlowSession::SlowSession(const Poco::URI& uri, Step step, std::string* pSent):
		Poco::Net::HTTPClientSession(uri.getHost(), uri.getPort()),
		_step(step),
		_pSent(pSent)
	{
	}


	SlowSession::~SlowSession()
	{
		try
		{
			// For as long as the connection stands, or a time of its own.
			if (_step == Step::END) socket().poll(OWN_TIME, Poco::Net::Socket::SELECT_READ);
		}
		catch (const Poco::IOException&)
		{
			// On Windows an abort ends the wait with an exception.
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	void SlowSession::connect(const Poco::Net::SocketAddress& address)
	{
		if (_step == Step::LOOKUP) Poco::Thread::sleep(static_cast<long>(2*getTimeout().totalMilliseconds()));
		Poco::Net::HTTPClientSession::connect(address);
		if (_step == Step::TUNNEL)
		{
			Poco::Net::StreamSocket tunnel(address);
			tunnel.setReceiveTimeout(getTimeout());
			attachSocket(tunnel);
		}
	}


	int SlowSession::get()
	{
		if (_step == Step::ANSWER) socket().setReceiveTimeout(getTimeout().totalMicroseconds()/2);
		return Poco::Net::HTTPClientSession::get();
	}


	int SlowSession::write(const char* buffer, std::streamsize length)
	{
		if (_pSent != nullptr) _pSent->append(buffer, static_cast<std::size_t>(length));
		return Poco::Net::HTTPClientSession::write(buffer, length);
	}


#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	class PatientSession: public Poco::Net::HTTPSClientSession
		/// A session that gives the TLS handshake a time of its own.
	{
	public:
		PatientSession() = delete;
		explicit PatientSession(const Poco::URI& uri);

	protected:
		void connect(const Poco::Net::SocketAddress& address) override;
	};


	PatientSession::PatientSession(const Poco::URI& uri):
		Poco::Net::HTTPSClientSession(uri.getHost(), uri.getPort(), new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, "", Poco::Net::Context::VERIFY_NONE))
	{
	}


	void PatientSession::connect(const Poco::Net::SocketAddress& address)
	{
		setTimeout(OWN_TIME);
		Poco::Net::HTTPSClientSession::connect(address);
	}
#endif
}


OAuthTest::OAuthTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


OAuthTest::~OAuthTest() = default;


void OAuthTest::testAuthorizationCodeFlow()
{
	AuthorizationHost host;
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth());

	// The server asks for a token: the client finds the authorization
	// server, registers, takes the user there and trades the code for a
	// token, with which the request goes out again.
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	assertEqual(std::string("hi"), echo(client, "hi"));

	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(1, host.registrations);
	const Object::Ptr pRegistration = parse(host.registrationRequests.back());
	assertEqual(REDIRECT, pRegistration->getArray("redirect_uris")->getElement<std::string>(0));
	assertEqual(std::string("native"), pRegistration->getValue<std::string>("application_type"));
	assertEqual(std::string("POCO MCP Client"), pRegistration->getValue<std::string>("client_name"));

	// One authorization, for both requests.
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	Fields& request = host.authorizations[0];
	assertEqual(std::string("code"), request["response_type"]);
	assertEqual(std::string("dynamic-1"), request["client_id"]);
	assertEqual(REDIRECT, request["redirect_uri"]);
	assertEqual(std::string("S256"), request["code_challenge_method"]);
	assertEqual(static_cast<std::size_t>(43), request["code_challenge"].size());
	assertTrue(request["state"].size() >= 16);
	assertEqual(host.endpoint(), request["resource"]);
	assertEqual(std::string("read"), request["scope"]);

	// The token request proves the code is the client's own, names the
	// resource again, and names a client without a secret by its id.
	assertEqual(static_cast<std::size_t>(1), host.tokenRequests.size());
	Fields& grant = host.tokenRequests[0];
	assertEqual(std::string("authorization_code"), grant["grant_type"]);
	assertEqual(std::string("code-1"), grant["code"]);
	assertEqual(request["code_challenge"], challengeOf(grant["code_verifier"]));
	assertEqual(REDIRECT, grant["redirect_uri"]);
	assertEqual(host.endpoint(), grant["resource"]);
	assertEqual(std::string("dynamic-1"), grant["client_id"]);
	assertEqual(std::string(""), grant["authorization"]);

	// The first request went without a token, the others with it.
	assertEqual(static_cast<std::size_t>(3), host.bearers.size());
	assertEqual(std::string(""), host.bearers[0]);
	assertEqual(std::string("token-1"), host.bearers[1]);
	assertEqual(std::string("token-1"), host.bearers[2]);
}


void OAuthTest::testResourceMetadataDiscovery()
{
	// A server that names no metadata URL has its metadata at the well-known
	// URL for the path of its endpoint, or else at that of its host.
	AuthorizationHost host;
	host.set([&](Settings& settings) { settings.namesMetadata = false; });
	{
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth());
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(std::string("/.well-known/oauth-protected-resource/mcp"), host.fetched[0]);
	}

	AuthorizationHost atRoot;
	atRoot.set([&](Settings& settings) { settings.namesMetadata = false; });
	atRoot.set([&](Settings& settings) { settings.resourceMetadataPaths = {"/.well-known/oauth-protected-resource"}; });
	{
		HTTPClient client{Poco::URI(atRoot.endpoint())};
		client.setOAuthClient(atRoot.oauth());
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(atRoot.mutex);
		assertEqual(std::string("/.well-known/oauth-protected-resource/mcp"), atRoot.fetched[0]);
		assertEqual(std::string("/.well-known/oauth-protected-resource"), atRoot.fetched[1]);
	}

	// The URL the server names comes before the well-known ones.
	AuthorizationHost named;
	named.set([&](Settings& settings) { settings.resourceMetadataPaths = {"/metadata/of/the/resource"}; });
	{
		HTTPClient client{Poco::URI(named.endpoint())};
		client.setOAuthClient(named.oauth());
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(named.mutex);
		assertEqual(std::string("/metadata/of/the/resource"), named.fetched[0]);
	}

	// A resource the endpoint lies under is the endpoint's as well, and is
	// the resource the token is asked for.
	AuthorizationHost under;
	under.set([&](Settings& settings) { settings.resource = under.base(); });
	{
		HTTPClient client{Poco::URI(under.endpoint())};
		client.setOAuthClient(under.oauth());
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(under.mutex);
		assertEqual(under.base(), under.authorizations[0]["resource"]);
		assertEqual(under.base(), under.tokenRequests[0]["resource"]);
	}

	// No metadata, no authorization.
	AuthorizationHost none;
	none.set([&](Settings& settings) { settings.resourceMetadataPaths = {"/elsewhere"}; });
	none.set([&](Settings& settings) { settings.namesMetadata = false; });
	assertTrue(refused(none));
}


void OAuthTest::testServerMetadataDiscovery()
{
	// OAuth 2.0 metadata comes first, then OpenID Connect Discovery; for an
	// issuer with a path, with the path behind the well-known part, and then
	// the well-known part behind the path.
	AuthorizationHost host;
	host.set([&](Settings& settings) { settings.issuerPath = "/tenant"; });
	host.set([&](Settings& settings) { settings.metadataPaths = {"/tenant/.well-known/openid-configuration"}; });
	{
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth());
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(4), host.fetched.size());
		assertEqual(std::string("/.well-known/oauth-authorization-server/tenant"), host.fetched[1]);
		assertEqual(std::string("/.well-known/openid-configuration/tenant"), host.fetched[2]);
		assertEqual(std::string("/tenant/.well-known/openid-configuration"), host.fetched[3]);
	}

	AuthorizationHost openID;
	openID.set([&](Settings& settings) { settings.metadataPaths = {"/.well-known/openid-configuration"}; });
	{
		HTTPClient client{Poco::URI(openID.endpoint())};
		client.setOAuthClient(openID.oauth());
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(openID.mutex);
		assertEqual(static_cast<std::size_t>(3), openID.fetched.size());
		assertEqual(std::string("/.well-known/oauth-authorization-server"), openID.fetched[1]);
		assertEqual(std::string("/.well-known/openid-configuration"), openID.fetched[2]);
	}

	AuthorizationHost none;
	none.set([&](Settings& settings) { settings.metadataPaths = {"/elsewhere"}; });
	assertTrue(refused(none));
}


void OAuthTest::testIssuerEndingInSlash()
{
	// The slashes at the end of an issuer are left out of the URLs of its
	// metadata, but not of its name.
	const std::string endings[] = {"/", "//"};
	for (const std::string& slashes: endings)
	{
		AuthorizationHost host;
		host.set([&slashes](Settings& settings)
		{
			settings.issuerPath = "/tenant" + slashes;
			settings.metadataPaths = {"/tenant/.well-known/openid-configuration"};
		});
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		assertEqual(host.base() + "/tenant" + slashes, pOAuth->tokens().issuer);
		{
			Poco::FastMutex::ScopedLock lock(host.mutex);
			assertEqual(static_cast<std::size_t>(4), host.fetched.size());
			assertEqual(std::string("/.well-known/oauth-authorization-server/tenant"), host.fetched[1]);
			assertEqual(std::string("/.well-known/openid-configuration/tenant"), host.fetched[2]);
			assertEqual(std::string("/tenant/.well-known/openid-configuration"), host.fetched[3]);
		}

		// Metadata of the issuer without the slash is that of another one.
		host.set([&host](Settings& settings) { settings.issuerOfMetadata = host.base() + "/tenant"; });
		assertTrue(refused(host));
	}

	AuthorizationHost root;
	root.set([](Settings& settings) { settings.issuerPath = "/"; });
	assertFalse(refused(root));
}


void OAuthTest::testEscapesInMetadataURLs()
{
	// The path of the endpoint, and that of the issuer, go into the
	// well-known URLs as they are written.
	const std::string paths[] = {"/a%2Fb/mcp", "/a%3Ab", "/a%25b", "/a%2541", "/a%20b"};
	for (const std::string& path: paths)
	{
		AuthorizationHost host;
		const std::string endpoint = host.base() + path;
		host.set([&endpoint, &path](Settings& settings)
		{
			settings.resource = endpoint;
			settings.resourceMetadataPaths = {"/.well-known/oauth-protected-resource" + path};
			settings.issuerPath = path;
			settings.metadataPaths = {path + "/.well-known/openid-configuration"};
		});
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		OAuthClient oauth(Poco::URI(endpoint), params, host.handler());
		oauth.authorize(401, "Bearer scope=\"read\"");
		assertEqual(std::string("token-1"), oauth.accessToken());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(4), host.fetched.size());
		assertEqual("/.well-known/oauth-protected-resource" + path, host.fetched[0]);
		assertEqual("/.well-known/oauth-authorization-server" + path, host.fetched[1]);
		assertEqual("/.well-known/openid-configuration" + path, host.fetched[2]);
		assertEqual(path + "/.well-known/openid-configuration", host.fetched[3]);
	}
}


void OAuthTest::testQueryInMetadataURLs()
{
	// The query of the endpoint goes into its well-known URL (RFC 9728,
	// section 3.1). A server that has no metadata there is asked without the
	// query, and then without the path.
	const std::string wellKnown("/.well-known/oauth-protected-resource");
	struct Case
	{
		std::string endpoint;
		std::vector<std::string> fetched;
	};
	const Case cases[] = {
		{"/mcp?tenant=a%2Fb", {wellKnown + "/mcp?tenant=a%2Fb"}},
		{"/mcp?tenant=1", {wellKnown + "/mcp?tenant=1", wellKnown + "/mcp"}},
		{"/mcp?tenant=1", {wellKnown + "/mcp?tenant=1", wellKnown + "/mcp", wellKnown}},
		{"/?tenant=1", {wellKnown + "?tenant=1"}},
		{"?tenant=1", {wellKnown + "?tenant=1", wellKnown}},
		{"", {wellKnown}}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		const std::string endpoint = host.base() + testCase.endpoint;
		host.set([&testCase, &endpoint](Settings& settings)
		{
			settings.resource = endpoint;
			settings.resourceMetadataPaths = {testCase.fetched.back()};
			for (const std::string& path: testCase.fetched) settings.metadataStatus[path] = 404;
			settings.metadataStatus.erase(testCase.fetched.back());
		});
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		OAuthClient oauth(Poco::URI(endpoint), params, host.handler());
		oauth.authorize(401, "Bearer scope=\"read\"");
		assertEqual(std::string("token-1"), oauth.accessToken());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(testCase.fetched.size() + 1, host.fetched.size());
		assertTrue(std::equal(testCase.fetched.begin(), testCase.fetched.end(), host.fetched.begin()));
		assertEqual(endpoint, host.authorizations[0]["resource"]);
	}
}


void OAuthTest::testResourceCoversEndpoint()
{
	// The resource of the metadata is the endpoint, or one it lies under by
	// whole segments of its path. "%2F" is part of a segment, other escapes
	// say what the character says. A query is part of the name: the endpoint
	// has every parameter of it, and may have more.
	struct Case
	{
		std::string endpoint;
		std::string resource;
		bool taken;
	};
	const Case cases[] = {
		{"/a/b", "/a", true},
		{"/a/b", "/a/", true},
		{"/a", "/a/", true},
		{"", "/", true},
		{"/a%2Fb/c", "/a%2fb", true},
		{"/~a%3Ab", "/%7Ea:b", true},
		{"/a?tenant=1", "/a", true},
		{"/a/b?tenant=1", "/a?tenant=1", true},
		{"/a?key=secret&tenant=1", "/a?tenant=1", true},
		{"/a?team=O'Brien", "/a?team=O%27Brien", true},
		{"/a?team=%zz", "/a?team=%zz", true},
		{"/a?key=50%off", "/a", true},
		{"/a?key=50%off", "/a?key=50%25off", true},
		{"/a?key=50%off&tenant=1", "/a?tenant=1", true},
		{"/ab", "/a", false},
		{"/a", "/a/b", false},
		{"/a%2Fb", "/a", false},
		{"/a/b/c", "/a%2Fb", false},
		{"/a", "/a?tenant=1", false},
		{"/a?tenant=1", "/a?tenant=2", false},
		{"/a?tenant=1", "/a?tenant=1&team=2", false},
		{"/a?tenant=1", "/a?tenant=%zz", false}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&host, &testCase](Settings& settings) { settings.resource = host.base() + testCase.resource; });
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		OAuthClient oauth(Poco::URI(host.base() + testCase.endpoint), params, host.handler());
		bool taken = true;
		try
		{
			oauth.authorize(401, "Bearer resource_metadata=\"" + host.base() + "/.well-known/oauth-protected-resource/mcp\"");
		}
		catch (const OAuthException&)
		{
			taken = false;
		}
		if (taken != testCase.taken) fail("the endpoint " + testCase.endpoint + " and the resource " + testCase.resource);
	}
}


void OAuthTest::testMetadataUnavailable()
{
	// The URL that gave the metadata is out of order for a while: the metadata
	// at the next one may be for another resource, for which the refresh token
	// is not good.
	const std::string wellKnown("/.well-known/oauth-protected-resource/mcp");
	const std::string challenge("Bearer scope=\"read\"");
	for (const int status: {408, 429, 500, 502, 503, 504})
	{
		AuthorizationHost host;
		host.set([&wellKnown](Settings& settings)
		{
			settings.refreshTokens = true;
			settings.resourceMetadataPaths = {wellKnown};
		});
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		OAuthClient oauth(Poco::URI(host.endpoint() + "?tenant=1"), params, host.handler());
		oauth.authorize(401, challenge);
		host.set([&wellKnown, status](Settings& settings) { settings.metadataStatus[wellKnown + "?tenant=1"] = status; });
		std::string failure;
		try
		{
			oauth.authorize(401, challenge, "token-1");
		}
		catch (const OAuthException& exc)
		{
			failure = exc.displayText();
		}
		assertTrue(failure.find("HTTP " + std::to_string(status)) != std::string::npos);
		assertEqual(std::string("refresh-1"), oauth.tokens().refreshToken);
		{
			Poco::FastMutex::ScopedLock lock(host.mutex);
			assertEqual(static_cast<std::size_t>(1), host.tokenRequests.size());
		}
		host.set([](Settings& settings) { settings.metadataStatus.clear(); });
		oauth.authorize(401, challenge, "token-1");
		assertEqual(std::string("token-2"), oauth.accessToken());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}
}


void OAuthTest::testMetadataBehindGateway()
{
	// A gateway may answer 503 for every URL it does not know: the client goes
	// on to the URL that has the metadata, for a sign-in and for a refresh.
	const std::string wellKnown("/.well-known/oauth-protected-resource");
	const std::string challenge("Bearer scope=\"read\"");
	AuthorizationHost host;
	host.set([&wellKnown](Settings& settings)
	{
		settings.refreshTokens = true;
		settings.resourceMetadataPaths = {wellKnown};
		settings.metadataStatus[wellKnown + "/mcp"] = 503;
	});
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	OAuthClient oauth(Poco::URI(host.endpoint()), params, host.handler());
	oauth.authorize(401, challenge);
	assertEqual(std::string("token-1"), oauth.accessToken());
	oauth.authorize(401, challenge, "token-1");
	assertEqual(std::string("token-2"), oauth.accessToken());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}

	// The gateway comes to know the other URL, and later knows it no more: a
	// client without a refresh token has none to lose.
	host.set([&wellKnown](Settings& settings)
	{
		settings.refreshTokens = false;
		settings.resourceMetadataPaths = {wellKnown, wellKnown + "/mcp"};
		settings.metadataStatus.clear();
	});
	oauth.forget();
	oauth.authorize(401, challenge);
	assertEqual(std::string("token-3"), oauth.accessToken());
	host.set([&wellKnown](Settings& settings) { settings.metadataStatus[wellKnown + "/mcp"] = 503; });
	oauth.authorize(401, challenge, "token-3");
	assertEqual(std::string("token-4"), oauth.accessToken());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(3), host.authorizations.size());
}


void OAuthTest::testMetadataRefused()
{
	// Metadata for another resource would get the client a token that is
	// good elsewhere.
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.resource = "http://127.0.0.1:1/mcp"; });
		assertTrue(refused(host));
		host.set([&](Settings& settings) { settings.resource = host.base() + "/mc"; });
		assertTrue(refused(host));
		host.set([&](Settings& settings) { settings.resource = host.base() + "/mcp/deeper"; });
		assertTrue(refused(host));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertTrue(host.authorizations.empty());
	}
	// Metadata that names another issuer than the one asked for.
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.issuerOfMetadata = host.base() + "/other"; });
		assertTrue(refused(host));
		host.set([&](Settings& settings) { settings.issuerOfMetadata = host.base() + "/"; });
		assertTrue(refused(host));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertTrue(host.authorizations.empty());
		assertEqual(0, host.registrations);
	}
	// An authorization server without PKCE.
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.challengeMethods.clear(); });
		assertTrue(refused(host));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertTrue(host.authorizations.empty());
	}
	// An authorization server that is reached in the clear, on another host.
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.authorizationServer = "http://auth.example.com"; });
		assertTrue(refused(host));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.fetched.size());
	}
	// A 403 without insufficient_scope is passed on as without an OAuth client.
	{
		AuthorizationHost host;
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth());
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		host.set([&](Settings& settings) { settings.forbidden = true; });
		try
		{
			static_cast<void>(client.listTools());
			fail("a request that is forbidden must throw");
		}
		catch (const Poco::Net::HTTPException& exc)
		{
			assertTrue(exc.displayText().find("403") != std::string::npos);
		}
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}
}


void OAuthTest::testChallenges()
{
	struct Case
	{
		std::string challenge;
		std::string metadataPath;
			/// Where the client must look for the metadata of the resource.
		std::string scope;
			/// The scope the client must ask for.
	};
	const std::string named("/named");
	const std::string wellKnown("/.well-known/oauth-protected-resource/mcp");
	const Case cases[] = {
		// Quoted and bare values, in any order and case, with or without
		// spaces around the commas.
		{"Bearer resource_metadata=\"%BASE%/named\", scope=\"a b\"", named, "a b"},
		{"Bearer scope=a,resource_metadata=\"%BASE%/named\"", named, "a"},
		{"bearer   SCOPE=\"a\" ,  Resource_Metadata=\"%BASE%/named\"", named, "a"},
		// A URL without a path is requested with a slash.
		{"Bearer resource_metadata=\"%BASE%?named\", scope=\"a\"", "/?named", "a"},
		{"BEARER realm=\"x, y\", scope=\"a\", error=\"invalid_token\"", wellKnown, "a"},
		// A quoted value with an escaped quote in it.
		{"Bearer realm=\"say \\\"hi\\\"\", scope=\"a\"", wellKnown, "a"},
		// Another challenge before the one for bearer tokens, and one
		// behind it, whose parameters are not the bearer's.
		{"Basic realm=\"x\", Bearer scope=\"a\"", wellKnown, "a"},
		{"Bearer scope=\"a\", Digest realm=\"y\", resource_metadata=\"%BASE%/named\"", wellKnown, "a"},
		// The word in the value of another challenge is no challenge.
		{"Basic realm=\"bearer area\", scope=\"a\"", wellKnown, "listed"},
		{"Basic realm=\"x, Bearer scope=a\"", wellKnown, "listed"},
		// The first value of a name and the first Bearer challenge count.
		{"Bearer scope=\"a\", scope=\"b\"", wellKnown, "a"},
		{"Bearer scope=\"a\", Bearer scope=\"b\", resource_metadata=\"%BASE%/named\"", wellKnown, "a"},
		// Nothing the client can read: the well-known metadata, and the
		// scopes of the resource.
		{"Bearer", wellKnown, "listed"},
		{"Bearer ,,, =, ==\"", wellKnown, "listed"},
		{"Bearer scope=\"", wellKnown, "listed"},
		{"Bearer scope", wellKnown, "listed"},
		{"Basic realm=\"x\"", wellKnown, "listed"},
		{"scope=\"a\"", wellKnown, "listed"},
		{std::string("Bearer ") + std::string(5000, ','), wellKnown, "listed"},
		{std::string("Bearer x=\"") + std::string(5000, '\\'), wellKnown, "listed"}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&testCase, &named, &wellKnown](Settings& settings)
		{
			settings.challenge = testCase.challenge;
			settings.resourceMetadataPaths = {wellKnown, named, testCase.metadataPath};
			settings.scopesSupported = "[\"listed\"]";
		});
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth());
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());

		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(testCase.metadataPath, host.fetched[0]);
		assertEqual(testCase.scope, host.authorizations[0]["scope"]);
	}

	// A challenge for bearer tokens in a header of its own, behind another.
	{
		AuthorizationHost host;
		host.set([&named, &wellKnown](Settings& settings)
		{
			settings.firstChallenge = "Basic realm=\"x\"";
			settings.challenge = "Bearer resource_metadata=\"%BASE%/named\", scope=\"second\"";
			settings.resourceMetadataPaths = {wellKnown, named};
		});
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth());
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(named, host.fetched[0]);
		assertEqual(std::string("second"), host.authorizations[0]["scope"]);
	}

	// A metadata URL the client must not go to.
	const std::string insecure[] = {
		"Bearer resource_metadata=\"http://metadata.example.com/resource\"",
		"Bearer resource_metadata=\"ftp://127.0.0.1/resource\"",
		"Bearer resource_metadata=\"not a url %\"",
		"Bearer resource_metadata=\"/relative\""
	};
	for (const std::string& challenge: insecure)
	{
		AuthorizationHost host;
		host.set([&challenge](Settings& settings) { settings.challenge = challenge; });
		assertTrue(refused(host));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertTrue(host.fetched.empty());
	}
}


void OAuthTest::testRegistration()
{
	// A client the application registered with the authorization server
	// comes first.
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.clientMetadataDocuments = true; });
		host.addClient("known");
		OAuthClient::Params params;
		params.clientMetadataURL = METADATA_URL;
		params.registrations.push_back(OAuthClient::Registration{"https://other.example.com", "other", "other-secret", ""});
		params.registrations.push_back(OAuthClient::Registration{host.issuer(), "known", "", ""});
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth(params));
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(0, host.registrations);
		assertEqual(std::string("known"), host.authorizations[0]["client_id"]);
		assertEqual(std::string("known"), host.tokenRequests[0]["client_id"]);
	}
	// Then the client id metadata document, where the server takes those.
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.clientMetadataDocuments = true; });
		OAuthClient::Params params;
		params.clientMetadataURL = METADATA_URL;
		params.registrations.push_back(OAuthClient::Registration{"https://other.example.com", "other", "other-secret", ""});
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth(params));
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(0, host.registrations);
		assertEqual(METADATA_URL, host.authorizations[0]["client_id"]);
		assertEqual(METADATA_URL, host.tokenRequests[0]["client_id"]);
		assertEqual(std::string(""), host.tokenRequests[0]["authorization"]);
	}
	// Then dynamic registration, once for the server.
	{
		AuthorizationHost host;
		OAuthClient::Params params;
		params.clientMetadataURL = METADATA_URL;
		params.clientName = "Test Client";
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth(params));
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		host.revoke("token-1");
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(1, host.registrations);
		assertEqual(std::string("Test Client"), parse(host.registrationRequests.back())->getValue<std::string>("client_name"));
		assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
		assertEqual(std::string("dynamic-1"), host.authorizations[1]["client_id"]);
	}
	// A client the server does not know, and that may not or cannot register.
	{
		AuthorizationHost host;
		OAuthClient::Params params;
		params.dynamicRegistration = false;
		assertTrue(refused(host, params));
		host.set([&](Settings& settings) { settings.registration = false; });
		assertTrue(refused(host));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(0, host.registrations);
		assertTrue(host.authorizations.empty());
	}
}


void OAuthTest::testApplicationType()
{
	// The redirect URI tells what the client registers as.
	struct Case
	{
		std::string redirectURI;
		std::string applicationType;
	};
	const Case cases[] = {
		{REDIRECT, "native"},
		{"http://localhost:9/callback", "native"},
		{"http://[::1]:9/callback", "native"},
		{"https://app.example.com/callback", "web"},
		{"HTTPS://app.example.com/callback", "web"},
		{"https://localhost:9/callback", "web"}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		OAuthClient::Params params;
		params.redirectURI = testCase.redirectURI;
		assertFalse(refused(host, params));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(testCase.applicationType, parse(host.registrationRequests.back())->getValue<std::string>("application_type"));
	}
}


void OAuthTest::testRegisteredScopes()
{
	// A client registers the scopes it asks for, since a server may hold it
	// to them.
	AuthorizationHost host;
	host.set([](Settings& settings)
	{
		settings.registeredScopesOnly = true;
		settings.challengeScope = "read list";
		settings.serverScopes = "[\"offline_access\"]";
	});
	assertFalse(refused(host));
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.registrationRequests.size());
		assertEqual(std::string("read list offline_access"), parse(host.registrationRequests[0])->getValue<std::string>("scope"));
		assertEqual(std::string("read list offline_access"), host.authorizations[0]["scope"]);
	}

	// It may ask for the other scopes the resource lists later on.
	AuthorizationHost stepping;
	stepping.set([](Settings& settings)
	{
		settings.registeredScopesOnly = true;
		settings.scopesSupported = "[\"write\",\"read\"]";
	});
	const std::shared_ptr<OAuthClient> pOAuth = stepping.oauth();
	pOAuth->authorize(401, "Bearer scope=\"read\"");
	pOAuth->authorize(403, "Bearer error=\"insufficient_scope\", scope=\"write\"", pOAuth->accessToken());
	assertEqual(std::string("read write"), pOAuth->tokens().scope);
	{
		Poco::FastMutex::ScopedLock lock(stepping.mutex);
		assertEqual(static_cast<std::size_t>(1), stepping.registrationRequests.size());
		assertEqual(std::string("read write"), parse(stepping.registrationRequests[0])->getValue<std::string>("scope"));
		assertEqual(std::string("read"), stepping.authorizations[0]["scope"]);
	}

	// A client that asks for no scope registers none.
	AuthorizationHost without;
	without.set([](Settings& settings) { settings.challengeScope.clear(); });
	assertFalse(refused(without));
	Poco::FastMutex::ScopedLock lock(without.mutex);
	assertFalse(parse(without.registrationRequests[0])->has("scope"));
}


void OAuthTest::testScopeNotRegistered()
{
	// The server grants a client only the scopes it named, and a request
	// needs one the resource does not list: the client registers itself
	// again.
	const std::string wider("Bearer error=\"insufficient_scope\", scope=\"write\"");
	AuthorizationHost host;
	host.set([](Settings& settings)
	{
		settings.registeredScopesOnly = true;
		settings.refreshTokens = true;
		settings.scopesSupported = "[\"read\"]";
	});
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	pOAuth->authorize(401, "Bearer");
	const OAuthClient::Registration first = pOAuth->registeredClient();
	const OAuthClient::Tokens firstTokens = pOAuth->tokens();
	assertEqual(std::string("read"), first.scope);
	pOAuth->authorize(403, wider, pOAuth->accessToken());
	assertEqual(std::string("read write"), pOAuth->tokens().scope);
	assertEqual(std::string("dynamic-2"), pOAuth->registeredClient().clientId);
	assertEqual(std::string("read write"), pOAuth->registeredClient().scope);
	// The new refresh token is good for the new client id.
	expire(*pOAuth);
	pOAuth->renew();
	assertEqual(std::string("token-3"), pOAuth->accessToken());

	// So does one that was given the client id of an earlier run. Without
	// the scopes it does not know what the client named.
	const std::shared_ptr<OAuthClient> pLater = host.oauth();
	pLater->setRegisteredClient(first);
	pLater->setTokens(firstTokens);
	pLater->authorize(403, wider, pLater->accessToken());
	assertEqual(std::string("dynamic-3"), pLater->registeredClient().clientId);
	OAuthClient::Registration unnamed = first;
	unnamed.scope.clear();
	pLater->setRegisteredClient(unnamed);
	try
	{
		pLater->authorize(403, wider, pLater->accessToken());
		fail("the server does not grant the scope to that client");
	}
	catch (const OAuthException&)
	{
	}
	assertEqual(3, host.registrations);

	// Where the server does not register the client again, it may still grant
	// the scope to the one it knows.
	AuthorizationHost lenient;
	lenient.set([](Settings& settings) { settings.refreshTokens = true; });
	const std::shared_ptr<OAuthClient> pKnown = lenient.oauth();
	pKnown->authorize(401, "Bearer scope=\"read\"");
	lenient.set([](Settings& settings) { settings.registrationStatus = 403; });
	pKnown->authorize(403, wider, pKnown->accessToken());
	assertEqual(std::string("read write"), pKnown->tokens().scope);
	assertEqual(std::string("dynamic-1"), pKnown->registeredClient().clientId);
}


void OAuthTest::testWidenedClientUnknown()
{
	// The authorization server forgets the client id it gave the client for
	// a wider scope, before the user goes there or before it issues the
	// tokens: the client registers itself once more, although it has a
	// refresh token for the client id it had before.
	const std::string wider("Bearer error=\"insufficient_scope\", scope=\"write\"");
	for (const bool beforeTokens: {false, true})
	{
		AuthorizationHost host;
		host.set([](Settings& settings) { settings.refreshTokens = true; });
		bool forgets = false;
		host.onToken = [&host, &forgets]() { if (forgets) host.forgetClient("dynamic-2"); };
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		OAuthClient oauth(Poco::URI(host.endpoint()), params, [&host, &forgets, beforeTokens](const std::string& url)
		{
			if (forgets && !beforeTokens) host.forgetClient("dynamic-2");
			return host.authorize(url);
		});
		oauth.authorize(401, "Bearer scope=\"read\"");
		forgets = true;
		try
		{
			oauth.authorize(403, wider, oauth.accessToken());
			fail("the server does not know the client id");
		}
		catch (const Poco::Exception&)
		{
		}
		assertEqual(std::string("dynamic-1"), oauth.registeredClient().clientId);
		oauth.authorize(403, wider, oauth.accessToken());
		assertEqual(std::string("read write"), oauth.tokens().scope);
		assertEqual(std::string("dynamic-3"), oauth.registeredClient().clientId);
	}
}


void OAuthTest::testWidenedClientOfNoUse()
{
	// The user declines a wider scope. The client id the client got for it is
	// of no use for a scope it was not registered with either, nor with
	// another authorization server.
	const std::string write("Bearer error=\"insufficient_scope\", scope=\"write\"");
	const std::string admin("Bearer error=\"insufficient_scope\", scope=\"admin\"");
	for (const bool moves: {false, true})
	{
		AuthorizationHost host;
		host.set([](Settings& settings)
		{
			settings.refreshTokens = true;
			settings.scopesSupported = "[\"read\"]";
		});
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		host.set([](Settings& settings) { settings.redirectError = "access_denied"; });
		try
		{
			pOAuth->authorize(403, write, pOAuth->accessToken());
			fail("the user declines");
		}
		catch (const OAuthException&)
		{
		}
		assertEqual(2, host.registrations);
		host.set([moves](Settings& settings)
		{
			settings.redirectError.clear();
			if (!moves) return;
			settings.issuerPath = "/moved";
			settings.metadataPaths = {"/.well-known/oauth-authorization-server/moved"};
		});
		pOAuth->authorize(403, moves ? write : admin, pOAuth->accessToken());
		assertEqual(3, host.registrations);
		assertEqual(std::string("dynamic-3"), pOAuth->registeredClient().clientId);
	}
}


void OAuthTest::testRedirectURINotRegistered()
{
	// The application listens on another port in a later run, and the server
	// takes only the redirect URI that the client registered.
	const std::string wider("Bearer error=\"insufficient_scope\", scope=\"write\"");
	AuthorizationHost host;
	host.set([](Settings& settings)
	{
		settings.refreshTokens = true;
		settings.scopesSupported = "[\"read\",\"write\"]";
	});
	const std::shared_ptr<OAuthClient> pFirst = host.oauth();
	pFirst->authorize(401, "Bearer scope=\"read\"");
	const OAuthClient::Registration first = pFirst->registeredClient();
	assertEqual(REDIRECT, first.redirectURI);
	OAuthClient::Params params;
	params.redirectURI = "http://127.0.0.1:10/callback";

	// A refresh names no redirect URI, whether the server refuses the token
	// or it has expired.
	const std::shared_ptr<OAuthClient> pLater = laterClient(host, *pFirst, params);
	pLater->authorize(401, "Bearer scope=\"read\"", pLater->accessToken());
	assertEqual(std::string("token-2"), pLater->accessToken());
	expire(*pLater);
	pLater->renew();
	assertEqual(std::string("token-3"), pLater->accessToken());
	assertEqual(1, host.registrations);

	// For a sign-in the client registers itself again. The refresh token is
	// good for the old client id only, which stays until the user accepts.
	host.set([](Settings& settings) { settings.redirectError = "access_denied"; });
	try
	{
		pLater->authorize(403, wider, pLater->accessToken());
		fail("the user declines");
	}
	catch (const OAuthException&)
	{
	}
	assertEqual(first.clientId, pLater->registeredClient().clientId);
	host.set([](Settings& settings) { settings.redirectError.clear(); });
	pLater->authorize(403, wider, pLater->accessToken());
	assertEqual(std::string("dynamic-2"), pLater->registeredClient().clientId);
	assertEqual(params.redirectURI, pLater->registeredClient().redirectURI);
}


void OAuthTest::testRedirectURINotKept()
{
	// The application gives the client id back without the redirect URI, and
	// listens on another port: the client registers itself again after the
	// browser did not come back.
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pFirst = host.oauth();
	pFirst->authorize(401, "Bearer scope=\"read\"");
	OAuthClient::Registration kept = pFirst->registeredClient();
	kept.redirectURI.clear();
	OAuthClient::Params params;
	params.redirectURI = "http://127.0.0.1:10/callback";
	const std::shared_ptr<OAuthClient> pLater = host.oauth(params);
	pLater->setRegisteredClient(kept);
	try
	{
		pLater->authorize(401, "Bearer scope=\"read\"");
		fail("the server does not take the redirect URI");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	assertEqual(1, host.registrations);
	pLater->authorize(401, "Bearer scope=\"read\"");
	assertEqual(std::string("dynamic-2"), pLater->registeredClient().clientId);
}


void OAuthTest::testRedirectURIOfAnyPort()
{
	// A server that does not register the client for another port may take
	// its client id with any (RFC 8252, section 7.3).
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.anyPort = true; });
	const std::shared_ptr<OAuthClient> pFirst = host.oauth();
	pFirst->authorize(401, "Bearer scope=\"read\"");
	host.set([](Settings& settings) { settings.registrationStatus = 403; });
	OAuthClient::Params params;
	params.redirectURI = "http://127.0.0.1:10/callback";
	const std::shared_ptr<OAuthClient> pLater = host.oauth(params);
	pLater->setRegisteredClient(pFirst->registeredClient());
	pLater->authorize(401, "Bearer scope=\"read\"");
	assertEqual(std::string("token-2"), pLater->accessToken());
	assertEqual(std::string("dynamic-1"), pLater->registeredClient().clientId);
}


void OAuthTest::testRefreshOfScopeNotRegistered()
{
	// The server refuses an expired token and names a scope the client did
	// not register: the refresh token is good for the client id it has.
	AuthorizationHost host;
	host.set([](Settings& settings)
	{
		settings.refreshTokens = true;
		settings.scopesSupported = "[\"read\"]";
	});
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	pOAuth->authorize(401, "Bearer scope=\"read\"");
	pOAuth->authorize(401, "Bearer error=\"invalid_token\", scope=\"write\"", pOAuth->accessToken());
	assertEqual(1, host.registrations);
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	assertEqual(std::string("dynamic-1"), host.tokenRequests.back()["client_id"]);
}


void OAuthTest::testWidenedClientDropped()
{
	// The user declines a wider scope. What the application then does with
	// the client id also counts for the one the client got for that scope.
	const std::string wider("Bearer error=\"insufficient_scope\", scope=\"write\"");
	for (const bool forgets: {true, false})
	{
		AuthorizationHost host;
		host.set([](Settings& settings) { settings.refreshTokens = true; });
		host.addClient("kept");
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		host.set([](Settings& settings) { settings.redirectError = "access_denied"; });
		try
		{
			pOAuth->authorize(403, wider, pOAuth->accessToken());
			fail("the user declines");
		}
		catch (const OAuthException&)
		{
		}
		assertEqual(2, host.registrations);
		host.set([](Settings& settings) { settings.redirectError.clear(); });
		if (forgets) pOAuth->forget();
		else pOAuth->setRegisteredClient(OAuthClient::Registration{host.issuer(), "kept", "", "", "read"});
		pOAuth->authorize(403, wider, pOAuth->accessToken());
		assertEqual(std::string("dynamic-3"), pOAuth->registeredClient().clientId);
	}
}


void OAuthTest::testRegistrationRefused()
{
	// A server that does not know every scope the resource lists gets a
	// registration with those the client asks for.
	AuthorizationHost strict;
	strict.set([](Settings& settings)
	{
		settings.registeredScopesOnly = true;
		settings.scopesSupported = "[\"read\",\"admin\"]";
		settings.registrableScopes = "read";
	});
	assertFalse(refused(strict));
	{
		Poco::FastMutex::ScopedLock lock(strict.mutex);
		assertEqual(static_cast<std::size_t>(2), strict.registrationRequests.size());
		assertEqual(std::string("read admin"), parse(strict.registrationRequests[0])->getValue<std::string>("scope"));
		assertEqual(std::string("read"), parse(strict.registrationRequests[1])->getValue<std::string>("scope"));
	}

	// One that refuses a registration with scopes gets one without.
	for (const int status: {400, 403})
	{
		AuthorizationHost host;
		host.set([status](Settings& settings) { settings.scopedRegistrationStatus = status; });
		assertFalse(refused(host));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(2), host.registrationRequests.size());
		assertTrue(parse(host.registrationRequests[0])->has("scope"));
		assertFalse(parse(host.registrationRequests[1])->has("scope"));
		assertEqual(std::string("read"), host.authorizations[0]["scope"]);
	}

	// One that is refused every time ends the authorization. It is not sent
	// again when it names no scopes, nor to a server that asks the client to
	// wait or is out of order.
	struct Case
	{
		int status;
		std::string scope;
		std::string supported;
		std::size_t requests;
	};
	const Case cases[] = {
		{400, "read", "", 2},
		{400, "read", "[\"write\"]", 3},
		{400, "", "[\"write\"]", 2},
		{400, "", "", 1},
		{408, "read", "[\"write\"]", 1},
		{429, "read", "", 1},
		{503, "read", "", 1}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&testCase](Settings& settings)
		{
			settings.registrationStatus = testCase.status;
			settings.challengeScope = testCase.scope;
			settings.scopesSupported = testCase.supported;
		});
		assertTrue(refused(host));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(testCase.requests, host.registrationRequests.size());
		assertTrue(host.authorizations.empty());
	}
}


void OAuthTest::testTokenEndpointAuthentication()
{
	struct Case
	{
		std::string secret;
		std::string registeredMethod;
		std::string serverMethods;
		std::string expected;
	};
	const Case cases[] = {
		// As the client was registered, whatever it asked for.
		{"s3cret", "client_secret_basic", "", "basic"},
		{"s3cret", "client_secret_basic", "[\"client_secret_post\",\"client_secret_basic\"]", "basic"},
		{"s3cret", "client_secret_post", "", "post"},
		{"", "none", "", "none"},
		{"", "none", "[\"client_secret_post\",\"client_secret_basic\"]", "none"},
		// Without a word of the registration: as the client asked for.
		{"s3cret", "", "[\"client_secret_post\",\"client_secret_basic\"]", "post"},
		// If it asked for no secret, one goes into the header if the server
		// takes it there, into the body if it takes it only there, and a
		// client without one names its id.
		{"s3cret", "", "", "basic"},
		{"s3cret", "", "[\"client_secret_post\",\"client_secret_basic\",\"none\"]", "basic"},
		{"s3cret", "", "[\"client_secret_post\",\"none\"]", "post"},
		{"", "", "[\"client_secret_basic\",\"none\"]", "none"}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.registeredSecret = testCase.secret; });
		host.set([&](Settings& settings) { settings.registeredAuthMethod = testCase.registeredMethod; });
		host.set([&](Settings& settings) { settings.authMethods = testCase.serverMethods; });
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth());
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());

		Poco::FastMutex::ScopedLock lock(host.mutex);
		Fields& grant = host.tokenRequests[0];
		if (testCase.expected == "basic")
		{
			// The id and the secret, form-encoded, in base64.
			assertEqual(std::string("dynamic-1:s3cret"), credentials(grant["authorization"]));
			assertTrue(!grant.contains("client_secret"));
		}
		else if (testCase.expected == "post")
		{
			assertEqual(std::string(""), grant["authorization"]);
			assertEqual(std::string("dynamic-1"), grant["client_id"]);
			assertEqual(std::string("s3cret"), grant["client_secret"]);
		}
		else
		{
			assertEqual(std::string(""), grant["authorization"]);
			assertEqual(std::string("dynamic-1"), grant["client_id"]);
			assertTrue(!grant.contains("client_secret"));
		}
	}

	// A way the client does not know.
	AuthorizationHost host;
	host.set([&](Settings& settings) { settings.registeredAuthMethod = "private_key_jwt"; });
	assertTrue(refused(host));
}


void OAuthTest::testRegistrationWithSecret()
{
	// A client registers without a secret, unless the server lists the ways
	// it takes at its token endpoint, and that is none of them.
	struct Case
	{
		std::string serverMethods;
		std::string registeredMethod;
	};
	const Case cases[] = {
		{"", "none"},
		{"[\"client_secret_basic\",\"none\"]", "none"},
		{"[\"client_secret_basic\"]", "client_secret_basic"},
		{"[\"client_secret_post\",\"client_secret_basic\"]", "client_secret_post"},
		{"[\"private_key_jwt\",\"client_secret_post\"]", "client_secret_post"}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&testCase](Settings& settings)
		{
			settings.authMethods = testCase.serverMethods;
			// Some servers that also take the header need the client id in
			// the body all the same.
			settings.needsClientIdField = testCase.registeredMethod != "client_secret_basic";
			settings.refreshTokens = true;
		});
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		assertEqual(std::string("token-1"), pOAuth->accessToken());

		// The secret belongs to what the application keeps.
		const std::shared_ptr<OAuthClient> pLater = laterClient(host, *pOAuth);
		expire(*pLater);
		pLater->renew();
		assertEqual(std::string("token-2"), pLater->accessToken());

		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(1, host.registrations);
		assertEqual(testCase.registeredMethod, parse(host.registrationRequests[0])->getValue<std::string>("token_endpoint_auth_method"));
	}

	// The client knows none of the ways: it registers without a secret, and
	// the token endpoint refuses it.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.authMethods = "[\"private_key_jwt\"]"; });
	assertTrue(refused(host));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(std::string("none"), parse(host.registrationRequests[0])->getValue<std::string>("token_endpoint_auth_method"));
	assertEqual(static_cast<std::size_t>(1), host.tokenRequests.size());
}


void OAuthTest::testSecretExpiry()
{
	// The registration says when the secret expires. A time that is over, or
	// that makes no sense, is none.
	const Poco::Timestamp never(0);
	const Poco::Timestamp soon = Poco::Timestamp::fromEpochTime(Poco::Timestamp().epochTime() + 3600);
	struct Case
	{
		std::string expiresAt;
		Poco::Timestamp expected;
	};
	const Case cases[] = {
		{std::to_string(soon.epochTime()), soon},
		{"", never},
		{"0", never},
		{"-1", never},
		{"3600", never},
		{"true", never},
		{"1e300", never},
		{"\"tomorrow\"", never},
		{"9223372036854775807", never},
		{"18446744073709551615", never}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&testCase](Settings& settings)
		{
			settings.authMethods = "[\"client_secret_post\"]";
			settings.secretExpiresAt = testCase.expiresAt;
		});
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		assertTrue(pOAuth->registeredClient().secretExpires == testCase.expected);

		// Until then the client goes on with it.
		expire(*pOAuth);
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		assertEqual(std::string("dynamic-1"), pOAuth->registeredClient().clientId);
	}
}


void OAuthTest::testSecretExpired()
{
	// The user would sign in for nothing with a client whose secret has
	// expired: the client registers itself again before that.
	const std::string challenge("Bearer scope=\"read\"");
	struct Case
	{
		std::string authMethod;
		std::string expected;
	};
	const Case cases[] = {
		{"client_secret_post", "dynamic-2"},
		{"client_secret_basic", "dynamic-2"},
		// A client that has a secret and does not use it.
		{"none", "dynamic-1"}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&testCase](Settings& settings)
		{
			settings.authMethods = "[\"" + testCase.authMethod + "\"]";
			settings.registeredAuthMethod = testCase.authMethod;
		});
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		pOAuth->authorize(401, challenge);
		expire(*pOAuth);
		expireSecret(*pOAuth);
		pOAuth->authorize(401, challenge);
		assertEqual(std::string("token-2"), pOAuth->accessToken());
		assertEqual(testCase.expected, pOAuth->registeredClient().clientId);
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
		assertEqual(testCase.expected, host.authorizations[1]["client_id"]);
	}

	// A refresh token is good for the old client id only, and the
	// authorization server says whether it still takes it. For a wider scope
	// the user signs in, and the client registers itself again.
	AuthorizationHost host;
	host.set([](Settings& settings)
	{
		settings.authMethods = "[\"client_secret_post\"]";
		settings.scopesSupported = "[\"read\",\"write\"]";
	});
	const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host);
	expireSecret(*pOAuth);
	pOAuth->renew();
	assertEqual(std::string("token-2"), pOAuth->accessToken());
	assertEqual(std::string("dynamic-1"), pOAuth->registeredClient().clientId);
	pOAuth->authorize(403, "Bearer error=\"insufficient_scope\", scope=\"write\"", "token-2");
	assertEqual(std::string("token-3"), pOAuth->accessToken());
	assertEqual(std::string("dynamic-2"), pOAuth->registeredClient().clientId);
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(std::string("dynamic-2"), host.authorizations[1]["client_id"]);
}


void OAuthTest::testSecretExpiredNotRegistered()
{
	// The client cannot register itself again: the user does not sign in, as
	// the token endpoint would refuse the old secret.
	const std::string challenge("Bearer scope=\"read\"");
	struct Case
	{
		int status;
			/// Zero for an authorization server without registration.
		std::string expected;
	};
	const Case cases[] = {
		{503, "The authorization server did not register the client: HTTP 503: invalid_client_metadata"},
		{403, "The authorization server did not register the client: HTTP 403: invalid_client_metadata"},
		{0, "The client is not registered with the authorization server, and cannot register itself: "}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([](Settings& settings) { settings.authMethods = "[\"client_secret_post\"]"; });
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		pOAuth->authorize(401, challenge);
		expire(*pOAuth);
		expireSecret(*pOAuth);
		host.set([&testCase](Settings& settings)
		{
			settings.registrationStatus = testCase.status;
			settings.registration = testCase.status != 0;
		});
		for (int i = 0; i < 2; ++i)
		{
			try
			{
				pOAuth->authorize(401, challenge);
				fail("a client whose secret has expired must not have the user sign in");
			}
			catch (const OAuthException& exc)
			{
				assertMessageEqual(testCase.expected + (testCase.status == 0 ? host.issuer() : std::string()), exc.message());
			}
		}
		{
			Poco::FastMutex::ScopedLock lock(host.mutex);
			assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
		}

		// It tries again with the next request.
		host.set([](Settings& settings)
		{
			settings.registrationStatus = 0;
			settings.registration = true;
		});
		pOAuth->authorize(401, challenge);
		assertEqual(std::string("dynamic-2"), pOAuth->registeredClient().clientId);
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
	}
}


void OAuthTest::testUnknownRegisteredMethod()
{
	// A client that is registered with a way to name itself which it does not
	// know does not send its user to sign in for nothing. Whether the server
	// or the application has registered it, it stays the same client.
	for (const bool byApplication: {false, true})
	{
		AuthorizationHost host;
		host.set([](Settings& settings) { settings.registeredAuthMethod = "private_key_jwt"; });
		OAuthClient::Params params;
		if (byApplication) params.registrations.push_back(OAuthClient::Registration{host.issuer(), "known", "", "private_key_jwt"});
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth(params));
		for (int i = 0; i < 2; ++i)
		{
			try
			{
				static_cast<void>(client.listTools());
				fail("an unknown way to name the client must throw");
			}
			catch (const OAuthException& exc)
			{
				assertTrue(exc.message().find("private_key_jwt") != std::string::npos);
			}
		}
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(byApplication ? 0 : 1, host.registrations);
		assertEqual(static_cast<std::size_t>(0), host.authorizations.size());
		assertEqual(static_cast<std::size_t>(0), host.tokenRequests.size());
	}
}


void OAuthTest::testRefusedConnection()
{
	// The exception of an authorization server that is not there says what
	// the connection was for.
	std::string authorizationServer;
	{
		const Poco::Net::ServerSocket socket(Poco::Net::SocketAddress("127.0.0.1", 0));
		authorizationServer = "http://" + socket.address().toString();
	}
	AuthorizationHost host;
	host.set([&authorizationServer](Settings& settings) { settings.tokenEndpoint = authorizationServer + "/token"; });
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth());
	try
	{
		static_cast<void>(client.listTools());
		fail("a refused connection must throw");
	}
	catch (const Poco::Net::ConnectionRefusedException& exc)
	{
		assertTrue(exc.message().find("a request of the authorization") != std::string::npos);
		assertTrue(exc.message().find("127.0.0.1") != std::string::npos);
	}
}


void OAuthTest::testCancelBeforeSignIn()
{
	// A call that is cancelled when the server asks for a token does not send
	// the user to sign in.
	AuthorizationHost host;
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth());
	const auto cancelled = [&host]()
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		return !host.bearers.empty();
	};
	try
	{
		static_cast<void>(client.callTool("echo", nullptr, cancelled));
		fail("a cancelled call must throw");
	}
	catch (const Poco::AI::MCP::CallCancelledException&)
	{
	}
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(1), host.bearers.size());
	assertEqual(static_cast<std::size_t>(0), host.authorizations.size());
}


void OAuthTest::testScopes()
{
	struct Case
	{
		std::string challenged;
		std::string supported;
		std::string serverScopes;
		bool refreshTokens;
		std::string expected;
	};
	const Case cases[] = {
		// The scopes the server asks for with its answer come first.
		{"read write", "[\"admin\"]", "", true, "read write"},
		// Then those its metadata lists.
		{"", "[\"read\",\"list\"]", "", true, "read list"},
		// Else none.
		{"", "", "", true, ""},
		// A refresh token is asked for where the authorization server
		// offers them, and the client wants one.
		{"read", "", "[\"read\",\"offline_access\"]", true, "read offline_access"},
		{"read", "", "[\"read\",\"offline_access\"]", false, "read"},
		{"read", "", "[\"read\"]", true, "read"},
		{"", "", "[\"offline_access\"]", true, "offline_access"},
		{"", "", "[\"offline_access\"]", false, ""}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.challengeScope = testCase.challenged; });
		host.set([&](Settings& settings) { settings.scopesSupported = testCase.supported; });
		host.set([&](Settings& settings) { settings.serverScopes = testCase.serverScopes; });
		OAuthClient::Params params;
		params.refreshTokens = testCase.refreshTokens;
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth(params));
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());

		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(testCase.expected.empty(), !host.authorizations[0].contains("scope"));
		assertEqual(testCase.expected, host.authorizations[0]["scope"]);
	}
}


void OAuthTest::testManyScopes()
{
	// The metadata lists almost as many scopes as an answer may hold: what
	// the client does with them takes a small part of the timeout.
	constexpr unsigned SCOPES = 35000;
	std::string listed;
	for (unsigned i = 0; i < SCOPES; ++i)
	{
		listed += listed.empty() ? "[\"" : ",\"";
		listed += Poco::NumberFormatter::formatHex(i);
		listed += '"';
	}
	listed += ']';
	AuthorizationHost host;
	host.set([&listed](Settings& settings)
	{
		settings.challengeScope.clear();
		settings.scopesSupported = listed;
		settings.refreshTokens = true;
	});
	OAuthClient::Params params;
	params.timeout = 5s;
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth(params);
	pOAuth->authorize(401, "");
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		const std::string asked = host.authorizations[0]["scope"];
		assertEqual(static_cast<int>(SCOPES), static_cast<int>(std::count(asked.begin(), asked.end(), ' ')) + 1);
	}
	expire(*pOAuth);
	pOAuth->renew();
	assertEqual(std::string("token-2"), pOAuth->accessToken());
}


void OAuthTest::testParamsByPosition()
{
	// An application may give the settings by position, so a setting is only
	// added at the end: one in between would turn off the refusal of private
	// networks and of an answer without the issuer, and nothing would say so.
	const OAuthClient::Params params{"client", REDIRECT, "", {}, true, true, false, true};
	assertFalse(params.privateNetwork);
	assertTrue(params.requireIssuer);
	assertTrue(params.consentPrompt);
}


void OAuthTest::testConsentPrompt()
{
	// The prompt goes with the offline_access scope, unless the application
	// has switched it off.
	struct Case
	{
		std::string scope;
		std::string serverScopes;
		bool consentPrompt;
		bool prompted;
	};
	const Case cases[] = {
		{"read", "[\"offline_access\"]", true, true},
		{"read offline_access", "", true, true},
		{"read", "[\"offline_access\"]", false, false},
		{"read", "[\"read\"]", true, false},
		{"read offline_access_logs", "", true, false},
		{"", "", true, false}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&testCase](Settings& settings)
		{
			settings.challengeScope = testCase.scope;
			settings.serverScopes = testCase.serverScopes;
			settings.refreshTokens = true;
			settings.offlineAccessOnly = true;
		});
		OAuthClient::Params params;
		params.consentPrompt = testCase.consentPrompt;
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth(params);
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		assertEqual(testCase.prompted, !pOAuth->tokens().refreshToken.empty());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(std::string(testCase.prompted ? "consent" : ""), host.authorizations[0]["prompt"]);
	}
}


void OAuthTest::testConsentForWiderScope()
{
	// The authorization server remembers what the user granted the client:
	// it grants more only if it is told to ask them, which the application
	// may have switched off.
	for (const bool consentPrompt: {true, false})
	{
		AuthorizationHost host;
		host.set([](Settings& settings)
		{
			settings.remembersConsent = true;
			settings.scopesSupported = "[\"read\",\"write\"]";
		});
		OAuthClient::Params params;
		params.consentPrompt = consentPrompt;
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth(params);
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		assertTrue(served(client));

		host.set([](Settings& settings) { settings.requiredScope = "write"; });
		assertEqual(consentPrompt, served(client));
		assertEqual(std::string(consentPrompt ? "read write" : "read"), pOAuth->tokens().scope);
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(1, host.registrations);
		assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
		assertEqual(std::string(""), host.authorizations[0]["prompt"]);
		assertEqual(std::string("read write"), host.authorizations[1]["scope"]);
		assertEqual(std::string(consentPrompt ? "consent" : ""), host.authorizations[1]["prompt"]);
	}
}


void OAuthTest::testConsentAfterUnauthorized()
{
	// The MCP server refuses a token for its scope with 401: the client, which
	// refreshes the token first where it can, has the user consent to the wider
	// scope, as after a 403.
	for (const bool refreshTokens: {false, true})
	{
		AuthorizationHost host;
		host.set([refreshTokens](Settings& settings)
		{
			settings.remembersConsent = true;
			settings.refreshTokens = refreshTokens;
			settings.scopesSupported = "[\"read\",\"write\"]";
			settings.scopeStatus = 401;
		});
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		assertTrue(served(client));

		host.set([](Settings& settings) { settings.requiredScope = "write"; });
		assertTrue(served(client));
		assertEqual(std::string("read write"), pOAuth->tokens().scope);
		{
			Poco::FastMutex::ScopedLock lock(host.mutex);
			assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
			assertEqual(std::string("consent"), host.authorizations[1]["prompt"]);
			assertEqual(static_cast<std::size_t>(refreshTokens ? 3 : 2), host.tokenRequests.size());
		}

		// A token that has the scopes was refused for something else.
		host.revoke(pOAuth->accessToken());
		host.set([](Settings& settings) { settings.refreshFails = true; });
		assertTrue(served(client));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(3), host.authorizations.size());
		assertEqual(std::string(""), host.authorizations[2]["prompt"]);
	}
}


void OAuthTest::testNoConsentForExpiredToken()
{
	// The server lists more scopes than the user granted. The token expires:
	// that is why the server refuses the request, and the user who signs in
	// again is not made to consent again.
	const std::string challenge("Bearer scope=\"read write\"");
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.grantedScope = "read"; });
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	pOAuth->authorize(401, challenge);
	assertEqual(std::string("read"), pOAuth->tokens().scope);
	expire(*pOAuth);
	pOAuth->authorize(401, challenge, "token-1");
	assertEqual(std::string("token-2"), pOAuth->accessToken());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
	assertEqual(std::string(""), host.authorizations[1]["prompt"]);
}


void OAuthTest::testConsentAfterSignInWithout()
{
	// The token expires, and the user who signs in again gets the scope the
	// authorization server remembers, without a question. The request needs
	// more: the user is asked for it with prompt=consent, once.
	struct Case
	{
		int status;
		bool refreshTokens;
		bool consentPrompt;
		bool grants;
	};
	const Case cases[] = {
		{401, false, true, true},
		{401, true, true, true},
		{403, false, true, true},
		{401, false, true, false},
		{401, false, false, true}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&testCase](Settings& settings)
		{
			settings.remembersConsent = true;
			settings.refreshTokens = testCase.refreshTokens;
			settings.refreshFails = true;
			settings.scopeStatus = testCase.status;
			settings.scopesSupported = "[\"read\",\"write\"]";
		});
		OAuthClient::Params params;
		params.consentPrompt = testCase.consentPrompt;
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth(params);
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		assertTrue(served(client));

		host.set([&testCase](Settings& settings)
		{
			settings.challengeScope = "read write";
			settings.requiredScope = "write";
			if (!testCase.grants) settings.grantedScope = "read";
		});
		expire(*pOAuth);
		const bool isServed = testCase.consentPrompt && testCase.grants;
		try
		{
			static_cast<void>(client.listTools());
			assertTrue(isServed);
		}
		catch (const OAuthException& exc)
		{
			assertFalse(isServed);
			assertMessageEqual("The authorization server did not grant a scope the MCP server asks for: write: insufficient_scope (the token lacks a scope)", exc.message());
		}
		assertEqual(std::string(isServed ? "read write" : "read"), pOAuth->tokens().scope);
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(testCase.consentPrompt ? 3 : 2), host.authorizations.size());
		assertEqual(std::string("read write"), host.authorizations[1]["scope"]);
		assertEqual(std::string(""), host.authorizations[1]["prompt"]);
		assertEqual(std::string(testCase.consentPrompt ? "consent" : ""), host.authorizations.back()["prompt"]);
	}
}


void OAuthTest::testStepUp()
{
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	assertEqual(std::string("read"), pOAuth->tokens().scope);

	// A request that needs more than the token has: the client asks for a
	// token with what it had and what the server asks for, and the request
	// goes out again.
	host.set([&](Settings& settings) { settings.requiredScope = "write"; });
	assertEqual(std::string("hi"), echo(client, "hi"));
	assertEqual(std::string("read write"), pOAuth->tokens().scope);

	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
	assertEqual(std::string("read write"), host.authorizations[1]["scope"]);
	// The call went out twice, with the old token and with the new one.
	assertEqual(static_cast<std::size_t>(4), host.bearers.size());
	assertEqual(std::string("token-1"), host.bearers[2]);
	assertEqual(std::string("token-2"), host.bearers[3]);
	// The first registration did not name the scope.
	assertEqual(2, host.registrations);
}


void OAuthTest::testAuthorizationLimit()
{
	// The server asks for another scope each time the user has signed in.
	AuthorizationHost host;
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(std::make_shared<OAuthClient>(Poco::URI(host.endpoint()), params, [&host](const std::string& url)
	{
		host.set([&host](Settings& settings) { settings.requiredScope = "scope-" + std::to_string(host.authorizations.size()); });
		return host.authorize(url);
	}));
	try
	{
		static_cast<void>(client.listTools());
		fail("a request the server still refuses must throw");
	}
	catch (const OAuthException& exc)
	{
		assertMessageEqual("The MCP endpoint still answers HTTP 403 after 3 authorizations: insufficient_scope (the token lacks a scope)", exc.message());
	}
	Poco::FastMutex::ScopedLock lock(host.mutex);
	// No more authorizations than the limit, and one request after each.
	assertEqual(static_cast<std::size_t>(HTTPClient::MAX_AUTHORIZATIONS), host.authorizations.size());
	assertEqual(static_cast<std::size_t>(HTTPClient::MAX_AUTHORIZATIONS + 1), host.bearers.size());
	assertEqual(std::string("read scope-0 scope-1"), host.authorizations.back()["scope"]);
}


void OAuthTest::testScopeNotGranted()
{
	// The server asks for a scope the authorization server does not grant:
	// the user is asked for it once, and the exception names it.
	AuthorizationHost host;
	host.set([](Settings& settings)
	{
		settings.requiredScope = "read admin";
		settings.grantedScope = "read";
	});
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth());
	try
	{
		static_cast<void>(client.listTools());
		fail("a request the server still refuses must throw");
	}
	catch (const OAuthException& exc)
	{
		assertMessageEqual("The authorization server did not grant a scope the MCP server asks for: admin: insufficient_scope (the token lacks a scope)", exc.message());
	}
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		// The first time for a token, and then for the scope.
		assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
		assertEqual(static_cast<std::size_t>(3), host.bearers.size());
		assertEqual(std::string("read admin"), host.authorizations.back()["scope"]);
	}

	// The next request has the user asked again, who may grant it then.
	host.set([](Settings& settings) { settings.grantedScope.clear(); });
	assertTrue(served(client));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(3), host.authorizations.size());
}


void OAuthTest::testScopeNotGrantedToOthers()
{
	// Two requests at a time need a scope that is not granted: the user signs
	// in once for each, also after the token of the one has replaced that of
	// the other.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.grantedScope = "read"; });
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	const std::string challenge("Bearer error=\"insufficient_scope\", scope=\"write\"");
	pOAuth->authorize(401, "Bearer scope=\"read\"");
	pOAuth->authorize(403, challenge, "token-1");
	pOAuth->authorize(403, challenge, "token-1");
	// The server may take the token of the other: it is sent first.
	pOAuth->authorize(401, "Bearer scope=\"write\"", "token-2", true);
	try
	{
		pOAuth->authorize(403, challenge, "token-2", true);
		fail("a scope that is not granted must throw");
	}
	catch (const OAuthException& exc)
	{
		assertMessageEqual("The authorization server did not grant a scope the MCP server asks for: write: insufficient_scope", exc.message());
	}
	try
	{
		pOAuth->authorize(401, "Bearer scope=\"write\"", "token-3", true);
		fail("a scope that is not granted must throw");
	}
	catch (const OAuthException& exc)
	{
		assertMessageEqual("The authorization server did not grant a scope the MCP server asks for: write", exc.message());
	}
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(3), host.authorizations.size());
}


void OAuthTest::testTokenNotTaken()
{
	// The server takes no token of the authorization server: the user signs
	// in once for a request, and a refresh of that token is of no use.
	for (const bool refreshTokens: {false, true})
	{
		AuthorizationHost host;
		host.set([refreshTokens](Settings& settings)
		{
			settings.refusesEveryToken = true;
			settings.refreshTokens = refreshTokens;
		});
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth());
		try
		{
			static_cast<void>(client.listTools());
			fail("a request the server still refuses must throw");
		}
		catch (const OAuthException& exc)
		{
			assertMessageEqual("The MCP server does not take the token the user has signed in for", exc.message());
		}
		{
			Poco::FastMutex::ScopedLock lock(host.mutex);
			assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
			assertEqual(static_cast<std::size_t>(1), host.tokenRequests.size());
			assertEqual(static_cast<std::size_t>(2), host.bearers.size());
		}

		// The next request has the user asked again, as the token may have
		// been good for a while.
		assertFalse(served(client));
		{
			Poco::FastMutex::ScopedLock lock(host.mutex);
			assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
		}
		host.set([](Settings& settings) { settings.refusesEveryToken = false; });
		assertTrue(served(client));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
	}
}


void OAuthTest::testTokenExpiredWhenRefused()
{
	// A token the user has just signed in for may expire on the way to the
	// server: it is renewed like any other.
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host);
	pOAuth->authorize(401, "Bearer scope=\"read\"", "token-1", true);
	assertEqual(std::string("token-2"), pOAuth->accessToken());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}

	// It may have the scope that an older token lacked: the server has not
	// refused this one, so the request gets another.
	AuthorizationHost scoped;
	const std::shared_ptr<OAuthClient> pScoped = expiredClient(scoped);
	pScoped->authorize(403, "Bearer error=\"insufficient_scope\", scope=\"read\"", "an older token", true);
	assertEqual(std::string("token-2"), pScoped->accessToken());
}


void OAuthTest::testTokenExpiredWithoutScope()
{
	// A token that lacks a scope may expire before the request that needs the
	// scope has its turn. The user was asked for that scope all the same.
	AuthorizationHost host;
	host.set([](Settings& settings)
	{
		settings.grantedScope = "read";
		settings.refreshTokens = true;
		settings.expiresIn = 1;
	});
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	const std::string challenge("Bearer error=\"insufficient_scope\", scope=\"write\"");
	pOAuth->authorize(403, challenge);
	for (int i = 0; i < 100 && !pOAuth->accessToken().empty(); ++i) Poco::Thread::sleep(50);
	assertEqual(std::string(""), pOAuth->accessToken());
	try
	{
		pOAuth->authorize(403, challenge, "token-1", true);
		fail("a scope that is not granted must throw");
	}
	catch (const OAuthException& exc)
	{
		assertMessageEqual("The authorization server did not grant a scope the MCP server asks for: write: insufficient_scope", exc.message());
	}
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}

	// After a 401 the token is renewed, whatever scope the server names: it
	// may serve the request without that.
	pOAuth->authorize(401, "Bearer scope=\"write\"", "token-1", true);
	assertEqual(std::string("token-2"), pOAuth->tokens().accessToken);
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
}


void OAuthTest::testForbidden()
{
	// A 403 that does not say that the scope is too small is no matter of
	// the token: the client looks for no other one.
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	const std::string challenges[] = {"", "Bearer", "Bearer scope=\"write\"", "Bearer error=\"invalid_token\", scope=\"write\""};
	for (const std::string& challenge: challenges)
	{
		try
		{
			pOAuth->authorize(403, challenge);
			fail("a 403 that asks for no wider scope must throw: " + challenge);
		}
		catch (const OAuthException&)
		{
		}
	}
	assertEqual(std::string(""), pOAuth->accessToken());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertTrue(host.fetched.empty());
	assertTrue(host.authorizations.empty());
}


void OAuthTest::testStateAndVerifier()
{
	// Every authorization has a state and a code verifier of its own, be it
	// of the same client or of another one.
	const std::string challenge("Bearer scope=\"read\"");
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	pOAuth->authorize(401, challenge);
	pOAuth->authorize(401, challenge, pOAuth->accessToken());
	host.oauth()->authorize(401, challenge);

	Poco::FastMutex::ScopedLock lock(host.mutex);
	std::set<std::string> states;
	for (Fields& request: host.authorizations) states.insert(request["state"]);
	assertEqual(static_cast<std::size_t>(3), states.size());
	std::set<std::string> verifiers;
	for (Fields& request: host.tokenRequests) verifiers.insert(request["code_verifier"]);
	assertEqual(static_cast<std::size_t>(3), verifiers.size());
}


void OAuthTest::testNonce()
{
	// Each request for the openid scope has a nonce of its own, and one for
	// other scopes has none.
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	pOAuth->authorize(401, "Bearer scope=\"openid read\"");
	pOAuth->authorize(401, "Bearer scope=\"openid read\"", pOAuth->accessToken());
	host.oauth()->authorize(401, "Bearer scope=\"read openid_profile\"");

	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(3), host.authorizations.size());
	const std::string nonce = host.authorizations[0]["nonce"];
	assertTrue(nonce.size() >= 16);
	assertTrue(nonce != host.authorizations[0]["state"]);
	assertTrue(nonce != host.authorizations[1]["nonce"]);
	assertFalse(host.authorizations[2].contains("nonce"));
}


void OAuthTest::testAuthorizationResponse()
{
	// An answer that belongs to another request.
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.wrongState = true; });
		assertTrue(refused(host));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertTrue(host.tokenRequests.empty());
	}
	// The authorization server, or the user, refuses.
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.redirectError = "access_denied"; });
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(host.oauth());
		try
		{
			static_cast<void>(client.listTools());
			fail("a refused authorization must throw");
		}
		catch (const OAuthException& exc)
		{
			assertTrue(exc.displayText().find("access_denied") != std::string::npos);
		}
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertTrue(host.tokenRequests.empty());
	}
	// An answer without a code.
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.noCode = true; });
		assertTrue(refused(host));
	}
	// An answer that came to another place than the redirect URI.
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.redirectTo = "http://127.0.0.1:9/other"; });
		assertTrue(refused(host));
		host.set([&](Settings& settings) { settings.redirectTo = "http://127.0.0.1:10/callback"; });
		assertTrue(refused(host));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertTrue(host.tokenRequests.empty());
	}
	// What the handler throws ends the authorization.
	{
		AuthorizationHost host;
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(std::make_shared<OAuthClient>(Poco::URI(host.endpoint()), params, [](const std::string&) -> std::string
		{
			throw Poco::TimeoutException("the user did not come back");
		}));
		try
		{
			static_cast<void>(client.listTools());
			fail("the exception of the handler must end the request");
		}
		catch (const Poco::TimeoutException&)
		{
		}
	}
}


void OAuthTest::testRefusedPartOfRequest()
{
	// The exception names the scopes or the resource the client asked for, if
	// the authorization server refuses them, without the query of the endpoint.
	struct Case
	{
		std::string redirectError;
		std::string tokenError;
		std::string scope;
		std::string message;
	};
	AuthorizationHost host;
	const std::string noCode("The authorization server refused the authorization: ");
	const std::string noToken("The authorization server issued no token: HTTP 400: ");
	const std::string resource("; the client asked for the resource " + host.endpoint() + "?...");
	const Case cases[] = {
		{"invalid_scope", "", "read write", noCode + "invalid_scope (refused by the test); the client asked for the scope read write"},
		{"invalid_scope", "", "", noCode + "invalid_scope (refused by the test); the client asked for no scope"},
		{"invalid_target", "", "read", noCode + "invalid_target (refused by the test)" + resource},
		{"access_denied", "", "read", noCode + "access_denied (refused by the test)"},
		{"", "invalid_scope", "read", noToken + "invalid_scope; the client asked for the scope read"},
		{"", "invalid_target", "read", noToken + "invalid_target" + resource},
		{"", "invalid_grant", "read", noToken + "invalid_grant"}
	};
	for (const Case& testCase: cases)
	{
		host.set([&host, &testCase](Settings& settings)
		{
			settings.resource = host.endpoint() + "?key=secret";
			settings.redirectError = testCase.redirectError;
			settings.tokenStatus = 400;
			settings.tokenAnswer = testCase.tokenError.empty() ? std::string() : "{\"error\":\"" + testCase.tokenError + "\"}";
		});
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		OAuthClient oauth(Poco::URI(host.endpoint() + "?key=secret"), params, host.handler());
		try
		{
			oauth.authorize(401, "Bearer scope=\"" + testCase.scope + "\"");
			fail("a refused authorization must throw");
		}
		catch (const OAuthException& exc)
		{
			assertMessageEqual(testCase.message, exc.message());
		}
	}

	// A refresh names no scope, whichever the token had.
	AuthorizationHost later;
	const std::shared_ptr<OAuthClient> pOAuth = expiredClient(later);
	later.set([](Settings& settings)
	{
		settings.tokenStatus = 500;
		settings.tokenAnswer = "{\"error\":\"invalid_scope\"}";
	});
	try
	{
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		fail("a refresh that fails must throw");
	}
	catch (const OAuthException& exc)
	{
		assertMessageEqual("The authorization server issued no token: HTTP 500: invalid_scope; the client asked for no scope", exc.message());
	}
}


void OAuthTest::testRedirectURIWithoutPath()
{
	// A browser asks for "/" where the redirect URI has no path.
	struct Case
	{
		std::string redirectURI;
		std::string redirectTo;
		bool accepted;
	};
	const Case cases[] = {
		{"http://127.0.0.1:9", "http://127.0.0.1:9/", true},
		{"http://127.0.0.1:9", "http://127.0.0.1:9", true},
		{"http://127.0.0.1:9/", "http://127.0.0.1:9", true},
		{"http://127.0.0.1:9", "http://127.0.0.1:9/other", false},
		{"http://127.0.0.1:9/callback", "http://127.0.0.1:9/", false}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&testCase](Settings& settings) { settings.redirectTo = testCase.redirectTo; });
		OAuthClient::Params params;
		params.redirectURI = testCase.redirectURI;
		assertEqual(testCase.accepted, !refused(host, params));
		// The authorization server is told the redirect URI as it is.
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(testCase.redirectURI, host.authorizations[0]["redirect_uri"]);
	}
}


void OAuthTest::testIssuerOfResponse()
{
	struct Case
	{
		bool advertised;
		std::string inResponse;
		bool accepted;
	};
	const Case cases[] = {
		// A server that says it names itself must do so, and be the one.
		{true, "right", true},
		{true, "none", false},
		{true, "wrong", false},
		// One that does not say so may, and then must be the one.
		{false, "right", true},
		{false, "none", true},
		{false, "wrong", false}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&](Settings& settings) { settings.advertisesIssuer = testCase.advertised; });
		host.set([&](Settings& settings) { settings.issuerInResponse = testCase.inResponse; });
		assertEqual(testCase.accepted, !refused(host));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		// The code of an answer that is refused goes to no token endpoint.
		assertEqual(static_cast<std::size_t>(testCase.accepted ? 1 : 0), host.tokenRequests.size());
	}

	// The issuer is checked before the error of an answer is believed.
	AuthorizationHost host;
	host.set([&](Settings& settings) { settings.issuerInResponse = "wrong"; });
	host.set([&](Settings& settings) { settings.redirectError = "access_denied"; });
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth());
	try
	{
		static_cast<void>(client.listTools());
		fail("an answer of another issuer must throw");
	}
	catch (const OAuthException& exc)
	{
		assertMessageEqual("The answer of the authorization is not from the authorization server of the request: " + host.issuer() + "/", exc.message());
	}
}


void OAuthTest::testIssuerMissing()
{
	// The exception tells an answer without its issuer from one of another
	// server, and says who asks for it.
	for (const bool advertised: {true, false})
	{
		AuthorizationHost host;
		host.set([advertised](Settings& settings) { settings.advertisesIssuer = advertised; });
		OAuthClient::Params params;
		params.requireIssuer = !advertised;
		const std::string reason = advertised ? "the metadata of the authorization server says that it does" : "Params::requireIssuer is set";
		try
		{
			host.oauth(params)->authorize(401, "Bearer scope=\"read\"");
			fail("an answer without its issuer must throw");
		}
		catch (const OAuthException& exc)
		{
			assertMessageEqual("The answer of the authorization does not name its issuer: " + reason, exc.message());
		}
	}
}


void OAuthTest::testRefresh()
{
	AuthorizationHost host;
	host.set([&](Settings& settings) { settings.refreshTokens = true; });
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	assertEqual(std::string("refresh-1"), pOAuth->tokens().refreshToken);

	// The server takes the token no more: the client gets a new one with
	// its refresh token, without the user.
	host.revoke("token-1");
	assertEqual(std::string("hi"), echo(client, "hi"));
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
		assertEqual(static_cast<std::size_t>(2), host.tokenRequests.size());
		assertEqual(std::string("refresh_token"), host.tokenRequests[1]["grant_type"]);
		assertEqual(std::string("refresh-1"), host.tokenRequests[1]["refresh_token"]);
		assertEqual(host.endpoint(), host.tokenRequests[1]["resource"]);
		assertEqual(std::string("dynamic-1"), host.tokenRequests[1]["client_id"]);
	}
	assertEqual(std::string("token-2"), pOAuth->accessToken());

	// The server took the token the refresh got, and takes it no more
	// later: that is a token like any other, renewed without the user.
	host.revoke("token-2");
	assertEqual(std::string("later"), echo(client, "later"));
	assertEqual(std::string("token-3"), pOAuth->accessToken());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
		assertEqual(std::string("refresh_token"), host.tokenRequests.back()["grant_type"]);
	}

	// A refresh token the authorization server takes no more: the user is
	// asked again.
	host.revoke("token-3");
	host.set([](Settings& settings) { settings.refreshFails = true; });
	assertEqual(std::string("again"), echo(client, "again"));
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
		assertEqual(std::string("authorization_code"), host.tokenRequests.back()["grant_type"]);
	}

	// A token that has expired is not sent: the client gets a new one before
	// the request goes out.
	AuthorizationHost expiring;
	expiring.set([](Settings& settings)
	{
		settings.refreshTokens = true;
		settings.expiresIn = 3600;
	});
	const std::shared_ptr<OAuthClient> pExpiring = expiring.oauth();
	HTTPClient expiringClient{Poco::URI(expiring.endpoint())};
	expiringClient.setOAuthClient(pExpiring);
	assertEqual(static_cast<std::size_t>(1), expiringClient.listTools().size());
	OAuthClient::Tokens tokens = pExpiring->tokens();
	assertTrue(tokens.expiring);
	assertTrue(tokens.expires > Poco::Timestamp());
	assertEqual(std::string("token-1"), pExpiring->accessToken());
	tokens.expires = Poco::Timestamp() - Poco::Timespan(1, 0);
	pExpiring->setTokens(tokens);
	assertEqual(std::string(""), pExpiring->accessToken());
	assertEqual(static_cast<std::size_t>(1), expiringClient.listTools().size());
	assertEqual(std::string("token-2"), pExpiring->accessToken());
	Poco::FastMutex::ScopedLock lock(expiring.mutex);
	assertEqual(static_cast<std::size_t>(1), expiring.authorizations.size());
	assertEqual(static_cast<std::size_t>(3), expiring.bearers.size());
	assertEqual(std::string("token-2"), expiring.bearers[2]);
}


void OAuthTest::testLocalHostOnlyForLocalEndpoints()
{
	// A server elsewhere must not send the client to the services of the
	// machine the client runs on: for an endpoint that is not on the local
	// host, a URL of the local host is none the client goes to, be it an
	// http or an https URL.
	AuthorizationHost local;
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	OAuthClient remote(Poco::URI("https://mcp.example.com/mcp"), params, local.handler());
	const std::string challenges[] = {
		"Bearer resource_metadata=\"" + local.base() + "/.well-known/oauth-protected-resource/mcp\"",
		"Bearer resource_metadata=\"http://localhost:1/metadata\"",
		"Bearer resource_metadata=\"http://[::1]:1/metadata\"",
		"Bearer resource_metadata=\"https://localhost:1/metadata\"",
		"Bearer resource_metadata=\"https://127.0.0.1:1/metadata\"",
		"Bearer resource_metadata=\"https://[::1]:1/metadata\""
	};
	for (const std::string& challenge: challenges)
	{
		try
		{
			remote.authorize(401, challenge);
			fail("a server elsewhere must not send the client to the local host");
		}
		catch (const OAuthException&)
		{
		}
	}
	Poco::FastMutex::ScopedLock lock(local.mutex);
	assertTrue(local.fetched.empty());
	assertTrue(local.authorizations.empty());
}


void OAuthTest::testLocalHostSpellings()
{
	// The local host is refused also with Params::privateNetwork set.
	const std::string publicHosts[] = {"192.0.2.1", "[2001:db8::1]"};
	for (const bool privateNetwork: {false, true})
	{
		for (const std::string& host: LOCAL_HOSTS)
		{
			if (reaches(REMOTE_ENDPOINT, host, privateNetwork)) fail("a client for an endpoint elsewhere must not go to the local host: " + host);
		}
		for (const std::string& host: publicHosts)
		{
			if (!reaches(REMOTE_ENDPOINT, host, privateNetwork)) fail("a client must go to a public address: " + host);
		}
	}
}


void OAuthTest::testPrivateNetwork()
{
	// Refused for an endpoint elsewhere unless Params::privateNetwork is set.
	for (const std::string& host: PRIVATE_HOSTS)
	{
		if (reaches(REMOTE_ENDPOINT, host)) fail("a client for an endpoint elsewhere must not go to a private network: " + host);
	}
	const std::string publicHosts[] = {
		"172.15.255.255", "172.32.0.1", "100.63.255.255", "100.128.0.1", "192.169.0.1", "198.17.255.255", "198.20.0.1",
		"[fbff::1]", "[fe00::1]", "[64:ff9b:0:ffff::1]", "[64:ff9b:2::1]"
	};
	for (const std::string& host: publicHosts)
	{
		if (!reaches(REMOTE_ENDPOINT, host)) fail("an address next to a private network must be followed: " + host);
	}
	for (const std::string& host: PRIVATE_HOSTS)
	{
		if (!reaches(REMOTE_ENDPOINT, host, true)) fail("a client that allows private networks must go there: " + host);
	}

	// An endpoint on a private network may use it, but not the local host.
	const std::string privateEndpoints[] = {"https://10.0.0.5/mcp", "https://[fd00::5]/mcp", "https://[64:ff9b:1::5]/mcp", "https://[2002:a00:5::1]/mcp"};
	for (const std::string& endpoint: privateEndpoints)
	{
		for (const std::string& host: PRIVATE_HOSTS)
		{
			if (!reaches(endpoint, host)) fail("a client for " + endpoint + " must go to its private network: " + host);
		}
		for (const std::string& host: LOCAL_HOSTS)
		{
			if (reaches(endpoint, host)) fail("a client for " + endpoint + " must not go to the local host: " + host);
		}
	}
}


void OAuthTest::testAddressInAddress()
{
	// A public IPv4 address stays one in an IPv6 address, and an IPv6 address
	// next to the forms that carry an IPv4 address carries none.
	const std::string publicHosts[] = {
		"[::ffff:192.0.2.1]", "[::192.0.2.1]", "[::ffff:0:192.0.2.1]", "[64:ff9b::192.0.2.1]", "[2002:c000:201::a00:1]",
		"[::1:ffff:0:10.0.0.1]", "[::fffe:0:10.0.0.1]", "[::ffff:1:10.0.0.1]", "[64:ff9b::1:10.0.0.1]", "[64:ff9a::10.0.0.1]",
		"[2001:a00:1::a00:1]", "[2003:a00:1::a00:1]"
	};
	for (const std::string& host: publicHosts)
	{
		if (!reaches(REMOTE_ENDPOINT, host)) fail("a client must go to a public address: " + host);
	}
}


void OAuthTest::testAddressRuleAtEveryURL()
{
	// The address and https rules hold for the authorization server and each endpoint it names.
	const std::string origin("https://192.0.2.1");
	const std::string challenge("Bearer resource_metadata=\"" + origin + "/.well-known/oauth-protected-resource/mcp\"");
	struct URLs
	{
		std::string authorizationServer;
		std::string authorizationEndpoint;
		std::string tokenEndpoint;
		std::string registrationEndpoint;
	};
	const auto serve = [&origin](AuthorizationHost& host, const URLs& urls)
	{
		host.set([&origin, &urls](Settings& settings)
		{
			settings.resource = origin + "/mcp";
			settings.issuerOfMetadata = origin;
			settings.authorizationServer = urls.authorizationServer;
			settings.authorizationEndpoint = urls.authorizationEndpoint;
			settings.tokenEndpoint = urls.tokenEndpoint;
			settings.registrationEndpoint = urls.registrationEndpoint;
		});
	};

	// All at the public address: the authorization goes through.
	const URLs served{origin, origin + "/authorize", origin + "/token", origin + "/register"};
	{
		AuthorizationHost host;
		serve(host, served);
		std::vector<std::string> others;
		OAuthClient client(Poco::URI(origin + "/mcp"), recording(others, "192.0.2.1", host.base()), host.handler());
		client.authorize(401, challenge);
		assertTrue(others.empty());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
		assertEqual(1, host.registrations);
		assertEqual(static_cast<std::size_t>(1), host.tokenRequests.size());
	}

	const std::string local("https://[::ffff:127.0.0.1]:8443/x");
	const std::string internal("https://10.0.0.1/x");
	const std::string clear("http://192.0.2.1/x");
	const URLs refusedURLs[] = {
		{"https://127.1", served.authorizationEndpoint, served.tokenEndpoint, served.registrationEndpoint},
		{origin, clear, served.tokenEndpoint, served.registrationEndpoint},
		{origin, served.authorizationEndpoint, clear, served.registrationEndpoint},
		{origin, served.authorizationEndpoint, served.tokenEndpoint, clear},
		{origin, local, served.tokenEndpoint, served.registrationEndpoint},
		{origin, served.authorizationEndpoint, local, served.registrationEndpoint},
		{origin, served.authorizationEndpoint, served.tokenEndpoint, local},
		{origin, internal, served.tokenEndpoint, served.registrationEndpoint},
		{origin, served.authorizationEndpoint, internal, served.registrationEndpoint},
		{origin, served.authorizationEndpoint, served.tokenEndpoint, internal}
	};
	for (const URLs& urls: refusedURLs)
	{
		AuthorizationHost host;
		serve(host, urls);
		std::vector<std::string> others;
		OAuthClient client(Poco::URI(origin + "/mcp"), recording(others, "192.0.2.1", host.base()), host.handler());
		try
		{
			client.authorize(401, challenge);
			fail("the authorization must be refused");
		}
		catch (const OAuthException&)
		{
		}
		catch (const Poco::IOException&)
		{
			if (others.empty()) throw;
			fail("a client for an endpoint elsewhere must not go to " + others.front());
		}
		assertTrue(others.empty());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertTrue(host.authorizations.empty());
		assertEqual(0, host.registrations);
		assertTrue(host.tokenRequests.empty());
	}
}


void OAuthTest::testNamesResolved()
{
	// A name that resolves to an address of the local host is the local host.
	const std::string candidates[] = {"ip6-localhost", "ip6-loopback", "localhost.localdomain"};
	std::vector<std::string> names;
	for (const std::string& candidate: candidates)
	{
		try
		{
			const Poco::Net::HostEntry::AddressList addresses = Poco::Net::DNS::hostByName(candidate).addresses();
			const bool loopback = std::ranges::all_of(addresses, [](const Poco::Net::IPAddress& address) { return address.isLoopback(); });
			if (!addresses.empty() && loopback) names.push_back(candidate);
		}
		catch (const Poco::Net::DNSException&)
		{
		}
	}
	if (names.empty())
	{
		std::cout << "no name other than localhost resolves to a loopback address; test skipped" << std::endl;
		return;
	}
	for (const std::string& name: names)
	{
		if (reaches(REMOTE_ENDPOINT, name)) fail("a client for an endpoint elsewhere must not go to a name of the local host: " + name);
	}
}


void OAuthTest::testUnresolvedHostIsNotLocal()
{
	// An unresolved name is left to the session, which may reach it through a proxy.
	AuthorizationHost host;
	host.set([](Settings& settings)
	{
		settings.resource = "https://192.0.2.1/mcp";
		settings.authorizationServer = "https://as.invalid";
	});
	std::vector<std::string> others;
	OAuthClient client(Poco::URI("https://192.0.2.1/mcp"), recording(others, "192.0.2.1", host.base()), host.handler());
	try
	{
		client.authorize(401, "Bearer resource_metadata=\"https://192.0.2.1/.well-known/oauth-protected-resource/mcp\"");
		fail("the session factory must be asked for the authorization server");
	}
	catch (const Poco::IOException&)
	{
	}
	assertEqual(static_cast<std::size_t>(1), others.size());
	assertEqual(std::string("as.invalid"), others[0]);
}


void OAuthTest::testNameResolvedOnce()
{
	AuthorizationHost host;
	DefaultSessions sessions(host);
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	{
		nameHosts(host, "https://localhost/mcp", "https://localhost");
		OAuthClient client(Poco::URI("https://localhost/mcp"), params, host.handler());
		client.authorize(401, std::string());
		assertEqual(std::string("token-1"), client.accessToken());
		// The metadata of both servers, the registration and the token.
		assertEqual(static_cast<std::size_t>(4), sessions.targets.size());
		assertEqual(0, sessions.lookups);
	}
#if POCO_OS == POCO_OS_LINUX
	// Another lookup of a name may give another address than the one that
	// was checked.
	TestResolver names;
	names.set("other.test", {{"192.0.2.7"}, {"127.0.0.1"}});
	sessions.targets.clear();
	{
		OAuthClient client(Poco::URI(REMOTE_ENDPOINT), params, host.handler());
		try
		{
			client.authorize(401, "Bearer resource_metadata=\"https://other.test/metadata\"");
			fail("the test host has no metadata there");
		}
		catch (const OAuthException&)
		{
		}
		assertEqual(static_cast<std::size_t>(1), sessions.targets.size());
		assertEqual(std::string("192.0.2.7:443"), sessions.targets[0]);
		assertEqual(1, names.lookups("other.test"));
	}

	// An address is none to look up.
	names.set("192.0.2.9", {{"127.0.0.1"}});
	sessions.targets.clear();
	{
		OAuthClient client(Poco::URI("https://192.0.2.9/mcp"), params, host.handler());
		try
		{
			client.authorize(401, "Bearer resource_metadata=\"https://192.0.2.9/metadata\"");
			fail("the test host has no metadata there");
		}
		catch (const OAuthException&)
		{
		}
		assertEqual(static_cast<std::size_t>(1), sessions.targets.size());
		assertEqual(std::string("192.0.2.9:443"), sessions.targets[0]);
		assertEqual(0, names.lookups("192.0.2.9"));
	}

	names.set("mcp.test", {{"192.0.2.1"}});
	names.set("as.test", {{"192.0.2.2"}});
	sessions.targets.clear();
	nameHosts(host, "https://mcp.test/mcp", "https://as.test");
	OAuthClient client(Poco::URI("https://mcp.test/mcp"), params, host.handler());
	client.authorize(401, std::string());
	assertEqual(std::string("token-2"), client.accessToken());
	assertEqual(static_cast<std::size_t>(4), sessions.targets.size());
	assertEqual(std::string("192.0.2.1:443"), sessions.targets[0]);
	for (std::size_t i = 1; i < sessions.targets.size(); ++i) assertEqual(std::string("192.0.2.2:443"), sessions.targets[i]);
	assertEqual(1, names.lookups("mcp.test"));
	// One for each of the three requests, one for each of the two endpoints
	// that the metadata names, and one for the authorization URL.
	assertEqual(6, names.lookups("as.test"));
	assertEqual(0, sessions.lookups);
#endif
}


void OAuthTest::testAddressesOfName()
{
#if POCO_OS == POCO_OS_LINUX
	// Of several addresses, all are checked, and the client goes to the one
	// that a SocketAddress for the name has.
	struct Case
	{
		std::vector<std::string> addresses;
		bool allowed;
	};
	const Case cases[] = {
		{{"192.0.2.7", "192.0.2.8"}, true},
		{{"192.0.2.8", "192.0.2.7"}, true},
		{{"2001:db8::7", "192.0.2.7"}, true},
		{{"192.0.2.7", "2001:db8::7"}, true},
		{{"192.0.2.7", "10.0.0.1"}, false},
		{{"192.0.2.7", "2001:db8::7", "::1"}, false}
	};
	for (const Case& c: cases)
	{
		AuthorizationHost host;
		DefaultSessions sessions(host);
		TestResolver names;
		names.set("as.test", {c.addresses});
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		OAuthClient client(Poco::URI(REMOTE_ENDPOINT), params, host.handler());
		try
		{
			client.authorize(401, "Bearer resource_metadata=\"https://as.test/metadata\"");
			fail("the test host has no metadata there");
		}
		catch (const OAuthException&)
		{
		}
		assertEqual(static_cast<std::size_t>(c.allowed ? 1 : 0), sessions.targets.size());
		if (c.allowed) assertEqual(Poco::Net::SocketAddress("as.test", 443).toString(), sessions.targets[0]);
	}
#endif
}


void OAuthTest::testNameNotResolved()
{
#if POCO_OS == POCO_OS_LINUX
	AuthorizationHost host;
	DefaultSessions sessions(host);
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	const std::string challenge("Bearer resource_metadata=\"https://as.test/metadata\"");
	const std::string endpoints[] = {REMOTE_ENDPOINT, "https://as.test/mcp"};
	for (const std::string& endpoint: endpoints)
	{
		// A lookup that gave nothing is not made again: it might give an
		// address that was not checked.
		TestResolver names;
		names.set("as.test", {{}, {"127.0.0.1"}});
		OAuthClient client(Poco::URI(endpoint), params, host.handler());
		try
		{
			client.authorize(401, endpoint == REMOTE_ENDPOINT ? challenge : std::string());
			fail("without an address there is no request");
		}
		catch (const Poco::Net::HostNotFoundException& exc)
		{
			assertMessageEqual("as.test", exc.message());
		}
		assertTrue(sessions.targets.empty());
		assertEqual(1, names.lookups("as.test"));
	}

	// The proxy, or the session of the application, may know the name.
	TestResolver names;
	names.set("as.test", {{}});
	Poco::Net::ProxyConfig proxyConfig;
	proxyConfig.host = "192.0.2.80";
	proxyConfig.port = 8080;
	OAuthClient::Params proxied(params);
	proxied.sessionFactory = [&sessions, &proxyConfig](const Poco::URI& uri) { return sessions.create(uri, proxyConfig); };
	Poco::Net::HTTPSessionFactory::defaultFactory().setProxyConfig(proxyConfig);
	for (const OAuthClient::Params& used: {params, proxied})
	{
		OAuthClient client(Poco::URI(REMOTE_ENDPOINT), used, host.handler());
		try
		{
			client.authorize(401, challenge);
		}
		catch (const OAuthException&)
		{
			// The test host has no metadata there.
		}
	}
	assertEqual(static_cast<std::size_t>(2), sessions.targets.size());
	for (const std::string& target: sessions.targets) assertEqual(std::string("192.0.2.80:8080"), target);
	assertEqual(2, names.lookups("as.test"));
#endif
}


void OAuthTest::testAddressOfFactory()
{
#if POCO_OS == POCO_OS_LINUX
	AuthorizationHost host;
	DefaultSessions sessions(host);
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	const auto targetsOf = [&host, &sessions](const OAuthClient::Params& used)
	{
		sessions.targets.clear();
		OAuthClient client(Poco::URI(REMOTE_ENDPOINT), used, host.handler());
		try
		{
			client.authorize(401, "Bearer resource_metadata=\"https://as.test/metadata\"");
		}
		catch (const OAuthException&)
		{
			// The test host has no metadata there.
		}
		return sessions.targets;
	};
	TestResolver names;

	// The session of an application finds its way by itself.
	names.set("as.test", {{"192.0.2.7"}, {"192.0.2.8"}});
	OAuthClient::Params own(params);
	own.sessionFactory = [&sessions](const Poco::URI& uri) { return sessions.create(uri, Poco::Net::ProxyConfig()); };
	assertTrue(targetsOf(own) == std::vector<std::string>{"192.0.2.8:443"});

	// So does one that the application has the default factory make for
	// another host, or that has a connection.
	names.set("gateway.test", {{"192.0.2.9"}});
	sessions.onCreate = [](Poco::Net::HTTPClientSession& session) { session.setHost("gateway.test"); };
	assertTrue(targetsOf(params) == std::vector<std::string>{"192.0.2.9:443"});
	sessions.onCreate = [](Poco::Net::HTTPClientSession& session)
	{
		Poco::Net::HTTPRequest request(Poco::Net::HTTPRequest::HTTP_GET, "/", Poco::Net::HTTPMessage::HTTP_1_1);
		session.setKeepAlive(true);
		session.sendRequest(request);
	};
	assertTrue(targetsOf(params) == std::vector<std::string>({"192.0.2.8:443", "192.0.2.8:443"}));
#endif
}


void OAuthTest::testLookupDeadline()
{
#if POCO_OS == POCO_OS_LINUX
	AuthorizationHost host;
	DefaultSessions sessions(host);
	TestResolver names;
	names.set("mcp.test", {{"192.0.2.7"}});
	nameHosts(host, "https://mcp.test/mcp", "https://192.0.2.8");
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	params.timeout = SHORT_TIMEOUT;

	// The name service does not answer. Each request ends in its time, and
	// all wait for the same lookup, for the host of the endpoint as for one
	// that the server names.
	names.setDuration(std::chrono::minutes(1));
	const std::string challenges[] = {std::string(), "Bearer resource_metadata=\"https://mcp.test/metadata\""};
	for (const std::string& challenge: challenges)
	{
		OAuthClient hasty(Poco::URI(challenge.empty() ? "https://mcp.test/mcp" : REMOTE_ENDPOINT), params, host.handler());
		const Poco::Clock start;
		try
		{
			hasty.authorize(401, challenge);
			fail("a lookup that does not end in time must end the authorization");
		}
		catch (const Poco::TimeoutException&)
		{
		}
		assertTrue(std::chrono::microseconds(start.elapsed()) >= params.timeout*9/10);
		assertTrue(std::chrono::microseconds(start.elapsed()) <= params.timeout*5);
	}
	assertEqual(1, names.lookups("mcp.test"));
	assertTrue(sessions.targets.empty());

	// The clients that asked are gone when the answer comes, and another one
	// waits for it.
	names.setDuration(std::chrono::milliseconds(700));
	params.timeout = 30s;
	OAuthClient patient(Poco::URI("https://mcp.test/mcp"), params, host.handler());
	patient.authorize(401, std::string());
	assertEqual(std::string("token-1"), patient.accessToken());
#endif
}


void OAuthTest::testLookupInTimeOfRequest()
{
	// The lookup and the answer take less than the timeout each, and more
	// together.
#if POCO_OS == POCO_OS_LINUX
	const std::string address("https://192.0.2.7");
	const std::string name("https://as.test");
	struct Case
	{
		std::string resourceMetadata;
		std::string authorizationServer;
		std::string registrationEndpoint;
		std::string tokenEndpoint;
	};
	const Case cases[] = {
		{name, address, address, address},
		{address, name, address, address},
		{address, address, name, address},
		{address, address, address, name}
	};
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.delay = 100; });
	DefaultSessions sessions(host);
	TestResolver names;
	names.set("as.test", {{"192.0.2.7"}});
	names.setDuration(std::chrono::milliseconds(100));
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	params.timeout = 150ms;
	for (const Case& c: cases)
	{
		nameHosts(host, REMOTE_ENDPOINT, c.authorizationServer);
		host.set([&c, &address](Settings& settings)
		{
			settings.authorizationEndpoint = address + "/authorize";
			settings.registrationEndpoint = c.registrationEndpoint + "/register";
			settings.tokenEndpoint = c.tokenEndpoint + "/token";
		});
		OAuthClient client(Poco::URI(REMOTE_ENDPOINT), params, host.handler());
		try
		{
			client.authorize(401, "Bearer resource_metadata=\"" + c.resourceMetadata + "/.well-known/oauth-protected-resource/mcp\"");
			fail("a request that does not end in time must end the authorization");
		}
		catch (const Poco::TimeoutException&)
		{
		}
	}
#endif
}


void OAuthTest::testTimeOfEachRequest()
{
	// Each request of an authorization has the whole timeout, also after a
	// URL without metadata or a registration that was refused.
	constexpr int DELAY = 400;
	AuthorizationHost host;
	nameHosts(host, "https://192.0.2.1/mcp", "https://192.0.2.2");
	host.set([](Settings& settings)
	{
		settings.delay = DELAY;
		settings.resourceMetadataPaths = {"/.well-known/oauth-protected-resource"};
		settings.metadataPaths = {"/.well-known/openid-configuration"};
		settings.scopedRegistrationStatus = 400;
	});
	DefaultSessions sessions(host);
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	OAuthClient client(Poco::URI("https://192.0.2.1/mcp"), params, host.handler());
	client.authorize(401, "Bearer scope=\"read\"");
	// Two for the metadata of each server, two for the registration, and one
	// for the token.
	assertEqual(static_cast<std::size_t>(7), sessions.timeouts.size());
	const Poco::Timespan least = Poco::Timespan(params.timeout) - Poco::Timespan(0, DELAY*1000);
	for (const Poco::Timespan& timeout: sessions.timeouts) assertTrue(timeout > least);
}


void OAuthTest::testLocalHostWithoutProxy()
{
	AuthorizationHost host;
	Poco::Net::ServerSocket proxy(Poco::Net::SocketAddress("127.0.0.1", 0));
	const Poco::UInt16 proxyPort = proxy.address().port();
	OAuthClient::Params params;
	params.timeout = 2s;
	params.sessionFactory = [proxyPort](const Poco::URI& uri)
	{
		auto pSession = std::make_unique<Poco::Net::HTTPClientSession>(uri.getHost(), uri.getPort());
		pSession->setProxy("127.0.0.1", proxyPort);
		return pSession;
	};
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth(params));
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
		assertEqual(static_cast<std::size_t>(1), host.tokenRequests.size());
	}
	// The connections the proxy has not accepted wait in its backlog.
	assertFalse(proxy.poll(Poco::Timespan(0), Poco::Net::Socket::SELECT_READ));
}


void OAuthTest::testSessionConnectedByFactory()
{
	// A session the factory connected to the local host is used as it is.
	AuthorizationHost host;
	int created = 0;
	OAuthClient::Params params;
	params.sessionFactory = [&created](const Poco::URI& uri)
	{
		++created;
		Poco::Net::StreamSocket socket(Poco::Net::SocketAddress(uri.getHost(), uri.getPort()));
		return std::make_unique<Poco::Net::HTTPClientSession>(socket);
	};
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth(params));
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	assertTrue(created > 0);
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(1), host.tokenRequests.size());
}


void OAuthTest::testRefreshTokenStaysWithItsIssuer()
{
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.refreshTokens = true; });
	const std::shared_ptr<OAuthClient> pFirst = host.oauth();
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pFirst);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());

	// Tokens that come back without the authorization server that issued
	// them: the refresh token is shown to none.
	OAuthClient::Tokens tokens = pFirst->tokens();
	tokens.issuer.clear();
	const std::shared_ptr<OAuthClient> pSecond = host.oauth();
	pSecond->setTokens(tokens);
	HTTPClient later{Poco::URI(host.endpoint())};
	later.setOAuthClient(pSecond);
	host.revoke("token-1");
	assertEqual(static_cast<std::size_t>(1), later.listTools().size());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(2), host.tokenRequests.size());
	assertEqual(std::string("authorization_code"), host.tokenRequests[1]["grant_type"]);
	assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
}


void OAuthTest::testRefreshFailures()
{
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.refreshTokens = true; });
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());

	// A token endpoint that is out of order for a moment ends the request,
	// and leaves the refresh token as good as it was: the user is not asked.
	host.revoke("token-1");
	for (const int status: {503, 429, 408})
	{
		host.set([status](Settings& settings) { settings.tokenStatus = status; });
		try
		{
			static_cast<void>(client.listTools());
			fail("a token endpoint that is out of order must end the request");
		}
		catch (const OAuthException&)
		{
		}
		assertEqual(std::string("refresh-1"), pOAuth->tokens().refreshToken);
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}
	host.set([](Settings& settings) { settings.tokenStatus = 0; });
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
		assertEqual(std::string("refresh_token"), host.tokenRequests.back()["grant_type"]);
	}

	// A token the server refuses although the refresh just got it: another
	// refresh would get one like it, so the user is asked.
	host.revoke(pOAuth->accessToken());
	host.set([](Settings& settings) { settings.refusesRefreshed = true; });
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
		const std::size_t count = host.tokenRequests.size();
		assertEqual(std::string("refresh_token"), host.tokenRequests[count - 2]["grant_type"]);
		assertEqual(std::string("authorization_code"), host.tokenRequests[count - 1]["grant_type"]);
	}

	// Tokens the application gives the client are not known to be refused,
	// whatever the client made of a token like them before.
	host.set([](Settings& settings) { settings.refusesRefreshed = false; });
	const std::string challenge = "Bearer scope=\"read\"";
	pOAuth->authorize(401, challenge, pOAuth->accessToken());
	const OAuthClient::Tokens refreshed = pOAuth->tokens();
	pOAuth->setTokens(refreshed);
	pOAuth->authorize(401, challenge, refreshed.accessToken);
	assertTrue(pOAuth->accessToken() != refreshed.accessToken);
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
	}

	// An authorization server that refuses the refresh for any reason of
	// its own would refuse it again: the refresh token goes, and the user
	// is asked.
	struct Case
	{
		int status;
		std::string error;
	};
	const Case cases[] = {
		{400, "invalid_scope"},
		{400, "unauthorized_client"},
		{400, "invalid_target"},
		{403, "invalid_grant"},
		{403, "access_denied"},
		{403, "mfa_required"},
		{200, "invalid_grant"},
		{200, "bad_refresh_token"},
		{401, "invalid_client"}
	};
	std::size_t authorizations = 2;
	for (const Case& testCase: cases)
	{
		host.revoke(pOAuth->accessToken());
		host.set([&testCase](Settings& settings)
		{
			settings.refreshFails = true;
			settings.refreshStatus = testCase.status;
			settings.refreshError = testCase.error;
		});
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		host.set([](Settings& settings) { settings.refreshFails = false; });
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(++authorizations, host.authorizations.size());
		const std::size_t count = host.tokenRequests.size();
		assertEqual(std::string("refresh_token"), host.tokenRequests[count - 2]["grant_type"]);
		assertEqual(std::string("authorization_code"), host.tokenRequests[count - 1]["grant_type"]);
	}
}


void OAuthTest::testRefreshTokenKept()
{
	// Answers of the token endpoint, or of a gateway before it, that say
	// nothing about the refresh token: they end the request and ask nobody,
	// and the next request gets its token with it.
	struct Case
	{
		int status;
		std::string answer;
	};
	const Case cases[] = {
		{200, "{\"error\":\"temporarily_unavailable\"}"},
		{200, "{\"error\":\"server_error\"}"},
		{200, "{\"error\":\"slow_down\"}"},
		{200, "{\"ok\":false,\"error\":\"internal_error\"}"},
		{200, "{\"ok\":false,\"error\":\"fatal_error\"}"},
		{200, "{\"ok\":false,\"error\":\"service_unavailable\"}"},
		{200, "{\"ok\":false,\"error\":\"request_timeout\"}"},
		{200, "{\"ok\":false,\"error\":\"ratelimited\"}"},
		{200, "<html>Maintenance</html>"},
		{400, "{\"error\":\"temporarily_unavailable\"}"},
		{400, "{\"error\":\"too_many_requests\"}"},
		{403, "<html>Request blocked</html>"},
		{403, "{\"error\":\"Forbidden\"}"},
		{403, "{\"error\":\"access from this IP has been disallowed\"}"},
		{403, "{\"error\":\"rate_limit_exceeded\"}"},
		{403, "{\"error\":\"quota_exceeded\"}"},
		{404, "<html>Not Found</html>"},
		{404, "{\"status\":404,\"error\":\"Not Found\"}"},
		{429, "{\"error\":\"invalid_grant\"}"},
		{500, "{\"error\":\"invalid_grant\"}"}
	};
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.refreshTokens = true; });
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	for (const Case& testCase: cases)
	{
		const std::string refreshToken = pOAuth->tokens().refreshToken;
		host.revoke(pOAuth->accessToken());
		host.set([&testCase](Settings& settings)
		{
			settings.tokenStatus = testCase.status;
			settings.tokenAnswer = testCase.answer;
		});
		try
		{
			static_cast<void>(client.listTools());
			fail("a refresh without an answer must end the request: " + testCase.answer);
		}
		catch (const OAuthException&)
		{
		}
		assertEqual(refreshToken, pOAuth->tokens().refreshToken);
		host.set([](Settings& settings) { settings.tokenStatus = 0; });
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(refreshToken, host.tokenRequests.back()["refresh_token"]);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}
}


void OAuthTest::testRefreshBlocked()
{
	// A 403 that does not say whether it refuses the refresh token ends the
	// first authorization, as a gateway may have sent it. The client takes it
	// for a refusal when the next authorization gets it again.
	const std::string challenge("Bearer scope=\"read\"");
	for (const std::string& error: {std::string(), std::string("Forbidden"), std::string("access from this IP has been disallowed")})
	{
		AuthorizationHost host;
		host.set([&error](Settings& settings)
		{
			settings.refreshTokens = true;
			settings.refreshStatus = 403;
			settings.refreshError = error;
		});
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		assertTrue(served(client));

		// A refresh that succeeds in between, with the same refresh token or
		// with another, has the count begin again.
		for (int i = 0; i < 2; ++i)
		{
			host.revoke(pOAuth->accessToken());
			host.set([](Settings& settings) { settings.refreshFails = true; });
			assertFalse(served(client));
			host.set([](Settings& settings) { settings.refreshFails = false; });
			assertTrue(served(client));
			host.set([](Settings& settings) { settings.refreshTokens = false; });
		}
		{
			Poco::FastMutex::ScopedLock lock(host.mutex);
			assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
		}

		// So do tokens that the application gives the client.
		host.set([](Settings& settings)
		{
			settings.refreshFails = true;
			settings.refreshTokens = true;
		});
		host.revoke(pOAuth->accessToken());
		assertFalse(served(client));
		pOAuth->setTokens(pOAuth->tokens());
		assertFalse(served(client));
		assertEqual(std::string("refresh-2"), pOAuth->tokens().refreshToken);

		assertTrue(served(client));
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
		assertEqual(1, host.registrations);
		assertTrue(pOAuth->tokens().refreshToken != "refresh-2");
	}

	// A server that says that the trouble passes is waited for.
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host);
	host.set([](Settings& settings)
	{
		settings.refreshFails = true;
		settings.refreshStatus = 403;
		settings.refreshError = "rate_limit_exceeded";
	});
	for (int i = 0; i < 3; ++i)
	{
		try
		{
			pOAuth->authorize(401, challenge);
			fail("a refresh without an answer must end the authorization");
		}
		catch (const OAuthException&)
		{
		}
	}
	assertEqual(std::string("refresh-1"), pOAuth->tokens().refreshToken);
}


void OAuthTest::testRenewalBlocked()
{
	// The renewal before a request does not count: the authorization after it
	// is the first to get the 403, and does not ask the user.
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host);
	host.set([](Settings& settings)
	{
		settings.refreshFails = true;
		settings.refreshStatus = 403;
		settings.refreshError.clear();
	});
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	assertFalse(served(client));
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(3), host.tokenRequests.size());
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}
	assertEqual(std::string("refresh-1"), pOAuth->tokens().refreshToken);
	assertTrue(served(client));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
}


void OAuthTest::testRefreshBlockedInBetween()
{
	// Any other answer to a refresh has the count begin again, also one to a
	// renewal.
	const std::string challenge("Bearer scope=\"read\"");
	struct Case
	{
		int status;
		std::string answer;
		bool renewal;
	};
	const Case cases[] = {
		{503, "{\"error\":\"temporarily_unavailable\"}", false},
		{503, "", true},
		{403, "{\"error\":\"rate_limit_exceeded\"}", false},
		{200, "<html></html>", false},
		{200, "{\"token_type\":\"Bearer\"}", false}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host);
		host.set([](Settings& settings)
		{
			settings.refreshFails = true;
			settings.refreshStatus = 403;
			settings.refreshError.clear();
		});
		const auto isBlocked = [&pOAuth, &challenge]()
		{
			try
			{
				pOAuth->authorize(401, challenge);
				return false;
			}
			catch (const OAuthException&)
			{
				return true;
			}
		};
		assertTrue(isBlocked());
		host.set([&testCase](Settings& settings)
		{
			settings.tokenStatus = testCase.status;
			settings.tokenAnswer = testCase.answer;
		});
		if (testCase.renewal) pOAuth->renew();
		else assertTrue(isBlocked());
		host.set([](Settings& settings) { settings.tokenStatus = 0; });
		assertTrue(isBlocked());
		assertEqual(std::string("refresh-1"), pOAuth->tokens().refreshToken);
		{
			Poco::FastMutex::ScopedLock lock(host.mutex);
			assertEqual(static_cast<std::size_t>(4), host.tokenRequests.size());
			assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
		}
		assertFalse(isBlocked());
		assertEqual(std::string("token-2"), pOAuth->accessToken());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
	}
}


void OAuthTest::testConcurrentRefreshesBlocked()
{
	// Two requests at a time get the 403, one after the other: the second
	// began before the answer to the first, and does not ask the user either.
	// One that comes too late does, so the test tries once more then, and
	// gives it more time.
	constexpr int ATTEMPTS = 20;
	for (int attempt = 0; attempt < ATTEMPTS; ++attempt)
	{
		const Refreshes refreshes = refreshAtOnce(false, 10*attempt);
		if (refreshes.signIns > 1) continue;
		assertEqual(2, refreshes.failures);
		assertEqual(static_cast<std::size_t>(3), refreshes.tokenRequests);
		assertEqual(std::string("refresh-1"), refreshes.refreshToken);
		return;
	}
	fail("a request that waits for another must not count its answer");
}


void OAuthTest::testConcurrentRefreshBlockedAfterSignIn()
{
	// Two requests at a time after a 403. The first gets another and has the
	// user sign in, who gets the same access token and another refresh token.
	// The 403 for that is its first, also for the second request, which began
	// before the sign-in. If that comes too late, it is so all the same.
	for (const int milliseconds: {1, 20, 100})
	{
		const Refreshes refreshes = refreshAtOnce(true, milliseconds);
		assertEqual(1, refreshes.failures);
		assertEqual(static_cast<std::size_t>(2), refreshes.signIns);
		assertEqual(static_cast<std::size_t>(5), refreshes.tokenRequests);
		assertEqual(std::string("refresh-2"), refreshes.refreshToken);
	}
}


void OAuthTest::testCodeRefused()
{
	// The exception says why the authorization server did not take the code.
	for (const int status: {400, 200})
	{
		AuthorizationHost host;
		host.set([status](Settings& settings)
		{
			settings.tokenStatus = status;
			settings.tokenAnswer = "{\"error\":\"bad_verification_code\",\"error_description\":\"The code has expired.\"}";
		});
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		try
		{
			pOAuth->authorize(401, "Bearer scope=\"read\"");
			fail("a code the authorization server refuses must end the authorization");
		}
		catch (const OAuthException& exc)
		{
			assertTrue(exc.displayText().find("bad_verification_code") != std::string::npos);
			assertTrue(exc.displayText().find("The code has expired.") != std::string::npos);
		}
		assertEqual(std::string(""), pOAuth->tokens().accessToken);
	}
}


void OAuthTest::testRequestsRefusedAtOnce()
{
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	const std::string challenge = "Bearer scope=\"read\"";

	// Two requests went out without a token and were both refused: the
	// second finds the token the first one got, and asks nobody.
	pOAuth->authorize(401, challenge, "");
	const std::string token = pOAuth->accessToken();
	assertEqual(std::string("token-1"), token);
	pOAuth->authorize(401, challenge, "");
	pOAuth->authorize(401, challenge, "an older token");
	assertEqual(token, pOAuth->accessToken());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}

	// The token the client has is the one that was refused: it gets another.
	pOAuth->authorize(401, challenge, token);
	assertEqual(std::string("token-2"), pOAuth->accessToken());
	// A token of too small a scope is no matter of who came first.
	const std::string wider = "Bearer error=\"insufficient_scope\", scope=\"write\"";
	pOAuth->authorize(403, wider, "an older token");
	assertEqual(std::string("token-3"), pOAuth->accessToken());
	assertEqual(std::string("read write"), pOAuth->tokens().scope);
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(3), host.authorizations.size());
	}

	// It is, once the token of the first has the scopes the second lacked:
	// the user is not asked a second time for the same.
	pOAuth->authorize(403, wider, "token-2");
	pOAuth->authorize(403, "Bearer error=\"insufficient_scope\"", "token-2");
	assertEqual(std::string("token-3"), pOAuth->accessToken());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(3), host.authorizations.size());
	}
	// The token that has the scopes is the one refused: nobody came first.
	pOAuth->authorize(403, wider, "token-3");
	assertEqual(std::string("token-4"), pOAuth->accessToken());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(4), host.authorizations.size());
}


void OAuthTest::testExpiry()
{
	struct Case
	{
		std::string expiresIn;
		bool expiring;
	};
	const Case cases[] = {
		{"3600", true},
		// A lifetime beyond belief is the longest the client believes.
		{"99999999999999", true},
		{"9223372036854775807", true},
		// More than a signed number holds.
		{"9223372036854775808", true},
		{"18446744073709551615", true},
		// What is no number of seconds a token could live says nothing.
		{"0", false},
		{"-5", false},
		{"1.5", false},
		{"1e300", false},
		{"\"60\"", false},
		{"true", false},
		{"null", false},
		{"[60]", false}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&testCase](Settings& settings) { settings.expiresInText = testCase.expiresIn; });
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		const OAuthClient::Tokens tokens = pOAuth->tokens();
		assertEqual(std::string("token-1"), tokens.accessToken);
		assertEqual(testCase.expiring, tokens.expiring);
		if (tokens.expiring)
		{
			const Poco::Timestamp latest = Poco::Timestamp() + Poco::Timespan(OAuthClient::MAX_EXPIRES + std::chrono::seconds(1));
			assertTrue(tokens.expires <= latest);
			assertTrue(tokens.expires > Poco::Timestamp());
		}
	}

	// A token issued with a lifetime of zero is sent like one without.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.expiresInText = "0"; });
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth());
	assertTrue(served(client));
	assertTrue(served(client));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
}


void OAuthTest::testRequestDeadline()
{
	// Each byte comes within the read timeout; the request timeout still ends
	// it, also on a socket that the session has only when it is connected.
	OAuthClient::Params params;
	params.timeout = SHORT_TIMEOUT;
	OAuthClient::Params tunnelled(params);
	tunnelled.sessionFactory = [](const Poco::URI& uri) { return std::make_unique<SlowSession>(uri, SlowSession::Step::TUNNEL); };
	for (const OAuthClient::Params& used: {params, tunnelled})
	{
		// The host ends with its client. It would go on writing to the closed
		// connection, and the ASan of GCC 15 unblocks SIGPIPE in a thread that
		// ends.
		AuthorizationHost host;
		host.set([](Settings& settings) { settings.trickles = true; });
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth(used);
		const Poco::Clock start;
		try
		{
			pOAuth->authorize(401, "Bearer scope=\"read\"");
			fail("metadata that does not come in time must end the authorization");
		}
		catch (const Poco::TimeoutException& exc)
		{
			assertMessageEqual("No answer to a request of the authorization within the timeout: 127.0.0.1", exc.message());
		}
		const Poco::Clock::ClockDiff elapsed = start.elapsed();
		assertTrue(std::chrono::microseconds(elapsed) >= params.timeout*9/10);
		assertTrue(std::chrono::microseconds(elapsed) <= params.timeout*5);
	}
}


void OAuthTest::testSilentHost()
{
	// The host takes the request and sends nothing. The exception names it,
	// also if the socket gives up before the time of the request is over, or
	// if that is over before the host is looked up or the session is there.
	struct Case
	{
		std::string host;
		OAuthClient::Params params;
	};
	const Poco::Net::ServerSocket host(Poco::Net::SocketAddress("127.0.0.1", 0));
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	params.timeout = 300ms;
	OAuthClient::Params hasty(params);
	hasty.sessionFactory = [](const Poco::URI& uri) { return std::make_unique<SlowSession>(uri, SlowSession::Step::ANSWER); };
	OAuthClient::Params late(params);
	late.sessionFactory = [&params](const Poco::URI& uri)
	{
		Poco::Thread::sleep(static_cast<long>(2*params.timeout.count()));
		return std::make_unique<Poco::Net::HTTPClientSession>(uri.getHost(), uri.getPort());
	};
	OAuthClient::Params timeless(params);
	timeless.timeout = 0ms;
	const Case cases[] = {{"localhost", timeless}, {"127.0.0.1", params}, {"127.0.0.1", hasty}, {"127.0.0.1", late}};
	for (const Case& testCase: cases)
	{
		OAuthClient oauth(Poco::URI("http://" + testCase.host + ":" + std::to_string(host.address().port()) + "/mcp"), testCase.params, [](const std::string&) { return std::string(); });
		try
		{
			oauth.authorize(401, std::string());
			fail("a host that sends nothing must end the authorization");
		}
		catch (const Poco::TimeoutException& exc)
		{
			assertMessageEqual("No answer to a request of the authorization within the timeout: " + testCase.host, exc.message());
		}
	}
}


void OAuthTest::testHandshakeDeadline()
{
	// The host does not answer the TLS handshake, for which the session has
	// more time than there is for the request.
#if defined(POCO_AI_MCP_HTTP_TEST_NETSSL)
	const Poco::Net::ServerSocket host(Poco::Net::SocketAddress("127.0.0.1", 0));
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	params.timeout = SHORT_TIMEOUT;
	params.sessionFactory = [](const Poco::URI& uri) { return std::make_unique<PatientSession>(uri); };
	OAuthClient oauth(Poco::URI("https://" + host.address().toString() + "/mcp"), params, [](const std::string&) { return std::string(); });
	const Poco::Clock start;
	try
	{
		oauth.authorize(401, std::string());
		fail("a handshake that does not end in time must end the authorization");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	const Poco::Clock::ClockDiff elapsed = start.elapsed();
	assertTrue(std::chrono::microseconds(elapsed) >= params.timeout*9/10);
	assertTrue(std::chrono::microseconds(elapsed) <= params.timeout*5);
#endif
}


void OAuthTest::testLateRequest()
{
	// The time is over when the session has found the token endpoint: the
	// code stays with the client, as nobody waits for the tokens.
	AuthorizationHost host;
	std::string sent;
	OAuthClient::Params params;
	params.timeout = MIXED_TIMEOUT;
	params.sessionFactory = [&sent](const Poco::URI& uri)
	{
		const SlowSession::Step step = uri.getPath() == "/token" ? SlowSession::Step::LOOKUP : SlowSession::Step::NONE;
		return std::make_unique<SlowSession>(uri, step, &sent);
	};
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth(params);
	try
	{
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		fail("a request that is late must end the authorization");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	assertTrue(sent.find("POST /register") != std::string::npos);
	assertTrue(sent.find("POST /token") == std::string::npos);
}


void OAuthTest::testEndOfConnectionDeadline()
{
	// The host leaves the end of the connection to the client, which waits
	// for the host: the time of the request ends that, too, and the answer
	// is good.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.keepsConnection = true; });
	OAuthClient::Params params;
	params.timeout = MIXED_TIMEOUT;
	params.sessionFactory = [](const Poco::URI& uri) { return std::make_unique<SlowSession>(uri, SlowSession::Step::END); };
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth(params);
	const Poco::Clock start;
	pOAuth->authorize(401, "Bearer scope=\"read\"");
	const Poco::Clock::ClockDiff elapsed = start.elapsed();
	assertEqual(std::string("token-1"), pOAuth->accessToken());
	// The metadata of both servers.
	constexpr int REQUESTS = 2;
	assertTrue(std::chrono::microseconds(elapsed) >= REQUESTS*params.timeout*9/10);
	assertTrue(std::chrono::microseconds(elapsed) <= REQUESTS*params.timeout*5);
}


void OAuthTest::testLongestTimeout()
{
	// It ends neither an authorization nor a renewal.
	AuthorizationHost host;
	OAuthClient::Params params;
	params.timeout = std::chrono::milliseconds::max();
	const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host, params);
	pOAuth->renew();
	assertEqual(std::string("token-2"), pOAuth->accessToken());

	// Nor the lookup of a host.
#if POCO_OS == POCO_OS_LINUX
	AuthorizationHost remote;
	DefaultSessions sessions(remote);
	TestResolver names;
	names.set("mcp.test", {{"192.0.2.7"}});
	names.setDuration(100ms);
	nameHosts(remote, "https://mcp.test/mcp", "https://192.0.2.8");
	params.redirectURI = REDIRECT;
	OAuthClient client(Poco::URI("https://mcp.test/mcp"), params, remote.handler());
	client.authorize(401, std::string());
	assertEqual(std::string("token-1"), client.accessToken());
#endif
}


void OAuthTest::testServerChange()
{
	AuthorizationHost host;
	host.set([&](Settings& settings) { settings.refreshTokens = true; });
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	assertEqual(host.base(), pOAuth->tokens().issuer);

	// The server moves to another authorization server: the tokens and the
	// client id of the old one are of no use with it, and are not sent to it.
	host.revoke("token-1");
	host.set([](Settings& settings)
	{
		settings.issuerPath = "/moved";
		settings.metadataPaths = {"/.well-known/oauth-authorization-server/moved"};
	});
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	assertEqual(host.base() + "/moved", pOAuth->tokens().issuer);
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(2, host.registrations);
	assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
	assertEqual(std::string("dynamic-2"), host.authorizations[1]["client_id"]);
	assertEqual(static_cast<std::size_t>(2), host.tokenRequests.size());
	assertEqual(std::string("authorization_code"), host.tokenRequests[1]["grant_type"]);
}


void OAuthTest::testTokensKept()
{
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pFirst = host.oauth();
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pFirst);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	const OAuthClient::Tokens tokens = pFirst->tokens();
	assertEqual(std::string("token-1"), tokens.accessToken);
	assertEqual(std::string("read"), tokens.scope);
	assertTrue(!tokens.expiring);

	// An application keeps the tokens, and gives them to a client of a
	// later run, which asks nobody.
	const std::shared_ptr<OAuthClient> pSecond = host.oauth();
	assertEqual(std::string(""), pSecond->accessToken());
	pSecond->setTokens(tokens);
	HTTPClient later{Poco::URI(host.endpoint())};
	later.setOAuthClient(pSecond);
	assertEqual(static_cast<std::size_t>(1), later.listTools().size());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}

	// A client that forgets its tokens asks again, and registers again.
	pSecond->forget();
	assertEqual(std::string(""), pSecond->accessToken());
	assertEqual(std::string(""), pSecond->tokens().accessToken);
	assertEqual(static_cast<std::size_t>(1), later.listTools().size());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(2), host.authorizations.size());

	// A client without an OAuth client sends no token.
	later.setOAuthClient(nullptr);
}


void OAuthTest::testParamsRefused()
{
	const auto handler = [](const std::string&) { return std::string(); };
	const Poco::URI endpoint("https://mcp.example.com/mcp");
	struct Case
	{
		std::string redirectURI;
		std::string clientMetadataURL;
	};
	const Case refusedCases[] = {
		{"", ""},
		{"http://example.com/callback", ""},
		{"ftp://127.0.0.1/callback", ""},
		{"not a url %", ""},
		{REDIRECT, "http://client.example.com/metadata.json"},
		{REDIRECT, "https://client.example.com"},
		{REDIRECT, "https://client.example.com/"}
	};
	for (const Case& refusedCase: refusedCases)
	{
		OAuthClient::Params params;
		params.redirectURI = refusedCase.redirectURI;
		params.clientMetadataURL = refusedCase.clientMetadataURL;
		try
		{
			const OAuthClient client(endpoint, params, handler);
			fail("params that are not good must be refused: " + refusedCase.redirectURI + " " + refusedCase.clientMetadataURL);
		}
		catch (const Poco::InvalidArgumentException&)
		{
		}
	}
	const std::string accepted[] = {REDIRECT, "http://localhost:8123/cb", "http://[::1]:8123/cb", "https://app.example.com/callback"};
	for (const std::string& redirectURI: accepted)
	{
		OAuthClient::Params params;
		params.redirectURI = redirectURI;
		params.clientMetadataURL = METADATA_URL;
		const OAuthClient client(endpoint, params, handler);
		assertEqual(std::string(""), client.accessToken());
	}
	try
	{
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		const OAuthClient client(endpoint, params, OAuthClient::AuthorizationHandler());
		fail("a client without a handler must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}

	// A token is not sent in the clear, nor to another endpoint than the
	// one it is for.
	const std::string endpoints[] = {"http://mcp.example.com/mcp", "ftp://mcp.example.com/mcp", "/mcp"};
	for (const std::string& insecure: endpoints)
	{
		try
		{
			OAuthClient::Params params;
			params.redirectURI = REDIRECT;
			const OAuthClient client(Poco::URI(insecure), params, handler);
			fail("an endpoint that is not secure must be refused: " + insecure);
		}
		catch (const Poco::InvalidArgumentException&)
		{
		}
	}
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	const std::shared_ptr<OAuthClient> pOAuth = std::make_shared<OAuthClient>(endpoint, params, handler);
	assertTrue(pOAuth->endpoint() == endpoint);
	HTTPClient same(endpoint);
	same.setOAuthClient(pOAuth);
	HTTPClient other{Poco::URI("https://mcp.example.com/other")};
	try
	{
		other.setOAuthClient(pOAuth);
		fail("an OAuth client of another endpoint must be refused");
	}
	catch (const Poco::InvalidArgumentException&)
	{
	}
}


void OAuthTest::testWithoutOAuthClient()
{
	// A client without an OAuth client takes the answer of the server as it
	// is, and asks nobody.
	AuthorizationHost host;
	HTTPClient client{Poco::URI(host.endpoint())};
	try
	{
		static_cast<void>(client.listTools());
		fail("a request without a token must throw");
	}
	catch (const Poco::Net::HTTPException&)
	{
	}
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertTrue(host.fetched.empty());
	assertEqual(static_cast<std::size_t>(1), host.bearers.size());
}


void OAuthTest::testClientForgotten()
{
	// The token endpoint knows the client no more, which registered itself.
	// Some servers say unauthorized_client then.
	for (const std::string error: {"invalid_client", "unauthorized_client"})
	{
		AuthorizationHost host;
		host.set([&error](Settings& settings)
		{
			settings.refreshTokens = true;
			settings.unknownClientError = error;
		});
		std::atomic<bool> forgets{false};
		host.onToken = [&host, &forgets]()
		{
			if (forgets) host.forgetClient("dynamic-2");
		};
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		assertEqual(std::string("dynamic-1"), pOAuth->registeredClient().clientId);

		// The refresh fails, the client registers again and the user is
		// asked, all within the one request.
		host.forgetClient("dynamic-1");
		host.revoke("token-1");
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		assertEqual(std::string("dynamic-2"), pOAuth->registeredClient().clientId);
		{
			Poco::FastMutex::ScopedLock lock(host.mutex);
			assertEqual(2, host.registrations);
			assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
			assertEqual(std::string("dynamic-2"), host.authorizations[1]["client_id"]);
			assertEqual(std::string("refresh_token"), host.tokenRequests[1]["grant_type"]);
			assertEqual(std::string("authorization_code"), host.tokenRequests[2]["grant_type"]);
			assertEqual(std::string("dynamic-2"), host.tokenRequests[2]["client_id"]);
		}

		// Where the client learns of it when it trades the code, that
		// authorization fails, and the next one registers again.
		pOAuth->setTokens(OAuthClient::Tokens());
		forgets = true;
		try
		{
			static_cast<void>(client.listTools());
			fail("a client the authorization server knows no more must get no token");
		}
		catch (const OAuthException&)
		{
		}
		assertEqual(std::string(""), pOAuth->registeredClient().clientId);
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		assertEqual(std::string("dynamic-3"), pOAuth->registeredClient().clientId);
	}
}


void OAuthTest::testClientUnknownInBrowser()
{
	// The authorization server shows the user an error page for a client id
	// it does not know, and does not send the browser back. Whatever the
	// handler makes of that, the next authorization registers the client
	// again.
	const OAuthClient::AuthorizationHandler failures[] = {
		[](const std::string&) -> std::string { throw Poco::TimeoutException("the browser did not come back"); },
		[](const std::string& url) { return url; },
		[](const std::string&) { return std::string(); }
	};
	for (const OAuthClient::AuthorizationHandler& failure: failures)
	{
		AuthorizationHost host;
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		const OAuthClient::AuthorizationHandler handler = [&host, &failure](const std::string& url)
		{
			try
			{
				return host.authorize(url);
			}
			catch (const Poco::TimeoutException&)
			{
				return failure(url);
			}
		};
		const std::shared_ptr<OAuthClient> pOAuth = std::make_shared<OAuthClient>(Poco::URI(host.endpoint()), params, handler);
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		assertTrue(served(client));
		host.forgetClient("dynamic-1");
		host.revoke("token-1");
		assertFalse(served(client));
		assertTrue(served(client));
		assertEqual(std::string("dynamic-2"), pOAuth->registeredClient().clientId);

		// The same for a client id the application gives back in a later run.
		OAuthClient::Registration kept;
		kept.issuer = host.issuer();
		kept.clientId = "dynamic-1";
		const std::shared_ptr<OAuthClient> pLater = std::make_shared<OAuthClient>(Poco::URI(host.endpoint()), params, handler);
		pLater->setRegisteredClient(kept);
		HTTPClient later{Poco::URI(host.endpoint())};
		later.setOAuthClient(pLater);
		assertFalse(served(later));
		assertTrue(served(later));
		assertEqual(std::string("dynamic-3"), pLater->registeredClient().clientId);
	}

	// A client the application registered is not the client's to replace.
	AuthorizationHost host;
	OAuthClient::Params params;
	params.registrations.push_back(OAuthClient::Registration{host.issuer(), "known", "", ""});
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth(params));
	assertFalse(served(client));
	assertFalse(served(client));
	host.addClient("known");
	assertTrue(served(client));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertTrue(host.registrationRequests.empty());
}


void OAuthTest::testBrowserClosed()
{
	// A user who closes the browser costs one more registration. Where the
	// server refuses that one, the client id is still good.
	struct Case
	{
		int registrationStatus;
		std::string clientId;
	};
	const Case cases[] = {
		{0, "dynamic-2"},
		{403, "dynamic-1"},
		{503, "dynamic-1"}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		bool closed = true;
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		const std::shared_ptr<OAuthClient> pOAuth = std::make_shared<OAuthClient>(Poco::URI(host.endpoint()), params, [&host, &closed](const std::string& url)
		{
			if (closed) throw Poco::TimeoutException("the browser did not come back");
			return host.authorize(url);
		});
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		assertFalse(served(client));
		assertEqual(std::string("dynamic-1"), pOAuth->registeredClient().clientId);
		closed = false;
		host.set([&testCase](Settings& settings) { settings.registrationStatus = testCase.registrationStatus; });
		assertTrue(served(client));
		assertEqual(testCase.clientId, pOAuth->registeredClient().clientId);

		// The user came back: the client id is good for the next time.
		host.revoke("token-1");
		assertTrue(served(client));
		assertEqual(testCase.clientId, pOAuth->registeredClient().clientId);
	}

	// A client id the application gives the client is as good as it says.
	AuthorizationHost known;
	known.addClient("kept");
	bool closes = true;
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	OAuthClient oauth(Poco::URI(known.endpoint()), params, [&known, &closes](const std::string& url)
	{
		if (closes) throw Poco::TimeoutException("the browser did not come back");
		return known.authorize(url);
	});
	try
	{
		oauth.authorize(401, "Bearer scope=\"read\"");
		fail("the browser did not come back");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	closes = false;
	oauth.setRegisteredClient(OAuthClient::Registration{known.issuer(), "kept", "", "", "read"});
	oauth.authorize(401, "Bearer scope=\"read\"");
	assertEqual(std::string("kept"), oauth.registeredClient().clientId);

	// An answer that refuses the authorization is one of a server that knows
	// the client id.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.redirectError = "access_denied"; });
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth());
	assertFalse(served(client));
	host.set([](Settings& settings) { settings.redirectError.clear(); });
	assertTrue(served(client));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(1, host.registrations);
}


void OAuthTest::testStepUpDeclined()
{
	// A user who is signed in closes the browser when a request needs a
	// wider scope: the client keeps its id, as its refresh token is good for
	// no other, until the user accepts.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.refreshTokens = true; });
	bool declines = false;
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	const std::shared_ptr<OAuthClient> pOAuth = std::make_shared<OAuthClient>(Poco::URI(host.endpoint()), params, [&host, &declines](const std::string& url)
	{
		if (declines) throw Poco::TimeoutException("the browser did not come back");
		return host.authorize(url);
	});
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	assertTrue(served(client));
	declines = true;
	host.set([](Settings& settings) { settings.requiredScope = "write"; });
	assertFalse(served(client));
	assertFalse(served(client));

	host.set([](Settings& settings) { settings.requiredScope.clear(); });
	host.revoke("token-1");
	assertTrue(served(client));
	assertEqual(std::string("dynamic-1"), pOAuth->registeredClient().clientId);
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(std::string("refresh_token"), host.tokenRequests.back()["grant_type"]);
		assertEqual(std::string("dynamic-1"), host.tokenRequests.back()["client_id"]);
	}

	declines = false;
	host.set([](Settings& settings) { settings.requiredScope = "write"; });
	assertTrue(served(client));
	host.revoke("token-3");
	assertTrue(served(client));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(std::string("refresh_token"), host.tokenRequests.back()["grant_type"]);
	assertEqual(pOAuth->registeredClient().clientId, host.tokenRequests.back()["client_id"]);
	// The one of the beginning, and the one that the user accepted.
	assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
}


void OAuthTest::testSignOutDuringRequest()
{
	// The user signs out while a request is on its way, and the server then
	// refuses its token: the user is not sent to sign in again.
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	bool signsOut = false;
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	// The hook runs when the request has its token.
	client.setRequestHook([&host, &pOAuth, &signsOut](Poco::Net::HTTPRequest&)
	{
		if (!signsOut) return;
		signsOut = false;
		host.revoke(pOAuth->accessToken());
		// Twice, as when two parts of the application do so.
		pOAuth->forget();
		pOAuth->forget();
	});
	assertTrue(served(client));
	signsOut = true;
	try
	{
		static_cast<void>(client.listTools());
		fail("the token of the request is gone");
	}
	catch (const OAuthException& exc)
	{
		assertTrue(exc.displayText().find("has dropped the token") != std::string::npos);
	}
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	assertTrue(pOAuth->accessToken().empty());

	// The next request has the user sign in.
	assertTrue(served(client));
	assertEqual(static_cast<std::size_t>(2), host.authorizations.size());

	// A server may issue the token that was dropped again.
	const OAuthClient::Tokens tokens = pOAuth->tokens();
	pOAuth->forget();
	pOAuth->setTokens(tokens);
	host.revoke(tokens.accessToken);
	assertTrue(served(client));
	assertEqual(static_cast<std::size_t>(3), host.authorizations.size());
}


void OAuthTest::testSignOutAfterRenewal()
{
	// While a request is on its way, another one renews the token, and then
	// the user signs out.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.refreshTokens = true; });
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	HTTPClient other{Poco::URI(host.endpoint())};
	other.setOAuthClient(pOAuth);
	assertTrue(served(client));
	bool renewed = false;
	// The hook runs when the request has its token.
	client.setRequestHook([&host, &pOAuth, &other, &renewed](Poco::Net::HTTPRequest&)
	{
		const std::string token = pOAuth->accessToken();
		host.revoke(token);
		renewed = served(other) && pOAuth->accessToken() != token;
		host.revoke(pOAuth->accessToken());
		pOAuth->forget();
	});
	assertFalse(served(client));
	assertTrue(renewed);
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	assertTrue(pOAuth->accessToken().empty());
}


void OAuthTest::testNoUserToAsk()
{
	// An application that runs without a user has the client register again
	// after 1, 2, 4, 8 and 16 requests, and not with each of them.
	constexpr int REQUESTS = 20;
	AuthorizationHost host;
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(std::make_shared<OAuthClient>(Poco::URI(host.endpoint()), params, [](const std::string&) -> std::string
	{
		throw Poco::IllegalStateException("there is no user to ask");
	}));
	for (int i = 0; i < REQUESTS; ++i) assertFalse(served(client));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(6, host.registrations);
}


void OAuthTest::testRegistrationKept()
{
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.refreshTokens = true; });
	const std::shared_ptr<OAuthClient> pFirst = host.oauth();
	assertEqual(std::string(""), pFirst->registeredClient().clientId);
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pFirst);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	const OAuthClient::Registration registration = pFirst->registeredClient();
	assertEqual(std::string("dynamic-1"), registration.clientId);
	assertEqual(host.issuer(), registration.issuer);

	// An application keeps the client id with the tokens: the client of a
	// later run refreshes its token as the client the token was issued to,
	// and does not register again.
	const std::shared_ptr<OAuthClient> pSecond = host.oauth();
	pSecond->setTokens(pFirst->tokens());
	pSecond->setRegisteredClient(registration);
	HTTPClient later{Poco::URI(host.endpoint())};
	later.setOAuthClient(pSecond);
	host.revoke("token-1");
	assertEqual(static_cast<std::size_t>(1), later.listTools().size());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(1, host.registrations);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
		assertEqual(std::string("refresh_token"), host.tokenRequests[1]["grant_type"]);
		assertEqual(std::string("dynamic-1"), host.tokenRequests[1]["client_id"]);
	}

	// A client id of another authorization server is of no use with this
	// one.
	OAuthClient::Registration other(registration);
	other.issuer = "https://auth.example.com";
	const std::shared_ptr<OAuthClient> pThird = host.oauth();
	pThird->setRegisteredClient(other);
	pThird->authorize(401, "Bearer scope=\"read\"");
	assertEqual(std::string("dynamic-2"), pThird->registeredClient().clientId);
	pThird->forget();
	assertEqual(std::string(""), pThird->registeredClient().clientId);
}


void OAuthTest::testTokensSetMeanwhile()
{
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.refreshTokens = true; });
	const std::shared_ptr<OAuthClient> pFirst = host.oauth();
	pFirst->authorize(401, "Bearer scope=\"read\"");
	const OAuthClient::Tokens tokens = pFirst->tokens();
	assertEqual(std::string("refresh-1"), tokens.refreshToken);

	// While an authorization is under way, here at the registration of the
	// client, the application gives the client the tokens of another
	// authorization server: they stay, and their refresh token is not sent to
	// this one.
	const std::shared_ptr<OAuthClient> pSecond = host.oauth();
	pSecond->setTokens(tokens);
	host.onRegister = [&pSecond]()
	{
		OAuthClient::Tokens foreign;
		foreign.accessToken = "foreign-access";
		foreign.refreshToken = "foreign-refresh";
		foreign.issuer = "https://auth.example.com";
		pSecond->setTokens(foreign);
	};
	try
	{
		pSecond->authorize(401, "Bearer scope=\"read\"", tokens.accessToken);
		fail("tokens the application sets must end an authorization");
	}
	catch (const OAuthException&)
	{
	}
	assertEqual(std::string("foreign-access"), pSecond->tokens().accessToken);
	assertEqual(std::string(""), pSecond->registeredClient().clientId);
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(2, host.registrations);
	assertEqual(static_cast<std::size_t>(1), host.tokenRequests.size());
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
}


void OAuthTest::testTokensSetDuringRefresh()
{
	// Whether the authorization server grants the refresh or refuses it, the
	// tokens the application sets meanwhile stay.
	for (const bool refuses: {false, true})
	{
		std::shared_ptr<OAuthClient> pOAuth;
		std::atomic<bool> refreshing{false};
		AuthorizationHost host;
		host.set([refuses](Settings& settings)
		{
			settings.refreshTokens = true;
			settings.refreshFails = refuses;
		});
		host.onToken = [&pOAuth, &refreshing]()
		{
			if (!refreshing) return;
			OAuthClient::Tokens tokens;
			tokens.accessToken = "given";
			pOAuth->setTokens(tokens);
		};
		pOAuth = host.oauth();
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		refreshing = true;
		try
		{
			pOAuth->authorize(401, "Bearer scope=\"read\"", pOAuth->accessToken());
			fail("tokens the application sets must end a refresh");
		}
		catch (const OAuthException&)
		{
		}
		assertEqual(std::string("given"), pOAuth->tokens().accessToken);
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(2), host.tokenRequests.size());
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}
}


void OAuthTest::testClientSetMeanwhile()
{
	// Tokens are good for the client id they were issued to: those of an
	// authorization under way are not kept with another one.
	std::shared_ptr<OAuthClient> pOAuth;
	OAuthClient::Registration given;
	given.clientId = "given";
	AuthorizationHost host;
	given.issuer = host.issuer();
	host.onToken = [&pOAuth, &given]() { pOAuth->setRegisteredClient(given); };
	pOAuth = host.oauth();
	try
	{
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		fail("a client id the application sets must end an authorization");
	}
	catch (const OAuthException&)
	{
	}
	assertEqual(given.clientId, pOAuth->registeredClient().clientId);
	assertEqual(std::string(""), pOAuth->tokens().accessToken);
}


void OAuthTest::testForgetMeanwhile()
{
	// The user signs out while the client signs in: that authorization ends
	// before its next step, and nothing of it stays.
	struct Case
	{
		std::string moment;
		std::size_t authorizations;
		std::size_t tokenRequests;
	};
	const Case cases[] = {
		{"registration", 0, 0},
		{"consent", 1, 0},
		{"token", 1, 1}
	};
	for (const Case& testCase: cases)
	{
		std::shared_ptr<OAuthClient> pOAuth;
		std::atomic<bool> signsOut{true};
		const auto reached = [&pOAuth, &signsOut, &testCase](const std::string& moment)
		{
			if (signsOut && moment == testCase.moment) pOAuth->forget();
		};
		AuthorizationHost host;
		host.onRegister = [&reached]() { reached("registration"); };
		host.onToken = [&reached]() { reached("token"); };
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		pOAuth = std::make_shared<OAuthClient>(Poco::URI(host.endpoint()), params, [&host, &reached](const std::string& url)
		{
			reached("consent");
			return host.authorize(url);
		});
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		try
		{
			static_cast<void>(client.listTools());
			fail("a client that forgets its tokens must end an authorization: " + testCase.moment);
		}
		catch (const OAuthException&)
		{
		}
		assertEqual(std::string(""), pOAuth->tokens().accessToken);
		assertEqual(std::string(""), pOAuth->registeredClient().clientId);
		{
			Poco::FastMutex::ScopedLock lock(host.mutex);
			assertEqual(testCase.authorizations, host.authorizations.size());
			assertEqual(testCase.tokenRequests, host.tokenRequests.size());
			assertEqual(static_cast<std::size_t>(1), host.bearers.size());
		}

		// The next request has the user sign in.
		signsOut = false;
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	}
}


void OAuthTest::testForgetEndsWaitingRequest()
{
	// One request renews the token, another one, which has none, waits for
	// it, and the user signs out: neither has the user sign in again. A
	// second request that begins after that may do so. Nothing tells the test
	// when it waits, so the test tries once more then, and gives it more time.
	constexpr int ATTEMPTS = 20;
	for (int attempt = 0; attempt < ATTEMPTS; ++attempt)
	{
		std::atomic<bool> renewing{false};
		std::atomic<int> ended{0};
		Poco::Event firstWaits;
		Poco::Event secondBegins;
		Poco::Event signedOut(Poco::Event::EVENT_MANUALRESET);
		AuthorizationHost host;
		host.set([](Settings& settings) { settings.refreshTokens = true; });
		host.onToken = [&renewing, &firstWaits, &signedOut]()
		{
			if (!renewing) return;
			firstWaits.set();
			signedOut.tryWait(MAX_WAIT_MILLISECONDS);
		};
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		pOAuth->authorize(401, "Bearer scope=\"read\"");
		const std::string refusedToken = pOAuth->accessToken();
		renewing = true;
		const auto request = [&pOAuth, &ended](const std::string& token)
		{
			try
			{
				pOAuth->authorize(401, "Bearer scope=\"read\"", token);
			}
			catch (const OAuthException&)
			{
				++ended;
			}
			catch (const Poco::Exception&)
			{
				// Not what ends a request here: the test tries once more.
			}
		};
		std::thread first(request, refusedToken);
		const bool renews = firstWaits.tryWait(MAX_WAIT_MILLISECONDS);
		std::thread second([&request, &secondBegins]()
		{
			secondBegins.set();
			request(std::string());
		});
		secondBegins.tryWait(MAX_WAIT_MILLISECONDS);
		std::this_thread::sleep_for(std::chrono::milliseconds(attempt));
		pOAuth->forget();
		signedOut.set();
		first.join();
		second.join();
		assertTrue(renews);
		if (ended == 2)
		{
			assertEqual(std::string(""), pOAuth->tokens().accessToken);
			Poco::FastMutex::ScopedLock lock(host.mutex);
			assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
			return;
		}
	}
	fail("a request that waits for another must end when the user signs out");
}


void OAuthTest::testAnswerCutShort()
{
	// Metadata that comes shorter than its length says is not the answer,
	// although it reads as a document: the connection broke off.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.cutsMetadata = true; });
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth());
	try
	{
		static_cast<void>(client.listTools());
		fail("an answer that broke off must end the request");
	}
	catch (const Poco::IOException&)
	{
	}
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertTrue(host.authorizations.empty());
	}
	host.set([](Settings& settings) { settings.cutsMetadata = false; });
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
}


void OAuthTest::testResourceOfEndpoint()
{
	// Metadata that names no resource: the token is asked for the endpoint,
	// without the parts of its URL that may hold what the authorization
	// server is not to see.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.namesResource = false; });
	Poco::URI endpoint(host.endpoint());
	endpoint.setUserInfo("user:secret");
	endpoint.setQuery("key=secret");
	endpoint.setFragment("part");
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	OAuthClient oauth(endpoint, params, host.handler());
	oauth.authorize(401, "Bearer scope=\"read\"");
	assertEqual(std::string("token-1"), oauth.accessToken());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(host.endpoint(), host.authorizations[0]["resource"]);
	assertEqual(host.endpoint(), host.tokenRequests[0]["resource"]);
	assertEqual(host.base() + "/.well-known/oauth-protected-resource/mcp?key=secret", oauth.tokens().resourceMetadataURL);
}


void OAuthTest::testScopesAfterRefusal()
{
	// The next authorization does not ask again for the scopes of one that got no token.
	AuthorizationHost host;
	int handled = 0;
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	OAuthClient oauth(Poco::URI(host.endpoint()), params, [&host, &handled](const std::string& url)
	{
		if (++handled == 2) throw Poco::IOException("the user did not come back");
		return host.authorize(url);
	});
	oauth.authorize(401, "Bearer scope=\"read\"");
	assertEqual(std::string("token-1"), oauth.accessToken());
	try
	{
		oauth.authorize(403, "Bearer error=\"insufficient_scope\", scope=\"admin\"", "token-1");
		fail("the exception of the handler must end the authorization");
	}
	catch (const Poco::IOException&)
	{
	}
	oauth.authorize(401, "Bearer scope=\"read\"", "token-1");
	assertEqual(std::string("token-2"), oauth.accessToken());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(2), host.authorizations.size());
	assertEqual(std::string("read"), host.authorizations[1]["scope"]);
}


void OAuthTest::testAuthorizationResponseWithoutState()
{
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.noState = true; });
	assertTrue(refused(host));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	assertTrue(host.tokenRequests.empty());
}


void OAuthTest::testCodeNotShown()
{
	// Whatever is wrong with the answer of the browser, the exception does
	// not show the code.
	const std::string answers[] = {
		REDIRECT + "?code=secret-code%",
		REDIRECT + "?code=secret-code%2",
		REDIRECT + "?code=secret-code%zz",
		REDIRECT + "?code=secret-code&error_description=100%%20sure",
		REDIRECT + "?code=secret-code",
		REDIRECT + "?code=secret-code&state=another",
		REDIRECT + "%?code=secret-code",
		"http://127.0.0.1:99999/callback?code=secret-code",
		"http://127.0.0.1:9/other?code=secret-code",
		"secret-code"
	};
	AuthorizationHost host;
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	for (const std::string& answer: answers)
	{
		OAuthClient oauth(Poco::URI(host.endpoint()), params, [&answer](const std::string&) { return answer; });
		try
		{
			oauth.authorize(401, "Bearer scope=\"read\"");
			fail("an answer that is not good must end the authorization: " + answer);
		}
		catch (const OAuthException& exc)
		{
			assertTrue(exc.displayText().find("secret-code") == std::string::npos);
		}
	}
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertTrue(host.tokenRequests.empty());
}


void OAuthTest::testMetadataFailureText()
{
	// The exception names the redacted metadata URL and the reason.
	struct Case
	{
		int status;
		std::size_t maxResponseSize;
		std::string reason;
	};
	const Case cases[] = {
		{500, OAuthClient::DEFAULT_MAX_RESPONSE_SIZE, "HTTP 500"},
		{0, 16, "over the size limit"}
	};
	const std::string path("/.well-known/oauth-protected-resource/mcp");
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&testCase, &path](Settings& settings)
		{
			if (testCase.status != 0) settings.metadataStatus[path] = testCase.status;
		});
		OAuthClient::Params params;
		params.maxResponseSize = testCase.maxResponseSize;
		const std::string url = host.base() + path;
		Poco::URI named(url);
		named.setUserInfo("user:password");
		named.setQuery("key=secret");
		try
		{
			host.oauth(params)->authorize(401, "Bearer resource_metadata=\"" + named.toString() + "\"");
			fail("metadata the client cannot read must end the authorization");
		}
		catch (const OAuthException& exc)
		{
			const std::string text = exc.displayText();
			assertTrue(text.find(url) != std::string::npos);
			assertTrue(text.find(testCase.reason) != std::string::npos);
			assertTrue(text.find("password") == std::string::npos);
			assertTrue(text.find("secret") == std::string::npos);
		}
	}

	// A long URL that a server sent is cut.
	{
		constexpr std::size_t EXCERPT_SIZE = 200;
		AuthorizationHost host;
		const std::string url = host.base() + "/" + std::string(2*EXCERPT_SIZE, 'p');
		try
		{
			host.oauth()->authorize(401, "Bearer resource_metadata=\"" + url + "\"");
			fail("a resource without metadata must end the authorization");
		}
		catch (const OAuthException& exc)
		{
			const std::string text = exc.displayText();
			assertTrue(text.find(url.substr(0, EXCERPT_SIZE) + "...: no metadata (HTTP 404)") != std::string::npos);
			assertTrue(text.find(url) == std::string::npos);
		}
	}

	// Every URL tried, each with its reason: a 503 is not hidden by a later 404.
	{
		AuthorizationHost host;
		host.set([&path](Settings& settings)
		{
			settings.metadataStatus[path] = 503;
			settings.resourceMetadataPaths = {"/elsewhere"};
		});
		try
		{
			host.oauth()->authorize(401, "Bearer scope=\"read\"");
			fail("a resource without metadata must end the authorization");
		}
		catch (const OAuthException& exc)
		{
			const std::string text = exc.displayText();
			assertTrue(text.find(host.base() + path + ": HTTP 503; ") != std::string::npos);
			assertTrue(text.find(host.base() + "/.well-known/oauth-protected-resource: no metadata (HTTP 404)") != std::string::npos);
		}
	}
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.metadataPaths = {"/elsewhere"}; });
	try
	{
		host.oauth()->authorize(401, "Bearer scope=\"read\"");
		fail("an authorization server without metadata must end the authorization");
	}
	catch (const OAuthException& exc)
	{
		const std::string text = exc.displayText();
		assertTrue(text.find(host.base() + "/.well-known/oauth-authorization-server: no metadata (HTTP 404); ") != std::string::npos);
		assertTrue(text.find(host.base() + "/.well-known/openid-configuration: no metadata (HTTP 404)") != std::string::npos);
	}
}


void OAuthTest::testQueryNotShown()
{
	// The query of the endpoint goes into the well-known URL. It may hold a
	// key, and the server may repeat it in the URLs it names: no exception
	// shows it.
	AuthorizationHost host;
	const auto failureOf = [this, &host](const std::string& challenge)
	{
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		OAuthClient oauth(Poco::URI(host.endpoint() + "?key=secret"), params, host.handler());
		try
		{
			oauth.authorize(401, challenge);
		}
		catch (const OAuthException& exc)
		{
			assertTrue(exc.displayText().find("secret") == std::string::npos);
			return exc.displayText();
		}
		return std::string();
	};
	struct Case
	{
		std::string resource;
		std::string text;
	};
	const Case cases[] = {
		{"https://mcp.example.com/mcp?key=secret", "for another resource: https://mcp.example.com/mcp?..."},
		{host.endpoint() + "?key=secret&more=1", "for another resource: " + host.endpoint() + "?..."},
		{"https://mcp.example.com:99999/mcp?key=secret", "not a URL: https://mcp.example.com:99999/mcp"}
	};
	for (const Case& testCase: cases)
	{
		host.set([&testCase](Settings& settings) { settings.resource = testCase.resource; });
		assertTrue(failureOf("Bearer").find(testCase.text) != std::string::npos);
	}
	assertTrue(failureOf("Bearer resource_metadata=\"http://192.0.2.1/metadata?key=secret\"").find("http://192.0.2.1/metadata?...") != std::string::npos);
	assertTrue(failureOf("Bearer resource_metadata=\"http://192.0.2.1:99999/metadata?key=secret\"").find("http://192.0.2.1:99999/metadata") != std::string::npos);

	// The URL with the query, and the same without it.
	host.set([](Settings& settings) { settings.resourceMetadataPaths = {"/elsewhere"}; });
	const std::string url = host.base() + "/.well-known/oauth-protected-resource/mcp";
	assertTrue(failureOf("Bearer").find(url + "?...: no metadata (HTTP 404); " + url + ": no metadata (HTTP 404)") != std::string::npos);
}


void OAuthTest::testEndpointRedacted()
{
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	const auto handler = [](const std::string&) { return std::string(); };
	try
	{
		const OAuthClient client(Poco::URI("http://user:password@mcp.example.com/mcp?key=secret"), params, handler);
		fail("an endpoint that is not secure must be refused");
	}
	catch (const Poco::InvalidArgumentException& exc)
	{
		assertTrue(exc.displayText().find("mcp.example.com/mcp") != std::string::npos);
		assertTrue(exc.displayText().find("password") == std::string::npos);
		assertTrue(exc.displayText().find("secret") == std::string::npos);
	}
	const std::shared_ptr<OAuthClient> pOAuth = std::make_shared<OAuthClient>(Poco::URI("https://user:password@mcp.example.com/other?key=secret"), params, handler);
	HTTPClient client{Poco::URI("https://mcp.example.com/mcp")};
	try
	{
		client.setOAuthClient(pOAuth);
		fail("an OAuth client of another endpoint must be refused");
	}
	catch (const Poco::InvalidArgumentException& exc)
	{
		assertTrue(exc.displayText().find("mcp.example.com/other") != std::string::npos);
		assertTrue(exc.displayText().find("password") == std::string::npos);
		assertTrue(exc.displayText().find("secret") == std::string::npos);
	}
}


void OAuthTest::testLastChallengeReported()
{
	// The exception carries what the server said of the last refused token.
	AuthorizationHost host;
	host.set([](Settings& settings)
	{
		settings.refusesEveryToken = true;
		settings.challenge = "Bearer error=\"invalid_token\", error_description=\"the token is not taken here\", scope=\"read\"";
	});
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth());
	try
	{
		static_cast<void>(client.listTools());
		fail("a request the server still refuses must throw");
	}
	catch (const OAuthException& exc)
	{
		assertTrue(exc.displayText().find("invalid_token") != std::string::npos);
		assertTrue(exc.displayText().find("the token is not taken here") != std::string::npos);
	}
}


void OAuthTest::testRequireIssuer()
{
	OAuthClient::Params params;
	params.requireIssuer = true;
	AuthorizationHost without;
	assertTrue(refused(without, params));
	{
		Poco::FastMutex::ScopedLock lock(without.mutex);
		assertEqual(static_cast<std::size_t>(1), without.authorizations.size());
		assertTrue(without.tokenRequests.empty());
	}
	AuthorizationHost with;
	with.set([](Settings& settings) { settings.issuerInResponse = "right"; });
	assertFalse(refused(with, params));
}


void OAuthTest::testTokenNotSentToAuthorizationServer()
{
	// Also checked for an authorization the client makes while it holds a token.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.refreshTokens = true; });
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(host.oauth());
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	host.set([](Settings& settings) { settings.requiredScope = "write"; });
	assertEqual(std::string("hi"), echo(client, "hi"));
	host.revoke("token-2");
	assertEqual(std::string("again"), echo(client, "again"));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(2, host.registrations);
	assertEqual(static_cast<std::size_t>(3), host.tokenRequests.size());
	assertEqual(std::string("refresh_token"), host.tokenRequests[2]["grant_type"]);
	assertFalse(host.authorizationHeaders.empty());
	for (const std::string& header: host.authorizationHeaders)
	{
		assertEqual(std::string(""), header);
	}
}


void OAuthTest::testTokenTypeNotBearer()
{
	// The token type is compared without regard to case.
	AuthorizationHost lower;
	lower.set([](Settings& settings) { settings.tokenType = "bearer"; });
	assertFalse(refused(lower));
	AuthorizationHost other;
	other.set([](Settings& settings) { settings.tokenType = "DPoP"; });
	assertTrue(refused(other));
	Poco::FastMutex::ScopedLock lock(other.mutex);
	assertEqual(static_cast<std::size_t>(1), other.bearers.size());
}


void OAuthTest::testAnswerWithoutAccessToken()
{
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.issuesAccessToken = false; });
	assertTrue(refused(host));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(1), host.tokenRequests.size());
	assertEqual(static_cast<std::size_t>(1), host.bearers.size());
}


void OAuthTest::testRegistrationWithoutClientId()
{
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.registersClientId = false; });
	assertTrue(refused(host));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(1, host.registrations);
	assertTrue(host.authorizations.empty());
}


void OAuthTest::testMetadataSizeLimit()
{
	AuthorizationHost host;
	OAuthClient::Params params;
	params.maxResponseSize = 64;
	assertTrue(refused(host, params));
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertTrue(host.authorizations.empty());
		assertEqual(static_cast<std::size_t>(1), host.fetched.size());
	}
	params.maxResponseSize = 1024;
	assertFalse(refused(host, params));
}


void OAuthTest::testPlainChallengeMethodOnly()
{
	// A plain code challenge gives the code no protection.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.challengeMethods = "[\"plain\"]"; });
	assertTrue(refused(host));
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(0, host.registrations);
	assertTrue(host.authorizations.empty());
}


void OAuthTest::testConcurrentRefusals()
{
	// Concurrent refusals share one authorization and go out again with its
	// token. If the server refuses that one too, they fail together.
	constexpr int REQUESTS = 4;
	for (const bool taken: {true, false})
	{
		Poco::Event allRefused(Poco::Event::EVENT_MANUALRESET);
		std::atomic<int> refusals{0};
		std::atomic<int> failures{0};
		AuthorizationHost host;
		host.set([taken](Settings& settings) { settings.refusesEveryToken = !taken; });
		host.onRefuse = [&refusals, &allRefused]()
		{
			if (++refusals == REQUESTS) allRefused.set();
		};
		OAuthClient::Params params;
		params.redirectURI = REDIRECT;
		const std::shared_ptr<OAuthClient> pOAuth = std::make_shared<OAuthClient>(Poco::URI(host.endpoint()), params, [&host, &allRefused](const std::string& url)
		{
			// The user is asked once every request was refused.
			allRefused.tryWait(MAX_WAIT_MILLISECONDS);
			return host.authorize(url);
		});
		std::vector<std::thread> threads;
		for (int i = 0; i < REQUESTS; ++i)
		{
			threads.emplace_back([&host, &pOAuth, &failures]()
			{
				try
				{
					HTTPClient client{Poco::URI(host.endpoint())};
					client.setOAuthClient(pOAuth);
					if (client.listTools().size() != 1) ++failures;
				}
				catch (const Poco::Exception&)
				{
					++failures;
				}
			});
		}
		for (std::thread& thread: threads) thread.join();
		assertEqual(taken ? 0 : REQUESTS, failures.load());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
		assertEqual(static_cast<std::size_t>(1), host.tokenRequests.size());
		assertEqual(static_cast<std::size_t>(2*REQUESTS), host.bearers.size());
	}
}


void OAuthTest::testRenewal()
{
	// A server that also serves requests without a token does not say that
	// it misses one: the client renews its token before the request.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.anonymous = true; });
	const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host);
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	std::size_t fetched = 0;
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(std::string("token-2"), host.bearers.back());
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
		assertEqual(1, host.registrations);
		fetched = host.fetched.size();
	}

	// The new token is good: there is nothing to renew.
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(std::string("token-2"), host.bearers.back());
		assertEqual(fetched, host.fetched.size());
	}

	// An application may have kept the refresh token only.
	OAuthClient::Tokens tokens = pOAuth->tokens();
	tokens.accessToken.clear();
	pOAuth->setTokens(tokens);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(std::string("token-3"), host.bearers.back());
		fetched = host.fetched.size();
	}

	// Without a refresh token, or with one whose issuer nobody knows, the
	// request goes out without a token at once.
	tokens.issuer.clear();
	pOAuth->setTokens(tokens);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	pOAuth->forget();
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(std::string(""), host.bearers.back());
	assertEqual(fetched, host.fetched.size());
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
}


void OAuthTest::testRenewalRefused()
{
	// The authorization server refuses the refresh token: the request goes
	// out without a token, and the user is asked only where the server wants
	// one.
	for (const bool anonymous: {true, false})
	{
		AuthorizationHost host;
		const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host);
		host.set([anonymous](Settings& settings)
		{
			settings.anonymous = anonymous;
			settings.refreshFails = true;
		});
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		assertEqual(static_cast<std::size_t>(1), client.listTools().size());
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(std::string(""), host.bearers.front());
		assertEqual(std::string(anonymous ? "" : "token-2"), host.bearers.back());
		assertEqual(static_cast<std::size_t>(anonymous ? 1 : 2), host.authorizations.size());
		assertEqual(static_cast<std::size_t>(anonymous ? 2 : 3), host.tokenRequests.size());
		assertEqual(std::string("refresh_token"), host.tokenRequests[1]["grant_type"]);
	}
}


void OAuthTest::testRenewalFails()
{
	// An authorization server that is out of order does not stop a request,
	// nor hold up every one; the refresh token stays as good as it was.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.anonymous = true; });
	const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host);
	host.set([](Settings& settings) { settings.tokenStatus = 503; });
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	assertEqual(std::string("refresh-1"), pOAuth->tokens().refreshToken);
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(std::string(""), host.bearers.back());
	assertEqual(static_cast<std::size_t>(2), host.tokenRequests.size());
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
}


void OAuthTest::testRenewalAfterFailure()
{
	// A renewal that failed keeps the client from the next one only until it
	// has other tokens, from the application or from an authorization.
	const std::function<void (OAuthClient&)> ways[] = {
		[](OAuthClient& client) { client.setTokens(client.tokens()); },
		[](OAuthClient& client)
		{
			client.authorize(401, "");
			// Until the token expires that it got.
			for (int i = 0; i < 100 && !client.accessToken().empty(); ++i) Poco::Thread::sleep(50);
		}
	};
	for (const std::function<void (OAuthClient&)>& way: ways)
	{
		AuthorizationHost host;
		const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host);
		host.set([](Settings& settings)
		{
			settings.tokenStatus = 503;
			settings.expiresIn = 1;
		});
		pOAuth->renew();
		host.set([](Settings& settings) { settings.tokenStatus = 0; });
		way(*pOAuth);
		const std::string expired = pOAuth->tokens().accessToken;
		pOAuth->renew();
		assertTrue(pOAuth->tokens().accessToken != expired);
	}
}


void OAuthTest::testRenewalMetadata()
{
	// The metadata of the server is not at a well-known URL: the client
	// remembers where the server said it is.
	AuthorizationHost host;
	host.set([](Settings& settings)
	{
		settings.resourceMetadataPaths = {"/metadata"};
		settings.refreshTokens = true;
	});
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pOAuth);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	expire(*pOAuth);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(3), host.bearers.size());
		assertEqual(std::string("token-2"), host.bearers.back());
	}

	// Tokens that come without that URL do not make it forget.
	OAuthClient::Tokens tokens = pOAuth->tokens();
	tokens.resourceMetadataURL.clear();
	pOAuth->setTokens(tokens);
	expire(*pOAuth);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(4), host.bearers.size());
	assertEqual(std::string("token-3"), host.bearers.back());
}


void OAuthTest::testRenewalMetadataMoved()
{
	// The server moves its metadata to another well-known URL.
	const std::string wellKnown("/.well-known/oauth-protected-resource");
	AuthorizationHost host;
	host.set([&wellKnown](Settings& settings) { settings.resourceMetadataPaths = {wellKnown}; });
	const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host);
	assertEqual(host.base() + wellKnown, pOAuth->tokens().resourceMetadataURL);
	host.set([&wellKnown](Settings& settings) { settings.resourceMetadataPaths = {wellKnown + "/mcp"}; });
	pOAuth->renew();
	assertEqual(std::string("token-2"), pOAuth->accessToken());
	assertEqual(host.base() + wellKnown + "/mcp", pOAuth->tokens().resourceMetadataURL);

	// It moves it again, and names the URL when it asks for a token.
	host.set([](Settings& settings) { settings.resourceMetadataPaths = {"/metadata"}; });
	expire(*pOAuth);
	pOAuth->authorize(401, "Bearer resource_metadata=\"" + host.base() + "/metadata\"");
	assertEqual(std::string("token-3"), pOAuth->accessToken());
	assertEqual(host.base() + "/metadata", pOAuth->tokens().resourceMetadataURL);
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
}


void OAuthTest::testRenewalMetadataGone()
{
	// The URL that the server had named has no metadata, and a well-known URL
	// has that of another resource: the renewal leaves the tokens.
	const std::string wellKnown("/.well-known/oauth-protected-resource");
	AuthorizationHost host;
	host.set([](Settings& settings)
	{
		settings.refreshTokens = true;
		settings.resourceMetadataPaths = {"/metadata"};
	});
	const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
	pOAuth->authorize(401, "Bearer resource_metadata=\"" + host.base() + "/metadata\"");
	expire(*pOAuth);
	host.set([&host, &wellKnown](Settings& settings)
	{
		settings.resourceMetadataPaths = {wellKnown};
		settings.resources[wellKnown] = host.base();
	});
	pOAuth->renew();
	assertEqual(std::string("refresh-1"), pOAuth->tokens().refreshToken);
}


void OAuthTest::testRenewalInLaterRun()
{
	// The server names the URL of its metadata, and has the metadata of
	// another resource at a well-known URL: the client of a later run renews
	// the tokens for the resource they are for.
	const std::string wellKnown("/.well-known/oauth-protected-resource");
	struct Case
	{
		std::string named;
		std::string other;
	};
	const Case cases[] = {
		{"/metadata", wellKnown},
		{wellKnown, wellKnown + "/mcp"}
	};
	for (const Case& testCase: cases)
	{
		AuthorizationHost host;
		host.set([&host, &testCase](Settings& settings)
		{
			settings.refreshTokens = true;
			settings.resourceMetadataPaths = {testCase.named, testCase.other};
			settings.resources[testCase.other] = host.base();
		});
		const std::string url = host.base() + testCase.named;
		const std::shared_ptr<OAuthClient> pOAuth = host.oauth();
		pOAuth->authorize(401, "Bearer resource_metadata=\"" + url + "\"");
		assertEqual(url, pOAuth->tokens().resourceMetadataURL);
		expire(*pOAuth);
		const std::shared_ptr<OAuthClient> pLater = laterClient(host, *pOAuth);
		pLater->renew();
		assertEqual(std::string("token-2"), pLater->accessToken());
		assertEqual(url, pLater->tokens().resourceMetadataURL);
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(host.endpoint(), host.tokenRequests.back()["resource"]);
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}
}


void OAuthTest::testMetadataUnavailableInLaterRun()
{
	// The first well-known URL gave the metadata, and is out of order in the
	// later run, while the next one has that of another resource: the client
	// does not use its refresh token for that one, neither in a renewal nor in
	// an authorization, and refreshes when the first one is back.
	const std::string wellKnown("/.well-known/oauth-protected-resource");
	const std::string challenge("Bearer scope=\"read\"");
	AuthorizationHost host;
	host.set([&host, &wellKnown](Settings& settings)
	{
		settings.resourceMetadataPaths = {wellKnown + "/mcp", wellKnown};
		settings.resources[wellKnown] = host.base();
	});
	const std::shared_ptr<OAuthClient> pLater = laterClient(host, *expiredClient(host));
	host.set([&wellKnown](Settings& settings) { settings.metadataStatus[wellKnown + "/mcp"] = 503; });
	pLater->renew();
	try
	{
		pLater->authorize(401, challenge);
		fail("the metadata of another resource must not be used");
	}
	catch (const OAuthException&)
	{
	}
	assertEqual(std::string("refresh-1"), pLater->tokens().refreshToken);
	{
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertEqual(static_cast<std::size_t>(1), host.tokenRequests.size());
	}

	host.set([](Settings& settings) { settings.metadataStatus.clear(); });
	pLater->authorize(401, challenge);
	assertEqual(std::string("token-2"), pLater->accessToken());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(host.endpoint(), host.tokenRequests.back()["resource"]);
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
}


void OAuthTest::testMetadataURLOfTokens()
{
	// The client goes to the URL that comes with its tokens where it would go
	// for the server. With another one the renewal fails, and leaves the
	// tokens.
	struct Case
	{
		std::string url;
		std::vector<std::string> hosts;
	};
	const Case cases[] = {
		{"https://192.0.2.1/metadata", {"192.0.2.1"}},
		{"http://192.0.2.1/metadata", {}},
		{"https://127.0.0.1/metadata", {}},
		{"https://10.0.0.1/metadata", {}},
		{"https://192.0.2.1/%zz", {}},
		{"metadata", {}}
	};
	for (const Case& testCase: cases)
	{
		std::vector<std::string> hosts;
		OAuthClient client(Poco::URI(REMOTE_ENDPOINT), recording(hosts), [](const std::string&) { return std::string(); });
		OAuthClient::Tokens tokens;
		tokens.refreshToken = "refresh";
		tokens.issuer = "https://192.0.2.1";
		tokens.resourceMetadataURL = testCase.url;
		client.setTokens(tokens);
		client.renew();
		if (hosts != testCase.hosts) fail("the renewal with the metadata URL " + testCase.url);
		assertEqual(std::string("refresh"), client.tokens().refreshToken);
	}
}


void OAuthTest::testRenewalOtherServer()
{
	// A client that is given tokens without the URL that had the metadata does
	// not know it. The first one is out of order, and the next one names
	// another authorization server: the renewal leaves the tokens and the
	// client id, which are good again when the first one is back.
	const std::string wellKnown("/.well-known/oauth-protected-resource");
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pFirst = expiredClient(host);
	const std::shared_ptr<OAuthClient> pLater = host.oauth();
	OAuthClient::Tokens tokens = pFirst->tokens();
	tokens.resourceMetadataURL.clear();
	pLater->setTokens(tokens);
	pLater->setRegisteredClient(pFirst->registeredClient());
	host.set([&wellKnown](Settings& settings)
	{
		settings.anonymous = true;
		settings.resourceMetadataPaths = {wellKnown};
		settings.metadataStatus[wellKnown + "/mcp"] = 503;
		settings.issuerPath = "/other";
		settings.metadataPaths = {"/.well-known/oauth-authorization-server/other"};
	});
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setOAuthClient(pLater);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	assertEqual(std::string("refresh-1"), pLater->tokens().refreshToken);
	assertEqual(std::string("dynamic-1"), pLater->registeredClient().clientId);

	host.set([](Settings& settings)
	{
		settings = Settings();
		settings.refreshTokens = true;
	});
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	assertEqual(std::string("token-2"), pLater->accessToken());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(std::string(""), host.bearers.front());
	assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	assertEqual(std::string("refresh_token"), host.tokenRequests.back()["grant_type"]);
}


void OAuthTest::testRenewalDeadline()
{
	// A renewal makes three requests. Each takes less than the timeout here,
	// and together they take more: the timeout is that of the whole.
	constexpr int DELAY = 400;
	AuthorizationHost host;
	const std::shared_ptr<OAuthClient> pPatient = expiredClient(host);
	OAuthClient::Params params;
	params.timeout = 600ms;
	const std::shared_ptr<OAuthClient> pHasty = host.oauth(params);
	pHasty->setTokens(pPatient->tokens());
	pHasty->setRegisteredClient(pPatient->registeredClient());
	host.set([](Settings& settings) { settings.delay = DELAY; });
	const Poco::Clock start;
	pHasty->renew();
	assertTrue(std::chrono::microseconds(start.elapsed()) >= params.timeout*9/10);
	assertEqual(std::string(""), pHasty->accessToken());
	assertEqual(std::string("refresh-1"), pHasty->tokens().refreshToken);

	// The time a renewal takes is not taken from that of the request.
	HTTPClient client{Poco::URI(host.endpoint())};
	client.setTimeout(1100ms);
	client.setOAuthClient(pPatient);
	assertEqual(static_cast<std::size_t>(1), client.listTools().size());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(1), host.bearers.size());
	assertEqual(std::string("token-2"), host.bearers[0]);
}


void OAuthTest::testRenewalDuringSignIn()
{
	// A renewal waits for the user who signs in at that time, but no longer
	// than its timeout.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.refreshTokens = true; });
	std::atomic<bool> isHeld{false};
	Poco::Event asked;
	Poco::Event answered;
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	params.timeout = 2s;
	OAuthClient oauth(Poco::URI(host.endpoint()), params, [&host, &isHeld, &asked, &answered](const std::string& url)
	{
		if (isHeld)
		{
			asked.set();
			answered.tryWait(MAX_HOLD_MILLISECONDS);
		}
		return host.authorize(url);
	});
	oauth.authorize(401, "Bearer scope=\"read\"");
	isHeld = true;
	std::atomic<bool> hasEnded{false};
	std::thread user([&oauth, &hasEnded]()
	{
		try
		{
			oauth.authorize(403, "Bearer error=\"insufficient_scope\", scope=\"write\"", oauth.accessToken());
		}
		catch (const OAuthException&)
		{
			hasEnded = true;
		}
		catch (const Poco::Exception&)
		{
			// Not the expected end: the test fails below.
		}
	});
	const bool wasAsked = asked.tryWait(MAX_WAIT_MILLISECONDS);
	expire(oauth);
	const Poco::Clock start;
	oauth.renew();
	const Poco::Clock::ClockDiff elapsed = start.elapsed();
	const std::string accessToken = oauth.accessToken();
	answered.set();
	user.join();
	assertTrue(wasAsked);
	assertTrue(std::chrono::microseconds(elapsed) >= params.timeout*9/10);
	assertTrue(elapsed < 20*Poco::Clock::resolution());
	assertEqual(std::string(), accessToken);
	assertEqual(std::string("refresh-1"), oauth.tokens().refreshToken);
	// The tokens the application set meanwhile end the authorization.
	assertTrue(hasEnded);
}


void OAuthTest::testRenewalBetweenSignIns()
{
	// Two sign-ins for more scopes follow one another while a renewal waits.
	// The first brings a token: the renewal does not wait for the second user.
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.refreshTokens = true; });
	std::atomic<int> users{0};
	Poco::Event asked[2];
	Poco::Event answered[2];
	OAuthClient::Params params;
	params.redirectURI = REDIRECT;
	params.timeout = 20s;
	OAuthClient oauth(Poco::URI(host.endpoint()), params, [&host, &users, &asked, &answered](const std::string& url)
	{
		const int user = users++;
		if (user > 0)
		{
			asked[user - 1].set();
			answered[user - 1].tryWait(MAX_HOLD_MILLISECONDS);
		}
		return host.authorize(url);
	});
	oauth.authorize(401, "Bearer scope=\"read\"");
	expire(oauth);
	std::atomic<int> failures{0};
	const auto signIn = [&oauth, &failures](const std::string& scope)
	{
		try
		{
			oauth.authorize(403, "Bearer error=\"insufficient_scope\", scope=\"" + scope + "\"");
		}
		catch (const Poco::Exception&)
		{
			++failures;
		}
	};
	std::thread first([&signIn]() { signIn("write"); });
	const bool firstAsked = asked[0].tryWait(MAX_WAIT_MILLISECONDS);
	Poco::Event renewed;
	std::thread renewal([&oauth, &renewed]()
	{
		oauth.renew();
		renewed.set();
	});
	std::thread second([&signIn]() { signIn("admin"); });
	Poco::Thread::sleep(200);
	answered[0].set();
	const bool secondAsked = asked[1].tryWait(MAX_WAIT_MILLISECONDS);
	const bool isRenewed = renewed.tryWait(MAX_WAIT_MILLISECONDS);
	const std::string accessToken = oauth.accessToken();
	answered[1].set();
	first.join();
	second.join();
	renewal.join();
	assertTrue(firstAsked && secondAsked);
	assertTrue(isRenewed);
	assertEqual(std::string("token-2"), accessToken);
	assertEqual(0, failures.load());
}


void OAuthTest::testRenewalEnded()
{
	// The user signs out, or the application sets other tokens, while a
	// request waits for its renewal: it ends, and nothing of it stays.
	OAuthClient::Tokens given;
	given.accessToken = "given";
	const std::function<void (OAuthClient&)> changes[] = {
		[](OAuthClient& client) { client.forget(); },
		[&given](OAuthClient& client) { client.setTokens(given); }
	};
	for (const std::function<void (OAuthClient&)>& change: changes)
	{
		std::shared_ptr<OAuthClient> pOAuth;
		std::atomic<bool> renewing{false};
		AuthorizationHost host;
		host.set([](Settings& settings) { settings.anonymous = true; });
		host.onToken = [&pOAuth, &renewing, &change]()
		{
			if (renewing) change(*pOAuth);
		};
		pOAuth = expiredClient(host);
		renewing = true;
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		try
		{
			static_cast<void>(client.listTools());
			fail("what the application does to the tokens must end a renewal");
		}
		catch (const OAuthException&)
		{
		}
		assertTrue(pOAuth->tokens().accessToken != "token-2");
		assertEqual(std::string(""), pOAuth->tokens().refreshToken);
		Poco::FastMutex::ScopedLock lock(host.mutex);
		assertTrue(host.bearers.empty());
		assertEqual(static_cast<std::size_t>(1), host.authorizations.size());
	}
}


void OAuthTest::testConcurrentRenewals()
{
	// A request whose token another one is renewing waits for that token.
	std::atomic<bool> renewing{false};
	Poco::Event firstRenews;
	Poco::Event secondBegins(Poco::Event::EVENT_MANUALRESET);
	AuthorizationHost host;
	host.set([](Settings& settings) { settings.anonymous = true; });
	host.onToken = [&renewing, &firstRenews, &secondBegins]()
	{
		if (!renewing) return;
		firstRenews.set();
		secondBegins.tryWait(MAX_WAIT_MILLISECONDS);
	};
	const std::shared_ptr<OAuthClient> pOAuth = expiredClient(host);
	renewing = true;
	std::atomic<int> failures{0};
	const auto request = [&host, &pOAuth, &failures]()
	{
		HTTPClient client{Poco::URI(host.endpoint())};
		client.setOAuthClient(pOAuth);
		if (!served(client)) ++failures;
	};
	std::thread first(request);
	const bool renews = firstRenews.tryWait(MAX_WAIT_MILLISECONDS);
	std::thread second([&request, &secondBegins]()
	{
		secondBegins.set();
		request();
	});
	first.join();
	second.join();
	assertTrue(renews);
	assertEqual(0, failures.load());
	Poco::FastMutex::ScopedLock lock(host.mutex);
	assertEqual(static_cast<std::size_t>(2), host.tokenRequests.size());
	assertEqual(static_cast<std::size_t>(2), host.bearers.size());
	assertEqual(std::string("token-2"), host.bearers[0]);
	assertEqual(std::string("token-2"), host.bearers[1]);
}


void OAuthTest::setUp()
{
}


void OAuthTest::tearDown()
{
}


CppUnit::Test* OAuthTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("OAuthTest");

	CppUnit_addTest(pSuite, OAuthTest, testAuthorizationCodeFlow);
	CppUnit_addTest(pSuite, OAuthTest, testResourceMetadataDiscovery);
	CppUnit_addTest(pSuite, OAuthTest, testServerMetadataDiscovery);
	CppUnit_addTest(pSuite, OAuthTest, testIssuerEndingInSlash);
	CppUnit_addTest(pSuite, OAuthTest, testEscapesInMetadataURLs);
	CppUnit_addTest(pSuite, OAuthTest, testQueryInMetadataURLs);
	CppUnit_addTest(pSuite, OAuthTest, testResourceCoversEndpoint);
	CppUnit_addTest(pSuite, OAuthTest, testMetadataUnavailable);
	CppUnit_addTest(pSuite, OAuthTest, testMetadataBehindGateway);
	CppUnit_addTest(pSuite, OAuthTest, testMetadataRefused);
	CppUnit_addTest(pSuite, OAuthTest, testChallenges);
	CppUnit_addTest(pSuite, OAuthTest, testRegistration);
	CppUnit_addTest(pSuite, OAuthTest, testApplicationType);
	CppUnit_addTest(pSuite, OAuthTest, testRegisteredScopes);
	CppUnit_addTest(pSuite, OAuthTest, testScopeNotRegistered);
	CppUnit_addTest(pSuite, OAuthTest, testWidenedClientUnknown);
	CppUnit_addTest(pSuite, OAuthTest, testWidenedClientDropped);
	CppUnit_addTest(pSuite, OAuthTest, testWidenedClientOfNoUse);
	CppUnit_addTest(pSuite, OAuthTest, testRedirectURINotRegistered);
	CppUnit_addTest(pSuite, OAuthTest, testRedirectURINotKept);
	CppUnit_addTest(pSuite, OAuthTest, testRedirectURIOfAnyPort);
	CppUnit_addTest(pSuite, OAuthTest, testRefreshOfScopeNotRegistered);
	CppUnit_addTest(pSuite, OAuthTest, testRegistrationRefused);
	CppUnit_addTest(pSuite, OAuthTest, testTokenEndpointAuthentication);
	CppUnit_addTest(pSuite, OAuthTest, testRegistrationWithSecret);
	CppUnit_addTest(pSuite, OAuthTest, testSecretExpiry);
	CppUnit_addTest(pSuite, OAuthTest, testSecretExpired);
	CppUnit_addTest(pSuite, OAuthTest, testSecretExpiredNotRegistered);
	CppUnit_addTest(pSuite, OAuthTest, testUnknownRegisteredMethod);
	CppUnit_addTest(pSuite, OAuthTest, testRefusedConnection);
	CppUnit_addTest(pSuite, OAuthTest, testCancelBeforeSignIn);
	CppUnit_addTest(pSuite, OAuthTest, testScopes);
	CppUnit_addTest(pSuite, OAuthTest, testManyScopes);
	CppUnit_addTest(pSuite, OAuthTest, testParamsByPosition);
	CppUnit_addTest(pSuite, OAuthTest, testConsentPrompt);
	CppUnit_addTest(pSuite, OAuthTest, testConsentForWiderScope);
	CppUnit_addTest(pSuite, OAuthTest, testConsentAfterUnauthorized);
	CppUnit_addTest(pSuite, OAuthTest, testNoConsentForExpiredToken);
	CppUnit_addTest(pSuite, OAuthTest, testConsentAfterSignInWithout);
	CppUnit_addTest(pSuite, OAuthTest, testStepUp);
	CppUnit_addTest(pSuite, OAuthTest, testAuthorizationLimit);
	CppUnit_addTest(pSuite, OAuthTest, testScopeNotGranted);
	CppUnit_addTest(pSuite, OAuthTest, testScopeNotGrantedToOthers);
	CppUnit_addTest(pSuite, OAuthTest, testTokenNotTaken);
	CppUnit_addTest(pSuite, OAuthTest, testTokenExpiredWhenRefused);
	CppUnit_addTest(pSuite, OAuthTest, testTokenExpiredWithoutScope);
	CppUnit_addTest(pSuite, OAuthTest, testForbidden);
	CppUnit_addTest(pSuite, OAuthTest, testStateAndVerifier);
	CppUnit_addTest(pSuite, OAuthTest, testNonce);
	CppUnit_addTest(pSuite, OAuthTest, testAuthorizationResponse);
	CppUnit_addTest(pSuite, OAuthTest, testRefusedPartOfRequest);
	CppUnit_addTest(pSuite, OAuthTest, testRedirectURIWithoutPath);
	CppUnit_addTest(pSuite, OAuthTest, testIssuerOfResponse);
	CppUnit_addTest(pSuite, OAuthTest, testIssuerMissing);
	CppUnit_addTest(pSuite, OAuthTest, testRefresh);
	CppUnit_addTest(pSuite, OAuthTest, testLocalHostOnlyForLocalEndpoints);
	CppUnit_addTest(pSuite, OAuthTest, testLocalHostSpellings);
	CppUnit_addTest(pSuite, OAuthTest, testPrivateNetwork);
	CppUnit_addTest(pSuite, OAuthTest, testAddressInAddress);
	CppUnit_addTest(pSuite, OAuthTest, testAddressRuleAtEveryURL);
	CppUnit_addTest(pSuite, OAuthTest, testNamesResolved);
	CppUnit_addTest(pSuite, OAuthTest, testUnresolvedHostIsNotLocal);
	CppUnit_addTest(pSuite, OAuthTest, testNameResolvedOnce);
	CppUnit_addTest(pSuite, OAuthTest, testAddressesOfName);
	CppUnit_addTest(pSuite, OAuthTest, testNameNotResolved);
	CppUnit_addTest(pSuite, OAuthTest, testAddressOfFactory);
	CppUnit_addTest(pSuite, OAuthTest, testLookupDeadline);
	CppUnit_addTest(pSuite, OAuthTest, testLookupInTimeOfRequest);
	CppUnit_addTest(pSuite, OAuthTest, testTimeOfEachRequest);
	CppUnit_addTest(pSuite, OAuthTest, testLocalHostWithoutProxy);
	CppUnit_addTest(pSuite, OAuthTest, testSessionConnectedByFactory);
	CppUnit_addTest(pSuite, OAuthTest, testRefreshTokenStaysWithItsIssuer);
	CppUnit_addTest(pSuite, OAuthTest, testRefreshFailures);
	CppUnit_addTest(pSuite, OAuthTest, testRefreshTokenKept);
	CppUnit_addTest(pSuite, OAuthTest, testRefreshBlocked);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalBlocked);
	CppUnit_addTest(pSuite, OAuthTest, testRefreshBlockedInBetween);
	CppUnit_addTest(pSuite, OAuthTest, testConcurrentRefreshesBlocked);
	CppUnit_addTest(pSuite, OAuthTest, testConcurrentRefreshBlockedAfterSignIn);
	CppUnit_addTest(pSuite, OAuthTest, testCodeRefused);
	CppUnit_addTest(pSuite, OAuthTest, testRequestsRefusedAtOnce);
	CppUnit_addTest(pSuite, OAuthTest, testExpiry);
	CppUnit_addTest(pSuite, OAuthTest, testRequestDeadline);
	CppUnit_addTest(pSuite, OAuthTest, testSilentHost);
	CppUnit_addTest(pSuite, OAuthTest, testHandshakeDeadline);
	CppUnit_addTest(pSuite, OAuthTest, testLateRequest);
	CppUnit_addTest(pSuite, OAuthTest, testEndOfConnectionDeadline);
	CppUnit_addTest(pSuite, OAuthTest, testLongestTimeout);
	CppUnit_addTest(pSuite, OAuthTest, testServerChange);
	CppUnit_addTest(pSuite, OAuthTest, testTokensKept);
	CppUnit_addTest(pSuite, OAuthTest, testClientForgotten);
	CppUnit_addTest(pSuite, OAuthTest, testClientUnknownInBrowser);
	CppUnit_addTest(pSuite, OAuthTest, testBrowserClosed);
	CppUnit_addTest(pSuite, OAuthTest, testStepUpDeclined);
	CppUnit_addTest(pSuite, OAuthTest, testSignOutDuringRequest);
	CppUnit_addTest(pSuite, OAuthTest, testSignOutAfterRenewal);
	CppUnit_addTest(pSuite, OAuthTest, testNoUserToAsk);
	CppUnit_addTest(pSuite, OAuthTest, testRegistrationKept);
	CppUnit_addTest(pSuite, OAuthTest, testTokensSetMeanwhile);
	CppUnit_addTest(pSuite, OAuthTest, testTokensSetDuringRefresh);
	CppUnit_addTest(pSuite, OAuthTest, testClientSetMeanwhile);
	CppUnit_addTest(pSuite, OAuthTest, testForgetMeanwhile);
	CppUnit_addTest(pSuite, OAuthTest, testForgetEndsWaitingRequest);
	CppUnit_addTest(pSuite, OAuthTest, testAnswerCutShort);
	CppUnit_addTest(pSuite, OAuthTest, testResourceOfEndpoint);
	CppUnit_addTest(pSuite, OAuthTest, testParamsRefused);
	CppUnit_addTest(pSuite, OAuthTest, testWithoutOAuthClient);
	CppUnit_addTest(pSuite, OAuthTest, testScopesAfterRefusal);
	CppUnit_addTest(pSuite, OAuthTest, testAuthorizationResponseWithoutState);
	CppUnit_addTest(pSuite, OAuthTest, testCodeNotShown);
	CppUnit_addTest(pSuite, OAuthTest, testMetadataFailureText);
	CppUnit_addTest(pSuite, OAuthTest, testQueryNotShown);
	CppUnit_addTest(pSuite, OAuthTest, testEndpointRedacted);
	CppUnit_addTest(pSuite, OAuthTest, testLastChallengeReported);
	CppUnit_addTest(pSuite, OAuthTest, testRequireIssuer);
	CppUnit_addTest(pSuite, OAuthTest, testTokenNotSentToAuthorizationServer);
	CppUnit_addTest(pSuite, OAuthTest, testTokenTypeNotBearer);
	CppUnit_addTest(pSuite, OAuthTest, testAnswerWithoutAccessToken);
	CppUnit_addTest(pSuite, OAuthTest, testRegistrationWithoutClientId);
	CppUnit_addTest(pSuite, OAuthTest, testMetadataSizeLimit);
	CppUnit_addTest(pSuite, OAuthTest, testPlainChallengeMethodOnly);
	CppUnit_addTest(pSuite, OAuthTest, testConcurrentRefusals);
	CppUnit_addTest(pSuite, OAuthTest, testRenewal);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalRefused);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalFails);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalAfterFailure);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalMetadata);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalMetadataMoved);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalMetadataGone);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalInLaterRun);
	CppUnit_addTest(pSuite, OAuthTest, testMetadataUnavailableInLaterRun);
	CppUnit_addTest(pSuite, OAuthTest, testMetadataURLOfTokens);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalOtherServer);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalDeadline);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalDuringSignIn);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalBetweenSignIns);
	CppUnit_addTest(pSuite, OAuthTest, testRenewalEnded);
	CppUnit_addTest(pSuite, OAuthTest, testConcurrentRenewals);

	return pSuite;
}
