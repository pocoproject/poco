//
// OpenAIProvider.cpp
//
// Library: AI
// Package: Providers
// Module:  OpenAIProvider
//
// Copyright (c) 2025-2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/OpenAIProvider.h"
#include "Poco/AI/ToolRegistry.h"
#include "Poco/AI/MCP/HTTP/EventStreamReader.h"
#include "ProviderCall.h"
#include "ToolInput.h"
#include "Poco/Net/NetException.h"
#include "Poco/Format.h"
#include "Poco/String.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <istream>
#include <map>
#include <optional>
#include <utility>


using Poco::JSON::Object;
using Poco::JSON::Array;


namespace Poco::AI {


namespace
{
	using StopReason = ChatResult::StopReason;
	using FailureCode = ContentEvent::FailureCode;


	struct ToolAccumulator
		/// One tool call of a streamed response, assembled from its pieces, or
		/// one of the pieces.
	{
		std::optional<int> index;
		std::string id;
		std::string name;
		std::string arguments;
		std::map<std::string, Poco::Dynamic::Var> members;
			/// The members this provider does not know.
	};


	[[nodiscard]] StopReason stopReasonOf(const std::string& value)
	{
		if (value == "stop") return StopReason::END_TURN;
		if (value == "tool_calls" || value == "function_call") return StopReason::TOOL_USE;
		if (value == "length") return StopReason::MAX_TOKENS;
		// Gemini adds what was found, e.g. "content_filter: RECITATION".
		if (value.starts_with("content_filter")) return StopReason::CONTENT_FILTER;
		return StopReason::UNKNOWN;
	}


	void authorize(ProviderCall& call, const std::string& apiKey)
	{
		if (!apiKey.empty())
		{
			call.setHeader("Authorization", "Bearer " + apiKey);
		}
	}


	[[nodiscard]] std::string errorText(const Object::Ptr& pError)
		/// The message of an error object, which some servers send as a string.
	{
		const std::string message = stringOf(pError, "message");
		return message.empty() ? serializeJSON(Poco::Dynamic::Var(pError)) : message;
	}


	[[nodiscard]] std::string argumentsOf(const Object::Ptr& pFunction)
		/// The arguments in a piece of a tool call, as JSON text. Some servers
		/// send the value in place of its text, and some an empty object with
		/// the first piece and the text with the next ones.
	{
		const Poco::Dynamic::Var arguments = memberOf(pFunction, "arguments");
		if (arguments.isEmpty()) return std::string();
		if (arguments.isString()) return arguments.extract<std::string>();
		const std::string text = serializeJSON(arguments);
		return text == "{}" ? std::string() : text;
	}


	[[nodiscard]] ToolAccumulator pieceOf(const Object::Ptr& pToolCall)
		/// The piece of a tool call in an element of delta.tool_calls.
	{
		ToolAccumulator piece;
		if (memberOf(pToolCall, "index").isInteger()) piece.index = pToolCall->getValue<int>("index");
		piece.id = stringOf(pToolCall, "id");
		const Object::Ptr pFunction = pToolCall->getObject("function");
		piece.name = stringOf(pFunction, "name");
		piece.arguments = argumentsOf(pFunction);
		for (const auto& [name, value]: *pToolCall)
		{
			const bool isKnown = name == "index" || name == "id" || name == "type" || name == "function";
			if (!isKnown && !value.isEmpty()) piece.members[name] = value;
		}
		return piece;
	}


	[[nodiscard]] ToolAccumulator* callOf(const ToolAccumulator& piece, std::vector<ToolAccumulator>& calls)
		/// The call a piece may continue: the one with its index and its id,
		/// else the last one with its index, where a call without an index
		/// counts as 0; for a piece without an index the one with its id, else
		/// the last one. Null if there is none.
	{
		if (piece.index.has_value())
		{
			const auto hasIndex = [&piece](const ToolAccumulator& call) { return call.index.value_or(0) == *piece.index; };
			auto it = std::find_if(calls.rbegin(), calls.rend(), [&piece, &hasIndex](const ToolAccumulator& call) { return hasIndex(call) && !piece.id.empty() && call.id == piece.id; });
			if (it == calls.rend()) it = std::find_if(calls.rbegin(), calls.rend(), hasIndex);
			return it == calls.rend() ? nullptr : &*it;
		}
		const auto it = std::find_if(calls.begin(), calls.end(), [&piece](const ToolAccumulator& call) { return call.id == piece.id; });
		if (it != calls.end() && !piece.id.empty()) return &*it;
		return calls.empty() ? nullptr : &calls.back();
	}


	[[nodiscard]] bool beginsCall(const ToolAccumulator& piece, const ToolAccumulator& call)
		/// Whether a piece that may continue call begins another one instead.
		/// Some servers give all calls the same index, or none, and maybe no
		/// ids. A piece with a name, and not with the id of call, then begins
		/// a call if the name differs, unless it only brings call its name; or
		/// if call has all its arguments and the piece an id of its own, or
		/// without one the start of arguments. The id alone does not tell: some
		/// servers send another one with every piece, and some the name too.
	{
		if (piece.name.empty() || (!piece.id.empty() && piece.id == call.id)) return false;
		if (piece.name != call.name) return !piece.id.empty() || !call.name.empty();
		if (piece.id.empty() && !Poco::trimLeft(piece.arguments).starts_with('{')) return false;
		// Most pieces do not end the object: the text is not parsed for them.
		const std::string::size_type end = call.arguments.find_last_not_of(" \t\r\n");
		return end != std::string::npos && call.arguments[end] == '}' && parseObject(call.arguments) != nullptr;
	}


	void addPiece(const ToolAccumulator& piece, std::vector<ToolAccumulator>& calls, AnswerSize& kept)
		/// Adds a piece to the call it continues, or begins a call with it.
	{
		kept.addText(piece.arguments);
		for (const auto& [name, value]: piece.members)
		{
			kept.addText(name);
			kept.addValue(value);
		}
		ToolAccumulator* pCall = callOf(piece, calls);
		if (pCall == nullptr || beginsCall(piece, *pCall))
		{
			kept.addValue(piece.id);
			kept.addValue(piece.name);
			calls.push_back(piece);
			return;
		}
		// The next pieces may carry null or empty ids and names.
		if (!piece.id.empty()) pCall->id = piece.id;
		if (!piece.name.empty()) pCall->name = piece.name;
		pCall->arguments += piece.arguments;
		for (const auto& [name, value]: piece.members) pCall->members[name] = value;
	}


	void addReasoning(const Object::Ptr& pDelta, std::map<std::string, std::string>& reasoning, Array& details, AnswerSize& kept)
		/// Adds a piece of the reasoning under the name it has: the format
		/// names none, and servers use one of these two. OpenRouter also sends
		/// it as an array of blocks, which must go back in their order.
	{
		for (const char* name: {"reasoning_content", "reasoning"})
		{
			const Poco::Dynamic::Var text = memberOf(pDelta, name);
			if (!text.isString()) continue;
			kept.addText(text.extract<std::string>());
			reasoning[name] += text.extract<std::string>();
		}
		const Array::Ptr pDetails = pDelta == nullptr ? Array::Ptr() : pDelta->getArray("reasoning_details");
		if (pDetails == nullptr) return;
		for (const Poco::Dynamic::Var& detail: *pDetails)
		{
			kept.addValue(detail);
			details.add(detail);
		}
	}
}


OpenAIProvider::OpenAIProvider(const Params& params, SessionFactory sessionFactory):
	_params(params),
	_sessionFactory(std::move(sessionFactory))
{
	refuseRequestMembers(_params.requestMembers, {"model", "messages", "max_tokens", "max_completion_tokens", "stream", "stream_options", "tools", "tool_choice"});
}


OpenAIProvider::~OpenAIProvider() = default;


OpenAIProvider::Params OpenAIProvider::params() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _params;
}


void OpenAIProvider::setModel(const std::string& model)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_params.model = model;
}


std::string OpenAIProvider::getModel() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _params.model;
}


Object::Ptr OpenAIProvider::requestBody(const ChatRequest& request, const Params& current) const
{
	Array::Ptr pMessages = new Array;
	if (!request.systemPrompt.empty())
	{
		Object::Ptr pSystem = new Object;
		pSystem->set("role", "system");
		pSystem->set("content", request.systemPrompt);
		pMessages->add(pSystem);
	}
	for (const auto& message: request.messages)
	{
		pMessages->add(message);
	}

	Object::Ptr pBody = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pBody->set("model", current.model);
	if (current.maxTokens > 0)
	{
		pBody->set(current.maxTokensField.empty() ? std::string("max_completion_tokens") : current.maxTokensField, current.maxTokens);
	}
	pBody->set("messages", pMessages);
	pBody->set("stream", true);
	if (current.streamUsage)
	{
		// Without it a stream reports no usage.
		Object::Ptr pOptions = new Object;
		pOptions->set("include_usage", true);
		pBody->set("stream_options", pOptions);
	}
	if (current.supportsTools && !request.tools.empty())
	{
		pBody->set("tools", toOpenAITools(request.tools));
		if (request.toolChoice == ChatRequest::ToolChoice::NONE)
		{
			pBody->set("tool_choice", "none");
		}
	}
	mergeMembers(*pBody, current.requestMembers);
	return pBody;
}


ChatResult OpenAIProvider::chat(const ChatRequest& request, const ContentEventCallback& onEvent, Cancellation& cancellation)
{
	if (cancellation.cancelled()) return cancelled();
	const Params current = params();
	const std::string body = serializeJSON(requestBody(request, current));

	ProviderCall call(_sessionFactory, joinURI(current.baseURI, "chat/completions"), Poco::Net::HTTPRequest::HTTP_POST, current.timeout, current.headers);
	call.setHeader("Content-Type", "application/json");
	call.setHeader("Accept", "text/event-stream");
	authorize(call, current.apiKey);
	ChatResult result;
	bool streaming = false;
	try
	{
		// From the send on, a cancel shuts the connection down, so that what
		// waits returns.
		call.send(body, cancellation);
		std::istream& stream = call.receive();
		const int status = static_cast<int>(call.response().getStatus());
		if (status != Poco::Net::HTTPResponse::HTTP_OK)
		{
			const std::string text = call.readError(stream);
			if (cancellation.cancelled()) return cancelled();
			reportFailure(onEvent, failureCodeOf(status, text), Poco::format("OpenAI API error %d: %s", status, excerpt(text)), &call.response());
			return failed();
		}
		streaming = true;

		// Each event is a chat.completion.chunk; the stream ends with [DONE].
		// Text arrives in choices[0].delta.content and is reported at once;
		// a refusal arrives in delta.refusal instead; tool calls arrive in
		// pieces (id and name first, then the arguments as JSON text) and are
		// reported once the stream is complete; reasoning is only kept for the
		// turn.
		std::vector<ToolAccumulator> toolCalls;
		std::map<std::string, std::string> reasoning;
		Array::Ptr pReasoningDetails = new Array;
		std::string refusal;
		AnswerSize kept(current.maxResponseSize);
		bool complete = false;
		Poco::AI::MCP::HTTP::EventStreamReader reader(stream, current.maxResponseSize);
		Poco::AI::MCP::HTTP::EventStreamReader::Event event;
		while (!complete && reader.next(event))
		{
			if (cancellation.cancelled()) return cancelled();
			if (event.data == "[DONE]")
			{
				complete = true;
				break;
			}
			const Object::Ptr pChunk = parseOrderedObject(event.data);
			if (pChunk == nullptr) continue;
			if (pChunk->has("error") && !pChunk->isNull("error"))
			{
				// An error after the 200, as vLLM and llama.cpp send it; a
				// gateway may send a null one with every chunk.
				const Object::Ptr pError = pChunk->getObject("error");
				reportFailure(onEvent, FailureCode::STREAM_ERROR, "OpenAI stream error: " + (pError == nullptr ? pChunk->get("error").toString() : errorText(pError)), &call.response());
				return failed();
			}
			const Object::Ptr pUsage = pChunk->getObject("usage");
			if (pUsage != nullptr)
			{
				result.usage.inputTokens = countOf(pUsage, "prompt_tokens");
				result.usage.outputTokens = countOf(pUsage, "completion_tokens");
				result.usage.cachedInputTokens = countOf(pUsage->getObject("prompt_tokens_details"), "cached_tokens");
			}
			const Array::Ptr pChoices = pChunk->getArray("choices");
			const Object::Ptr pChoice = (pChoices == nullptr || pChoices->size() == 0) ? Object::Ptr() : pChoices->getObject(0);
			if (pChoice == nullptr) continue;

			const Object::Ptr pDelta = pChoice->getObject("delta");
			const std::string text = stringOf(pDelta, "content");
			kept.addText(text);
			if (!text.empty())
			{
				result.text += text;
				if (onEvent != nullptr)
				{
					ContentEvent textEvent;
					textEvent.text = text;
					onEvent(textEvent);
				}
			}
			const std::string refused = stringOf(pDelta, "refusal");
			kept.addText(refused);
			refusal += refused;
			addReasoning(pDelta, reasoning, *pReasoningDetails, kept);
			const Array::Ptr pToolCalls = pDelta == nullptr ? Array::Ptr() : pDelta->getArray("tool_calls");
			for (std::size_t i = 0; pToolCalls != nullptr && i < pToolCalls->size(); ++i)
			{
				const Object::Ptr pToolCall = pToolCalls->getObject(static_cast<unsigned>(i));
				if (pToolCall != nullptr) addPiece(pieceOf(pToolCall), toolCalls, kept);
			}
			const std::string finishReason = stringOf(pChoice, "finish_reason");
			if (!finishReason.empty())
			{
				result.stopDetail = finishReason;
				result.stopReason = stopReasonOf(finishReason);
			}
		}
		if (cancellation.cancelled()) return cancelled();
		if (!complete && result.stopDetail.empty())
		{
			// Without its end the response is incomplete: no tool call of it runs.
			const std::string reason = call.networkError();
			reportFailure(onEvent, FailureCode::STREAM_INTERRUPTED, "OpenAI response stream ended before its end" + (reason.empty() ? std::string() : ": " + reason));
			return failed();
		}
		if (!refusal.empty())
		{
			// A refused answer is not kept: no turn to append, no tool to run.
			result.stopReason = StopReason::REFUSAL;
			result.explanation = refusal;
			return result;
		}

		Array::Ptr pCalls = new Array;
		for (const ToolAccumulator& accumulator: toolCalls)
		{
			// Compatible servers may say "stop" beside a tool call: the answer
			// is not complete, also if the call cannot run.
			if (result.stopReason == StopReason::END_TURN) result.stopReason = StopReason::TOOL_USE;
			ToolCall toolCall;
			toolCall.id = accumulator.id;
			toolCall.name = accumulator.name;
			toolCall.index = result.toolCalls.size() + result.malformedToolCalls.size();
			const bool malformed = !parseToolInput(accumulator.arguments, toolCall.input);
			if (malformed)
			{
				// The tool does not run on arguments the model did not give.
				reportFailure(onEvent, FailureCode::MALFORMED_TOOL_INPUT, "OpenAI tool call '" + accumulator.name + "' has malformed arguments");
				if (isCut(result.stopReason)) continue;
				toolCall.input = new Object;
			}
			Object::Ptr pFunction = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
			pFunction->set("name", accumulator.name);
			// The arguments go back as they came, unless a server may refuse them.
			pFunction->set("arguments", malformed || Poco::trim(accumulator.arguments).empty() ? serializeJSON(toolCall.input) : accumulator.arguments);
			Object::Ptr pCall = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
			pCall->set("id", accumulator.id);
			pCall->set("type", "function");
			pCall->set("function", pFunction);
			for (const auto& [name, value]: accumulator.members) pCall->set(name, value);
			pCalls->add(pCall);
			if (malformed)
			{
				result.malformedToolCalls.push_back(toolCall);
				continue;
			}
			result.toolCalls.push_back(toolCall);
			if (onEvent != nullptr)
			{
				ContentEvent toolEvent;
				toolEvent.type = ContentEvent::Type::TOOL_USE;
				toolEvent.toolCall = toolCall;
				onEvent(toolEvent);
			}
		}

		// Reasoning alone makes no turn.
		if (result.text.empty() && pCalls->size() == 0) return result;
		result.assistantMessage = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
		result.assistantMessage->set("role", "assistant");
		for (const auto& [name, text]: reasoning) result.assistantMessage->set(name, text);
		if (pReasoningDetails->size() > 0) result.assistantMessage->set("reasoning_details", pReasoningDetails);
		if (pCalls->size() > 0)
		{
			// The content is the text, or null alongside tool calls.
			result.assistantMessage->set("content", result.text.empty() ? Poco::Dynamic::Var() : Poco::Dynamic::Var(result.text));
			result.assistantMessage->set("tool_calls", pCalls);
		}
		else
		{
			result.assistantMessage->set("content", result.text);
		}
		return result;
	}
	catch (const Poco::Exception& exc)
	{
		if (cancellation.cancelled()) return cancelled();
		if (!streaming) throw;
		reportFailure(onEvent, FailureCode::STREAM_INTERRUPTED, "OpenAI response stream failed: " + exc.displayText());
		return failed();
	}
}


std::vector<std::string> OpenAIProvider::listModels(Cancellation& cancellation)
{
	const Params current = params();
	ProviderCall call(_sessionFactory, joinURI(current.baseURI, "models"), Poco::Net::HTTPRequest::HTTP_GET, current.timeout, current.headers);
	authorize(call, current.apiKey);
	std::vector<std::string> models = requestModelIds(call, "OpenAI", current.timeout, current.maxResponseSize, cancellation);
	// Embedding models share this listing but cannot serve a chat request.
	std::erase_if(models, [](const std::string& id) { return id.find("embed") != std::string::npos; });
	std::sort(models.begin(), models.end());
	return models;
}


std::vector<std::vector<float>> OpenAIProvider::embed(const std::vector<std::string>& texts, const std::string& model, int dimensions) const
{
	std::vector<std::vector<float>> result;
	if (texts.empty()) return result;

	const Params current = params();
	Object::Ptr pBody = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pBody->set("model", model);
	Array::Ptr pInput = new Array;
	for (const std::string& text: texts) pInput->add(text);
	pBody->set("input", pInput);
	if (dimensions > 0) pBody->set("dimensions", dimensions);

	Cancellation cancellation;
	ProviderCall call(_sessionFactory, joinURI(current.baseURI, "embeddings"), Poco::Net::HTTPRequest::HTTP_POST, current.timeout, current.headers);
	call.setHeader("Content-Type", "application/json");
	authorize(call, current.apiKey);
	call.send(serializeJSON(pBody), cancellation);
	std::istream& stream = call.receive();
	const int status = static_cast<int>(call.response().getStatus());
	if (status != Poco::Net::HTTPResponse::HTTP_OK)
	{
		throw Poco::Net::HTTPException(Poco::format("embeddings API error %d", status), excerpt(call.readError(stream)), status);
	}

	const std::string text = readBody(stream, current.maxResponseSize);
	if (call.brokeOff(text.size()))
	{
		throw Poco::IOException("The embeddings of the OpenAI API broke off", call.networkError());
	}
	// The vectors of many texts have more values than a message may have.
	constexpr std::size_t NO_LIMIT = 0;
	const Object::Ptr pRoot = parseObject(text, NO_LIMIT);
	const Array::Ptr pData = pRoot == nullptr ? Array::Ptr() : pRoot->getArray("data");
	if (pData == nullptr || pData->size() != texts.size())
	{
		throw Poco::DataFormatException(Poco::format("embeddings response has %z vectors for %z inputs", static_cast<std::size_t>(pData == nullptr ? 0 : pData->size()), texts.size()));
	}
	try
	{
		// The API is free to reorder entries; index restores input order.
		result.resize(texts.size());
		for (std::size_t i = 0; i < pData->size(); ++i)
		{
			const Object::Ptr pEntry = pData->getObject(static_cast<unsigned>(i));
			if (pEntry == nullptr) throw Poco::DataFormatException("embeddings response entry is not an object");
			const std::size_t index = pEntry->optValue<std::size_t>("index", i);
			if (index >= result.size()) throw Poco::DataFormatException("embeddings response index out of range");
			const Array::Ptr pVector = pEntry->getArray("embedding");
			if (pVector == nullptr || pVector->size() == 0) throw Poco::DataFormatException("embeddings response entry has no embedding");
			std::vector<float>& out = result[index];
			if (!out.empty()) throw Poco::DataFormatException(Poco::format("embeddings response repeats index %z", index));
			out.reserve(pVector->size());
			for (std::size_t j = 0; j < pVector->size(); ++j)
			{
				// Converts through Dynamic::Var, which refuses a value outside the float range.
				out.push_back(pVector->getElement<float>(static_cast<unsigned>(j)));
			}
		}
		for (const std::vector<float>& vector: result)
		{
			if (vector.size() != result[0].size()) throw Poco::DataFormatException("embeddings response has vectors of different lengths");
		}
	}
	catch (const Poco::DataFormatException&)
	{
		throw;
	}
	catch (const Poco::Exception& exc)
	{
		throw Poco::DataFormatException("malformed embeddings response: " + exc.displayText());
	}
	return result;
}


void OpenAIProvider::appendToolResult(Array& messages, const std::string& toolCallId, const Poco::AI::MCP::ToolResult& result) const
{
	Object::Ptr pMessage = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pMessage->set("role", "tool");
	pMessage->set("tool_call_id", toolCallId);
	pMessage->set("content", toolResultText(result));
	messages.add(pMessage);
}


Array::Ptr OpenAIProvider::toOpenAITools(const std::vector<Poco::AI::MCP::Tool>& tools)
{
	Array::Ptr pTools = new Array;
	for (const Poco::AI::MCP::Tool& tool: tools)
	{
		Object::Ptr pTool = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
		pTool->set("type", "function");
		pTool->set("function", toolDefinition(tool, "parameters", {"oneOf", "anyOf", "allOf", "enum", "const", "not"}));
		pTools->add(pTool);
	}
	return pTools;
}


} // namespace Poco::AI
