//
// ProviderCall.cpp
//
// Library: AI
// Package: Providers
// Module:  ProviderCall
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ProviderCall.h"
#include "Poco/AI/MCP/HTTP/SessionFactory.h"
#include "Poco/AI/MCP/HTTP/EventStreamReader.h"
#include "Poco/AI/MCP/MCP.h"
#include "Poco/Net/HTTPMessage.h"
#include "Poco/Net/Socket.h"
#include "Poco/Net/StreamSocket.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/ParseHandler.h"
#include "Poco/JSON/Parser.h"
#include "Poco/JSON/Stringifier.h"
#include "Poco/DateTime.h"
#include "Poco/DateTimeParser.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/Format.h"
#include "Poco/NumberParser.h"
#include "Poco/String.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/Exception.h"
#include "Poco/Net/NetException.h"
#include <algorithm>
#include <chrono>
#include <sstream>
#include <typeinfo>
#include <utility>


namespace Poco::AI {


namespace
{
	using FailureCode = ContentEvent::FailureCode;

	const Poco::Timespan SHORTEST_WAIT(Poco::Timespan::MILLISECONDS);
		/// The shortest receive timeout: a zero one waits forever, and some
		/// platforms count in milliseconds.

	constexpr int HTTP_OVERLOADED = 529;
		/// The status with which the Anthropic API says that it is overloaded.


	class EarlyAnswerSession: public Poco::Net::HTTPClientSession
		/// Reads the answer to a request that another session could not send
		/// to its end, on the connection of that session: after a write that
		/// failed a session reads no answer. This one sends nothing.
	{
	public:
		EarlyAnswerSession() = delete;

		explicit EarlyAnswerSession(const Poco::Net::StreamSocket& socket);

		[[nodiscard]] std::istream& receiveAnswer(const Poco::Net::HTTPRequest& request, Poco::Net::HTTPResponse& response);
			/// Does what receiveResponse() does, for the answer to request.

	protected:
		[[nodiscard]] int write(const char* buffer, std::streamsize length) override;
			/// Drops what sending the request would write.
	};


	EarlyAnswerSession::EarlyAnswerSession(const Poco::Net::StreamSocket& socket):
		Poco::Net::HTTPClientSession(socket)
	{
	}


	std::istream& EarlyAnswerSession::receiveAnswer(const Poco::Net::HTTPRequest& request, Poco::Net::HTTPResponse& response)
	{
		// A session reads an answer only after a request. sendRequest() would
		// sign in to the global proxy, and read the answer as that of the proxy.
		sendRequestImpl(request);
		return receiveResponse(response);
	}


	int EarlyAnswerSession::write(const char*, std::streamsize length)
	{
		return static_cast<int>(length);
	}


	[[nodiscard]] Poco::Dynamic::Var copyOf(const Poco::Dynamic::Var& value)
		/// A copy of a JSON value; objects and arrays recursively.
	{
		if (value.type() == typeid(Poco::JSON::Object::Ptr))
		{
			const Poco::JSON::Object::Ptr& pObject = value.extract<Poco::JSON::Object::Ptr>();
			if (pObject == nullptr) return value;
			Poco::JSON::Object::Ptr pCopy = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
			for (const std::string& name: pObject->getNames()) pCopy->set(name, copyOf(pObject->get(name)));
			return pCopy;
		}
		if (value.type() == typeid(Poco::JSON::Array::Ptr))
		{
			const Poco::JSON::Array::Ptr& pArray = value.extract<Poco::JSON::Array::Ptr>();
			if (pArray == nullptr) return value;
			Poco::JSON::Array::Ptr pCopy = new Poco::JSON::Array;
			for (const auto& element: *pArray) pCopy->add(copyOf(element));
			return pCopy;
		}
		return value;
	}


	[[nodiscard]] std::string reasonOf(const Poco::Exception& exc)
		/// The message of an exception, or its name when it has none, as a
		/// timeout during a TLS handshake has none.
	{
		const std::string& message = exc.message();
		// In a build with stack traces there is one after the message.
		return message.empty() || message.front() == '\n' ? exc.name() + message : message;
	}


	[[nodiscard]] std::chrono::milliseconds retryAfterOf(const Poco::Net::HTTPResponse& response)
		/// How long the response asks to wait: retry-after-ms, or retry-after
		/// in seconds or as an HTTP date; zero when it does not say. The value
		/// comes from the server and is taken up to a day, before it is
		/// multiplied, so that no value overflows.
	{
		constexpr std::chrono::hours MAX_WAIT{24};
		Poco::Int64 value = 0;
		if (Poco::NumberParser::tryParse64(Poco::trim(response.get("retry-after-ms", "")), value) && value > 0)
		{
			return std::min<std::chrono::milliseconds>(std::chrono::milliseconds(value), MAX_WAIT);
		}
		const std::string text = Poco::trim(response.get("retry-after", ""));
		if (Poco::NumberParser::tryParse64(text, value))
		{
			return std::clamp<std::chrono::seconds>(std::chrono::seconds(value), std::chrono::seconds::zero(), MAX_WAIT);
		}
		Poco::DateTime date;
		int timeZone = 0;
		if (!text.empty() && Poco::DateTimeParser::tryParse(Poco::DateTimeFormat::HTTP_FORMAT, text, date, timeZone))
		{
			const std::chrono::microseconds wait(date.timestamp() - Poco::Timestamp());
			return std::chrono::duration_cast<std::chrono::milliseconds>(std::clamp<std::chrono::microseconds>(wait, std::chrono::microseconds::zero(), MAX_WAIT));
		}
		return std::chrono::milliseconds::zero();
	}
}


ProviderCall::ProviderCall(const LLMProvider::SessionFactory& sessionFactory, const Poco::URI& uri, const std::string& method, std::chrono::milliseconds timeout, const Poco::Net::NameValueCollection& headers):
	_pSession(Poco::AI::MCP::HTTP::Impl::newSession(sessionFactory, uri)),
	_request(method, uri.getPathAndQuery().empty() ? std::string("/") : uri.getPathAndQuery(), Poco::Net::HTTPMessage::HTTP_1_1)
{
	if (timeout > std::chrono::milliseconds::zero())
	{
		_pSession->setTimeout(timespanOf(timeout));
	}
	// The Host header names the endpoint, whatever the session is connected to
	// (a factory may hand out a session through a proxy or a tunnel).
	_request.setHost(uri.getHost(), uri.getPort());
	for (const auto& header: headers)
	{
		_request.set(header.first, header.second);
	}
}


ProviderCall::~ProviderCall()
{
	// Once the abort is unregistered it neither runs nor will be called.
	_pAbort.reset();
}


const Poco::Net::HTTPRequest& ProviderCall::request() const
{
	return _request;
}


void ProviderCall::setHeader(const std::string& name, const std::string& value)
{
	_request.set(name, value);
}


void ProviderCall::setDeadline(const Poco::Clock& deadline)
{
	_deadline = deadline;
}


bool ProviderCall::expired() const
{
	if (!_deadline.has_value()) return false;
	// The watchdog measures the time by itself and may be a little ahead.
	return Poco::Clock() >= *_deadline || (_pWatchdog != nullptr && _pWatchdog->fired());
}


void ProviderCall::send(const std::string& body, Cancellation& cancellation)
{
	_pSocket = Poco::AutoPtr<Poco::Net::SocketImpl>(_pSession->socket().impl(), true);
	_pAbort = std::make_unique<Cancellation::Request>(cancellation, [this]() { abort(); });
	{
		Poco::FastMutex::ScopedLock lock(_abortMutex);
		if (_aborted) throw Poco::IOException("The call was cancelled before it was sent");
	}
	if (!body.empty())
	{
		_request.setContentLength(static_cast<std::streamsize>(body.size()));
	}
	watch();
	std::ostream* pOut = nullptr;
	try
	{
		pOut = &_pSession->sendRequest(_request);
	}
	catch (const Poco::Net::HTTPException& exc)
	{
		// Not an answer of the server: a proxy opened no tunnel to it.
		throw Poco::Net::NetException(reasonOf(exc), exc);
	}
	catch (const Poco::Net::NetException&)
	{
		throw;
	}
	catch (const Poco::Exception& exc)
	{
		// The request did not go out, e.g. connecting timed out: the server
		// was not reached.
		throw Poco::Net::NetException(reasonOf(exc), exc, exc.code());
	}
	// The head goes out before the abort is repeated: when its first write
	// fails, a session that keeps its connection sends the whole request on
	// another one, which no cancel would end.
	pOut->flush();
	keepSocket();
	// Again: through a proxy the session has another socket than it had.
	watch();
	*pOut << body;
	pOut->flush();
}


std::istream& ProviderCall::receive()
{
	boundRead();
	const Poco::Exception* pFailure = _pSession->networkException();
	if (pFailure != nullptr)
	{
		std::istream* pStream = receiveEarly();
		if (pStream != nullptr) return *pStream;
		if (dynamic_cast<const Poco::Net::NetException*>(pFailure) == nullptr)
		{
			// As when the head does not go out: a timeout or a broken pipe
			// would look like a failure of the answer.
			throw Poco::Net::NetException(reasonOf(*pFailure), *pFailure, pFailure->code());
		}
	}
	return _pSession->receiveResponse(_response);
}


std::istream* ProviderCall::receiveEarly()
{
	try
	{
		// What the server sent has arrived before the reset that made the
		// write fail: no answer is worth waiting for, also when what there is
		// to read is no more than an interim answer or a TLS session ticket.
		if (!_pSession->socket().poll(Poco::Timespan(), Poco::Net::Socket::SELECT_READ)) return nullptr;
		const Poco::Timespan timeout = _pSession->getReceiveTimeout();
		_pSession->setReceiveTimeout(SHORTEST_WAIT);
		auto pAnswer = std::make_unique<EarlyAnswerSession>(_pSession->socket());
		std::istream& stream = pAnswer->receiveAnswer(_request, _response);
		pAnswer->setReceiveTimeout(timeout);
		static_cast<void>(_pSession->detachSocket());
		_pSession = std::move(pAnswer);
		return &stream;
	}
	catch (const Poco::Exception&)
	{
		return nullptr;
	}
}


std::string ProviderCall::readError(std::istream& stream)
{
	const Poco::AI::MCP::HTTP::EventStreamReader::ReadGuard bound = [this]() { boundRead(); };
	std::string text;
	try
	{
		bool hasEnded = false;
		while (!hasEnded && text.size() < MAX_ERROR_SIZE)
		{
			// Byte by byte: a read that fails loses what it has read.
			const std::string next = readAtMost(stream, 1, bound);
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


void ProviderCall::boundRead()
{
	if (!_deadline.has_value()) return;
	const Poco::Timespan left(*_deadline - Poco::Clock());
	_pSession->setReceiveTimeout(std::max(left, SHORTEST_WAIT));
}


const Poco::Net::HTTPResponse& ProviderCall::response() const
{
	return _response;
}


void ProviderCall::abort()
{
	Poco::FastMutex::ScopedLock lock(_abortMutex);
	_aborted = true;
	// Still connecting, or sending the head: the socket the session had
	// when the call began. keepSocket() repeats the abort for a socket that
	// had no connection yet.
	shutdown();
}


void ProviderCall::keepSocket()
{
	Poco::FastMutex::ScopedLock lock(_abortMutex);
	_pSocket = Poco::AutoPtr<Poco::Net::SocketImpl>(_pSession->socket().impl(), true);
	if (_aborted) shutdown();
}


void ProviderCall::shutdown()
{
	if (_pSocket == nullptr) return;
	_pSocket->abortConnection();
}


void ProviderCall::watch()
{
	if (!_deadline.has_value()) return;
	_pWatchdog = std::make_unique<Poco::AI::MCP::HTTP::Impl::Watchdog>(_pSession->socket(), *_deadline);
}


std::string ProviderCall::networkError() const
{
	const Poco::Exception* pException = _pSession->networkException();
	return pException != nullptr ? pException->displayText() : std::string();
}


bool ProviderCall::brokeOff(std::size_t received) const
{
	return Poco::AI::MCP::HTTP::Impl::brokeOff(*_pSession, _response, received);
}


AnswerSize::AnswerSize(std::size_t maxSize):
	_maxSize(maxSize)
{
}


void AnswerSize::addText(const std::string& text)
{
	if (text.size() > _maxSize - _size) throw Poco::DataFormatException("The answer exceeds the size limit");
	_size += text.size();
}


void AnswerSize::removeText(const std::string& text)
{
	_size -= text.size();
}


void AnswerSize::addValue(const Poco::Dynamic::Var& value)
{
	Count count;
	add(value, count);
	add(count);
}


void AnswerSize::addParsed(const Poco::Dynamic::Var& value)
{
	Count count;
	add(value, count);
	count.bytes = 0;
	add(count);
}


void AnswerSize::removeValue(const Poco::Dynamic::Var& value)
{
	Count count;
	add(value, count);
	_size -= count.bytes;
	_values -= count.values;
}


void AnswerSize::add(const Count& count)
{
	if (count.bytes > _maxSize - _size) throw Poco::DataFormatException("The answer exceeds the size limit");
	if (count.values > Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES - _values) throw Poco::DataFormatException("The answer has too many JSON values");
	_size += count.bytes;
	_values += count.values;
}


void AnswerSize::add(const Poco::Dynamic::Var& value, Count& count)
{
	++count.values;
	if (value.type() == typeid(Poco::JSON::Object::Ptr))
	{
		const Poco::JSON::Object::Ptr& pObject = value.extract<Poco::JSON::Object::Ptr>();
		if (pObject == nullptr) return;
		for (const auto& [name, member]: *pObject)
		{
			count.bytes += name.size();
			add(member, count);
		}
	}
	else if (value.type() == typeid(Poco::JSON::Array::Ptr))
	{
		const Poco::JSON::Array::Ptr& pArray = value.extract<Poco::JSON::Array::Ptr>();
		if (pArray == nullptr) return;
		for (const Poco::Dynamic::Var& element: *pArray) add(element, count);
	}
	else if (value.isString())
	{
		count.bytes += value.extract<std::string>().size();
	}
	else if (!value.isEmpty())
	{
		count.bytes += value.toString().size();
	}
}


Poco::URI joinURI(const Poco::URI& base, const std::string& segment)
{
	Poco::URI uri(base);
	std::string path = uri.getPath();
	if (path.empty() || path.back() != '/') path += '/';
	path += segment;
	uri.setPath(path);
	return uri;
}


std::vector<std::string> requestModelIds(ProviderCall& call, const std::string& api, std::chrono::milliseconds timeout, std::size_t maxSize, Cancellation& cancellation)
{
	if (timeout > std::chrono::milliseconds::zero()) call.setDeadline(Poco::Clock() + timespanOf(timeout).totalMicroseconds());
	const std::string late = "The " + api + " API did not list its models in time";
	const Poco::AI::MCP::HTTP::EventStreamReader::ReadGuard bound = [&call]() { call.boundRead(); };
	bool sent = false;
	int status = Poco::Net::HTTPResponse::HTTP_OK;
	try
	{
		call.send(std::string(), cancellation);
		sent = true;
		std::istream& stream = call.receive();
		status = static_cast<int>(call.response().getStatus());
		if (status == Poco::Net::HTTPResponse::HTTP_NOT_FOUND || status == Poco::Net::HTTPResponse::HTTP_METHOD_NOT_ALLOWED || status == Poco::Net::HTTPResponse::HTTP_NOT_IMPLEMENTED)
		{
			throw Poco::NotImplementedException("The server has no model listing", call.request().getHost(), status);
		}
		if (status != Poco::Net::HTTPResponse::HTTP_OK)
		{
			throw Poco::Net::HTTPException(Poco::format("%s API error %d", api, status), excerpt(call.readError(stream)), status);
		}
		const std::string text = readBody(stream, maxSize, bound);
		if (call.brokeOff(text.size()))
		{
			throw Poco::IOException("The model list of the " + api + " API broke off", call.networkError());
		}
		const Poco::JSON::Object::Ptr pRoot = parseObject(text);
		if (pRoot == nullptr || !pRoot->isArray("data"))
		{
			throw Poco::DataFormatException("The model list is not an object with a data array");
		}
		std::vector<std::string> ids;
		const Poco::JSON::Array::Ptr pData = pRoot->getArray("data");
		for (std::size_t i = 0; i < pData->size(); ++i)
		{
			const std::string id = stringOf(pData->getObject(static_cast<unsigned>(i)), "id");
			if (!id.empty()) ids.push_back(id);
		}
		return ids;
	}
	catch (const Poco::TimeoutException&)
	{
		// The timer of a read that waits for the deadline may be a little early.
		throw Poco::TimeoutException(late, call.request().getHost());
	}
	catch (const Poco::Exception&)
	{
		// A connection that is aborted fails in many ways, and a chunked body
		// may even look complete. An error status holds as it is.
		if (!call.expired() || status != Poco::Net::HTTPResponse::HTTP_OK) throw;
		if (!sent) throw Poco::Net::NetException("The " + api + " API was not reached in time", call.request().getHost());
		throw Poco::TimeoutException(late, call.request().getHost());
	}
}


FailureCode failureCodeOf(int status, const std::string& body)
{
	if (status == Poco::Net::HTTPResponse::HTTP_UNAUTHORIZED || status == Poco::Net::HTTPResponse::HTTP_FORBIDDEN) return FailureCode::UNAUTHENTICATED;
	if (status == Poco::Net::HTTPResponse::HTTP_PAYMENT_REQUIRED) return FailureCode::QUOTA_EXCEEDED;
	if (status == Poco::Net::HTTPResponse::HTTP_TOO_MANY_REQUESTS)
	{
		const Poco::JSON::Object::Ptr pRoot = parseObject(body);
		return pRoot != nullptr && isQuotaError(pRoot->getObject("error")) ? FailureCode::QUOTA_EXCEEDED : FailureCode::RATE_LIMITED;
	}
	if (status == Poco::Net::HTTPResponse::HTTP_SERVICE_UNAVAILABLE || status == HTTP_OVERLOADED) return FailureCode::OVERLOADED;
	if (status >= Poco::Net::HTTPResponse::HTTP_INTERNAL_SERVER_ERROR) return FailureCode::SERVER_ERROR;
	return FailureCode::REQUEST_REJECTED;
}


bool isQuotaError(const Poco::JSON::Object::Ptr& pError)
{
	if (pError == nullptr) return false;
	if (stringOf(pError, "type") == "insufficient_quota") return true;
	const std::string code = stringOf(pError, "code");
	for (const char* quota: {"insufficient_quota", "credit_balance_exhausted", "organization_spend_limit_exceeded", "project_spend_limit_exceeded", "api_key_spend_limit_exceeded", "organization_usage_limit_exceeded"})
	{
		if (code == quota) return true;
	}
	return stringOf(pError->getObject("details"), "error_code") == "enforced_spend_limit_reached";
}


bool isCut(ChatResult::StopReason stopReason)
{
	return stopReason == ChatResult::StopReason::MAX_TOKENS || stopReason == ChatResult::StopReason::STOP_SEQUENCE
		|| stopReason == ChatResult::StopReason::CONTENT_FILTER;
}


ChatResult failed()
{
	ChatResult result;
	result.stopReason = ChatResult::StopReason::FAILURE;
	return result;
}


ChatResult cancelled()
{
	ChatResult result;
	result.stopReason = ChatResult::StopReason::CANCELLED;
	return result;
}


void reportFailure(const LLMProvider::ContentEventCallback& onEvent, FailureCode code, const std::string& text, const Poco::Net::HTTPResponse* pResponse)
{
	ContentEvent event;
	event.type = ContentEvent::Type::FAILURE;
	event.code = code;
	event.text = text;
	if (pResponse != nullptr)
	{
		event.retryAfter = retryAfterOf(*pResponse);
		event.requestId = pResponse->get("request-id", pResponse->get("x-request-id", ""));
	}
	if (onEvent != nullptr) onEvent(event);
}


std::string serializeJSON(const Poco::Dynamic::Var& value)
{
	std::ostringstream os;
	Poco::JSON::Stringifier::stringify(value, os);
	return wellFormed(os.str());
}


Poco::JSON::Object::Ptr parseOrderedObject(const std::string& text)
{
	try
	{
		Poco::JSON::Parser parser(new Poco::JSON::ParseHandler(true));
		parser.setValueLimit(Poco::AI::MCP::DEFAULT_MAX_MESSAGE_VALUES);
		const Poco::Dynamic::Var parsed = parser.parse(text);
		if (parsed.type() == typeid(Poco::JSON::Object::Ptr)) return parsed.extract<Poco::JSON::Object::Ptr>();
	}
	catch (const Poco::Exception&)
	{
		const std::size_t begin = text.find_first_not_of(" \t\r\n");
		if (begin != std::string::npos && text[begin] == '{') throw;
	}
	return Poco::JSON::Object::Ptr();
}


Poco::Dynamic::Var memberOf(const Poco::JSON::Object::Ptr& pObject, const std::string& key)
{
	return pObject == nullptr ? Poco::Dynamic::Var() : pObject->get(key);
}


std::string stringOf(const Poco::JSON::Object::Ptr& pObject, const std::string& key)
{
	const Poco::Dynamic::Var value = memberOf(pObject, key);
	return value.isString() ? value.extract<std::string>() : std::string();
}


Poco::UInt64 countOf(const Poco::JSON::Object::Ptr& pObject, const std::string& key)
{
	const Poco::Dynamic::Var value = memberOf(pObject, key);
	if (!value.isInteger()) return 0;
	try
	{
		const Poco::Int64 count = value.convert<Poco::Int64>();
		return count > 0 ? static_cast<Poco::UInt64>(count) : 0;
	}
	catch (const Poco::Exception&)
	{
		return 0;
	}
}


void refuseRequestMembers(const Poco::JSON::Object::Ptr& pMembers, std::initializer_list<const char*> names)
{
	if (pMembers == nullptr) return;
	for (const char* name: names)
	{
		if (pMembers->has(name)) throw Poco::InvalidArgumentException("The provider builds this request member itself, or cannot work with it", name);
	}
}


void mergeMembers(Poco::JSON::Object& body, const Poco::JSON::Object::Ptr& pMembers)
{
	if (pMembers == nullptr) return;
	// Copies: stringifying a JSON object writes into it, and calls that run
	// at once share the object of the settings.
	for (const std::string& name: pMembers->getNames())
	{
		body.set(name, copyOf(pMembers->get(name)));
	}
}


Poco::JSON::Object::Ptr toolDefinition(const Poco::AI::MCP::Tool& tool, const std::string& schemaName, std::initializer_list<const char*> refused)
{
	// toObject() copies the schema, so that requests serialized on several
	// threads share no object.
	Poco::JSON::Object::Ptr pSchema = tool.toObject()->getObject("inputSchema");
	Poco::JSON::Object::Ptr pRules = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	const auto describe = [&pSchema, &pRules](const char* keyword)
	{
		if (!pSchema->has(keyword)) return;
		pRules->set(keyword, pSchema->get(keyword));
		pSchema->remove(keyword);
	};
	for (const char* keyword: refused) describe(keyword);
	// It allows the properties that the keywords beside it name.
	if (pRules->size() > 0) describe("unevaluatedProperties");
	pSchema->set("type", "object");
	if (!pSchema->isObject("properties"))
	{
		pSchema->set("properties", Poco::JSON::Object::Ptr(new Poco::JSON::Object));
		// Some servers let a model write nothing but {} for empty properties
		// alone. That is right only for a tool without a schema.
		const bool hasRule = pSchema->has("additionalProperties") || pSchema->has("unevaluatedProperties");
		if (tool.inputSchema != nullptr && !hasRule) pSchema->set("additionalProperties", true);
	}

	std::string description = tool.description;
	if (pRules->size() > 0)
	{
		if (!description.empty()) description += '\n';
		description += "The input must also match this JSON Schema: " + serializeJSON(pRules);
	}
	Poco::JSON::Object::Ptr pDefinition = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pDefinition->set("name", tool.name);
	if (!description.empty()) pDefinition->set("description", description);
	pDefinition->set(schemaName, pSchema);
	return pDefinition;
}


} // namespace Poco::AI
