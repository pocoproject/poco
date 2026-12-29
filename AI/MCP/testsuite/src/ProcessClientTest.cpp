//
// ProcessClientTest.cpp
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ProcessClientTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/AI/MCP/MCPException.h"
#include "Poco/AI/MCP/ProcessClient.h"
#include "Poco/JSON/Object.h"
#include "Poco/JSON/Parser.h"
#include "Poco/Clock.h"
#include "Poco/Path.h"
#include "Poco/File.h"
#include "Poco/NumberParser.h"
#include "Poco/Process.h"
#include "Poco/Environment.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Thread.h"
#include "Poco/Timestamp.h"
#include "Poco/Exception.h"
#include "Poco/String.h"
#include <atomic>
#include <chrono>
#include <fstream>
#include <string>
#include <vector>
#if defined(POCO_OS_FAMILY_UNIX)
#include <signal.h>
#include <stdio.h>
#include <sys/wait.h>
#endif


using Poco::AI::MCP::ProcessClient;
using Poco::AI::MCP::ToolResult;
using Poco::JSON::Object;
using namespace std::chrono_literals;


namespace
{
	constexpr Poco::Timestamp::TimeDiff DEADLINE = 10 * Poco::Timestamp::resolution();
		/// What a test waits for comes within this time.

	constexpr std::chrono::milliseconds SHORT_GRACE = 200ms;
		/// A grace period that may run out.

	constexpr std::chrono::milliseconds INTERRUPT_GRACE = 300ms;
		/// One that runs out, and is long enough for the server to end on the
		/// termination request that follows.

	constexpr std::chrono::milliseconds LONG_GRACE = 20s;
		/// One in which the server reads all that waits for it, and ends.

	constexpr std::chrono::milliseconds SHORT_TIMEOUT = 100ms;
		/// A timeout that runs out while the server is busy.

	constexpr std::chrono::milliseconds WRITE_TIMEOUT = 200ms;
		/// One that runs out while a request is being written.

	constexpr std::chrono::milliseconds LONG_TIMEOUT = 30s;
		/// One that the server keeps, also when it is still busy at first.

	constexpr int BUSY_MILLISECONDS = 3000;
		/// How long the server is busy, and reads nothing.


#if defined(POCO_OS_FAMILY_UNIX)
	class PipeSignalLetThrough
		/// Lets SIGPIPE through to the calling thread while it lives.
	{
	public:
		POCO_NODISCARD_CTOR PipeSignalLetThrough();
		~PipeSignalLetThrough();

		PipeSignalLetThrough(const PipeSignalLetThrough&) = delete;
		PipeSignalLetThrough(PipeSignalLetThrough&&) = delete;
		PipeSignalLetThrough& operator = (const PipeSignalLetThrough&) = delete;
		PipeSignalLetThrough& operator = (PipeSignalLetThrough&&) = delete;

	private:
		sigset_t _saved;
	};


	PipeSignalLetThrough::PipeSignalLetThrough()
	{
		sigset_t pipeSignal;
		// No :: prefix: macOS defines sigemptyset() and sigaddset() as macros.
		sigemptyset(&pipeSignal);
		sigaddset(&pipeSignal, SIGPIPE);
		::pthread_sigmask(SIG_UNBLOCK, &pipeSignal, &_saved);
	}


	PipeSignalLetThrough::~PipeSignalLetThrough()
	{
		::pthread_sigmask(SIG_SETMASK, &_saved, nullptr);
	}


	class IgnoredChildSignal
		/// Ignores SIGCHLD while it lives, so that the system keeps no exit
		/// code of a process this one launches.
	{
	public:
		POCO_NODISCARD_CTOR IgnoredChildSignal();
		~IgnoredChildSignal();

		IgnoredChildSignal(const IgnoredChildSignal&) = delete;
		IgnoredChildSignal(IgnoredChildSignal&&) = delete;
		IgnoredChildSignal& operator = (const IgnoredChildSignal&) = delete;
		IgnoredChildSignal& operator = (IgnoredChildSignal&&) = delete;

	private:
		struct sigaction _previousAction{};
	};


	IgnoredChildSignal::IgnoredChildSignal()
	{
		struct sigaction ignoreAction{};
		ignoreAction.sa_handler = SIG_IGN;
		// No :: prefix: macOS defines sigemptyset() as a macro.
		sigemptyset(&ignoreAction.sa_mask);
		if (::sigaction(SIGCHLD, &ignoreAction, &_previousAction) != 0)
			throw Poco::SystemException("sigaction(SIGCHLD)");
	}


	IgnoredChildSignal::~IgnoredChildSignal()
	{
		::sigaction(SIGCHLD, &_previousAction, nullptr);
	}
#endif


	[[nodiscard]] bool hasEnded(Poco::Process::PID pid)
		/// Waits until the id of a process is gone that ends about now and
		/// that the system or another process collects.
	{
		const Poco::Timestamp waiting;
		while (Poco::Process::isRunning(pid) && waiting.elapsed() < DEADLINE)
		{
			Poco::Thread::sleep(20);
		}
		return !Poco::Process::isRunning(pid);
	}


	[[nodiscard]] std::string text(const ToolResult& result)
	{
		return result.content().getObject(0)->getValue<std::string>("text");
	}


	[[nodiscard]] Object::Ptr args(const std::string& key, const Poco::Dynamic::Var& value)
	{
		Object::Ptr pArgs = new Object;
		pArgs->set(key, value);
		return pArgs;
	}


	[[nodiscard]] std::vector<std::string> mode(const std::string& name)
	{
		return std::vector<std::string>(1, name);
	}


	[[nodiscard]] bool appears(const std::string& path)
		/// Waits for a file that the server makes.
	{
		const Poco::Timestamp waiting;
		while (!Poco::File(path).exists())
		{
			if (waiting.isElapsed(DEADLINE)) return false;
			Poco::Thread::sleep(10);
		}
		return true;
	}


	[[nodiscard]] Poco::Process::PID processId(const std::string& path)
		/// Returns the process id that the server wrote to the file.
	{
		std::ifstream in(path);
		Poco::Process::PID pid = 0;
		in >> pid;
		return pid;
	}


	[[nodiscard]] std::string cancelReason(const std::string& path, const std::string& tool)
		/// Returns the reason of the cancel if the input of the server, as it
		/// copied it to the file, has a request for the tool and then a cancel
		/// of its id, and an empty string if not.
	{
		std::ifstream in(path, std::ios::binary);
		Poco::Dynamic::Var callId;
		std::string reason;
		std::string line;
		while (std::getline(in, line))
		{
			Poco::JSON::Parser parser;
			const Object::Ptr pMessage = parser.parse(line).extract<Object::Ptr>();
			const std::string method = pMessage->optValue<std::string>("method", "");
			const Object::Ptr pParams = pMessage->getObject("params");
			if (method == "tools/call" && pParams->optValue<std::string>("name", "") == tool) callId = pMessage->get("id");
			if (method == "notifications/cancelled" && !callId.isEmpty() && pParams->get("requestId") == callId) reason = pParams->getValue<std::string>("reason");
		}
		return reason;
	}


	[[nodiscard]] bool echoCancelled(const std::string& path)
		/// Returns true if the input of the server, as it copied it to the
		/// file, has an echo request and then a cancel of its id.
	{
		return !cancelReason(path, "echo").empty();
	}
}


ProcessClientTest::ProcessClientTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


ProcessClientTest::~ProcessClientTest() = default;


std::string ProcessClientTest::serverPath()
{
	// The server program is built next to the test runner.
	std::string name("AIMCPTestServer");
#if defined(_DEBUG)
	name += "d";
#endif
#if defined(POCO_OS_FAMILY_WINDOWS)
	name += ".exe";
#endif
	Poco::Path path(Poco::Path::self());
	path.setFileName(name);
	return path.toString();
}


void ProcessClientTest::testRoundTrip()
{
	ProcessClient client(serverPath(), std::vector<std::string>());
	assertEqual(std::string("test-server"), client.discover().serverInfo.name);
	assertEqual(10u, static_cast<unsigned>(client.listTools().size()));
	assertEqual(std::string("over stdio"), text(client.callTool("echo", args("message", "over stdio"))));
	assertEqual(0, client.close());
}


void ProcessClientTest::testTimeout()
{
	ProcessClient client(serverPath(), mode("--serial"));
	client.setTimeout(300ms);
	try
	{
		static_cast<void>(client.callTool("sleep", args("ms", 1500)));
		fail("a reply later than the timeout must throw");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	// The next call gets its own reply, not the late one.
	client.setTimeout(LONG_TIMEOUT);
	assertEqual(std::string("after the timeout"), text(client.callTool("echo", args("message", "after the timeout"))));
}


void ProcessClientTest::testLongestTimeout()
{
	ProcessClient client(serverPath(), std::vector<std::string>());
	client.setTimeout(std::chrono::milliseconds::max());
	assertTrue(client.getTimeout() == std::chrono::milliseconds::max());
	assertEqual(std::string("in time"), text(client.callTool("echo", args("message", "in time"))));

	// With zero or less a request is late at once.
	for (const std::chrono::milliseconds timeout: {0ms, -1ms, std::chrono::milliseconds::min()})
	{
		client.setTimeout(timeout);
		try
		{
			static_cast<void>(client.callTool("sleep", args("ms", 1)));
			fail("a request without time must time out");
		}
		catch (const Poco::TimeoutException&)
		{
		}
	}
}


void ProcessClientTest::testWriteToEndedServer()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// The threads of the client take over the signal mask of the thread that
	// makes it, which lets SIGPIPE through unless Foundation made it.
	PipeSignalLetThrough letThrough;
#endif
	ProcessClient client(serverPath(), std::vector<std::string>());
	try
	{
		static_cast<void>(client.callTool("exit", args("code", 7)));
		fail("a server that ends before the reply must throw");
	}
	catch (const Poco::IOException&)
	{
	}
	// The write to the server that has ended fails, and this process lives
	// on. Until the server has closed its standard input as well, a line may
	// still go into the pipe, and the call fails as the server has ended.
	bool refused = false;
	const Poco::Timestamp writing;
	while (!refused && writing.elapsed() < DEADLINE)
	{
		try
		{
			static_cast<void>(client.callTool("echo"));
			fail("a call to a server that has ended must throw");
		}
		catch (const Poco::IOException& exc)
		{
			refused = Poco::startsWith(exc.message(), std::string("Cannot write to the MCP server process"));
		}
	}
	assertTrue(refused);
	assertEqual(7, client.close());
}


void ProcessClientTest::testWriteTimeoutCancels()
{
	// A request that times out while it is being written reaches the server
	// whole once it reads again, so the client cancels it. One that waits
	// behind it is taken back.
	Poco::TemporaryFile inputLog;
	ProcessClient::Params params;
	params.env["MCP_TEST_INPUT_LOG"] = inputLog.path();
	ProcessClient client(serverPath(), mode("--serial"), params);
	client.setGracePeriod(LONG_GRACE);
	// While the server sleeps it reads nothing.
	client.setTimeout(SHORT_TIMEOUT);
	try
	{
		static_cast<void>(client.callTool("sleep", args("ms", BUSY_MILLISECONDS)));
		fail("a call without a reply in time must time out");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	// More than a pipe holds, so the line is still being written when the
	// call times out.
	client.setTimeout(WRITE_TIMEOUT);
	for (const std::string& message: {std::string(1024 * 1024, 'x'), std::string("queued")})
	{
		try
		{
			static_cast<void>(client.callTool("echo", args("message", message)));
			fail("a call that cannot be written in time must time out");
		}
		catch (const Poco::TimeoutException&)
		{
		}
	}
	// The next call goes out after the cancel, and gets its own reply once
	// the server has read the rest of the request.
	client.setTimeout(LONG_TIMEOUT);
	assertEqual(std::string("after"), text(client.callTool("echo", args("message", "after"))));
	assertEqual(0, client.close());

	assertTrue(echoCancelled(inputLog.path()));
	std::ifstream in(inputLog.path(), std::ios::binary);
	std::string line;
	while (std::getline(in, line)) assertTrue(line.find("queued") == std::string::npos);
}


void ProcessClientTest::testCancelCall()
{
	// A cancelled call ends long before its tool, and the server hears of it.
	// The client then waits for the next reply as ever.
	Poco::TemporaryFile inputLog;
	ProcessClient::Params params;
	params.env["MCP_TEST_INPUT_LOG"] = inputLog.path();
	ProcessClient client(serverPath(), std::vector<std::string>(), params);
	client.setGracePeriod(LONG_GRACE);
	client.setTimeout(LONG_TIMEOUT);
	// The tool makes the file when it runs.
	Poco::TemporaryFile started;
	Object::Ptr pArgs = args("ms", BUSY_MILLISECONDS);
	pArgs->set("started", started.path());
	Poco::Clock start;
	const auto cancelled = [&start, &started]()
	{
		if (started.exists()) return true;
		start.update();
		return false;
	};
	try
	{
		static_cast<void>(client.callTool("sleep", pArgs, cancelled));
		fail("a cancelled call must throw");
	}
	catch (const Poco::AI::MCP::CallCancelledException&)
	{
	}
	assertTrue(start.elapsed() < BUSY_MILLISECONDS*1000/2);
	assertEqual(std::string("after"), text(client.callTool("echo", args("message", "after"), []() { return false; })));
	assertEqual(0, client.close());
	assertEqual(std::string("cancelled"), cancelReason(inputLog.path(), "sleep"));
}


void ProcessClientTest::testCancelCheckThrows()
{
	// A check that throws cancels the call for good, whatever it would return
	// when asked again.
	Poco::TemporaryFile inputLog;
	ProcessClient::Params params;
	params.env["MCP_TEST_INPUT_LOG"] = inputLog.path();
	ProcessClient client(serverPath(), std::vector<std::string>(), params);
	client.setGracePeriod(LONG_GRACE);
	client.setTimeout(LONG_TIMEOUT);
	Poco::TemporaryFile started;
	Object::Ptr pArgs = args("ms", BUSY_MILLISECONDS);
	pArgs->set("started", started.path());
	int thrown = 0;
	const auto cancelled = [&started, &thrown]() -> bool
	{
		if (thrown > 0 || !started.exists()) return false;
		++thrown;
		throw Poco::LogicException("no answer");
	};
	try
	{
		static_cast<void>(client.callTool("sleep", pArgs, cancelled));
		fail("a cancelled call must throw");
	}
	catch (const Poco::AI::MCP::CallCancelledException&)
	{
	}
	assertEqual(1, thrown);
	assertEqual(0, client.close());
	assertEqual(std::string("cancelled"), cancelReason(inputLog.path(), "sleep"));
}


void ProcessClientTest::testServerEndsMidRequest()
{
	ProcessClient client(serverPath(), std::vector<std::string>());
	try
	{
		static_cast<void>(client.callTool("exit", args("code", 7)));
		fail("a server that ends before the reply must throw");
	}
	catch (const Poco::IOException& exc)
	{
		// The end of the server counts, and not that it cut off a message.
		assertTrue(exc.message().find("ended before the reply") != std::string::npos);
	}
	assertEqual(7, client.close());
	try
	{
		static_cast<void>(client.callTool("echo"));
		fail("a closed client must throw");
	}
	catch (const Poco::IOException&)
	{
	}
}


void ProcessClientTest::testServerEndsAndPipesStayOpen()
{
	// The server ends without a reply and leaves a process that has its
	// standard input and output. The request fails, and does not time out:
	// while it waits for the reply, and while it is being written, as one that
	// is more than a pipe holds.
	for (const unsigned size: {1u, 1024u * 1024u})
	{
		Poco::TemporaryFile lingering;
		ProcessClient client(serverPath(), {"--leave", lingering.path()});
		client.setTimeout(10s);
		client.setGracePeriod(SHORT_GRACE);
		bool failed = false;
		try
		{
			static_cast<void>(client.callTool("echo", args("message", std::string(size, 'x'))));
		}
		catch (const Poco::IOException&)
		{
			failed = true;
		}
		// The next request finds the server gone as well.
		bool failedAgain = false;
		try
		{
			static_cast<void>(client.callTool("echo"));
		}
		catch (const Poco::IOException&)
		{
			failedAgain = true;
		}
		const int exitCode = client.close();
		Poco::Process::kill(processId(lingering.path()));
		assertTrue(failed);
		assertTrue(failedAgain);
		assertEqual(7, exitCode);
	}
}


void ProcessClientTest::testReplyBeforeTheServerEnds()
{
	// The server ends right after its reply and leaves a process that has its
	// standard output. The request still gets the reply: it waits in the pipe
	// while the client parses a large message that came before it, behind
	// more small ones than the stream buffers.
	Poco::TemporaryFile lingering;
	ProcessClient client(serverPath(), {"--once", lingering.path()});
	Object::Ptr pArgs = args("count", 20);
	pArgs->set("items", 500000);
	const std::string reply = text(client.callTool("flood", pArgs));
	const int exitCode = client.close();
	Poco::Process::kill(processId(lingering.path()));
	assertEqual(std::string("flooded"), reply);
	assertEqual(0, exitCode);
}


void ProcessClientTest::testNoiseOnStandardOutput()
{
	ProcessClient client(serverPath(), std::vector<std::string>());
	assertEqual(std::string("after noise"), text(client.callTool("noise")));
	assertEqual(std::string("still fine"), text(client.callTool("echo", args("message", "still fine"))));
}


void ProcessClientTest::testCloseEndsServer()
{
	ProcessClient client(serverPath(), std::vector<std::string>());
	const Poco::Process::PID pid = client.id();
	assertTrue(Poco::Process::isRunning(pid));
	assertEqual(0, client.close());
	assertTrue(!Poco::Process::isRunning(pid));
	// A second close returns the same exit code.
	assertEqual(0, client.close());
}


void ProcessClientTest::testStubbornServerIsKilled()
{
	std::vector<std::string> arguments;
	arguments.push_back("--stubborn");
	ProcessClient client(serverPath(), arguments);
	client.setGracePeriod(SHORT_GRACE);
	assertEqual(std::string("x"), text(client.callTool("echo", args("message", "x"))));
	const Poco::Process::PID pid = client.id();
	client.close();
	assertTrue(!Poco::Process::isRunning(pid));
}


void ProcessClientTest::testLongestGracePeriod()
{
	// The server is busy when the client is closed, and has the time to end by
	// itself.
	ProcessClient client(serverPath(), std::vector<std::string>());
	client.setGracePeriod(std::chrono::milliseconds::max());
	assertTrue(client.getGracePeriod() == std::chrono::milliseconds::max());
	client.setTimeout(SHORT_TIMEOUT);
	try
	{
		static_cast<void>(client.callTool("sleep", args("ms", 500)));
		fail("a reply later than the timeout must throw");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	assertEqual(0, client.close());

	// With zero or less it has none, and is killed.
	for (const std::chrono::milliseconds grace: {0ms, -1ms, std::chrono::milliseconds::min()})
	{
		ProcessClient hasty(serverPath(), mode("--stubborn"));
		hasty.setGracePeriod(grace);
		assertEqual(std::string("x"), text(hasty.callTool("echo", args("message", "x"))));
		const Poco::Process::PID pid = hasty.id();
		hasty.close();
		assertTrue(!Poco::Process::isRunning(pid));
	}
}


void ProcessClientTest::testTerminationRequest()
{
	// A server that does not end at the end of its input ends on the
	// termination request, with its own exit code.
	ProcessClient client(serverPath(), mode("--interruptible"));
	client.setGracePeriod(INTERRUPT_GRACE);
	assertEqual(std::string("x"), text(client.callTool("echo", args("message", "x"))));
	const Poco::Process::PID pid = client.id();
	assertEqual(42, client.close());
	assertTrue(!Poco::Process::isRunning(pid));
}


void ProcessClientTest::testExitCodeMinusOne()
{
	// The client does not wait for a server that has ended with -1, which on
	// Windows is an exit code like any other.
	ProcessClient client(serverPath(), mode("--failing"));
	const Poco::Clock start;
	const int rc = client.close();
	assertTrue(start.elapsed() < 4*Poco::Clock::resolution());
#if defined(POCO_OS_FAMILY_WINDOWS)
	assertEqual(-1, rc);
#else
	assertEqual(255, rc);
#endif
}


void ProcessClientTest::testServerCollectedElsewhere()
{
	// An application that collects its children itself takes the exit code of
	// the server away. No signal goes to the process id then, nor to the
	// process group, where a process the server started still runs.
#if defined(POCO_OS_FAMILY_UNIX)
	ProcessClient client(serverPath(), std::vector<std::string>());
	client.setGracePeriod(SHORT_GRACE);
	const Poco::Process::PID lingering = static_cast<Poco::Process::PID>(Poco::NumberParser::parse64(text(client.callTool("spawn"))));
	const Poco::Process::PID pid = client.id();
	Poco::Process::kill(pid);
	int status = 0;
	assertEqual(pid, ::waitpid(pid, &status, 0));
	assertEqual(-1, client.close());
	// One that was killed counts as running until its new parent collects it.
	Poco::Thread::sleep(200);
	assertTrue(Poco::Process::isRunning(lingering));
	Poco::Process::kill(lingering);
	// A second close returns the same.
	assertEqual(-1, client.close());
#endif
}


void ProcessClientTest::testIgnoredChildSignal()
{
	// The exit code of the server is lost, whether it ends by itself or is
	// killed, but close() returns once the server has ended.
#if defined(POCO_OS_FAMILY_UNIX)
	const IgnoredChildSignal ignored;
	for (const std::string argument: {"", "--stubborn"})
	{
		ProcessClient client(serverPath(), mode(argument));
		client.setGracePeriod(SHORT_GRACE);
		assertEqual(std::string("x"), text(client.callTool("echo", args("message", "x"))));
		const Poco::Process::PID pid = client.id();
		assertEqual(-1, client.close());
		// The system may take a moment longer to drop the process id.
		assertTrue(hasEnded(pid));
	}
#endif
}


void ProcessClientTest::testEnvironmentAndDirectory()
{
	Poco::TemporaryFile directory;
	directory.createDirectories();
	ProcessClient::Params params;
	params.initialDirectory = directory.path();
	params.env["POCO_AI_MCP_TEST"] = "forty-two";
	ProcessClient client(serverPath(), std::vector<std::string>(), params);
	assertEqual(std::string("forty-two"), text(client.callTool("getenv", args("name", "POCO_AI_MCP_TEST"))));
	// The directory may be reported through links; its own name is enough.
	const std::string current = text(client.callTool("cwd"));
	assertTrue(current.find(Poco::Path(directory.path()).getFileName()) != std::string::npos);
	assertEqual(0, client.close());
}


void ProcessClientTest::testClearedEnvironment()
{
	// A variable of this process does not reach a server started with a
	// cleared environment; a given one does.
	Poco::Environment::set("POCO_AI_MCP_INHERITED", "inherited");
	ProcessClient::Params params;
	params.environment = ProcessClient::Environment::CLEARED;
	// What the server needs to load the libraries.
	for (const std::string variable: {"PATH", "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "SystemRoot"})
	{
		if (Poco::Environment::has(variable)) params.env[variable] = Poco::Environment::get(variable);
	}
	params.env["POCO_AI_MCP_TEST"] = "forty-two";
	ProcessClient client(serverPath(), std::vector<std::string>(), params);
	assertEqual(std::string("forty-two"), text(client.callTool("getenv", args("name", "POCO_AI_MCP_TEST"))));
	assertEqual(std::string(), text(client.callTool("getenv", args("name", "POCO_AI_MCP_INHERITED"))));
	assertEqual(0, client.close());
}


void ProcessClientTest::testOversizedLine()
{
	// A line over the limit fails the request it comes during; the client
	// stays usable.
	ProcessClient::Params params;
	params.maxMessageSize = 1024;
	ProcessClient client(serverPath(), std::vector<std::string>(), params);
	try
	{
		static_cast<void>(client.callTool("big", args("bytes", 4096)));
		fail("a reply over the size limit must throw");
	}
	catch (const Poco::ProtocolException&)
	{
	}
	assertEqual(std::string("small"), text(client.callTool("echo", args("message", "small"))));
}


void ProcessClientTest::testOversizedNotification()
{
	// So does one the reply comes right behind, whichever thread is faster.
	ProcessClient::Params params;
	params.maxMessageSize = 1024;
	ProcessClient client(serverPath(), std::vector<std::string>(), params);
	Object::Ptr pArgs = args("count", 1);
	pArgs->set("items", 1024);
	for (int i = 0; i < 10; ++i)
	{
		try
		{
			static_cast<void>(client.callTool("flood", pArgs));
			fail("a notification over the size limit must throw");
		}
		catch (const Poco::ProtocolException&)
		{
		}
	}
	assertEqual(std::string("small"), text(client.callTool("echo", args("message", "small"))));
}


void ProcessClientTest::testUnreadableReply()
{
	// A reply that cannot be parsed fails the request, which does not time
	// out, and says why. So it does for the next request.
	ProcessClient client(serverPath(), mode("--unreadable"));
	client.setTimeout(5s);
	for (int i = 0; i < 2; ++i)
	{
		try
		{
			static_cast<void>(client.callTool("echo"));
			fail("a reply that cannot be parsed must throw");
		}
		catch (const Poco::ProtocolException& exc)
		{
			assertTrue(exc.message().find("25000000000000000000") != std::string::npos);
		}
	}
	assertEqual(0, client.close());
}


void ProcessClientTest::testTooManyValues()
{
	// A message with more values than the limit fails the request it comes
	// during, and says why; the client stays usable.
	ProcessClient::Params params;
	params.maxMessageValues = 100;
	ProcessClient client(serverPath(), std::vector<std::string>(), params);
	Object::Ptr pArgs = args("count", 1);
	pArgs->set("items", 100);
	try
	{
		static_cast<void>(client.callTool("flood", pArgs));
		fail("a message with too many values must throw");
	}
	catch (const Poco::ProtocolException& exc)
	{
		assertTrue(exc.message().find("Maximum number of values exceeded") != std::string::npos);
	}
	assertEqual(std::string("few"), text(client.callTool("echo", args("message", "few"))));
}


void ProcessClientTest::testFloodBeforeTheReply()
{
	// Notifications before the reply are passed over, however many come.
	ProcessClient client(serverPath(), std::vector<std::string>());
	assertEqual(std::string("flooded"), text(client.callTool("flood", args("count", 5000))));
	assertEqual(std::string("then"), text(client.callTool("echo", args("message", "then"))));
}


void ProcessClientTest::testServerStopsReading()
{
	// While a tool runs the server reads nothing: a request too large for
	// the pipe cannot be written, times out, and holds up close() for the
	// grace period only.
	ProcessClient client(serverPath(), mode("--serial"));
	client.setTimeout(500ms);
	client.setGracePeriod(INTERRUPT_GRACE);
	try
	{
		static_cast<void>(client.callTool("sleep", args("ms", 60000)));
		fail("a tool that runs past the timeout must throw");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	const Poco::Timestamp writing;
	try
	{
		static_cast<void>(client.callTool("echo", args("message", std::string(1024 * 1024, 'x'))));
		fail("a request the server does not read must time out");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	assertTrue(writing.elapsed() < DEADLINE);
	const Poco::Process::PID pid = client.id();
	const Poco::Timestamp closing;
	client.close();
	assertTrue(closing.elapsed() < DEADLINE);
	assertTrue(!Poco::Process::isRunning(pid));
}


void ProcessClientTest::testCloseWhileWriting()
{
	// The client is closed while a request is being written, which the server
	// does not read as long as a tool runs. The server then gets the rest of
	// it, its cancel and the end of its input, and exits by itself, without a
	// signal.
	Poco::TemporaryFile inputLog;
	ProcessClient::Params params;
	params.env["MCP_TEST_INPUT_LOG"] = inputLog.path();
	ProcessClient client(serverPath(), mode("--serial"), params);
	client.setGracePeriod(LONG_GRACE);
	client.setTimeout(WRITE_TIMEOUT);
	try
	{
		static_cast<void>(client.callTool("sleep", args("ms", BUSY_MILLISECONDS)));
		fail("a call without a reply in time must time out");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	try
	{
		static_cast<void>(client.callTool("echo", args("message", std::string(1024 * 1024, 'x'))));
		fail("a call that cannot be written in time must time out");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	assertEqual(0, client.close());
	assertTrue(echoCancelled(inputLog.path()));
}


void ProcessClientTest::testCloseEndsRequest()
{
	// A request in flight ends when another thread closes the client, and not
	// only when the server does: while it waits for the reply, and while it is
	// being written, as one that is more than a pipe holds.
	for (const unsigned size: {1u, 1024u * 1024u})
	{
		Poco::TemporaryFile arrived;
		ProcessClient client(serverPath(), {"--deaf", arrived.path()});
		std::atomic<bool> endedBeforeServer{false};
		Poco::Thread requesting;
		requesting.startFunc([&client, &endedBeforeServer, size]()
		{
			try
			{
				static_cast<void>(client.callTool("echo", args("message", std::string(size, 'x'))));
			}
			catch (const Poco::IOException&)
			{
				endedBeforeServer = Poco::Process::isRunning(client.id());
			}
			// close() still waits for the server to end.
			if (endedBeforeServer) Poco::Process::kill(client.id());
		});
		const bool inFlight = appears(arrived.path());
		client.close();
		requesting.join();
		assertTrue(inFlight);
		assertTrue(endedBeforeServer);
	}
}


void ProcessClientTest::testOverlappingClose()
{
	// The server ends after a grace period, in which the second close() comes.
	ProcessClient client(serverPath(), mode("--interruptible"));
	client.setGracePeriod(INTERRUPT_GRACE);
	assertEqual(std::string("x"), text(client.callTool("echo", args("message", "x"))));
	int first = 0;
	Poco::Thread closing;
	closing.startFunc([&client, &first]()
	{
		first = client.close();
	});
	// Calls are refused from the moment the first close() begins.
	bool refused = false;
	while (!refused)
	{
		try
		{
			static_cast<void>(client.callTool("echo"));
		}
		catch (const Poco::IOException&)
		{
			refused = true;
		}
	}
	const int second = client.close();
	closing.join();
	assertEqual(42, first);
	assertEqual(42, second);
}


void ProcessClientTest::testPipesAreNotInherited()
{
	// A program that this process starts by other means than Poco::Process
	// does not have the pipes: the server gets the end of its input, and ends
	// by itself, while that program runs.
#if defined(POCO_OS_FAMILY_UNIX)
	ProcessClient client(serverPath(), std::vector<std::string>());
	FILE* pOther = ::popen("cat", "w");
	assertTrue(pOther != nullptr);
	const int exitCode = client.close();
	::pclose(pOther);
	assertEqual(0, exitCode);
#endif
}


void ProcessClientTest::testProcessKeepsOutputOpen()
{
	// The server starts a process that keeps its standard output open and
	// does not end on the termination request. On POSIX platforms it ends
	// with the server's group; where it does not, close() still returns.
	ProcessClient client(serverPath(), mode("--stubborn"));
	client.setGracePeriod(SHORT_GRACE);
	const Poco::Process::PID lingering = static_cast<Poco::Process::PID>(Poco::NumberParser::parse64(text(client.callTool("spawn"))));
	const Poco::Timestamp closing;
	client.close();
	assertTrue(closing.elapsed() < DEADLINE);
#if defined(POCO_OS_FAMILY_UNIX)
	// Killed with the group, it is reaped by whichever process adopted it.
	assertTrue(hasEnded(lingering));
#else
	if (Poco::Process::isRunning(lingering)) Poco::Process::kill(lingering);
#endif
}


void ProcessClientTest::testKillEndsProcesses()
{
	// The processes that a server has started are killed together with it,
	// however many of them there are, and the exit code is that of a server
	// that was killed.
	ProcessClient client(serverPath(), mode("--stubborn"));
	client.setGracePeriod(SHORT_GRACE);
	std::vector<Poco::Process::PID> lingering(3);
	for (Poco::Process::PID& process: lingering)
	{
		process = static_cast<Poco::Process::PID>(Poco::NumberParser::parse64(text(client.callTool("spawn"))));
	}
	const Poco::Process::PID pid = client.id();
	for (const Poco::Process::PID process: lingering) assertTrue(Poco::Process::isRunning(process));
	const int rc = client.close();
	assertTrue(hasEnded(pid));
	for (const Poco::Process::PID process: lingering) assertTrue(hasEnded(process));
#if defined(POCO_OS_FAMILY_WINDOWS)
	assertEqual(0, rc);
#else
	assertTrue(rc != 0);
#endif
}


void ProcessClientTest::testKillEndsServerOfShell()
{
	// A shell that runs the server and does not end before it, as with
	// "cmd /c npx": the kill ends the server behind it as well.
#if defined(POCO_OS_FAMILY_WINDOWS)
	ProcessClient client("cmd.exe", {"/c", serverPath(), "--stubborn"});
#else
	ProcessClient client("/bin/sh", {"-c", "\"$0\" --stubborn; exit 7", serverPath()});
#endif
	client.setGracePeriod(SHORT_GRACE);
	const Poco::Process::PID lingering = static_cast<Poco::Process::PID>(Poco::NumberParser::parse64(text(client.callTool("spawn"))));
	client.close();
	assertTrue(hasEnded(lingering));
}


void ProcessClientTest::testProcessOutlivesServer()
{
	// A process of a group of its own keeps the standard output of the server
	// open past the server: close() returns, and that process runs on, but for
	// Windows.
	ProcessClient client(serverPath(), mode("--stubborn"));
	client.setGracePeriod(SHORT_GRACE);
	const Poco::Process::PID lingering = static_cast<Poco::Process::PID>(Poco::NumberParser::parse64(text(client.callTool("spawn", args("group", "own")))));
	const Poco::Timestamp closing;
	client.close();
	assertTrue(closing.elapsed() < DEADLINE);
#if defined(POCO_OS_FAMILY_WINDOWS)
	// Killed with the server: the system does not tell the group of a process.
	assertTrue(hasEnded(lingering));
#else
	assertTrue(Poco::Process::isRunning(lingering));
	Poco::Process::kill(lingering);
#endif
}


void ProcessClientTest::testServerLeavesItsGroup()
{
	// A server that moved into another process group still gets the
	// termination request, and the kill.
#if defined(POCO_OS_FAMILY_UNIX)
	ProcessClient interruptible(serverPath(), mode("--interruptible"));
	interruptible.setGracePeriod(INTERRUPT_GRACE);
	assertEqual(std::string("moved"), text(interruptible.callTool("regroup")));
	assertEqual(42, interruptible.close());

	ProcessClient stubborn(serverPath(), mode("--stubborn"));
	stubborn.setGracePeriod(SHORT_GRACE);
	assertEqual(std::string("moved"), text(stubborn.callTool("regroup")));
	const Poco::Process::PID pid = stubborn.id();
	stubborn.close();
	assertTrue(!Poco::Process::isRunning(pid));
#endif
}


void ProcessClientTest::testCommandThatCannotRun()
{
	const std::string missing = Poco::Path(serverPath()).setFileName("no-such-mcp-server").toString();
#if defined(POCO_OS_FAMILY_UNIX)
	// The process is made, and ends as it starts.
	ProcessClient client(missing, std::vector<std::string>());
	try
	{
		static_cast<void>(client.callTool("echo"));
		fail("a server that could not start must fail the request");
	}
	catch (const Poco::IOException&)
	{
	}
	assertEqual(72, client.close());
#else
	try
	{
		ProcessClient client(missing, std::vector<std::string>());
		fail("a command that cannot run must throw");
	}
	catch (const Poco::SystemException&)
	{
	}
#endif
}


void ProcessClientTest::setUp()
{
	if (!Poco::File(serverPath()).exists())
	{
		fail("The test server program is missing: " + serverPath());
	}
}


void ProcessClientTest::tearDown()
{
}


CppUnit::Test* ProcessClientTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ProcessClientTest");

	CppUnit_addTest(pSuite, ProcessClientTest, testRoundTrip);
	CppUnit_addTest(pSuite, ProcessClientTest, testTimeout);
	CppUnit_addTest(pSuite, ProcessClientTest, testLongestTimeout);
	CppUnit_addTest(pSuite, ProcessClientTest, testServerEndsMidRequest);
	CppUnit_addTest(pSuite, ProcessClientTest, testServerEndsAndPipesStayOpen);
	CppUnit_addTest(pSuite, ProcessClientTest, testReplyBeforeTheServerEnds);
	CppUnit_addTest(pSuite, ProcessClientTest, testWriteToEndedServer);
	CppUnit_addTest(pSuite, ProcessClientTest, testWriteTimeoutCancels);
	CppUnit_addTest(pSuite, ProcessClientTest, testCancelCall);
	CppUnit_addTest(pSuite, ProcessClientTest, testCancelCheckThrows);
	CppUnit_addTest(pSuite, ProcessClientTest, testKillEndsProcesses);
	CppUnit_addTest(pSuite, ProcessClientTest, testKillEndsServerOfShell);
	CppUnit_addTest(pSuite, ProcessClientTest, testProcessOutlivesServer);
	CppUnit_addTest(pSuite, ProcessClientTest, testServerLeavesItsGroup);
	CppUnit_addTest(pSuite, ProcessClientTest, testNoiseOnStandardOutput);
	CppUnit_addTest(pSuite, ProcessClientTest, testCloseEndsServer);
	CppUnit_addTest(pSuite, ProcessClientTest, testStubbornServerIsKilled);
	CppUnit_addTest(pSuite, ProcessClientTest, testLongestGracePeriod);
	CppUnit_addTest(pSuite, ProcessClientTest, testTerminationRequest);
	CppUnit_addTest(pSuite, ProcessClientTest, testExitCodeMinusOne);
	CppUnit_addTest(pSuite, ProcessClientTest, testServerCollectedElsewhere);
	CppUnit_addTest(pSuite, ProcessClientTest, testIgnoredChildSignal);
	CppUnit_addTest(pSuite, ProcessClientTest, testEnvironmentAndDirectory);
	CppUnit_addTest(pSuite, ProcessClientTest, testClearedEnvironment);
	CppUnit_addTest(pSuite, ProcessClientTest, testOversizedLine);
	CppUnit_addTest(pSuite, ProcessClientTest, testOversizedNotification);
	CppUnit_addTest(pSuite, ProcessClientTest, testUnreadableReply);
	CppUnit_addTest(pSuite, ProcessClientTest, testTooManyValues);
	CppUnit_addTest(pSuite, ProcessClientTest, testFloodBeforeTheReply);
	CppUnit_addTest(pSuite, ProcessClientTest, testServerStopsReading);
	CppUnit_addTest(pSuite, ProcessClientTest, testCloseWhileWriting);
	CppUnit_addTest(pSuite, ProcessClientTest, testCloseEndsRequest);
	CppUnit_addTest(pSuite, ProcessClientTest, testOverlappingClose);
	CppUnit_addTest(pSuite, ProcessClientTest, testPipesAreNotInherited);
	CppUnit_addTest(pSuite, ProcessClientTest, testProcessKeepsOutputOpen);
	CppUnit_addTest(pSuite, ProcessClientTest, testCommandThatCannotRun);

	return pSuite;
}
