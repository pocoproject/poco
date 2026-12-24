//
// ApplicationTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ApplicationTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Util/Application.h"
#include "Poco/AutoPtr.h"
#include "Poco/Channel.h"
#include "Poco/Event.h"
#include "Poco/File.h"
#include "Poco/Logger.h"
#include "Poco/LoggingRegistry.h"
#include "Poco/Message.h"
#include "Poco/Path.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Thread.h"
#include <atomic>
#include <fstream>
#include <utility>


using Poco::AutoPtr;
using Poco::Channel;
using Poco::Event;
using Poco::File;
using Poco::Logger;
using Poco::LoggingRegistry;
using Poco::Message;
using Poco::Path;
using Poco::TemporaryFile;
using Poco::Thread;
using Poco::Util::Application;


using namespace std::string_literals;


namespace
{
	class ConfigDirTestApplication: public Application
		/// Finds its default configuration file at the path given to the constructor.
	{
	public:
		explicit ConfigDirTestApplication(const Path& defaultConfigPath):
			_defaultConfigPath(defaultConfigPath)
		{
		}

	protected:
		~ConfigDirTestApplication() override = default;

		bool findAppConfigFile(const std::string&, const std::string& extension, Path& path) const override
		{
			if (extension != "properties"s) return false;
			path = _defaultConfigPath;
			return true;
		}

	private:
		Path _defaultConfigPath;
	};


	class SlowChannel: public Channel
		/// Takes a while for every message, and counts the messages.
	{
	public:
		using Ptr = AutoPtr<SlowChannel>;

		SlowChannel() = default;

		void log(const Message&) override;

		[[nodiscard]] bool waitForMessage();
			/// Waits until a message arrives. Returns false after ten seconds.

		[[nodiscard]] int messages() const;
			/// Returns the number of messages the channel is done with.

	protected:
		~SlowChannel() override = default;

	private:
		Event _arrived;
		std::atomic<int> _messages{0};
	};


	void SlowChannel::log(const Message&)
	{
		_arrived.set();
		Thread::sleep(1);
		++_messages;
	}


	bool SlowChannel::waitForMessage()
	{
		return _arrived.tryWait(10000);
	}


	int SlowChannel::messages() const
	{
		return _messages;
	}


	class LoggingTestApplication: public Application
		/// Logs messages, and returns while a channel is busy with them.
	{
	public:
		static constexpr int MESSAGES = 100;

		LoggingTestApplication() = delete;
		explicit LoggingTestApplication(SlowChannel::Ptr pChannel);

	protected:
		~LoggingTestApplication() override = default;

		int main(const ArgVec&) override;

	private:
		SlowChannel::Ptr _pChannel;
	};


	LoggingTestApplication::LoggingTestApplication(SlowChannel::Ptr pChannel):
		_pChannel(std::move(pChannel))
	{
	}


	int LoggingTestApplication::main(const ArgVec&)
	{
		for (int i = 0; i < MESSAGES; ++i) logger().information("logged by the application"s);
		return _pChannel->waitForMessage() ? EXIT_OK : EXIT_SOFTWARE;
	}
}


ApplicationTest::ApplicationTest(const std::string& name): CppUnit::TestCase(name)
{
}


ApplicationTest::~ApplicationTest() = default;


void ApplicationTest::testConfigDirFollowsFirstLoadedFile()
{
	TemporaryFile tempDir;
	Path explicitDir(tempDir.path());
	explicitDir.makeDirectory().pushDirectory("explicit"s);
	Path defaultDir(tempDir.path());
	defaultDir.makeDirectory().pushDirectory("default"s);
	File(explicitDir).createDirectories();
	File(defaultDir).createDirectories();
	const Path explicitConfig(explicitDir, "explicit.properties"s);
	const Path defaultConfig(defaultDir, "default.properties"s);
	std::ofstream(explicitConfig.toString()) << "source = explicit\n";
	std::ofstream(defaultConfig.toString()) << "source = default\n";

	AutoPtr<ConfigDirTestApplication> pApp = new ConfigDirTestApplication(defaultConfig);
	pApp->init(Application::ArgVec{"ConfigDirTest"s});
	const std::string userConfigDir = Path::configHome() + pApp->getApplicationPath().getBaseName() + Path::separator();
	assertEqual (userConfigDir, pApp->config().getString("application.configDir"s));

	pApp->loadConfiguration(explicitConfig.toString());
	assertEqual (explicitDir.toString(), pApp->config().getString("application.configDir"s));

	assertEqual (1, pApp->loadConfiguration());
	assertEqual (explicitDir.toString(), pApp->config().getString("application.configDir"s));
}


void ApplicationTest::testAsyncChannelDeliversAtEnd()
{
	// When run() returns, an AsyncChannel has delivered every message, also
	// if its background thread was in the middle of one, in a
	// FormattingChannel, when the application ended.
	SlowChannel::Ptr pChannel = new SlowChannel;
	LoggingRegistry::defaultRegistry().registerChannel("slow"s, pChannel);

	AutoPtr<LoggingTestApplication> pApp = new LoggingTestApplication(pChannel);
	pApp->init(Application::ArgVec{"LoggingTest"s});
	pApp->config().setString("logging.loggers.root.channel"s, "async"s);
	pApp->config().setString("logging.channels.async.class"s, "AsyncChannel"s);
	pApp->config().setString("logging.channels.async.channel"s, "formatting"s);
	pApp->config().setString("logging.channels.formatting.class"s, "FormattingChannel"s);
	pApp->config().setString("logging.channels.formatting.channel"s, "slow"s);

	assertEqual (static_cast<int>(Application::EXIT_OK), pApp->run());
	assertEqual (LoggingTestApplication::MESSAGES, pChannel->messages());
}


void ApplicationTest::testAsyncChannelDeliversToLoggerAtEnd()
{
	// The same if a logger is behind the AsyncChannel.
	SlowChannel::Ptr pChannel = new SlowChannel;
	LoggingRegistry::defaultRegistry().registerChannel("slow"s, pChannel);
	LoggingRegistry::defaultRegistry().registerChannel("target"s, Channel::Ptr(&Logger::get("ApplicationTest.Target"s), true));

	AutoPtr<LoggingTestApplication> pApp = new LoggingTestApplication(pChannel);
	pApp->init(Application::ArgVec{"LoggingTest"s});
	pApp->config().setString("logging.loggers.root.channel"s, "async"s);
	pApp->config().setString("logging.loggers.target.name"s, "ApplicationTest.Target"s);
	pApp->config().setString("logging.loggers.target.channel"s, "slow"s);
	pApp->config().setString("logging.channels.async.class"s, "AsyncChannel"s);
	pApp->config().setString("logging.channels.async.channel"s, "target"s);

	assertEqual (static_cast<int>(Application::EXIT_OK), pApp->run());
	assertEqual (LoggingTestApplication::MESSAGES, pChannel->messages());
}


void ApplicationTest::setUp()
{
}


void ApplicationTest::tearDown()
{
}


CppUnit::Test* ApplicationTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ApplicationTest");

	CppUnit_addTest(pSuite, ApplicationTest, testConfigDirFollowsFirstLoadedFile);
	CppUnit_addTest(pSuite, ApplicationTest, testAsyncChannelDeliversAtEnd);
	CppUnit_addTest(pSuite, ApplicationTest, testAsyncChannelDeliversToLoggerAtEnd);

	return pSuite;
}
