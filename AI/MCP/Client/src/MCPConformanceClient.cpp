//
// MCPConformanceClient.cpp
//
// An MCP client for the MCP conformance test suite
// (https://github.com/modelcontextprotocol/conformance). The suite starts a
// server of its own for each of its client scenarios and runs this program
// against it, with the URL of the server as the last argument and the name
// of the scenario in the environment variable MCP_CONFORMANCE_SCENARIO; the
// program then does with the library's HTTP client what the scenario asks
// of a client. It also runs by hand against any MCP server, one with an
// https URL included where POCO is built with NetSSL.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/HTTP/HTTPClient.h"
#include "Poco/AI/MCP/HTTP/OAuthClient.h"
#include "Poco/AI/MCP/HTTP/SessionFactory.h"
#include "Poco/AI/MCP/Client.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
#include "Poco/Net/HTTPSSessionInstantiator.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/NetSSL.h"
#endif
#include "Poco/Util/Application.h"
#include "Poco/Util/Option.h"
#include "Poco/Util/OptionSet.h"
#include "Poco/Util/OptionCallback.h"
#include "Poco/Util/HelpFormatter.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Environment.h"
#include "Poco/Exception.h"
#include "Poco/URI.h"
#include <iostream>
#include <memory>
#include <string>
#include <vector>


using Poco::Util::Application;
using Poco::Util::Option;
using Poco::Util::OptionSet;
using Poco::Util::HelpFormatter;
using Poco::AI::MCP::HTTP::HTTPClient;
using Poco::AI::MCP::HTTP::OAuthClient;
using Poco::AI::MCP::Tool;
using Poco::JSON::Object;
using Poco::JSON::Array;


namespace
{
	const std::string SCENARIO_VARIABLE("MCP_CONFORMANCE_SCENARIO");
	const std::string CONTEXT_VARIABLE("MCP_CONFORMANCE_CONTEXT");
	const std::string AUTHORIZATION_SCENARIOS("auth/");
	const std::string REDIRECT_URI("http://localhost:3000/callback");
	const std::string CLIENT_METADATA_URL("https://conformance-test.local/client-metadata.json");

#if defined(POCO_MCP_CONFORMANCE_NETSSL)
	// The verification depth that a Context has by default.
	constexpr int VERIFICATION_DEPTH = 9;
#endif


	[[nodiscard]] Object::Ptr parse(const std::string& json)
	{
		Poco::JSON::Parser parser;
		return parser.parse(json).extract<Object::Ptr>();
	}


	void identify(HTTPClient& client)
	{
		Poco::AI::MCP::Implementation info;
		info.name = "poco-mcp-conformance-client";
		info.version = "1.0.0";
		client.setClientInfo(info);
	}


	[[nodiscard]] std::string authorizeWithoutUser(const std::string& authorizationURL)
		/// Stands in for the user and the browser: the authorization servers
		/// of the suite ask nobody and answer the authorization request with
		/// the redirect at once, whose target is what a browser would bring
		/// back to the client.
	{
		const Poco::URI uri(authorizationURL);
		const std::unique_ptr<Poco::Net::HTTPClientSession> pSession = Poco::AI::MCP::HTTP::createClientSession(uri);
		Poco::Net::HTTPRequest request(Poco::Net::HTTPRequest::HTTP_GET, uri.getPathAndQuery(), Poco::Net::HTTPMessage::HTTP_1_1);
		request.setHost(uri.getHost(), uri.getPort());
		pSession->sendRequest(request);
		Poco::Net::HTTPResponse response;
		pSession->receiveResponse(response);
		if (!response.has("Location"))
		{
			throw Poco::NotFoundException("The authorization server did not redirect", authorizationURL);
		}
		return response.get("Location");
	}


	[[nodiscard]] std::shared_ptr<OAuthClient> authorization(const Poco::URI& endpoint, const std::string& scenario)
		/// The OAuth client of the authorization scenarios.
	{
		OAuthClient::Params params;
		params.clientName = "poco-mcp-conformance-client";
		params.redirectURI = REDIRECT_URI;
		params.clientMetadataURL = CLIENT_METADATA_URL;
		if (scenario == "auth/pre-registration")
		{
			// The suite names the client it registered beforehand.
			const Object::Ptr pContext = parse(Poco::Environment::get(CONTEXT_VARIABLE));
			OAuthClient::Registration registration;
			registration.issuer = pContext->optValue<std::string>("issuer", "");
			registration.clientId = pContext->optValue<std::string>("client_id", "");
			registration.clientSecret = pContext->optValue<std::string>("client_secret", "");
			params.registrations.push_back(registration);
		}
		return std::make_shared<OAuthClient>(endpoint, params, authorizeWithoutUser);
	}


	void callFirstTool(HTTPClient& client)
		/// Lists the tools and calls the first one.
	{
		const std::vector<Tool> tools = client.listTools();
		if (tools.empty()) return;
		static_cast<void>(client.callTool(tools.front().name, parse("{\"a\": 2, \"b\": 3}")));
	}


	void callEveryTool(HTTPClient& client)
		/// Lists the tools and calls each of them. The client leaves a tool
		/// whose definition it must not use out of its list.
	{
		for (const Tool& tool: client.listTools())
		{
			static_cast<void>(client.callTool(tool.name, new Object));
		}
	}


	void callToolsOfContext(HTTPClient& client)
		/// Lists the tools and makes the calls the suite names in the
		/// context of the scenario.
	{
		static_cast<void>(client.listTools());
		const Object::Ptr pContext = parse(Poco::Environment::get(CONTEXT_VARIABLE));
		const Array::Ptr pCalls = pContext->getArray("toolCalls");
		for (std::size_t i = 0; pCalls != nullptr && i < pCalls->size(); ++i)
		{
			const Object::Ptr pCall = pCalls->getObject(static_cast<unsigned>(i));
			static_cast<void>(client.callTool(pCall->getValue<std::string>("name"), pCall->getObject("arguments")));
		}
	}


	void echoToolSchema(HTTPClient& client)
		/// Sends the input schema of a tool back as the client read it, for
		/// the suite to see that nothing of it was lost.
	{
		for (const Tool& tool: client.listTools())
		{
			if (tool.name != "json_schema_2020_12_tool") continue;
			Object::Ptr pArguments = new Object;
			pArguments->set("schema", tool.inputSchema);
			static_cast<void>(client.callTool("json_schema_echo", pArguments));
			return;
		}
		throw Poco::NotFoundException("The server does not list the tool json_schema_2020_12_tool");
	}


	void useEveryFeature(HTTPClient& client)
		/// Sends a request of every kind the server offers something for.
	{
		callFirstTool(client);
		const std::vector<Poco::AI::MCP::Resource> resources = client.listResources();
		if (!resources.empty()) static_cast<void>(client.readResource(resources.front().uri));
		const std::vector<Poco::AI::MCP::Prompt> prompts = client.listPrompts();
		if (!prompts.empty()) static_cast<void>(client.getPrompt(prompts.front().name));
	}


	void answerInputRequests(HTTPClient& client, const Poco::URI& endpoint)
		/// Calls tools that ask the user for a confirmation, which the
		/// client gives, and calls another tool while one of them waits for
		/// its answer.
	{
		bool other = false;
		client.setInputHandler("elicitation", nullptr, [&other, &endpoint](const std::string&, const Object::Ptr&)
		{
			if (!other)
			{
				// A call of its own, which has nothing of the one that waits.
				other = true;
				HTTPClient second(endpoint);
				identify(second);
				static_cast<void>(second.callTool("test_mrtr_unrelated"));
			}
			return parse("{\"action\": \"accept\", \"content\": {\"confirmed\": true}}");
		});
		static_cast<void>(client.listTools());
		static_cast<void>(client.callTool("test_mrtr_echo_state"));
		static_cast<void>(client.callTool("test_mrtr_no_state"));
		static_cast<void>(client.callTool("test_mrtr_no_result_type"));
	}


	void runScenario(const Poco::URI& endpoint, const std::string& scenario)
		/// Does what the scenario asks of a client.
	{
		HTTPClient client(endpoint);
		identify(client);
		if (scenario.starts_with(AUTHORIZATION_SCENARIOS))
		{
			client.setOAuthClient(authorization(endpoint, scenario));
		}
		if (scenario == "sep-2322-client-request-state") answerInputRequests(client, endpoint);
		else if (scenario == "http-custom-headers") callToolsOfContext(client);
		else if (scenario == "http-invalid-tool-headers") callEveryTool(client);
		else if (scenario == "http-standard-headers") useEveryFeature(client);
		else if (scenario == "json-schema-2020-12-preservation") echoToolSchema(client);
		else if (scenario == "request-metadata")
		{
			static_cast<void>(client.discover());
			static_cast<void>(client.listTools());
		}
		else callFirstTool(client);
	}
}


class MCPConformanceClient: public Application
	/// An MCP client that does what a client scenario of the MCP conformance
	/// test suite asks of a client, against the server whose URL it is given.
{
public:
	MCPConformanceClient() = default;
	~MCPConformanceClient() override = default;

protected:
	void initialize(Application& self) override;
	void uninitialize() override;
	void defineOptions(OptionSet& options) override;
	void handleHelp(const std::string&, const std::string&);
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
	void handleCAFile(const std::string&, const std::string& value);
#endif
	int main(const std::vector<std::string>& args) override;

private:
	std::string _caFile;
	bool _registered = false;
	bool _helpRequested = false;
};


void MCPConformanceClient::initialize(Application& self)
{
	// The program reads no configuration file.
	Application::initialize(self);
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
	Poco::Net::initializeSSL();
#endif
}


void MCPConformanceClient::uninitialize()
{
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
	if (_registered)
	{
		Poco::Net::HTTPSSessionInstantiator::unregisterInstantiator();
	}
	Poco::Net::uninitializeSSL();
#endif
	Application::uninitialize();
}


void MCPConformanceClient::defineOptions(OptionSet& options)
{
	using Callback = Poco::Util::OptionCallback<MCPConformanceClient>;

	Application::defineOptions(options);

	options.addOption(Option("help", "h", "Display help and exit.")
		.required(false).repeatable(false)
		.callback(Callback(this, &MCPConformanceClient::handleHelp)));
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
	options.addOption(Option("ca-file", "", "The certificates the client trusts the server of an https URL with, in PEM format, besides those the system trusts.")
		.required(false).repeatable(false).argument("file")
		.callback(Callback(this, &MCPConformanceClient::handleCAFile)));
#endif
}


void MCPConformanceClient::handleHelp(const std::string&, const std::string&)
{
	_helpRequested = true;
	HelpFormatter formatter(options());
	formatter.setCommand(commandName());
	formatter.setUsage("[options] <server-url>");
	formatter.setHeader("An MCP client for the client scenarios of the MCP conformance test suite.");
	formatter.format(std::cout);
	std::cout << "\n"
		"The suite runs the program, with the scenario in " << SCENARIO_VARIABLE << ".\n"
		"See the README next to this program for how to run the suite with it.\n";
	stopOptionsProcessing();
}


#if defined(POCO_MCP_CONFORMANCE_NETSSL)
void MCPConformanceClient::handleCAFile(const std::string&, const std::string& value)
{
	_caFile = value;
}
#endif


int MCPConformanceClient::main(const std::vector<std::string>& args)
{
	if (_helpRequested)
	{
		return Application::EXIT_OK;
	}
	if (args.size() != 1)
	{
		std::cerr << "Usage: " << commandName() << " [options] <server-url>" << std::endl;
		return Application::EXIT_USAGE;
	}
	const std::string scenario = Poco::Environment::get(SCENARIO_VARIABLE, "");
	try
	{
#if defined(POCO_MCP_CONFORMANCE_NETSSL)
		// The library takes https sessions from the session factory of Net; register NetSSL's.
		// The certificate name is checked for every host.
		Poco::Net::Context::Ptr pContext = new Poco::Net::Context(Poco::Net::Context::TLS_CLIENT_USE, _caFile, Poco::Net::Context::VERIFY_STRICT, VERIFICATION_DEPTH, true);
		pContext->requireMinimumProtocol(Poco::Net::Context::PROTO_TLSV1_2);
		Poco::Net::HTTPSSessionInstantiator::registerInstantiator(pContext);
		_registered = true;
#endif
		runScenario(Poco::URI(args.front()), scenario);
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << (scenario.empty() ? commandName() : scenario) << ": " << exc.displayText() << std::endl;
		return Application::EXIT_SOFTWARE;
	}
	return Application::EXIT_OK;
}


POCO_APP_MAIN(MCPConformanceClient)
