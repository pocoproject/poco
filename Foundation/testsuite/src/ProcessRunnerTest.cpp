//
// ProcessRunnerTest.cpp
//
// Copyright (c) 2023, Applied Informatics Software Engineering GmbH.
// Aleph ONE Software Engineering LLC,
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ProcessRunnerTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/PIDFile.h"
#include "Poco/Format.h"
#include "Poco/Path.h"
#include "Poco/File.h"
#include "Poco/FileStream.h"
#include "Poco/ProcessOptions.h"
#include "Poco/Process.h"
#include "Poco/Environment.h"
#include "Poco/Event.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Timespan.h"
#if defined(POCO_OS_FAMILY_WINDOWS)
#include "Poco/UnWindows.h"
#include <direct.h>
#else
#include <pthread.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <vector>


namespace
{
	constexpr int WAIT_TIMEOUT_MS = 30000;
	constexpr int POLL_INTERVAL_MS = 10;

	// The exit code of a process that Process::kill() has ended.
#if defined(POCO_OS_FAMILY_WINDOWS)
	constexpr int KILLED = 0;
#else
	constexpr int KILLED = 256 + SIGKILL;
#endif


	[[nodiscard]] std::string testApp()
	{
#if defined(_DEBUG)
		return "TestAppd";
#else
		return "TestApp";
#endif
	}


	// What a thread that has ended keeps until it is joined, where this can be
	// measured: a handle on Windows, the address space of its stack on Linux.


	[[nodiscard]] Poco::Int64 usedThreadResources()
		/// Returns the amount that this process uses.
	{
#if defined(POCO_OS_FAMILY_WINDOWS)
		DWORD handles = 0;
		if (!::GetProcessHandleCount(::GetCurrentProcess(), &handles)) throw Poco::SystemException("GetProcessHandleCount()");
		return handles;
#elif (POCO_OS == POCO_OS_LINUX) && !defined(POCO_EMSCRIPTEN)
		std::ifstream statm("/proc/self/statm");
		Poco::Int64 pages = 0;
		statm >> pages;
		return pages*::sysconf(_SC_PAGESIZE);
#else
		return 0;
#endif
	}


	[[nodiscard]] Poco::Int64 resourcesOfOneThread()
		/// Returns the amount that one thread keeps.
	{
#if (POCO_OS == POCO_OS_LINUX) && !defined(POCO_EMSCRIPTEN)
		pthread_attr_t attributes;
		std::size_t stackSize = 0;
		::pthread_attr_init(&attributes);
		::pthread_attr_getstacksize(&attributes, &stackSize);
		::pthread_attr_destroy(&attributes);
		return static_cast<Poco::Int64>(stackSize);
#else
		return 1;
#endif
	}


	[[nodiscard]] int changeDir(const char* path)
	{
#if defined(POCO_OS_FAMILY_WINDOWS)
		return _chdir(path);
#else
		return chdir(path);
#endif
	}


#if defined(POCO_OS_FAMILY_UNIX) && (POCO_OS != POCO_OS_ANDROID) && (POCO_OS != POCO_OS_QNX)
	// Process::launch() calls fork(). The system calls these functions in the
	// same thread: before fork(), and in the parent before fork() returns.
	std::function<void()> beforeFork;
	std::function<void()> afterFork;


	void setForkHooks(const std::function<void()>& before, const std::function<void()>& after)
	{
		static const int rc = ::pthread_atfork([] { if (beforeFork != nullptr) beforeFork(); }, [] { if (afterFork != nullptr) afterFork(); }, nullptr);
		if (rc != 0) throw Poco::SystemException("pthread_atfork()", rc);
		beforeFork = before;
		afterFork = after;
	}
#endif
}


using namespace Poco;


ProcessRunnerTest::ProcessRunnerTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


ProcessRunnerTest::~ProcessRunnerTest() = default;


void ProcessRunnerTest::testPIDFile()
{
	std::string pidFile = Path::tempHome() + "test.pid";

	{
		PIDFile f;
		assertTrue (f.getName().empty());
		assertTrue (f.getPID() == PIDFile::INVALID_PID);
		assertFalse (File(pidFile).exists());

		f.setName(pidFile);
		assertTrue (f.getName() == pidFile);
		assertTrue (f.getPID() != PIDFile::INVALID_PID);
		assertTrue (File(pidFile).exists());
	}
	assertFalse (File(pidFile).exists());

	{
		PIDFile f(pidFile);
		std::string pf = pidFile;

		assertTrue (f.getName() == pf);
		assertTrue (File(pf).exists());
		assertTrue (f.getPID() != PIDFile::INVALID_PID);

		assertTrue (f.exists());
	}
	assertFalse (File(pidFile).exists());

	{
		PIDFile f(pidFile);
		assertTrue (f.getName() == pidFile);
		assertTrue (File(pidFile).exists());
		assertTrue (f.getPID() != PIDFile::INVALID_PID);

		assertTrue (f.exists());
	}
	assertFalse (File(pidFile).exists());

	{
		PIDFile f(pidFile, false);
		std::string pf = pidFile;

		assertTrue (f.getName() == pf);
		assertTrue (!File(pf).exists());
		assertTrue (f.getPID() == PIDFile::INVALID_PID);

		f.create();
		assertTrue (f.exists());
	}
	assertFalse (File(pidFile).exists());
}


void ProcessRunnerTest::testProcessRunner()
{
	std::string name("TestApp");
	std::string cmd;
#if defined(_DEBUG)
	name += "d";
#endif

#if defined(POCO_OS_FAMILY_UNIX)
	cmd += name;
#else
	cmd = name;
#endif

	// non-auto start, no PID
	{
		std::vector<std::string> args;
		char c = Path::separator();
		std::string pidFile = Poco::format("run%c%s.pid", c, name);
		args.push_back(std::string("--pidfile=").append(pidFile));
		ProcessRunner pr(cmd, args, "", ProcessRunner::NO_OUT, 10, false);
		assertTrue (pr.cmdLine() == cmdLine(cmd, args));
		assertFalse (pr.running());
		pr.start();

		Stopwatch sw; sw.start();
		while (!pr.running())
			checkTimeout(sw, "Waiting for process to start", 1000, __LINE__);

		assertTrue (pr.running());
		try
		{
			pr.start();
			fail("It should not be possible to start a started process.");
		}
		catch(const Poco::InvalidAccessException&) {}
		pr.stop();
		sw.restart();
		while (pr.running())
			checkTimeout(sw, "Waiting for process to stop", 1000, __LINE__);
		assertFalse (pr.running());
		pr.start();
		while (!pr.running())
			checkTimeout(sw, "Waiting for process to start", 1000, __LINE__);
		assertTrue (pr.running());
		pr.stop();
		pr.stop(); // second stop() should be silent no-op
	}

	// non-auto start with PID
	{
		std::vector<std::string> args;
		char c = Path::separator();
		std::string pidFile = Poco::format("run%c%s.pid", c, name);
		args.push_back(std::string("--pidfile=").append(pidFile));
		ProcessRunner pr(cmd, args, "", ProcessRunner::NO_OUT, 10, false);
		assertTrue (pr.cmdLine() == cmdLine(cmd, args));
		assertFalse (pr.running());
		pr.start();
		Stopwatch sw; sw.start();
		while (!pr.running())
			checkTimeout(sw, "Waiting for process to start", 1000, __LINE__);
		assertTrue (pr.running());
		try
		{
			pr.start();
			fail("It should not be possible to start a started process.");
		}
		catch(const Poco::InvalidAccessException&) {}
		pr.stop();
		sw.restart();
		while (pr.running())
			checkTimeout(sw, "Waiting for process to stop", 1000, __LINE__);
		assertFalse (pr.running());
		pr.start();
		while (!pr.running())
			checkTimeout(sw, "Waiting for process to start", 1000, __LINE__);
		assertTrue (pr.running());
		pr.stop();
		pr.stop(); // second stop() should be silent no-op
	}

	// autodetect PID file from the long command line argument
	{
		std::vector<std::string> args;
		char c = Path::separator();
		std::string pidFile = Poco::format("run%c%s.pid", c, name);
		args.push_back(std::string("--pidfile=").append(pidFile));
		{
			ProcessRunner pr(cmd, args);
			assertTrue (pr.cmdLine() == cmdLine(cmd, args));
			assertTrue (pr.pidFile() == PIDFile::getFileName(pidFile));
			assertTrue (File(pidFile).exists());
			assertTrue (PIDFile::contains(pidFile, pr.pid()));
		}
		assertTrue (!File(pidFile).exists());
	}

	// autodetect PID file from the short command line argument
	{
		std::vector<std::string> args;
		char c = Path::separator();
		std::string pidFile = Poco::format("run%c%s.pid", c, name);
		args.push_back(std::string("-p=").append(pidFile));
		{
			ProcessRunner pr(cmd, args, PIDFile::getFileName(pidFile));
			assertTrue (pr.cmdLine() == cmdLine(cmd, args));
			assertTrue (pr.pidFile() == pidFile);
			assertTrue (File(pidFile).exists());
			assertTrue (PIDFile::contains(pidFile, pr.pid()));
		}
		assertTrue (!File(pidFile).exists());
	}

	// ProcessRunner should NOT autodetect PID from command line args
	// if argument formats list is empty
	{
		std::vector<std::string> args;
		char c = Path::separator();
		std::string pidFile = Poco::format("run%c%s.pid", c, name);
		args.push_back(std::string("--pidfile=").append(pidFile));
		{
			ProcessRunner pr(cmd, args, "", ProcessRunner::NO_OUT, 10, true, {});
			assertTrue (pr.cmdLine() == cmdLine(cmd, args));
			assertTrue (pr.pidFile().empty()); // ProcessRunner has no PID file

			PIDFile::getFileName(pidFile);
			Stopwatch sw; sw.start();
			while (!PIDFile::contains(pidFile, pr.pid()))
				checkTimeout(sw, "Waiting for PID file to contain expected PID", 5000, __LINE__);

			assertTrue (PIDFile::contains(pidFile, pr.pid()));
		}
		assertTrue (!File(pidFile).exists());
	}

	{
		std::vector<std::string> args;
		char c = Path::separator();
		std::string pidFile = Poco::format("run%c%s.pid", c, name);
		args.push_back(std::string("-p=").append(pidFile));
		{
			ProcessRunner pr(cmd, args, "", ProcessRunner::NO_OUT, 10, true, {});
			assertTrue (pr.cmdLine() == cmdLine(cmd, args));
			assertTrue (pr.pidFile().empty()); // ProcessRunner has no PID file

			PIDFile::getFileName(pidFile);
			Stopwatch sw; sw.start();
			while (!PIDFile::contains(pidFile, pr.pid()))
				checkTimeout(sw, "Waiting for PID file to contain expected PID", 5000, __LINE__);

			assertTrue (PIDFile::contains(pidFile, pr.pid()));
		}
		assertTrue (!File(pidFile).exists());
	}

	// no PID file created at all
	{
		std::vector<std::string> args;
		char c = Path::separator();
		std::string pidFile = Poco::format("run%c%s.pid", c, name);
		{
			ProcessRunner pr(cmd, args);
			assertTrue (pr.cmdLine() == cmdLine(cmd, args));
			assertTrue (pr.pidFile().empty());

			Thread::sleep(500);

			assertTrue (!File(pidFile).exists());
			assertTrue (!PIDFile::contains(pidFile, pr.pid()));
		}
		assertTrue (!File(pidFile).exists());
	}

	// non-existent executable with no PID file created
	{
		std::string missingCmd = "nonexistent_123-xyz";
		std::vector<std::string> args;
		char c = Path::separator();
		std::string pidFile = Poco::format("run%c%s.pid", c, name);
		{
			std::unique_ptr<ProcessRunner> pr;
			try
			{
				pr = std::make_unique<ProcessRunner>(missingCmd, args);
				failmsg("ProcessRunner should throw an exception.");
			} catch(const Poco::FileException&) {}
		}
		assertTrue (!File(pidFile).exists());
	}

	// non-existent executable with PID file created
	{
		std::string missingCmd = "nonexistent_123-xyz";
		std::vector<std::string> args;
		char c = Path::separator();
		std::string pidFile = Poco::format("run%c%s.pid", c, name);
		args.push_back(std::string("-p=").append(pidFile));
		{
			std::unique_ptr<ProcessRunner> pr;
			try
			{
				pr = std::make_unique<ProcessRunner>(missingCmd, args);
				failmsg("ProcessRunner should throw an exception.");
			} catch(const Poco::FileException&) {}
		}
		assertTrue (!File(pidFile).exists());
	}

#if defined(POCO_OS_FAMILY_UNIX)
	// start process launching multiple threads
	{
		std::vector<std::string> args;
		char c = Path::separator();
		std::string pidFile = Poco::format("run%c%s.pid", c, name);
		args.push_back(std::string("--pidfile=").append(pidFile));
		args.push_back(std::string("--launch-thread"));
		ProcessRunner pr(cmd, args, "", ProcessRunner::NO_OUT, 10, false);
		assertTrue (pr.cmdLine() == cmdLine(cmd, args));
		assertFalse (pr.running());
		pr.start();
		Stopwatch sw; sw.start();
		while (!pr.running())
			checkTimeout(sw, "Waiting for process to start", 1000, __LINE__);
		assertTrue (pr.running());
		try
		{
			pr.start();
			fail("It should not be possible to start a started process.");
		}
		catch(const Poco::InvalidAccessException&) {}
		pr.stop();
		sw.restart();
		while (pr.running())
			checkTimeout(sw, "Waiting for process to stop", 1000, __LINE__);
		assertFalse (pr.running());
		assertEqual (pr.result(), 0);
	}
#endif
}


void ProcessRunnerTest::testKillTree()
{
#if POCO_OS != POCO_OS_ANDROID
	std::string name("TestApp");
	std::string cmd;
#if defined(_DEBUG)
	name += "d";
#endif

#if defined(POCO_OS_FAMILY_UNIX)
	cmd += name;
#else
	cmd = name;
#endif

	std::vector<std::string> args;
	char c = Path::separator();
	std::string pidFile = Poco::format("run%c%s.pid", c, name);
	args.push_back(std::string("--pidfile=").append(pidFile));
	ProcessRunner pr(cmd, args, "", ProcessRunner::NO_OUT | PROCESS_KILL_TREE, 10, false);
	assertFalse (pr.running());
	pr.start();
	Stopwatch sw; sw.start();
	while (!pr.running())
		checkTimeout(sw, "Waiting for process to start", 1000, __LINE__);
	assertTrue (pr.running());

	ProcessRunner::PID pid = pr.pid();
	assertTrue (pid > 0);

	pr.stop();
	sw.restart();
	while (pr.running())
		checkTimeout(sw, "Waiting for process to stop", 1000, __LINE__);
	assertFalse (pr.running());
	assertEqual (pr.result(), 0);
	assertTrue (pr.error().empty());

	// Verify process is actually gone
	assertFalse (Process::isRunning(pid));
#endif
}


void ProcessRunnerTest::testKillTreeWithChild()
{
#if POCO_OS != POCO_OS_ANDROID
	std::string name("TestApp");
	std::string cmd;
#if defined(_DEBUG)
	name += "d";
#endif

#if defined(POCO_OS_FAMILY_UNIX)
	cmd += name;
#else
	cmd = name;
#endif

	std::vector<std::string> args;
	char c = Path::separator();
	std::string pidFile = Poco::format("run%c%s.pid", c, name);
	std::string childPidFile = Poco::format("run%c%s-child.pid", c, name);
	args.push_back(std::string("--pidfile=").append(pidFile));
	args.push_back(std::string("--spawn-child=").append(childPidFile));

	// A child PID file left by an earlier run would end the wait for the
	// child PID at once, with the PID of a process that is gone.
	File cf(childPidFile);
	if (cf.exists()) cf.remove();

	{
		ProcessRunner pr(cmd, args, "", ProcessRunner::NO_OUT | PROCESS_KILL_TREE, 10, false);
		assertFalse (pr.running());
		pr.start();
		Stopwatch sw; sw.start();
		while (!pr.running())
			checkTimeout(sw, "Waiting for process to start", 1000, __LINE__);
		assertTrue (pr.running());

		// Wait for the child PID; the child creates its PID file before
		// it writes the PID into it, so the file can be empty at first.
		ProcessRunner::PID childPid = 0;
		sw.restart();
		while (childPid == 0)
		{
			checkTimeout(sw, "Waiting for child PID", 5000, __LINE__);
			if (File(childPidFile).exists())
			{
				FileInputStream fis(childPidFile);
				fis >> childPid;
			}
		}
		assertTrue (childPid > 0);
		assertTrue (Process::isRunning(childPid));

		ProcessRunner::PID parentPid = pr.pid();
		assertTrue (parentPid > 0);

		// Stop with PROCESS_KILL_TREE - should kill both parent and child
		pr.stop();
		sw.restart();
		while (pr.running())
			checkTimeout(sw, "Waiting for process to stop", 2000, __LINE__);
		assertFalse (pr.running());
		assertTrue (pr.error().empty());

		// Both parent and child should be gone
		assertFalse (Process::isRunning(parentPid));

		// Give a moment for child to fully exit
		Thread::sleep(100);
		assertFalse (Process::isRunning(childPid));
	}

	// PID files should be cleaned up
	// (parent's PID file is managed by ProcessRunner,
	//  child's PID file is managed by child's PIDFile RAII)
	assertFalse (File(pidFile).exists());
	// Child PID file may still exist if child was killed before PIDFile destructor ran
	if (cf.exists()) cf.remove();
#endif
}


void ProcessRunnerTest::testPathResolution()
{
	std::string name("TestApp");
#if defined(_DEBUG)
	name += "d";
#endif

	// Find the TestApp binary directory (same locations the other tests use)
	std::string cmdDir;
	Path selfDir(Path(Path::self()).makeParent());
	if (File(Path(selfDir, name)).exists())
		cmdDir = selfDir.toString();
	else if (File(Path(Path::current(), name)).exists())
		cmdDir = Path::current();
	else
		cmdDir = selfDir.toString();

	std::string savedPath = Environment::get("PATH", "");
	Environment::set("PATH", cmdDir + Path::pathSeparator() + savedPath);

	std::string savedCwd = Path::current();
	std::string tmpDir = TemporaryFile::tempName() + Path::separator();
	File(tmpDir).createDirectories();

	try
	{
		// bare command name found via PATH should resolve and run
		{
			assertEqual (0, changeDir(tmpDir.c_str()));
			ProcessRunner pr(name, {}, "", ProcessRunner::NO_OUT, 10, false, {});
			pr.start();
			Stopwatch sw; sw.start();
			while (pr.running())
				checkTimeout(sw, "Waiting for process to finish", 2000, __LINE__);
			assertEqual (0, pr.result());
		}

		// a directory with the same name as the command in CWD must not
		// shadow the real executable on PATH
		{
			File(tmpDir + name).createDirectories();
			assertEqual (0, changeDir(tmpDir.c_str()));
			ProcessRunner pr(name, {}, "", ProcessRunner::NO_OUT, 10, false, {});
			pr.start();
			Stopwatch sw; sw.start();
			while (pr.running())
				checkTimeout(sw, "Waiting for process to finish", 2000, __LINE__);
			assertEqual (0, pr.result());
		}
	}
	catch (...)
	{
		// Report the original failure, not a failure to restore the directory.
		static_cast<void>(changeDir(savedCwd.c_str()));
		Environment::set("PATH", savedPath);
		File(tmpDir).remove(true);
		throw;
	}
	const int restored = changeDir(savedCwd.c_str());
	Environment::set("PATH", savedPath);
	File(tmpDir).remove(true);
	assertEqual (0, restored);
}


void ProcessRunnerTest::testFailedStartJoinsMonitorThread()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// Regression for a heap-use-after-free on a FAILED start of a heap-allocated
	// ProcessRunner. start() launches the monitor thread (run()), the child then
	// exits, and start() throws while waiting for the PID file. The cleanup
	// handler called Process::kill() on the already-exited child - which throws
	// NotFoundException (ESRCH) - and that exception skipped _t.join(); the
	// throwing constructor's storage was then reclaimed by operator delete while
	// run() was still writing to its members. We loop to exercise the
	// failed-start cleanup path under sanitizers; with the join guaranteed, this
	// runs clean. Unix-only: the trigger relies on kill() throwing on ESRCH for
	// an already-dead PID.
	std::string name("TestApp");
#if defined(_DEBUG)
	name += "d";
#endif
	const std::string cmd = name;

	const std::string pidFile = Path::tempHome() + "pr-failed-start.pid";
	{
		File pf(pidFile);
		if (pf.exists()) pf.remove();
	}

	for (int i = 0; i < 50; ++i)
	{
		// A single unrecognized argument makes TestApp exit immediately with a
		// non-zero code (it returns argc - 1) and never writes pidFile, so the
		// monitor thread starts, the child dies, and start() throws while waiting
		// for the PID file - the exact failed-start cleanup path.
		std::vector<std::string> args;
		args.push_back("--exit-nonzero");
		std::unique_ptr<ProcessRunner> pr;
		try
		{
			pr = std::make_unique<ProcessRunner>(cmd, args, pidFile,
				ProcessRunner::NO_OUT, 5 /* timeout, seconds */);
			failmsg("ProcessRunner should have failed to start: the child exits "
				"non-zero before the PID file appears.");
		}
		catch (const Poco::Exception&)
		{
			// expected: start() throws (RuntimeException / TimeoutException).
		}
	}

	assertFalse (File(pidFile).exists());
#endif
}


std::string ProcessRunnerTest::cmdLine(const std::string& cmd, const ProcessRunner::Args& args)
{
	std::string cmdL = cmd + ' ';
	auto it = args.begin();
	auto end = args.end();
	for (; it != end;)
	{
		cmdL.append(*it);
		if (++it == end) break;
		cmdL.append(1, ' ');
	}
	return cmdL;
}


void ProcessRunnerTest::checkTimeout(const Stopwatch& sw, const std::string& msg, int timeoutMS, LineNumber line)
{
	if (sw.elapsedSeconds()*1000 > timeoutMS)
	{
		throw Poco::TimeoutException(
			Poco::format("ProcessRunner::checkTimeout(): %s, line: %d", msg, line));
	}
	Thread::sleep(10);
}


void ProcessRunnerTest::testStopNewGroup()
{
#if POCO_OS != POCO_OS_ANDROID
	std::string name("TestApp");
	std::string cmd;
#if defined(_DEBUG)
	name += "d";
#endif

#if defined(POCO_OS_FAMILY_UNIX)
	cmd += name;
#else
	cmd = name;
#endif

	// stop() asks a console program in a process group of its own to end
	// before it kills it: the program ends by itself, with its exit code.
	const std::string ready = Poco::TemporaryFile::tempName();
	std::vector<std::string> args;
	args.push_back("-wait-break");
	args.push_back(ready);
	ProcessRunner pr(cmd, args, "", ProcessRunner::NO_OUT | PROCESS_NEW_GROUP, 10, false, {});
	pr.start();
	Stopwatch sw; sw.start();
	while (!File(ready).exists())
		checkTimeout(sw, "Waiting for the process to wait for the request to end", 30000, __LINE__);

	pr.stop();
	sw.restart();
	while (pr.running())
		checkTimeout(sw, "Waiting for process to stop", 30000, __LINE__);
	assertEqual (42, pr.result());
	File(ready).remove();
#endif
}


void ProcessRunnerTest::testStopJoinsThreadOfEndedProcess()
{
#if POCO_OS != POCO_OS_ANDROID
	constexpr int RESTARTS = 20;

	ProcessRunner pr(testApp(), {}, "", ProcessRunner::NO_OUT, 10, false, {});
	const auto restart = [this, &pr]
	{
		pr.start();
		assertTrue (CppUnit::waitForCondition([&pr] { return !pr.running(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS));
		pr.stop();
	};

	restart();
	const Poco::Int64 used = usedThreadResources();
	for (int i = 0; i < RESTARTS; ++i) restart();
	assertTrue (usedThreadResources() - used < RESTARTS/2*resourcesOfOneThread());
	assertEqual (RESTARTS + 1, pr.runCount());
#endif
}


void ProcessRunnerTest::testStopWhenProcessEnds()
{
#if defined(POCO_OS_FAMILY_UNIX) && (POCO_OS != POCO_OS_ANDROID)
	constexpr int ROUNDS = 50;

	const auto stopWhen = [this](int options, const auto& hasEnded)
	{
		const TemporaryFile ready;
		ProcessRunner pr(testApp(), {"-wait-break", ready.path()}, "", options, 10, false, {});
		for (int i = 0; i < ROUNDS; ++i)
		{
			pr.start();
			const ProcessRunner::PID pid = pr.pid();
			assertTrue (pid > 0);
			Process::kill(pid);
			Stopwatch sw; sw.start();
			while (!hasEnded(pid) && sw.elapsed() < WAIT_TIMEOUT_MS*Timespan::MILLISECONDS) {}
			pr.stop();
			assertFalse (pr.running());
		}
	};

	// Once the PID is gone, the ProcessRunner still has it for a moment.
	stopWhen(ProcessRunner::NO_OUT, [](ProcessRunner::PID pid) { return ::kill(pid, 0) != 0; });
	// The same for its group. macOS reports an error for it as soon as the process begins to end.
	stopWhen(ProcessRunner::NO_OUT | PROCESS_KILL_TREE, [](ProcessRunner::PID pid) { return ::kill(-pid, 0) != 0; });
#endif
}


void ProcessRunnerTest::testStartAfterFailedStart()
{
	ProcessRunner pr("nonexistent_123-xyz", {}, "", ProcessRunner::NO_OUT, 10, false);
	for (int i = 0; i < 2; ++i)
	{
		try
		{
			pr.start();
			failmsg("ProcessRunner should throw an exception.");
		}
		catch (const Poco::FileNotFoundException&)
		{
		}
	}
}


void ProcessRunnerTest::testStartAfterFailedRun()
{
#if defined(POCO_OS_FAMILY_UNIX) && (POCO_OS != POCO_OS_ANDROID)
	// The process ends without a PID file until the other file exists.
	TemporaryFile ready;
	TemporaryFile pidFile;
	const std::string script = "test -e '" + ready.path() + "' || exit 1; echo $$ > '" + pidFile.path() + "'; exec sleep 20";
	ProcessRunner pr("/bin/sh", {"-c", script}, pidFile.path(), ProcessRunner::NO_OUT, 10, false);
	try
	{
		pr.start();
		failmsg("ProcessRunner should throw an exception.");
	}
	catch (const Poco::RuntimeException&)
	{
	}
	assertFalse (pr.error().empty());

	assertTrue (ready.createFile());
	pr.start();
	assertTrue (pr.running());
	assertTrue (pr.error().empty());
	pidFile.remove();
	pr.stop();
#endif
}


void ProcessRunnerTest::testErrorIsCopy()
{
#if POCO_OS != POCO_OS_ANDROID
	const TemporaryFile ready;
	ProcessRunner pr(testApp(), {"-wait-break", ready.path()}, "", ProcessRunner::NO_OUT | PROCESS_NEW_GROUP, 10, false, {});
	pr.start();
	assertTrue (CppUnit::waitForCondition([&ready] { return ready.exists(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS));
	Process::requestTermination(pr.pid(), PROCESS_NEW_GROUP);
	assertTrue (CppUnit::waitForCondition([&pr] { return !pr.running(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS));
	const std::string& error = pr.error();
	assertFalse (error.empty());
	pr.stop();
	assertFalse (error.empty());
	assertTrue (pr.error().empty());
#endif
}


void ProcessRunnerTest::testResultOfNewRun()
{
#if POCO_OS != POCO_OS_ANDROID
	const TemporaryFile ready;
	ProcessRunner pr(testApp(), {"-wait-break", ready.path()}, "", ProcessRunner::NO_OUT | PROCESS_NEW_GROUP, 10, false, {});
	assertEqual (-1, pr.result());
	for (int i = 0; i < 2; ++i)
	{
		pr.start();
		assertTrue (CppUnit::waitForCondition([&ready] { return ready.exists(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS));
		assertEqual (-1, pr.result());
		pr.stop();
		assertEqual (42, pr.result());
		File(ready.path()).remove();
	}
#endif
}


void ProcessRunnerTest::testResultOfFailedStart()
{
#if defined(POCO_OS_FAMILY_UNIX) && (POCO_OS != POCO_OS_ANDROID)
	TemporaryFile command;
	File(File(testApp()).getExecutablePath()).linkTo(command.path());
	const TemporaryFile ready;
	ProcessRunner pr(command.path(), {"-wait-break", ready.path()}, "", ProcessRunner::NO_OUT, 10, false, {});
	pr.start();
	assertTrue (CppUnit::waitForCondition([&ready] { return ready.exists(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS));
	pr.stop();
	assertEqual (42, pr.result());

	command.remove();
	try
	{
		pr.start();
		failmsg("ProcessRunner should throw an exception.");
	}
	catch (const Poco::FileNotFoundException&)
	{
	}
	assertEqual (-1, pr.result());
#endif
}


void ProcessRunnerTest::testSlowLaunch()
{
	checkSlowLaunch("echo $$ > \"$0\"; exec sleep 60", ProcessRunner::NO_OUT, 1);
}


void ProcessRunnerTest::testSlowLaunchOfTree()
{
	checkSlowLaunch("sleep 60 & echo $$ $! > \"$0\"; wait", ProcessRunner::NO_OUT | PROCESS_KILL_TREE, 2);
}


void ProcessRunnerTest::checkSlowLaunch([[maybe_unused]] const std::string& script, [[maybe_unused]] int options, [[maybe_unused]] std::size_t processes)
{
#if defined(POCO_OS_FAMILY_UNIX) && (POCO_OS != POCO_OS_ANDROID) && (POCO_OS != POCO_OS_QNX)
	// With a timeout of 0, start() gives up after one second.
	constexpr long LAUNCH_MS = 4000;

	const TemporaryFile pidsFile;
	const auto readPIDs = [&pidsFile]
	{
		std::ifstream istr(pidsFile.path());
		return std::vector<ProcessRunner::PID>(std::istream_iterator<ProcessRunner::PID>(istr), {});
	};
	setForkHooks(nullptr, [&]
	{
		Thread::sleep(LAUNCH_MS);
		CppUnit::waitForCondition([&] { return readPIDs().size() == processes; }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS);
	});
	ProcessRunner pr("/bin/sh", {"-c", script, pidsFile.path()}, "", options, 0, false, {});
	try
	{
		pr.start();
		failmsg("ProcessRunner should throw an exception.");
	}
	catch (const Poco::TimeoutException&)
	{
	}
	assertEqual (KILLED, pr.result());
	const std::vector<ProcessRunner::PID> pids = readPIDs();
	assertEqual (processes, pids.size());
	for (const auto pid: pids)
	{
		assertTrue (CppUnit::waitForCondition([pid] { return !Process::isRunning(pid); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS));
	}
	pr.stop();
	assertFalse (pr.running());
#endif
}


void ProcessRunnerTest::testStartAfterFailedLaunch()
{
	// The command passes the checks of start(), but no process can be created.
#if defined(POCO_OS_FAMILY_WINDOWS)
	// It is a directory, because Windows may show an error box for a file that
	// is no program.
	const std::string command = TemporaryFile::tempName() + ".exe";
	TemporaryFile::registerForDeletion(command);
	assertTrue (File(command).createDirectory());
	ProcessRunner pr(command, {}, "", ProcessRunner::NO_OUT, 10, false, {});
	checkFailedLaunch(pr);
#elif (POCO_OS != POCO_OS_ANDROID) && (POCO_OS != POCO_OS_QNX) && defined(RLIMIT_NPROC)
	struct rlimit limit{};
	assertEqual (0, ::getrlimit(RLIMIT_NPROC, &limit));
	const auto setLimit = [](rlim_t processes)
	{
		// macOS also lowers the hard limit here, so that the first one
		// cannot be set again.
		struct rlimit current{};
		::getrlimit(RLIMIT_NPROC, &current);
		current.rlim_cur = processes;
		::setrlimit(RLIMIT_NPROC, &current);
	};
	const auto canFork = []
	{
		const pid_t pid = ::fork();
		if (pid == 0) ::_exit(0);
		if (pid > 0) ::waitpid(pid, nullptr, 0);
		return pid > 0;
	};

	// A good run before: start() must not take its launch for the next one.
	ProcessRunner pr(testApp(), {}, "", ProcessRunner::NO_OUT, 10, false, {});
	pr.start();
	pr.stop();
	setForkHooks([&setLimit] { setLimit(1); }, [&setLimit, &limit] { setLimit(limit.rlim_cur); });
	if (canFork())
		warnmsg("RLIMIT_NPROC does not hold for this user, skipping the failed launch");
	else
		checkFailedLaunch(pr);
	setForkHooks(nullptr, nullptr);
	pr.start();
	pr.stop();
#endif
}


void ProcessRunnerTest::checkFailedLaunch(ProcessRunner& pr)
{
	constexpr int RUNS = 20;

	for (int i = 0; i < RUNS; ++i)
	{
		try
		{
			pr.start();
			failmsg("ProcessRunner should throw an exception.");
		}
		catch (const Poco::RuntimeException& exc)
		{
			assertMessageEqual (pr.error(), exc.message());
		}
		assertFalse (pr.error().empty());
		assertEqual (-1, pr.result());
	}
}


void ProcessRunnerTest::testShortRun()
{
#if POCO_OS != POCO_OS_ANDROID
	// The process has usually ended with an error before start() looks for it.
	constexpr int RUNS = 20;

#if defined(POCO_OS_FAMILY_WINDOWS)
	ProcessRunner pr(testApp(), {"--exit-nonzero"}, "", ProcessRunner::NO_OUT, 10, false, {});
#else
	ProcessRunner pr("/bin/sh", {"-c", "exit 1"}, "", ProcessRunner::NO_OUT, 10, false, {});
#endif
	for (int i = 0; i < RUNS; ++i)
	{
		pr.start();
		assertTrue (CppUnit::waitForCondition([&pr] { return !pr.running(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS));
		assertEqual (1, pr.result());
		pr.stop();
	}
#endif
}


void ProcessRunnerTest::testStopKillsAfterTimeout()
{
#if POCO_OS != POCO_OS_ANDROID
	// The process does not react to the request to end.
	for (const int options: {ProcessRunner::NO_OUT, ProcessRunner::NO_OUT | PROCESS_KILL_TREE})
	{
		const TemporaryFile ready;
#if defined(POCO_OS_FAMILY_WINDOWS)
		ProcessRunner pr(testApp(), {"-wait-break", ready.path()}, "", options, 1, false, {});
#else
		// With PROCESS_KILL_TREE, there is a second process to kill.
		const std::string wait = (options & PROCESS_KILL_TREE) ? "sleep 60 & echo > \"$0\"; wait" : "echo > \"$0\"; exec sleep 60";
		ProcessRunner pr("/bin/sh", {"-c", "trap '' INT; " + wait, ready.path()}, "", options, 1, false, {});
#endif
		pr.start();
		assertTrue (CppUnit::waitForCondition([&ready] { return ready.exists(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS));
		const ProcessRunner::PID pid = pr.pid();
		pr.stop();
		assertFalse (Process::isRunning(pid));
		assertEqual (KILLED, pr.result());
	}
#endif
}


void ProcessRunnerTest::testStopAfterExitWithCodeStillActive()
{
	// On Windows, a running process has the exit code 259 (STILL_ACTIVE), and
	// so has one that ended with it, as long as a handle of it is open.
#if defined(POCO_OS_FAMILY_WINDOWS)
	const TemporaryFile ready;
	ProcessRunner pr(testApp(), {"-wait-break", ready.path(), std::to_string(STILL_ACTIVE)}, "", ProcessRunner::NO_OUT | PROCESS_NEW_GROUP, 10, false, {});
	pr.start();
	assertTrue (CppUnit::waitForCondition([&ready] { return ready.exists(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS));
	const std::unique_ptr<void, decltype(&::CloseHandle)> pProcess(::OpenProcess(SYNCHRONIZE, FALSE, pr.pid()), &::CloseHandle);
	assertTrue (pProcess != nullptr);
	pr.stop();
	assertEqual (static_cast<int>(STILL_ACTIVE), pr.result());
#endif
}


void ProcessRunnerTest::testStopWhileProcessIsEnding()
{
	// On Windows, a process that is just ending cannot be killed. Here, a
	// debugger keeps it in this state beyond the timeout of stop().
#if defined(POCO_OS_FAMILY_WINDOWS)
	constexpr int EXIT_CODE = 3;
	constexpr long ENDING_MS = 4000;

	const TemporaryFile ready;
	ProcessRunner pr(testApp(), {"-wait-break", ready.path(), std::to_string(EXIT_CODE)}, "", ProcessRunner::NO_OUT | PROCESS_NEW_GROUP, 1, false, {});
	pr.start();
	assertTrue (CppUnit::waitForCondition([&ready] { return ready.exists(); }, WAIT_TIMEOUT_MS, POLL_INTERVAL_MS));
	Event attached;
	Thread debugger;
	debugger.startFunc([&attached, pid = pr.pid()]
	{
		if (::DebugActiveProcess(pid)) attached.set();
		DEBUG_EVENT event{};
		while (event.dwDebugEventCode != EXIT_PROCESS_DEBUG_EVENT && ::WaitForDebugEvent(&event, WAIT_TIMEOUT_MS))
		{
			if (event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT) ::CloseHandle(event.u.CreateProcessInfo.hFile);
			if (event.dwDebugEventCode == LOAD_DLL_DEBUG_EVENT) ::CloseHandle(event.u.LoadDll.hFile);
			if (event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) Thread::sleep(ENDING_MS);
			::ContinueDebugEvent(event.dwProcessId, event.dwThreadId, DBG_EXCEPTION_NOT_HANDLED);
		}
	});
	attached.wait(WAIT_TIMEOUT_MS);
	pr.stop();
	debugger.join();
	assertEqual (EXIT_CODE, pr.result());
#endif
}


void ProcessRunnerTest::setUp()
{
}


void ProcessRunnerTest::tearDown()
{
#if defined(POCO_OS_FAMILY_UNIX) && (POCO_OS != POCO_OS_ANDROID) && (POCO_OS != POCO_OS_QNX)
	setForkHooks(nullptr, nullptr);
#endif
}


CppUnit::Test* ProcessRunnerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ProcessRunnerTest");

	CppUnit_addTest(pSuite, ProcessRunnerTest, testPIDFile);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testProcessRunner);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testKillTree);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testKillTreeWithChild);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testPathResolution);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testFailedStartJoinsMonitorThread);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testStopNewGroup);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testStopJoinsThreadOfEndedProcess);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testStopWhenProcessEnds);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testStartAfterFailedStart);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testStartAfterFailedRun);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testErrorIsCopy);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testResultOfNewRun);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testResultOfFailedStart);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testSlowLaunch);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testSlowLaunchOfTree);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testStartAfterFailedLaunch);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testShortRun);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testStopKillsAfterTimeout);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testStopAfterExitWithCodeStillActive);
	CppUnit_addTest(pSuite, ProcessRunnerTest, testStopWhileProcessIsEnding);

	return pSuite;
}
