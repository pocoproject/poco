//
// ProviderCall.h
//
// Library: AI
// Package: Providers
// Module:  ProviderCall
//
// The HTTP plumbing the providers share. Not installed.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AI_ProviderCall_INCLUDED
#define AI_ProviderCall_INCLUDED


#include "Poco/AI/Cancellation.h"
#include "Poco/AI/LLMProvider.h"
#include "Poco/AI/MCP/HTTP/Body.h"
#include "Poco/AI/MCP/HTTP/Watchdog.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/Timeout.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/NameValueCollection.h"
#include "Poco/Net/SocketImpl.h"
#include "Poco/AutoPtr.h"
#include "Poco/Clock.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/JSON/Object.h"
#include "Poco/Mutex.h"
#include "Poco/URI.h"
#include <chrono>
#include <cstddef>
#include <initializer_list>
#include <istream>
#include <memory>
#include <optional>
#include <string>
#include <vector>


namespace Poco::AI {


using Poco::AI::MCP::HTTP::Impl::readBody;
using Poco::AI::MCP::HTTP::Impl::readAtMost;
using Poco::AI::MCP::HTTP::Impl::cutAtCharacter;
using Poco::AI::MCP::HTTP::Impl::excerpt;
using Poco::AI::MCP::HTTP::Impl::parseObject;
using Poco::AI::MCP::Impl::timespanOf;
using Poco::AI::MCP::Impl::wellFormed;


class ProviderCall
	/// One HTTP request of a provider: the session, the request, the abort a
	/// Cancellation calls while the request is sent and its response awaited
	/// and read, and the response.
{
public:
	static constexpr std::size_t MAX_ERROR_SIZE = 65536;
		/// How much of the body of an HTTP error is read.

	ProviderCall() = delete;

	ProviderCall(const LLMProvider::SessionFactory& sessionFactory, const Poco::URI& uri, const std::string& method, std::chrono::milliseconds timeout, const Poco::Net::NameValueCollection& headers = Poco::Net::NameValueCollection());
		/// Opens a session for uri. A zero timeout leaves the session's own;
		/// another bounds the connection, the send and each read. The given
		/// headers are added to the request.
		///
		/// Throws Poco::NullPointerException if the factory returns no session.

	ProviderCall(const ProviderCall&) = delete;
	ProviderCall(ProviderCall&&) = delete;
	ProviderCall& operator = (const ProviderCall&) = delete;
	ProviderCall& operator = (ProviderCall&&) = delete;

	~ProviderCall();
		/// Unregisters the abort, then closes what it used.

	[[nodiscard]] const Poco::Net::HTTPRequest& request() const;
		/// The request, with its method, path, host and HTTP version set.

	void setHeader(const std::string& name, const std::string& value);
		/// Sets a header of the request, in place of one it has with the name.
		/// To be called before send().

	void setDeadline(const Poco::Clock& deadline);
		/// Bounds the call as a whole, from the connect to the last byte of
		/// the response, while the timeout bounds each step by itself. Once
		/// the deadline has passed the connection is aborted: a step that
		/// waits throws, or reads a body that broke off, and expired() tells
		/// why. A tunnel for https behind a proxy is not aborted while it is
		/// opened: the call ends once it stands or fails. To be called before
		/// send().

	[[nodiscard]] bool expired() const;
		/// Returns true once the deadline has passed.

	void send(const std::string& body, Cancellation& cancellation);
		/// Registers the abort with cancellation, and sends the request, with
		/// body unless it is empty. The abort is registered first, so that a
		/// cancel ends the connect and the upload too, and over TLS the
		/// handshake.
		///
		/// Throws Poco::IOException when the call is cancelled before it is
		/// sent, a Poco::Net::NetException when the request does not go out
		/// (connecting, the TLS handshake or sending the head fails), and the
		/// exceptions of the session. That the body did not go out, receive()
		/// tells.

	[[nodiscard]] std::istream& receive();
		/// Receives the response head and returns the body stream, also of an
		/// answer the server sent before it had the whole request: it counts,
		/// not the write that failed as the server closed the connection.
		///
		/// Throws a Poco::Net::NetException when the body of the request did
		/// not go out and there is no answer, as the server took no more of it
		/// until the timeout or the connection broke, and the exceptions of
		/// the session.

	[[nodiscard]] std::string readError(std::istream& stream);
		/// Reads the text of an HTTP error, at most MAX_ERROR_SIZE bytes, from
		/// the stream that receive() returned. Returns what has arrived when
		/// the rest does not come, as the server is silent or the connection
		/// breaks: the status alone tells what failed.

	void boundRead();
		/// Before a read of the body: lets it wait no longer than until the
		/// deadline, if there is one.

	[[nodiscard]] const Poco::Net::HTTPResponse& response() const;
		/// The response, once received.

	[[nodiscard]] std::string networkError() const;
		/// The text of the network error the session met while reading, if any.

	[[nodiscard]] bool brokeOff(std::size_t received) const;
		/// Returns true if a body of received bytes broke off: the session met
		/// an error, or the body is shorter than its Content-Length.

private:
	void abort();
		/// Aborts the connection with SocketImpl::abortConnection(), which does
		/// not wait for a read that holds the TLS connection. The thread that
		/// runs the call closes the socket.

	void keepSocket();
		/// Once connected: the abort shuts down the socket the session has
		/// now, which is another one when the session went through a proxy.

	void shutdown();
		/// Aborts the connection of the socket, if it has one; see abort().

	[[nodiscard]] std::istream* receiveEarly();
		/// After a write that failed: receives the answer the server sent
		/// before it had the whole request (RFC 9112, section 9.5), and
		/// returns its body stream, or null if none has arrived.

	void watch();
		/// Has the watchdog hold the present socket of the session to the
		/// deadline, if there is one.

	std::unique_ptr<Poco::Net::HTTPClientSession> _pSession;
	Poco::Net::HTTPRequest _request;
	Poco::Net::HTTPResponse _response;
	Poco::FastMutex _abortMutex;
	Poco::AutoPtr<Poco::Net::SocketImpl> _pSocket;
	bool _aborted = false;
	std::unique_ptr<Cancellation::Request> _pAbort;
	std::optional<Poco::Clock> _deadline;
	std::unique_ptr<Poco::AI::MCP::HTTP::Impl::Watchdog> _pWatchdog;
};


class AnswerSize
	/// The size of what a provider keeps of a streamed answer, which has the
	/// limits of one event of the stream: a number of bytes, those of the
	/// texts, names and other values, and DEFAULT_MAX_MESSAGE_VALUES JSON
	/// values. A server that never ends an answer does not fill the memory.
	/// What replaces another part of the answer counts in its place, so that
	/// the size does not depend on the events the answer came in.
{
public:
	AnswerSize() = delete;

	explicit AnswerSize(std::size_t maxSize);
		/// Creates the size of an answer of which nothing is kept yet, with
		/// the limit in bytes.

	void addText(const std::string& text);
		/// Adds a text that is joined to one that is kept.
		///
		/// Throws Poco::DataFormatException when the answer exceeds a limit.

	void removeText(const std::string& text);
		/// Takes away a text that was added.

	void addValue(const Poco::Dynamic::Var& value);
		/// Adds a JSON value, with the names, texts and values in it.
		///
		/// Throws Poco::DataFormatException when the answer exceeds a limit.

	void addParsed(const Poco::Dynamic::Var& value);
		/// Adds the values in a JSON value whose text was added.
		///
		/// Throws Poco::DataFormatException when the answer exceeds a limit.

	void removeValue(const Poco::Dynamic::Var& value);
		/// Takes away a JSON value that was added.

private:
	struct Count
	{
		std::size_t bytes = 0;
		std::size_t values = 0;
	};

	static void add(const Poco::Dynamic::Var& value, Count& count);
		/// Adds what a JSON value counts to count.

	void add(const Count& count);

	const std::size_t _maxSize;
	std::size_t _size = 0;
	std::size_t _values = 0;
};


[[nodiscard]] Poco::URI joinURI(const Poco::URI& base, const std::string& segment);
	/// Appends a path segment to base, with exactly one slash between; the
	/// query stays.


[[nodiscard]] std::vector<std::string> requestModelIds(ProviderCall& call, const std::string& api, std::chrono::milliseconds timeout, std::size_t maxSize, Cancellation& cancellation);
	/// Makes the call, the question of a provider for its models, and returns
	/// the ids in the answer, of maxSize bytes at most, in its order. The
	/// timeout bounds the call as a whole, unless it is zero. api names the
	/// API in the exceptions.
	///
	/// Throws Poco::NotImplementedException for a status that says that the
	/// server has no listing (404, 405 or 501), Poco::Net::HTTPException for
	/// another HTTP error status, also when its text does not arrive in full,
	/// Poco::DataFormatException for an answer that is no listing,
	/// Poco::TimeoutException when the timeout has passed before the end of
	/// any other answer, a Poco::Net::NetException when it has passed before
	/// the request went out, and the exceptions of the call.


[[nodiscard]] ContentEvent::FailureCode failureCodeOf(int status, const std::string& body);
	/// The kind of failure an HTTP status that is not 200 reports. A 429
	/// with a quota error (see isQuotaError()) is QUOTA_EXCEEDED, not
	/// RATE_LIMITED: waiting does not help.


[[nodiscard]] bool isQuotaError(const Poco::JSON::Object::Ptr& pError);
	/// Returns true if an error object of an API, which may be null, says
	/// that a quota or a balance is used up or a spend limit reached: OpenAI
	/// does so with the type insufficient_quota or a code, Anthropic with
	/// enforced_spend_limit_reached in details.error_code.


[[nodiscard]] bool isCut(ChatResult::StopReason stopReason);
	/// Whether an answer that stopped for this reason is cut, so that its last
	/// tool call may have lost part of its input.


[[nodiscard]] ChatResult failed();
	/// The result of a call that failed.


[[nodiscard]] ChatResult cancelled();
	/// The result of a call that was cancelled.


void reportFailure(const LLMProvider::ContentEventCallback& onEvent, ContentEvent::FailureCode code, const std::string& text, const Poco::Net::HTTPResponse* pResponse = nullptr);
	/// Delivers a FAILURE event; with the response, also how long to wait
	/// before a retry (retry-after-ms or retry-after) and the request id the
	/// API gave the request (request-id or x-request-id).


[[nodiscard]] std::string serializeJSON(const Poco::Dynamic::Var& value);
	/// Compact JSON text of a value, with U+FFFD in place of text that is not
	/// well-formed UTF-8.


[[nodiscard]] Poco::JSON::Object::Ptr parseOrderedObject(const std::string& text);
	/// The JSON object in the data of a stream event, with its members in the
	/// order of the text, for what is sent back as it came; null for other
	/// data. Throws a Poco::Exception for an object that cannot be read or has
	/// more than DEFAULT_MAX_MESSAGE_VALUES values: without the event the
	/// answer would only seem complete.


[[nodiscard]] Poco::Dynamic::Var memberOf(const Poco::JSON::Object::Ptr& pObject, const std::string& key);
	/// A member of an object that may be null; empty when absent.


[[nodiscard]] std::string stringOf(const Poco::JSON::Object::Ptr& pObject, const std::string& key);
	/// A string member of an object that may be null; empty when absent,
	/// null or not a string.


[[nodiscard]] Poco::UInt64 countOf(const Poco::JSON::Object::Ptr& pObject, const std::string& key);
	/// A count member of an object that may be null; 0 when absent or not a
	/// non-negative integer.


void refuseRequestMembers(const Poco::JSON::Object::Ptr& pMembers, std::initializer_list<const char*> names);
	/// Throws a Poco::InvalidArgumentException naming the first of names
	/// that pMembers has: the members of the request body a provider builds
	/// itself, or cannot work with.


void mergeMembers(Poco::JSON::Object& body, const Poco::JSON::Object::Ptr& pMembers);
	/// Sets the members of pMembers in body, replacing those of the same name.


[[nodiscard]] Poco::JSON::Object::Ptr toolDefinition(const Poco::AI::MCP::Tool& tool, const std::string& schemaName, std::initializer_list<const char*> refused);
	/// The name and description of a tool, and a copy of its input schema as
	/// the member schemaName. The root of the schema is what every model API
	/// takes: its type is object, and it has properties, empty ones if the
	/// tool names none. A schema that names none and has no rule for others
	/// then also says that it allows them, as some servers take empty
	/// properties alone for a tool without input. The refused keywords, which
	/// the API does not take at the root, go into the description instead, as
	/// JSON, and with them unevaluatedProperties, which depends on them.


} // namespace Poco::AI


#endif // AI_ProviderCall_INCLUDED
