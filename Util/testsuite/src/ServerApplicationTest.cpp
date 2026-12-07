//
// ServerApplicationTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ServerApplicationTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Util/ServerApplication.h"
#include "Poco/AutoPtr.h"
#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_NO_FORK_EXEC) && POCO_OS != POCO_OS_ANDROID
#include "Poco/NumberFormatter.h"
#include "Poco/Path.h"
#include "Poco/Pipe.h"
#include "Poco/PipeStream.h"
#include "Poco/Process.h"
#include "Poco/StreamCopier.h"
#include "Poco/TemporaryFile.h"
#include <algorithm>
#include <chrono>
#include <csignal>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
#endif


using Poco::Util::ServerApplication;
using namespace std::string_literals;


namespace
{
	class WaitingServer: public ServerApplication
		/// Waits for the termination request at the end of main(),
		/// as a server application does.
	{
	protected:
		~WaitingServer() override = default;

		int main(const ArgVec&) override
		{
			waitForTerminationRequest();
			return EXIT_OK;
		}
	};


	class CustomWaitServer: public WaitingServer
		/// Records the wait for the termination request instead of
		/// waiting for a signal.
	{
	public:
		[[nodiscard]] bool waited() const
		{
			return _waited;
		}

	protected:
		~CustomWaitServer() override = default;

		void waitForTerminationRequest() override
		{
			_waited = true;
		}

	private:
		bool _waited = false;
	};
}


#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_NO_FORK_EXEC) && POCO_OS != POCO_OS_ANDROID
namespace
{
	[[nodiscard]] std::vector<std::string> readLines(const std::string& path)
		/// Returns the lines of the file at path, or an empty vector
		/// if the file cannot be opened.
	{
		std::vector<std::string> lines;
		std::ifstream istr(path);
		std::string line;
		while (std::getline(istr, line))
		{
			lines.push_back(line);
		}
		return lines;
	}


	[[nodiscard]] std::string daemonTestAppCommand()
		/// Returns the name of the DaemonTestApp program for the build configuration.
	{
		std::string cmd("DaemonTestApp");
#if defined(_DEBUG)
		cmd += "d";
#endif
		return cmd;
	}
}
#endif


ServerApplicationTest::ServerApplicationTest(const std::string& name): CppUnit::TestCase(name)
{
}


ServerApplicationTest::~ServerApplicationTest() = default;


void ServerApplicationTest::testOverriddenWaitForTerminationRequest()
{
	Poco::AutoPtr<CustomWaitServer> pApp = new CustomWaitServer;
	assertTrue (pApp->run(ServerApplication::ArgVec{"ServerApplicationTest"s}) == ServerApplication::EXIT_OK);
	assertTrue (pApp->waited());
}


#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_NO_FORK_EXEC) && POCO_OS != POCO_OS_ANDROID
void ServerApplicationTest::testDaemonParentSkipsExitHandlers()
{
	assertEqual ("before daemon\n"s, runDaemonTestApp({"--daemon"s}));
}


void ServerApplicationTest::testDaemonFlushesWideOutput()
{
	assertEqual ("before daemon\nwide before daemon\n"s, runDaemonTestApp({"--wide-output"s, "--daemon"s}));
}


void ServerApplicationTest::testSignalTakesDefaultAction()
{
	Poco::TemporaryFile marker;
	Poco::Process::Args args{"--raise-sigsys"s, Poco::Path(marker.path()).absolute().toString()};
	// Keeps the output of the helper out of the test output.
	Poco::Pipe outPipe;
	Poco::ProcessHandle ph = Poco::Process::launch(daemonTestAppCommand(), args, nullptr, &outPipe, nullptr);
	// ProcessHandle::wait() returns 256 plus the number of the signal that ended the process.
	assertEqual (256 + SIGSYS, ph.wait());
}


std::string ServerApplicationTest::runDaemonTestApp(const std::vector<std::string>& options)
{
	static constexpr auto DAEMON_EXIT_TIMEOUT = std::chrono::seconds(10);
	static constexpr auto POLL_INTERVAL = std::chrono::milliseconds(10);

	Poco::TemporaryFile marker;
	const std::string markerPath = Poco::Path(marker.path()).absolute().toString();
	Poco::Process::Args args(options);
	args.push_back(markerPath);
	Poco::Pipe outPipe;
	Poco::ProcessHandle ph = Poco::Process::launch(daemonTestAppCommand(), args, nullptr, &outPipe, nullptr);
	Poco::PipeInputStream istr(outPipe);
	std::string output;
	Poco::StreamCopier::copyToString(istr, output);
	const int rc = ph.wait();
	if (rc != 0)
	{
		failmsg("DaemonTestApp did not start or failed, exit code " + Poco::NumberFormatter::format(rc));
	}
	const std::string parentPid = Poco::NumberFormatter::format(ph.id());

	// The daemon appends its own process ID when it exits. Wait for it, so that
	// it does not create the marker again after the test removed it.
	std::vector<std::string> markerPids;
	bool daemonExited = false;
	const auto deadline = std::chrono::steady_clock::now() + DAEMON_EXIT_TIMEOUT;
	while (!daemonExited && std::chrono::steady_clock::now() < deadline)
	{
		markerPids = readLines(markerPath);
		daemonExited = std::any_of(markerPids.begin(), markerPids.end(),
			[&parentPid](const std::string& pid) { return pid != parentPid; });
		if (!daemonExited) std::this_thread::sleep_for(POLL_INTERVAL);
	}

	assertTrue (daemonExited);
	assertEqual (1, markerPids.size());
	return output;
}
#endif


void ServerApplicationTest::setUp()
{
}


void ServerApplicationTest::tearDown()
{
}


CppUnit::Test* ServerApplicationTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ServerApplicationTest");

	CppUnit_addTest(pSuite, ServerApplicationTest, testOverriddenWaitForTerminationRequest);
#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_NO_FORK_EXEC) && POCO_OS != POCO_OS_ANDROID
	CppUnit_addTest(pSuite, ServerApplicationTest, testDaemonParentSkipsExitHandlers);
	CppUnit_addTest(pSuite, ServerApplicationTest, testDaemonFlushesWideOutput);
	CppUnit_addTest(pSuite, ServerApplicationTest, testSignalTakesDefaultAction);
#endif

	return pSuite;
}
