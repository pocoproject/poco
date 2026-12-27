//
// RandomStreamTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "RandomStreamTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/RandomStream.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <vector>
#include <cmath>
#if (defined(__linux__) && !defined(__ANDROID__)) || defined(__APPLE__) || defined(__FreeBSD__)
#include <sys/resource.h>
#define POCO_TEST_NO_FILE_DESCRIPTORS
#endif


using Poco::RandomInputStream;
using Poco::RandomBuf;


#if defined(__linux__) && !defined(__ANDROID__)
#include "Poco/Process.h"


namespace {


[[nodiscard]] int runTestApp(const std::string& mode)
	/// Runs TestApp in the given mode and returns its exit code.
{
	std::string name("TestApp");
#if defined(_DEBUG)
	name += "d";
#endif
	std::vector<std::string> args;
	args.push_back(mode);
	Poco::ProcessHandle ph = Poco::Process::launch(name, args);
	return ph.wait();
}


} // namespace
#endif


RandomStreamTest::RandomStreamTest(const std::string& name): CppUnit::TestCase(name)
{
}


RandomStreamTest::~RandomStreamTest() = default;


void RandomStreamTest::testStream()
{
	RandomInputStream rnd;

	const int n = 16;
	std::vector<int> d(n, 0);
	for (int i = 0; i < 1000; ++i)
	{
		unsigned char c;
		rnd >> c;
		d[c & 0x0F]++;
		d[(c >> 4) & 0x0F]++;
	}
	int sum = 0;
	for (const int count: d) sum += count;
	int avg = sum/n;
	int var = 0;
	for (const int count: d) var += (count - avg)*(count - avg);
	var /= n;
	int sd = static_cast<int>(std::sqrt(static_cast<double>(var)));

	assertTrue (110 < avg && avg < 140);
	assertTrue (sd < 20);
}


void RandomStreamTest::testFillFromSystem()
{
	std::vector<unsigned char> first(64, 0);
	std::vector<unsigned char> second(64, 0);
	RandomBuf::fillFromSystem(first.data(), first.size());
	RandomBuf::fillFromSystem(second.data(), second.size());
	assertTrue (first != second);

	unsigned char guard = 0xA5;
	RandomBuf::fillFromSystem(&guard, 0);
	assertTrue (guard == 0xA5);

	// More than one request to the system: the end is filled as well.
	std::vector<unsigned char> large(1000, 0);
	RandomBuf::fillFromSystem(large.data(), large.size());
	assertTrue (std::any_of(large.end() - 32, large.end(), [](unsigned char c) { return c != 0; }));
}


void RandomStreamTest::testSystemSource()
{
#if defined(POCO_TEST_NO_FILE_DESCRIPTORS)
	// A process that cannot open a file gets at the random source of the
	// system, and the default stream delivers as well.
	const std::streamsize size = 64;
	std::vector<unsigned char> bytes(size, 0);
	std::vector<char> streamBytes(size, 0);
	struct rlimit limit;
	assertTrue (getrlimit(RLIMIT_NOFILE, &limit) == 0);
	struct rlimit none = limit;
	none.rlim_cur = 0;
	assertTrue (setrlimit(RLIMIT_NOFILE, &none) == 0);
	bool filled = true;
	try
	{
		RandomBuf::fillFromSystem(bytes.data(), bytes.size());
	}
	catch (const Poco::SystemException&)
	{
		filled = false;
	}
	RandomInputStream rnd;
	rnd.read(streamBytes.data(), size);
	const bool delivered = rnd.good() && rnd.gcount() == size;
	const bool restored = setrlimit(RLIMIT_NOFILE, &limit) == 0;
	assertTrue (restored);
	assertTrue (filled);
	assertTrue (std::any_of(bytes.begin(), bytes.end(), [](unsigned char c) { return c != 0; }));
	assertTrue (delivered);
#endif
}


void RandomStreamTest::testSystemSourceFails()
{
#if defined(__linux__) && !defined(__ANDROID__)
	// TestApp makes getrandom() fail and takes all file descriptors away.
	const int rc = runTestApp("-random-no-source");
	if (rc == 2)
	{
		warnmsg("seccomp filter not available, skipping test");
		return;
	}
	assertEqual (0, rc);
#endif
}


void RandomStreamTest::testDeviceFallback()
{
#if defined(__linux__) && !defined(__ANDROID__)
	// TestApp makes getrandom() fail as a sandbox does that forbids it.
	const int rc = runTestApp("-random-device-fallback");
	if (rc == 2)
	{
		warnmsg("seccomp filter not available, skipping test");
		return;
	}
	assertEqual (0, rc);
#endif
}


void RandomStreamTest::setUp()
{
}


void RandomStreamTest::tearDown()
{
}


CppUnit::Test* RandomStreamTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("RandomStreamTest");

	CppUnit_addTest(pSuite, RandomStreamTest, testStream);
	CppUnit_addTest(pSuite, RandomStreamTest, testFillFromSystem);
	CppUnit_addTest(pSuite, RandomStreamTest, testSystemSource);
	CppUnit_addTest(pSuite, RandomStreamTest, testSystemSourceFails);
	CppUnit_addTest(pSuite, RandomStreamTest, testDeviceFallback);

	return pSuite;
}
