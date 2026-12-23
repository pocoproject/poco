//
// OpenAIResponsesProvider.cpp
//
// Library: AI
// Package: Providers
// Module:  OpenAIResponsesProvider
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/OpenAIResponsesProvider.h"
#include "Poco/AI/OpenAIProvider.h"
#include "Poco/AI/ToolRegistry.h"
#include "Poco/AI/MCP/HTTP/EventStreamReader.h"
#include "ProviderCall.h"
#include "ToolInput.h"
#include "Poco/Format.h"
#include "Poco/Exception.h"
#include <map>
#include <utility>


using Poco::JSON::Object;
using Poco::JSON::Array;


namespace Poco::AI {


namespace
{
	using StopReason = ChatResult::StopReason;
	using FailureCode = ContentEvent::FailureCode;

	using Items = std::map<int, Object::Ptr>;
		/// The output items of a response by their index.


	[[nodiscard]] StopReason stopReasonOf(const std::string& reason)
		/// Why a response is incomplete.
	{
		if (reason == "max_output_tokens") return StopReason::MAX_TOKENS;
		if (reason == "content_filter") return StopReason::CONTENT_FILTER;
		return StopReason::UNKNOWN;
	}


	[[nodiscard]] FailureCode streamFailureOf(const Object::Ptr& pError)
		/// The kind of failure an error in the stream reports. OpenAI may
		/// answer with a 200 before it looks at the request, and then says in
		/// the stream what an HTTP status says otherwise.
	{
		const std::string type = stringOf(pError, "type");
		const std::string code = stringOf(pError, "code");
		if (isQuotaError(pError)) return FailureCode::QUOTA_EXCEEDED;
		if (type == "rate_limit_error" || code == "rate_limit_exceeded" || code == "slow_down") return FailureCode::RATE_LIMITED;
		if (type == "service_unavailable_error" || code == "server_is_overloaded") return FailureCode::OVERLOADED;
		if (type == "invalid_request_error" || code == "invalid_prompt" || code == "context_length_exceeded") return FailureCode::REQUEST_REJECTED;
		return FailureCode::STREAM_ERROR;
	}


	[[nodiscard]] bool isFailure(const Object::Ptr& pEvent)
		/// Returns true for an event that ends the response with an error.
		/// Some servers end every response with response.completed, and only
		/// its status says more; others send an error without a type, as in
		/// Chat Completions.
	{
		const std::string type = stringOf(pEvent, "type");
		if (type.empty()) return !memberOf(pEvent, "error").isEmpty();
		if (type == "response.completed") return stringOf(pEvent->getObject("response"), "status") == "failed";
		return type == "response.failed" || type == "error";
	}


	[[nodiscard]] Object::Ptr errorOf(const Object::Ptr& pEvent)
		/// The error in an event: a member of the response that failed, or of
		/// an error event, which may also be the error itself.
	{
		const Object::Ptr pResponse = pEvent->getObject("response");
		const Object::Ptr pError = pResponse.isNull() ? pEvent->getObject("error") : pResponse->getObject("error");
		return pError.isNull() ? pEvent : pError;
	}


	[[nodiscard]] bool readCall(const Object::Ptr& pItem, ToolCall& toolCall)
		/// Reads a function_call item. Returns false for one that was cut
		/// off, or whose arguments are not a JSON object.
	{
		toolCall.id = stringOf(pItem, "call_id");
		toolCall.name = stringOf(pItem, "name");
		const Poco::Dynamic::Var arguments = memberOf(pItem, "arguments");
		const std::string text = arguments.isEmpty() || arguments.isString() ? stringOf(pItem, "arguments") : serializeJSON(arguments);
		return stringOf(pItem, "status") != "incomplete" && parseToolInput(text, toolCall.input);
	}


	void addTurn(const Items& items, const LLMProvider::ContentEventCallback& onEvent, ChatResult& result)
		/// Reports the tool calls among the items, and makes the turn: the
		/// items as they came, but for a tool call that cannot run and so
		/// never gets the result the API wants with it.
	{
		Array::Ptr pOutput = new Array;
		for (const auto& [index, pItem]: items)
		{
			if (stringOf(pItem, "type") == "function_call")
			{
				// The answer is incomplete for a reason unknown here, and the
				// agent loop would run the call.
				if (result.stopReason == StopReason::UNKNOWN) continue;
				if (result.stopReason == StopReason::END_TURN) result.stopReason = StopReason::TOOL_USE;
				ToolCall toolCall;
				if (!readCall(pItem, toolCall))
				{
					// The tool does not run on arguments the model did not give.
					reportFailure(onEvent, FailureCode::MALFORMED_TOOL_INPUT, "OpenAI tool call '" + toolCall.name + "' has malformed arguments");
					continue;
				}
				result.toolCalls.push_back(toolCall);
				if (onEvent)
				{
					ContentEvent toolEvent;
					toolEvent.type = ContentEvent::Type::TOOL_USE;
					toolEvent.toolCall = toolCall;
					onEvent(toolEvent);
				}
			}
			pOutput->add(pItem);
		}
		if (pOutput->size() == 0) return;
		result.assistantMessage = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
		result.assistantMessage->set("object", "response");
		result.assistantMessage->set("output", pOutput);
	}


	[[nodiscard]] Array::Ptr imageParts(const Poco::AI::MCP::ToolResult& result)
		/// The images of a result that have data, as the API takes them.
	{
		Array::Ptr pParts = new Array;
		const Array::Ptr pBlocks = result.content();
		for (std::size_t i = 0; !pBlocks.isNull() && i < pBlocks->size(); ++i)
		{
			const Object::Ptr pBlock = pBlocks->getObject(static_cast<unsigned>(i));
			const std::string image = stringOf(pBlock, "data");
			if (stringOf(pBlock, "type") != "image" || image.empty()) continue;
			Object::Ptr pPart = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
			pPart->set("type", "input_image");
			pPart->set("image_url", "data:" + stringOf(pBlock, "mimeType") + ";base64," + image);
			pParts->add(pPart);
		}
		return pParts;
	}
}


OpenAIResponsesProvider::OpenAIResponsesProvider(const Params& params, SessionFactory sessionFactory):
	_params(params),
	_sessionFactory(std::move(sessionFactory))
{
	refuseRequestMembers(_params.requestMembers, {"model", "input", "max_output_tokens", "stream", "tools", "tool_choice", "previous_response_id", "conversation"});
}


OpenAIResponsesProvider::~OpenAIResponsesProvider() = default;


OpenAIResponsesProvider::Params OpenAIResponsesProvider::params() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _params;
}


void OpenAIResponsesProvider::setModel(const std::string& model)
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	_params.model = model;
}


std::string OpenAIResponsesProvider::getModel() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	return _params.model;
}


std::vector<std::string> OpenAIResponsesProvider::listModels(Cancellation& cancellation)
{
	const Params current = params();
	OpenAIProvider::Params listing;
	listing.baseURI = current.baseURI;
	listing.apiKey = current.apiKey;
	listing.timeout = current.timeout;
	listing.maxResponseSize = current.maxResponseSize;
	listing.headers = current.headers;
	return OpenAIProvider(listing, _sessionFactory).listModels(cancellation);
}


Object::Ptr OpenAIResponsesProvider::requestBody(const ChatRequest& request, const Params& current) const
{
	// The system prompt is the first message: the member "instructions" would
	// come after the input for OpenAI's latest models, and never from the
	// prompt cache.
	Array::Ptr pInput = new Array;
	if (!request.systemPrompt.empty())
	{
		Object::Ptr pSystem = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
		pSystem->set("role", "system");
		pSystem->set("content", request.systemPrompt);
		pInput->add(pSystem);
	}
	for (std::size_t i = 0; i < request.messages.size(); ++i)
	{
		const Object::Ptr pMessage = request.messages.getObject(static_cast<unsigned>(i));
		const Array::Ptr pOutput = stringOf(pMessage, "object") == "response" ? pMessage->getArray("output") : Array::Ptr();
		if (pOutput.isNull())
		{
			pInput->add(request.messages.get(static_cast<unsigned>(i)));
			continue;
		}
		// A turn: the API takes its items, not the object around them.
		for (const Poco::Dynamic::Var& item: *pOutput) pInput->add(item);
	}

	Object::Ptr pBody = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pBody->set("model", current.model);
	if (current.maxTokens > 0) pBody->set("max_output_tokens", current.maxTokens);
	pBody->set("input", pInput);
	pBody->set("store", false);
	pBody->set("stream", true);
	if (!request.tools.empty())
	{
		Array::Ptr pTools = new Array;
		for (const Poco::AI::MCP::Tool& tool: request.tools)
		{
			Object::Ptr pTool = toolDefinition(tool, "parameters", {"oneOf", "anyOf", "allOf", "enum", "const", "not"});
			pTool->set("type", "function");
			// Without it OpenAI makes the schema a strict one where it can,
			// with every property required.
			pTool->set("strict", false);
			pTools->add(pTool);
		}
		pBody->set("tools", pTools);
		if (request.toolChoice == ChatRequest::ToolChoice::NONE) pBody->set("tool_choice", "none");
	}
	mergeMembers(*pBody, current.requestMembers);
	return pBody;
}


ChatResult OpenAIResponsesProvider::chat(const ChatRequest& request, const ContentEventCallback& onEvent, Cancellation& cancellation)
{
	if (cancellation.cancelled()) return cancelled();
	const Params current = params();
	const std::string body = serializeJSON(requestBody(request, current));

	ProviderCall call(_sessionFactory, joinURI(current.baseURI, "responses"), Poco::Net::HTTPRequest::HTTP_POST, current.timeout, current.headers);
	call.request().setContentType("application/json");
	call.request().set("Accept", "text/event-stream");
	if (!current.apiKey.empty()) call.request().set("Authorization", "Bearer " + current.apiKey);
	ChatResult result;
	int message = 0;
	const auto addText = [&onEvent, &result, &message](std::string text, int index)
	{
		if (text.empty()) return;
		if (!result.text.empty() && index != message) text.insert(0, "\n\n");
		message = index;
		result.text += text;
		if (onEvent)
		{
			ContentEvent textEvent;
			textEvent.text = text;
			onEvent(textEvent);
		}
	};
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

		// The Responses API streams typed events. Text arrives in
		// output_text.delta events and is reported at once; every output item
		// (a message, a tool call, reasoning) arrives complete in an
		// output_item.done event. The last event has the whole response, and
		// says whether it is complete.
		Items items;
		std::string endStatus;
		Object::Ptr pResponse;
		Poco::AI::MCP::HTTP::EventStreamReader reader(stream, current.maxResponseSize);
		Poco::AI::MCP::HTTP::EventStreamReader::Event event;
		while (pResponse.isNull() && reader.next(event))
		{
			if (cancellation.cancelled()) return cancelled();
			const Object::Ptr pEvent = parseOrderedObject(event.data);
			const std::string type = stringOf(pEvent, "type");
			const int index = memberOf(pEvent, "output_index").isInteger() ? pEvent->getValue<int>("output_index") : static_cast<int>(items.size());
			if (type == "response.output_text.delta")
			{
				addText(stringOf(pEvent, "delta"), index);
			}
			else if (type == "response.output_item.done")
			{
				const Object::Ptr pItem = pEvent->getObject("item");
				if (!pItem.isNull()) items[index] = pItem;
			}
			else if (isFailure(pEvent))
			{
				const Object::Ptr pError = errorOf(pEvent);
				const std::string text = stringOf(pError, "message");
				reportFailure(onEvent, streamFailureOf(pError), "OpenAI stream error: " + (text.empty() ? excerpt(serializeJSON(pError)) : text), &call.response());
				return failed();
			}
			else if (type == "response.completed" || type == "response.incomplete")
			{
				pResponse = pEvent->getObject("response");
				endStatus = type == "response.incomplete" ? std::string("incomplete") : stringOf(pResponse, "status");
			}
		}
		if (cancellation.cancelled()) return cancelled();
		if (pResponse.isNull())
		{
			// Without its end the response is incomplete: no tool call of it runs.
			const std::string reason = call.networkError();
			reportFailure(onEvent, FailureCode::STREAM_INTERRUPTED, "OpenAI response stream ended before its end" + (reason.empty() ? std::string() : ": " + reason));
			return failed();
		}

		const Object::Ptr pUsage = pResponse->getObject("usage");
		result.usage.inputTokens = countOf(pUsage, "input_tokens");
		result.usage.outputTokens = countOf(pUsage, "output_tokens");
		if (!pUsage.isNull()) result.usage.cachedInputTokens = countOf(pUsage->getObject("input_tokens_details"), "cached_tokens");
		result.stopReason = StopReason::END_TURN;
		result.stopDetail = "completed";
		if (endStatus == "incomplete" || endStatus == "cancelled")
		{
			// vLLM sends response.completed also for an answer it has aborted.
			const std::string reason = stringOf(pResponse->getObject("incomplete_details"), "reason");
			result.stopReason = stopReasonOf(reason);
			result.stopDetail = reason.empty() ? endStatus : reason;
		}
		else if (current.maxTokens > 0 && result.usage.outputTokens == static_cast<Poco::UInt64>(current.maxTokens))
		{
			// ollama calls an answer complete that the limit cut off.
			result.stopReason = StopReason::MAX_TOKENS;
			result.stopDetail = "max_output_tokens";
		}

		// A server that streams no items, or not all, sends them with the
		// last event.
		const Array::Ptr pOutput = pResponse->getArray("output");
		if (!pOutput.isNull() && pOutput->size() > items.size())
		{
			items.clear();
			for (std::size_t i = 0; i < pOutput->size(); ++i)
			{
				const Object::Ptr pItem = pOutput->getObject(static_cast<unsigned>(i));
				if (!pItem.isNull()) items[static_cast<int>(i)] = pItem;
			}
		}
		const bool hasStreamed = !result.text.empty();
		for (const auto& [index, pItem]: items)
		{
			const Array::Ptr pContent = pItem->getArray("content");
			for (std::size_t i = 0; !pContent.isNull() && i < pContent->size(); ++i)
			{
				const Object::Ptr pPart = pContent->getObject(static_cast<unsigned>(i));
				const std::string type = stringOf(pPart, "type");
				if (type == "output_text" && !hasStreamed) addText(stringOf(pPart, "text"), index);
				if (type != "refusal") continue;
				result.stopReason = StopReason::REFUSAL;
				result.explanation += stringOf(pPart, "refusal");
			}
		}
		// A refused answer is not kept: no turn to append, no tool to run.
		if (result.stopReason != StopReason::REFUSAL) addTurn(items, onEvent, result);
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


void OpenAIResponsesProvider::appendToolResult(Array& messages, const std::string& toolCallId, const Poco::AI::MCP::ToolResult& result)
{
	Object::Ptr pItem = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
	pItem->set("type", "function_call_output");
	pItem->set("call_id", toolCallId);
	const std::string text = toolResultText(result);
	const Array::Ptr pImages = imageParts(result);
	if (pImages->size() == 0)
	{
		pItem->set("output", text);
	}
	else
	{
		Object::Ptr pText = new Object(Poco::JSON_PRESERVE_KEY_ORDER);
		pText->set("type", "input_text");
		pText->set("text", text);
		Array::Ptr pOutput = new Array;
		pOutput->add(pText);
		for (const Poco::Dynamic::Var& image: *pImages) pOutput->add(image);
		pItem->set("output", pOutput);
	}
	messages.add(pItem);
}


} // namespace Poco::AI
