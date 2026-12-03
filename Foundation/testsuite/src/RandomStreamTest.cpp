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
#include <vector>
#include <cmath>
#if defined(__linux__) || defined(__APPLE__) || defined(__FreeBSD__)
#include <sys/resource.h>
#define POCO_TEST_NO_FILE_DESCRIPTORS
#endif


using Poco::RandomInputStream;
using Poco::RandomBuf;


RandomStreamTest::RandomStreamTest(const std::string& name): CppUnit::TestCase(name)
{
}


RandomStreamTest::~RandomStreamTest()
{
}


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
	for (int k = 0; k < n; ++k) sum += d[k];
	int avg = sum/n;
	int var = 0;
	for (int k = 0; k < n; ++k) var += (d[k] - avg)*(d[k] - avg);
	var /= n;
	int sd = int(std::sqrt((double) var));

	assertTrue (110 < avg && avg < 140);
	assertTrue (sd < 20);
}


void RandomStreamTest::testSystemSource()
{
	// The random source of the system alone delivers as well.
	const std::streamsize size = 64;
	std::vector<char> first(size, 0);
	std::vector<char> second(size, 0);
	RandomInputStream rnd(RandomBuf::SOURCE_SYSTEM);
	rnd.read(first.data(), size);
	assertTrue (rnd.good());
	assertTrue (rnd.gcount() == size);
	rnd.read(second.data(), size);
	assertTrue (rnd.gcount() == size);
	assertTrue (first != second);

#if defined(POCO_TEST_NO_FILE_DESCRIPTORS)
	// A process that cannot open a file does not get at the source of
	// the system: a stream that may generate its data still delivers,
	// one that must not is at its end.
	struct rlimit limit;
	assertTrue (getrlimit(RLIMIT_NOFILE, &limit) == 0);
	struct rlimit none = limit;
	none.rlim_cur = 0;
	assertTrue (setrlimit(RLIMIT_NOFILE, &none) == 0);
	RandomInputStream any;
	any.read(first.data(), size);
	const bool generated = any.good() && any.gcount() == size;
	RandomInputStream system(RandomBuf::SOURCE_SYSTEM);
	system.read(second.data(), size);
	const bool ended = system.eof() && system.gcount() == 0;
	const bool restored = setrlimit(RLIMIT_NOFILE, &limit) == 0;
	assertTrue (restored);
	assertTrue (generated);
	assertTrue (ended);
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
	CppUnit_addTest(pSuite, RandomStreamTest, testSystemSource);

	return pSuite;
}
