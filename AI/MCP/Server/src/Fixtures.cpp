//
// Fixtures.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Fixtures.h"
#include "Poco/AI/MCP/InputRequests.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/Message.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/String.h"
#include "Poco/Thread.h"
#include <map>
#include <sstream>
#include <string>
#include <vector>


namespace
{


// A PNG image of one red pixel and a WAV file without samples, in base64.
const std::string IMAGE_BASE64("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8DwHwAFBQIAX8jx0gAAAABJRU5ErkJggg==");
const std::string AUDIO_BASE64("UklGRiYAAABXQVZFZm10IBAAAAABAAEAQB8AAAB9AAACABAAZGF0YQIAAAA=");

constexpr int PROGRESS_STEP_MILLISECONDS = 50;


[[nodiscard]] Poco::JSON::Object::Ptr object(const std::string& json)
	/// Parses a JSON object, which is how the fixtures write their schemas.
{
	Poco::JSON::Parser parser;
	return parser.parse(json).extract<Poco::JSON::Object::Ptr>();
}


[[nodiscard]] std::string text(const Poco::JSON::Object::Ptr& pObject)
{
	std::ostringstream stream;
	pObject->stringify(stream);
	return stream.str();
}


[[nodiscard]] Poco::AI::MCP::ToolResult textResult(const std::string& resultText)
{
	Poco::AI::MCP::ToolResult result;
	result.addText(resultText);
	return result;
}


[[nodiscard]] Poco::JSON::Object::Ptr message(const Poco::JSON::Object::Ptr& pContent)
	/// A prompt message of the user with one content block.
{
	Poco::JSON::Object::Ptr pMessage = new Poco::JSON::Object;
	pMessage->set("role", "user");
	pMessage->set("content", pContent);
	return pMessage;
}


[[nodiscard]] Poco::JSON::Object::Ptr textContent(const std::string& contentText)
{
	Poco::JSON::Object::Ptr pContent = new Poco::JSON::Object;
	pContent->set("type", "text");
	pContent->set("text", contentText);
	return pContent;
}


[[nodiscard]] Poco::JSON::Object::Ptr formSchema(const std::string& field, const std::string& type)
	/// The schema of an elicitation form with one required field.
{
	return object("{\"type\": \"object\", \"properties\": {\"" + field + "\": {\"type\": \"" + type + "\"}}, \"required\": [\"" + field + "\"]}");
}


[[nodiscard]] Poco::JSON::Object::Ptr samplingParams(const std::string& prompt, int maxTokens)
	/// The params of a sampling request with one message of the user.
{
	Poco::JSON::Array::Ptr pMessages = new Poco::JSON::Array;
	pMessages->add(message(textContent(prompt)));
	Poco::JSON::Object::Ptr pParams = new Poco::JSON::Object;
	pParams->set("messages", pMessages);
	pParams->set("maxTokens", maxTokens);
	return pParams;
}


[[nodiscard]] bool accepted(const Poco::JSON::Object::Ptr& pResponse)
	/// Returns true if the user filled in and sent the form of an
	/// elicitation request.
{
	return pResponse != nullptr && pResponse->optValue<std::string>("action", "") == "accept" && pResponse->isObject("content");
}


[[nodiscard]] std::string formField(const Poco::JSON::Object::Ptr& pResponse, const std::string& field)
	/// The text the user gave for a field of an elicitation form; empty if
	/// the user gave none.
{
	if (!accepted(pResponse)) return std::string();
	const Poco::Dynamic::Var value = pResponse->getObject("content")->get(field);
	return value.isString() ? value.extract<std::string>() : std::string();
}


[[nodiscard]] std::string sampledText(const Poco::JSON::Object::Ptr& pResponse)
	/// The text of the completion a sampling request got; empty without one.
{
	if (pResponse == nullptr || !pResponse->isObject("content")) return std::string();
	const Poco::Dynamic::Var value = pResponse->getObject("content")->get("text");
	return value.isString() ? value.extract<std::string>() : std::string();
}


[[nodiscard]] std::size_t rootCount(const Poco::JSON::Object::Ptr& pResponse)
{
	return (pResponse != nullptr && pResponse->isArray("roots")) ? pResponse->getArray("roots")->size() : 0;
}


void registerTool(Poco::AI::MCP::Server& server, const std::string& name, const std::string& description, Poco::AI::MCP::Tool::ContextHandler handler)
	/// Registers a tool without arguments.
{
	Poco::AI::MCP::Tool tool;
	tool.name = name;
	tool.description = description;
	tool.inputSchema = object("{\"type\": \"object\", \"properties\": {}}");
	tool.handler = handler;
	server.registerTool(tool);
}


void registerContentTools(Poco::AI::MCP::Server& server)
	/// Tools that return each kind of content, an error, and progress.
{
	using Poco::AI::MCP::ToolResult;
	using Poco::AI::MCP::RequestContext;
	using Poco::AI::MCP::ResourceContents;
	using Poco::JSON::Object;

	registerTool(server, "test_simple_text", "Tests simple text content response",
		[](const Object::Ptr&, const RequestContext&)
		{
			return textResult("This is a simple text response for testing.");
		});

	registerTool(server, "test_image_content", "Tests image content response",
		[](const Object::Ptr&, const RequestContext&)
		{
			ToolResult result;
			result.addImage(IMAGE_BASE64, "image/png");
			return result;
		});

	registerTool(server, "test_audio_content", "Tests audio content response",
		[](const Object::Ptr&, const RequestContext&)
		{
			ToolResult result;
			result.addAudio(AUDIO_BASE64, "audio/wav");
			return result;
		});

	registerTool(server, "test_embedded_resource", "Tests embedded resource content response",
		[](const Object::Ptr&, const RequestContext&)
		{
			ResourceContents contents;
			contents.uri = "test://embedded-resource";
			contents.mimeType = "text/plain";
			contents.text = "This is an embedded resource content.";
			ToolResult result;
			result.addResource(contents);
			return result;
		});

	registerTool(server, "test_multiple_content_types", "Tests response with multiple content types (text, image, resource)",
		[](const Object::Ptr&, const RequestContext&)
		{
			ResourceContents contents;
			contents.uri = "test://mixed-content-resource";
			contents.mimeType = "application/json";
			contents.text = "{\"test\":\"data\",\"value\":123}";
			ToolResult result;
			result.addText("Multiple content types test:");
			result.addImage(IMAGE_BASE64, "image/png");
			result.addResource(contents);
			return result;
		});

	registerTool(server, "test_error_handling", "Tests error response handling",
		[](const Object::Ptr&, const RequestContext&)
		{
			// A tool that fails says so in its result, which the model reads.
			return ToolResult::error("This tool intentionally returns an error for testing");
		});

	registerTool(server, "test_tool_with_progress", "Tests tool that reports progress notifications",
		[](const Object::Ptr&, const RequestContext& context)
		{
			// The notifications reach a client that sent a progress token.
			context.progress(0, 100);
			Poco::Thread::sleep(PROGRESS_STEP_MILLISECONDS);
			context.progress(50, 100);
			Poco::Thread::sleep(PROGRESS_STEP_MILLISECONDS);
			context.progress(100, 100);
			return textResult("Tool with progress completed.");
		});

	registerTool(server, "test_streaming_elicitation", "Tests that a response stream carries no request of the server",
		[](const Object::Ptr&, const RequestContext& context)
		{
			context.progress(50, 100);
			return textResult("Streaming complete");
		});

	registerTool(server, "test_logging_tool", "Tests that no log message is sent that the client did not ask for",
		[](const Object::Ptr&, const RequestContext&)
		{
			// This server sends no log messages: the feature is deprecated.
			return textResult("Logging evaluated");
		});

	// The input schema goes to the client as it is, with every keyword of
	// JSON Schema 2020-12.
	Poco::AI::MCP::Tool schemaTool;
	schemaTool.name = "json_schema_2020_12_tool";
	schemaTool.description = "Tool with JSON Schema 2020-12 features for conformance testing";
	schemaTool.inputSchema = object(
		"{"
		"\"$schema\": \"https://json-schema.org/draft/2020-12/schema\","
		"\"type\": \"object\","
		"\"$defs\": {\"address\": {\"$anchor\": \"addressDef\", \"type\": \"object\","
			" \"properties\": {\"street\": {\"type\": \"string\"}, \"city\": {\"type\": \"string\"}}}},"
		"\"properties\": {"
			"\"name\": {\"type\": \"string\"},"
			"\"address\": {\"$ref\": \"#/$defs/address\"},"
			"\"contactMethod\": {\"type\": \"string\", \"enum\": [\"phone\", \"email\"]},"
			"\"phone\": {\"type\": \"string\"},"
			"\"email\": {\"type\": \"string\"}},"
		"\"allOf\": [{\"anyOf\": [{\"required\": [\"phone\"]}, {\"required\": [\"email\"]}]}],"
		"\"if\": {\"properties\": {\"contactMethod\": {\"const\": \"phone\"}}, \"required\": [\"contactMethod\"]},"
		"\"then\": {\"required\": [\"phone\"]},"
		"\"else\": {\"required\": [\"email\"]},"
		"\"additionalProperties\": false"
		"}");
	schemaTool.handler = [](const Object::Ptr& pArguments, const RequestContext&)
	{
		return textResult("JSON Schema 2020-12 tool called with: " + text(pArguments));
	};
	server.registerTool(schemaTool);

	// Over HTTP, the client repeats the region in the Mcp-Param-Region
	// header, where a gateway can route on it; the transport checks that
	// the header and the argument agree.
	Poco::AI::MCP::Tool headerTool;
	headerTool.name = "test_header_param";
	headerTool.description = "Tests a parameter that the client mirrors into an HTTP header";
	headerTool.inputSchema = object(
		"{\"type\": \"object\","
		" \"properties\": {\"region\": {\"type\": \"string\", \"description\": \"The region to work in\", \"x-mcp-header\": \"Region\"}},"
		" \"required\": [\"region\"]}");
	headerTool.handler = [](const Object::Ptr& pArguments, const RequestContext&)
	{
		return textResult("Region: " + pArguments->optValue<std::string>("region", ""));
	};
	server.registerTool(headerTool);
}


void registerInputTools(Poco::AI::MCP::Server& server, const Poco::AI::MCP::RequestStateSigner& signer)
	/// Tools that need input from the client: from its user (elicitation),
	/// its model (sampling) or about its workspace (roots). Such a tool
	/// throws an InputRequiredException with its requests; the client sends
	/// the call again with its answers, and the tool runs anew. What a tool
	/// keeps between the rounds goes into the request state, which the
	/// signer signs for the tool and the caller.
{
	using Poco::AI::MCP::ToolResult;
	using Poco::AI::MCP::RequestContext;
	using Poco::AI::MCP::InputRequests;
	using Poco::AI::MCP::InputRequiredException;
	using Poco::JSON::Object;

	registerTool(server, "test_missing_capability", "Tests a tool that needs the sampling capability of the client",
		[](const Object::Ptr&, const RequestContext& context)
		{
			context.requireCapability("sampling");
			return textResult("Success");
		});

	registerTool(server, "test_input_required_result_elicitation", "Asks the user for a name",
		[](const Object::Ptr&, const RequestContext& context)
		{
			const std::string name = formField(context.inputResponse("user_name"), "name");
			if (name.empty())
			{
				throw InputRequiredException(InputRequests().elicit("user_name", "What is your name?", formSchema("name", "string")));
			}
			return textResult("Hello, " + name + "!");
		});

	registerTool(server, "test_input_required_result_sampling", "Asks the model of the client a question",
		[](const Object::Ptr&, const RequestContext& context)
		{
			const Object::Ptr pSample = context.inputResponse("sample_request");
			if (pSample == nullptr)
			{
				throw InputRequiredException(InputRequests().sample("sample_request", samplingParams("What is the capital of France?", 100)));
			}
			const std::string answer = sampledText(pSample);
			return textResult("Sampling result: " + (answer.empty() ? std::string("no response") : answer));
		});

	registerTool(server, "test_input_required_result_list_roots", "Asks the client for its roots",
		[](const Object::Ptr&, const RequestContext& context)
		{
			const Object::Ptr pRoots = context.inputResponse("roots_request");
			if (pRoots == nullptr)
			{
				throw InputRequiredException(InputRequests().listRoots("roots_request"));
			}
			return textResult("Found " + std::to_string(rootCount(pRoots)) + " root(s)");
		});

	registerTool(server, "test_input_required_result_request_state", "Asks for a confirmation and keeps a request state",
		[&signer](const Object::Ptr&, const RequestContext& context)
		{
			static const std::string TOOL("test_input_required_result_request_state");
			const Object::Ptr pState = signer.verify(context.requestState, TOOL, context);
			const Object::Ptr pConfirm = context.inputResponse("confirm");
			if (pState == nullptr || !accepted(pConfirm))
			{
				throw InputRequiredException(
					InputRequests().elicit("confirm", "Please confirm", formSchema("ok", "boolean")),
					signer.sign(object("{\"kind\": \"request-state\"}"), TOOL, context));
			}
			return textResult("state-ok: requestState validated");
		});

	registerTool(server, "test_input_required_result_multiple_inputs", "Asks for a name, a greeting and the roots at once",
		[&signer](const Object::Ptr&, const RequestContext& context)
		{
			static const std::string TOOL("test_input_required_result_multiple_inputs");
			const Object::Ptr pState = signer.verify(context.requestState, TOOL, context);
			const std::string name = formField(context.inputResponse("user_name"), "name");
			const Object::Ptr pGreeting = context.inputResponse("greeting");
			const Object::Ptr pRoots = context.inputResponse("client_roots");
			if (pState == nullptr || name.empty() || pGreeting == nullptr || pRoots == nullptr)
			{
				InputRequests requests;
				requests.elicit("user_name", "What is your name?", formSchema("name", "string"));
				requests.sample("greeting", samplingParams("Generate a greeting", 50));
				requests.listRoots("client_roots");
				throw InputRequiredException(requests, signer.sign(object("{\"kind\": \"multiple-inputs\"}"), TOOL, context));
			}
			return textResult("Name: " + name + "; Greeting: " + sampledText(pGreeting) + "; Roots: " + std::to_string(rootCount(pRoots)));
		});

	registerTool(server, "test_input_required_result_multi_round", "Asks for a name, and then for a color",
		[&signer](const Object::Ptr&, const RequestContext& context)
		{
			static const std::string TOOL("test_input_required_result_multi_round");
			const Object::Ptr pState = signer.verify(context.requestState, TOOL, context);
			const int round = pState != nullptr ? pState->optValue<int>("round", 0) : 0;
			if (round == 2)
			{
				const std::string color = formField(context.inputResponse("step2"), "color");
				if (!color.empty())
				{
					return textResult("Multi-round complete for " + pState->optValue<std::string>("name", "friend") + " who likes " + color);
				}
			}
			const std::string name = round == 2 ? pState->optValue<std::string>("name", "") : formField(context.inputResponse("step1"), "name");
			if (round >= 1 && !name.empty())
			{
				// The name of the first round travels in the state.
				Object::Ptr pNext = new Object;
				pNext->set("round", 2);
				pNext->set("name", name);
				throw InputRequiredException(
					InputRequests().elicit("step2", "Step 2: What is your favorite color?", formSchema("color", "string")),
					signer.sign(pNext, TOOL, context));
			}
			throw InputRequiredException(
				InputRequests().elicit("step1", "Step 1: What is your name?", formSchema("name", "string")),
				signer.sign(object("{\"round\": 1}"), TOOL, context));
		});

	registerTool(server, "test_input_required_result_tampered_state", "Refuses a request state that was changed",
		[&signer](const Object::Ptr&, const RequestContext& context)
		{
			static const std::string TOOL("test_input_required_result_tampered_state");
			// The signer refuses a state it did not sign for this tool.
			const Object::Ptr pState = signer.verify(context.requestState, TOOL, context);
			if (pState == nullptr || !accepted(context.inputResponse("confirm")))
			{
				throw InputRequiredException(
					InputRequests().elicit("confirm", "Please confirm", formSchema("ok", "boolean")),
					signer.sign(object("{\"kind\": \"tamper-test\"}"), TOOL, context));
			}
			return textResult("integrity-ok: state verified");
		});

	registerTool(server, "test_input_required_result_capabilities", "Asks only for what the client declared a capability for",
		[&signer](const Object::Ptr&, const RequestContext& context)
		{
			static const std::string TOOL("test_input_required_result_capabilities");
			if (context.inputResponses != nullptr && context.inputResponses->size() > 0)
			{
				const std::vector<std::string> keys = context.inputResponses->getNames();
				return textResult("capabilities-ok: received " + Poco::cat(std::string(","), keys.begin(), keys.end()));
			}
			InputRequests requests;
			if (context.hasCapability("elicitation"))
			{
				requests.elicit("elicit_input", "Elicitation input", formSchema("value", "string"));
			}
			if (context.hasCapability("sampling"))
			{
				requests.sample("sample_input", samplingParams("Sample request", 50));
			}
			if (requests.empty())
			{
				return textResult("No supported capabilities declared");
			}
			throw InputRequiredException(requests, signer.sign(object("{\"kind\": \"capabilities-test\"}"), TOOL, context));
		});
}


void registerResources(Poco::AI::MCP::Server& server)
	/// A text resource, a binary resource and a resource template.
{
	using Poco::AI::MCP::Resource;
	using Poco::AI::MCP::ResourceContents;
	using Poco::AI::MCP::ResourceTemplate;
	using Poco::AI::MCP::RequestContext;

	Resource staticText;
	staticText.uri = "test://static-text";
	staticText.name = "static-text";
	staticText.title = "Static Text Resource";
	staticText.description = "A static text resource for testing";
	staticText.mimeType = "text/plain";
	server.registerResource(staticText, [](const std::string&, const RequestContext&)
	{
		ResourceContents contents;
		contents.text = "This is the content of the static text resource.";
		return contents;
	});

	Resource staticBinary;
	staticBinary.uri = "test://static-binary";
	staticBinary.name = "static-binary";
	staticBinary.title = "Static Binary Resource";
	staticBinary.description = "A static binary resource (image) for testing";
	staticBinary.mimeType = "image/png";
	server.registerResource(staticBinary, [](const std::string&, const RequestContext&)
	{
		ResourceContents contents;
		contents.blob = IMAGE_BASE64;
		return contents;
	});

	ResourceTemplate dataTemplate;
	dataTemplate.uriTemplate = "test://template/{id}/data";
	dataTemplate.name = "template";
	dataTemplate.title = "Resource Template";
	dataTemplate.description = "A resource template with parameter substitution";
	dataTemplate.mimeType = "application/json";
	server.registerResourceTemplate(dataTemplate, [](const std::string&, const std::map<std::string, std::string>& values, const RequestContext&)
	{
		const std::string& id = values.at("id");
		Poco::JSON::Object::Ptr pData = new Poco::JSON::Object(Poco::JSON_PRESERVE_KEY_ORDER);
		pData->set("id", id);
		pData->set("templateTest", true);
		pData->set("data", "Data for ID: " + id);
		ResourceContents contents;
		contents.text = text(pData);
		return contents;
	});
}


void registerPrompts(Poco::AI::MCP::Server& server)
	/// Prompts with and without arguments, with a resource and an image,
	/// one with a completer and one that asks the user for input.
{
	using Poco::AI::MCP::Prompt;
	using Poco::AI::MCP::PromptArgument;
	using Poco::AI::MCP::RequestContext;
	using Poco::AI::MCP::InputRequests;
	using Poco::AI::MCP::InputRequiredException;
	using Poco::JSON::Object;
	using Poco::JSON::Array;

	Prompt simple;
	simple.name = "test_simple_prompt";
	simple.title = "Simple Test Prompt";
	simple.description = "A simple prompt without arguments";
	server.registerPrompt(simple, [](const Object::Ptr&, const RequestContext&)
	{
		Array::Ptr pMessages = new Array;
		pMessages->add(message(textContent("This is a simple prompt for testing.")));
		return pMessages;
	});

	Prompt withArguments;
	withArguments.name = "test_prompt_with_arguments";
	withArguments.title = "Prompt With Arguments";
	withArguments.description = "A prompt with required arguments";
	PromptArgument arg1;
	arg1.name = "arg1";
	arg1.description = "First test argument";
	arg1.required = true;
	PromptArgument arg2;
	arg2.name = "arg2";
	arg2.description = "Second test argument";
	arg2.required = true;
	withArguments.arguments = {arg1, arg2};
	server.registerPrompt(withArguments, [](const Object::Ptr& pArguments, const RequestContext&)
	{
		Array::Ptr pMessages = new Array;
		pMessages->add(message(textContent("Prompt with arguments: arg1='" + pArguments->getValue<std::string>("arg1")
			+ "', arg2='" + pArguments->getValue<std::string>("arg2") + "'")));
		return pMessages;
	});
	server.registerPromptCompleter(withArguments.name, [](const std::string&, const std::string& value, const std::map<std::string, std::string>&, const RequestContext&)
	{
		// The suggestions that begin with what the user has typed.
		std::vector<std::string> values;
		for (const std::string candidate: {"test", "testing", "tested", "hello", "world"})
		{
			if (candidate.compare(0, value.size(), value) == 0) values.push_back(candidate);
		}
		return values;
	});

	Prompt withResource;
	withResource.name = "test_prompt_with_embedded_resource";
	withResource.title = "Prompt With Embedded Resource";
	withResource.description = "A prompt that includes an embedded resource";
	PromptArgument resourceURI;
	resourceURI.name = "resourceUri";
	resourceURI.description = "URI of the resource to embed";
	resourceURI.required = true;
	withResource.arguments = {resourceURI};
	server.registerPrompt(withResource, [](const Object::Ptr& pArguments, const RequestContext&)
	{
		Poco::AI::MCP::ResourceContents contents;
		contents.uri = pArguments->getValue<std::string>("resourceUri");
		contents.mimeType = "text/plain";
		contents.text = "Embedded resource content for testing.";
		Object::Ptr pResource = new Object;
		pResource->set("type", "resource");
		pResource->set("resource", contents.toObject());
		Array::Ptr pMessages = new Array;
		pMessages->add(message(pResource));
		pMessages->add(message(textContent("Please process the embedded resource above.")));
		return pMessages;
	});

	Prompt withImage;
	withImage.name = "test_prompt_with_image";
	withImage.title = "Prompt With Image";
	withImage.description = "A prompt that includes image content";
	server.registerPrompt(withImage, [](const Object::Ptr&, const RequestContext&)
	{
		Object::Ptr pImage = new Object;
		pImage->set("type", "image");
		pImage->set("data", IMAGE_BASE64);
		pImage->set("mimeType", "image/png");
		Array::Ptr pMessages = new Array;
		pMessages->add(message(pImage));
		pMessages->add(message(textContent("Please analyze the image above.")));
		return pMessages;
	});

	Prompt withInput;
	withInput.name = "test_input_required_result_prompt";
	withInput.description = "A prompt that asks the user for its context";
	server.registerPrompt(withInput, [](const Object::Ptr&, const RequestContext& context)
	{
		const std::string promptContext = formField(context.inputResponse("user_context"), "context");
		if (promptContext.empty())
		{
			throw InputRequiredException(InputRequests().elicit("user_context", "What context should the prompt use?", formSchema("context", "string")));
		}
		Array::Ptr pMessages = new Array;
		pMessages->add(message(textContent("Prompt with context: " + promptContext)));
		return pMessages;
	});
}


void registerChangeTools(Poco::AI::MCP::Server& server)
	/// Tools that change what the server offers, which the subscriptions of
	/// its clients are told of, and a resource whose updates a client can
	/// subscribe to.
{
	using Poco::AI::MCP::RequestContext;
	using Poco::AI::MCP::ResourceContents;
	using Poco::JSON::Object;
	using Poco::JSON::Array;

	registerTool(server, "test_trigger_tool_change", "Registers a tool, which changes the list of tools",
		[&server](const Object::Ptr&, const RequestContext&)
		{
			registerTool(server, "test_dynamic_tool", "A tool registered while the server runs",
				[](const Object::Ptr&, const RequestContext&)
				{
					return textResult("Dynamic tool called");
				});
			return textResult("Mutation triggered");
		});

	registerTool(server, "test_trigger_prompt_change", "Registers a prompt, which changes the list of prompts",
		[&server](const Object::Ptr&, const RequestContext&)
		{
			Poco::AI::MCP::Prompt dynamic;
			dynamic.name = "test_dynamic_prompt";
			dynamic.description = "A prompt registered while the server runs";
			server.registerPrompt(dynamic, [](const Object::Ptr&, const RequestContext&)
			{
				Array::Ptr pMessages = new Array;
				pMessages->add(message(textContent("This is a prompt registered while the server runs.")));
				return pMessages;
			});
			return textResult("Mutation triggered");
		});

	Poco::AI::MCP::Resource watched;
	watched.uri = "test://watched-resource";
	watched.name = "watched-resource";
	watched.title = "Watched Resource";
	watched.description = "A resource whose updates a client can subscribe to";
	watched.mimeType = "text/plain";
	server.registerResource(watched, [](const std::string&, const RequestContext&)
	{
		ResourceContents contents;
		contents.text = "Watched resource content";
		return contents;
	});

	registerTool(server, "test_trigger_resource_update", "Tells the subscribers of the watched resource that it has changed",
		[&server](const Object::Ptr&, const RequestContext&)
		{
			server.notifyResourceUpdated("test://watched-resource");
			return textResult("Update triggered");
		});
}


} // anonymous namespace


namespace ConformanceFixtures {


void registerAll(Poco::AI::MCP::Server& server, const Poco::AI::MCP::RequestStateSigner& signer)
{
	registerContentTools(server);
	registerInputTools(server, signer);
	registerResources(server);
	registerPrompts(server);
	registerChangeTools(server);
}


} // namespace ConformanceFixtures
