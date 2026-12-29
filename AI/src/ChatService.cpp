//
// ChatService.cpp
//
// Library: AI
// Package: Chat
// Module:  ChatService
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/ChatService.h"
#include "ChatLog.h"
#include "ProviderCall.h"
#include "Poco/AI/AnthropicProvider.h"
#include "Poco/AI/OpenAIProvider.h"
#include "Poco/AI/OpenAIResponsesProvider.h"
#include "Poco/AI/Cancellation.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/Timeout.h"
#include "Poco/Ascii.h"
#include "Poco/Bugcheck.h"
#include "Poco/Environment.h"
#include "Poco/URI.h"
#include "Poco/Exception.h"
#include "Poco/JSONString.h"
#include "Poco/Message.h"
#include "Poco/Net/NetException.h"
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <exception>
#include <set>
#include <utility>


namespace Poco::AI {


namespace
{
	using StopReason = ChatResult::StopReason;
	using FailureCode = ContentEvent::FailureCode;

	constexpr std::chrono::milliseconds RETRY_INTERVAL = std::chrono::seconds(10);
		/// How long a provider that did not list its models is not asked for
		/// them again, but by retry() or a turn that looks for a server.


	[[nodiscard]] bool findPlaceholder(const std::string& url, std::size_t& begin, std::size_t& end)
		/// Finds a name in brackets in url, such as [server]: begin at its '[',
		/// end after its ']'. An IPv6 address in brackets is no name.
	{
		for (std::size_t pos = url.find('['); pos != std::string::npos; pos = url.find('[', pos + 1))
		{
			std::size_t i = pos + 1;
			if (i >= url.size() || !(Poco::Ascii::isAlpha(url[i]) || url[i] == '_')) continue;
			while (i < url.size() && (Poco::Ascii::isAlphaNumeric(url[i]) || url[i] == '_')) ++i;
			if (i < url.size() && url[i] == ']')
			{
				begin = pos;
				end = i + 1;
				return true;
			}
		}
		return false;
	}


	[[nodiscard]] std::string baseUrlOf(const ProviderSettings& settings)
	{
		return settings.baseUrl.empty() ? ProviderSettings::defaultBaseUrl(settings.effectiveKind()) : settings.baseUrl;
	}


	[[nodiscard]] std::string withoutUserInfo(const std::string& url)
		/// The URL without the user name and password it may carry, for the
		/// status of a provider and the log.
	{
		try
		{
			Poco::URI uri(url);
			if (uri.getUserInfo().empty()) return url;
			uri.setUserInfo(std::string());
			return uri.toString();
		}
		catch (const Poco::SyntaxException&)
		{
			return "(a URL that cannot be parsed)";
		}
	}


	[[nodiscard]] bool hasPlaceholder(const std::string& url)
	{
		std::size_t begin = 0;
		std::size_t end = 0;
		return findPlaceholder(url, begin, end);
	}


	void detach(ProviderSettings& settings)
		/// Gives the settings an object of request members of their own. Copies
		/// of settings share this object, and the host may change what it has.
	{
		if (settings.requestMembers == nullptr) return;
		Poco::JSON::Object::Ptr pMembers = new Poco::JSON::Object;
		mergeMembers(*pMembers, settings.requestMembers);
		settings.requestMembers = pMembers;
	}


	[[nodiscard]] ChatSettings detached(ChatSettings settings)
		/// The settings with every provider detached.
	{
		for (ProviderSettings& entry: settings.providers) detach(entry);
		return settings;
	}


	void checkRequestMembers(const ProviderSettings& entry)
		/// Throws Poco::InvalidArgumentException if entry has a request member
		/// that the provider class of its kind builds itself. The class alone
		/// knows them: its constructor refuses them.
	{
		const std::string kind = entry.effectiveKind();
		try
		{
			if (kind == "anthropic")
			{
				AnthropicProvider::Params params;
				params.requestMembers = entry.requestMembers;
				const AnthropicProvider provider(params);
			}
			else if (kind == "openai-responses")
			{
				OpenAIResponsesProvider::Params params;
				params.requestMembers = entry.requestMembers;
				const OpenAIResponsesProvider provider(params);
			}
			else
			{
				OpenAIProvider::Params params;
				params.requestMembers = entry.requestMembers;
				const OpenAIProvider provider(params);
			}
		}
		catch (const Poco::InvalidArgumentException& exc)
		{
			// A client gets the text up to its first stack trace.
			throw Poco::InvalidArgumentException(Poco::AI::MCP::Impl::withoutTrace(exc.message()), entry.name);
		}
	}


	[[nodiscard]] std::string textOf(const Poco::JSON::Object::Ptr& pObject)
		/// The JSON text of an object; empty for null.
	{
		return pObject == nullptr ? std::string() : serializeJSON(pObject);
	}


	[[nodiscard]] std::string sentenceFor(FailureCode code)
		/// What failed, for the user of the chat.
	{
		switch (code)
		{
		case FailureCode::UNAUTHENTICATED: return "The provider did not authorize the chat: the key is missing, wrong or lacks the permission";
		case FailureCode::RATE_LIMITED: return "The provider gets too many requests; try again later";
		case FailureCode::QUOTA_EXCEEDED: return "The quota of the chat at the provider is used up";
		case FailureCode::OVERLOADED: return "The provider is overloaded; try again later";
		case FailureCode::SERVER_ERROR: return "The provider failed with an error of its own";
		case FailureCode::REQUEST_REJECTED: return "The provider rejected the request; the conversation may be too long for the model";
		case FailureCode::MALFORMED_TOOL_INPUT: return "The model called a tool with an input that is not valid";
		case FailureCode::STREAM_INTERRUPTED: return "The answer broke off before its end";
		case FailureCode::STREAM_ERROR: return "The provider reported an error in the middle of its answer";
		case FailureCode::PROVIDER_FAILED: return "The provider cannot be reached";
		case FailureCode::NO_ANSWER: return "The provider gave no answer";
		default: return "The call of the model failed";
		}
	}


	[[nodiscard]] Poco::JSON::Object::Ptr errorEvent(const std::string& content, const std::string& detail, FailureCode code)
		/// An error event, whose detail has no stack trace (see logTrace()).
	{
		const std::string shown = Poco::AI::MCP::Impl::withoutTrace(detail);
		Poco::JSON::Object::Ptr pEvent = new Poco::JSON::Object;
		pEvent->set("type", "error");
		pEvent->set("content", content);
		if (!shown.empty()) pEvent->set("detail", shown);
		if (code != FailureCode::NONE) pEvent->set("code", ChatService::failureName(code));
		return pEvent;
	}


	void logTrace(const std::string& loggerName, const std::string& detail)
		/// Logs why a turn failed if the text has a stack trace, which the
		/// error event leaves out.
	{
		if (Poco::AI::MCP::Impl::withoutTrace(detail) == detail) return;
		// It may quote the provider: escaped, it stays one entry of the log.
		logChat(loggerName, Poco::Message::PRIO_WARNING, "AI chat turn failed: " + Poco::toJSON(detail, 0));
	}


	[[nodiscard]] bool isAnswer(const AgentEvent& event)
		/// Whether the event shows that the provider answered, if only with an
		/// error.
	{
		switch (event.type)
		{
		case AgentEvent::Type::FAILURE:
			return event.code != FailureCode::PROVIDER_FAILED && event.code != FailureCode::NO_ANSWER;
		case AgentEvent::Type::DONE:
			return event.stopReason != StopReason::FAILURE && event.stopReason != StopReason::CANCELLED;
		default:
			return true;
		}
	}


	[[nodiscard]] bool caughtUnreachable()
		/// Whether the exception that is being handled, one of
		/// LLMProvider::listModels(), says that the server cannot be reached.
	{
		try
		{
			throw;
		}
		catch (const Poco::Net::HTTPException&)
		{
			return false;
		}
		catch (const Poco::Net::NetException&)
		{
			return true;
		}
		catch (...)
		{
			return false;
		}
	}
}


class ChatService::TurnGuard
	/// Keeps a turn among those that can be cancelled.
{
public:
	TurnGuard() = delete;
	POCO_NODISCARD_CTOR TurnGuard(ChatService& service, const Turn& turn);
	~TurnGuard();

	TurnGuard(const TurnGuard&) = delete;
	TurnGuard(TurnGuard&&) = delete;
	TurnGuard& operator = (const TurnGuard&) = delete;
	TurnGuard& operator = (TurnGuard&&) = delete;

private:
	ChatService& _service;
	std::list<Turn>::const_iterator _turn;
};


ChatService::TurnGuard::TurnGuard(ChatService& service, const Turn& turn):
	_service(service)
{
	Poco::FastMutex::ScopedLock lock(_service._turnsMutex);
	_turn = _service._turns.insert(_service._turns.end(), turn);
}


ChatService::TurnGuard::~TurnGuard()
{
	try
	{
		Poco::FastMutex::ScopedLock lock(_service._turnsMutex);
		_service._turns.erase(_turn);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


struct ChatService::Answer
	/// What came of a question for the models of a provider.
{
	ProviderStatus status;
	std::string server;
		/// The base URL of the server to use, as probe() tells it.
	Listing listing;
};


struct ChatService::Question
	/// A question for the models of a provider, which one caller asks and
	/// other callers may wait for.
{
	std::optional<Answer> answer;
		/// Nothing until it comes, and at the end if the caller that asked was
		/// cancelled.
	bool hasEnded = false;
};


class ChatService::QuestionGuard
	/// Ends the question of a caller, and wakes the turns that wait for its
	/// answer.
{
public:
	QuestionGuard() = delete;
	POCO_NODISCARD_CTOR QuestionGuard(ChatService& service, const QuestionKey& key, Question& question);
	~QuestionGuard();

	QuestionGuard(const QuestionGuard&) = delete;
	QuestionGuard(QuestionGuard&&) = delete;
	QuestionGuard& operator = (const QuestionGuard&) = delete;
	QuestionGuard& operator = (QuestionGuard&&) = delete;

private:
	ChatService& _service;
	const QuestionKey& _key;
	Question& _question;
};


ChatService::QuestionGuard::QuestionGuard(ChatService& service, const QuestionKey& key, Question& question):
	_service(service),
	_key(key),
	_question(question)
{
}


ChatService::QuestionGuard::~QuestionGuard()
{
	try
	{
		Poco::FastMutex::ScopedLock lock(_service._mutex);
		_question.hasEnded = true;
		_service._questions.erase(_key);
		_service._answerCondition.broadcast();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


ChatService::ChatService(std::shared_ptr<ToolRegistry> pTools, const ChatSettings& settings, const Params& params):
	_pTools(std::move(pTools)),
	_params(params)
{
	if (_pTools == nullptr) throw Poco::InvalidArgumentException("A chat service needs a tool registry");
	if (_params.maxRounds < 1) throw Poco::InvalidArgumentException("A turn needs at least one round");
	for (const auto& [kind, url]: _params.keyUrls)
	{
		if (ProviderSettings::keyVariable(kind).empty()) throw Poco::InvalidArgumentException("The kind has no key variable", kind);
		if (hasPlaceholder(url)) throw Poco::InvalidArgumentException("The base URL of a key cannot have a placeholder", kind);
	}
	ChatSettings initial = detached(complete(settings));
	validate(initial, false);
	normalize(initial);
	_settings = std::move(initial);
}


ChatService::~ChatService()
{
	try
	{
		cancelAll();
	}
	catch (...)
	{
		poco_unexpected();
	}
}


void ChatService::chat(Poco::JSON::Array& conversation, const Poco::AI::MCP::Identity& user, const std::string& chatId, const EventSink& onEvent, std::shared_ptr<Cancellation> pCancellation)
{
	if (pCancellation == nullptr) pCancellation = std::make_shared<Cancellation>();
	const TurnGuard guard(*this, Turn{user.principal, chatId, pCancellation});

	const auto refuse = [this, &onEvent, &pCancellation](const std::string& content, const std::string& detail = std::string())
	{
		AgentEvent done;
		done.type = AgentEvent::Type::DONE;
		done.stopReason = StopReason::CANCELLED;
		std::exception_ptr pSinkFailure;
		// A cancelled search for a server or a model finds none: no failure.
		if (!pCancellation->cancelled())
		{
			done.stopReason = StopReason::FAILURE;
			logTrace(_params.loggerName, detail);
			try
			{
				onEvent(errorEvent(content, detail, FailureCode::PROVIDER_FAILED));
			}
			catch (...)
			{
				pSinkFailure = std::current_exception();
			}
		}
		onEvent(toJSON(done));
		if (pSinkFailure != nullptr) std::rethrow_exception(pSinkFailure);
	};

	std::optional<ProviderSettings> settings;
	std::string model;
	Poco::UInt64 generation = 0;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		settings = find(_settings, _settings.provider);
		model = _settings.model;
		if (settings) generation = _generations[settings->name];
	}
	if (!settings)
	{
		refuse("No provider is enabled");
		return;
	}
	const auto takeModel = [&refuse, &settings, &model](const Listing& listing)
		// Takes the first model of the listing. Without one the turn is
		// refused, and the result is false.
	{
		if (!listing.models.empty()) model = listing.models.front();
		else if (listing.failure) refuse("The provider " + settings->name + " did not list its models, and none is selected", *listing.failure);
		else refuse("The provider " + settings->name + " lists no models, and none is selected");
		return !listing.models.empty();
	};
	const bool isSelected = !model.empty();
	if (!isSelected && !takeModel(modelsOf(*settings, generation, *pCancellation, true))) return;

	std::string baseUrl = baseUrlOf(*settings);
	if (hasPlaceholder(baseUrl))
	{
		std::string server;
		Listing listing;
		{
			Poco::FastMutex::ScopedLock lock(_mutex);
			const auto it = _runtime.find(settings->name);
			if (it != _runtime.end() && generation == _generations[settings->name])
			{
				server = it->second.server;
				listing.models = it->second.models;
				listing.failure = it->second.failure;
			}
		}
		if (server.empty())
		{
			const std::optional<Answer> answer = probeOnce(*settings, generation, *pCancellation, true);
			if (!answer.has_value() || !answer->status.reachable)
			{
				refuse("No server of the provider " + settings->name + " answers", answer.has_value() ? answer->status.detail : std::string());
				return;
			}
			server = answer->server;
			listing = answer->listing;
		}
		// It may be another server than the one whose models were known, also
		// because another caller has just found it.
		if (!isSelected && settings->models.empty() && !takeModel(listing)) return;
		baseUrl = server;
	}

	const std::chrono::milliseconds timeout = settings->timeout > std::chrono::milliseconds::zero() ? settings->timeout : _params.timeout;
	std::shared_ptr<LLMProvider> pProvider;
	try
	{
		pProvider = createProvider(*settings, baseUrl, model, timeout);
	}
	catch (...)
	{
		refuse("The provider " + settings->name + " cannot be used", Poco::AI::MCP::Impl::caughtText());
		return;
	}
	const std::string name = settings->name;
	// A model that cannot call tools is given none.
	ToolRegistry noTools;
	AgentLoop loop(pProvider, settings->tools ? *_pTools : noTools, _params.maxRounds);
	Poco::AI::MCP::RequestContext context;
	context.identity = user;
	loop.setRequestContext(context);
	if (_params.cancellableApprover != nullptr)
	{
		loop.setApprover([this, &user, &pCancellation](const ToolCall& call, const Poco::AI::MCP::Tool& tool)
			{
				return _params.cancellableApprover(user, call, tool, *pCancellation);
			});
	}
	else if (_params.approver != nullptr)
	{
		loop.setApprover([this, &user](const ToolCall& call, const Poco::AI::MCP::Tool& tool)
			{
				return _params.approver(user, call, tool);
			});
	}
	loop.run(conversation, _params.systemPrompt, [this, &name, generation, &baseUrl, &onEvent](const AgentEvent& event)
		{
			if (event.type == AgentEvent::Type::FAILURE) logTrace(_params.loggerName, event.content);
			if (event.type == AgentEvent::Type::FAILURE && event.code == FailureCode::PROVIDER_FAILED)
			{
				connectionFailed(name, generation, baseUrl, event.content);
			}
			else if (isAnswer(event)) providerAnswered(name, generation);
			onEvent(toJSON(event));
		}, *pCancellation);
}


int ChatService::cancel(const std::string& principal, const std::string& chatId)
{
	if (principal.empty()) return 0;
	return cancelTurns([&principal, &chatId](const Turn& turn)
		{
			return turn.principal == principal && (chatId.empty() || turn.chatId == chatId);
		});
}


void ChatService::cancelAll()
{
	cancelTurns([](const Turn&) { return true; });
}


int ChatService::cancelTurns(const std::function<bool (const Turn& turn)>& isMeant)
{
	std::vector<std::shared_ptr<Cancellation>> cancellations;
	{
		Poco::FastMutex::ScopedLock lock(_turnsMutex);
		for (const Turn& turn: _turns)
		{
			if (isMeant(turn)) cancellations.push_back(turn.pCancellation);
		}
	}
	for (const std::shared_ptr<Cancellation>& pCancellation: cancellations) pCancellation->cancel();
	return static_cast<int>(cancellations.size());
}


std::string ChatService::provider() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _settings.provider;
}


std::string ChatService::model() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (!_settings.model.empty()) return _settings.model;
	const std::optional<ProviderSettings> settings = find(_settings, _settings.provider);
	if (!settings) return std::string();
	if (!settings->models.empty()) return settings->models.front();
	const auto it = _runtime.find(settings->name);
	if (it != _runtime.end() && !it->second.models.empty()) return it->second.models.front();
	return std::string();
}


std::vector<std::string> ChatService::providers() const
{
	std::vector<std::string> result;
	Poco::FastMutex::ScopedLock lock(_mutex);
	for (const ProviderSettings& settings: _settings.providers)
	{
		if (settings.enabled) result.push_back(settings.name);
	}
	return result;
}


std::vector<std::string> ChatService::models()
{
	return models(provider());
}


std::vector<std::string> ChatService::models(const std::string& provider)
{
	std::optional<ProviderSettings> settings;
	Poco::UInt64 generation = 0;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		settings = find(_settings, provider);
		if (settings) generation = _generations[provider];
	}
	if (!settings) return std::vector<std::string>();
	Cancellation cancellation;
	return modelsOf(*settings, generation, cancellation, false).models;
}


std::vector<ProviderStatus> ChatService::providerStatus() const
{
	std::vector<ProviderStatus> result;
	Poco::FastMutex::ScopedLock lock(_mutex);
	for (const ProviderSettings& settings: _settings.providers)
	{
		if (!settings.enabled) continue;
		const auto it = _runtime.find(settings.name);
		ProviderStatus status = it != _runtime.end() ? it->second.status : ProviderStatus();
		status.name = settings.name;
		result.push_back(status);
	}
	return result;
}


void ChatService::selectProvider(const std::string& name)
{
	Poco::FastMutex::ScopedLock lock(_changeMutex);
	ChatSettings next = current();
	const std::optional<ProviderSettings> settings = find(next, name);
	if (!settings || !settings->enabled) throw Poco::NotFoundException("No enabled provider of that name", name);
	next.provider = name;
	next.model.clear();
	change(next);
}


void ChatService::selectModel(const std::string& model)
{
	if (model.empty()) throw Poco::InvalidArgumentException("A model needs a name");
	Poco::FastMutex::ScopedLock lock(_changeMutex);
	ChatSettings next = current();
	const std::optional<ProviderSettings> active = find(next, next.provider);
	if (active && !active->models.empty() && std::find(active->models.begin(), active->models.end(), model) == active->models.end())
	{
		throw Poco::NotFoundException("The provider in use lists no model of that name", model);
	}
	next.model = model;
	change(next);
}


ProviderStatus ChatService::retry(const std::string& name)
{
	std::optional<ProviderSettings> settings;
	Poco::UInt64 generation = 0;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		settings = find(_settings, name);
		if (settings) generation = _generations[name];
	}
	if (!settings || !settings->enabled) throw Poco::NotFoundException("No enabled provider of that name", name);
	Cancellation cancellation;
	const std::optional<Answer> answer = probeOnce(*settings, generation, cancellation, false);
	if (answer.has_value()) return answer->status;
	// Another caller asks the provider now.
	Poco::FastMutex::ScopedLock lock(_mutex);
	const auto it = _runtime.find(name);
	if (it != _runtime.end()) return it->second.status;
	ProviderStatus known;
	known.name = name;
	return known;
}


ChatSettings ChatService::settings() const
{
	return detached(current());
}


void ChatService::configure(const std::vector<ProviderSettings>& providers)
{
	Poco::FastMutex::ScopedLock lock(_changeMutex);
	const ChatSettings previous = current();
	ChatSettings next = previous;
	next.providers = providers;
	next = detached(complete(next));
	for (ProviderSettings& settings: next.providers)
	{
		if (!settings.apiKey.empty()) continue;
		const std::optional<ProviderSettings> old = find(previous, settings.name);
		if (old && sameAddress(*old, settings)) settings.apiKey = old->apiKey;
	}
	validate(next, true);
	change(next);
}


void ChatService::setKey(const std::string& provider, const std::string& key)
{
	Poco::FastMutex::ScopedLock lock(_changeMutex);
	ChatSettings next = current();
	const auto it = std::find_if(next.providers.begin(), next.providers.end(),
		[&provider](const ProviderSettings& settings) { return settings.name == provider; });
	if (it == next.providers.end()) throw Poco::NotFoundException("No provider of that name", provider);
	it->apiKey = key;
	change(next);
}


bool ChatService::hasKey(const std::string& provider) const
{
	std::optional<ProviderSettings> settings;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		settings = find(_settings, provider);
	}
	return settings && !keyOf(*settings).empty();
}


bool ChatService::sameAddress(const ProviderSettings& first, const ProviderSettings& second)
{
	return baseUrlOf(first) == baseUrlOf(second) && first.servers == second.servers;
}


std::string ChatService::failureName(FailureCode code)
{
	switch (code)
	{
	case FailureCode::NONE: return std::string();
	case FailureCode::UNAUTHENTICATED: return "unauthenticated";
	case FailureCode::RATE_LIMITED: return "rate_limited";
	case FailureCode::QUOTA_EXCEEDED: return "quota_exceeded";
	case FailureCode::OVERLOADED: return "overloaded";
	case FailureCode::SERVER_ERROR: return "server_error";
	case FailureCode::REQUEST_REJECTED: return "request_rejected";
	case FailureCode::MALFORMED_TOOL_INPUT: return "malformed_tool_input";
	case FailureCode::STREAM_INTERRUPTED: return "stream_interrupted";
	case FailureCode::STREAM_ERROR: return "stream_error";
	case FailureCode::PROVIDER_FAILED: return "provider_unreachable";
	case FailureCode::NO_ANSWER: return "no_answer";
	case FailureCode::ROUND_LIMIT: return "round_limit";
	default: return std::string();
	}
}


std::string ChatService::stopReasonName(StopReason reason)
{
	switch (reason)
	{
	case StopReason::UNKNOWN: return "unknown";
	case StopReason::END_TURN: return "end_turn";
	case StopReason::TOOL_USE: return "tool_use";
	case StopReason::MAX_TOKENS: return "max_tokens";
	case StopReason::STOP_SEQUENCE: return "stop_sequence";
	case StopReason::REFUSAL: return "refusal";
	case StopReason::CONTENT_FILTER: return "content_filter";
	case StopReason::PAUSED: return "paused";
	case StopReason::CANCELLED: return "cancelled";
	case StopReason::FAILURE: return "failure";
	default: return "unknown";
	}
}


Poco::JSON::Object::Ptr ChatService::toJSON(const AgentEvent& event)
{
	Poco::JSON::Object::Ptr pEvent = new Poco::JSON::Object;
	switch (event.type)
	{
	case AgentEvent::Type::TEXT:
		pEvent->set("type", "text");
		pEvent->set("content", event.content);
		break;
	case AgentEvent::Type::TOOL_CALL:
		pEvent->set("type", "tool_call");
		pEvent->set("name", event.toolName);
		pEvent->set("input", event.toolInput);
		break;
	case AgentEvent::Type::TOOL_RESULT:
		pEvent->set("type", "tool_result");
		pEvent->set("name", event.toolName);
		pEvent->set("content", event.content);
		if (event.toolError) pEvent->set("error", true);
		break;
	case AgentEvent::Type::FAILURE:
		// The agent loop wrote the text of the round limit itself; any other
		// may quote the provider.
		if (event.code == FailureCode::ROUND_LIMIT) pEvent = errorEvent(event.content, std::string(), event.code);
		else pEvent = errorEvent(sentenceFor(event.code), event.content, event.code);
		if (event.retryAfter >= std::chrono::seconds(1)) pEvent->set("retryAfter", static_cast<Poco::Int64>(std::chrono::duration_cast<std::chrono::seconds>(event.retryAfter).count()));
		if (!event.requestId.empty()) pEvent->set("requestId", event.requestId);
		break;
	case AgentEvent::Type::DONE:
		pEvent->set("type", "done");
		pEvent->set("stopReason", stopReasonName(event.stopReason));
		break;
	default:
		break;
	}
	return pEvent;
}


ChatSettings ChatService::complete(ChatSettings settings)
{
	for (const std::string& kind: ProviderSettings::kinds())
	{
		if (find(settings, kind)) continue;
		ProviderSettings entry;
		entry.name = kind;
		settings.providers.push_back(entry);
	}
	return settings;
}


void ChatService::validate(const ChatSettings& settings, bool needsProvider)
{
	std::set<std::string> names;
	bool enabled = false;
	for (const ProviderSettings& entry: settings.providers)
	{
		if (entry.name.empty()) throw Poco::InvalidArgumentException("A provider needs a name");
		if (!names.insert(entry.name).second) throw Poco::InvalidArgumentException("A provider is listed twice", entry.name);
		if (!entry.kind.empty() && !ProviderSettings::isKind(entry.kind))
		{
			throw Poco::InvalidArgumentException("A provider has a kind that is not known", entry.name + ": " + entry.kind);
		}
		if (entry.baseUrl.empty() && ProviderSettings::defaultBaseUrl(entry.effectiveKind()).empty())
		{
			throw Poco::InvalidArgumentException("A provider of a kind without a default base URL needs one", entry.name);
		}
		if (entry.maxTokens < 0 || entry.timeout < std::chrono::milliseconds::zero() || entry.probeTimeout < std::chrono::milliseconds::zero())
		{
			throw Poco::InvalidArgumentException("A limit cannot be negative", entry.name);
		}
		checkRequestMembers(entry);
		enabled = enabled || entry.enabled;
	}
	if (needsProvider && !enabled) throw Poco::InvalidArgumentException("At least one provider must be enabled");
}


void ChatService::normalize(ChatSettings& settings)
{
	const std::optional<ProviderSettings> selected = find(settings, settings.provider);
	if (!selected || !selected->enabled)
	{
		// A model that comes without a provider is meant for the first enabled
		// one; the model of a provider that is gone is not.
		if (!settings.provider.empty()) settings.model.clear();
		const auto it = std::find_if(settings.providers.begin(), settings.providers.end(),
			[](const ProviderSettings& entry) { return entry.enabled; });
		settings.provider = it != settings.providers.end() ? it->name : std::string();
	}
	const std::optional<ProviderSettings> active = find(settings, settings.provider);
	if (active && !active->models.empty() && std::find(active->models.begin(), active->models.end(), settings.model) == active->models.end())
	{
		settings.model.clear();
	}
}


std::optional<ProviderSettings> ChatService::find(const ChatSettings& settings, const std::string& name)
{
	const auto it = std::find_if(settings.providers.begin(), settings.providers.end(),
		[&name](const ProviderSettings& entry) { return entry.name == name; });
	if (it == settings.providers.end()) return std::nullopt;
	return *it;
}


bool ChatService::sameConnection(const ProviderSettings& first, const ProviderSettings& second)
{
	return first.enabled == second.enabled
		&& first.effectiveKind() == second.effectiveKind()
		&& first.baseUrl == second.baseUrl
		&& first.servers == second.servers
		&& first.models == second.models
		&& first.maxTokens == second.maxTokens
		&& first.timeout == second.timeout
		&& first.probeTimeout == second.probeTimeout
		&& first.tools == second.tools
		&& textOf(first.requestMembers) == textOf(second.requestMembers)
		&& first.apiKey == second.apiKey;
}


ChatSettings ChatService::current() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _settings;
}


void ChatService::change(const ChatSettings& settings)
{
	ChatSettings next = settings;
	normalize(next);
	if (_params.store != nullptr) _params.store(detached(next));

	const std::string inUse = "AI chat uses the provider " + next.provider + ", model " + (next.model.empty() ? std::string("(the first offered)") : next.model);
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		// What was learnt of a provider whose connection changed no longer holds.
		for (const ProviderSettings& entry: next.providers)
		{
			const std::optional<ProviderSettings> old = find(_settings, entry.name);
			if (!old || !sameConnection(*old, entry))
			{
				_runtime.erase(entry.name);
				++_generations[entry.name];
			}
		}
		_settings = std::move(next);
	}
	// The log channel of the host may be slow, or ask the service.
	logChat(_params.loggerName, Poco::Message::PRIO_INFORMATION, inUse);
}


ProviderStatus ChatService::probe(const ProviderSettings& settings, std::string& server, Listing& listing, Cancellation& cancellation) const
	/// Asks the servers of the provider for their models. server is the one
	/// known before, and then the one found. When none is found it stays the
	/// one known before, or is empty if that cannot be reached. listing gets
	/// the models it lists, or the reason why it lists none.
{
	ProviderStatus status;
	status.name = settings.name;
	status.probed = true;
	const std::string last = server;
	server.clear();

	const std::string base = baseUrlOf(settings);
	std::vector<std::string> candidates;
	std::size_t begin = 0;
	std::size_t end = 0;
	if (findPlaceholder(base, begin, end))
	{
		for (const std::string& host: settings.servers)
		{
			candidates.push_back(base.substr(0, begin) + host + base.substr(end));
		}
		if (candidates.empty())
		{
			status.detail = "the base URL has a placeholder, and the provider has no servers";
			listing.failure = status.detail;
			return status;
		}
		// The server in use goes first, so that the chat stays with it.
		std::stable_partition(candidates.begin(), candidates.end(), [&last](const std::string& candidate) { return candidate == last; });
	}
	else candidates.push_back(base);

	const std::chrono::milliseconds timeout = probeTimeoutOf(settings);
	std::string failures;
	std::string kept;
	for (const std::string& candidate: candidates)
	{
		try
		{
			const std::shared_ptr<LLMProvider> pProvider = createProvider(settings, candidate, std::string(), timeout);
			try
			{
				listing.models = pProvider->listModels(cancellation);
				listing.failure.reset();
				server = candidate;
				break;
			}
			catch (const Poco::NotImplementedException&)
			{
				// It answers, but one that lists its models goes first: a proxy
				// without its model server has no listing either. The server in
				// use stays as well: it may still answer a turn.
				if (server.empty() && kept.empty())
				{
					server = candidate;
					// Those known before may be of another server.
					listing.models.clear();
					listing.failure = Poco::AI::MCP::Impl::caughtText();
				}
			}
		}
		catch (...)
		{
			// A search that is cancelled before its end tells nothing.
			if (cancellation.cancelled())
			{
				server.clear();
				break;
			}
			if (candidate == last && !caughtUnreachable()) kept = last;
			const std::string failure = Poco::AI::MCP::Impl::caughtText();
			// It may quote the server: escaped, it stays one entry of the log.
			logChat(_params.loggerName, Poco::Message::PRIO_WARNING, "AI provider " + settings.name + " did not list its models at " + withoutUserInfo(candidate) + ": " + Poco::toJSON(failure, 0));
			if (!failures.empty()) failures += "; ";
			// A client gets a text up to its first stack trace.
			failures += (candidates.size() > 1 ? withoutUserInfo(candidate) + ": " : std::string()) + Poco::AI::MCP::Impl::withoutTrace(failure);
		}
	}
	status.reachable = !server.empty();
	status.modelCount = listing.models.size();
	if (!status.reachable)
	{
		status.detail = failures;
		listing.failure = failures;
		server = kept;
	}
	else if (candidates.size() > 1) status.detail = withoutUserInfo(server);
	return status;
}


void ChatService::record(const std::string& name, Poco::UInt64 generation, const std::string& server, ProviderStatus& status, Listing& listing)
	/// Keeps what came of the question for the models. While the provider
	/// lists none, what it listed before is the best that is known: listing
	/// and status get it too.
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	// An answer to settings that have changed since tells nothing of the
	// present ones.
	if (generation != _generations[name] || !find(_settings, name)) return;
	Runtime& runtime = _runtime[name];
	runtime.asked.update();
	runtime.failure = listing.failure;
	// Another server may not have the models of the one that listed them.
	const bool isOther = status.reachable && server != runtime.lister;
	if (!listing.failure || isOther)
	{
		runtime.models = listing.failure ? std::vector<std::string>() : listing.models;
		runtime.lister = server;
	}
	if (status.reachable)
	{
		runtime.server = server;
		runtime.answered = true;
	}
	// A server that only fails to list its models may still answer a turn.
	else if (server.empty()) runtime.server.clear();
	listing.models = runtime.models;
	status.modelCount = runtime.models.size();
	runtime.status = status;
}


std::string ChatService::keyOf(const ProviderSettings& settings) const
	/// The key a provider of the settings gets: its own, else the key of the
	/// environment variable of its kind if the provider is at a base URL that
	/// key belongs to, else none.
{
	if (!settings.apiKey.empty()) return settings.apiKey;
	const std::string kind = settings.effectiveKind();
	const std::string variable = ProviderSettings::keyVariable(kind);
	if (variable.empty()) return std::string();
	// Kinds with the same variable have the same key, and so its base URLs.
	std::set<std::string> keyUrls;
	for (const auto& [keyKind, url]: _params.keyUrls)
	{
		if (ProviderSettings::keyVariable(keyKind) == variable) keyUrls.insert(url);
	}
	if (keyUrls.empty()) keyUrls.insert(ProviderSettings::defaultBaseUrl(kind));
	return keyUrls.contains(baseUrlOf(settings)) ? Poco::Environment::get(variable, "") : std::string();
}


std::shared_ptr<LLMProvider> ChatService::createProvider(const ProviderSettings& settings, const std::string& baseUrl, const std::string& model, std::chrono::milliseconds timeout) const
{
	ProviderSettings keyed = settings;
	keyed.apiKey = keyOf(settings);
	if (_params.providerFactory != nullptr)
	{
		detach(keyed);
		std::shared_ptr<LLMProvider> pProvider = _params.providerFactory(keyed, baseUrl, model, timeout);
		if (pProvider == nullptr) throw Poco::NullPointerException("The provider factory returned no provider", settings.name);
		return pProvider;
	}
	const std::string& key = keyed.apiKey;
	const int maxTokens = settings.maxTokens > 0 ? settings.maxTokens : _params.maxTokens;
	const std::string kind = settings.effectiveKind();
	if (kind == "anthropic")
	{
		AnthropicProvider::Params params;
		params.baseURI = Poco::URI(baseUrl);
		params.apiKey = key;
		params.model = model;
		if (maxTokens > 0) params.maxTokens = maxTokens;
		params.timeout = timeout;
		params.requestMembers = settings.requestMembers;
		return std::make_shared<AnthropicProvider>(params, _params.sessionFactory);
	}
	if (kind == "openai-responses")
	{
		OpenAIResponsesProvider::Params params;
		params.baseURI = Poco::URI(baseUrl);
		params.apiKey = key;
		params.model = model;
		if (maxTokens > 0) params.maxTokens = maxTokens;
		params.timeout = timeout;
		params.requestMembers = settings.requestMembers;
		return std::make_shared<OpenAIResponsesProvider>(params, _params.sessionFactory);
	}
	OpenAIProvider::Params params;
	params.baseURI = Poco::URI(baseUrl);
	params.apiKey = key;
	params.model = model;
	if (maxTokens > 0) params.maxTokens = maxTokens;
	// OpenAI's reasoning models refuse max_tokens; other servers know only it.
	params.maxTokensField = kind == "openai" ? "max_completion_tokens" : "max_tokens";
	params.timeout = timeout;
	params.requestMembers = settings.requestMembers;
	return std::make_shared<OpenAIProvider>(params, _params.sessionFactory);
}


ChatService::Listing ChatService::modelsOf(const ProviderSettings& settings, Poco::UInt64 generation, Cancellation& cancellation, bool isTurn)
	/// The models of the provider: those of its settings, or else those it
	/// listed, which it is asked for unless the last answer is recent.
	/// generation is that of the settings: what is known of the provider with
	/// others does not count. While another caller asks the provider, a turn
	/// waits for the answer if no model is known.
{
	Listing listing;
	listing.models = settings.models;
	if (!listing.models.empty()) return listing;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		const auto it = _runtime.find(settings.name);
		if (it != _runtime.end() && generation == _generations[settings.name])
		{
			const Runtime& runtime = it->second;
			listing.models = runtime.models;
			listing.failure = runtime.failure;
			const std::chrono::milliseconds interval = runtime.failure ? RETRY_INTERVAL : _params.modelsLifetime;
			if ((runtime.answered || runtime.failure) && Poco::AI::MCP::Impl::elapsedSince(runtime.asked) < interval) return listing;
		}
	}
	const std::optional<Answer> answer = probeOnce(settings, generation, cancellation, isTurn && listing.models.empty());
	if (answer.has_value()) return answer->listing;
	// Another caller is asking the provider: what is known meanwhile.
	Poco::FastMutex::ScopedLock lock(_mutex);
	const auto it = _runtime.find(settings.name);
	if (it != _runtime.end() && generation == _generations[settings.name])
	{
		listing.models = it->second.models;
		listing.failure = it->second.failure;
	}
	return listing;
}


std::optional<ChatService::Answer> ChatService::probeOnce(const ProviderSettings& settings, Poco::UInt64 generation, Cancellation& cancellation, bool waits)
	/// Asks the provider for its models and records the answer. While another
	/// caller asks it with the same settings, a caller that waits gets the
	/// answer to that question, or asks itself if the other one was cancelled;
	/// one that does not wait gets nothing at once. A cancel ends the question,
	/// which is then not recorded as a failure, or the wait, which then gets
	/// nothing.
{
	const QuestionKey key(settings.name, generation);
	const std::shared_ptr<Question> pQuestion = std::make_shared<Question>();
	{
		// Made before the lock and removed after it: the token holds its own
		// lock while it calls the abort.
		const Cancellation::Request abort(cancellation, [this]()
			{
				Poco::FastMutex::ScopedLock lock(_mutex);
				_answerCondition.broadcast();
			});
		Poco::FastMutex::ScopedLock lock(_mutex);
		for (auto it = _questions.find(key); it != _questions.end(); it = _questions.find(key))
		{
			if (!waits) return std::nullopt;
			const std::shared_ptr<const Question> pOther = it->second;
			while (!pOther->hasEnded && !cancellation.cancelled()) _answerCondition.wait(_mutex);
			if (pOther->answer.has_value()) return pOther->answer;
			if (cancellation.cancelled()) return std::nullopt;
		}
		_questions.emplace(key, pQuestion);
	}
	const QuestionGuard guard(*this, key, *pQuestion);
	Answer answer;
	{
		Poco::FastMutex::ScopedLock lock(_mutex);
		const auto it = _runtime.find(settings.name);
		if (it != _runtime.end() && generation == _generations[settings.name])
		{
			answer.server = it->second.server;
			answer.listing.models = it->second.models;
		}
	}
	answer.status = probe(settings, answer.server, answer.listing, cancellation);
	if (answer.status.reachable || !cancellation.cancelled())
	{
		record(settings.name, generation, answer.server, answer.status, answer.listing);
		Poco::FastMutex::ScopedLock lock(_mutex);
		pQuestion->answer = answer;
	}
	return answer;
}


void ChatService::connectionFailed(const std::string& name, Poco::UInt64 generation, const std::string& server, const std::string& detail)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	// A turn that began before the settings changed tells nothing of the
	// present ones.
	if (generation != _generations[name] || !find(_settings, name)) return;
	Runtime& runtime = _runtime[name];
	// Nor of a server that another caller has found meanwhile.
	if (!runtime.server.empty() && runtime.server != server) return;
	runtime.server.clear();
	runtime.status.name = name;
	runtime.status.probed = true;
	runtime.status.reachable = false;
	runtime.status.detail = Poco::AI::MCP::Impl::withoutTrace(detail);
}


void ChatService::providerAnswered(const std::string& name, Poco::UInt64 generation)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	if (generation != _generations[name]) return;
	const auto it = _runtime.find(name);
	if (it == _runtime.end() || it->second.status.reachable) return;
	// What is left without the failure is what the provider listed, if it did.
	Runtime& runtime = it->second;
	runtime.status.probed = runtime.answered;
	runtime.status.reachable = runtime.answered;
	runtime.status.detail.clear();
}


std::chrono::milliseconds ChatService::probeTimeoutOf(const ProviderSettings& settings) const
{
	return settings.probeTimeout > std::chrono::milliseconds::zero() ? settings.probeTimeout : _params.probeTimeout;
}


} // namespace Poco::AI
