//
// ServerFuzz.cpp
//
// Feeds arbitrary bytes to the stream ingress of an MCP server with tools,
// a resource, a resource template, a prompt and completers. A request the
// server answers with an internal error is a finding.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/Server.h"
#include "Poco/AI/MCP/Implementation.h"
#include "Poco/AI/MCP/InputRequests.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/Resource.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/JSON/Array.h"
#include "Poco/JSON/Object.h"
#include "Poco/Channel.h"
#include "Poco/Logger.h"
#include "Poco/Message.h"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>


using namespace Poco::AI::MCP;


namespace
{
	class AbortingChannel: public Poco::Channel
		/// Takes the message the server logs when it answers a request with
		/// an internal error, because its own code or a resource reader or
		/// prompt renderer threw: writes the message to std::cerr and aborts,
		/// so that the fuzzer reports it.
	{
	public:
		void log(const Poco::Message& msg) override
		{
			std::cerr << msg.getText() << '\n';
			std::abort();
		}
	};


	Server& server()
	{
		static Server instance;
		static const bool ready = []()
		{
			const std::string loggerName("MCP.ServerFuzz");
			instance.setLoggerName(loggerName);
			Poco::Logger& logger = Poco::Logger::get(loggerName);
			logger.setChannel(Poco::Channel::Ptr(new AbortingChannel));
			logger.setLevel(Poco::Message::PRIO_ERROR);

			Implementation info;
			info.name = "fuzz";
			info.version = "1";
			instance.setServerInfo(info);
			instance.registerTool("echo", "Echoes its message.", nullptr, [](const Poco::JSON::Object::Ptr& pArgs)
			{
				ToolResult result;
				result.addText(pArgs->optValue<std::string>("message", ""));
				return result;
			});
			Resource resource;
			resource.uri = "fuzz://resource";
			resource.name = "resource";
			instance.registerResource(resource, [](const std::string& uri, const RequestContext&)
			{
				ResourceContents contents;
				contents.uri = uri;
				contents.text = "text";
				return contents;
			});
			Prompt prompt;
			prompt.name = "prompt";
			PromptArgument argument;
			argument.name = "name";
			argument.required = true;
			prompt.arguments.push_back(argument);
			instance.registerPrompt(prompt, [](const Poco::JSON::Object::Ptr&, const RequestContext&)
			{
				return Poco::JSON::Array::Ptr(new Poco::JSON::Array);
			});

			// A tool that reports its progress and asks the client for input:
			// for its roots if the client has any, else to call again.
			Tool ask;
			ask.name = "ask";
			ask.handler = [](const Poco::JSON::Object::Ptr&, const RequestContext& context)
			{
				context.progress(1, 2);
				if (context.hasCapability("roots") && context.inputResponse("roots").isNull())
				{
					throw InputRequiredException(InputRequests().listRoots("roots"), "asked");
				}
				if (!context.hasCapability("roots") && context.requestState.empty())
				{
					throw InputRequiredException(std::string("again"));
				}
				ToolResult result;
				result.addText(context.requestState);
				return result;
			};
			instance.registerTool(ask);

			// The URIs a client asks for are matched with the template.
			ResourceTemplate resourceTemplate;
			resourceTemplate.uriTemplate = "fuzz://files/{name}/{+path}";
			resourceTemplate.name = "files";
			instance.registerResourceTemplate(resourceTemplate, [](const std::string&, const std::map<std::string, std::string>& values, const RequestContext&)
			{
				ResourceContents contents;
				contents.text = values.at("name") + values.at("path");
				return contents;
			});

			const Completer completer = [](const std::string& argument, const std::string& value, const std::map<std::string, std::string>& resolved, const RequestContext&)
			{
				return std::vector<std::string>(resolved.size() + 1, argument + value);
			};
			instance.registerPromptCompleter(prompt.name, completer);
			instance.registerResourceCompleter(resourceTemplate.uriTemplate, completer);
			return true;
		}();
		(void) ready;
		return instance;
	}
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	std::istringstream in(std::string(reinterpret_cast<const char*>(data), size));
	std::ostringstream out;
	// serve() answers every message, valid or not, and throws only when out
	// fails, which a string stream does not: an exception is a finding. So
	// is an internal error reply, which the channel of the server's logger
	// turns into an abort. The limit is well below the inputs' length, so
	// that long lines reach it.
	server().serve(in, out, 512);
	return 0;
}
