//
// MailStreamTest.h
//
// Definition of the MailStreamTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef MailStreamTest_INCLUDED
#define MailStreamTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"
#include "RandomStreamReader.h"
#include <istream>
#include <string>
#include <vector>


class MailStreamTest: public CppUnit::TestCase
{
public:
	explicit MailStreamTest(const std::string& name);
	~MailStreamTest() override;

	void testMailInputStream();
	void testMailOutputStream();
	void testWriteBlocksAsCharacters();
	void testWriteSplitAtEveryPosition();
	void testCloseAfterBlockWrite();
	void testReadBlocksAsCharacters();
	void testReadWithoutTerminatingLine();
	void testReadHighBytes();
	void testUngetAfterRead();
	void testReadSourceException();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	std::string writeBothWays(const std::string& data, const std::vector<std::size_t>& blockLengths);
		/// Writes data to a MailOutputStream with write() in blocks of the given
		/// lengths and to another one with put(), closes both, checks that they
		/// give the same output and states, and returns the output.

	RandomStreamReader::Result readBothWays(std::istream& blockSource, std::istream& charSource, Poco::UInt32 seed, std::ios::iostate exceptions = std::ios::goodbit, RandomStreamReader::Unget unget = RandomStreamReader::Unget::NO);
		/// Reads a MailInputStream over each source with RandomStreamReader, with
		/// unget() as unget says, with read() over blockSource and with get() over
		/// charSource, checks that both give the same result and returns it. The
		/// mail streams throw on the states in exceptions.
};


#endif // MailStreamTest_INCLUDED
