//
// HTTPClient.h
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  HTTPClient
//
// Definition of the HTTPClient class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCPHTTP_HTTPClient_INCLUDED
#define AIMCPHTTP_HTTPClient_INCLUDED


#include "Poco/AI/MCP/HTTP/HTTP.h"
#include "Poco/AI/MCP/Client.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/JSON/Object.h"
#include "Poco/Mutex.h"
#include "Poco/Clock.h"
#include "Poco/URI.h"
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>


namespace Poco::AI::MCP::HTTP {


class OAuthClient;


class AIMCPHTTP_API HTTPClient: public Poco::AI::MCP::Client
	/// The Streamable HTTP transport of MCP protocol revision 2026-07-28: every
	/// request is a POST of one JSON-RPC message to the MCP endpoint.
	///
	/// Each request carries the headers MCP-Protocol-Version, Mcp-Method and,
	/// for tools/call, resources/read and prompts/get, Mcp-Name, and for a
	/// tool call the Mcp-Param headers the tool's input schema asks for with
	/// x-mcp-header. A value that is not plain printable ASCII, or that has
	/// leading or trailing spaces, is sent in the base64 form the transport
	/// defines. listTools() leaves out tools whose x-mcp-header annotations
	/// are invalid.
	///
	/// A tool call goes out without the Mcp-Param header of an argument that
	/// no header can carry, and a server that checks the headers refuses it
	/// with HEADER_MISMATCH. Such an argument is a number with a fraction, an
	/// integer beyond 2^53-1, an array, an object, or a text whose header
	/// value would have more than 8192 characters, the most that
	/// Poco::Net::HTTPServer reads: in the base64 form, a text of more than
	/// 6135 bytes. The Mcp-Name header is never left out, as the transport
	/// requires it: a Poco::Net::HTTPServer refuses a request with a longer
	/// name or URI, with a 400 that gives no reason.
	///
	/// The reply is a JSON object or an event stream; on an event stream the
	/// client passes over the notifications before the reply. An event that
	/// begins as a JSON object and cannot be parsed may be the reply: it ends
	/// the request with a Poco::ProtocolException. A JSON-RPC error in a 400
	/// or 404 answer becomes an MCPException with the error's code; any other
	/// status that is not 200 becomes a Poco::Net::HTTPException with the
	/// status and the start of the body. The head of such an answer is
	/// enough: if the body does not arrive in full before the timeout, breaks
	/// off or is over the size limit, the exception has the part that
	/// arrived. This holds also for a server that answers before it has read
	/// the whole request and then closes the connection, e.g. with a 413; on
	/// Windows, though, a reset of the connection discards an answer that has
	/// not been read, and the request fails with a Poco::Net::NetException.
	/// As long as such a server keeps the connection open, the client sends
	/// the request to its end before it reads the answer. Replies are limited
	/// in size and in the number of their values.
	/// The whole request, from connecting and the TLS handshake to the end of
	/// its reply, must take no longer than the client's timeout, or it ends
	/// with a Poco::TimeoutException: a reply that trickles in times out too.
	/// The client shuts the connection down at the deadline, from a thread
	/// that waits for it.
	///
	/// Some steps that set up a connection count for the timeout too, but do
	/// not end at the deadline. The session factory and the lookup of a host
	/// name have no limit. Each step that opens a tunnel through a proxy can
	/// take the whole timeout: connecting to it, every single read of its
	/// answer, and the TLS handshake in the tunnel. Of a request whose time
	/// is over when the connection stands, the server gets no more than the
	/// head.
	///
	/// The Mcp-Param headers of a tool come from its definition, which
	/// listTools() reads. callTool() answered with HEADER_MISMATCH lists the
	/// tools again and calls once more, as the specification asks of a client:
	/// a tool called before it was listed, or whose definition changed, gets
	/// its headers that way.
	///
	/// A client that is given an OAuthClient sends its access token with
	/// every request. A token that has expired is renewed before the request
	/// (see OAuthClient::renew()), which takes up to
	/// OAuthClient::Params::timeout besides the timeout of the request, and
	/// ends the request with an OAuthException if the application changes the
	/// tokens meanwhile. On a 401, or a 403 whose challenge asks for a wider
	/// scope (insufficient_scope), the OAuthClient gets a token, which may
	/// take the user through an authorization, and the request goes out again
	/// as a new one, with the whole timeout. A request ends with an
	/// OAuthException that names the error of the last challenge if the server
	/// also refuses it with a token the user has just signed in for, and asks
	/// for no other scope, or if it still refuses it after a few
	/// authorizations. Any other 403 is handled as without an OAuthClient.
	///
	/// A request to the local host goes without a proxy.
	///
	/// The client keeps its session for later requests. It opens a new one
	/// when the server has closed the kept connection, for a request that
	/// goes out again with another token, and when the event stream of a reply
	/// has not ended with the reply: the client does not wait for its end. A
	/// request that fails on a kept session is sent once more on a new one,
	/// as a new request with an id of its own, only when it cannot have
	/// reached the server, or when it only reads (server/discover and the
	/// lists): a tool call the server may already have run is not repeated.
	/// A 408 with which the server closes a kept connection says that it has
	/// not got the request.
	///
	/// A request that fails, with a refusal, a timeout or another error, ends
	/// its connection at once, and so does a reply whose event stream goes on
	/// behind it. Over TLS the client then sends no closing message
	/// (close_notify), and the server may report a connection that was cut
	/// off. A JSON-RPC error in a 400 or 404 answer that has arrived in full
	/// is a reply: the connection stays.
{
public:
	using SessionFactory = std::function<std::unique_ptr<Poco::Net::HTTPClientSession>(const Poco::URI& uri)>;
		/// Creates a client session for requests to uri. The host, port, proxy
		/// and transport security of the session are the factory's choice. The
		/// caller keeps a session with a host for later requests and lets it
		/// reconnect; a session without a host, e.g. one attached to a tunnel,
		/// serves one request. An application supplies its own factory to use a
		/// particular TLS context, a proxy that needs special handling, or a
		/// tunnel. A factory that cannot serve uri throws; it must not return
		/// null. The caller removes the proxy of a session for a uri of the
		/// local host that the factory has not connected.

	using RequestHook = std::function<void (Poco::Net::HTTPRequest& request)>;
		/// Called for every request once the client has set its headers, e.g.
		/// to add an Authorization header.

	static constexpr int MAX_AUTHORIZATIONS = 3;
		/// How many times at most the client has its OAuthClient get a token
		/// for one request.

	HTTPClient() = delete;

	explicit HTTPClient(const Poco::URI& endpoint, SessionFactory sessionFactory = SessionFactory());
		/// Creates a client of the MCP endpoint. Sessions come from the given
		/// factory, or from createClientSession() when it is empty.

	HTTPClient(const HTTPClient&) = delete;
	HTTPClient(HTTPClient&&) = delete;
	HTTPClient& operator = (const HTTPClient&) = delete;
	HTTPClient& operator = (HTTPClient&&) = delete;

	~HTTPClient() override;
		/// Destroys the client.

	[[nodiscard]] const Poco::URI& endpoint() const;
		/// Returns the MCP endpoint.

	void setRequestHook(RequestHook hook);
		/// Sets the hook called for every request.

	void setOAuthClient(std::shared_ptr<OAuthClient> pOAuthClient);
		/// Sets the OAuth client that gets the access tokens of the requests,
		/// for the endpoint of this client; null for none.
		///
		/// Throws Poco::InvalidArgumentException for an OAuth client of
		/// another endpoint, whose tokens are not for this one.

	void setMaxResponseSize(std::size_t maxSize);
		/// Sets the limit, in bytes, of a reply; 16 MB by default.

	[[nodiscard]] std::size_t getMaxResponseSize() const;
		/// Returns the limit of a reply.

	void setMaxResponseValues(std::size_t maxValues);
		/// Sets the limit of the values of a reply (see
		/// Poco::JSON::Parser::setValueLimit()), DEFAULT_MAX_MESSAGE_VALUES
		/// by default; zero is no limit. A reply with more ends the request
		/// with a Poco::ProtocolException.

	[[nodiscard]] std::size_t getMaxResponseValues() const;
		/// Returns the limit of the values of a reply.

protected:
	[[nodiscard]] Poco::JSON::Object::Ptr exchange(const Poco::JSON::Object::Ptr& request) override;
		/// Posts the request to the MCP endpoint and returns the reply in its
		/// answer, as the documentation of the class describes.

	void toolsListed(std::vector<Tool>& tools) override;
		/// Drops the tools whose x-mcp-header annotations are invalid, and
		/// remembers the Mcp-Param headers of the others.

private:
	struct ParamHeader
	{
		std::string name;
		std::vector<std::string> path;
	};

	struct Refusal
		/// An answer of the server that asks for authorization.
	{
		int status = 0;
			/// 401 or 403; zero for an answer that asks for none.
		std::string challenge;
			/// The WWW-Authenticate headers of the answer, joined with commas.
		std::string token;
			/// The access token the request was sent with; empty for none.
	};

	struct Attempt;

	[[nodiscard]] Poco::JSON::Object::Ptr post(const Poco::JSON::Object::Ptr& request, const Poco::Clock& deadline, bool& retry, const std::shared_ptr<OAuthClient>& pOAuthClient, Refusal& refusal);
	void prepareRequest(Attempt& attempt, Poco::Net::HTTPRequest& httpRequest, const Poco::JSON::Object::Ptr& request, const std::string& body, const std::shared_ptr<OAuthClient>& pOAuthClient) const;
		/// Sets the headers of httpRequest, and the access token in the
		/// attempt.
	void addHeaders(Poco::Net::HTTPRequest& httpRequest, const Poco::JSON::Object::Ptr& request) const;
	void prepareSession(Attempt& attempt);
		/// Gets the session, and gives it the time that is left.
	[[nodiscard]] Poco::Net::HTTPClientSession& session(bool& reused);
	void send(Attempt& attempt, Poco::Net::HTTPRequest& httpRequest, const std::string& body);
		/// Sends the request. Attempt::sent stays false if the body does not
		/// go out to its end: the server may have answered all the same.
	void receiveHead(Attempt& attempt, const Poco::Net::HTTPRequest& httpRequest);
		/// Receives the head of the answer, also of one that came before the
		/// request went out to its end.
	[[nodiscard]] Poco::JSON::Object::Ptr readReply(Attempt& attempt, const std::shared_ptr<OAuthClient>& pOAuthClient, Refusal& refusal);
		/// Returns the reply in the body of the answer, or null, with refusal
		/// set, if the server asks for authorization. Drops the session if it
		/// throws.
	[[nodiscard]] Poco::JSON::Object::Ptr replyInEventStream(Attempt& attempt);
	[[nodiscard]] Poco::JSON::Object::Ptr replyInBody(Attempt& attempt);
	[[nodiscard]] Poco::JSON::Object::Ptr replyInRefusal(Attempt& attempt, const std::shared_ptr<OAuthClient>& pOAuthClient, Refusal& refusal);
		/// For an answer whose status is no success. Returns the JSON-RPC
		/// error with which a 400 or 404 answers the request, or null, with
		/// refusal set, if the server asks for authorization. Throws in all
		/// other cases.
	void boundRead(const Attempt& attempt);
		/// Gives the next read of the session the time that is left. Throws
		/// Poco::TimeoutException if there is none.
	void watch(Attempt& attempt);
		/// Has the watchdog watch the present socket of the session.
	void dropSession(Attempt& attempt);
		/// Ends the connection at once, the watchdog and the session.

	const Poco::URI _uri;
	const SessionFactory _sessionFactory;
	mutable Poco::FastMutex _mutex;
	RequestHook _hook;
	std::shared_ptr<OAuthClient> _pOAuthClient;
	std::size_t _maxResponseSize = DEFAULT_MAX_MESSAGE_SIZE;
	std::size_t _maxResponseValues = DEFAULT_MAX_MESSAGE_VALUES;
	std::map<std::string, std::vector<ParamHeader>> _paramHeaders;
	std::unique_ptr<Poco::Net::HTTPClientSession> _pSession;
	bool _sessionUsed = false;
};


//
// inlines
//
inline const Poco::URI& HTTPClient::endpoint() const
{
	return _uri;
}


} // namespace Poco::AI::MCP::HTTP


#endif // AIMCPHTTP_HTTPClient_INCLUDED
