//
// OpenAIProvider.h
//
// Library: AI
// Package: Providers
// Module:  OpenAIProvider
//
// A provider for the OpenAI Chat Completions API and the servers that
// implement the same wire format.
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef AI_OpenAIProvider_INCLUDED
#define AI_OpenAIProvider_INCLUDED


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


class AI_API OpenAIProvider: public LLMProvider
	/// A provider for the OpenAI Chat Completions API, as served by OpenAI
	/// and by the servers that implement the same wire format (ollama,
	/// llama.cpp, vLLM and others). Streams the response (server-sent
	/// events) and reports function calls as tool calls; also lists the
	/// models the server offers and computes embeddings. A refusal the model
	/// streams in place of the content ends the call with
	/// ChatResult::StopReason::REFUSAL and the refusal as
	/// ChatResult::explanation.
	///
	/// The turn a call returns also carries what some servers send beside the
	/// answer and want back with it: the reasoning, under the name it came
	/// with (reasoning_content or reasoning, and reasoning_details for the
	/// blocks of OpenRouter), and the members of a tool call this provider
	/// does not know, such as extra_content with the thought signature of a
	/// Gemini model. Reasoning is no text of the answer: it is neither
	/// reported nor in ChatResult::text.
	///
	/// Chat Completions takes tools for OpenAI's current reasoning models
	/// only with the reasoning_effort "none", and for some of them not at
	/// all. A model with another default needs that value in the request, see
	/// Params::requestMembers. The provider does not add it by itself, as
	/// some models refuse it. Tools together with reasoning, and reasoning
	/// that goes on across tool turns, need the Responses API of OpenAI: see
	/// OpenAIResponsesProvider.
	///
	/// Sessions come from the session factory, createClientSession() by
	/// default; an https base URI needs Poco::Net::HTTPSSessionInstantiator
	/// registered by the application.
	///
	/// This library is not affiliated with or endorsed by OpenAI; the name
	/// identifies the API format it speaks.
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
		int maxTokens = 4096;
			/// The most output tokens a call asks for; 0 sends no limit.
		std::string maxTokensField = "max_completion_tokens";
			/// The request field of the limit. OpenAI takes this one, and its
			/// reasoning models only this one; some compatible servers know
			/// only the deprecated "max_tokens".
		bool streamUsage = true;
			/// Asks for the usage of a call at the end of its stream
			/// (stream_options.include_usage), without which OpenAI reports
			/// none; off for a server that refuses the option.
		std::chrono::milliseconds timeout{0};
			/// How long connecting, sending and each read may take, and
			/// listModels() as a whole; zero leaves the session's own timeouts,
			/// and std::chrono::milliseconds::max() is in effect no limit. The
			/// lookup of the host name is not bounded. For https behind a
			/// proxy, neither is the opening of the tunnel as a whole, only
			/// each step of it: a proxy that answers in pieces holds a call for
			/// longer, also listModels().
		bool supportsTools = true;
			/// When false, no tools are sent, for servers that reject them.
		std::size_t maxResponseSize = DEFAULT_MAX_RESPONSE_SIZE;
			/// The limit of a response body, of one event of a stream, and of
			/// the answer that a stream adds up to (its text, reasoning and tool
			/// calls), in bytes. A larger one fails the call, and so does one
			/// with more than DEFAULT_MAX_MESSAGE_VALUES JSON values, unless it
			/// answers embed(): the vectors of many texts have more.
		Poco::JSON::Object::Ptr requestMembers;
			/// Members added to every chat request body, e.g.
			/// {"reasoning_effort": "none"}, which some models of OpenAI need
			/// to take tools. The members the provider builds itself from
			/// Params and the ChatRequest are refused: model, messages,
			/// max_tokens, max_completion_tokens, stream, stream_options,
			/// tools and tool_choice.
		Poco::Net::NameValueCollection headers;
			/// Headers sent with every request, e.g. OpenAI-Organization.
	};

	OpenAIProvider() = delete;

	explicit OpenAIProvider(const Params& params, SessionFactory sessionFactory = SessionFactory());
		/// Creates the provider. Throws a Poco::InvalidArgumentException if
		/// params.requestMembers has a member the provider builds itself.

	~OpenAIProvider() override;
		/// Destroys the provider.

	void setModel(const std::string& model) override;
		/// See LLMProvider::setModel().

	[[nodiscard]] std::string getModel() const override;
		/// See LLMProvider::getModel().

	[[nodiscard]] std::vector<std::string> listModels(Cancellation& cancellation) override;
		/// Asks the server what it serves (GET {baseURI}/models, the discovery
		/// endpoint the compatible servers implement too) and returns the model
		/// ids, sorted. Models whose id contains "embed" are left out: they
		/// appear in the same list but cannot answer a chat request.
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
		/// Makes one call of the model (POST {baseURI}/chat/completions), see
		/// LLMProvider::chat().

	void appendToolResult(Poco::JSON::Array& messages, const std::string& toolCallId, const Poco::AI::MCP::ToolResult& result) const override;
		/// Appends a message with role "tool". Its content is the text of the
		/// result (see toolResultText()): the format takes no images in a tool
		/// result, and has no error flag, so an error result is passed as its
		/// text.

	[[nodiscard]] std::vector<std::vector<float>> embed(const std::vector<std::string>& texts, const std::string& model, int dimensions = 0) const;
		/// Returns one embedding vector per input text via the embeddings
		/// endpoint (POST {baseURI}/embeddings), in the order of the texts. The
		/// model is passed explicitly because embedding models are distinct
		/// from chat models. A dimensions value above 0 is forwarded as the
		/// request parameter of the same name (only some servers honour it).
		/// All vectors have the same length.
		///
		/// Throws Poco::Net::HTTPException for an HTTP error status, also when
		/// its text does not arrive in full, another Poco::Net::NetException
		/// when the server cannot be reached or does not take the request in
		/// time, Poco::TimeoutException when it does not answer in time,
		/// Poco::IOException when the response breaks off, and
		/// Poco::DataFormatException for a malformed or too large response.

	[[nodiscard]] std::vector<std::vector<float>> embed(const std::vector<std::string>& texts, const std::string& model, int dimensions, Cancellation& cancellation) const;
		/// Does the same as the other embed(), for a call that another thread
		/// may cancel. A cancel ends it as it ends chat(), also while the
		/// answer is parsed, but the call then throws a Poco::Exception.

	[[nodiscard]] static Poco::JSON::Array::Ptr toOpenAITools(const std::vector<Poco::AI::MCP::Tool>& tools);
		/// Converts tools to the Chat Completions function tool format. The
		/// schemas are copies; one without properties gets an empty object for
		/// them, and says that it allows others if it has no rule for them.
		/// OpenAI refuses oneOf, anyOf, allOf, enum, const and not at the root
		/// of a schema: they go into the description of the tool, as JSON, so
		/// that the model knows them.

private:
	[[nodiscard]] Params params() const;
	[[nodiscard]] Poco::JSON::Object::Ptr requestBody(const ChatRequest& request, const Params& current) const;

	mutable Poco::FastMutex _mutex;
	Params _params;
	const SessionFactory _sessionFactory;
};


} // namespace Poco::AI


#endif // AI_OpenAIProvider_INCLUDED
