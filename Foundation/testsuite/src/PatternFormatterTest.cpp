//
// PatternFormatterTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "PatternFormatterTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/PatternFormatter.h"
#include "Poco/Message.h"
#include "Poco/DateTime.h"
#include "Poco/DateTimeFormatter.h"
#include "Poco/Timestamp.h"
#include "Poco/Timezone.h"
#include "Poco/Exception.h"


using Poco::PatternFormatter;
using Poco::Message;
using Poco::DateTime;
using Poco::DateTimeFormatter;
using Poco::Timestamp;
using Poco::Timezone;
using Poco::NotFoundException;


PatternFormatterTest::PatternFormatterTest(const std::string& name): CppUnit::TestCase(name)
{
}


PatternFormatterTest::~PatternFormatterTest() = default;


void PatternFormatterTest::testPatternFormatter()
{
	Message msg;
	PatternFormatter fmt;
	msg.setSource("TestSource");
	msg.setText("Test message text");
	msg.setPid(1234);
	msg.setTid(1);
	msg.setThread("TestThread");
	msg.setPriority(Message::PRIO_ERROR);
	msg.setTime(DateTime(2005, 1, 1, 14, 30, 15, 500).timestamp());
	msg.setSourceFile(__FILE__);
	msg["testParam"] = "Test Parameter";

	std::string result;
	fmt.setProperty("pattern", "%Y-%m-%dT%H:%M:%S [%s] %p: %t");
	fmt.format(msg, result);
	assertTrue (result == "2005-01-01T14:30:15 [TestSource] Error: Test message text");

	result.clear();
	fmt.setProperty("pattern", "%w, %e %b %y %H:%M:%S.%i [%s:%I:%T] %q: %t");
	fmt.format(msg, result);
	assertTrue (result == "Sat, 1 Jan 05 14:30:15.500 [TestSource:1:TestThread] E: Test message text");

	result.clear();
	fmt.setProperty("pattern", "%Y-%m-%d %H:%M:%S [%N:%P:%s]%l-%t");
	fmt.format(msg, result);
	assertTrue (result.starts_with("2005-01-01 14:30:15 ["));
	assertTrue (result.find(":TestSource]3-Test message text") != std::string::npos);

	result.clear();
	assertTrue (fmt.getProperty("times") == "UTC");
	fmt.setProperty("times", "local");
	fmt.format(msg, result);
	// Mirrors the conversion in PatternFormatter::format(); hard-coding the date
	// fails wherever the local offset pushes the message past midnight.
	Timestamp localTime = msg.getTime();
	localTime += (Timezone::utcOffset() + Timezone::dst()) * Timestamp::resolution();
	assertTrue (result.starts_with(DateTimeFormatter::format(localTime, "%Y-%m-%d %H:%M:%S [")));
	assertTrue (result.find(":TestSource]3-Test message text") != std::string::npos);

	result.clear();
	fmt.setProperty("pattern", "%[testParam]");
	fmt.format(msg, result);
	assertTrue (result == "Test Parameter");

	result.clear();
	fmt.setProperty("pattern", "%[testParam] %p");
	fmt.format(msg, result);
	assertTrue (result == "Test Parameter Error");

	result.clear();
	fmt.setProperty("pattern", "start %v[10] end");
	fmt.format(msg, result);
	assertTrue (result == "start TestSource end");

	result.clear();
	fmt.setProperty("pattern", "start %v[12] end");
	fmt.format(msg, result);
	assertTrue (result == "start TestSource   end");

	result.clear();
	fmt.setProperty("pattern", "start %v[8] end");
	fmt.format(msg, result);
	assertTrue (result == "start stSource end");

	result.clear();
	fmt.setProperty("pattern", "%O");
	fmt.format(msg, result);
	assertTrue (result == "PatternFormatterTest.cpp");

	result.clear();
	fmt.setProperty("priorityNames", "FATAL,CRITICAL,SPECIAL_ERROR_NAME,WARN,NOTICE,INFO,DEBUG,TRACE");
	fmt.setProperty("pattern", "%p");
	fmt.format(msg, result);
	assertTrue (result == "SPECIAL_ERROR_NAME");
}


void PatternFormatterTest::testExtractBasename()
{
	PatternFormatter fmt;
	fmt.setProperty("pattern", "%O");
	std::string result;

	// Test Unix-style paths (should work on all platforms)
	Message msg1("src", "text", Message::PRIO_INFORMATION, "/path/to/file.cpp", 1);
	fmt.format(msg1, result);
	assertTrue (result == "file.cpp");

	result.clear();
	Message msg2("src", "text", Message::PRIO_INFORMATION, "/very/long/path/to/source/file/TestFile.cpp", 42);
	fmt.format(msg2, result);
	assertTrue (result == "TestFile.cpp");

	// Test filename only (no path)
	result.clear();
	Message msg3("src", "text", Message::PRIO_INFORMATION, "file.cpp", 1);
	fmt.format(msg3, result);
	assertTrue (result == "file.cpp");

	// Test empty path
	result.clear();
	Message msg4("src", "text", Message::PRIO_INFORMATION, "", 1);
	fmt.format(msg4, result);
	assertTrue (result == "");

	// Test null path
	result.clear();
	Message msg5("src", "text", Message::PRIO_INFORMATION, nullptr, 1);
	fmt.format(msg5, result);
	assertTrue (result == "");

	// Test path ending with separator
	result.clear();
	Message msg6("src", "text", Message::PRIO_INFORMATION, "/path/to/dir/", 1);
	fmt.format(msg6, result);
	assertTrue (result == "");

	// Test root path
	result.clear();
	Message msg7("src", "text", Message::PRIO_INFORMATION, "/", 1);
	fmt.format(msg7, result);
	assertTrue (result == "");

#if defined(_WIN32)
	// On Windows, backslash is also a separator
	result.clear();
	Message msg8("src", "text", Message::PRIO_INFORMATION, "C:\\path\\to\\file.cpp", 1);
	fmt.format(msg8, result);
	assertTrue (result == "file.cpp");

	result.clear();
	Message msg9("src", "text", Message::PRIO_INFORMATION, "C:\\path/mixed\\separators/file.cpp", 1);
	fmt.format(msg9, result);
	assertTrue (result == "file.cpp");
#else
	// On Unix, backslash is a valid filename character, not a separator
	result.clear();
	Message msg8("src", "text", Message::PRIO_INFORMATION, "/path/to/fi\\le.cpp", 1);
	fmt.format(msg8, result);
	assertTrue (result == "fi\\le.cpp");

	result.clear();
	Message msg9("src", "text", Message::PRIO_INFORMATION, "/path/file\\with\\backslashes.cpp", 1);
	fmt.format(msg9, result);
	assertTrue (result == "file\\with\\backslashes.cpp");
#endif
}


void PatternFormatterTest::testMissingParameter()
{
	Message msg;
	msg["a"] = "1";
	const Message& cmsg = msg;
	try
	{
		failmsg ("const operator [] returned '" + cmsg["b"] + "' for a missing parameter");
	}
	catch (NotFoundException& exc)
	{
		assertMessageEqual ("b", exc.message());
	}
	assertFalse (cmsg.has("b"));

	PatternFormatter fmt("%[b]");
	std::string result;
	fmt.format(msg, result);
	assertTrue (result.empty());
	assertFalse (msg.has("b"));
	assertTrue (msg.getAll().size() == 1);
}


void PatternFormatterTest::testWeekdayOfFirstDate()
{
	// -4713-01-01, the first day DateTime accepts, is a Wednesday
	Message msg;
	msg.setTime(DateTime(-4713, 1, 1).timestamp());
	PatternFormatter fmt("%w %W");
	std::string result;
	fmt.format(msg, result);
	assertEqual ("Wed Wednesday", result);
}


void PatternFormatterTest::setUp()
{
}


void PatternFormatterTest::tearDown()
{
}


CppUnit::Test* PatternFormatterTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("PatternFormatterTest");

	CppUnit_addTest(pSuite, PatternFormatterTest, testPatternFormatter);
	CppUnit_addTest(pSuite, PatternFormatterTest, testExtractBasename);
	CppUnit_addTest(pSuite, PatternFormatterTest, testMissingParameter);
	CppUnit_addTest(pSuite, PatternFormatterTest, testWeekdayOfFirstDate);

	return pSuite;
}
