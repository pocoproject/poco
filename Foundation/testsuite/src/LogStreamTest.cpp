//
// LogStreamTest.cpp
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "LogStreamTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Logger.h"
#include "Poco/LogStream.h"
#include "Poco/AutoPtr.h"
#include "TestChannel.h"


using Poco::Logger;
using Poco::LogStream;
using Poco::Channel;
using Poco::Message;
using Poco::AutoPtr;


LogStreamTest::LogStreamTest(const std::string& name): CppUnit::TestCase(name)
{
}


LogStreamTest::~LogStreamTest() = default;


void LogStreamTest::testLogStream()
{
	AutoPtr<TestChannel> pChannel = new TestChannel;
	Logger& root = Logger::root();
	root.setChannel(pChannel);

	LogStream ls(root);

	ls << "information" << ' ' << 1 << std::endl;
	assertTrue (pChannel->list().begin()->getPriority() == Message::PRIO_INFORMATION);
	assertTrue (pChannel->list().begin()->getText() == "information 1");
	pChannel->list().clear();

	ls.error() << "error" << std::endl;
	assertTrue (pChannel->list().begin()->getPriority() == Message::PRIO_ERROR);
	assertTrue (pChannel->list().begin()->getText() == "error");
	pChannel->list().clear();
}


void LogStreamTest::testByteFFKeepsStreamGood()
{
	constexpr char LOGGER_NAME[] = "LogStreamTest";

	AutoPtr<TestChannel> pChannel = new TestChannel;
	bool good = false;
	{
		Logger& logger = Logger::get(LOGGER_NAME);
		logger.setChannel(pChannel);
		logger.setLevel(Message::PRIO_INFORMATION);

		LogStream ls(logger);

		// put() reaches writeToDevice() on every standard library; << may write through sputn().
		ls.put('\xff');
		ls << '\xff' << "a\xff" "b" << std::endl;
		good = ls.good();
	}
	// Destroyed before the checks because LoggerTest checks the number of loggers.
	Logger::destroy(LOGGER_NAME);
	assertTrue (good);
	assertEqual (1, pChannel->list().size());
	assertEqual ("\xff\xff" "a\xff" "b", pChannel->list().begin()->getText());
}


void LogStreamTest::setUp()
{
}


void LogStreamTest::tearDown()
{
}


CppUnit::Test* LogStreamTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("LogStreamTest");

	CppUnit_addTest(pSuite, LogStreamTest, testLogStream);
	CppUnit_addTest(pSuite, LogStreamTest, testByteFFKeepsStreamGood);

	return pSuite;
}
