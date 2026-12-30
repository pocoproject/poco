//
// TestServer.cpp
//
// The MCP server program the ProcessClient tests launch. It serves its
// standard input and output with these tools:
//
//   echo    returns its message argument
//   sleep   makes the file started, if given, waits for ms milliseconds,
//           then returns "slept"
//   exit    begins to write a message, and ends the process with the given
//           code
//   noise   writes two lines that are not JSON to standard output, then
//           returns "after noise"
//   getenv  returns the value of the environment variable name
//   cwd     returns the current directory
//   big     returns a text of bytes bytes
//   flood   writes count notifications before its reply, "flooded"; the
//           first has an array of items objects, if given
//   spawn   starts this program with --linger, which keeps the standard
//           output it inherits open, and returns its process id; with the
//           group argument "own" the process leads a group of its own
//   regroup moves the process into the process group of its parent, and
//           returns "moved" (POSIX)
//
// With the environment variable MCP_TEST_INPUT_LOG it copies what it reads
// to the file it names, so that a test can see what reached the server.
//
// With --stubborn it ignores the end of its input and the termination
// request (SIGINT, and SIGBREAK on Windows), so that only a kill ends it.
// With --interruptible it ignores the end of its input, and ends with exit
// code 42 on the termination request. With --linger it serves nothing,
// ignores the termination request and ends after 20 seconds. With --deaf it
// does the same, once it has read the beginning of its input, at most what
// its stream buffers, and has made the file the next argument names.
//
// With --leave and with --once it starts this program with --linger, which
// keeps the standard input and output it inherits open, and writes its
// process id to the file the next argument names. With --leave it then ends
// with exit code 7 as soon as it has read the beginning of its input, and
// with --once after it has served one line.
//
// With --serial it reads nothing while a tool runs.
//
// With --unreadable it answers each line with a reply that cannot be parsed,
// because a number in it is out of range.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/AI/MCP/Server.h"
#include "Poco/Environment.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Path.h"
#include "Poco/Process.h"
#include "Poco/ProcessOptions.h"
#include "Poco/Thread.h"
#include "Poco/TeeStream.h"
#include <csignal>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#if defined(POCO_OS_FAMILY_UNIX)
#include <unistd.h>
#endif


using Poco::AI::MCP::Server;
using Poco::AI::MCP::ToolResult;
using Poco::JSON::Object;


namespace
{
	void interrupted(int)
	{
		std::_Exit(42);
	}


	void onTerminationRequest(void (*handler)(int))
	{
		std::signal(SIGINT, handler);
#if defined(SIGBREAK)
		std::signal(SIGBREAK, handler);
#endif
	}
}


int main(int argc, char** argv)
{
	const std::string mode = argc > 1 ? std::string(argv[1]) : std::string();
	const bool stubborn = mode == "--stubborn";
	const bool interruptible = mode == "--interruptible";
	if (mode == "--linger" || mode == "--deaf")
	{
		onTerminationRequest(SIG_IGN);
		if (mode == "--deaf")
		{
			std::cin.get();
			std::ofstream made(argv[2]);
		}
		Poco::Thread::sleep(20000);
		return 0;
	}
	const bool serial = mode == "--serial";
	const bool once = mode == "--once";
	const bool leave = mode == "--leave";
	if (once || leave)
	{
		const Poco::ProcessHandle handle = Poco::Process::launch(Poco::Path::self(), {"--linger"});
		std::ofstream(argv[2]) << handle.id();
	}
	if (leave)
	{
		std::cin.get();
		return 7;
	}
	if (mode == "--failing")
	{
		std::cin.get();
		return -1;
	}
	if (mode == "--unreadable")
	{
		std::string line;
		while (std::getline(std::cin, line))
		{
			std::cout << "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":25000000000000000000}" << std::endl;
		}
		return 0;
	}
	if (stubborn)
	{
		onTerminationRequest(SIG_IGN);
	}
	if (interruptible)
	{
		onTerminationRequest(interrupted);
	}

	Server server;
	Poco::AI::MCP::Implementation info;
	info.name = "test-server";
	info.version = "1.0";
	server.setServerInfo(info);
	server.registerTool("echo", "Returns its message.", nullptr, [](const Object::Ptr& pArgs)
	{
		ToolResult result;
		result.addText(pArgs->optValue<std::string>("message", ""));
		return result;
	});
	server.registerTool("sleep", "Waits, then returns.", nullptr, [](const Object::Ptr& pArgs)
	{
		const std::string started = pArgs->optValue<std::string>("started", "");
		if (!started.empty()) std::ofstream made(started);
		Poco::Thread::sleep(pArgs->optValue<long>("ms", 0));
		ToolResult result;
		result.addText("slept");
		return result;
	});
	server.registerTool("exit", "Ends the process without a reply.", nullptr, [](const Object::Ptr& pArgs) -> ToolResult
	{
		std::cout << "{\"jsonrpc\":" << std::flush;
		std::_Exit(pArgs->optValue<int>("code", 3));
	});
	server.registerTool("noise", "Writes two lines that are not JSON first.", nullptr, [](const Object::Ptr&)
	{
		std::cout << "this line is not JSON\n{ neither: 'is this' }" << std::endl;
		ToolResult result;
		result.addText("after noise");
		return result;
	});

	server.registerTool("getenv", "Returns the value of an environment variable.", nullptr, [](const Object::Ptr& pArgs)
	{
		ToolResult result;
		result.addText(Poco::Environment::get(pArgs->optValue<std::string>("name", ""), ""));
		return result;
	});
	server.registerTool("cwd", "Returns the current directory.", nullptr, [](const Object::Ptr&)
	{
		ToolResult result;
		result.addText(Poco::Path::current());
		return result;
	});
	server.registerTool("big", "Returns a text of the given size.", nullptr, [](const Object::Ptr& pArgs)
	{
		ToolResult result;
		result.addText(std::string(pArgs->optValue<std::size_t>("bytes", 0), 'x'));
		return result;
	});
	server.registerTool("flood", "Writes notifications before its reply.", nullptr, [](const Object::Ptr& pArgs)
	{
		const int count = pArgs->optValue<int>("count", 0);
		std::string items;
		for (int i = pArgs->optValue<int>("items", 0); i > 0; --i) items += ",{}";
		for (int i = 0; i < count; ++i)
		{
			std::cout << "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/message\",\"params\":{\"level\":\"info\",\"data\":[" << i << items << "]}}\n";
			items.clear();
		}
		ToolResult result;
		result.addText("flooded");
		return result;
	});
	server.registerTool("spawn", "Starts a process that keeps the standard output open.", nullptr, [](const Object::Ptr& pArgs)
	{
		std::vector<std::string> arguments;
		arguments.push_back("--linger");
		const int options = pArgs->optValue<std::string>("group", "") == "own" ? Poco::PROCESS_NEW_GROUP : 0;
		Poco::ProcessHandle handle = Poco::Process::launch(Poco::Path::self(), arguments, options);
		ToolResult result;
		result.addText(Poco::NumberFormatter::format(handle.id()));
		return result;
	});
	server.registerTool("regroup", "Moves the process into the process group of its parent.", nullptr, [](const Object::Ptr&)
	{
		ToolResult result;
#if defined(POCO_OS_FAMILY_UNIX)
		result.addText(::setpgid(0, ::getpgid(::getppid())) == 0 ? "moved" : "failed");
#else
		result.addText("unsupported");
#endif
		return result;
	});

	try
	{
		const std::string inputLog = Poco::Environment::get("MCP_TEST_INPUT_LOG", "");
		if (once)
		{
			std::string line;
			std::getline(std::cin, line);
			std::istringstream input(line);
			server.serve(input, std::cout);
		}
		else if (inputLog.empty() && !serial)
		{
			server.serve(std::cin, std::cout);
		}
		else
		{
			std::ofstream log;
			Poco::TeeInputStream input(std::cin);
			if (!inputLog.empty())
			{
				log.open(inputLog, std::ios::binary);
				input.addStream(log);
			}
			std::string line;
			while (serial && std::getline(input, line))
			{
				std::istringstream single(line);
				server.serve(single, std::cout);
			}
			if (!serial) server.serve(input, std::cout);
		}
	}
	catch (...)
	{
	}
	while (stubborn || interruptible)
	{
		Poco::Thread::sleep(1000);
	}
	return 0;
}
