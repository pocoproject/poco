//
// LoggerTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "LoggerTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Logger.h"
#include "Poco/AsyncChannel.h"
#include "Poco/AutoPtr.h"
#include "Poco/Clock.h"
#include "Poco/Exception.h"
#include "TestChannel.h"
#include "Poco/Thread.h"
#include "Poco/Event.h"
#include "Poco/PatternFormatter.h"
#include "Poco/FormattingChannel.h"
#include "Poco/LoggingRegistry.h"
#include "Poco/NullChannel.h"
#include "Poco/SplitterChannel.h"
#include "Poco/FileStream.h"
#include "Poco/Process.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Bugcheck.h"
#include <algorithm>
#include <atomic>
#include <functional>
#include <thread>
#include <memory>
#include <string>
#include <vector>

using Poco::Logger;
using Poco::Channel;
using Poco::Formatter;
using Poco::Message;
using Poco::AsyncChannel;
using Poco::AutoPtr;
using Poco::Clock;
using Poco::PatternFormatter;
using Poco::FormattingChannel;
using Poco::LoggingRegistry;
using Poco::NotFoundException;
using Poco::NullChannel;
using Poco::SplitterChannel;
using Poco::Event;
using Poco::Thread;


namespace
{
	class Bystander
		/// A thread that logs when it is asked to, which shows whether
		/// logging is possible while the thread that asked is busy
		/// with something else.
	{
	public:
		using Ptr = std::shared_ptr<Bystander>;

		explicit Bystander(std::function<void()> logOne):
			_thread([this, logOne = std::move(logOne)]
			{
				if (_asked.tryWait(TIMEOUT))
				{
					logOne();
					_logged.set();
				}
			})
		{
		}

		~Bystander()
		{
			_asked.set();
			_thread.join();
		}

		void ask()
			/// Asks the thread to log and waits for that, but not
			/// for long: logging is not possible if it takes longer.
		{
			_asked.set();
			_couldLog = _logged.tryWait(TIMEOUT);
		}

		bool couldLog() const
			/// Returns true if the thread has logged in time
			/// when it was asked to.
		{
			return _couldLog;
		}

	private:
		static constexpr long TIMEOUT = 10000;

		Event _asked;
		Event _logged;
		std::atomic<bool> _couldLog{false};
		std::thread _thread;
	};


	class LastWordsChannel: public Channel
		/// A channel that asks a bystander to log while it is destroyed.
	{
	public:
		explicit LastWordsChannel(Bystander::Ptr pBystander):
			_pBystander(std::move(pBystander))
		{
		}

		void log(const Message&) override
		{
		}

	protected:
		~LastWordsChannel() override
		{
			_pBystander->ask();
		}

	private:
		Bystander::Ptr _pBystander;
	};


	class LastWordsFormatter: public Formatter
		/// A formatter that asks a bystander to log while it is destroyed.
	{
	public:
		explicit LastWordsFormatter(Bystander::Ptr pBystander):
			_pBystander(std::move(pBystander))
		{
		}

		~LastWordsFormatter() override
		{
			_pBystander->ask();
		}

		void format(const Message& msg, std::string& text) override
		{
			text = msg.getText();
		}

	private:
		Bystander::Ptr _pBystander;
	};

	struct Watch
		/// What a test shares with a channel or a formatter that it watches.
	{
		using Ptr = std::shared_ptr<Watch>;

		static constexpr long TIMEOUT = 10000;

		static constexpr long WHILE = 100;
			/// How long the test holds something at most while a function runs.

		void messageArrived()
			/// Called by the watched object for every message. Holds the
			/// message there until the test lets it go on, if the test
			/// wants that.
		{
			++messages;
			arrived.set();
			if (holding) goOn.tryWait(TIMEOUT);
			if (destroyed) destroyedInUse = true;
		}

		Event arrived;
			/// A message has arrived in the watched object.

		Event goOn;
			/// Set by the test: the message that is held may go on.

		std::atomic<bool> holding{false};
			/// Messages are held in the watched object.

		std::atomic<int> messages{0};
			/// The messages that have arrived in the watched object.

		std::atomic<bool> destroyed{false};
			/// The watched object is destroyed.

		std::atomic<std::thread::id> destroyedBy{std::thread::id()};
			/// The thread that destroyed the watched channel.

		std::atomic<bool> destroyedInUse{false};
			/// The watched object was destroyed with a message in it.
	};


	class WatchedChannel: public Channel
		/// A channel that tells a test of its messages and of its destruction.
	{
	public:
		explicit WatchedChannel(Watch::Ptr pWatch):
			_pWatch(std::move(pWatch))
		{
		}

		void log(const Message&) override
		{
			// Kept apart from the channel, which the test expects to be
			// there for as long as the message is in it.
			Watch::Ptr pWatch = _pWatch;
			pWatch->messageArrived();
		}

	protected:
		~WatchedChannel() override
		{
			_pWatch->destroyedBy = std::this_thread::get_id();
			_pWatch->destroyed = true;
		}

	private:
		Watch::Ptr _pWatch;
	};


	class WatchedFormatter: public Formatter
		/// A formatter that tells a test of its messages and of its destruction.
	{
	public:
		explicit WatchedFormatter(Watch::Ptr pWatch):
			_pWatch(std::move(pWatch))
		{
		}

		~WatchedFormatter() override
		{
			_pWatch->destroyed = true;
		}

		void format(const Message& msg, std::string& text) override
		{
			Watch::Ptr pWatch = _pWatch;
			pWatch->messageArrived();
			text = msg.getText();
		}

	private:
		Watch::Ptr _pWatch;
	};


	class SelfReplacingChannel: public Channel
		/// A channel that replaces itself in its logger while it logs.
	{
	public:
		SelfReplacingChannel(Logger& logger, Watch::Ptr pWatch):
			_logger(logger),
			_pWatch(std::move(pWatch))
		{
		}

		void log(const Message&) override
		{
			Watch::Ptr pWatch = _pWatch;
			_logger.setChannel(new NullChannel);
			pWatch->messageArrived();
		}

	protected:
		~SelfReplacingChannel() override
		{
			_pWatch->destroyed = true;
		}

	private:
		Logger& _logger;
		Watch::Ptr _pWatch;
	};


	class LingeringChannel: public NullChannel
		/// A channel that holds the thread that destroys it.
	{
	public:
		LingeringChannel() = delete;
		explicit LingeringChannel(Watch::Ptr pWatch);

	protected:
		~LingeringChannel() override;

	private:
		Watch::Ptr _pWatch;
	};


	LingeringChannel::LingeringChannel(Watch::Ptr pWatch):
		_pWatch(std::move(pWatch))
	{
	}


	LingeringChannel::~LingeringChannel()
	{
		_pWatch->messageArrived();
		_pWatch->destroyed = true;
	}


	class CallingChannel: public Channel
		/// A channel that calls a function for every message.
	{
	public:
		CallingChannel() = delete;
		explicit CallingChannel(std::function<void()> call);

		void log(const Message&) override;

	protected:
		~CallingChannel() override = default;

	private:
		std::function<void()> _call;
	};


	CallingChannel::CallingChannel(std::function<void()> call):
		_call(std::move(call))
	{
	}


	void CallingChannel::log(const Message&)
	{
		_call();
	}


	class LastCallChannel: public NullChannel
		/// A channel that calls a function when it is destroyed.
	{
	public:
		LastCallChannel() = delete;
		explicit LastCallChannel(std::function<void()> call);

	protected:
		~LastCallChannel() override;

	private:
		std::function<void()> _call;
	};


	LastCallChannel::LastCallChannel(std::function<void()> call):
		_call(std::move(call))
	{
	}


	LastCallChannel::~LastCallChannel()
	{
		_call();
	}


	class OwnerChannel: public NullChannel
		/// A channel that lets a test mark a thread as its background thread.
	{
	public:
		using Channel::BackgroundThread;

		OwnerChannel() = default;
	};


	class Sender
		/// A thread that logs. It is joined when the test leaves it
		/// behind, which a failed assertion does as well.
	{
	public:
		explicit Sender(std::function<void()> log):
			_thread(std::move(log))
		{
		}

		~Sender()
		{
			join();
		}

		void join()
		{
			if (_thread.joinable()) _thread.join();
		}

	private:
		std::thread _thread;
	};


	constexpr int MESSAGES = 10;
		/// The messages that logMessages() logs.

	constexpr Clock::ClockDiff SOON = 2000000;
		/// Microseconds, less than shutdown() waits for a message that
		/// does not get through.

	constexpr long LONGER = 3500;
		/// Milliseconds, more than shutdown() waits for such a message.


	[[nodiscard]] Channel::Ptr asyncChannel(Watch::Ptr pTarget)
		/// Returns an AsyncChannel in front of a watched channel. Its
		/// background thread passes the messages through a FormattingChannel,
		/// and is a reader there like any thread that logs.
	{
		return new AsyncChannel(new FormattingChannel(nullptr, new WatchedChannel(std::move(pTarget))));
	}


	[[nodiscard]] Channel::Ptr splitter(const std::vector<Channel::Ptr>& channels)
		/// Returns a SplitterChannel that passes its messages to the channels.
	{
		AutoPtr<SplitterChannel> pSplitter = new SplitterChannel;
		for (const auto& pChannel: channels) pSplitter->addChannel(pChannel);
		return pSplitter;
	}


	[[nodiscard]] bool logMessages(Logger& logger, Watch& target)
		/// Logs, and returns true when the watched object holds the first
		/// of the messages.
	{
		target.holding = true;
		for (int i = 0; i < MESSAGES; ++i) logger.information("logged before");
		return target.arrived.tryWait(Watch::TIMEOUT);
	}


	void letGo(Watch& watch)
		/// Lets the message that is held go on, and does not hold others.
	{
		watch.holding = false;
		watch.goOn.set();
	}


	struct Found
		/// What a call has left of a watched object.
	{
		int messages = 0;
		bool destroyed = false;
	};


	[[nodiscard]] Found callWhileHeld(const std::function<void()>& call, Watch& holder, const Watch& watch, long milliseconds = Watch::WHILE)
		/// Calls the function while a message is held, and returns how it
		/// leaves the other watched object. The message is let go when the
		/// function returns, or after a while, since it may wait for that.
	{
		Event returned;
		Sender lettingGo([&returned, &holder, milliseconds]
		{
			returned.tryWait(milliseconds);
			letGo(holder);
		});
		call();
		const Found found{watch.messages, watch.destroyed};
		returned.set();
		return found;
	}


	[[nodiscard]] bool logUntilDestroyed(Logger& logger, const Watch& watch)
		/// Logs until the watched object is destroyed, and returns false if
		/// that does not happen.
	{
		const Clock start;
		while (!watch.destroyed && !start.isElapsed(Watch::TIMEOUT*1000))
		{
			logger.information("logged after");
			Thread::yield();
		}
		return watch.destroyed;
	}


	struct LastWords
		/// Logs when the thread that it belongs to ends.
	{
		~LastWords()
		{
			if (say != nullptr) say();
		}

		std::function<void()> say;
	};


	thread_local LastWords lastWords;


	// These detect the defect only when Foundation is linked statically, where they are constructed before and destroyed after the logger map:
	// the construction where a zero-filled mutex cannot be locked, such as on macOS, the destruction under AddressSanitizer.
	Logger& staticInitLogger = Logger::get("LoggerTest.StaticInit");
		/// Asked for while the static objects of the program are constructed.


	struct LogsWhenDestroyed
		/// Logs while the static objects of the program are destroyed.
	{
		LogsWhenDestroyed() = default;
		~LogsWhenDestroyed();
	};


	LogsWhenDestroyed::~LogsWhenDestroyed()
	{
		try
		{
			Logger::get("LoggerTest.StaticDestruction").information("static object destroyed");
			staticInitLogger.information("static object destroyed");
		}
		catch (...)
		{
			poco_unexpected();
		}
	}


	LogsWhenDestroyed logsWhenDestroyed;
}


LoggerTest::LoggerTest(const std::string& name): CppUnit::TestCase(name)
{
}


LoggerTest::~LoggerTest() = default;


void LoggerTest::testLogger()
{
	AutoPtr<TestChannel> pChannel = new TestChannel;
	Logger& root = Logger::root();
	root.setChannel(pChannel);

	assertTrue (root.getLevel() == Message::PRIO_INFORMATION);
	assertTrue (root.is(Message::PRIO_INFORMATION));
	assertTrue (root.fatal());
	assertTrue (root.critical());
	assertTrue (root.error());
	assertTrue (root.warning());
	assertTrue (root.notice());
	assertTrue (root.information());
	assertTrue (!root.debug());
	assertTrue (!root.trace());

	root.information("Informational message");
	assertTrue (pChannel->list().size() == 1);
	root.warning("Warning message");
	assertTrue (pChannel->list().size() == 2);
	root.debug("Debug message");
	assertTrue (pChannel->list().size() == 2);

	Logger& logger1 = Logger::get("Logger1");
	Logger& logger2 = Logger::get("Logger2");
	Logger& logger11 = Logger::get("Logger1.Logger1");
	Logger& logger12 = Logger::get("Logger1.Logger2");
	Logger& logger21 = Logger::get("Logger2.Logger1");
	Logger& logger22 = Logger::get("Logger2.Logger2");

	std::vector<std::string> loggers;
	Logger::names(loggers);
	assertTrue (loggers.size() == 8);
	assertTrue (loggers[0] == "");
	assertTrue (loggers[1] == "Logger1");
	assertTrue (loggers[2] == "Logger1.Logger1");
	assertTrue (loggers[3] == "Logger1.Logger2");
	assertTrue (loggers[4] == "Logger2");
	assertTrue (loggers[5] == "Logger2.Logger1");
	assertTrue (loggers[6] == "Logger2.Logger2");
	assertTrue (loggers[7] == "LoggerTest.StaticInit");

	Logger::setLevel("Logger1", Message::PRIO_DEBUG);
	assertTrue (logger1.is(Message::PRIO_DEBUG));
	assertTrue (logger11.is(Message::PRIO_DEBUG));
	assertTrue (logger12.is(Message::PRIO_DEBUG));
	assertTrue (!logger2.is(Message::PRIO_DEBUG));
	assertTrue (!logger21.is(Message::PRIO_DEBUG));
	assertTrue (!logger22.is(Message::PRIO_DEBUG));
	assertTrue (logger11.is(Message::PRIO_INFORMATION));
	assertTrue (logger12.is(Message::PRIO_INFORMATION));
	assertTrue (logger21.is(Message::PRIO_INFORMATION));
	assertTrue (logger22.is(Message::PRIO_INFORMATION));

	Logger::setLevel("Logger2.Logger1", Message::PRIO_ERROR);
	assertTrue (logger1.is(Message::PRIO_DEBUG));
	assertTrue (logger11.is(Message::PRIO_DEBUG));
	assertTrue (logger12.is(Message::PRIO_DEBUG));
	assertTrue (!logger21.is(Message::PRIO_DEBUG));
	assertTrue (!logger22.is(Message::PRIO_DEBUG));
	assertTrue (logger11.is(Message::PRIO_INFORMATION));
	assertTrue (logger12.is(Message::PRIO_INFORMATION));
	assertTrue (logger21.is(Message::PRIO_ERROR));
	assertTrue (logger22.is(Message::PRIO_INFORMATION));

	Logger::setLevel("", Message::PRIO_WARNING);
	assertTrue (root.getLevel() == Message::PRIO_WARNING);
	assertTrue (logger1.getLevel() == Message::PRIO_WARNING);
	assertTrue (logger11.getLevel() == Message::PRIO_WARNING);
	assertTrue (logger12.getLevel() == Message::PRIO_WARNING);
	assertTrue (logger1.getLevel() == Message::PRIO_WARNING);
	assertTrue (logger21.getLevel() == Message::PRIO_WARNING);
	assertTrue (logger22.getLevel() == Message::PRIO_WARNING);

	AutoPtr<TestChannel> pChannel2 = new TestChannel;
	Logger::setChannel("Logger2", pChannel2);
	assertTrue (pChannel.get()  == root.getChannel().get());
	assertTrue (pChannel.get()  == logger1.getChannel().get());
	assertTrue (pChannel.get()  == logger11.getChannel().get());
	assertTrue (pChannel.get()  == logger12.getChannel().get());
	assertTrue (pChannel2.get() == logger2.getChannel().get());
	assertTrue (pChannel2.get() == logger21.getChannel().get());
	assertTrue (pChannel2.get() == logger22.getChannel().get());

	root.setLevel(Message::PRIO_TRACE);
	pChannel->list().clear();
	root.trace("trace");
	assertTrue (pChannel->list().begin()->getPriority() == Message::PRIO_TRACE);
	pChannel->list().clear();
	root.debug("debug");
	assertTrue (pChannel->list().begin()->getPriority() == Message::PRIO_DEBUG);
	pChannel->list().clear();
	root.information("information");
	assertTrue (pChannel->list().begin()->getPriority() == Message::PRIO_INFORMATION);
	pChannel->list().clear();
	root.notice("notice");
	assertTrue (pChannel->list().begin()->getPriority() == Message::PRIO_NOTICE);
	pChannel->list().clear();
	root.warning("warning");
	assertTrue (pChannel->list().begin()->getPriority() == Message::PRIO_WARNING);
	pChannel->list().clear();
	root.error("error");
	assertTrue (pChannel->list().begin()->getPriority() == Message::PRIO_ERROR);
	pChannel->list().clear();
	root.critical("critical");
	assertTrue (pChannel->list().begin()->getPriority() == Message::PRIO_CRITICAL);
	pChannel->list().clear();
	root.fatal("fatal");
	assertTrue (pChannel->list().begin()->getPriority() == Message::PRIO_FATAL);

	root.setLevel("1");
	assertTrue (root.getLevel() == Message::PRIO_FATAL);
	root.setLevel("8");
	assertTrue (root.getLevel() == Message::PRIO_TRACE);
	try
	{
		root.setLevel("0");
		assertTrue (0);
	}
	catch(Poco::InvalidArgumentException&)
	{
	}
	try
	{
		root.setLevel("9");
		assertTrue (0);
	}
	catch(Poco::InvalidArgumentException&)
	{
	}

}


void LoggerTest::testFormat()
{
	std::string str = Logger::format("$0$1", "foo", "bar");
	assertTrue (str == "foobar");
	str = Logger::format("foo$0", "bar");
	assertTrue (str == "foobar");
	str = Logger::format("the amount is $$ $0", "100");
	assertTrue (str == "the amount is $ 100");
	str = Logger::format("$0$1$2", "foo", "bar");
	assertTrue (str == "foobar");
	str = Logger::format("$foo$0", "bar");
	assertTrue (str == "$foobar");
	str = Logger::format("$0", "1");
	assertTrue (str == "1");
	str = Logger::format("$0$1", "1", "2");
	assertTrue (str == "12");
	str = Logger::format("$0$1$2", "1", "2", "3");
	assertTrue (str == "123");
	str = Logger::format("$0$1$2$3", "1", "2", "3", "4");
	assertTrue (str == "1234");
	str = Logger::format("foo$", "bar");
	assertTrue (str == "foo$");
	str = Logger::format("$", "bar");
	assertTrue (str == "$");
	str = Logger::format("$0$", "bar");
	assertTrue (str == "bar$");
}

void LoggerTest::testFormatAny()
{
	AutoPtr<TestChannel> pChannel = new TestChannel;
	Logger& root = Logger::root();
	root.setChannel(pChannel);

	root.error("%s%s", std::string("foo"), std::string("bar"));
	assertTrue (pChannel->getLastMessage().getText() == "foobar");

	root.error("foo%s", std::string("bar"));
	assertTrue (pChannel->getLastMessage().getText() == "foobar");

	root.error("the amount is %% %d", 100);
	assertTrue (pChannel->getLastMessage().getText() == "the amount is % 100");

	root.error("%d", 1);
	assertTrue (pChannel->getLastMessage().getText() == "1");

	root.error("%d%d", 1, 2);
	assertTrue (pChannel->getLastMessage().getText() == "12");

	root.error("%d%d%d", 1, 2, 3);
	assertTrue (pChannel->getLastMessage().getText() == "123");

	root.error("%d%d%d%d", 1, 2, 3, 4);
	assertTrue (pChannel->getLastMessage().getText() == "1234");

	root.error("%d%d%d%d%d", 1, 2, 3, 4, 5);
	assertTrue (pChannel->getLastMessage().getText() == "12345");

	root.error("%d%d%d%d%d%d", 1, 2, 3, 4, 5, 6);
	assertTrue (pChannel->getLastMessage().getText() == "123456");

	root.error("%d%d%d%d%d%d%d", 1, 2, 3, 4, 5, 6, 7);
	assertTrue (pChannel->getLastMessage().getText() == "1234567");

	root.error("%d%d%d%d%d%d%d%d", 1, 2, 3, 4, 5, 6, 7, 8);
	assertTrue (pChannel->getLastMessage().getText() == "12345678");

	root.error("%d%d%d%d%d%d%d%d%d", 1, 2, 3, 4, 5, 6, 7, 8, 9);
	assertTrue (pChannel->getLastMessage().getText() == "123456789");

	root.error("%d%d%d%d%d%d%d%d%d%d", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10);
	assertTrue (pChannel->getLastMessage().getText() == "12345678910");

	root.error("%d%d%d%d%d%d%d%d%d%d%d", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11);
	assertTrue (pChannel->getLastMessage().getText() == "1234567891011");

	root.error("%d%d%d%d%d%d%d%d%d%d%d%d", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12);
	assertTrue (pChannel->getLastMessage().getText() == "123456789101112");

	root.error("%d%d%d%d%d%d%d%d%d%d%d%d%d", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13);
	assertTrue (pChannel->getLastMessage().getText() == "12345678910111213");

	root.error("%d%d%d%d%d%d%d%d%d%d%d%d%d%d", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14);
	assertTrue (pChannel->getLastMessage().getText() == "1234567891011121314");

	root.error("%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15);
	assertTrue (pChannel->getLastMessage().getText() == "123456789101112131415");
}


void LoggerTest::testDump()
{
	AutoPtr<TestChannel> pChannel = new TestChannel;
	Logger& root = Logger::root();
	root.setChannel(pChannel);
	root.setLevel(Message::PRIO_INFORMATION);

	char buffer1[] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05};
	root.dump("test", buffer1, sizeof(buffer1));
	assertTrue (pChannel->list().empty());

	root.setLevel(Message::PRIO_DEBUG);
	root.dump("test", buffer1, sizeof(buffer1));

	std::string msg = pChannel->list().begin()->getText();
	assertTrue (msg == "test\n0000  00 01 02 03 04 05                                 ......");
	pChannel->clear();

	char buffer2[] = {
		0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
		0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f
	};
	root.dump("", buffer2, sizeof(buffer2));
	msg = pChannel->list().begin()->getText();
	assertTrue (msg == "0000  00 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F  ................");
	pChannel->clear();

	char buffer3[] = {
		0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
		0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
		0x20, 0x41, 0x42, 0x1f, 0x7f, 0x7e
	};
	root.dump("", buffer3, sizeof(buffer3));
	msg = pChannel->list().begin()->getText();
	assertTrue (msg == "0000  00 01 02 03 04 05 06 07  08 09 0A 0B 0C 0D 0E 0F  ................\n"
				   "0010  20 41 42 1F 7F 7E                                  AB..~");
	pChannel->clear();
}

namespace ThreadNameTestStrings {
const std::string loggerName = "Logger";
const std::string threadName = "ThreadName";
const std::string message = "Test message";
}

template <typename ThreadFactory>
std::string LoggerTest::doTestFormatThreadName(ThreadFactory makeThread)
{
	AutoPtr<TestChannel> pChannel = new TestChannel;
	AutoPtr<PatternFormatter> fmt = new PatternFormatter("%s:%I:%T:%q:%t");
	AutoPtr<FormattingChannel> pFmtChannel = new FormattingChannel(fmt, pChannel);

	Logger& logger = Logger::get(ThreadNameTestStrings::loggerName);
	logger.setChannel(pFmtChannel);
	logger.setLevel(Message::PRIO_INFORMATION);

	Event ev;
	auto thr = makeThread(
		ThreadNameTestStrings::threadName,
		[&ev, &logger] {
			logger.information(ThreadNameTestStrings::message);
			ev.set();
		});
	ev.wait();

	thr->join();

	const std::string logMsg = pChannel->getLastMessage().getText();
	std::vector<std::string> parts;
	std::size_t p = 0;
	while (p < logMsg.size())
	{
		auto q = logMsg.find(':', p);
		if (q == std::string::npos)
		{
			q = logMsg.size();
		}
		parts.push_back(logMsg.substr(p, q - p));
		p = q + 1;
	}
	assertTrue (parts.size() >= 5);
	assertEqual( ThreadNameTestStrings::loggerName, parts[0] );
	assertEqual( ThreadNameTestStrings::threadName, parts[2] );
	assertEqual( "I", parts[3] );
	assertEqual( ThreadNameTestStrings::message, parts[4] );

	return parts[1];
}


void LoggerTest::testFormatThreadName()
{
	Thread thr(ThreadNameTestStrings::threadName);
	std::string expectedTid = std::to_string(thr.id());

	std::string actualTid = doTestFormatThreadName(
		[&thr](std::string, auto body) {
			thr.startFunc(std::move(body));
			return &thr;
		}
	);
	assertEqual( expectedTid, actualTid );
}


void LoggerTest::testFormatStdThreadName()
{
#ifndef POCO_NO_THREADNAME
	std::unique_ptr<std::thread> thrPtr;
	std::string expectedTid;
	std::string actualTid = doTestFormatThreadName(
		[&thrPtr, &expectedTid](std::string name, auto bodyIn) {
			thrPtr = std::make_unique<std::thread>(
				[name, body = std::move(bodyIn), &expectedTid] {
					expectedTid = std::to_string(Thread::currentOsTid());
					Thread::setCurrentName(name);
					body();
				}
			);
			return thrPtr.get();
		}
	);
	assertEqual( expectedTid, actualTid );
#endif
}

void LoggerTest::testLoggerRefSurvivesShutdown()
{
	// Simulate a singleton caching a Logger& obtained before shutdown.
	Logger& cached = Logger::get("TestLogger.Cached");
	AutoPtr<TestChannel> pChannel = new TestChannel;
	cached.setChannel(pChannel);
	cached.setLevel(Message::PRIO_INFORMATION);
	cached.information("before shutdown");
	assertTrue (pChannel->list().size() == 1);

	Logger::shutdown();

	// The cached reference must still be valid; logging through it
	// must be a safe no-op (channel detached).
	cached.information("post-shutdown message");
	cached.log(Message("x", "y", Message::PRIO_ERROR));
	assertTrue (cached.getChannel().isNull());
	assertTrue (pChannel->list().size() == 1);

	// get() with the same name returns the same (muted) instance.
	Logger& again = Logger::get("TestLogger.Cached");
	assertTrue (&again == &cached);
	assertTrue (again.getChannel().isNull());
}


void LoggerTest::testConcurrentChannelReplacement()
{
	Logger& logger = Logger::get("TestLogger.ConcurrentReplace");
	logger.setLevel(Message::PRIO_INFORMATION);

	std::atomic<bool> stop{false};
	std::vector<std::thread> threads;

	// Worker threads logging concurrently
	for (int i = 0; i < 4; ++i)
	{
		threads.emplace_back([&logger, &stop, i]() {
			while (!stop)
			{
				logger.information("concurrent message from thread " + std::to_string(i));
			}
		});
	}

	// Channel replacement thread
	for (int i = 0; i < 200; ++i)
	{
		AutoPtr<NullChannel> pChan = new NullChannel;
		logger.setChannel(pChan);
		std::this_thread::yield();
	}

	stop = true;
	for (auto& t : threads)
	{
		t.join();
	}
	logger.setChannel(nullptr);
}


void LoggerTest::testConcurrentShutdown()
{
	Logger& logger = Logger::get("TestLogger.ConcurrentShutdown");
	AutoPtr<NullChannel> pChannel = new NullChannel;
	logger.setChannel(pChannel);
	logger.setLevel(Message::PRIO_INFORMATION);

	std::atomic<bool> stop{false};
	std::vector<std::thread> threads;

	for (int i = 0; i < 4; ++i)
	{
		threads.emplace_back([&logger, &stop]() {
			while (!stop)
			{
				logger.information("message during shutdown");
			}
		});
	}

	for (int i = 0; i < 50; ++i)
	{
		Logger::shutdown();
		logger.setChannel(new NullChannel);
	}

	stop = true;
	for (auto& t : threads)
	{
		t.join();
	}
	Logger::shutdown();
}


void LoggerTest::testLogDuringDestructionOfReplaced()
{
	// The destructor of a channel or of a formatter may log, and so may
	// any other thread while that destructor runs.
	AutoPtr<FormattingChannel> pFormattingChannel = new FormattingChannel;
	pFormattingChannel->setChannel(new NullChannel);
	Logger& logger = Logger::get("TestLogger.DestructionOfReplaced");
	logger.setLevel(Message::PRIO_INFORMATION);
	logger.setChannel(pFormattingChannel);

	auto logOne = [&logger] { logger.information("logged while the one replaced is destroyed"); };

	auto pFormatterBystander = std::make_shared<Bystander>(logOne);
	pFormattingChannel->setFormatter(new LastWordsFormatter(pFormatterBystander));
	pFormattingChannel->setFormatter(nullptr);
	assertTrue (pFormatterBystander->couldLog());

	auto pDestinationBystander = std::make_shared<Bystander>(logOne);
	pFormattingChannel->setChannel(new LastWordsChannel(pDestinationBystander));
	pFormattingChannel->setChannel(new NullChannel);
	assertTrue (pDestinationBystander->couldLog());

	auto pChannelBystander = std::make_shared<Bystander>(logOne);
	logger.setChannel(new LastWordsChannel(pChannelBystander));
	logger.setChannel(pFormattingChannel);
	assertTrue (pChannelBystander->couldLog());

	logger.setChannel(nullptr);
}


void LoggerTest::testGetDuringDestructionOfDetached()
{
	// While a channel that shutdown() or the static setChannel() has
	// detached is destroyed, any thread may ask for a logger.
	Logger& logger = Logger::get("TestLogger.DestructionOfDetached");
	auto getOne = [] { Logger::get("TestLogger.AskedFor").information("asked for while a channel is destroyed"); };

	auto pShutdownBystander = std::make_shared<Bystander>(getOne);
	logger.setChannel(new LastWordsChannel(pShutdownBystander));
	Logger::shutdown();
	assertTrue (pShutdownBystander->couldLog());

	auto pSetChannelBystander = std::make_shared<Bystander>(getOne);
	logger.setChannel(new LastWordsChannel(pSetChannelBystander));
	Logger::setChannel("TestLogger.DestructionOfDetached", nullptr);
	assertTrue (pSetChannelBystander->couldLog());
}


void LoggerTest::testGetDuringDestroy()
{
	// While destroy() releases a logger and its channel, any thread may
	// ask for a logger.
	auto getOne = [] { Logger::get("TestLogger.AskedFor").information("asked for while a logger is destroyed"); };

	auto pBystander = std::make_shared<Bystander>(getOne);
	Logger::get("TestLogger.Destroyed").setChannel(new LastWordsChannel(pBystander));
	Logger::destroy("TestLogger.Destroyed");
	assertTrue (pBystander->couldLog());
}


void LoggerTest::testLookUpDuringUnregister()
{
	// While a channel that a registry has let go of is destroyed, any thread
	// may look up another one.
	LoggingRegistry registry;
	auto lookUp = [&registry] { registry.hasChannel("asked for"); };

	auto pReplacedBystander = std::make_shared<Bystander>(lookUp);
	registry.registerChannel("channel", new LastWordsChannel(pReplacedBystander));
	registry.registerChannel("channel", new NullChannel);
	assertTrue (pReplacedBystander->couldLog());

	auto pUnregisteredBystander = std::make_shared<Bystander>(lookUp);
	registry.registerChannel("channel", new LastWordsChannel(pUnregisteredBystander));
	registry.unregisterChannel("channel");
	assertTrue (pUnregisteredBystander->couldLog());

	auto pClearedBystander = std::make_shared<Bystander>(lookUp);
	registry.registerChannel("channel", new LastWordsChannel(pClearedBystander));
	registry.clear();
	assertTrue (pClearedBystander->couldLog());
}


void LoggerTest::testConcurrentSetLevel()
{
	Logger& logger = Logger::get("TestLogger.ConcurrentLevel");
	logger.setChannel(new NullChannel);

	std::atomic<bool> stop{false};
	std::vector<std::thread> threads;

	for (int i = 0; i < 4; ++i)
	{
		threads.emplace_back([&logger, &stop]() {
			while (!stop)
			{
				logger.information("message while the level changes");
			}
		});
	}

	for (int i = 0; i < 1000; ++i)
	{
		logger.setLevel(i % 2 == 0 ? Message::PRIO_ERROR : Message::PRIO_DEBUG);
		std::this_thread::yield();
	}

	stop = true;
	for (auto& t : threads)
	{
		t.join();
	}
	logger.setChannel(nullptr);
}


void LoggerTest::testReplacedChannelReleased()
{
	// With no message on its way, a channel that is replaced or detached
	// is released at once. A thread that has logged and ended does not
	// hold it back.
	Logger& logger = Logger::get("TestLogger.ReplacedReleased");
	logger.setLevel(Message::PRIO_INFORMATION);

	auto pReplaced = std::make_shared<Watch>();
	logger.setChannel(new WatchedChannel(pReplaced));
	logger.information("through before the channel is replaced");
	Sender sender([&logger] { logger.information("through as well, from a thread that ends"); });
	sender.join();
	assertEqual (2, pReplaced->messages.load());
	assertTrue (!pReplaced->destroyed);
	logger.setChannel(new NullChannel);
	assertTrue (pReplaced->destroyed);

	auto pReplacedByName = std::make_shared<Watch>();
	logger.setChannel(new WatchedChannel(pReplacedByName));
	Logger::setChannel("TestLogger.ReplacedReleased", new NullChannel);
	assertTrue (pReplacedByName->destroyed);

	auto pDetached = std::make_shared<Watch>();
	logger.setChannel(new WatchedChannel(pDetached));
	Logger::shutdown();
	assertTrue (pDetached->destroyed);

	AutoPtr<FormattingChannel> pFormattingChannel = new FormattingChannel;
	auto pFormatter = std::make_shared<Watch>();
	pFormattingChannel->setFormatter(new WatchedFormatter(pFormatter));
	pFormattingChannel->setFormatter(nullptr);
	assertTrue (pFormatter->destroyed);

	auto pDestination = std::make_shared<Watch>();
	pFormattingChannel->setChannel(new WatchedChannel(pDestination));
	pFormattingChannel->setChannel(nullptr);
	assertTrue (pDestination->destroyed);
}


void LoggerTest::testReplaceChannelWithMessageOnItsWay()
{
	// A channel that is replaced while a message is on its way through
	// it is kept until that message is through.
	Logger& logger = Logger::get("TestLogger.MessageOnItsWay");
	logger.setLevel(Message::PRIO_INFORMATION);

	auto pReplaced = std::make_shared<Watch>();
	pReplaced->holding = true;
	logger.setChannel(new WatchedChannel(pReplaced));

	Sender sender([&logger] { logger.information("on its way while the channel is replaced"); });
	assertTrue (pReplaced->arrived.tryWait(Watch::TIMEOUT));
	logger.setChannel(new NullChannel);
	assertTrue (!pReplaced->destroyed);

	pReplaced->goOn.set();
	sender.join();
	assertTrue (pReplaced->destroyed);
	assertTrue (!pReplaced->destroyedInUse);

	logger.setChannel(nullptr);
}


void LoggerTest::testReplaceFormatterWithMessageOnItsWay()
{
	// The same for the formatter and for the destination of a
	// FormattingChannel that a logger passes its messages to.
	AutoPtr<FormattingChannel> pFormattingChannel = new FormattingChannel;
	Logger& logger = Logger::get("TestLogger.FormatterMessageOnItsWay");
	logger.setLevel(Message::PRIO_INFORMATION);
	logger.setChannel(pFormattingChannel);
	auto logOne = [&logger] { logger.information("on its way while a part of the channel is replaced"); };

	{
		auto pFormatter = std::make_shared<Watch>();
		pFormatter->holding = true;
		pFormattingChannel->setFormatter(new WatchedFormatter(pFormatter));
		pFormattingChannel->setChannel(new NullChannel);

		Sender sender(logOne);
		assertTrue (pFormatter->arrived.tryWait(Watch::TIMEOUT));
		pFormattingChannel->setFormatter(nullptr);
		assertTrue (!pFormatter->destroyed);

		pFormatter->goOn.set();
		sender.join();
		assertTrue (pFormatter->destroyed);
		assertTrue (!pFormatter->destroyedInUse);
	}

	{
		auto pDestination = std::make_shared<Watch>();
		pDestination->holding = true;
		pFormattingChannel->setChannel(new WatchedChannel(pDestination));

		Sender sender(logOne);
		assertTrue (pDestination->arrived.tryWait(Watch::TIMEOUT));
		pFormattingChannel->setChannel(new NullChannel);
		assertTrue (!pDestination->destroyed);

		pDestination->goOn.set();
		sender.join();
		assertTrue (pDestination->destroyed);
		assertTrue (!pDestination->destroyedInUse);
	}

	logger.setChannel(nullptr);
}


void LoggerTest::testReplacedChannelNotKeptByLaterMessage()
{
	// A channel that was replaced is kept for the messages that were on
	// their way at that moment, and not for one that set out later.
	Logger& logger = Logger::get("TestLogger.LaterMessage");
	logger.setLevel(Message::PRIO_INFORMATION);
	auto logOne = [&logger] { logger.information("on its way"); };

	auto pReplaced = std::make_shared<Watch>();
	pReplaced->holding = true;
	auto pCurrent = std::make_shared<Watch>();
	pCurrent->holding = true;

	logger.setChannel(new WatchedChannel(pReplaced));
	Sender earlier(logOne);
	assertTrue (pReplaced->arrived.tryWait(Watch::TIMEOUT));

	logger.setChannel(new WatchedChannel(pCurrent));
	Sender later(logOne);
	assertTrue (pCurrent->arrived.tryWait(Watch::TIMEOUT));
	assertTrue (!pReplaced->destroyed);

	pReplaced->goOn.set();
	earlier.join();
	assertTrue (pReplaced->destroyed);
	assertTrue (!pReplaced->destroyedInUse);
	assertTrue (!pCurrent->destroyed);

	pCurrent->goOn.set();
	later.join();
	logger.setChannel(nullptr);
	assertTrue (pCurrent->destroyed);
}


void LoggerTest::testChannelReplacesItself()
{
	// A channel may replace itself in its logger while it logs: it is
	// kept until its message is through.
	Logger& logger = Logger::get("TestLogger.ReplacesItself");
	logger.setLevel(Message::PRIO_INFORMATION);

	auto pWatch = std::make_shared<Watch>();
	logger.setChannel(new SelfReplacingChannel(logger, pWatch));
	logger.information("makes the channel replace itself");
	assertEqual (1, pWatch->messages.load());
	assertTrue (pWatch->destroyed);
	assertTrue (!pWatch->destroyedInUse);

	logger.setChannel(nullptr);
}


void LoggerTest::testLogWhileThreadEnds()
{
	// A thread may log while it ends, from the destructor of an object
	// of its own, whether that object was made before the thread logged
	// for the first time or after.
	Logger& logger = Logger::get("TestLogger.ThreadEnds");
	logger.setLevel(Message::PRIO_INFORMATION);
	auto pWatch = std::make_shared<Watch>();
	logger.setChannel(new WatchedChannel(pWatch));
	auto logLast = [&logger] { logger.information("logged while the thread ends"); };

	Sender madeBefore([&logger, logLast]
	{
		lastWords.say = logLast;
		logger.information("logged by the thread");
	});
	madeBefore.join();
	assertEqual (2, pWatch->messages.load());

	Sender madeAfter([&logger, logLast]
	{
		logger.information("logged by the thread");
		lastWords.say = logLast;
	});
	madeAfter.join();
	assertEqual (4, pWatch->messages.load());

	// the threads that have ended hold nothing back
	logger.setChannel(nullptr);
	assertTrue (pWatch->destroyed);
}


void LoggerTest::testShutdownDeliversQueued()
{
	// When shutdown() returns, an AsyncChannel has delivered what was logged
	// before and is destroyed, although its background thread was in the
	// middle of a message, also if there is another channel in front of it.
	Logger& logger = Logger::get("TestLogger.ShutdownDelivers");
	logger.setLevel(Message::PRIO_INFORMATION);

	auto pTarget = std::make_shared<Watch>();
	logger.setChannel(asyncChannel(pTarget));
	assertTrue (logMessages(logger, *pTarget));
	const Found attached = callWhileHeld(Logger::shutdown, *pTarget, *pTarget);
	assertEqual (MESSAGES, attached.messages);
	assertTrue (attached.destroyed);

	auto pBehind = std::make_shared<Watch>();
	logger.setChannel(splitter({asyncChannel(pBehind)}));
	assertTrue (logMessages(logger, *pBehind));
	const Found behind = callWhileHeld(Logger::shutdown, *pBehind, *pBehind);
	assertEqual (MESSAGES, behind.messages);
	assertTrue (behind.destroyed);
}


void LoggerTest::testShutdownDeliversToLogger()
{
	// A logger may be behind an AsyncChannel. It keeps its own channel until
	// the messages in the queue have got there.
	Logger& target = Logger::get("TestLogger.ShutdownTarget");
	target.setLevel(Message::PRIO_INFORMATION);
	auto pTarget = std::make_shared<Watch>();
	target.setChannel(new WatchedChannel(pTarget));

	Logger& logger = Logger::get("TestLogger.ShutdownToLogger");
	logger.setLevel(Message::PRIO_INFORMATION);
	logger.setChannel(new AsyncChannel(Channel::Ptr(&target, true)));
	assertTrue (logMessages(logger, *pTarget));
	const Found found = callWhileHeld(Logger::shutdown, *pTarget, *pTarget);
	assertEqual (MESSAGES, found.messages);
	assertTrue (found.destroyed);

	// The same for an AsyncChannel that the registry has let go of before.
	auto pRegistered = std::make_shared<Watch>();
	target.setChannel(new WatchedChannel(pRegistered));
	LoggingRegistry::defaultRegistry().registerChannel("LoggerTest.Async", new AsyncChannel(Channel::Ptr(&target, true)));
	logger.setChannel(LoggingRegistry::defaultRegistry().channelForName("LoggerTest.Async"));
	assertTrue (logMessages(logger, *pRegistered));
	const auto shutDown = []
	{
		LoggingRegistry::defaultRegistry().clear();
		Logger::shutdown();
	};
	const Found registered = callWhileHeld(shutDown, *pRegistered, *pRegistered);
	assertEqual (MESSAGES, registered.messages);
	assertTrue (registered.destroyed);
}


void LoggerTest::testShutdownWithMessageOnItsWay()
{
	// The same if another thread is in the middle of a message, in whatever
	// channel, which that message gets through.
	Logger& logger = Logger::get("TestLogger.ShutdownOnItsWay");
	logger.setLevel(Message::PRIO_INFORMATION);
	auto pTarget = std::make_shared<Watch>();
	logger.setChannel(new AsyncChannel(new WatchedChannel(pTarget)));

	Logger& other = Logger::get("TestLogger.ShutdownOnItsWay.Other");
	auto pHolder = std::make_shared<Watch>();
	pHolder->holding = true;
	other.setChannel(new WatchedChannel(pHolder));
	Sender sender([&other] { other.information("on its way while the loggers are shut down"); });
	assertTrue (pHolder->arrived.tryWait(Watch::TIMEOUT));

	assertTrue (logMessages(logger, *pTarget));
	letGo(*pTarget);
	const Clock start;
	const Found found = callWhileHeld(Logger::shutdown, *pHolder, *pTarget);
	assertTrue (!start.isElapsed(SOON));
	assertEqual (MESSAGES, found.messages);
	assertTrue (found.destroyed);
	assertTrue (pHolder->destroyed);
	assertTrue (!pHolder->destroyedInUse);

	// The calling thread destroys the channels, not the other one, which could
	// be gone before the AsyncChannel has delivered everything.
	const std::thread::id self = std::this_thread::get_id();
	assertTrue (pHolder->destroyedBy.load() == self);
	assertTrue (pTarget->destroyedBy.load() == self);
}


void LoggerTest::testShutdownWhileChannelIsReleased()
{
	// shutdown() waits for another thread that is about to release a channel,
	// which may be an AsyncChannel that delivers what is in its queue.
	Logger& logger = Logger::get("TestLogger.ShutdownReleased");
	auto pWatch = std::make_shared<Watch>();
	pWatch->holding = true;
	logger.setChannel(new LingeringChannel(pWatch));
	Sender replacing([&logger] { logger.setChannel(nullptr); });
	assertTrue (pWatch->arrived.tryWait(Watch::TIMEOUT));

	const Found found = callWhileHeld(Logger::shutdown, *pWatch, *pWatch);
	assertTrue (found.destroyed);
}


void LoggerTest::testShutdownWithMessageStuck()
{
	// shutdown() does not wait for ever for a message that does not get
	// through. The channels are released when it does so after all. But it
	// waits longer for another thread that is releasing a channel.
	Logger& replaced = Logger::get("TestLogger.ShutdownStuck.Replaced");
	auto pReleased = std::make_shared<Watch>();
	pReleased->holding = true;
	replaced.setChannel(new LingeringChannel(pReleased));
	Sender replacing([&replaced] { replaced.setChannel(nullptr); });
	assertTrue (pReleased->arrived.tryWait(Watch::TIMEOUT));

	Logger& logger = Logger::get("TestLogger.ShutdownStuck");
	logger.setLevel(Message::PRIO_INFORMATION);
	auto pWatch = std::make_shared<Watch>();
	pWatch->holding = true;
	logger.setChannel(new WatchedChannel(pWatch));
	Sender sender([&logger] { logger.information("stuck"); });
	assertTrue (pWatch->arrived.tryWait(Watch::TIMEOUT));

	const Found found = callWhileHeld(Logger::shutdown, *pReleased, *pReleased, LONGER);
	assertTrue (found.destroyed);
	assertTrue (!pWatch->destroyed);

	letGo(*pWatch);
	sender.join();
	assertTrue (pWatch->destroyed);
	assertTrue (!pWatch->destroyedInUse);
}


void LoggerTest::testShutdownDeliversReplacedByTarget()
{
	// A channel behind an AsyncChannel has replaced the AsyncChannel, and is
	// busy with that message for longer than shutdown() waits for a message.
	Logger& logger = Logger::get("TestLogger.ShutdownReplacedByTarget");
	logger.setLevel(Message::PRIO_INFORMATION);
	auto pHolder = std::make_shared<Watch>();
	auto pReplacing = std::make_shared<Watch>();
	pReplacing->holding = true;
	logger.setChannel(new AsyncChannel(new FormattingChannel(nullptr, splitter({new WatchedChannel(pHolder), new SelfReplacingChannel(logger, pReplacing)}))));
	assertTrue (logMessages(logger, *pHolder));
	letGo(*pHolder);
	assertTrue (pReplacing->arrived.tryWait(Watch::TIMEOUT));

	const Found found = callWhileHeld(Logger::shutdown, *pReplacing, *pReplacing, LONGER);
	assertEqual (MESSAGES, found.messages);
	assertTrue (found.destroyed);
}


void LoggerTest::testMessageThroughAfterShutdown()
{
	// shutdown() has not released an AsyncChannel that was replaced by its own
	// target, because of an older message that did not get through. The thread of
	// that message does not release it later on either: it would wait for the
	// target, which may end the program.
	Logger& logger = Logger::get("TestLogger.ThroughAfterShutdown");
	logger.setLevel(Message::PRIO_INFORMATION);
	auto pWatch = std::make_shared<Watch>();
	pWatch->holding = true;
	logger.setChannel(new WatchedChannel(pWatch));
	Sender sender([&logger] { logger.information("stuck"); });
	assertTrue (pWatch->arrived.tryWait(Watch::TIMEOUT));

	Logger& replaced = Logger::get("TestLogger.ThroughAfterShutdown.Replaced");
	replaced.setLevel(Message::PRIO_INFORMATION);
	auto pReplacing = std::make_shared<Watch>();
	pReplacing->holding = true;
	replaced.setChannel(new AsyncChannel(new FormattingChannel(nullptr, new SelfReplacingChannel(replaced, pReplacing))));
	replaced.information("replaces the AsyncChannel");
	assertTrue (pReplacing->arrived.tryWait(Watch::TIMEOUT));

	Logger::shutdown();
	letGo(*pWatch);
	sender.join();
	assertTrue (!pReplacing->destroyed);

	letGo(*pReplacing);
	Logger::shutdown();
	assertTrue (pReplacing->destroyed);
}


void LoggerTest::testShutdownByChannel()
{
	// A channel may call shutdown(), which then does not wait for the message
	// that the channel is busy with, and would not get anywhere if it did.
	Logger& logger = Logger::get("TestLogger.ShutdownByChannel");
	logger.setLevel(Message::PRIO_INFORMATION);

	auto pCalled = std::make_shared<Watch>();
	logger.setChannel(splitter({new CallingChannel(Logger::shutdown), new WatchedChannel(pCalled)}));
	const Clock start;
	logger.information("shut down by the channel");
	assertTrue (!start.isElapsed(SOON));
	assertEqual (1, pCalled->messages.load());
	assertTrue (pCalled->destroyed);
	assertTrue (!pCalled->destroyedInUse);

	// The same in the background thread of an AsyncChannel.
	auto pHolder = std::make_shared<Watch>();
	auto pCalledBehind = std::make_shared<Watch>();
	logger.setChannel(new AsyncChannel(splitter({new WatchedChannel(pHolder), new CallingChannel(Logger::shutdown), new WatchedChannel(pCalledBehind)})));
	assertTrue (logMessages(logger, *pHolder));
	letGo(*pHolder);
	assertTrue (pCalledBehind->arrived.tryWait(Watch::TIMEOUT));
	Logger::shutdown();
	assertEqual (MESSAGES, pCalledBehind->messages.load());
	assertTrue (pCalledBehind->destroyed);
	assertTrue (!pCalledBehind->destroyedInUse);
}


void LoggerTest::testShutdownByDestructor()
{
	// The destructor of a channel may call shutdown() as well, which then does
	// not wait until that channel is released.
	Logger& logger = Logger::get("TestLogger.ShutdownByDestructor");
	const Clock start;
	logger.setChannel(new LastCallChannel(Logger::shutdown));
	logger.setChannel(nullptr);
	assertTrue (!start.isElapsed(SOON));

	logger.setChannel(new LastCallChannel(Logger::shutdown));
	Logger::shutdown();
	assertTrue (!start.isElapsed(SOON));
}


void LoggerTest::testSetPropertyChannelGone()
{
	// If the channel that setProperty() is to attach to the loggers of a group
	// is taken out of the registry meanwhile, the call attaches it to all of
	// them, or to none and throws. The same if a null pointer is registered,
	// which detaches the channels that the loggers have. This is a stress test:
	// whether the channel goes just while the call is busy with the loggers is
	// left to chance.
	constexpr int ROUNDS = 2000;
	constexpr int LOGGERS = 50;

	const std::string group = "TestLogger.SetProperty";
	const std::string name = "LoggerTest.ChannelGone";
	std::vector<Logger*> loggers;
	for (int i = 0; i < LOGGERS; ++i) loggers.push_back(&Logger::get(group + ".Logger" + std::to_string(i)));

	const Channel::Ptr pChannel = new NullChannel;
	for (const bool attaching: {true, false})
	{
		const Channel::Ptr pRegistered = attaching ? pChannel : nullptr;
		const Channel::Ptr pBefore = attaching ? nullptr : pChannel;
		std::atomic<bool> stop{false};
		Sender registering([&stop, &name, &pRegistered]
		{
			while (!stop)
			{
				LoggingRegistry::defaultRegistry().registerChannel(name, pRegistered);
				Thread::yield();
				LoggingRegistry::defaultRegistry().unregisterChannel(name);
			}
		});

		bool halfDone = false;
		for (int round = 0; round < ROUNDS && !halfDone; ++round)
		{
			Logger::setChannel(group, pBefore);
			Channel::Ptr pExpected = pRegistered;
			try
			{
				Logger::setProperty(group, "channel", name);
			}
			catch (const NotFoundException&)
			{
				pExpected = pBefore;
			}
			halfDone = std::ranges::any_of(loggers, [&pExpected](const Logger* pLogger) { return pLogger->getChannel() != pExpected; });
		}
		stop = true;
		registering.join();
		Logger::setChannel(group, nullptr);
		assertTrue (!halfDone);
	}
}


void LoggerTest::testSetPropertyChannelLetGo()
{
	// setProperty() can be the last to have a reference to the channel that it
	// attaches, if others let go of it meanwhile. The destructor of the channel
	// may wait for a thread that asks for a logger. The many loggers keep the
	// call busy for a while, but whether the others are fast enough is left to
	// chance.
	constexpr int ROUNDS = 20;
	constexpr int LOGGERS = 5000;

	const std::string name = "LoggerTest.ChannelLetGo";
	const std::string others = "TestLogger.SetPropertyOther";
	for (int i = 0; i < LOGGERS; ++i) static_cast<void>(Logger::get(others + std::to_string(i)));
	Logger& logger = Logger::get("TestLogger.SetPropertyLetGo");

	bool couldLog = true;
	for (int round = 0; round < ROUNDS && couldLog; ++round)
	{
		auto pBystander = std::make_shared<Bystander>(
			[] { static_cast<void>(Logger::get("TestLogger.SetPropertyLetGo")); });
		LoggingRegistry::defaultRegistry().registerChannel(name, new LastWordsChannel(pBystander));
		Sender lettingGo([&logger, &name]
		{
			while (logger.getChannel() == nullptr) Thread::yield();
			LoggingRegistry::defaultRegistry().unregisterChannel(name);
			logger.setChannel(nullptr);
		});
		Logger::setProperty("TestLogger.SetPropertyLetGo", "channel", name);
		lettingGo.join();
		couldLog = pBystander->couldLog();
	}
	for (int i = 0; i < LOGGERS; ++i) Logger::destroy(others + std::to_string(i));
	assertTrue (couldLog);
}


void LoggerTest::testReplacedAsyncChannelDeliversQueued()
{
	// An AsyncChannel that is replaced in a logger has delivered what was
	// logged before and is destroyed when the call returns, although its
	// background thread was in the middle of a message.
	Logger& logger = Logger::get("TestLogger.ReplacedDelivers");
	logger.setLevel(Message::PRIO_INFORMATION);

	auto pReplaced = std::make_shared<Watch>();
	logger.setChannel(asyncChannel(pReplaced));
	assertTrue (logMessages(logger, *pReplaced));
	const Found replaced = callWhileHeld([&logger] { logger.setChannel(new NullChannel); }, *pReplaced, *pReplaced);
	assertEqual (MESSAGES, replaced.messages);
	assertTrue (replaced.destroyed);

	auto pReplacedByName = std::make_shared<Watch>();
	logger.setChannel(asyncChannel(pReplacedByName));
	assertTrue (logMessages(logger, *pReplacedByName));
	const Found replacedByName = callWhileHeld([] { Logger::setChannel("TestLogger.ReplacedDelivers", new NullChannel); }, *pReplacedByName, *pReplacedByName);
	assertEqual (MESSAGES, replacedByName.messages);
	assertTrue (replacedByName.destroyed);

	logger.setChannel(nullptr);
}


void LoggerTest::testAsyncChannelBehindReplaced()
{
	// If there is another channel in front of the AsyncChannel, the call that
	// replaces it does not wait for the message. Every message is delivered,
	// and the channels are destroyed when other threads go on logging.
	Logger& logger = Logger::get("TestLogger.BehindReplaced");
	logger.setLevel(Message::PRIO_INFORMATION);

	auto pBehindSplitter = std::make_shared<Watch>();
	logger.setChannel(splitter({asyncChannel(pBehindSplitter)}));
	assertTrue (logMessages(logger, *pBehindSplitter));
	logger.setChannel(new NullChannel);
	assertTrue (!pBehindSplitter->destroyed);
	letGo(*pBehindSplitter);
	assertTrue (logUntilDestroyed(logger, *pBehindSplitter));
	assertEqual (MESSAGES, pBehindSplitter->messages.load());

	auto pBehindFormatting = std::make_shared<Watch>();
	AutoPtr<FormattingChannel> pFormattingChannel = new FormattingChannel(nullptr, asyncChannel(pBehindFormatting));
	logger.setChannel(pFormattingChannel);
	assertTrue (logMessages(logger, *pBehindFormatting));
	pFormattingChannel->setChannel(new NullChannel);
	assertTrue (!pBehindFormatting->destroyed);
	letGo(*pBehindFormatting);
	assertTrue (logUntilDestroyed(logger, *pBehindFormatting));
	assertEqual (MESSAGES, pBehindFormatting->messages.load());

	logger.setChannel(nullptr);
}


void LoggerTest::testAsyncChannelReplacedByItsTarget()
{
	// A channel behind an AsyncChannel, and so the background thread itself,
	// may replace the AsyncChannel in its logger.
	Logger& logger = Logger::get("TestLogger.ReplacedByTarget");
	logger.setLevel(Message::PRIO_INFORMATION);

	auto pHolder = std::make_shared<Watch>();
	auto pReplacing = std::make_shared<Watch>();
	logger.setChannel(new AsyncChannel(splitter({new WatchedChannel(pHolder), new SelfReplacingChannel(logger, pReplacing)})));
	assertTrue (logMessages(logger, *pHolder));
	letGo(*pHolder);
	assertTrue (pReplacing->arrived.tryWait(Watch::TIMEOUT));
	assertTrue (logUntilDestroyed(logger, *pReplacing));
	assertEqual (MESSAGES, pReplacing->messages.load());
	assertTrue (!pReplacing->destroyedInUse);

	logger.setChannel(nullptr);
}


void LoggerTest::testAsyncChannelReplacedWhileTargetLogs()
{
	// A channel behind an AsyncChannel, and so the background thread itself,
	// may log through the logger that lets go of the AsyncChannel meanwhile.
	// This is a stress test: whether the logger does so just in the middle
	// of such a message is left to chance.
	constexpr int ROUNDS = 100;

	Logger& logger = Logger::get("TestLogger.ReplacedWhileTargetLogs");
	logger.setLevel(Message::PRIO_INFORMATION);
	for (int round = 0; round < ROUNDS; ++round)
	{
		auto logBack = [&logger, left = MESSAGES]() mutable
		{
			if (left-- > 0) logger.information("logged by the target");
		};
		auto pTarget = std::make_shared<Watch>();
		logger.setChannel(new AsyncChannel(splitter({new CallingChannel(logBack), new WatchedChannel(pTarget)})));
		for (int i = 0; i < MESSAGES; ++i) logger.information("logged before");
		assertTrue (pTarget->arrived.tryWait(Watch::TIMEOUT));
		logger.setChannel(new NullChannel);
		assertTrue (pTarget->destroyed);
		assertTrue (pTarget->messages >= MESSAGES);
	}

	logger.setChannel(nullptr);
}


void LoggerTest::testBackgroundThread()
{
	// A background thread leaves it to another thread to release what it was
	// the last to use. That is over when its mark is gone.
	Logger& logger = Logger::get("TestLogger.BackgroundThread");
	logger.setLevel(Message::PRIO_INFORMATION);
	auto logOne = [&logger] { logger.information("on its way"); };
	AutoPtr<OwnerChannel> pOwner = new OwnerChannel;
	AutoPtr<OwnerChannel> pInnerOwner = new OwnerChannel;

	auto pLeft = std::make_shared<Watch>();
	pLeft->holding = true;
	logger.setChannel(new WatchedChannel(pLeft));
	Sender background([&pOwner, &pInnerOwner, logOne]
	{
		const OwnerChannel::BackgroundThread mark(*pOwner);
		{
			const OwnerChannel::BackgroundThread innerMark(*pInnerOwner);
		}
		logOne();
	});
	assertTrue (pLeft->arrived.tryWait(Watch::TIMEOUT));
	logger.setChannel(new NullChannel);
	letGo(*pLeft);
	background.join();
	assertTrue (!pLeft->destroyed);
	logOne();
	assertTrue (pLeft->destroyed);

	auto pReleased = std::make_shared<Watch>();
	pReleased->holding = true;
	logger.setChannel(new WatchedChannel(pReleased));
	Sender ordinary([&pOwner, logOne]
	{
		{
			const OwnerChannel::BackgroundThread mark(*pOwner);
		}
		logOne();
	});
	assertTrue (pReleased->arrived.tryWait(Watch::TIMEOUT));
	logger.setChannel(new NullChannel);
	letGo(*pReleased);
	ordinary.join();
	assertTrue (pReleased->destroyed);

	logger.setChannel(nullptr);
}


void LoggerTest::testChannelsReleasedAtExit()
{
	// TestApp writes the last line, "released", when the channel in front of
	// its FileChannel is destroyed. That happens only when the AsyncChannel is
	// destroyed, after its worker has written every message, and at exit only
	// through the release of the channels, so neither the line count nor the
	// last line depends on how fast the worker is. The worker passes every
	// message through a FormattingChannel, slowly, so it is still there when
	// TestApp's main() returns.
#if defined(_WIN32)
	// The pause of 1 ms per message lasts a timer tick of about 15 ms there.
	constexpr int COUNT = 200;
#else
	constexpr int COUNT = 1000;
#endif
	doTestReleasedAtExit("-log-async", COUNT);

	// Also if the logger has let go of the channels before.
	doTestReleasedAtExit("-log-async-replaced", COUNT);

	// Also if a logger is behind the AsyncChannel.
	doTestReleasedAtExit("-log-async-logger", COUNT);

	// Also if a channel of another logger detaches all channels and ends the
	// program: its message does not get through.
	doTestReleasedAtExit("-log-async-exit", COUNT);

	// Another thread that logs does not take over the release of a channel: the
	// program would end before it is done.
	doTestReleasedAtExit("-release-while-exiting", 1);

	// A thread that is already releasing a channel when another channel ends the
	// program gets the time for that.
	doTestReleasedAtExit("-exit-while-releasing", 1);

	// Another thread that goes on replacing channels does not keep the program
	// from ending.
	doTestReleasedAtExit("-log-async-replacing", COUNT);

	// A channel that a background thread lets go of at exit is released as well.
	doTestReleasedAtExit("-log-async-late", COUNT);
}


void LoggerTest::testMessageOnItsWayAtExit()
{
	// The message of another thread gets to its channel before the channel
	// is released.
	doTestReleasedAtExit("-log-while-exiting", 1);

	// Also if the background thread of another channel ends the program.
	doTestReleasedAtExit("-log-while-channel-exits", 1);
}


void LoggerTest::testMessageStuckAtExit()
{
	// If the messages of other threads do not get through in time, their
	// channels are never destroyed, whether they were replaced before or not.
	// All other channels are released, also one with a message that is on its
	// way only for a while.
	constexpr int COUNT = 100;
	doTestReleasedAtExit("-log-async-stuck", COUNT);
}


void LoggerTest::testChannelEndsProgram()
{
	// A channel may end the program, in the background thread of an AsyncChannel
	// or in the middle of a message of any other thread. That thread does not
	// wait for itself: it leaves the channel alone whose background thread it
	// is, and those that it was using when they were replaced. It releases the
	// others like a thread that returns from main().
#if defined(_WIN32) && defined(POCO_DLL)
	constexpr int COUNT = 0;
#else
	constexpr int COUNT = 100;
#endif
	doTestReleasedAtExit("-log-async-exit-front", COUNT);
	doTestReleasedAtExit("-log-async-exit-splitter", COUNT);
	doTestReleasedAtExit("-log-async-exit-async", COUNT);
	doTestReleasedAtExit("-log-async-exit-formatting", COUNT);

	// Without other messages: the release by the logger would wait for them, and
	// the registry would not have the last reference to the channel.
	doTestReleasedAtExit("-log-async-exit-registered", 0);

	// The same with another thread that logs: it does not release the channel,
	// since it would wait for the background thread, and a static object may
	// wait for it.
	doTestReleasedAtExit("-log-async-exit-joined", 0);
}


void LoggerTest::doTestReleasedAtExit([[maybe_unused]] const std::string& option, [[maybe_unused]] int count)
{
#if defined(_WIN32) && defined(POCO_DLL)
	// ExitProcess ends all other threads before the DLL's static objects are destroyed, so that no message gets through.
	if (count > 0) return;
#endif

#if !defined(POCO_VXWORKS) && !defined(POCO_NO_FORK_EXEC)
	std::string name("TestApp");
#if defined(_DEBUG)
	name += "d";
#endif

	constexpr long EXIT_TIMEOUT = 30000;
	Poco::TemporaryFile logFile;
	std::vector<std::string> args;
	args.push_back(option);
	args.push_back(logFile.path());
	args.push_back(std::to_string(count));
	Poco::ProcessHandle ph = Poco::Process::launch(name, args);
	// Not with tryWait(): on Windows the exit code is there before the static
	// objects of a DLL are destroyed.
	int rc = -1;
	Event ended;
	Sender waiting([&ph, &rc, &ended]
	{
		rc = ph.wait();
		ended.set();
	});
	const bool inTime = ended.tryWait(EXIT_TIMEOUT);
	if (!inTime) Poco::Process::kill(ph);
	waiting.join();
	assertTrue (inTime);
	assertEqual (0, rc);

	Poco::FileInputStream istr(logFile.path());
	int lines = 0;
	std::string line;
	std::string lastLine;
	while (std::getline(istr, line))
	{
		// LogFile ends lines with "\r\n" on Windows.
		if (!line.empty() && line.back() == '\r') line.pop_back();
		++lines;
		lastLine = line;
	}
	assertEqual (count + 1, lines);
	assertEqual (std::string("released"), lastLine);
#endif
}


void LoggerTest::setUp()
{
	Logger::shutdown();
}


void LoggerTest::tearDown()
{
}


CppUnit::Test* LoggerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("LoggerTest");

	CppUnit_addTest(pSuite, LoggerTest, testLogger);
	CppUnit_addTest(pSuite, LoggerTest, testFormat);
	CppUnit_addTest(pSuite, LoggerTest, testFormatAny);
	CppUnit_addTest(pSuite, LoggerTest, testDump);
	CppUnit_addTest(pSuite, LoggerTest, testFormatThreadName);
	CppUnit_addTest(pSuite, LoggerTest, testFormatStdThreadName);
	CppUnit_addTest(pSuite, LoggerTest, testLoggerRefSurvivesShutdown);
	CppUnit_addTest(pSuite, LoggerTest, testConcurrentChannelReplacement);
	CppUnit_addTest(pSuite, LoggerTest, testConcurrentShutdown);
	CppUnit_addTest(pSuite, LoggerTest, testLogDuringDestructionOfReplaced);
	CppUnit_addTest(pSuite, LoggerTest, testGetDuringDestructionOfDetached);
	CppUnit_addTest(pSuite, LoggerTest, testGetDuringDestroy);
	CppUnit_addTest(pSuite, LoggerTest, testLookUpDuringUnregister);
	CppUnit_addTest(pSuite, LoggerTest, testConcurrentSetLevel);
	CppUnit_addTest(pSuite, LoggerTest, testReplacedChannelReleased);
	CppUnit_addTest(pSuite, LoggerTest, testReplaceChannelWithMessageOnItsWay);
	CppUnit_addTest(pSuite, LoggerTest, testReplaceFormatterWithMessageOnItsWay);
	CppUnit_addTest(pSuite, LoggerTest, testReplacedChannelNotKeptByLaterMessage);
	CppUnit_addTest(pSuite, LoggerTest, testChannelReplacesItself);
	CppUnit_addTest(pSuite, LoggerTest, testLogWhileThreadEnds);
	CppUnit_addTest(pSuite, LoggerTest, testShutdownDeliversQueued);
	CppUnit_addTest(pSuite, LoggerTest, testShutdownDeliversToLogger);
	CppUnit_addTest(pSuite, LoggerTest, testShutdownWithMessageOnItsWay);
	CppUnit_addTest(pSuite, LoggerTest, testShutdownWhileChannelIsReleased);
	CppUnit_addTest(pSuite, LoggerTest, testShutdownWithMessageStuck);
	CppUnit_addTest(pSuite, LoggerTest, testShutdownDeliversReplacedByTarget);
	CppUnit_addTest(pSuite, LoggerTest, testMessageThroughAfterShutdown);
	CppUnit_addTest(pSuite, LoggerTest, testShutdownByChannel);
	CppUnit_addTest(pSuite, LoggerTest, testShutdownByDestructor);
	CppUnit_addTest(pSuite, LoggerTest, testSetPropertyChannelGone);
	CppUnit_addTest(pSuite, LoggerTest, testSetPropertyChannelLetGo);
	CppUnit_addTest(pSuite, LoggerTest, testReplacedAsyncChannelDeliversQueued);
	CppUnit_addTest(pSuite, LoggerTest, testAsyncChannelBehindReplaced);
	CppUnit_addTest(pSuite, LoggerTest, testAsyncChannelReplacedByItsTarget);
	CppUnit_addTest(pSuite, LoggerTest, testAsyncChannelReplacedWhileTargetLogs);
	CppUnit_addTest(pSuite, LoggerTest, testBackgroundThread);
	CppUnit_addTest(pSuite, LoggerTest, testChannelsReleasedAtExit);
	CppUnit_addTest(pSuite, LoggerTest, testMessageOnItsWayAtExit);
	CppUnit_addTest(pSuite, LoggerTest, testMessageStuckAtExit);
	CppUnit_addTest(pSuite, LoggerTest, testChannelEndsProgram);

	return pSuite;
}
