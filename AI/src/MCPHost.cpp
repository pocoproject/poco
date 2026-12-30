//
// MCPHost.cpp
//
// Library: AI
// Package: Agent
// Module:  MCPHost
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCPHost.h"
#include "ChatLog.h"
#include "Poco/AI/MCP/HTTP/Body.h"
#include "Poco/AI/MCP/InputRequests.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/RequestContext.h"
#include "Poco/AI/MCP/Tool.h"
#include "Poco/AI/MCP/ToolResult.h"
#include "Poco/JSON/Object.h"
#include "Poco/Exception.h"
#include "Poco/JSONString.h"
#include "Poco/Message.h"
#include "Poco/Mutex.h"
#include <algorithm>
#include <exception>
#include <mutex>
#include <utility>


namespace Poco::AI {


struct MCPHost::Connection
	/// One MCP server: its client and its tools. The client runs one call at
	/// a time; a tool waits for its turn at callMutex, not in the client, so
	/// that the result of one that is cancelled before says that it was not
	/// called.
{
	std::string label;
	std::unique_ptr<Poco::AI::MCP::Client> pClient;
	std::vector<Poco::AI::MCP::Tool> tools;
	Poco::FastMutex callMutex;
};


namespace
{
	constexpr long CANCEL_POLL_MILLISECONDS = 50;
		/// How often a tool that waits for its turn asks whether its run is
		/// cancelled.
	constexpr std::size_t MAX_TOOL_NAME_SIZE = 64;
		/// The most characters both model APIs take in a tool name.
	const std::string LOGGER_NAME("AI.MCPHost");


	void logFailure(const std::string& tool, const std::string& label, const std::string& what)
		/// Logs why the server of that label did not answer a call. The text
		/// may be the server's: only its start is logged, on one line.
	{
		logChat(LOGGER_NAME, Poco::Message::PRIO_WARNING, "The tool " + tool + " of the MCP server " + label + " failed: " + Poco::toJSON(Poco::AI::MCP::HTTP::Impl::excerpt(what), 0));
	}


	[[nodiscard]] bool isModelToolCharacter(char c)
		/// Returns true if both model APIs take c in a tool name: A-Z, a-z,
		/// 0-9, '_' and '-'.
	{
		return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
	}


	[[nodiscard]] bool isModelToolName(const std::string& name)
		/// Returns true if both model APIs take name as a tool name: 1 to 64
		/// of those characters.
	{
		return !name.empty() && name.size() <= MAX_TOOL_NAME_SIZE && std::all_of(name.begin(), name.end(), isModelToolCharacter);
	}


	[[nodiscard]] std::string usable(const std::string& text)
		/// text with each character the model APIs refuse in a tool name
		/// replaced by '_'.
	{
		std::string result(text);
		std::replace_if(result.begin(), result.end(), [](char c) { return !isModelToolCharacter(c); }, '_');
		return result;
	}
}


MCPHost::MCPHost() = default;


MCPHost::~MCPHost() = default;


void MCPHost::addServer(const std::string& label, std::unique_ptr<Poco::AI::MCP::Client> pClient)
{
	if (pClient == nullptr)
	{
		throw Poco::InvalidArgumentException("An MCP server needs a client", label);
	}
	for (const auto& pConnection: _connections)
	{
		if (pConnection->label == label)
		{
			throw Poco::InvalidArgumentException("An MCP server of that label is already added", label);
		}
	}
	auto pConnection = std::make_shared<Connection>();
	pConnection->label = label;
	const Poco::AI::MCP::ServerDescription description = pClient->discover();
	if (description.capabilities->has("tools"))
	{
		pConnection->tools = pClient->listTools();
	}
	pConnection->pClient = std::move(pClient);
	_connections.push_back(pConnection);
}


void MCPHost::setNaming(Naming naming)
{
	_naming = naming;
}


std::size_t MCPHost::registerInto(ToolRegistry& registry, std::vector<std::string>* pSkipped)
{
	std::size_t count = 0;
	for (const auto& pConnection: _connections)
	{
		for (const Poco::AI::MCP::Tool& remote: pConnection->tools)
		{
			const std::string name = _naming == Naming::PREFIXED ? usable(pConnection->label) + "_" + usable(remote.name) : remote.name;
			if (!isModelToolName(name))
			{
				if (pSkipped != nullptr) pSkipped->push_back(pConnection->label + ": " + name + " (a name the model APIs refuse)");
				continue;
			}
			// "a_b_c" is the tool c of the server a_b, not b_c of a server a.
			const auto other = std::ranges::find_if(_connections,
				[this, &pConnection, &name](const auto& pOther)
				{
					return _naming == Naming::PREFIXED && pOther->label.size() > pConnection->label.size() && name.starts_with(usable(pOther->label) + "_");
				});
			if (other != _connections.end())
			{
				if (pSkipped != nullptr) pSkipped->push_back(pConnection->label + ": " + name + " (the name begins with the label of " + (*other)->label + ")");
				continue;
			}
			Poco::AI::MCP::Tool tool(remote);
			tool.name = name;
			const std::shared_ptr<Connection> pBound = pConnection;
			const std::string remoteName = remote.name;
			tool.handler = [pBound, name, remoteName](const Poco::JSON::Object::Ptr& input, const Poco::AI::MCP::RequestContext& context)
			{
				try
				{
					while (!context.isCancelled())
					{
						if (!pBound->callMutex.tryLock(CANCEL_POLL_MILLISECONDS)) continue;
						const Poco::FastMutex::ScopedLock lock(pBound->callMutex, std::adopt_lock);
						// The run may have been cancelled while the tool waited.
						if (context.isCancelled()) break;
						return pBound->pClient->callTool(remoteName, input, context.cancelled);
					}
				}
				catch (const Poco::AI::MCP::CallCancelledException&)
				{
					return Poco::AI::MCP::ToolResult::error("The run was cancelled during the call: the tool may have run.");
				}
				catch (const Poco::AI::MCP::MCPException&)
				{
					// The error the server answered with is for its client.
					throw;
				}
				catch (const Poco::AI::MCP::InputRequiredException&)
				{
					// The input handler of the client asks its own client.
					throw;
				}
				catch (const Poco::Exception& exc)
				{
					logFailure(name, pBound->label, exc.displayText());
					return Poco::AI::MCP::ToolResult::error(std::string("Tool execution failed: ") + exc.name());
				}
				catch (const std::exception& exc)
				{
					logFailure(name, pBound->label, exc.what());
					return Poco::AI::MCP::ToolResult::error("Tool execution failed");
				}
				return Poco::AI::MCP::ToolResult::error("The tool was not called: the run was cancelled.");
			};
			if (!registry.registerToolIfAbsent(tool))
			{
				if (pSkipped != nullptr)
				{
					const auto owner = _owners.find(name);
					pSkipped->push_back(pConnection->label + ": " + name + (owner != _owners.end() && owner->second != pConnection->label
						? " (the name is taken by " + owner->second + ")"
						: std::string(" (the name is taken)")));
				}
				continue;
			}
			_owners[name] = pConnection->label;
			++count;
		}
	}
	return count;
}


} // namespace Poco::AI
