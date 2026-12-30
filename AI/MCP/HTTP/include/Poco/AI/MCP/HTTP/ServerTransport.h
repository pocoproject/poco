//
// ServerTransport.h
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  ServerTransport
//
// Definition of the ServerTransport class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AIMCPHTTP_ServerTransport_INCLUDED
#define AIMCPHTTP_ServerTransport_INCLUDED


#include "Poco/AI/MCP/HTTP/HTTP.h"
#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/Net/HTTPServerRequest.h"
#include "Poco/Net/HTTPServerResponse.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/NameValueCollection.h"
#include "Poco/JSON/Object.h"
#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>


namespace Poco::AI::MCP::HTTP {


class AIMCPHTTP_API ServerTransport
	/// The server side of the Streamable HTTP transport of MCP revision
	/// 2026-07-28, for one endpoint of a host's HTTP server. The revision is
	/// stateless: every POST carries one JSON-RPC message and gets one reply,
	/// a JSON object, or 202 Accepted without a body for a notification. The
	/// transport keeps no session and opens no stream but the one that
	/// carries the reply of a request, so every other method, GET and DELETE
	/// among them, gets 405.
	///
	/// A handler that sends notifications ahead of its reply, as
	/// RequestContext::progress() does, has handle() answer with an event
	/// stream (text/event-stream) that carries the notifications and then
	/// the reply, if the Accept header of the request names
	/// text/event-stream. For other clients, and with answer(), which
	/// returns the reply alone, the notifications are dropped, unless the
	/// context of the host has a notify function of its own.
	///
	/// For such a client handle() also keeps a subscriptions/listen request
	/// open: its event stream carries the acknowledgement and then the
	/// notifications of the subscription, with a comment line now and then
	/// when there is nothing to tell, until the client closes the stream or
	/// the server ends its subscriptions (Server::closeSubscriptions()). A
	/// subscription holds the thread that serves its request for as long as
	/// it lasts, so their number is limited, and the HTTP server needs
	/// threads for them besides those for its other requests. That thread
	/// sends the messages of the subscription, so that a client that is slow
	/// to read holds up nobody else; one that falls far behind loses its
	/// subscription. With answer() the server has no such method.
	///
	/// The host's HTTP server must pass the request headers on as they were
	/// sent, with Poco::Net::HTTPServerParams::setAutoDecodeHeaders(false)
	/// (the default). If setAutoDecodeHeaders(true) is enabled, RFC 2047
	/// encoded words would be decoded before the MCP headers are checked;
	/// the transport answers every request of such a server with 500 and
	/// INTERNAL_ERROR, and logs why at the error level.
	///
	/// The host signs the caller in and passes the request context with the
	/// identity. The transport checks what the protocol asks of a request, in
	/// this order:
	///
	///   - the method: POST, else 405 with an Allow header;
	///   - the Origin header, when there is one: an allowed origin, else 403,
	///     which keeps out the pages of other sites (DNS rebinding);
	///   - the Content-Type: application/json, else 415;
	///   - the Accept header, when there is one, on one line or on several:
	///     a range that takes application/json, else 406;
	///   - the size of the body: at most maxMessageSize bytes, else 413;
	///   - the body: as long as its Content-Length, and JSON of at most
	///     maxMessageValues values, else 400 with PARSE_ERROR; one object,
	///     not a batch, else 400 with INVALID_REQUEST;
	///   - the MCP headers: each comes once at most, and an
	///     MCP-Protocol-Version or Mcp-Method header that is sent matches
	///     the message. A request whose _meta object names
	///     this revision carries both, the Mcp-Name header of tools/call,
	///     prompts/get and resources/read, with the name or the URI, and the
	///     Mcp-Param headers of the arguments with a value that the input
	///     schema of the tool marks with x-mcp-header. A header for a marked
	///     argument that is absent or null is a mismatch: a gateway that
	///     reads the headers would see a value that the tool does not get.
	///     An Mcp-Param header that the schema does not name is ignored. A
	///     value with other characters than printable ASCII and tabs is
	///     refused; a value in the base64 form is decoded first; an integer
	///     argument is compared as a number. An argument that no header can
	///     carry, which is a number with a fraction, an integer beyond
	///     2^53-1, an array or an object, is a mismatch, with a header or
	///     without one, and so is a text too long for a header, which comes
	///     without one. A mismatch gets 400 with HEADER_MISMATCH. A header
	///     value with a control character other than a tab, or with more than
	///     8192 characters, does not reach the transport: the HTTP server
	///     refuses the request with 400 and no message.
	///
	/// The refusals before the body carry no message, and a request refused
	/// before its body was read ends its connection.
	///
	/// The RequestContext a handler gets tells with isCancelled() what the
	/// context of the host tells, and that the client has closed its
	/// connection or the HTTP server has shut it down, which counts as a
	/// cancel; a handler that runs long asks it now and then. For a client
	/// that has only finished sending see Params::cancelOnHalfClose. On Linux,
	/// Android, Apple platforms and Windows this is so over http and https,
	/// whatever the client has sent behind its request. On another system,
	/// over TLS or while more waits behind the request, only a write that
	/// fails shows it: a handler whose notifications go out on an event
	/// stream learns it with the next one or two, any other only what the
	/// context of the host tells.
	///
	/// The server then answers the message. Its reply goes out with 200, but
	/// for the errors that refuse a request before its method runs:
	/// METHOD_NOT_FOUND gets 404; INVALID_REQUEST, UNSUPPORTED_PROTOCOL_VERSION,
	/// MISSING_REQUIRED_CLIENT_CAPABILITY and any error of a request without a
	/// complete _meta object get 400. A request without a _meta object or of
	/// another revision, e.g. the initialize request of an earlier one, goes to
	/// the server without the header checks, so that its reply names what is
	/// missing, or the revision the server implements. A reply that cannot be
	/// written as JSON, because a handler put a value without a JSON form
	/// into its result, e.g. a Poco::Timespan, is replaced by an INTERNAL_ERROR
	/// with the id of the request, which gets 500 unless it ends an event
	/// stream; the reason is logged at the error level.
	///
	/// Browsers send a cross-origin request only after a preflight request,
	/// and read its reply only with CORS headers: a host that serves the pages
	/// of other origins answers the preflight and adds the headers itself.
	///
	/// The transport keeps no state between requests: one serves the requests
	/// of all threads.
{
public:
	static constexpr std::size_t DEFAULT_MAX_REQUEST_SIZE = 1024*1024;
		/// The default limit of a request body, in bytes. It is smaller than
		/// the limit of a message of the stdio transport, as a server answers
		/// many requests at once.

	static constexpr std::size_t DEFAULT_MAX_REQUEST_VALUES = 100*1000;
		/// The default limit of the values of a request. It is smaller than
		/// the limit of a message of the stdio transport as well.

	static constexpr std::size_t DEFAULT_MAX_SUBSCRIPTIONS = 8;
		/// The default limit of subscriptions.

	static constexpr std::chrono::seconds DEFAULT_KEEP_ALIVE{15};
		/// The default time between the comment lines of a silent
		/// subscription stream.

	struct Params
		/// The settings of a transport.
	{
		std::size_t maxMessageSize = DEFAULT_MAX_REQUEST_SIZE;
			/// The limit of a request body, in bytes. The transport holds the
			/// body of a request and its JSON in memory while it answers. The
			/// JSON of a body of text takes a few times the size of the body,
			/// that of a body of many small values far more, which is what
			/// maxMessageValues limits. Each worker thread of the HTTPServer
			/// may need that much at once, so choose the limits with that in
			/// mind.
		std::size_t maxMessageValues = DEFAULT_MAX_REQUEST_VALUES;
			/// The limit of the values of a request: its objects, arrays,
			/// strings, numbers, booleans and nulls; zero is no limit. A value
			/// takes up to about 1 KB of memory, so the JSON of a request takes
			/// up to about 100 MB with the default limits, if it is nothing but
			/// empty objects.
		std::vector<std::string> allowedOrigins;
			/// The origins a browser may send a request from, as it names
			/// them: scheme://host, and :port unless it is the default one.
			/// "*" allows every origin. A request without an Origin header,
			/// from a client that is no browser, needs none.
		std::string loggerName = "AI.MCP.HTTP.ServerTransport";
			/// The logger of the transport.

		std::size_t maxSubscriptions = DEFAULT_MAX_SUBSCRIPTIONS;
			/// The most subscriptions the server may have for the transport
			/// to take another subscriptions/listen request; one beyond gets
			/// 503. Each holds a thread of the HTTP server. Zero switches
			/// subscriptions off: server/discover offers none, and the
			/// request gets METHOD_NOT_FOUND.

		std::chrono::milliseconds keepAlive = DEFAULT_KEEP_ALIVE;
			/// How long a subscription stream may stay silent before it gets
			/// a comment line, which keeps intermediaries from closing it and
			/// shows whether the client has gone. Must be above zero.
			///
			/// A client that closes its connection frees its slot and its
			/// thread at once. Where only a write that fails shows that it has
			/// gone (see ServerTransport), it frees them with the first or
			/// second message or comment line that follows, after up to two of
			/// these intervals. If it subscribes again before that, it holds
			/// two slots.
			///
			/// A client whose network has vanished frees them after one or
			/// two of these intervals on Linux, Android, Apple platforms and
			/// Windows: there the system closes the connection of a subscriber
			/// that acknowledges no data for half this time, or for a second
			/// if that is longer, on Linux and Android also of one that takes
			/// no data. A host that wants another time sets the option of the
			/// socket itself: TCP_USER_TIMEOUT on Linux and Android,
			/// TCP_RXT_CONNDROPTIME on Apple platforms, TCP_MAXRT on Windows.
			/// On Windows only a shorter time has an effect, as a longer one
			/// may be the default of the system. Elsewhere the client holds
			/// them until TCP gives up, which can take many minutes.

		bool cancelOnHalfClose = true;
			/// Whether a client that has shut down its side of the connection
			/// counts as gone. Until a write fails, one that has closed the
			/// connection looks the same as one that has only finished sending
			/// and still reads. With true, both are cancelled. With false,
			/// neither is before a write fails or the connection is reset: a
			/// client that closes its connection then holds a subscription as
			/// long as keepAlive describes it for one whose write must fail,
			/// and a handler that sends nothing does not learn of it. The stop
			/// of the HTTP server cancels in any case.
	};

	struct Reply
		/// What the transport answers a request.
	{
		Poco::Net::HTTPResponse::HTTPStatus status = Poco::Net::HTTPResponse::HTTP_OK;
		Poco::JSON::Object::Ptr message;
			/// The JSON-RPC message of the body; null for no body.
		Poco::Net::NameValueCollection headers;
			/// Headers to send besides Content-Type and Content-Length.
	};

	ServerTransport() = default;
		/// Creates a transport with the default settings.

	explicit ServerTransport(const Params& params);
		/// Creates a transport. Throws Poco::InvalidArgumentException if the
		/// keep-alive time is not above zero.

	[[nodiscard]] Reply answer(Server& server, Poco::Net::HTTPServerRequest& request, const RequestContext& context = RequestContext()) const;
		/// Reads the body of the request, checks the request and has the
		/// server answer its message, with the context the host gives. Never
		/// throws: what fails in it is a 500 with INTERNAL_ERROR.

	[[nodiscard]] Reply answer(Server& server, const Poco::Net::HTTPServerRequest& request, const std::string& body, const RequestContext& context = RequestContext()) const;
		/// Answers a request whose body the host has read itself. Never
		/// throws.

	void send(const Reply& reply, Poco::Net::HTTPServerResponse& response) const;
		/// Sends a reply. One whose message cannot be written as JSON goes
		/// out as 500 with INTERNAL_ERROR and the id of the message, with the
		/// headers of the reply. Throws what the response throws when it
		/// cannot be sent.

	void handle(Server& server, Poco::Net::HTTPServerRequest& request, Poco::Net::HTTPServerResponse& response, const RequestContext& context = RequestContext()) const;
		/// Answers the request and sends the reply, as a JSON object, or at
		/// the end of an event stream once the handler of the request has
		/// sent a notification. Never throws: a reply that cannot be sent,
		/// because the client has gone away, is dropped.

	[[nodiscard]] bool allowsOrigin(const std::string& origin) const;
		/// Returns true if a request may come from the origin.

	[[nodiscard]] static Reply unavailable();
		/// The reply of a host that has no server to answer the request now:
		/// 503 with INTERNAL_ERROR.

	[[nodiscard]] const Params& params() const;
		/// Returns the settings of the transport.

private:
	[[nodiscard]] bool refuse(const Poco::Net::HTTPServerRequest& request, Reply& reply) const;
	class EventStream;
	class Listening;

	void serveSubscription(const Server& server, const Poco::Net::HTTPServerRequest& request, const RequestContext& context, EventStream& stream, Listening& listening) const;
	void logEnd(const Listening& listening, const std::optional<std::string>& failure) const;
	[[nodiscard]] Reply answerRequest(Server& server, Poco::Net::HTTPServerRequest& request, const RequestContext& context, Listening* pListening) const;
	[[nodiscard]] Reply answerMessage(Server& server, const Poco::Net::HTTPServerRequest& request, const std::string& body, const RequestContext& context, Listening* pListening) const;
	[[nodiscard]] Reply dispatchMessage(Server& server, const Poco::Net::HTTPServerRequest& request, const Poco::JSON::Object::Ptr& pMessage, const RequestContext& context, Listening* pListening) const;
	[[nodiscard]] Reply tooLarge() const;
	[[nodiscard]] Reply decodedHeaders() const;
	[[nodiscard]] Reply failed(const std::string& what, const Request::Id& id = Request::Id()) const;
	[[nodiscard]] std::string bodyOf(Reply& reply) const;
		/// The message of the reply as JSON, or an empty string without one.
		/// A reply that cannot be written becomes an INTERNAL_ERROR with its
		/// id, and the reason is logged.

	Params _params;
};


//
// inlines
//
inline const ServerTransport::Params& ServerTransport::params() const
{
	return _params;
}


} // namespace Poco::AI::MCP::HTTP


#endif // AIMCPHTTP_ServerTransport_INCLUDED
