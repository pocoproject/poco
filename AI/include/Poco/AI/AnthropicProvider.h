//
// AnthropicProvider.h
//
// Library: AI
// Package: Providers
// Module:  AnthropicProvider
//
// A provider for the Anthropic Messages API.
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AI_AnthropicProvider_INCLUDED
#define AI_AnthropicProvider_INCLUDED


#include "Poco/AI/AI.h"
#include "Poco/AI/Cancellation.h"
#include "Poco/AI/LLMProvider.h"
#include "Poco/AI/SessionFactory.h"
#include "Poco/AI/MCP/Tool.h"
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


class AI_API AnthropicProvider: public LLMProvider
	/// A provider for the Anthropic Messages API: the response streams in as
	/// server-sent events; tool use, thinking blocks and prompt caching
	/// markers are supported.
	///
	/// The assistant turn a call returns carries every block the model
	/// produced, in its order and with its members as they came: thinking and
	/// redacted thinking with their signatures, citations, the summary of a
	/// compaction, and blocks of types this provider does not know. The API
	/// requires the turns back as they came. Send the whole conversation back
	/// unchanged, with the same system prompt and tools: a change makes
	/// replayed thinking invalid. Left out is only what the API would refuse
	/// back: a thinking block without its signature, and a text block with
	/// nothing but whitespace. A tool call with malformed input goes back
	/// with an empty one, or not at all if the answer was cut.
	///
	/// An answer that ends for a reason this provider does not know is not
	/// kept, like a refused one: the ChatResult has neither a turn nor tool
	/// calls, its stop reason is UNKNOWN, and stopDetail says which reason it
	/// was. Some such answers the API wants discarded, e.g. one that ends
	/// with schema_enforcement_failed.
	///
	/// Requests carry cache markers on the system prompt, on the last tool
	/// and on the last block of the last message, so that each call of an
	/// agent loop reads the conversation so far from the prompt cache. The
	/// API takes four markers at most; messages and request members that
	/// bring their own count towards that.
	///
	/// Sessions come from the session factory, createClientSession() by
	/// default; an https base URI needs Poco::Net::HTTPSSessionInstantiator
	/// registered by the application.
	///
	/// This library is not affiliated with or endorsed by Anthropic; the name
	/// identifies the API it speaks.
{
public:
	static constexpr char DEFAULT_API_VERSION[] = "2023-06-01";
		/// The value of the anthropic-version header sent by default.

	struct Params
		/// The settings of the provider.
	{
		Poco::URI baseURI{"https://api.anthropic.com/v1"};
			/// The API base, with its version path.
		std::string apiKey;
			/// When empty, no x-api-key header is sent but one from headers.
		std::string model;
		int maxTokens = 16000;
			/// The most output tokens a call asks for. Thinking counts towards
			/// it.
		std::chrono::milliseconds timeout{0};
			/// How long connecting, sending and each read may take, and
			/// listModels() as a whole; zero leaves the session's own timeouts,
			/// and std::chrono::milliseconds::max() is in effect no limit. The
			/// lookup of the host name is not bounded. For https behind a
			/// proxy, neither is the opening of the tunnel as a whole, only
			/// each step of it: a proxy that answers in pieces holds a call for
			/// longer, also listModels().
		std::string apiVersion = DEFAULT_API_VERSION;
		std::size_t maxResponseSize = DEFAULT_MAX_RESPONSE_SIZE;
			/// The limit of a response body, of one event of a stream, and of
			/// the answer that a stream adds up to (its text, thinking, tool
			/// calls and other blocks), in bytes. A larger one fails the call,
			/// and so does one with more than DEFAULT_MAX_MESSAGE_VALUES JSON
			/// values.
		Poco::JSON::Object::Ptr requestMembers;
			/// Members added to every request body, e.g.
			/// {"thinking": {"type": "adaptive"}}. The members the provider
			/// builds itself from Params and the ChatRequest are refused:
			/// model, max_tokens, messages, system, stream, tools and
			/// tool_choice.
		Poco::Net::NameValueCollection headers;
			/// Headers sent with every request, e.g. anthropic-beta.
	};

	AnthropicProvider() = delete;

	explicit AnthropicProvider(const Params& params, SessionFactory sessionFactory = SessionFactory());
		/// Creates the provider. Throws a Poco::InvalidArgumentException if
		/// params.requestMembers has a member the provider builds itself.

	~AnthropicProvider() override;
		/// Destroys the provider.

	void setModel(const std::string& model) override;
		/// See LLMProvider::setModel().

	[[nodiscard]] std::string getModel() const override;
		/// See LLMProvider::getModel().

	[[nodiscard]] std::vector<std::string> listModels(Cancellation& cancellation) override;
		/// Returns the ids of the models the API serves (GET {baseURI}/models).
		///
		/// Throws Poco::NotImplementedException for a server without a listing
		/// (HTTP 404, 405 or 501), Poco::Net::HTTPException for another HTTP
		/// error status, also when its text does not arrive in full, another
		/// Poco::Net::NetException when the server cannot be reached,
		/// Poco::IOException when the response breaks off,
		/// Poco::DataFormatException for a malformed response and
		/// Poco::TimeoutException when any other response has not ended within
		/// Params::timeout.

	[[nodiscard]] ChatResult chat(const ChatRequest& request, const ContentEventCallback& onEvent, Cancellation& cancellation) override;
		/// Makes one call of the model (POST {baseURI}/messages), see
		/// LLMProvider::chat().

	void appendToolResult(Poco::JSON::Array& messages, const std::string& toolCallId, const Poco::AI::MCP::ToolResult& result) const override;
		/// Appends a tool_result block, with is_error set for an error result,
		/// to the user message of tool results that ends the conversation, or
		/// in a new one. Text and image blocks are passed on, other blocks as
		/// JSON text, and so is the structured content of a result without a
		/// text block.
		///
		/// The API refuses an error result that is empty or holds anything but
		/// text, and in any result an image without data. In place of such an
		/// image the model gets a line of text that says what was left out; an
		/// error without content says "The tool failed without a message."

	[[nodiscard]] static Poco::JSON::Array::Ptr toAnthropicTools(const std::vector<Poco::AI::MCP::Tool>& tools);
		/// Converts tools to the Messages API tool format, with the cache
		/// marker on the last one. The schemas are copies; one without
		/// properties gets an empty object for them, and says that it allows
		/// others if it has no rule for them. The API refuses oneOf, anyOf and
		/// allOf at the root of a schema: they go into the description of the
		/// tool, as JSON, so that the model knows them.

private:
	[[nodiscard]] Params params() const;
	[[nodiscard]] Poco::JSON::Object::Ptr requestBody(const ChatRequest& request, const Params& current) const;

	mutable Poco::FastMutex _mutex;
	Params _params;
	const SessionFactory _sessionFactory;
};


} // namespace Poco::AI


#endif // AI_AnthropicProvider_INCLUDED
