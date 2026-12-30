//
// ChatService.h
//
// Library: AI
// Package: Chat
// Module:  ChatService
//
// Definition of the ChatService class.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AI_ChatService_INCLUDED
#define AI_ChatService_INCLUDED


#include "Poco/AI/AI.h"
#include "Poco/AI/AgentLoop.h"
#include "Poco/AI/Cancellation.h"
#include "Poco/AI/ChatSettings.h"
#include "Poco/AI/LLMProvider.h"
#include "Poco/AI/SessionFactory.h"
#include "Poco/AI/ToolRegistry.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Object.h"
#include "Poco/Mutex.h"
#include "Poco/Condition.h"
#include "Poco/Clock.h"
#include <chrono>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>


namespace Poco::AI {


class AI_API ChatService
	/// The chat of an application with a language model, for any number of
	/// users at once. A turn of a conversation runs through the agent loop,
	/// with the tools of the application, and its events come as JSON objects,
	/// which a host streams to its user interface (see ChatEndpoint). A turn
	/// can be stopped from another thread.
	///
	/// The providers the chat may use, and the provider and model in use, are
	/// its settings, which an administrator changes while it runs. The service
	/// keeps them in memory and hands every change to the store of the host
	/// before it takes effect.
	///
	/// A provider without a list of models offers what it lists itself; the
	/// list is asked for when it is needed and kept for a while. One that has
	/// no listing either needs a model from selectModel(). A provider whose
	/// base URL has a placeholder for its server, e.g.
	/// http://[server]:11434/v1, is reached at the first of its servers that
	/// lists its models, or at the first that answers when none has a listing.
	/// The service keeps this server until it cannot be reached, or does not
	/// list its models while another one does.
	///
	/// A key goes only to the address it belongs to. configure() keeps the key
	/// of a provider only while its base URL and servers stay the same. A
	/// provider without a key gets the one of the environment variable of its
	/// kind (ANTHROPIC_API_KEY, OPENAI_API_KEY) only at the default base URL
	/// of the kind, or at the one the host names in Params::keyUrls: whoever
	/// changes the settings cannot send it to another server.
	///
	/// The events of a turn:
	///
	///   - {"type": "text", "content"}: a piece of the answer;
	///   - {"type": "tool_call", "name", "input"}: the model calls a tool, with
	///     the input as JSON text;
	///   - {"type": "tool_result", "name", "content", "error"}: its result;
	///     error only when it is true;
	///   - {"type": "error", "content", "detail", "code", "retryAfter",
	///     "requestId"}: a failure. content tells what failed, in a sentence of
	///     the service; detail is what the provider, its server or a hook of
	///     the host said, which may name hosts and addresses and is not meant
	///     for every user; code is the name of its ContentEvent::FailureCode
	///     (see failureName()); retryAfter the seconds to wait before a retry;
	///     and requestId the id the provider gave the request, for its support.
	///     Only type and content are always there;
	///   - {"type": "done", "stopReason"}: the end of the turn, which every
	///     turn has, with the name of the stop reason (see stopReasonName()).
	///
	/// In a build with POCO_ENABLE_TRACE, Poco::Exception appends a stack trace
	/// to its text. The events of a turn and the status of a provider go
	/// without it; the service logs it, but for that of a tool that throws
	/// (see Poco::AI::MCP::ToolResult::error()).
	///
	/// All members are thread-safe.
{
public:
	using EventSink = std::function<void (const Poco::JSON::Object::Ptr& event)>;
		/// Gets the events of a turn. Throwing stops the turn: the exception
		/// leaves chat() after the done event.

	using Store = std::function<void (const ChatSettings& settings)>;
		/// Stores the settings a change makes, keys included. Throwing refuses
		/// the change.

	using ProviderFactory = std::function<std::shared_ptr<LLMProvider> (const ProviderSettings& settings, const std::string& baseUrl, const std::string& model, std::chrono::milliseconds timeout)>;
		/// Creates a provider for a turn, or for the question for its models:
		/// of the kind and with the key, limits and request members of
		/// settings, at baseUrl, with the model (empty for the question for
		/// models), and timeout as the limit of a call, which bounds the
		/// question for models as a whole. The key of settings is the one the
		/// provider gets: its own, or the key of the environment where that
		/// goes, else none. Throwing ends the turn with an error event; the
		/// question for models goes to the next server.

	using Approver = std::function<bool (const Poco::AI::MCP::Identity& user, const ToolCall& call, const Poco::AI::MCP::Tool& tool)>;
		/// Decides whether a tool call the model makes in a turn of the user
		/// runs, as AgentLoop::setApprover() does: a refused call gets an
		/// error result, which the model reads, and throwing refuses it. A
		/// cancel of the turn does not reach an approver that waits: the turn
		/// ends when it returns. One that asks a person is therefore a
		/// CancellableApprover.

	using CancellableApprover = std::function<bool (const Poco::AI::MCP::Identity& user, const ToolCall& call, const Poco::AI::MCP::Tool& tool, Cancellation& cancellation)>;
		/// An Approver that also gets the cancellation of the turn. While it
		/// waits, e.g. for the answer of a person, it holds a
		/// Cancellation::Request, whose abort ends the wait. The abort may
		/// call cancel() for another turn. In a cancelled turn the call does
		/// not run, whatever the approver returns.

	struct Params
		/// The settings of the service that are not an administrator's.
	{
		std::string systemPrompt;
			/// The system prompt of every turn.
		int maxRounds = AgentLoop::DEFAULT_MAX_ROUNDS;
			/// The rounds of tool calls of a turn; see AgentLoop.
		int maxTokens = 0;
			/// The limit of an answer, for a provider without its own; 0 for
			/// the default of the provider class (see AnthropicProvider,
			/// OpenAIProvider and OpenAIResponsesProvider).
		std::chrono::milliseconds timeout = std::chrono::seconds(60);
			/// The limit of a call, for a provider without its own.
		std::chrono::milliseconds probeTimeout = std::chrono::seconds(5);
			/// How long a server has to list its models, for a provider without
			/// its own limit. The lookup of its host name is not bounded.
		std::chrono::milliseconds modelsLifetime = std::chrono::seconds(60);
			/// How long the models a provider listed are kept.
		std::map<std::string, std::string> keyUrls;
			/// The base URLs the keys of the environment variables belong to,
			/// by kind, for a host that reaches an API through a gateway of its
			/// own. An entry takes the place of the default base URL of its
			/// kind, and of a kind with the same variable, as the key is then
			/// the one of the gateway. A provider gets the key only if its base
			/// URL is the same text.
		LLMProvider::SessionFactory sessionFactory;
			/// The sessions of the default provider factory; empty for
			/// createClientSession().
		ProviderFactory providerFactory;
			/// Creates the providers; empty for those of this library, as the
			/// kind says.
		Store store;
			/// Stores the settings; empty to keep them in memory only.
		Approver approver;
			/// Decides which tool calls of a turn run; empty for all. The tools
			/// run with the identity of the user, and the input the model gives
			/// them is untrusted (see AgentLoop): a host whose users may not run
			/// every call a model makes for them decides here.
		std::string loggerName = "AI.ChatService";
			/// The logger of the service.
		CancellableApprover cancellableApprover;
			/// Decides in place of approver, unless it is empty.
	};

	ChatService() = delete;

	ChatService(std::shared_ptr<ToolRegistry> pTools, const ChatSettings& settings, const Params& params);
		/// Creates the service with the tools of the application and the
		/// settings the host stored.
		///
		/// Throws Poco::InvalidArgumentException if pTools is null, maxRounds
		/// is below 1, the settings are not valid (see configure()), or keyUrls
		/// has a kind without a key variable or a base URL with a placeholder,
		/// as the host does not choose the servers behind one.

	ChatService(const ChatService&) = delete;
	ChatService(ChatService&&) = delete;
	ChatService& operator = (const ChatService&) = delete;
	ChatService& operator = (ChatService&&) = delete;

	~ChatService();
		/// Destroys the service. No turn may run any more: a host cancels the
		/// turns with cancelAll() and waits until its request handlers have
		/// ended.

	void chat(Poco::JSON::Array& conversation, const Poco::AI::MCP::Identity& user, const std::string& chatId, const EventSink& onEvent, std::shared_ptr<Cancellation> pCancellation = nullptr);
		/// Runs a turn on conversation, the messages of the user and the
		/// answers so far as {"role", "content"} objects, and appends the turn
		/// to it, in the format of the provider. The tools run with the
		/// identity of the user in their request context, and decide with it
		/// what the user may do. The turn can be cancelled by the principal of
		/// the user and the id of the chat, and through pCancellation, which
		/// stops this turn alone; without one the service makes its own. A
		/// cancel also ends the search for a server and a model, with the
		/// exceptions LLMProvider::chat() names. Every turn ends with a done
		/// event, also one that could not start, e.g. without a provider.
		///
		/// A turn that has no model yet, or no server for a base URL with a
		/// placeholder, first asks the provider for its models. When another
		/// caller is asking it already with the same settings, the turn waits
		/// for the answer instead, and asks only if that caller is cancelled.
		/// A question takes at most the probe timeout for each server (see
		/// Params::probeTimeout).
		///
		/// Only a provider of the same API takes an appended turn back: a host
		/// that keeps a conversation while the provider may change keeps the
		/// text of the answers instead, as messages of the assistant.

	int cancel(const std::string& principal, const std::string& chatId = std::string());
		/// Cancels the turns of the principal, the one of the identity they
		/// were started with, that run in the chat, or all of theirs for an
		/// empty chatId. Returns how many. An empty principal, a caller who is
		/// not signed in, cancels none: it is everybody's who is not signed
		/// in. Their turns stop through the cancellation they were started
		/// with, or cancelAll().

	void cancelAll();
		/// Cancels every turn that runs.

	[[nodiscard]] std::string provider() const;
		/// Returns the provider in use, or an empty string when none is
		/// enabled.

	[[nodiscard]] std::string model() const;
		/// Returns the model in use: the one selected, else the first the
		/// provider offers as far as the service knows; may be empty until
		/// models() has asked the provider.

	[[nodiscard]] std::vector<std::string> providers() const;
		/// Returns the enabled providers.

	[[nodiscard]] std::vector<std::string> models();
		/// Returns the models of the provider in use: its list, else what it
		/// listed itself, which is asked for when the service has none or the
		/// one it has is older than modelsLifetime. A provider that did not
		/// answer, or answered that it has no listing, is asked again after
		/// ten seconds at the earliest, and offers what it listed before
		/// meanwhile, unless another of its servers answers instead. One
		/// caller at a time asks a provider: the others get what is known
		/// meanwhile, maybe nothing, without waiting. Only turns wait for the
		/// answer (see chat()).

	[[nodiscard]] std::vector<std::string> models(const std::string& provider);
		/// Returns the models of a provider, as models() does for the one in
		/// use; nothing for a provider that is not configured.

	[[nodiscard]] std::vector<ProviderStatus> providerStatus() const;
		/// Returns the status of every enabled provider.

	void selectProvider(const std::string& name);
		/// Puts the provider in use, with the first model it offers, and stores
		/// the settings.
		///
		/// Throws Poco::NotFoundException if the provider is not enabled.

	void selectModel(const std::string& model);
		/// Puts the model in use and stores the settings. While no provider is
		/// enabled, the model is kept for the first one that will be, unless
		/// that has a list of models that does not name it.
		///
		/// Throws Poco::InvalidArgumentException if model is empty, and
		/// Poco::NotFoundException if the provider in use has a list of
		/// models (ProviderSettings::models) that does not name it.

	[[nodiscard]] ProviderStatus retry(const std::string& name);
		/// Asks the provider for its models now, with failover among its
		/// servers, and returns what came of it; while another caller asks
		/// the provider, the status known so far.
		///
		/// Throws Poco::NotFoundException if the provider is not enabled.

	[[nodiscard]] ChatSettings settings() const;
		/// Returns the settings, keys included: the configured providers in
		/// their order, then every kind with defaults that is not among them,
		/// disabled.

	void configure(const std::vector<ProviderSettings>& providers);
		/// Replaces the providers and stores the settings. A provider left out
		/// is removed, and its key with it; a kind with defaults comes back
		/// disabled. That kind and an entry without a key keep the key the
		/// provider had, unless its base URL or servers differ: a key does not
		/// go to another address. setKey() clears one.
		/// When the provider in use is no longer enabled, the first enabled one
		/// is used; when its model is no longer in its list, the first of the
		/// list.
		///
		/// Throws Poco::InvalidArgumentException if a name is empty or used
		/// twice, a provider of another kind than those with defaults has no
		/// base URL, a limit is negative, a provider has a request member that
		/// its class builds itself, or no provider is enabled.

	void setKey(const std::string& provider, const std::string& key);
		/// Sets or, with an empty key, clears the key of a provider, and stores
		/// the settings.
		///
		/// The key goes to the base URL and the servers the provider has. Where
		/// others than the host change the settings, they may have removed a
		/// provider and added another one under its name, which drops the key:
		/// check its address in settings() before setting a key by name.
		///
		/// Throws Poco::NotFoundException if the provider is not configured.

	[[nodiscard]] bool hasKey(const std::string& provider) const;
		/// Returns true if the provider has a key: its own, or the key of the
		/// environment at the base URL that key belongs to.

	[[nodiscard]] static bool sameAddress(const ProviderSettings& first, const ProviderSettings& second);
		/// Returns true if both settings reach their provider at the same
		/// base URL, the default of the kind for none, with the same servers.

	[[nodiscard]] static std::string failureName(ContentEvent::FailureCode code);
		/// The name of a failure in an error event: unauthenticated,
		/// rate_limited, quota_exceeded, overloaded, server_error,
		/// request_rejected, malformed_tool_input, stream_interrupted,
		/// stream_error, provider_unreachable, no_answer or round_limit;
		/// empty for NONE.

	[[nodiscard]] static std::string stopReasonName(ChatResult::StopReason reason);
		/// The name of a stop reason in a done event: unknown, end_turn,
		/// tool_use, max_tokens, stop_sequence, refusal, content_filter,
		/// paused, cancelled or failure.

	[[nodiscard]] static Poco::JSON::Object::Ptr toJSON(const AgentEvent& event);
		/// Returns the event as the service reports it. The content of a
		/// failure, without the stack trace of an exception, becomes the
		/// detail, but for the round limit, whose text is the agent loop's own.

private:
	struct Runtime
		/// What the service learnt of a provider since its settings changed.
	{
		ProviderStatus status;
		std::string server;
			/// The base URL of the server that answered last, for a base URL
			/// with a placeholder.
		std::vector<std::string> models;
			/// What the provider listed last.
		std::string lister;
			/// The base URL of the server that listed them.
		bool answered = false;
			/// Whether it answered the question for them, if only to say that
			/// it has no listing.
		std::optional<std::string> failure;
			/// Why it did not list them when it was last asked, if so.
		Poco::Clock asked;
			/// When it was last asked for them.
	};

	struct Listing
		/// The models a provider offers, maybe those of an earlier listing.
	{
		std::vector<std::string> models;
		std::optional<std::string> failure;
			/// Why the provider did not list them when it was last asked,
			/// if so.
	};

	struct Turn
	{
		std::string principal;
		std::string chatId;
		std::shared_ptr<Cancellation> pCancellation;
	};

	class TurnGuard;
	struct Answer;
	struct Question;
	class QuestionGuard;

	using QuestionKey = std::pair<std::string, Poco::UInt64>;
		/// The name of a provider, with the generation of the settings it is
		/// asked with.

	int cancelTurns(const std::function<bool (const Turn& turn)>& isMeant);
		/// Cancels the turns isMeant returns true for, and returns how many.
		/// The aborts run without the lock of the turns: one of an application
		/// may cancel another turn.

	[[nodiscard]] static ChatSettings complete(ChatSettings settings);
	static void validate(const ChatSettings& settings, bool needsProvider);
	static void normalize(ChatSettings& settings);
	[[nodiscard]] static std::optional<ProviderSettings> find(const ChatSettings& settings, const std::string& name);
	[[nodiscard]] static bool sameConnection(const ProviderSettings& first, const ProviderSettings& second);
	[[nodiscard]] ChatSettings current() const;
	void change(const ChatSettings& settings);
	[[nodiscard]] ProviderStatus probe(const ProviderSettings& settings, std::string& server, Listing& listing, Cancellation& cancellation) const;
	void record(const std::string& name, Poco::UInt64 generation, const std::string& server, ProviderStatus& status, Listing& listing);
	[[nodiscard]] std::string keyOf(const ProviderSettings& settings) const;
	[[nodiscard]] std::shared_ptr<LLMProvider> createProvider(const ProviderSettings& settings, const std::string& baseUrl, const std::string& model, std::chrono::milliseconds timeout) const;
	[[nodiscard]] Listing modelsOf(const ProviderSettings& settings, Poco::UInt64 generation, Cancellation& cancellation, bool isTurn);
	[[nodiscard]] std::optional<Answer> probeOnce(const ProviderSettings& settings, Poco::UInt64 generation, Cancellation& cancellation, bool waits);
	void connectionFailed(const std::string& name, Poco::UInt64 generation, const std::string& server, const std::string& detail);
	void providerAnswered(const std::string& name, Poco::UInt64 generation);
	[[nodiscard]] std::chrono::milliseconds probeTimeoutOf(const ProviderSettings& settings) const;

	std::shared_ptr<ToolRegistry> _pTools;
	const Params _params;
	Poco::FastMutex _changeMutex;
	mutable Poco::FastMutex _mutex;
	ChatSettings _settings;
	std::map<std::string, Poco::UInt64> _generations;
		/// How often the connection of each provider changed: an answer counts
		/// only for the settings the provider had when it was asked.
	std::map<std::string, Runtime> _runtime;
	std::map<QuestionKey, std::shared_ptr<Question>> _questions;
		/// The questions for the models of a provider that have no answer yet:
		/// no other caller asks the provider with the same settings meanwhile.
	Poco::Condition _answerCondition;
		/// Wakes the turns that wait for the answer to one of them.
	Poco::FastMutex _turnsMutex;
	std::list<Turn> _turns;
};


} // namespace Poco::AI


#endif // AI_ChatService_INCLUDED
