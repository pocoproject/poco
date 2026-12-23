//
// HTTPClient.cpp
//
// Library: AI/MCP/HTTP
// Package: HTTP
// Module:  HTTPClient
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/HTTP/HTTPClient.h"
#include "Poco/AI/MCP/HTTP/Body.h"
#include "Poco/AI/MCP/HTTP/EventStreamReader.h"
#include "Poco/AI/MCP/HTTP/OAuthClient.h"
#include "Poco/AI/MCP/HTTP/SessionFactory.h"
#include "Poco/AI/MCP/HTTP/Watchdog.h"
#include "Authorization.h"
#include "Headers.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Timeout.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPMessage.h"
#include "Poco/Net/MediaType.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/SocketImpl.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/Dynamic/Var.h"
#include "Poco/String.h"
#include "Poco/Logger.h"
#include "Poco/Format.h"
#include "Poco/Clock.h"
#include "Poco/Exception.h"
#include "Poco/Timespan.h"
#include <algorithm>
#include <istream>
#include <memory>
#include <ostream>
#include <string_view>
#include <utility>


namespace Poco::AI::MCP::HTTP {


namespace
{
	constexpr std::string_view LIST_SUFFIX("/list");
		/// The end of the names of the methods that list something.


	[[nodiscard]] bool readsOnly(const std::string& method)
		/// The requests that change nothing on the server, which may be sent
		/// again after an answer was lost.
	{
		return method == "server/discover" || (method.size() > LIST_SUFFIX.size() && method.ends_with(LIST_SUFFIX));
	}


	[[nodiscard]] bool beginsAsObject(const std::string& text)
		/// Returns true if the text begins as a JSON object does.
	{
		const std::size_t begin = text.find_first_not_of(" \t\r\n");
		return begin != std::string::npos && text[begin] == '{';
	}


	[[nodiscard]] Poco::JSON::Object::Ptr parse(const std::string& text, std::size_t maxValues, std::string& error)
		/// The message in text, or null, with the reason in error, when text
		/// is none or has more than maxValues values.
	{
		try
		{
			return parseMessage(text, maxValues);
		}
		catch (const MCPException& exc)
		{
			error = exc.message();
			return Poco::JSON::Object::Ptr();
		}
	}


	[[nodiscard]] Poco::ProtocolException unreadable(const std::string& text, const std::string& error)
		/// The exception for a message that cannot be parsed.
	{
		return Poco::ProtocolException("The MCP endpoint sent a message that cannot be parsed (" + error + ")", Impl::excerpt(text, ERROR_EXCERPT));
	}


	[[nodiscard]] Poco::TimeoutException noReply(const std::string& method, bool sent)
		/// The exception for a request whose deadline has passed. If sent is
		/// false, the server has not got the whole request.
	{
		if (!sent) return Poco::TimeoutException("Cannot send " + method + " to the MCP endpoint within the timeout");
		return Poco::TimeoutException("No reply from the MCP endpoint to " + method + " within the timeout");
	}


	void logLeftOut(const std::string& tool, const Poco::URI& uri, const std::string& reason)
		/// Logs that a tool of the server at uri is left out of the list.
		/// Never throws: a log that cannot be written costs no caller the list.
	{
		try
		{
			Poco::Logger& logger = Poco::Logger::get("AI.MCP.HTTPClient");
			if (logger.warning()) logger.warning("Tool %s of %s left out: %s", loggable(tool), redacted(uri), loggable(reason));
		}
		catch (...)
		{
			// There is no other place to report it.
		}
	}


	const Poco::Timespan SHORTEST_WAIT(Poco::Timespan::MILLISECONDS);
		/// The least time a read is given: a timeout of zero stands for none.


	[[nodiscard]] Poco::Timespan left(const Poco::Clock& deadline, const std::string& method, bool sent)
		/// The time left until deadline, at least the shortest wait; throws
		/// Poco::TimeoutException when it has passed.
	{
		const Poco::Timespan remaining(deadline - Poco::Clock());
		if (remaining.totalMilliseconds() <= 0) throw noReply(method, sent);
		return std::max(remaining, SHORTEST_WAIT);
	}


	[[nodiscard]] bool canReuse(Poco::Net::HTTPClientSession& session)
		/// Returns true if the answer has ended and the connection can carry
		/// another request. Does not wait for the end: a server may keep an
		/// event stream open after the reply.
	{
		try
		{
			// The session waits for the rest of an end that has come in part.
			session.socket().setReceiveTimeout(SHORTEST_WAIT);
			return session.canReuse();
		}
		catch (const Poco::Exception&)
		{
			return false;
		}
	}


	class EarlyAnswerSession: public Poco::Net::HTTPClientSession
		/// Reads the answer to a request that another session could not send
		/// to its end, on the connection of that session. It sends nothing
		/// itself and has no host, so HTTPClient::session() replaces it for
		/// the next request.
	{
	public:
		EarlyAnswerSession() = delete;

		explicit EarlyAnswerSession(const Poco::Net::StreamSocket& socket);

		[[nodiscard]] std::istream& receiveAnswer(const Poco::Net::HTTPRequest& request, Poco::Net::HTTPResponse& response);
			/// Does what receiveResponse() does, for the answer to request.

	protected:
		int write(const char* buffer, std::streamsize length) override;
			/// Drops what sending the request would write.
	};


	EarlyAnswerSession::EarlyAnswerSession(const Poco::Net::StreamSocket& socket):
		Poco::Net::HTTPClientSession(socket)
	{
	}


	std::istream& EarlyAnswerSession::receiveAnswer(const Poco::Net::HTTPRequest& request, Poco::Net::HTTPResponse& response)
	{
		// A session reads the body of an answer only after a request.
		sendRequestImpl(request);
		return receiveResponse(response);
	}


	int EarlyAnswerSession::write(const char*, std::streamsize length)
	{
		return static_cast<int>(length);
	}


	[[nodiscard]] std::istream* receiveEarlyAnswer(std::unique_ptr<Poco::Net::HTTPClientSession>& pSession, const Poco::Net::HTTPRequest& request, Poco::Net::HTTPResponse& response)
		/// Looks for an answer the server has sent before it closed the
		/// connection on which pSession has failed to send the request. The
		/// session itself reads nothing after a failed write: one that does
		/// takes its place. Returns null, and leaves pSession, if there is
		/// no answer.
	{
		if (!pSession->connected()) return nullptr;
		try
		{
			// What the server sent has arrived before the reset that made the
			// write fail: no answer is worth waiting for.
			if (!pSession->socket().poll(Poco::Timespan(0), Poco::Net::Socket::SELECT_READ)) return nullptr;
			auto pAnswer = std::make_unique<EarlyAnswerSession>(pSession->socket());
			std::istream& stream = pAnswer->receiveAnswer(request, response);
			(void) pSession->detachSocket();
			pSession = std::move(pAnswer);
			return &stream;
		}
		catch (const Poco::Exception&)
		{
			return nullptr;
		}
	}


	[[nodiscard]] std::string readRefusal(Poco::Net::HTTPClientSession& session, std::istream& stream, std::size_t maxSize, const Poco::Clock& deadline)
		/// Reads the text of a refusal, at most maxSize bytes. Returns what
		/// has arrived when the rest does not come, as the server is silent
		/// or the connection breaks. A server that has not read the whole
		/// request ends its answer with a reset.
	{
		// Does not throw at the deadline: the text may be there already. The
		// watchdog ends a text that goes on.
		const auto bound = [&session, &deadline]()
		{
			session.setReceiveTimeout(std::max(Poco::Timespan(deadline - Poco::Clock()), SHORTEST_WAIT));
		};
		std::string text;
		try
		{
			bool hasEnded = false;
			while (!hasEnded && text.size() < maxSize)
			{
				// No more than what is there: a read that fails loses what it
				// has read.
				const auto available = static_cast<std::size_t>(std::max<std::streamsize>(1, stream.rdbuf()->in_avail()));
				const std::string next = Impl::readAtMost(stream, std::min(available, maxSize - text.size()), bound);
				hasEnded = next.empty();
				text += next;
			}
		}
		catch (const Poco::Exception&)
		{
			// The status says what failed.
		}
		return text;
	}
}


HTTPClient::HTTPClient(const Poco::URI& endpoint, SessionFactory sessionFactory):
	_uri(endpoint),
	_sessionFactory(std::move(sessionFactory)),
	_maxResponseSize(DEFAULT_MAX_MESSAGE_SIZE),
	_maxResponseValues(DEFAULT_MAX_MESSAGE_VALUES),
	_sessionUsed(false)
{
}


HTTPClient::~HTTPClient() = default;


void HTTPClient::setOAuthClient(std::shared_ptr<OAuthClient> pOAuthClient)
{
	if (pOAuthClient != nullptr && pOAuthClient->endpoint() != _uri)
	{
		throw Poco::InvalidArgumentException("The OAuth client is for another MCP endpoint", redacted(pOAuthClient->endpoint()));
	}
	Poco::FastMutex::ScopedLock lock(_mutex);
	_pOAuthClient = std::move(pOAuthClient);
}


void HTTPClient::setRequestHook(RequestHook hook)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_hook = std::move(hook);
}


void HTTPClient::setMaxResponseSize(std::size_t maxSize)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_maxResponseSize = maxSize;
}


std::size_t HTTPClient::getMaxResponseSize() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _maxResponseSize;
}


void HTTPClient::setMaxResponseValues(std::size_t maxValues)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_maxResponseValues = maxValues;
}


std::size_t HTTPClient::getMaxResponseValues() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _maxResponseValues;
}


void HTTPClient::toolsListed(std::vector<Tool>& tools)
{
	std::map<std::string, std::vector<ParamHeader>> paramHeaders;
	std::vector<Tool> valid;
	for (Tool& tool: tools)
	{
		std::vector<Tool::HeaderAnnotation> annotations;
		try
		{
			annotations = tool.headerAnnotations();
		}
		catch (const Poco::DataFormatException& exc)
		{
			logLeftOut(tool.name, _uri, exc.displayText());
			continue;
		}
		std::vector<ParamHeader>& headers = paramHeaders[tool.name];
		for (Tool::HeaderAnnotation& annotation: annotations)
		{
			headers.push_back(ParamHeader{"Mcp-Param-" + annotation.name, std::move(annotation.path)});
		}
		valid.push_back(std::move(tool));
	}
	tools = std::move(valid);
	Poco::FastMutex::ScopedLock lock(_mutex);
	_paramHeaders = std::move(paramHeaders);
}


void HTTPClient::addHeaders(Poco::Net::HTTPRequest& httpRequest, const Poco::JSON::Object::Ptr& request) const
{
	const std::string method = request->getValue<std::string>("method");
	if (!isPlain(method) || method.empty())
	{
		throw Poco::InvalidArgumentException("An MCP method name must be printable ASCII", method);
	}
	httpRequest.set("MCP-Protocol-Version", PROTOCOL_VERSION);
	httpRequest.set("Mcp-Method", method);

	const Poco::JSON::Object::Ptr pParams = request->isObject("params") ? request->getObject("params") : Poco::JSON::Object::Ptr();
	if (pParams.isNull()) return;
	const std::string nameKey = method == "resources/read" ? "uri" : "name";
	if (method == "tools/call" || method == "prompts/get" || method == "resources/read")
	{
		const Poco::Dynamic::Var name = pParams->get(nameKey);
		if (name.isString())
		{
			httpRequest.set("Mcp-Name", headerValue(name.extract<std::string>()));
		}
	}
	if (method == "tools/call" && pParams->get("name").isString())
	{
		std::vector<ParamHeader> headers;
		{
			Poco::FastMutex::ScopedLock lock(_mutex);
			const auto it = _paramHeaders.find(pParams->getValue<std::string>("name"));
			if (it != _paramHeaders.end()) headers = it->second;
		}
		const Poco::JSON::Object::Ptr pArguments = Poco::AI::MCP::Impl::objectMember(pParams, "arguments");
		for (const ParamHeader& header: headers)
		{
			std::string text;
			if (!renderParam(valueAt(pArguments, header.path), text)) continue;
			const std::string value = headerValue(text);
			if (value.size() <= MAX_HEADER_VALUE) httpRequest.set(header.name, value);
		}
	}
}


Poco::Net::HTTPClientSession& HTTPClient::session(bool& reused)
{
	// A session without a host cannot reconnect by itself, e.g. one attached
	// to a tunnel: it serves one request.
	if (_pSession != nullptr && _sessionUsed && _pSession->getHost().empty())
	{
		_pSession.reset();
	}
	// Once the time of the connection is over, the session connects again by
	// itself, and the request is the first of a connection.
	reused = _pSession != nullptr && _sessionUsed && canReuse(*_pSession);
	// A kept connection the server has closed, which shows as readable while
	// no answer is due, is not used again.
	if (_pSession != nullptr && _sessionUsed && _pSession->connected())
	{
		try
		{
			if (_pSession->socket().poll(Poco::Timespan(0), Poco::Net::Socket::SELECT_READ | Poco::Net::Socket::SELECT_ERROR))
			{
				_pSession.reset();
			}
		}
		catch (const Poco::Exception&)
		{
			_pSession.reset();
		}
	}
	if (_pSession == nullptr)
	{
		_pSession = Impl::newSession(_sessionFactory, _uri);
		_pSession->setKeepAlive(true);
		_sessionUsed = false;
		reused = false;
	}
	return *_pSession;
}


Poco::JSON::Object::Ptr HTTPClient::exchange(const Poco::JSON::Object::Ptr& request)
{
	std::shared_ptr<OAuthClient> pOAuthClient;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		pOAuthClient = _pOAuthClient;
	}
	// The renewal has a time limit of its own, and takes nothing from that of
	// the request.
	if (pOAuthClient != nullptr) pOAuthClient->renew();
	Poco::JSON::Object::Ptr pRequest = request;
	for (int authorizations = 0;; ++authorizations)
	{
		// One deadline for the request and the one time it may be sent again.
		// A request sent again after an authorization, which takes as long
		// as its user takes, has its own.
		const Poco::Clock deadline = Poco::Clock() + MCP::Impl::timespanOf(getTimeout()).totalMicroseconds();
		bool retry = false;
		Refusal refusal;
		Poco::JSON::Object::Ptr pReply = post(pRequest, deadline, retry, pOAuthClient, refusal);
		if (retry)
		{
			// As a new request, with an id of its own: the server may have
			// the first one.
			Poco::JSON::Object::Ptr pAgain = new Poco::JSON::Object(*pRequest);
			pAgain->set("id", nextId());
			pReply = post(pAgain, deadline, retry, pOAuthClient, refusal);
		}
		if (refusal.status == 0) return pReply;

		// The server asks for a token, or for one of a wider scope. It did
		// not serve the request, which goes out again as a new one.
		if (authorizations >= MAX_AUTHORIZATIONS)
		{
			const std::map<std::string, std::string> parameters = bearerChallenge(refusal.challenge);
			const std::string error = challengeParameter(parameters, "error");
			throw OAuthException(Poco::format("The MCP endpoint still answers HTTP %d after %d authorizations", refusal.status, authorizations),
				error.empty() ? std::string() : errorText(error, challengeParameter(parameters, "error_description")));
		}
		pOAuthClient->authorize(refusal.status, refusal.challenge, refusal.token, authorizations > 0);
		Poco::JSON::Object::Ptr pAgain = new Poco::JSON::Object(*pRequest);
		pAgain->set("id", nextId());
		pRequest = pAgain;
	}
}


Poco::JSON::Object::Ptr HTTPClient::post(const Poco::JSON::Object::Ptr& request, const Poco::Clock& deadline, bool& retry, const std::shared_ptr<OAuthClient>& pOAuthClient, Refusal& refusal)
{
	retry = false;
	refusal = Refusal();
	const Request::Id id = request->get("id");
	const std::string method = request->getValue<std::string>("method");
	const std::string body = serialize(request);

	Poco::Net::HTTPRequest httpRequest(Poco::Net::HTTPRequest::HTTP_POST, requestTarget(_uri), Poco::Net::HTTPMessage::HTTP_1_1);
	// The Host header names the endpoint, whatever the session is connected to
	// (a factory may hand out a session through a proxy or a tunnel).
	httpRequest.setHost(_uri.getHost(), _uri.getPort());
	httpRequest.setContentType("application/json");
	httpRequest.set("Accept", "application/json, text/event-stream");
	addHeaders(httpRequest, request);
	httpRequest.setContentLength(static_cast<std::streamsize>(body.size()));
	std::string token;
	if (pOAuthClient != nullptr)
	{
		// In the header, never in the URL, and with every request.
		token = pOAuthClient->accessToken();
		if (!token.empty()) httpRequest.set("Authorization", "Bearer " + token);
	}

	RequestHook hook;
	std::size_t maxSize = 0;
	std::size_t maxValues = 0;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		hook = _hook;
		maxSize = _maxResponseSize;
		maxValues = _maxResponseValues;
	}
	if (hook) hook(httpRequest);

	bool sent = false;
	// Every step that waits gets the time that is left: the connection, the
	// request, the head of the answer and each read of its body.
	const Poco::Timespan sendTime = left(deadline, method, sent);
	bool reused = false;
	session(reused).setTimeout(sendTime);
	const auto bound = [this, &deadline, &method, &sent]()
	{
		const Poco::Timespan remaining = left(deadline, method, sent);
		if (_pSession->connected()) _pSession->socket().setReceiveTimeout(remaining);
	};
	if (_pSession->connected())
	{
		_pSession->socket().setSendTimeout(sendTime);
		_pSession->socket().setReceiveTimeout(sendTime);
	}
	Poco::Net::HTTPResponse response;
	std::istream* pStream = nullptr;
	// From connecting to the end of the reply, the exchange as a whole is
	// bounded by the deadline too, but for the lookup of a host name and the
	// steps that open a tunnel through a proxy, on a socket of their own.
	std::unique_ptr<Impl::Watchdog> pWatchdog;
	const Poco::Net::SocketImpl* pWatched = nullptr;
	const auto watch = [this, &deadline, &pWatchdog, &pWatched]()
	{
		// With a tunnel the session gets another socket.
		if (_pSession->socket().impl() == pWatched) return;
		pWatchdog = std::make_unique<Impl::Watchdog>(_pSession->socket(), deadline);
		pWatched = _pSession->socket().impl();
	};
	const auto dropSession = [this, &pWatchdog]()
	{
		// An orderly end over TLS would wait for the server.
		if (_pSession->connected()) _pSession->socket().impl()->abortConnection();
		pWatchdog.reset();
		_pSession.reset();
	};
	try
	{
		// The session factory may have used up the time.
		bound();
		watch();
		std::ostream& os = _pSession->sendRequest(httpRequest);
		if (Poco::Clock() >= deadline)
		{
			// The server would act on the request, and its answer would be
			// lost. The head alone does nothing, and has to go out: a session
			// that ends with it in its buffer connects again to send it.
			os.flush();
			throw noReply(method, sent);
		}
		watch();
		os << body;
		os.flush();
		// The session opens another tunnel when the server has closed the
		// kept one.
		watch();
		if (os.bad())
		{
			// The server may have answered without reading the whole request,
			// and closed the connection, see RFC 9112, section 9.5. A 408 on a
			// kept connection only says that its time was over.
			pStream = receiveEarlyAnswer(_pSession, httpRequest, response);
			if (pStream == nullptr || (reused && response.getStatus() == Poco::Net::HTTPResponse::HTTP_REQUEST_TIMEOUT))
			{
				if (_pSession->networkException() != nullptr) _pSession->networkException()->rethrow();
				throw Poco::IOException("Cannot send the request to the MCP endpoint");
			}
		}
		else
		{
			sent = true;
			bound();
			pStream = &_pSession->receiveResponse(response);
			// A head that ends at the deadline may be cut.
			if (pWatchdog->fired()) throw noReply(method, sent);
			if (reused && response.getStatus() == Poco::Net::HTTPResponse::HTTP_REQUEST_TIMEOUT && !response.getKeepAlive())
			{
				// As above: the server ended the connection while the request
				// was on its way, and has not got it.
				sent = false;
				throw Poco::IOException("The MCP endpoint closed the connection");
			}
		}
	}
	catch (const Poco::IOException&)
	{
		const bool late = pWatchdog != nullptr && pWatchdog->fired();
		dropSession();
		if (late) throw noReply(method, sent);
		// Once more, on a new connection: a request that cannot have reached
		// the server, or one that only reads. A tool call the server may have
		// run is not repeated.
		if (_sessionUsed && (!sent || readsOnly(method)) && Poco::Clock() < deadline)
		{
			retry = true;
			return Poco::JSON::Object::Ptr();
		}
		throw;
	}
	catch (...)
	{
		dropSession();
		// A step whose own timeout comes before the watchdog is late too.
		(void) left(deadline, method, sent);
		throw;
	}
	_sessionUsed = true;

	try
	{
		const int status = static_cast<int>(response.getStatus());
		const bool success = status >= Poco::Net::HTTPResponse::HTTP_OK && status < Poco::Net::HTTPResponse::HTTP_MULTIPLE_CHOICES
			&& status != Poco::Net::HTTPResponse::HTTP_ACCEPTED;
		// The server took the token.
		if (success && pOAuthClient != nullptr && !token.empty()) pOAuthClient->accepted(token);
		const bool eventStream = response.has(Poco::Net::HTTPMessage::CONTENT_TYPE)
			&& Poco::Net::MediaType(response.getContentType()).matches("text", "event-stream");
		if (success && eventStream)
		{
			EventStreamReader reader(*pStream, maxSize);
			reader.setReadGuard(bound);
			EventStreamReader::Event event;
			while (reader.next(event))
			{
				if (!event.type.empty() && event.type != "message") continue;
				std::string error;
				const Poco::JSON::Object::Ptr pMessage = parse(event.data, maxValues, error);
				// It may be the reply, and then no other comes.
				if (pMessage.isNull() && beginsAsObject(event.data)) throw unreadable(event.data, error);
				if (isReply(pMessage, id))
				{
					if (canReuse(*_pSession)) pWatchdog.reset();
					else dropSession();
					return pMessage;
				}
			}
			// A chunked stream that broke off ends as if it were complete; the
			// session knows better.
			if (_pSession->networkException() != nullptr) _pSession->networkException()->rethrow();
			throw Poco::IOException("The MCP event stream ended before the reply to " + method);
		}

		// The status of a refusal says enough, whatever comes of its text.
		const std::string text = success ? Impl::readBody(*pStream, maxSize, bound) : readRefusal(*_pSession, *pStream, maxSize, deadline);
		// A body that broke off reads as a shorter one: the watchdog, the
		// session or the length the answer promised tells.
		if (success && pWatchdog->fired()) throw noReply(method, sent);
		if (success && Impl::brokeOff(*_pSession, response, text.size()))
		{
			if (_pSession->networkException() != nullptr) _pSession->networkException()->rethrow();
			throw Poco::IOException("The answer of the MCP endpoint to " + method + " broke off");
		}
		pWatchdog.reset();
		if (status == Poco::Net::HTTPResponse::HTTP_ACCEPTED)
		{
			throw Poco::ProtocolException("The MCP endpoint accepted the request without a reply");
		}
		if (pOAuthClient != nullptr && (status == Poco::Net::HTTPResponse::HTTP_UNAUTHORIZED || status == Poco::Net::HTTPResponse::HTTP_FORBIDDEN))
		{
			std::string challenge;
			for (const auto& header: response)
			{
				if (Poco::icompare(header.first, "WWW-Authenticate") != 0) continue;
				if (!challenge.empty()) challenge += ", ";
				challenge += header.second;
			}
			// Another token would not change any other 403.
			if (status == Poco::Net::HTTPResponse::HTTP_UNAUTHORIZED || challengeParameter(bearerChallenge(challenge), "error") == "insufficient_scope")
			{
				refusal.status = status;
				refusal.challenge = challenge;
				refusal.token = token;
				// A server that has not read the whole request may close the
				// connection at any time: the request that goes out again
				// takes another one.
				dropSession();
				return Poco::JSON::Object::Ptr();
			}
		}
		std::string error;
		const Poco::JSON::Object::Ptr pMessage = parse(text, maxValues, error);
		if (success)
		{
			if (pMessage.isNull())
			{
				if (beginsAsObject(text)) throw unreadable(text, error);
				throw Poco::ProtocolException("The MCP endpoint did not answer with a JSON object", Impl::excerpt(text, ERROR_EXCERPT));
			}
			if (!isReply(pMessage, id))
			{
				throw Poco::ProtocolException("The MCP endpoint answered another request");
			}
			return pMessage;
		}
		if ((status == Poco::Net::HTTPResponse::HTTP_BAD_REQUEST || status == Poco::Net::HTTPResponse::HTTP_NOT_FOUND)
			&& !pMessage.isNull() && pMessage->isObject("error"))
		{
			if (!isReply(pMessage, id))
			{
				throw Poco::ProtocolException("The MCP endpoint answered another request");
			}
			// Without the end of the answer, the connection carries no other
			// request.
			if (!canReuse(*_pSession)) dropSession();
			return pMessage;
		}
		throw Poco::Net::HTTPException(Poco::format("The MCP endpoint answered HTTP %d %s", status, response.getReason()), Impl::excerpt(text, ERROR_EXCERPT));
	}
	catch (...)
	{
		const bool late = pWatchdog != nullptr && pWatchdog->fired();
		dropSession();
		if (late) throw noReply(method, sent);
		throw;
	}
}


} // namespace Poco::AI::MCP::HTTP
