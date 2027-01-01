//
// FileChannelTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "FileChannelTest.h"
#include "TimezoneGuard.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/FileChannel.h"
#include "Poco/Message.h"
#include "Poco/AutoPtr.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Thread.h"
#include "Poco/File.h"
#include "Poco/Path.h"
#include "Poco/Timestamp.h"
#include "Poco/Timespan.h"
#include "Poco/DateTime.h"
#include "Poco/LocalDateTime.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/DateTimeFormat.h"
#include "Poco/NumberFormatter.h"
#include "Poco/DirectoryIterator.h"
#include "Poco/Exception.h"
#include "Poco/RotateStrategy.h"
#include "Poco/ArchiveStrategy.h"
#include "Poco/PurgeStrategy.h"
#include "Poco/Event.h"
#include "Poco/FileStream.h"
#include "Poco/LogFile.h"
#include "Poco/Clock.h"
#include "Poco/DateTimeParser.h"
#include "Poco/String.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <thread>
#include <vector>
#include <iostream>


using Poco::FileChannel;
using Poco::FileInputStream;
using Poco::Message;
using Poco::AutoPtr;
using Poco::Event;
using Poco::TemporaryFile;
using Poco::Thread;
using Poco::File;
using Poco::Path;
using Poco::Timestamp;
using Poco::NumberFormatter;
using Poco::DateTime;
using Poco::LocalDateTime;
using Poco::DateTimeFormatter;
using Poco::DateTimeFormat;
using Poco::DirectoryIterator;
using Poco::InvalidArgumentException;


namespace
{
	class RotationTestClock final: public Timestamp
		/// Takes its default value from the clock set by the test.
	{
	public:
		RotationTestClock();
			/// Samples the current test time.

		static void set(const Timestamp& now);
			/// Sets the time returned by subsequent samples.

	private:
		static Timestamp _now;
	};


	Timestamp RotationTestClock::_now;


	RotationTestClock::RotationTestClock(): Timestamp(_now)
	{
	}


	void RotationTestClock::set(const Timestamp& now)
	{
		_now = now;
	}


	struct FixedTime
		/// Gives every archive the same timestamp.
	{
		[[nodiscard]] Timestamp timestamp() const
		{
			return DateTime(2026, 12, 15, 10, 20, 30, 400).timestamp();
		}
	};


	template <class DT>
	[[nodiscard]] Timestamp instant(const DT& time)
		/// Returns the instant of the given DateTime or LocalDateTime.
	{
		return Timestamp::fromUtcTime(time.utcTime());
	}


	void writeFile(const std::string& path, const std::string& text, const Timestamp& modified)
		/// Writes text into the file at path and sets its modification time.
	{
		Poco::FileOutputStream ostr(path);
		ostr << text << '\n';
		ostr.close();
		File(path).setLastModified(modified);
	}


	[[nodiscard]] std::string firstLine(const std::string& path)
		/// Returns the first line of the file at path, without the line end.
	{
		FileInputStream istr(path);
		std::string line;
		std::getline(istr, line);
		return Poco::trimRight(line);
	}


	[[nodiscard]] std::unique_ptr<Poco::LogFile> archiveLogFile(Poco::ArchiveStrategy& strategy, const std::string& path)
		/// Opens the log file at path, archives it and returns the new log file.
	{
		auto pFile = std::make_unique<Poco::LogFile>(path);
		return std::unique_ptr<Poco::LogFile>(strategy.archive(pFile.release()));
	}


	class CountingFileChannel: public FileChannel
		/// Counts the calls of open().
	{
	public:
		using FileChannel::FileChannel;

		void open() override
		{
			++opened;
			FileChannel::open();
		}

		int opened = 0;
	};


	class HeldPurgeStrategy: public Poco::PurgeStrategy
		/// A purge strategy that waits in a purge until the test has
		/// replaced it, and tells whether it is still there then.
	{
	public:
		struct State
		{
			Event purging;
			Event replaced;
			Event purged;
			std::atomic<bool> destroyed{false};
			std::atomic<bool> thereWhenReplaced{false};
		};

		explicit HeldPurgeStrategy(std::shared_ptr<State> pState):
			_pState(std::move(pState))
		{
		}

		~HeldPurgeStrategy() override
		{
			_pState->destroyed = true;
		}

		void purge(const std::string&) override
		{
			std::shared_ptr<State> pState = _pState;
			pState->purging.set();
			if (pState->replaced.tryWait(TIMEOUT)) pState->thereWhenReplaced = !pState->destroyed;
			pState->purged.set();
		}

		static constexpr long TIMEOUT = 10000;

	private:
		std::shared_ptr<State> _pState;
	};


	template <typename DT, typename Now>
	concept HasRotateAtTimeStrategy = requires { typename Poco::RotateAtTimeStrategy<DT, Now>; };
		/// True if RotateAtTimeStrategy takes the time type DT and the clock type Now.
}


FileChannelTest::FileChannelTest(const std::string& name): CppUnit::TestCase(name)
{
}


FileChannelTest::~FileChannelTest() = default;


void FileChannelTest::testRotateNever()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "never");
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
		}
		File f(name);
		assertTrue (f.exists());
		f = name + ".0";
		assertTrue (!f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testFlushing()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_FLUSH, "false");
		pChannel->open();
		Message msg("source", "01234567890123456789", Message::PRIO_INFORMATION);
		pChannel->log(msg);

		// File shall be there and have content after writing first message.
		File f(name);
		assertTrue (f.exists());
		assertTrue (f.getSize() >= 20);

		Timestamp::TimeDiff noFlushTime;
		{
			Timestamp start;
			for (int i = 0; i < 2000; ++i)
			{
				pChannel->log(msg);
			}
			pChannel->close();
			Timestamp end;
			noFlushTime = end-start;
		}
		Timestamp::TimeDiff flushTime;
		{
			pChannel->setProperty(FileChannel::PROP_FLUSH, "true");
			pChannel->open();
			Timestamp start;
			for (int i = 0; i < 2000; ++i)
			{
				pChannel->log(msg);
			}
			pChannel->close();
			Timestamp end;
			flushTime = end-start;
		}

		// Writing to channel with flushing is expected to be slower.
		assertTrue(flushTime > noFlushTime);
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testOpenCalledByLog()
{
	// A message that finds the channel closed opens it by a call to
	// open(), which a subclass may have overridden.
	std::string name = filename();
	try
	{
		AutoPtr<CountingFileChannel> pChannel = new CountingFileChannel(name);
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		pChannel->log(msg);
		assertEqual (1, pChannel->opened);
		pChannel->log(msg);
		assertEqual (1, pChannel->opened);
		pChannel->close();
		pChannel->log(msg);
		assertEqual (2, pChannel->opened);
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testPurgeStrategyReplacedDuringPurge()
{
	// The thread that compresses an archived file purges when it is done.
	// A purge strategy that is replaced meanwhile is there until that
	// purge has returned.
	std::string name = filename();
	try
	{
		auto pState = std::make_shared<HeldPurgeStrategy::State>();
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "1 K");
		pChannel->setProperty(FileChannel::PROP_ARCHIVE, "number");
		pChannel->setProperty(FileChannel::PROP_COMPRESS, "true");
		pChannel->setPurgeStrategy(new HeldPurgeStrategy(pState));

		// enough for the file to be rotated once, and not twice
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 60; ++i)
		{
			pChannel->log(msg);
		}

		const bool purging = pState->purging.tryWait(HeldPurgeStrategy::TIMEOUT);
		pChannel->setPurgeStrategy(new Poco::NullPurgeStrategy);
		pState->replaced.set();
		const bool purged = pState->purged.tryWait(HeldPurgeStrategy::TIMEOUT);
		pChannel->close();

		assertTrue (purging);
		assertTrue (purged);
		assertTrue (pState->thereWhenReplaced);
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testConcurrentOpenClose()
{
	// Messages are logged to a channel that another thread closes and
	// opens again and again, while a third asks it for its size and
	// replaces its rotation strategy: a message opens the file if it
	// has to, and none is lost.
	constexpr int THREADS = 4;
	constexpr int ROUNDS = 500;
	constexpr long TIMEOUT = 10000;

	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);

		std::atomic<bool> stop(false);
		std::atomic<int> logged(0);
		std::atomic<int> failed(0);
		Event loggedOne;
		std::vector<std::thread> threads;
		for (int i = 0; i < THREADS; ++i)
		{
			threads.emplace_back([&]()
			{
				Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
				while (!stop)
				{
					try
					{
						pChannel->log(msg);
						++logged;
					}
					catch (...)
					{
						++failed;
					}
					loggedOne.set();
				}
			});
		}

		threads.emplace_back([&]()
		{
			while (!stop)
			{
				try
				{
					static_cast<void>(pChannel->size());
					static_cast<void>(pChannel->creationDate());
					static_cast<void>(pChannel->getProperty(FileChannel::PROP_PATH));
					pChannel->setRotationStrategy(new Poco::NullRotateStrategy);
				}
				catch (...)
				{
					++failed;
				}
			}
		});

		// Closing takes turns with logging, so that every round meets
		// messages that are being logged.
		int rounds = 0;
		try
		{
			while (rounds < ROUNDS && loggedOne.tryWait(TIMEOUT))
			{
				pChannel->close();
				pChannel->open();
				++rounds;
			}
		}
		catch (...)
		{
			++failed;
		}
		stop = true;
		for (auto& t: threads)
		{
			t.join();
		}
		pChannel->close();

		assertEqual (ROUNDS, rounds);
		assertEqual (0, failed.load());

		FileInputStream istr(name);
		std::string line;
		int lines = 0;
		while (std::getline(istr, line)) ++lines;
		assertEqual (logged.load(), lines);
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testPathWhileSetPath()
{
	// The path is read while another thread sets it: every path read is
	// one that was set.
	// Only ThreadSanitizer shows the unlocked read reliably.
	constexpr int ROUNDS = 10000;
	const std::string first = "log_path_first.log";
	const std::string second = "log_path_second_with_a_longer_name.log";

	AutoPtr<FileChannel> pChannel = new FileChannel(first);
	std::atomic<bool> stop(false);
	std::thread setter([&]()
	{
		for (int i = 0; i < ROUNDS; ++i)
		{
			pChannel->setProperty(FileChannel::PROP_PATH, i % 2 == 0 ? second : first);
		}
		stop = true;
	});

	int unexpected = 0;
	while (!stop)
	{
		const std::string path = pChannel->path();
		if (path != first && path != second) ++unexpected;
	}
	setter.join();

	assertEqual (0, unexpected);
	assertEqual (first, pChannel->path());
}


void FileChannelTest::testRotateBySize()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "2 K");
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
		}
		File f(name + ".0");
		assertTrue (f.exists());
		f = name + ".1";
		assertTrue (f.exists());
		f = name + ".2";
		assertTrue (!f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testRotateBySizeUnits()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "1 G");
		assertTrue (pChannel->getProperty(FileChannel::PROP_ROTATION) == "1 G");
		pChannel->setProperty(FileChannel::PROP_ROTATION, "4 G");
		assertTrue (pChannel->getProperty(FileChannel::PROP_ROTATION) == "4 G");
		try
		{
			pChannel->setProperty(FileChannel::PROP_ROTATION, "1 X");
			fail("must fail");
		}
		catch (InvalidArgumentException&)
		{
		}
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
		}
		File f(name);
		assertTrue (f.exists());
		f = name + ".0";
		assertTrue (!f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testRotationOverflow()
{
	AutoPtr<FileChannel> pChannel = new FileChannel(filename());
	pChannel->setProperty(FileChannel::PROP_ROTATION, "2 K");
	const auto assertRejected = [&](const std::string& rotation)
	{
		try
		{
			pChannel->setProperty(FileChannel::PROP_ROTATION, rotation);
			fail("must fail: " + rotation);
		}
		catch (InvalidArgumentException& exc)
		{
			// Rejected as a rotation value, not by a strategy that got a wrapped number.
			assertTrue (exc.message().find(rotation) != std::string::npos);
		}
		assertTrue (pChannel->getProperty(FileChannel::PROP_ROTATION) == "2 K");
	};
	assertRejected("99999999999999999 K");
	assertRejected("99999999999999 M");
	assertRejected("99999999999 G");
	assertRejected("1234567890123456789012345");
	assertRejected("99999999999 months");
	assertRejected("999999999999 minutes");
}


void FileChannelTest::testRotateByAge()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "2 seconds");
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 15; ++i)
		{
			pChannel->log(msg);
			Thread::sleep(300);
		}
		File f(name + ".0");
		assertTrue (f.exists());
		f = name + ".1";
		assertTrue (f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testRotateAtTimeDayUTC()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_TIMES, "utc");
		pChannel->setProperty(FileChannel::PROP_ROTATION, rotation<DateTime>(DAY_HOUR_MIN));
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		int min = DateTime().minute();
		while (DateTime().minute() == min)
		{
			pChannel->log(msg);
			Thread::sleep(1000);
		}
		pChannel->log(msg);
		File f(name + ".0");
		assertTrue (f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testRotateAtTimeDayLocal()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_TIMES, "local");
		pChannel->setProperty(FileChannel::PROP_ROTATION, rotation<LocalDateTime>(DAY_HOUR_MIN));
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		int min = DateTime().minute();
		while (DateTime().minute() == min)
		{
			pChannel->log(msg);
			Thread::sleep(1000);
		}
		pChannel->log(msg);
		File f(name + ".0");
		assertTrue (f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testRotateAtTimeHourUTC()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_TIMES, "utc");
		pChannel->setProperty(FileChannel::PROP_ROTATION, rotation<DateTime>(HOUR_MIN));
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		int min = DateTime().minute();
		while (DateTime().minute() == min)
		{
			pChannel->log(msg);
			Thread::sleep(1000);
		}
		pChannel->log(msg);
		File f(name + ".0");
		assertTrue (f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testRotateAtTimeHourLocal()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_TIMES, "local");
		pChannel->setProperty(FileChannel::PROP_ROTATION, rotation<LocalDateTime>(HOUR_MIN));
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		int min = DateTime().minute();
		while (DateTime().minute() == min)
		{
			pChannel->log(msg);
			Thread::sleep(1000);
		}
		pChannel->log(msg);
		File f(name + ".0");
		assertTrue (f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testRotateAtTimeMinUTC()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_TIMES, "utc");
		pChannel->setProperty(FileChannel::PROP_ROTATION, rotation<DateTime>(MIN));
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		int min = DateTime().minute();
		while (DateTime().minute() == min)
		{
			pChannel->log(msg);
			Thread::sleep(1000);
		}
		pChannel->log(msg);
		File f(name + ".0");
		assertTrue (f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testRotateAtTimeMinLocal()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_TIMES, "local");
		pChannel->setProperty(FileChannel::PROP_ROTATION, rotation<LocalDateTime>(MIN));
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		int min = DateTime().minute();
		while (DateTime().minute() == min)
		{
			pChannel->log(msg);
			Thread::sleep(1000);
		}
		pChannel->log(msg);
		File f(name + ".0");
		assertTrue (f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testRotateAtTimeDaily()
{
	RotationTestClock::set(instant(DateTime(2024, 1, 1, 9)));
	Poco::RotateAtTimeStrategy<DateTime, RotationTestClock> strategy("09:00");
	RotationTestClock::set(instant(DateTime(2024, 1, 2, 8, 59)));
	assertFalse (strategy.mustRotate(nullptr));
	RotationTestClock::set(instant(DateTime(2024, 1, 2, 9)));
	assertTrue (strategy.mustRotate(nullptr));
	assertFalse (strategy.mustRotate(nullptr));
}


template <class DT>
void FileChannelTest::checkRotateAtTimeAfterClockJump()
{
	const auto check = [this](const std::string& rotation, const DT& jump, const DT& deadline)
	{
		RotationTestClock::set(instant(DT(2024, 1, 1, 9)));
		Poco::RotateAtTimeStrategy<DT, RotationTestClock> strategy(rotation);
		RotationTestClock::set(instant(jump));
		assertTrue (strategy.mustRotate(nullptr));
		assertFalse (strategy.mustRotate(nullptr));

		// Miss one more rotation and catch up one millisecond before the following deadline.
		RotationTestClock::set(instant(deadline - Poco::Timespan(Poco::Timespan::MILLISECONDS)));
		assertTrue (strategy.mustRotate(nullptr));
		assertFalse (strategy.mustRotate(nullptr));
		RotationTestClock::set(instant(deadline));
		assertTrue (strategy.mustRotate(nullptr));
		assertFalse (strategy.mustRotate(nullptr));
	};

	check(":15", DT(2024, 1, 5, 9, 15), DT(2024, 1, 5, 11, 15));
	check("09:00", DT(2024, 1, 5, 9), DT(2024, 1, 7, 9));
	check("Mon,09:00", DT(2024, 1, 15, 9), DT(2024, 1, 29, 9));
}


void FileChannelTest::testRotateAtTimeAfterClockJump()
{
	checkRotateAtTimeAfterClockJump<DateTime>();
	checkRotateAtTimeAfterClockJump<LocalDateTime>();
}


template <class DT>
void FileChannelTest::checkRotateAtTimeAfterClockJumpBack()
{
	const auto check = [this](const std::string& rotation, const DT& jump, const DT& deadline)
	{
		RotationTestClock::set(instant(DT(2024, 1, 1, 9)));
		Poco::RotateAtTimeStrategy<DT, RotationTestClock> strategy(rotation);
		RotationTestClock::set(instant(jump));
		assertFalse (strategy.mustRotate(nullptr));
		RotationTestClock::set(instant(deadline - Poco::Timespan(Poco::Timespan::MILLISECONDS)));
		assertFalse (strategy.mustRotate(nullptr));
		RotationTestClock::set(instant(deadline));
		assertTrue (strategy.mustRotate(nullptr));
		assertFalse (strategy.mustRotate(nullptr));
	};

	check(":15", DT(2021, 6, 1, 9, 20), DT(2021, 6, 1, 10, 15));
	check("09:00", DT(2021, 6, 1, 10), DT(2021, 6, 2, 9));
	check("Mon,09:00", DT(2021, 6, 1, 10), DT(2021, 6, 7, 9));

	// A step back that passes no rotation time keeps the next rotation time.
	RotationTestClock::set(instant(DT(2024, 1, 1, 9)));
	Poco::RotateAtTimeStrategy<DT, RotationTestClock> strategy("09:00");
	RotationTestClock::set(instant(DT(2024, 1, 2, 9, 0, 5)));
	assertTrue (strategy.mustRotate(nullptr));
	RotationTestClock::set(instant(DT(2024, 1, 2, 9, 0, 1)));
	assertFalse (strategy.mustRotate(nullptr));
	RotationTestClock::set(instant(DT(2024, 1, 3, 9) - Poco::Timespan(Poco::Timespan::MILLISECONDS)));
	assertFalse (strategy.mustRotate(nullptr));
	RotationTestClock::set(instant(DT(2024, 1, 3, 9)));
	assertTrue (strategy.mustRotate(nullptr));

	// A step back across the rotation time just passed rotates again at that time.
	RotationTestClock::set(instant(DT(2024, 1, 3, 8, 59, 59)));
	assertFalse (strategy.mustRotate(nullptr));
	RotationTestClock::set(instant(DT(2024, 1, 3, 9)));
	assertTrue (strategy.mustRotate(nullptr));
}


void FileChannelTest::testRotateAtTimeAfterClockJumpBack()
{
	checkRotateAtTimeAfterClockJumpBack<DateTime>();
	checkRotateAtTimeAfterClockJumpBack<LocalDateTime>();
}


void FileChannelTest::testRotateAtTimeAcrossOffsetChange()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// CET: forward on 2024-03-31, back on 2024-10-27, both at 01:00 UTC.
	TimezoneGuard guard("CET-1CEST,M3.5.0,M10.5.0/3");
	const auto check = [this](const std::string& rotation, const DateTime& start, const DateTime& deadline)
	{
		RotationTestClock::set(instant(start));
		Poco::RotateAtTimeStrategy<LocalDateTime, RotationTestClock> strategy(rotation);
		RotationTestClock::set(instant(deadline - Poco::Timespan(Poco::Timespan::MILLISECONDS)));
		assertFalse (strategy.mustRotate(nullptr));
		RotationTestClock::set(instant(deadline));
		assertTrue (strategy.mustRotate(nullptr));
		assertFalse (strategy.mustRotate(nullptr));
	};

	check("09:00", DateTime(2024, 3, 30, 11), DateTime(2024, 3, 31, 7));
	// 02:30 local time does not exist on 2024-03-31.
	check("02:30", DateTime(2024, 3, 30, 11), DateTime(2024, 4, 1, 0, 30));
	check(":30", DateTime(2024, 3, 31, 0, 45), DateTime(2024, 3, 31, 1, 30));
	// 02:30 local time occurs twice on 2024-10-27, at 00:30 and 01:30 UTC.
	check(":30", DateTime(2024, 10, 27, 0, 15), DateTime(2024, 10, 27, 0, 30));
	check(":30", DateTime(2024, 10, 27, 0, 45), DateTime(2024, 10, 27, 1, 30));
	// A daily rotation time in the repeated hour is taken once.
	check("02:30", DateTime(2024, 10, 26, 11), DateTime(2024, 10, 27, 0, 30));
	check("02:30", DateTime(2024, 10, 27, 0, 30), DateTime(2024, 10, 28, 1, 30));
	check("02:30", DateTime(2024, 10, 27, 0, 45), DateTime(2024, 10, 28, 1, 30));
#endif
}


void FileChannelTest::testRotateByAgeAfterClockJumpBack()
{
	// A creation date in the future simulates the clock going back.
	const std::string name = filename();
	try
	{
		{
			Poco::LogFile logFile(name);
			logFile.write("# Log file created/rotated " + DateTimeFormatter::format(DateTime(2060, 1, 1), DateTimeFormat::RFC1036_FORMAT));
		}
		// The second channel reads the creation date of the new file.
		for (int i = 0; i < 2; ++i)
		{
			AutoPtr<FileChannel> pChannel = new FileChannel(name);
			pChannel->setProperty(FileChannel::PROP_ROTATION, "daily");
			pChannel->log(Message("source", "message", Message::PRIO_INFORMATION));
			assertTrue (File(name + ".0").exists());
			assertFalse (File(name + ".1").exists());
		}
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testPurgeByAgeAfterClockJumpBack()
{
	// A modification time in the future simulates the clock going back.
	const std::string name = filename();
	try
	{
		const Timestamp nextYear = Timestamp() + 365*Poco::Timespan::DAYS;
		Poco::File archive(name + ".0");
		assertTrue (archive.createFile());
		archive.setLastModified(nextYear);
		// The target of a link keeps its time.
		Poco::File target(name + "-target");
		assertTrue (target.createFile());
		target.setLastModified(nextYear);
#if defined(POCO_OS_FAMILY_UNIX)
		target.linkTo(name + ".1");
#endif
		const Poco::Timespan age(Poco::Timespan::MILLISECONDS);
		Poco::PurgeByAgeStrategy strategy(age);
		strategy.purge(name);
		assertTrue (archive.exists());
		const Poco::Clock start;
		while (archive.exists())
		{
			assertFalse (start.isElapsed(Poco::Timespan::SECONDS));
			strategy.purge(name);
		}
		assertTrue (target.getLastModified() > nextYear - Poco::Timespan::DAYS);
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testRotateByAgeCreationDate()
{
	const std::string name = filename();
	const std::string note("# Log file created/rotated ");
	const Poco::Timespan interval(Poco::Timespan::DAYS);
	const auto rotates = [&](const std::string& path, const std::string& created)
	{
		Poco::LogFile logFile(path);
		logFile.write(note + created);
		Poco::RotateByIntervalStrategy strategy(interval);
		return strategy.mustRotate(&logFile);
	};
	try
	{
		{
			Poco::LogFile logFile(name);
			Poco::RotateByIntervalStrategy strategy(interval);
			assertFalse (strategy.mustRotate(&logFile));
		}
		const std::string line = firstLine(name);
		assertEqual (note, line.substr(0, note.size()));
		int tzd = 0;
		const Poco::Timespan age = DateTime() - Poco::DateTimeParser::parse(DateTimeFormat::ISO8601_FORMAT, line.substr(note.size()), tzd);
		assertTrue (age >= 0 && age < Poco::Timespan::MINUTES);

		assertFalse (rotates(name + ".1", DateTimeFormatter::format(DateTime(), DateTimeFormat::ISO8601_FORMAT)));
		// A date with a two-digit year is read as before.
		assertTrue (rotates(name + ".2", DateTimeFormatter::format(DateTime(2020, 1, 1), DateTimeFormat::RFC1036_FORMAT)));
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testPurgeByCountAfterClockJumpBack()
{
	// Modification times in the future simulate the clock going back.
	const std::string name = filename();
	const Timestamp now;
	const Timestamp nextYear = now + 365*Poco::Timespan::DAYS;
	try
	{
		// Restart after a step back larger than the span of the archives.
		for (const bool compress: {false, true})
		{
			writeFile(name + ".0", "archive 0", nextYear);
			writeFile(name + ".1", "archive 1", nextYear - Poco::Timespan::HOURS);
			writeFile(name + ".2", "archive 2", nextYear - 2*Poco::Timespan::HOURS);
			writeFile(name, "log", now);
			{
				Poco::PurgeByCountStrategy purge(3);
				Poco::ArchiveByNumberStrategy strategy;
				strategy.compress(compress);
				strategy.setPurgeCallback([&]() { purge.purge(name); });
				const auto pLogFile = archiveLogFile(strategy, name);
				strategy.close();
			}
			if (compress)
			{
				assertTrue (File(name + ".0.gz").exists());
				assertTrue (File(name + ".1.gz").exists());
				assertTrue (File(name + ".2.gz").exists());
				assertFalse (File(name + ".3.gz").exists());
			}
			else
			{
				assertEqual ("log", firstLine(name + ".0"));
				assertEqual ("archive 0", firstLine(name + ".1"));
				assertEqual ("archive 1", firstLine(name + ".2"));
				assertFalse (File(name + ".3").exists());
			}
			remove(name);
		}

		// Step back smaller than the span of the archives.
		writeFile(name + ".0", "archive 0", now + Poco::Timespan::HOURS);
		writeFile(name + ".1", "archive 1", now + Poco::Timespan::HOURS - Poco::Timespan::MINUTES);
		writeFile(name + ".2", "archive 2", now - Poco::Timespan::DAYS);
		writeFile(name, "first", now);
		{
			Poco::PurgeByCountStrategy purge(3);
			Poco::ArchiveByNumberStrategy strategy;
			strategy.setPurgeCallback([&]() { purge.purge(name); });
			auto pLogFile = archiveLogFile(strategy, name);
			pLogFile->write("second");
			pLogFile.reset(strategy.archive(pLogFile.release()));
		}
		assertEqual ("second", firstLine(name + ".0"));
		assertEqual ("first", firstLine(name + ".1"));
		assertEqual ("archive 0", firstLine(name + ".2"));
		assertFalse (File(name + ".3").exists());
		remove(name);

		// The clock goes back between two rotations.
		writeFile(name, "first", nextYear);
		{
			Poco::PurgeByCountStrategy purge(1);
			Poco::ArchiveByNumberStrategy strategy;
			strategy.setPurgeCallback([&]() { purge.purge(name); });
			auto pLogFile = archiveLogFile(strategy, name);
			pLogFile->write("second");
			pLogFile.reset(strategy.archive(pLogFile.release()));
		}
		assertEqual ("second", firstLine(name + ".0"));
		assertFalse (File(name + ".1").exists());
		remove(name);

		// Other files and the targets of links keep their time.
		writeFile(name + ".0", "archive 0", nextYear);
		writeFile(name + ".txt", "other", nextYear);
		writeFile(name + "-target", "target", nextYear);
#if defined(POCO_OS_FAMILY_UNIX)
		File(name + "-target").linkTo(name + ".2");
#endif
		writeFile(name, "log", now);
		{
			Poco::ArchiveByNumberStrategy strategy;
			const auto pLogFile = archiveLogFile(strategy, name);
		}
		assertTrue (File(name + ".1").getLastModified() < nextYear - Poco::Timespan::DAYS);
		assertTrue (File(name + ".txt").getLastModified() > nextYear - Poco::Timespan::DAYS);
		assertTrue (File(name + "-target").getLastModified() > nextYear - Poco::Timespan::DAYS);
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testPurgeByCountByTimestampAfterClockJumpBack()
{
	// Archive names and times in the future simulate the clock going back.
	const std::string name = filename();
	const Timestamp now;
	const Timestamp nextYear = now + 365*Poco::Timespan::DAYS;
	try
	{
		for (int i = 0; i < 3; ++i)
		{
			const Timestamp modified = nextYear + i*Poco::Timespan::HOURS;
			writeFile(name + "." + DateTimeFormatter::format(modified, "%Y%m%d%H%M%S%i"), "archive " + NumberFormatter::format(i), modified);
		}
		writeFile(name, "log", now);
		{
			Poco::PurgeByCountStrategy purge(3);
			Poco::ArchiveByTimestampStrategy<DateTime> strategy;
			strategy.setPurgeCallback([&]() { purge.purge(name); });
			const auto pLogFile = archiveLogFile(strategy, name);
		}
		std::vector<std::string> texts;
		for (DirectoryIterator it(Path::current()); it != DirectoryIterator(); ++it)
		{
			if (it.name().starts_with(name + "."))
				texts.push_back(firstLine(it.name()));
		}
		std::ranges::sort(texts);
		assertTrue (texts == std::vector<std::string>({"archive 1", "archive 2", "log"}));
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testPurgeByCountSameTime()
{
	const std::string name = filename();
	try
	{
		const Timestamp modified;
		for (int i = 0; i < 12; ++i)
		{
			writeFile(name + "." + NumberFormatter::format(i), NumberFormatter::format(i), modified);
		}
		Poco::PurgeByCountStrategy(10).purge(name);
		for (int i = 0; i < 10; ++i)
		{
			assertTrue (File(name + "." + NumberFormatter::format(i)).exists());
		}
		assertFalse (File(name + ".10").exists());
		assertFalse (File(name + ".11").exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testRotateAtTimeInvalid()
{
	// The rotation is set on another thread, so that a rotation time that
	// is never reached fails the test instead of hanging it.
	constexpr auto TIMEOUT = std::chrono::seconds(10);

	const auto setRotation = [this, TIMEOUT](const std::string& times, const std::string& rotation)
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(filename());
		pChannel->setProperty(FileChannel::PROP_TIMES, times);
		auto pDone = std::make_shared<std::promise<void>>();
		std::future<void> done = pDone->get_future();
		std::thread([pChannel, pDone, rotation]() mutable
		{
			try
			{
				pChannel->setProperty(FileChannel::PROP_ROTATION, rotation);
				pDone->set_value();
			}
			catch (...)
			{
				pDone->set_exception(std::current_exception());
			}
		}).detach();
		if (done.wait_for(TIMEOUT) != std::future_status::ready)
			failmsg("rotation " + rotation + " does not return");
		done.get();
	};

	for (const std::string times: {"utc", "local"})
	{
		for (const std::string rotation: {"25:00", "24:00", "12:60", ":75", ":-1", "-5:00", "-1:00", "Mon,24:00"})
		{
			try
			{
				setRotation(times, rotation);
				failmsg("rotation " + rotation + " must be rejected");
			}
			catch (InvalidArgumentException&)
			{
			}
		}
		for (const std::string rotation: {"00:00", "23:59", ":59", "Sun,0:0"})
		{
			setRotation(times, rotation);
		}
	}
}


class RotateByCustomStrategy : public Poco::RotateStrategy
	/// The file is rotated when the log file
	/// exceeds a given age.
	///
	/// For this to work reliably across all platforms and file systems
	/// (there are severe issues on most platforms finding out the real
	/// creation date of a file), the creation date of the file is
	/// written into the log file as the first entry.
{
public:
	bool mustRotate(Poco::LogFile* pFile) override
	{
		return pFile->size() > 2000;
	}

private:
};


void FileChannelTest::testRotateAtTimeTypes()
{
	static_assert(HasRotateAtTimeStrategy<DateTime, Timestamp>, "RotateAtTimeStrategy must take DateTime");
	static_assert(HasRotateAtTimeStrategy<LocalDateTime, Timestamp>, "RotateAtTimeStrategy must take LocalDateTime");
	static_assert(HasRotateAtTimeStrategy<DateTime, RotationTestClock>, "RotateAtTimeStrategy must take a subclass of Timestamp");
	static_assert(!HasRotateAtTimeStrategy<int, Timestamp>, "RotateAtTimeStrategy must reject a type that no DateTime converts to");
	static_assert(!HasRotateAtTimeStrategy<DateTime, int>, "RotateAtTimeStrategy must reject a clock that is no Timestamp");
}


void FileChannelTest::testRotateByStrategy()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);

		// this test rotates at 2k just like testRotateBySize. Set the prop rotation to 50k to verify that the rotation strategy takes over
		pChannel->setProperty(FileChannel::PROP_ROTATION, "50 K");
		pChannel->setRotationStrategy(new RotateByCustomStrategy());
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
		}
		File f(name + ".0");
		assertTrue(f.exists());
		f = name + ".1";
		assertTrue(f.exists());
		f = name + ".2";
		assertTrue(!f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testArchive()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "2 K");
		pChannel->setProperty(FileChannel::PROP_ARCHIVE, "number");
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
		}
		File f(name + ".0");
		assertTrue (f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


class ArchiveByCustomNumberStrategy : public Poco::ArchiveStrategy
	/// A monotonic increasing number is appended to the
	/// log file name. The most recent archived file
	/// always has the number zero.
{
public:
	Poco::LogFile* open(Poco::LogFile* pFile) override
	{
		return pFile;
	}


	Poco::LogFile* archive(Poco::LogFile* pFile) override
	{
		std::string basePath = pFile->path();
		delete pFile;
		int n = -1;
		std::string path;
		do
		{
			path = basePath;
			path = path.substr(0, path.length() - 4);
			path.append("_");
			NumberFormatter::append(path, ++n);
			path.append(".log");
		} while (exists(path));

		while (n >= 0)
		{
			std::string oldPath = basePath;
			if (n > 0)
			{
				oldPath = oldPath.substr(0, oldPath.length() - 4);
				oldPath.append("_");
				NumberFormatter::append(oldPath, n - 1);
				oldPath.append(".log");
			}
			std::string newPath = basePath;
			newPath = newPath.substr(0, newPath.length() - 4);
			newPath.append("_");
			NumberFormatter::append(newPath, n);
			newPath.append(".log");
			moveFile(oldPath, newPath);
			--n;
		}
		return new Poco::LogFile(basePath);
	}
};


void FileChannelTest::testArchiveByStrategy()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "2 K");
		pChannel->setProperty(FileChannel::PROP_ARCHIVE, "number");

		pChannel->setArchiveStrategy(new ArchiveByCustomNumberStrategy());

		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
		}
		name = name.substr(0, name.length() - 4);
		name.append("_0.log");
		
		File f(name);
		assertTrue(f.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testArchiveByTimestampSameTime()
{
	const std::string name = filename();
	const std::string archive = name + ".20261215102030400";
	try
	{
		writeFile(name, "first", Timestamp());
		{
			Poco::ArchiveByTimestampStrategy<FixedTime> strategy;
			auto pLogFile = archiveLogFile(strategy, name);
			assertEqual (0, pLogFile->size());
			pLogFile->write("second");
			pLogFile.reset(strategy.archive(pLogFile.release()));
			assertEqual (0, pLogFile->size());
			pLogFile->write("third");
			pLogFile.reset(strategy.archive(pLogFile.release()));
			assertEqual (0, pLogFile->size());
		}
		assertEqual ("third", firstLine(archive));
		assertEqual ("second", firstLine(archive + ".0"));
		assertEqual ("first", firstLine(archive + ".1"));
		assertFalse (File(archive + ".2").exists());
		remove(name);

		writeFile(name, "first", Timestamp());
		{
			Poco::ArchiveByTimestampStrategy<FixedTime> strategy;
			strategy.compress();
			auto pLogFile = archiveLogFile(strategy, name);
			pLogFile->write("second");
			pLogFile.reset(strategy.archive(pLogFile.release()));
			assertEqual (0, pLogFile->size());
			strategy.close();
		}
		assertTrue (File(archive + ".gz").exists());
		assertTrue (File(archive + ".0.gz").exists());
		assertFalse (File(archive + ".1.gz").exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testCompress()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "1 K");
		pChannel->setProperty(FileChannel::PROP_ARCHIVE, "number");
		pChannel->setProperty(FileChannel::PROP_COMPRESS, "true");
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
		}
		Thread::sleep(3000); // allow time for background compression
		File f0(name + ".0.gz");
		assertTrue (f0.exists());
		File f1(name + ".1.gz");
		assertTrue (f1.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testCompressedRotation()
{
	static constexpr uint32_t MAX_ROLLOVER_TIMES = 8;
	static constexpr uint32_t LONG_MESSAGE_LENGTH = 1024;
	static constexpr uint32_t LONG_MAX_FILESIZE = 1024;

	std::vector<uint8_t> longMessage(LONG_MESSAGE_LENGTH, '&');
	longMessage.push_back(0);

	Poco::Path logsPath(Poco::Path::current(), "logs");
	Poco::File logsDir(logsPath.toString());
	if (logsDir.exists())
		logsDir.remove(true);

	assertTrue (logsDir.createDirectory());
	logsPath.append("test.log");

	Poco::AutoPtr<Poco::FileChannel> fileChannel = new Poco::FileChannel("ABC");
	fileChannel->setProperty(Poco::FileChannel::PROP_PATH, logsPath.toString());
	fileChannel->setProperty(Poco::FileChannel::PROP_FLUSH, "false");
	fileChannel->setProperty(Poco::FileChannel::PROP_ROTATION, "1 M");
	fileChannel->setProperty(Poco::FileChannel::PROP_PURGECOUNT, "5");
	fileChannel->setProperty(Poco::FileChannel::PROP_ARCHIVE, "number");
	fileChannel->setProperty(Poco::FileChannel::PROP_TIMES, "local");
	fileChannel->setProperty(Poco::FileChannel::PROP_COMPRESS, "true");

	fileChannel->open();

	std::string text(longMessage.begin(), longMessage.end());

	for (uint32_t i = 1; i <= MAX_ROLLOVER_TIMES; ++i)
	{
		for (uint32_t j = 0; j < LONG_MAX_FILESIZE; ++j)
		{
			Poco::Message message("ABC", text, Poco::Message::PRIO_INFORMATION);
			fileChannel->log(message);
		}
	}

	fileChannel->close();

	std::vector<std::string> files;
	logsDir.list(files);
	std::sort(files.begin(), files.end());

	for (const auto& f: files)
		std::cout << "log file: " << f << std::endl;

	assertEqual(5+1, files.size()); // 5 archived files + current file
	assertEqual("test.log", files[0]);
	assertEqual("test.log.0.gz", files[1]);
	assertEqual("test.log.1.gz", files[2]);
	assertEqual("test.log.2.gz", files[3]);
	assertEqual("test.log.3.gz", files[4]);
	assertEqual("test.log.4.gz", files[5]);

	logsDir.remove(true);
}


void FileChannelTest::purgeAge(const std::string& pa)
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "1 K");
		pChannel->setProperty(FileChannel::PROP_ARCHIVE, "number");
		pChannel->setProperty(FileChannel::PROP_PURGEAGE, pa);
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
		}
		File f0(name + ".0");
		assertTrue (f0.exists());
		File f1(name + ".1");
		assertTrue (f1.exists());
		File f2(name + ".2");
		assertTrue (f2.exists());

		Thread::sleep(5000);
		for (int i = 0; i < 50; ++i)
		{
			pChannel->log(msg);
		}

		assertTrue (!f2.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::noPurgeAge(const std::string& npa)
{
	std::string name = filename();

	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "1 K");
		pChannel->setProperty(FileChannel::PROP_ARCHIVE, "number");
		pChannel->setProperty(FileChannel::PROP_PURGEAGE, npa);
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
		}
		File f0(name + ".0");
		assertTrue (f0.exists());
		File f1(name + ".1");
		assertTrue (f1.exists());
		File f2(name + ".2");
		assertTrue (f2.exists());

		Thread::sleep(5000);
		for (int i = 0; i < 50; ++i)
		{
			pChannel->log(msg);
		}

		assertTrue (f2.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testPurgeAge()
{
		purgeAge("5 seconds");
		try
		{
				noPurgeAge("0 seconds");
				fail ("must fail");
		} catch (InvalidArgumentException&)
		{
		}

		noPurgeAge("");
		noPurgeAge("none");
}


void FileChannelTest::purgeCount(const std::string& pc)
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "1 K");
		pChannel->setProperty(FileChannel::PROP_ARCHIVE, "number");
		pChannel->setProperty(FileChannel::PROP_PURGECOUNT, pc);
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
			Thread::sleep(50);
		}
		File f0(name + ".0");
		assertTrue (f0.exists());
		File f1(name + ".1");
		assertTrue (f1.exists());
		File f2(name + ".2");
		assertTrue (!f2.exists());
	} catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::noPurgeCount(const std::string& npc)
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "1 K");
		pChannel->setProperty(FileChannel::PROP_ARCHIVE, "number");
		pChannel->setProperty(FileChannel::PROP_PURGECOUNT, npc);
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
			Thread::sleep(50);
		}
		File f0(name + ".0");
		assertTrue (f0.exists());
		File f1(name + ".1");
		assertTrue (f1.exists());
		File f2(name + ".2");
		assertTrue (f2.exists());
	} catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::testPurgeCount()
{
	purgeCount("2");
	try
	{
		noPurgeCount("0");
		fail("must fail");
	} catch (InvalidArgumentException&)
	{
	}

	noPurgeCount("");
	noPurgeCount("none");
}


void FileChannelTest::testWrongPurgeOption()
{
	std::string name = filename();
	AutoPtr<FileChannel> pChannel = new FileChannel(name);
	pChannel->setProperty(FileChannel::PROP_PURGEAGE, "5 seconds");

	try
	{
		pChannel->setProperty(FileChannel::PROP_PURGEAGE, "peace");
		fail("must fail");
	} catch (InvalidArgumentException&)
	{
		assertTrue (pChannel->getProperty(FileChannel::PROP_PURGEAGE) == "5 seconds");
	}

	try
	{
		pChannel->setProperty(FileChannel::PROP_PURGECOUNT, "peace");
		fail("must fail");
	} catch (InvalidArgumentException&)
	{
		assertTrue (pChannel->getProperty(FileChannel::PROP_PURGEAGE) == "5 seconds");
	}

	remove(name);
}


void FileChannelTest::testPurgeByStrategy()
{
	std::string name = filename();
	try
	{
		AutoPtr<FileChannel> pChannel = new FileChannel(name);
		pChannel->setProperty(FileChannel::PROP_ROTATION, "1 K");
		pChannel->setProperty(FileChannel::PROP_ARCHIVE, "number");
		pChannel->setProperty(FileChannel::PROP_PURGECOUNT, "");
		// simpler to test the type that already exists. A true "custom" purge strategy might be time based or total size based
		pChannel->setPurgeStrategy(new Poco::PurgeByCountStrategy(2));
		pChannel->open();
		Message msg("source", "This is a log file entry", Message::PRIO_INFORMATION);
		for (int i = 0; i < 200; ++i)
		{
			pChannel->log(msg);
			Thread::sleep(50);
		}
		File f0(name + ".0");
		assertTrue(f0.exists());
		File f1(name + ".1");
		assertTrue(f1.exists());
		File f2(name + ".2");
		assertTrue(!f2.exists());
	}
	catch (...)
	{
		remove(name);
		throw;
	}
	remove(name);
}


void FileChannelTest::setUp()
{
}


void FileChannelTest::tearDown()
{
}


void FileChannelTest::remove(const std::string& baseName)
{
	DirectoryIterator it(Path::current());
	DirectoryIterator end;
	std::vector<std::string> files;
	while (it != end)
	{
		if (it.name().starts_with(baseName))
		{
			files.push_back(it.name());
		}
		++it;
	}
	for (const auto& file: files)
	{
		try
		{
			File f(file);
			f.remove();
		} catch (...)
		{
		}
	}
}


std::string FileChannelTest::filename() const
{
	std::string name = "log_";
	name.append(DateTimeFormatter::format(Timestamp(), "%Y%m%d%H%M%S"));
	name.append(".log");
	return name;
}


template <class DT>
std::string FileChannelTest::rotation(TimeRotation rtype) const
{
	DT now;
	std::string rotation;

	int day  = now.dayOfWeek();
	int min  = now.minute();
	int hour = now.hour();
	if (++min == 60)
	{
		++hour;
		min = 0;
	}
	if (hour == 24)
	{
		hour = 0;
		++day;
		day %= 7;
	}

	switch (rtype)
	{
	case DAY_HOUR_MIN: // day,hh:m,
		rotation = DateTimeFormat::WEEKDAY_NAMES[day];
		rotation += ',' + NumberFormatter::format0(hour, 2) + ':' + NumberFormatter::format0(min, 2);
		break;
	case HOUR_MIN: // hh:mm
		rotation = NumberFormatter::format0(hour, 2) + ':' + NumberFormatter::format0(min, 2);
		break;
	case MIN: // mm
		rotation = ':' + NumberFormatter::format0(min, 2);
		break;
	default:
		rotation = "";
		break;
	}
	return rotation;
}


CppUnit::Test* FileChannelTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("FileChannelTest");

	CppUnit_addTest(pSuite, FileChannelTest, testRotateNever);
	CppUnit_addTest(pSuite, FileChannelTest, testFlushing);
	CppUnit_addTest(pSuite, FileChannelTest, testOpenCalledByLog);
	CppUnit_addTest(pSuite, FileChannelTest, testPurgeStrategyReplacedDuringPurge);
	CppUnit_addTest(pSuite, FileChannelTest, testConcurrentOpenClose);
	CppUnit_addTest(pSuite, FileChannelTest, testPathWhileSetPath);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateBySize);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateBySizeUnits);
	CppUnit_addTest(pSuite, FileChannelTest, testRotationOverflow);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateByAge);
	CppUnit_addLongTest(pSuite, FileChannelTest, testRotateAtTimeDayUTC);
	CppUnit_addLongTest(pSuite, FileChannelTest, testRotateAtTimeDayLocal);
	CppUnit_addLongTest(pSuite, FileChannelTest, testRotateAtTimeHourUTC);
	CppUnit_addLongTest(pSuite, FileChannelTest, testRotateAtTimeHourLocal);
	CppUnit_addLongTest(pSuite, FileChannelTest, testRotateAtTimeMinUTC);
	CppUnit_addLongTest(pSuite, FileChannelTest, testRotateAtTimeMinLocal);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateAtTimeDaily);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateAtTimeAfterClockJump);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateAtTimeAfterClockJumpBack);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateAtTimeAcrossOffsetChange);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateByAgeAfterClockJumpBack);
	CppUnit_addTest(pSuite, FileChannelTest, testPurgeByAgeAfterClockJumpBack);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateByAgeCreationDate);
	CppUnit_addTest(pSuite, FileChannelTest, testPurgeByCountAfterClockJumpBack);
	CppUnit_addTest(pSuite, FileChannelTest, testPurgeByCountByTimestampAfterClockJumpBack);
	CppUnit_addTest(pSuite, FileChannelTest, testPurgeByCountSameTime);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateAtTimeInvalid);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateAtTimeTypes);
	CppUnit_addTest(pSuite, FileChannelTest, testRotateByStrategy);
	CppUnit_addTest(pSuite, FileChannelTest, testArchive);
	CppUnit_addTest(pSuite, FileChannelTest, testArchiveByStrategy);
	CppUnit_addTest(pSuite, FileChannelTest, testArchiveByTimestampSameTime);
	CppUnit_addTest(pSuite, FileChannelTest, testCompress);
	CppUnit_addTest(pSuite, FileChannelTest, testCompressedRotation);
	CppUnit_addLongTest(pSuite, FileChannelTest, testPurgeAge);
	CppUnit_addTest(pSuite, FileChannelTest, testPurgeCount);
	CppUnit_addTest(pSuite, FileChannelTest, testWrongPurgeOption);
	CppUnit_addTest(pSuite, FileChannelTest, testPurgeByStrategy);

	return pSuite;
}
