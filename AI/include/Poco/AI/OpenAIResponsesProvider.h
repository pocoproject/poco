//
// OpenAIResponsesProvider.h
//
// Library: AI
// Package: Providers
// Module:  OpenAIResponsesProvider
//
// A provider for the OpenAI Responses API and the servers that implement it.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AI_OpenAIResponsesProvider_INCLUDED
#define AI_OpenAIResponsesProvider_INCLUDED


#include "Poco/AI/AI.h"
#include "Poco/AI/Cancellation.h"
#include "Poco/AI/LLMProvider.h"
#include "Poco/AI/SessionFactory.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Object.h"
#include "Poco/Mutex.h"
#include "Poco/Net/NameValueCollection.h"
#include "Poco/URI.h"
#include <chrono>
#include <cstddef>
#include <string>
#include <vector>


namespace Poco::AI {


class AI_API OpenAIResponsesProvider: public LLMProvider
	/// A provider for the OpenAI Responses API, as served by OpenAI and by
	/// the servers that implement it, such as ollama. It is the API for tools
	/// together with reasoning: Chat Completions, which OpenAIProvider speaks,
	/// takes tools for OpenAI's current reasoning models only without
	/// reasoning, and for some of them not at all. Streams the response
	/// (server-sent events) and reports function calls as tool calls. A
	/// refusal the model sends in place of an answer ends the call with
	/// ChatResult::StopReason::REFUSAL and the refusal as
	/// ChatResult::explanation.
	///
	/// The turn a call returns is one object with the output items of the
	/// response as they came, {"object": "response", "output": [...]}; in a
	/// request the provider puts the items in its place. Among them is the
	/// reasoning, encrypted by OpenAI, so that it goes on across tool calls
	/// and turns. It is no text of the answer: it is neither reported nor in
	/// ChatResult::text. The other messages of a conversation are input items
	/// of the API, e.g. {"role": "user", "content": "..."}.
	///
	/// The items come one by one as the server finishes them, or all with the
	/// end of the response. For a server that sends neither, only pieces of
	/// text, a call returns the text but no turn, and the conversation lacks
	/// the answer.
	///
	/// Every request has the whole conversation, and tells the server to store
	/// nothing of it ("store": false).
	///
	/// An answer may have several messages, e.g. what the model is about to do
	/// and then its result; ChatResult::text and the events have an empty line
	/// between them.
	///
	/// Sessions come from the session factory, createClientSession() by
	/// default; an https base URI needs Poco::Net::HTTPSSessionInstantiator
	/// registered by the application.
	///
	/// This library is not affiliated with or endorsed by OpenAI; the name
	/// identifies the API it speaks.
{
public:
	struct Params
		/// The settings of the provider.
	{
		Poco::URI baseURI{"https://api.openai.com/v1"};
			/// The API base, with its version path, e.g.
			/// "http://127.0.0.1:11434/v1" for ollama.
		std::string apiKey;
			/// When empty, no Authorization header is sent (local servers).
		std::string model;
		int maxTokens = 25000;
			/// The most output tokens a call asks for; 0 sends no limit.
			/// Reasoning counts towards it: the default is what OpenAI advises
			/// to reserve at least. OpenAI takes no limit below 16. An answer
			/// that used them all ends with ChatResult::StopReason::MAX_TOKENS,
			/// also when the server calls it complete, as ollama does.
		std::chrono::milliseconds timeout{0};
			/// How long connecting, sending and each read may take, and
			/// listModels() as a whole; zero leaves the session's own timeouts,
			/// and std::chrono::milliseconds::max() is in effect no limit. The
			/// lookup of the host name is not bounded. For https behind a
			/// proxy, neither is the opening of the tunnel as a whole, only
			/// each step of it: a proxy that answers in pieces holds a call for
			/// longer, also listModels().
		std::size_t maxResponseSize = DEFAULT_MAX_RESPONSE_SIZE;
			/// The limit of a response body, and of one event of a stream, in
			/// bytes. A larger one fails the call, and so does one with more
			/// than DEFAULT_MAX_MESSAGE_VALUES JSON values. A stream as a whole
			/// has no limit: it takes memory until it ends or the call is
			/// cancelled.
		Poco::JSON::Object::Ptr requestMembers;
			/// Members added to every request body, e.g.
			/// {"reasoning": {"effort": "low"}}. The members the provider builds
			/// itself from Params and the ChatRequest are refused: model, input,
			/// max_output_tokens, stream, tools and tool_choice; and so are
			/// previous_response_id and conversation, as every request has the
			/// whole conversation. "store" may be replaced.
		Poco::Net::NameValueCollection headers;
			/// Headers sent with every request, e.g. OpenAI-Organization.
	};

	OpenAIResponsesProvider() = delete;

	explicit OpenAIResponsesProvider(const Params& params, SessionFactory sessionFactory = SessionFactory());
		/// Creates the provider. Throws a Poco::InvalidArgumentException if
		/// params.requestMembers has a member that is refused.

	~OpenAIResponsesProvider() override;
		/// Destroys the provider.

	void setModel(const std::string& model) override;
		/// See LLMProvider::setModel().

	[[nodiscard]] std::string getModel() const override;
		/// See LLMProvider::getModel().

	[[nodiscard]] std::vector<std::string> listModels(Cancellation& cancellation) override;
		/// Returns the ids of the models the server offers, as
		/// OpenAIProvider::listModels() does, and throws the same exceptions.
		/// The list does not say which of them the Responses API serves.

	[[nodiscard]] ChatResult chat(const ChatRequest& request, const ContentEventCallback& onEvent, Cancellation& cancellation) override;
		/// Makes one call of the model (POST {baseURI}/responses), see
		/// LLMProvider::chat().

	void appendToolResult(Poco::JSON::Array& messages, const std::string& toolCallId, const Poco::AI::MCP::ToolResult& result) const override;
		/// Appends a function_call_output item. Its output is the text of the
		/// result (see toolResultText()), followed by the images of the
		/// result, which the text names in their place. The format has no
		/// error flag: an error result is passed as its text.

private:
	[[nodiscard]] Params params() const;
	[[nodiscard]] Poco::JSON::Object::Ptr requestBody(const ChatRequest& request, const Params& current) const;

	mutable Poco::FastMutex _mutex;
	Params _params;
	const SessionFactory _sessionFactory;
};


} // namespace Poco::AI


#endif // AI_OpenAIResponsesProvider_INCLUDED
