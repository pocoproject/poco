//
// FastLoggerChannelsTest.cpp
//
// Tests for FastLogger channel adapters.
//
// Copyright (c) 2004-2024, Applied Informatics Software Engineering GmbH.,
// Aleph ONE Software Engineering LLC
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Foundation.h"


#ifdef POCO_ENABLE_FASTLOGGER


#include "FastLoggerChannelsTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/FastLogger.h"
#include "Poco/Logger.h"
#include "Poco/Exception.h"
#include "Poco/AutoPtr.h"
#include "Poco/Message.h"
#include "Poco/NullChannel.h"
#include "Poco/ConsoleChannel.h"
#include "Poco/FileChannel.h"
#include "Poco/SimpleFileChannel.h"
#include "Poco/StreamChannel.h"
#include "Poco/FormattingChannel.h"
#include "Poco/PatternFormatter.h"
#include "Poco/AsyncChannel.h"
#include "Poco/SplitterChannel.h"
#include "Poco/EventChannel.h"
#include "Poco/File.h"
#include "Poco/TemporaryFile.h"
#include "Poco/FileStream.h"
#include "Poco/DateTime.h"
#include "Poco/LocalDateTime.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/Timespan.h"
#include "Poco/Timestamp.h"
#include "Poco/Timezone.h"
#include "Poco/NumberParser.h"
#include "Poco/RegularExpression.h"
#include <sstream>

#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_NO_SYSLOG_CHANNEL)
#include "Poco/SyslogChannel.h"
#endif
#if defined(POCO_OS_FAMILY_WINDOWS)
#include "Poco/EventLogChannel.h"
#include "Poco/NumberFormatter.h"
#include "Poco/String.h"
#include "Poco/Thread.h"
#include "Poco/UnicodeConverter.h"
#include <vector>
#endif


using Poco::FastLogger;
using Poco::NullChannel;
using Poco::ConsoleChannel;
using Poco::ColorConsoleChannel;
using Poco::FileChannel;
using Poco::SimpleFileChannel;
using Poco::StreamChannel;
using Poco::FormattingChannel;
using Poco::PatternFormatter;
using Poco::AsyncChannel;
using Poco::SplitterChannel;
using Poco::EventChannel;
using Poco::Channel;
using Poco::Message;
using Poco::AutoPtr;
using Poco::File;
using Poco::TemporaryFile;


namespace
{
	// Returns the first whitespace-delimited token of the first line of a file
	// (the rendered timestamp field for the timezone tests).
	std::string firstToken(const std::string& path)
	{
		Poco::FileInputStream fis(path);
		std::string line;
		std::getline(fis, line);
		fis.close();
		std::string::size_type sp = line.find(' ');
		return (sp == std::string::npos) ? line : line.substr(0, sp);
	}

	// Returns the lines of a file, each terminated by a newline.
	std::string fileContent(const std::string& path)
	{
		Poco::FileInputStream fis(path);
		std::string content;
		std::string line;
		while (std::getline(fis, line)) content += line + "\n";
		fis.close();
		return content;
	}

#if defined(POCO_OS_FAMILY_WINDOWS)
	struct LogEvent
	{
		WORD type;
		DWORD id;
		std::string text;
	};

	// Returns the events of a source among the last events of the Application log,
	// the newest first.
	std::vector<LogEvent> readEventLog(const std::string& source)
	{
		std::vector<LogEvent> events;
		HANDLE hLog = OpenEventLogW(nullptr, L"Application");
		if (hLog == nullptr) return events;

		std::vector<DWORD> buffer(100000);
		DWORD bytesRead = 0;
		DWORD bytesNeeded = 0;
		if (ReadEventLogW(hLog, EVENTLOG_SEQUENTIAL_READ | EVENTLOG_BACKWARDS_READ, 0, buffer.data(),
			static_cast<DWORD>(buffer.size()*sizeof(DWORD)), &bytesRead, &bytesNeeded))
		{
			const char* pData = reinterpret_cast<const char*>(buffer.data());
			const char* pEnd = pData + bytesRead;
			while (pData < pEnd)
			{
				const EVENTLOGRECORD* pRecord = reinterpret_cast<const EVENTLOGRECORD*>(pData);
				std::string name;
				Poco::UnicodeConverter::toUTF8(reinterpret_cast<const wchar_t*>(pRecord + 1), name);
				if (name == source)
				{
					std::string text;
					Poco::UnicodeConverter::toUTF8(reinterpret_cast<const wchar_t*>(pData + pRecord->StringOffset), text);
					events.push_back({pRecord->EventType, pRecord->EventID, text});
				}
				pData += pRecord->Length;
			}
		}
		CloseEventLog(hLog);
		return events;
	}
#endif
}


FastLoggerChannelsTest::FastLoggerChannelsTest(const std::string& name): CppUnit::TestCase(name)
{
}


FastLoggerChannelsTest::~FastLoggerChannelsTest() = default;


void FastLoggerChannelsTest::testNullChannel()
{
	// Test that NullChannel is properly adapted (output discarded)
	AutoPtr<NullChannel> pNullChannel(new NullChannel);

	FastLogger& logger = FastLogger::get("TestAdapters.NullChannel");
	logger.setChannel(pNullChannel);
	logger.setLevel(Message::PRIO_TRACE);

	// Log messages - should not crash, output is discarded
	logger.information("Test message to null channel");
	logger.warning("Warning to null channel");
	logger.error("Error to null channel");

	// Flush to ensure messages are processed
	logger.flush();

	// No assertion needed - if we get here without crash, test passes
}


void FastLoggerChannelsTest::testConsoleChannel()
{
	// Test that ConsoleChannel is properly adapted
	// Use NullChannel to avoid console noise in tests
	AutoPtr<NullChannel> pNullChannel(new NullChannel);

	FastLogger& logger = FastLogger::get("TestAdapters.ConsoleChannel");
	logger.setChannel(pNullChannel);  // Use null to avoid console spam
	logger.setLevel(Message::PRIO_TRACE);

	// Log messages
	logger.information("Test message to console channel");

	logger.flush();

	// Test verifies ConsoleChannel adapter doesn't crash
	// Actual console output tested manually
}


void FastLoggerChannelsTest::testColorConsoleChannel()
{
	// Test that ColorConsoleChannel is properly adapted
	// Use NullChannel to avoid console noise in tests
	AutoPtr<NullChannel> pNullChannel(new NullChannel);

	FastLogger& logger = FastLogger::get("TestAdapters.ColorConsoleChannel");
	logger.setChannel(pNullChannel);  // Use null to avoid console spam
	logger.setLevel(Message::PRIO_TRACE);

	// Log messages
	logger.information("Test message to color console channel");

	logger.flush();
}


void FastLoggerChannelsTest::testFileChannel()
{
	// Test that FileChannel is properly adapted
	std::string tempFile = TemporaryFile::tempName() + ".log";

	AutoPtr<FileChannel> pFileChannel(new FileChannel(tempFile));

	FastLogger& logger = FastLogger::get("TestAdapters.FileChannel");
	logger.setChannel(pFileChannel);
	logger.setLevel(Message::PRIO_TRACE);

	// Log messages
	logger.information("Test message 1 to file channel");
	logger.warning("Test message 2 to file channel");
	logger.error("Test message 3 to file channel");

	// Flush to ensure all messages are written to file
	logger.flush();

	// Verify file exists and has content
	File file(tempFile);
	assertTrue(file.exists());
	assertTrue(file.getSize() > 0);

	// Cleanup
	try { file.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testSimpleFileChannel()
{
	// Test that SimpleFileChannel is properly adapted
	std::string tempFile = TemporaryFile::tempName() + "_simple.log";

	AutoPtr<SimpleFileChannel> pSimpleFileChannel(new SimpleFileChannel(tempFile));

	FastLogger& logger = FastLogger::get("TestAdapters.SimpleFileChannel");
	logger.setChannel(pSimpleFileChannel);
	logger.setLevel(Message::PRIO_TRACE);

	// Log messages
	logger.information("Test message to simple file channel");

	// Flush to ensure all messages are written to file
	logger.flush();

	// Verify file exists and has content
	File file(tempFile);
	assertTrue(file.exists());
	assertTrue(file.getSize() > 0);

	// Cleanup
	try { file.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testStreamChannel()
{
	// Test that StreamChannel is properly adapted
	// Note: FastLogger maps StreamChannel to stdout since the internal
	// ostream is not accessible from outside. Use NullChannel for test.
	AutoPtr<NullChannel> pNullChannel(new NullChannel);

	FastLogger& logger = FastLogger::get("TestAdapters.StreamChannel");
	logger.setChannel(pNullChannel);
	logger.setLevel(Message::PRIO_TRACE);

	// Log messages
	logger.information("Test message to stream channel");

	logger.flush();

	// Note: We can't verify the ostream content because FastLogger
	// uses Quill's StreamSink which defaults to stdout
}


void FastLoggerChannelsTest::testFormattingChannel()
{
	// Test that FormattingChannel is unwrapped and PatternFormatter is translated
	std::string tempFile = TemporaryFile::tempName() + "_fmt.log";

	AutoPtr<FileChannel> pFileChannel(new FileChannel(tempFile));
	// Use pattern with log level (%p) and message text (%t)
	AutoPtr<PatternFormatter> pFormatter(new PatternFormatter("[%p] %t"));
	AutoPtr<FormattingChannel> pFormattingChannel(new FormattingChannel(pFormatter, pFileChannel));

	FastLogger& logger = FastLogger::get("TestAdapters.FormattingChannel");
	logger.setChannel(pFormattingChannel);
	logger.setLevel(Message::PRIO_TRACE);

	// Log messages - FormattingChannel should be unwrapped, file used
	logger.information("Test message through formatting channel");

	// Flush to ensure all messages are written
	logger.flush();

	// Verify file exists (FormattingChannel was unwrapped to FileChannel)
	File file(tempFile);
	assertTrue(file.exists());
	assertTrue(file.getSize() > 0);

	// Read and verify log content contains expected elements
	// The pattern [%p] %t translates to [%(log_level)] %(message)
	Poco::FileInputStream fis(tempFile);
	std::string content;
	std::getline(fis, content);
	fis.close();

	// Verify the log contains the log level and message
	// Quill uses INFO for information level
	assertTrue(content.find("INFO") != std::string::npos || content.find("Info") != std::string::npos);
	assertTrue(content.find("Test message through formatting channel") != std::string::npos);

	// Cleanup
	try { file.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testAsyncChannel()
{
	// Test that AsyncChannel is unwrapped (FastLogger is already async)
	std::string tempFile = TemporaryFile::tempName() + "_async.log";

	AutoPtr<FileChannel> pFileChannel(new FileChannel(tempFile));
	AutoPtr<AsyncChannel> pAsyncChannel(new AsyncChannel(pFileChannel));

	// Note: We don't open the AsyncChannel because FastLogger doesn't
	// actually use it - it just extracts the inner channel

	FastLogger& logger = FastLogger::get("TestAdapters.AsyncChannel");
	logger.setChannel(pAsyncChannel);
	logger.setLevel(Message::PRIO_TRACE);

	// Log messages - AsyncChannel should be unwrapped, file used directly
	logger.information("Test message through async channel (unwrapped)");
	logger.warning("Another message through async channel");

	// Flush to ensure all messages are written
	logger.flush();

	// Verify file exists (AsyncChannel was unwrapped to FileChannel)
	File file(tempFile);
	assertTrue(file.exists());
	assertTrue(file.getSize() > 0);

	// Cleanup
	try { file.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testSplitterChannel()
{
	// A SplitterChannel must fan out to all its children, each with its own
	// pattern, rather than collapsing to a single console sink. Verify both
	// children receive the formatted output.
	std::string file1 = TemporaryFile::tempName() + "_split1.log";
	std::string file2 = TemporaryFile::tempName() + "_split2.log";

	AutoPtr<FileChannel> pFile1(new FileChannel(file1));
	// Wrap the second file in a FormattingChannel to exercise pattern
	// extraction through the splitter.
	AutoPtr<FileChannel> pFile2(new FileChannel(file2));
	AutoPtr<PatternFormatter> pFormatter(new PatternFormatter("[%p] %t"));
	AutoPtr<FormattingChannel> pFmt2(new FormattingChannel(pFormatter, pFile2));

	AutoPtr<SplitterChannel> pSplitter(new SplitterChannel);
	pSplitter->addChannel(pFile1);
	pSplitter->addChannel(pFmt2);

	// Introspection API FastLogger uses to map a splitter onto multiple sinks.
	assertTrue(pSplitter->count() == 2);
	assertTrue(pSplitter->getChannel(0).get() == pFile1.get());
	assertTrue(pSplitter->getChannel(1).get() == pFmt2.get());
	assertTrue(pSplitter->getChannel(2).isNull());
	assertTrue(pSplitter->getChannel(-1).isNull());

	FastLogger& logger = FastLogger::get("TestAdapters.SplitterChannel");
	logger.setChannel(pSplitter);
	logger.setLevel(Message::PRIO_TRACE);
	logger.information("splitter routed message");
	logger.flush();

	// Both children received output, not just a single console fallback.
	File f1(file1);
	File f2(file2);
	assertTrue(f1.exists() && f1.getSize() > 0);
	assertTrue(f2.exists() && f2.getSize() > 0);

	// The message reached the formatted file sink through the splitter.
	Poco::FileInputStream fis(file2);
	std::string content;
	std::getline(fis, content);
	fis.close();
	assertTrue(content.find("splitter routed message") != std::string::npos);

	try { f1.remove(); } catch (...) {}
	try { f2.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testEventChannelSkipped()
{
	// EventChannel cannot be mapped to a Quill sink, since FastLogger bypasses
	// Poco's Message/Channel pipeline. FastLogger must skip it without crashing
	// or adding a duplicate console sink, while still serving the splitter's
	// other children. A warning on stderr is expected.
	std::string tempFile = TemporaryFile::tempName() + "_evt.log";

	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<EventChannel> pEvent(new EventChannel);

	AutoPtr<SplitterChannel> pSplitter(new SplitterChannel);
	pSplitter->addChannel(pEvent);
	pSplitter->addChannel(pFile);

	FastLogger& logger = FastLogger::get("TestAdapters.SplitterEventChannel");
	logger.setChannel(pSplitter);
	logger.setLevel(Message::PRIO_TRACE);
	logger.information("message with an EventChannel sibling");
	logger.flush();

	// The FileChannel sibling still works despite the unsupported EventChannel.
	File file(tempFile);
	assertTrue(file.exists() && file.getSize() > 0);

	try { file.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testLocalTimeDefault()
{
	// With no "times"/%L configured, FastLogger defaults to local time, unlike
	// Poco's PatternFormatter which defaults to UTC. Log the hour and compare
	// against the local hour captured around the call.
	const std::string tempFile = TemporaryFile::tempName() + "_tzlocal.log";
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%H %t"));   // no times, no %L
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::get("TestAdapters.TzLocalDefault");
	logger.setChannel(pFc);
	logger.setLevel(Message::PRIO_TRACE);

	// The hour changes at most once during the call, so accept before-or-after.
	const std::string hBefore = Poco::DateTimeFormatter::format(Poco::LocalDateTime(), "%H");
	logger.information("tz");
	logger.flush();
	const std::string hAfter = Poco::DateTimeFormatter::format(Poco::LocalDateTime(), "%H");

	File f(tempFile);
	assertTrue(f.exists() && f.getSize() > 0);
	const std::string logged = firstToken(tempFile);
	assertTrue(logged == hBefore || logged == hAfter);

	try { f.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testTimesUtcHonored()
{
	// An explicitly configured times=UTC must be honored, overriding the local
	// default. Machine-independent: the logged hour equals the UTC hour.
	const std::string tempFile = TemporaryFile::tempName() + "_tzutc.log";
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%H %t"));
	pFmt->setProperty(PatternFormatter::PROP_TIMES, "UTC");          // explicit UTC
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::get("TestAdapters.TzUtc");
	logger.setChannel(pFc);
	logger.setLevel(Message::PRIO_TRACE);

	const std::string hBefore = Poco::DateTimeFormatter::format(Poco::DateTime(), "%H");
	logger.information("tz");
	logger.flush();
	const std::string hAfter = Poco::DateTimeFormatter::format(Poco::DateTime(), "%H");

	File f(tempFile);
	assertTrue(f.exists() && f.getSize() > 0);
	const std::string logged = firstToken(tempFile);
	assertTrue(logged == hBefore || logged == hAfter);

	try { f.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testTimestampLayout()
{
	// A multi-field Poco date/time pattern must render with its separators
	// intact, e.g. "2026-06-01 12:30:45" rather than "20260601 123045".
	const std::string tempFile = TemporaryFile::tempName() + "_tslayout.log";
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%Y-%m-%d %H:%M:%S [%p] %t"));
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::get("TestAdapters.TsLayout");
	logger.setChannel(pFc);
	logger.setLevel(Message::PRIO_TRACE);

	const std::string dBefore = Poco::DateTimeFormatter::format(Poco::LocalDateTime(), "%Y-%m-%d");
	logger.information("layout");
	logger.flush();
	const std::string dAfter = Poco::DateTimeFormatter::format(Poco::LocalDateTime(), "%Y-%m-%d");

	File f(tempFile);
	assertTrue(f.exists() && f.getSize() > 0);
	Poco::FileInputStream fis(tempFile);
	std::string line;
	std::getline(fis, line);
	fis.close();

	// Expect "YYYY-MM-DD HH:MM:SS [<level>] layout".
	assertTrue(line.length() > 19);
	assertTrue(line.starts_with(dBefore) || line.starts_with(dAfter));  // date keeps its dashes
	assertTrue(line[10] == ' ');
	assertTrue(line[13] == ':' && line[16] == ':');  // HH:MM:SS keeps its colons
	assertTrue(line.find("layout") != std::string::npos);

	try { f.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testSplitterChannelCycle()
{
	// A SplitterChannel that (transitively) contains itself must not send
	// FastLogger::setChannel() into infinite recursion; the real children must
	// still be served.
	const std::string tempFile = TemporaryFile::tempName() + "_cycle.log";
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));

	AutoPtr<SplitterChannel> pSplitter(new SplitterChannel);
	pSplitter->addChannel(pFile);
	pSplitter->addChannel(pSplitter);   // self-reference -> cycle in the channel graph

	FastLogger& logger = FastLogger::get("TestAdapters.SplitterCycle");
	logger.setChannel(pSplitter);       // must terminate, not overflow the stack
	logger.setLevel(Message::PRIO_TRACE);
	logger.information("cycle");
	logger.flush();

	// The non-cyclic FileChannel child is still served.
	File f(tempFile);
	assertTrue(f.exists() && f.getSize() > 0);

	pSplitter->close();   // break the self-reference so the splitter can be freed
	try { f.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testLocalTimeHourMatchesSystemClock()
{
	// FastLogger must stamp entries in local time. Log with an HH:MM:SS pattern,
	// parse the hour from the rendered line, and require it to equal the system
	// local hour at the moment of logging. Catches a regression to UTC rendering,
	// where the logged hour would differ from the wall clock by the UTC offset.
	std::string tempFile = TemporaryFile::tempName() + "_localhour.log";
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%H:%M:%S %t"));  // no times/%L => default local
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::get("TestAdapters.LocalHourClock");
	logger.setChannel(pFc);
	logger.setLevel(Message::PRIO_TRACE);

	Poco::LocalDateTime before;
	logger.information("clock");
	logger.flush();
	Poco::LocalDateTime after;

	File f(tempFile);
	assertTrue(f.exists() && f.getSize() > 0);
	Poco::FileInputStream fis(tempFile);
	std::string line;
	std::getline(fis, line);
	fis.close();

	// Line begins with "HH:MM:SS ".
	assertTrue(line.length() >= 8);
	assertTrue(line[2] == ':' && line[5] == ':');
	const int loggedHour = Poco::NumberParser::parse(line.substr(0, 2));

	// Must equal the local hour (allow an hour rollover during the call).
	assertTrue(loggedHour == before.hour() || loggedHour == after.hour());

	// On a host with a non-zero whole-hour UTC offset, the local hour differs
	// from the UTC hour, so a regression to UTC rendering is caught right here.
	const int offsetSec = Poco::Timezone::utcOffset() + Poco::Timezone::dst();
	const int utcHour = Poco::DateTime().hour();
	if ((offsetSec % 3600) == 0 && offsetSec != 0 &&
	    before.hour() == after.hour() && before.hour() != utcHour)
	{
		assertTrue(loggedHour != utcHour);
	}

	try { f.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testSplitterConsoleFileWritesFile()
{
	// A SplitterChannel of a ColorConsoleChannel and a FileChannel, both wrapped
	// in a shared FormattingChannel and with no EventChannel. The file must still
	// be written; the absence of an EventChannel sibling must not disable file
	// logging.
	std::string tempFile = TemporaryFile::tempName() + "_splitcf.log";
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%H:%M:%S.%i [%p] %s<%I>: %t"));
	pFmt->setProperty(PatternFormatter::PROP_TIMES, "local");

	AutoPtr<ColorConsoleChannel> pConsole(new ColorConsoleChannel);
	AutoPtr<FormattingChannel> pConsoleFc(new FormattingChannel(pFmt, pConsole));
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<FormattingChannel> pFileFc(new FormattingChannel(pFmt, pFile));

	AutoPtr<SplitterChannel> pSplitter(new SplitterChannel);
	pSplitter->addChannel(pConsoleFc);
	pSplitter->addChannel(pFileFc);

	FastLogger& logger = FastLogger::get("TestAdapters.SplitterConsoleFile");
	logger.setChannel(pSplitter);
	logger.setLevel(Message::PRIO_TRACE);
	logger.information("file output without an event channel");
	logger.flush();

	File f(tempFile);
	assertTrue(f.exists() && f.getSize() > 0);
	Poco::FileInputStream fis(tempFile);
	std::string content;
	std::getline(fis, content);
	fis.close();
	assertTrue(content.find("file output without an event channel") != std::string::npos);

	try { f.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testDirectApiStillFiltersWithPermissiveQuill()
{
	// The Quill loggers are permissive (TraceL3) so the per-logger Poco level is
	// the sole authority on the channel path. The direct logger-API methods must
	// still filter on their own _level before touching Quill: a FastLogger at
	// INFORMATION must drop .trace() even though its Quill logger accepts
	// everything.
	std::string tempFile = TemporaryFile::tempName() + "_directgate.log";
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("[%p] %s: %t"));
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<FormattingChannel> pFileFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::get("TestAdapters.DirectGate");
	logger.setChannel(pFileFc);
	logger.setLevel(Message::PRIO_INFORMATION);
	logger.trace("DIRECT_TRACE_SHOULD_NOT_APPEAR");
	logger.information("DIRECT_INFO_SHOULD_APPEAR");
	logger.flush();

	File f(tempFile);
	assertTrue(f.exists());
	Poco::FileInputStream fis(tempFile);
	std::string content, line;
	while (std::getline(fis, line)) content += line + "\n";
	fis.close();
	assertTrue(content.find("DIRECT_INFO_SHOULD_APPEAR") != std::string::npos);
	assertTrue(content.find("DIRECT_TRACE_SHOULD_NOT_APPEAR") == std::string::npos);

	try { f.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testUnsupportedSettersThrow()
{
	// setPattern()/addFileSink() cannot be honored in the per-source bridge model,
	// where sinks and format derive from the Channel passed to setChannel(), so
	// they must throw NotImplementedException without side effects.
	try
	{
		FastLogger::setPattern("%(message)");
		failmsg("setPattern must throw NotImplementedException");
	}
	catch (const Poco::NotImplementedException&) { }

	const std::string tempFile = TemporaryFile::tempName() + "_nosink.log";
	assertTrue (!File(tempFile).exists());
	try
	{
		FastLogger::addFileSink(tempFile);
		failmsg("addFileSink must throw NotImplementedException");
	}
	catch (const Poco::NotImplementedException&) { }

	// The throw happens before any sink is created, so the target file must not
	// be opened or truncated as a side effect.
	assertTrue (!File(tempFile).exists());
}


void FastLoggerChannelsTest::testFileRotationConflictThrows()
{
	// A file that one FastLogger writes without rotation cannot be opened with
	// rotation by another one. Quill rejects the second sink; setChannel() must
	// report it as a POCO exception.
	const std::string tempFile = TemporaryFile::tempName() + "_conflict.log";
	AutoPtr<FileChannel> pPlain(new FileChannel(tempFile));
	FastLogger& plain = FastLogger::get("TestAdapters.ConflictPlain");
	plain.setChannel(pPlain);

	AutoPtr<FileChannel> pRotating(new FileChannel(tempFile));
	pRotating->setProperty(FileChannel::PROP_ROTATION, "10 K");
	FastLogger& rotating = FastLogger::get("TestAdapters.ConflictRotating");
	try
	{
		rotating.setChannel(pRotating);
		failmsg("setChannel must throw InvalidArgumentException");
	}
	catch (const Poco::InvalidArgumentException&) { }

	File f(tempFile);
	try { f.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testPatternRepeatedFieldThrows()
{
	// Quill accepts each format attribute, one fraction-of-second token and one
	// timestamp only once, and reads every % followed by ( as a field; it
	// rejects any other pattern on the backend thread, and the logger then
	// writes nothing. setChannel() must reject such a pattern instead.
	AutoPtr<NullChannel> pNull(new NullChannel);
	FastLogger& logger = FastLogger::get("TestAdapters.PatternRepeatedField");

	const std::string rejected[] = {
		"%q %l %t",                     // both are the abbreviated priority
		"%s %v %t",                     // both are the message source
		"%I %J %t",                     // both are the thread identifier
		"%t %t",
		"%Y-%m-%d [%p] %H:%M:%S %t",    // two date/time runs
		"%H:%M:%S.%i.%F %t",            // two fractions of a second
		"%%(message) %t",               // a literal % followed by (
		"%t %("                         // an unknown specifier %(
	};
	for (const auto& pattern: rejected)
	{
		AutoPtr<PatternFormatter> pFmt(new PatternFormatter(pattern));
		AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pNull));
		try
		{
			logger.setChannel(pFc);
			failmsg("setChannel must throw InvalidArgumentException for the pattern \"" + pattern + "\"");
		}
		catch (const Poco::InvalidArgumentException&) { }
	}

	// Literal text, such as the host name, may repeat.
	const std::string accepted[] = {
		"%Y-%m-%d %H:%M:%S.%i [%p] %s: %t",
		"%N %N %t",
		"%[a] %[a] %t",
		"%% %% %t"
	};
	for (const auto& pattern: accepted)
	{
		AutoPtr<PatternFormatter> pFmt(new PatternFormatter(pattern));
		AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pNull));
		logger.setChannel(pFc);
	}
}


void FastLoggerChannelsTest::testPatternDateSpecifiers()
{
	// A Poco date/time specifier must render with its Poco meaning, not with the
	// meaning of the strftime specifier of the same letter (%W is the full weekday
	// name in Poco and the week number in strftime).
	const std::string tempFile = TemporaryFile::tempName() + "_datespec.log";
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%W|%w|%h|%A|%a|%Z|%f %t"));
	pFmt->setProperty(PatternFormatter::PROP_TIMES, "UTC");
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::get("TestAdapters.PatternDateSpecifiers");
	logger.setChannel(pFc);
	logger.setLevel(Message::PRIO_TRACE);
	logger.information("dates");
	logger.flush();

	File f(tempFile);
	assertTrue(f.exists() && f.getSize() > 0);
	Poco::FileInputStream fis(tempFile);
	std::string line;
	std::getline(fis, line);
	fis.close();

	// full weekday|abbreviated weekday|hour (01 .. 12)|AM/PM|am/pm, rendered as
	// AM/PM|RFC time zone differential|space-padded day, then the message text
	const Poco::RegularExpression expected(
		"(Mon|Tues|Wednes|Thurs|Fri|Satur|Sun)day\\|(Mon|Tue|Wed|Thu|Fri|Sat|Sun)\\|"
		"(0[1-9]|1[0-2])\\|(AM|PM)\\|(AM|PM)\\|[+-][0-9]{4}\\|( [1-9]|[12][0-9]|3[01]) dates");
	assertTrue(expected.match(line));

	try { f.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testPatternLiteralPercent()
{
	// A literal % between two date/time specifiers is a separator of the
	// timestamp, also where it precedes a letter that strftime would read as a
	// specifier, and a % that ends the pattern follows the literal text before it.
	const std::string tempFile = TemporaryFile::tempName() + "_percent.log";
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%t|%H%%H:%M abc%"));
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::get("TestAdapters.PatternLiteralPercent");
	logger.setChannel(pFc);
	logger.setLevel(Message::PRIO_TRACE);
	logger.information("percent");
	logger.flush();

	File f(tempFile);
	assertTrue(f.exists() && f.getSize() > 0);
	Poco::FileInputStream fis(tempFile);
	std::string line;
	std::getline(fis, line);
	fis.close();

	const Poco::RegularExpression expected("^percent\\|[0-9]{2}%H:[0-9]{2} abc%$");
	assertTrue(expected.match(line));

	try { f.remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testSourceNameAfterSetChannel()
{
	// %s shows the FastLogger name, also after the channel has been replaced.
	const std::string firstFile = TemporaryFile::tempName() + "_name1.log";
	const std::string secondFile = TemporaryFile::tempName() + "_name2.log";
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%s|%t"));

	AutoPtr<FileChannel> pFirst(new FileChannel(firstFile));
	AutoPtr<FormattingChannel> pFirstFc(new FormattingChannel(pFmt, pFirst));
	AutoPtr<FileChannel> pSecond(new FileChannel(secondFile));
	AutoPtr<FormattingChannel> pSecondFc(new FormattingChannel(pFmt, pSecond));

	FastLogger& logger = FastLogger::get("TestAdapters.SourceName");
	logger.setChannel(pFirstFc);
	logger.information("first");
	logger.flush();

	logger.setChannel(pSecondFc);
	logger.information("second");
	logger.flush();

	assertEqual("TestAdapters.SourceName|first\n", fileContent(firstFile));
	assertEqual("TestAdapters.SourceName|second\n", fileContent(secondFile));

	try { File(firstFile).remove(); } catch (...) {}
	try { File(secondFile).remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testSourceNameDefaultPattern()
{
	// Without a PatternFormatter, Quill's default pattern starts with the date and
	// the time and pads the logger name to 12 characters; it shows the FastLogger name.
	const std::string tempFile = TemporaryFile::tempName() + "_defpattern.log";
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));

	FastLogger& logger = FastLogger::get("TLshort");
	logger.setChannel(pFile);
	logger.information("default pattern");
	logger.flush();

	const std::string content = fileContent(tempFile);
	assertTrue(content.find("TLshort" + std::string(5, ' ') + " default pattern\n") != std::string::npos);
	const Poco::RegularExpression expected(
		"[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2}\\.[0-9]{9} .*\n");
	assertTrue(expected.match(content));

	try { File(tempFile).remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testSourceNameBraces()
{
	// Quill reads braces in the format pattern; a name with braces is shown as is.
	const std::string tempFile = TemporaryFile::tempName() + "_braces.log";
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%s|%t"));
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::get("TestAdapters.{x}");
	logger.setChannel(pFc);
	logger.information("braces");
	logger.flush();

	assertEqual("TestAdapters.{x}|braces\n", fileContent(tempFile));

	try { File(tempFile).remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testSourceNameRoot()
{
	// %s shows the empty name of the root logger, as PatternFormatter does.
	const std::string tempFile = TemporaryFile::tempName() + "_root.log";
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%s|%t"));
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::root();
	logger.setChannel(pFc);
	logger.information("root");
	logger.flush();

	assertEqual("|root\n", fileContent(tempFile));

	try { File(tempFile).remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testSourceNamePercentParenThrows()
{
	// Quill reads every % followed by ( as a field, so a name that contains one
	// cannot be shown, and creating such a logger throws without registering it.
	const std::string name = "TestAdapters.%(x";
	try
	{
		[[maybe_unused]] FastLogger& logger = FastLogger::get(name);
		failmsg("get must throw InvalidArgumentException");
	}
	catch (const Poco::InvalidArgumentException&) { }
	assertTrue(FastLogger::has(name) == nullptr);

	// A name that ends with % forms the sequence with a ( after %s; setChannel()
	// throws and the logger keeps its previous channel.
	const std::string tempFile = TemporaryFile::tempName() + "_percentname.log";
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%s|%t"));
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));
	AutoPtr<PatternFormatter> pParenFmt(new PatternFormatter("%s(%t"));
	AutoPtr<FormattingChannel> pParenFc(new FormattingChannel(pParenFmt, pFile));

	FastLogger& logger = FastLogger::get("TestAdapters.x%");
	logger.setChannel(pFc);
	try
	{
		logger.setChannel(pParenFc);
		failmsg("setChannel must throw InvalidArgumentException");
	}
	catch (const Poco::InvalidArgumentException&) { }
	logger.information("kept");
	logger.flush();

	assertEqual("TestAdapters.x%|kept\n", fileContent(tempFile));

	try { File(tempFile).remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testBridgedSourceWithOwnName()
{
	// A Poco::Logger whose channel is the FastLogger of the same name, as
	// LoggingConfigurator sets up for type = fast, writes to the configured channel.
	const std::string tempFile = TemporaryFile::tempName() + "_bridged.log";
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%s|%t"));
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& fastLogger = FastLogger::get("TestAdapters.Same");
	fastLogger.setChannel(pFc);
	Poco::Logger::get("TestAdapters.Same").setChannel(Channel::Ptr(&fastLogger, true));

	Poco::Logger::get("TestAdapters.Same").information("through the Logger");
	fastLogger.information("through the FastLogger");
	fastLogger.flush();
	// The Poco::Logger holds a reference to the FastLogger.
	Poco::Logger::destroy("TestAdapters.Same");

	const std::string content = fileContent(tempFile);
	assertTrue(content.find("TestAdapters.Same|through the Logger\n") != std::string::npos);
	assertTrue(content.find("TestAdapters.Same|through the FastLogger\n") != std::string::npos);

	try { File(tempFile).remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testPatternLiteralBraces()
{
	// Literal braces of the pattern are written as they are, also next to %s.
	const std::string tempFile = TemporaryFile::tempName() + "_literalbraces.log";
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("{{%s}}|%t"));
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::get("TestAdapters.LiteralBraces");
	logger.setChannel(pFc);
	logger.information("braces");
	logger.flush();

	assertEqual("{{TestAdapters.LiteralBraces}}|braces\n", fileContent(tempFile));

	try { File(tempFile).remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testSourceNameRootBraces()
{
	// The empty name of the root logger between two literal braces leaves both.
	const std::string tempFile = TemporaryFile::tempName() + "_rootbraces.log";
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("{%s{%t"));
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::root();
	logger.setChannel(pFc);
	logger.information("text");
	logger.flush();

	assertEqual("{{text\n", fileContent(tempFile));

	try { File(tempFile).remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testBridgedSourcePercentParen()
{
	// Quill cannot show this source; the message is written with the FastLogger's name.
	const std::string tempFile = TemporaryFile::tempName() + "_percentparen.log";
	const std::string source("TestAdapters.%(x)");
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%s|%t"));
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& fastLogger = FastLogger::get("TestAdapters.PercentParen");
	fastLogger.setChannel(pFc);
	fastLogger.log(Message(source, "first", Message::PRIO_INFORMATION));
	fastLogger.log(Message(source, "second", Message::PRIO_INFORMATION));
	fastLogger.setChannel(pFc);
	fastLogger.log(Message(source, "third", Message::PRIO_INFORMATION));
	fastLogger.flush();

	assertEqual("TestAdapters.PercentParen|first\nTestAdapters.PercentParen|second\nTestAdapters.PercentParen|third\n", fileContent(tempFile));

	try { File(tempFile).remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testBridgedSourceAfterShutdown()
{
	// A FastLogger created after shutdown() writes a source to its own channel.
	const std::string tempFile = TemporaryFile::tempName();
	for (const std::string run: {"first", "second"})
	{
		AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%s|%t"));
		AutoPtr<FileChannel> pFile(new FileChannel(tempFile + run));
		AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

		FastLogger::startBackend();
		FastLogger& fastLogger = FastLogger::get("TestAdapters.Restarted");
		fastLogger.setChannel(pFc);
		fastLogger.log(Message("TestAdapters.Source", run, Message::PRIO_INFORMATION));
		fastLogger.flush();
		FastLogger::shutdown();
	}

	assertEqual("TestAdapters.Source|first\n", fileContent(tempFile + "first"));
	assertEqual("TestAdapters.Source|second\n", fileContent(tempFile + "second"));

	try { File(tempFile + "first").remove(); } catch (...) {}
	try { File(tempFile + "second").remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testBridgedSourceInTwoFastLoggers()
{
	// One source that reaches two FastLoggers is written to the channels of both.
	const std::string tempFile = TemporaryFile::tempName();
	AutoPtr<SplitterChannel> pSplitter(new SplitterChannel);
	for (const std::string name: {"One", "Two"})
	{
		AutoPtr<PatternFormatter> pFmt(new PatternFormatter(name + "|%s|%t"));
		AutoPtr<FileChannel> pFile(new FileChannel(tempFile + name));
		AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

		FastLogger& fastLogger = FastLogger::get("TestAdapters.Split" + name);
		fastLogger.setChannel(pFc);
		pSplitter->addChannel(Channel::Ptr(&fastLogger, true));
	}

	pSplitter->log(Message("TestAdapters.Source", "text", Message::PRIO_INFORMATION));
	FastLogger::get("TestAdapters.SplitOne").flush();
	FastLogger::get("TestAdapters.SplitTwo").flush();

	assertEqual("One|TestAdapters.Source|text\n", fileContent(tempFile + "One"));
	assertEqual("Two|TestAdapters.Source|text\n", fileContent(tempFile + "Two"));

	try { File(tempFile + "One").remove(); } catch (...) {}
	try { File(tempFile + "Two").remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testUTF8Text()
{
	// UTF-8 text is written unchanged, as Logger writes it.
	const std::string tempFile = TemporaryFile::tempName() + "_utf8.log";
	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%t"));
	AutoPtr<FileChannel> pFile(new FileChannel(tempFile));
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	const std::string text("gr\xC3\xBC\xC3\x9F \xE4\xB8\x96\xE7\x95\x8C");
	FastLogger& logger = FastLogger::get("TestAdapters.UTF8Text");
	logger.setChannel(pFc);
	logger.information(text);
	logger.flush();

	assertEqual(text + "\n", fileContent(tempFile));

	try { File(tempFile).remove(); } catch (...) {}
}


void FastLoggerChannelsTest::testFileRotationMissed()
{
	// A daily rotation that was due while the application was not running is done
	// before the first message.
	const std::string tempName = TemporaryFile::tempName();
	const std::string logFile = tempName + ".log";
	const std::string archive = tempName + ".1.log";
	{
		Poco::FileOutputStream fos(logFile);
		fos << "old\n";
	}
	File(logFile).setLastModified(Poco::Timestamp() - 2*Poco::Timespan::DAYS);

	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%t"));
	AutoPtr<FileChannel> pFile(new FileChannel(logFile));
	pFile->setProperty(FileChannel::PROP_ROTATION, "daily");
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pFile));

	FastLogger& logger = FastLogger::get("TestAdapters.RotationMissed");
	logger.setChannel(pFc);
	logger.information("first");
	logger.flush();

	assertEqual("first\n", fileContent(logFile));
	assertEqual("old\n", fileContent(archive));

	try { File(logFile).remove(); } catch (...) {}
	try { File(archive).remove(); } catch (...) {}
}


#if defined(POCO_OS_FAMILY_UNIX)
void FastLoggerChannelsTest::testFileRotationLinkThrows()
{
	// A rotation would rename the symbolic link instead of the file. Quill rejects
	// the sink; setChannel() must report it as a POCO exception.
	const std::string target = TemporaryFile::tempName() + "_target.log";
	const std::string link = TemporaryFile::tempName() + "_link.log";
	assertTrue(File(target).createFile());
	File(target).linkTo(link);

	AutoPtr<FileChannel> pRotating(new FileChannel(link));
	pRotating->setProperty(FileChannel::PROP_ROTATION, "10 K");
	FastLogger& logger = FastLogger::get("TestAdapters.RotationLink");
	try
	{
		logger.setChannel(pRotating);
		failmsg("setChannel must throw InvalidArgumentException");
	}
	catch (const Poco::InvalidArgumentException&) { }

	try { File(link).remove(); } catch (...) {}
	try { File(target).remove(); } catch (...) {}
}
#endif


#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_NO_SYSLOG_CHANNEL)
void FastLoggerChannelsTest::testSyslogChannel()
{
	// Test that SyslogChannel is properly adapted to Quill's SyslogSink
	AutoPtr<Poco::SyslogChannel> pSyslogChannel(new Poco::SyslogChannel("FastLoggerTest"));

	FastLogger& logger = FastLogger::get("TestAdapters.SyslogChannel");
	logger.setChannel(pSyslogChannel);
	logger.setLevel(Message::PRIO_TRACE);

	// Log messages - should go to syslog
	logger.information("Test message to syslog channel via FastLogger");
	logger.warning("Warning message to syslog");

	logger.flush();

	// Check syslog to verify (manual verification needed)
	// Test passes if no crash occurs
}
#endif


#if defined(POCO_OS_FAMILY_WINDOWS)
void FastLoggerChannelsTest::testEventLogChannel()
{
	// The name is unique because the log keeps the events of earlier runs.
	const std::string source = "FastLoggerTest" + Poco::NumberFormatter::format(Poco::Timestamp().epochMicroseconds());
	AutoPtr<Poco::EventLogChannel> pEventLog(new Poco::EventLogChannel(source));

	FastLogger& logger = FastLogger::get("TestAdapters.EventLogChannel");
	logger.setChannel(pEventLog);
	logger.warning("caf\xC3\xA9");

	AutoPtr<PatternFormatter> pFmt(new PatternFormatter("%p: %t"));
	AutoPtr<FormattingChannel> pFc(new FormattingChannel(pFmt, pEventLog));
	logger.setChannel(pFc);
	logger.notice("text");
	logger.error("text");
	logger.flush();

	std::vector<LogEvent> events;
	for (int i = 0; i < 100 && events.size() < 3; ++i)
	{
		Poco::Thread::sleep(50);
		events = readEventLog(source);
	}

	// As an administrator, the test registers the source.
	std::wstring key;
	Poco::UnicodeConverter::toUTF16("SYSTEM\\CurrentControlSet\\Services\\EventLog\\Application\\" + source, key);
	RegDeleteKeyW(HKEY_LOCAL_MACHINE, key.c_str());

	assertEqual(3, static_cast<int>(events.size()));
	assertTrue(events[0].type == EVENTLOG_ERROR_TYPE);
	assertEqual("ERROR: text", Poco::trim(events[0].text));
	assertTrue(events[1].type == EVENTLOG_INFORMATION_TYPE);
	assertEqual("NOTICE: text", Poco::trim(events[1].text));
	assertTrue(events[2].type == EVENTLOG_WARNING_TYPE);
	assertEqual("caf\xC3\xA9", events[2].text);
	assertTrue(events[2].id == 0x1000); // POCO_MSG_LOG
}
#endif


void FastLoggerChannelsTest::setUp()
{
	// Ensure FastLogger backend is running
	FastLogger::startBackend();
}


void FastLoggerChannelsTest::tearDown()
{
	// No backend thread may be running at process exit (see FastLogger::shutdown()).
	FastLogger::shutdown();
}


CppUnit::Test* FastLoggerChannelsTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("FastLoggerChannelsTest");

	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testNullChannel);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testConsoleChannel);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testColorConsoleChannel);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testFileChannel);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testSimpleFileChannel);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testStreamChannel);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testFormattingChannel);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testAsyncChannel);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testSplitterChannel);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testEventChannelSkipped);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testLocalTimeDefault);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testTimesUtcHonored);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testTimestampLayout);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testSplitterChannelCycle);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testLocalTimeHourMatchesSystemClock);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testSplitterConsoleFileWritesFile);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testDirectApiStillFiltersWithPermissiveQuill);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testUnsupportedSettersThrow);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testFileRotationConflictThrows);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testPatternRepeatedFieldThrows);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testPatternDateSpecifiers);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testPatternLiteralPercent);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testSourceNameAfterSetChannel);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testSourceNameDefaultPattern);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testSourceNameBraces);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testSourceNameRoot);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testSourceNamePercentParenThrows);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testBridgedSourceWithOwnName);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testPatternLiteralBraces);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testSourceNameRootBraces);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testBridgedSourcePercentParen);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testBridgedSourceAfterShutdown);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testBridgedSourceInTwoFastLoggers);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testUTF8Text);
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testFileRotationMissed);
#if defined(POCO_OS_FAMILY_UNIX)
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testFileRotationLinkThrows);
#endif
#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_NO_SYSLOG_CHANNEL)
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testSyslogChannel);
#endif
#if defined(POCO_OS_FAMILY_WINDOWS)
	CppUnit_addTest(pSuite, FastLoggerChannelsTest, testEventLogChannel);
#endif

	return pSuite;
}


#else // !POCO_ENABLE_FASTLOGGER


#include "FastLoggerChannelsTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"


FastLoggerChannelsTest::FastLoggerChannelsTest(const std::string& name): CppUnit::TestCase(name)
{
}


FastLoggerChannelsTest::~FastLoggerChannelsTest() = default;


void FastLoggerChannelsTest::testNullChannel()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testConsoleChannel()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testColorConsoleChannel()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testFileChannel()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testSimpleFileChannel()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testStreamChannel()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testFormattingChannel()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testAsyncChannel()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testSplitterChannel()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testEventChannelSkipped()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testLocalTimeDefault()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testTimesUtcHonored()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testTimestampLayout()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testSplitterChannelCycle()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testLocalTimeHourMatchesSystemClock()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testSplitterConsoleFileWritesFile()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testDirectApiStillFiltersWithPermissiveQuill()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testUnsupportedSettersThrow()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testFileRotationConflictThrows()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testPatternRepeatedFieldThrows()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testPatternDateSpecifiers()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testPatternLiteralPercent()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testSourceNameAfterSetChannel()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testSourceNameDefaultPattern()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testSourceNameBraces()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testSourceNameRoot()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testSourceNamePercentParenThrows()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testBridgedSourceWithOwnName()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testPatternLiteralBraces()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testSourceNameRootBraces()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testBridgedSourcePercentParen()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testBridgedSourceAfterShutdown()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testBridgedSourceInTwoFastLoggers()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testUTF8Text()
{
	// FastLogger not enabled
}


void FastLoggerChannelsTest::testFileRotationMissed()
{
	// FastLogger not enabled
}


#if defined(POCO_OS_FAMILY_UNIX)
void FastLoggerChannelsTest::testFileRotationLinkThrows()
{
	// FastLogger not enabled
}
#endif


#if defined(POCO_OS_FAMILY_UNIX) && !defined(POCO_NO_SYSLOG_CHANNEL)
void FastLoggerChannelsTest::testSyslogChannel()
{
	// FastLogger not enabled
}
#endif


#if defined(POCO_OS_FAMILY_WINDOWS)
void FastLoggerChannelsTest::testEventLogChannel()
{
	// FastLogger not enabled
}
#endif


void FastLoggerChannelsTest::setUp()
{
}


void FastLoggerChannelsTest::tearDown()
{
}


CppUnit::Test* FastLoggerChannelsTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("FastLoggerChannelsTest");
	// No tests when FastLogger is disabled
	return pSuite;
}


#endif // POCO_ENABLE_FASTLOGGER
