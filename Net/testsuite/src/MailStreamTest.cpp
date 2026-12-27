//
// MailStreamTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "MailStreamTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/MailStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/Random.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <iterator>
#include <sstream>
#include <streambuf>


using Poco::Net::MailInputStream;
using Poco::Net::MailOutputStream;
using Poco::StreamCopier;


namespace {


constexpr Poco::UInt32 SEED = 1234567;
constexpr int ROUNDS = 100;
constexpr Poco::UInt32 MAX_TEXT_LENGTH = 3000;
constexpr std::size_t MAX_WINDOW = 7;
const std::string EXTRA_DATA("not part of the mail\r\n.\r\n");


class WindowStreamBuf: public std::streambuf
	/// Hands out its data in windows of one to MAX_WINDOW characters, so that runs
	/// and line breaks cross the end of the get area, and throws from underflow()
	/// when the data before failAt has been read.
{
public:
	WindowStreamBuf() = delete;
	explicit WindowStreamBuf(const std::string& data, std::size_t failAt = std::string::npos);
	~WindowStreamBuf() override = default;

protected:
	[[nodiscard]] int_type underflow() override;

private:
	std::string _data;
	std::size_t _failAt;
	std::size_t _pos = 0;
	std::size_t _window = 0;
};


WindowStreamBuf::WindowStreamBuf(const std::string& data, std::size_t failAt):
	_data(data),
	_failAt(failAt)
{
}


WindowStreamBuf::int_type WindowStreamBuf::underflow()
{
	if (_pos == _failAt) throw Poco::IOException("source failed");
	if (_pos == _data.size()) return traits_type::eof();

	_window = _window % MAX_WINDOW + 1;
	const std::size_t end = std::min({_pos + _window, _data.size(), _failAt});
	char* pBegin = _data.data() + _pos;
	setg(pBegin, pBegin, _data.data() + end);
	_pos = end;
	return traits_type::to_int_type(*pBegin);
}


class UnbufferedSourceBuf: public std::streambuf
	/// Has no get area, so in_avail() is 0 and every character comes from uflow().
{
public:
	UnbufferedSourceBuf() = delete;
	explicit UnbufferedSourceBuf(const std::string& data);
	~UnbufferedSourceBuf() override = default;

protected:
	[[nodiscard]] int_type underflow() override;
	[[nodiscard]] int_type uflow() override;

private:
	std::string _data;
	std::size_t _pos = 0;
};


UnbufferedSourceBuf::UnbufferedSourceBuf(const std::string& data):
	_data(data)
{
}


UnbufferedSourceBuf::int_type UnbufferedSourceBuf::underflow()
{
	return (_pos < _data.size()) ? traits_type::to_int_type(_data[_pos]) : traits_type::eof();
}


UnbufferedSourceBuf::int_type UnbufferedSourceBuf::uflow()
{
	const int_type c = underflow();
	if (c != traits_type::eof()) ++_pos;
	return c;
}


[[nodiscard]] std::string randomText(Poco::Random& rnd, std::size_t length)
	/// Text with many CR, LF, dots, bytes 0x80 and 0xFF, and no NUL.
{
	static const std::string ALPHABET("\r\n.\x80\xff" "ab");
	std::string text;
	for (std::size_t i = 0; i < length; ++i)
	{
		text += ALPHABET[rnd.next(static_cast<Poco::UInt32>(ALPHABET.size()))];
	}
	return text;
}


[[nodiscard]] std::vector<std::size_t> randomBlockLengths(Poco::Random& rnd, std::size_t total)
	/// Splits total into random block lengths.
{
	std::vector<std::size_t> lengths;
	while (total > 0)
	{
		const std::size_t length = std::min(total, static_cast<std::size_t>(RandomStreamReader::randomLength(rnd)));
		lengths.push_back(length);
		total -= length;
	}
	return lengths;
}


[[nodiscard]] std::string dotStuffed(const std::string& body)
	/// A dot at the start of a line is doubled, as a mail sender does it.
{
	std::string data;
	for (std::size_t i = 0; i < body.size(); ++i)
	{
		if (body[i] == '.' && (i == 0 || (i >= 2 && body.compare(i - 2, 2, "\r\n") == 0))) data += '.';
		data += body[i];
	}
	return data;
}


[[nodiscard]] std::string rest(std::istream& istr)
	/// Returns what is left in the stream buffer of istr.
{
	return std::string(std::istreambuf_iterator<char>(istr.rdbuf()), std::istreambuf_iterator<char>());
}


} // namespace


MailStreamTest::MailStreamTest(const std::string& name): CppUnit::TestCase(name)
{
}


MailStreamTest::~MailStreamTest() = default;


void MailStreamTest::testMailInputStream()
{
	std::istringstream istr(
		"From: john.doe@no.domain\r\n"
		"To: jane.doe@no.domain\r\n"
		"Subject: test\r\n"
		"\r\n"
		"This is a test.\r\n"
		"\rThis.is.\ngarbage\r.\r\n"
		".This line starts with a period.\r\n"
		"..and this one too\r\n"
		"..\r\n"
		".\r\n"
	);

	MailInputStream mis(istr);
	std::ostringstream ostr;
	StreamCopier::copyStream(mis, ostr);
	std::string s(ostr.str());
	assertTrue (s ==
		"From: john.doe@no.domain\r\n"
		"To: jane.doe@no.domain\r\n"
		"Subject: test\r\n"
		"\r\n"
		"This is a test.\r\n"
		"\rThis.is.\ngarbage\r.\r\n"
		".This line starts with a period.\r\n"
		".and this one too\r\n"
		".\r\n"
	);
}


void MailStreamTest::testMailOutputStream()
{
	std::string msg(
		"From: john.doe@no.domain\r\n"
		"To: jane.doe@no.domain\r\n"
		"Subject: test\r\n"
		"\r\n"
		"This is a test.\r\n"
		"\n.\n"
		"\rThis.is.\ngarbage\r.\r\n"
		".This line starts with a period.\r\n"
		"\r\n"
		".and this one too\r\n"
		".\r\n"
	);

	std::ostringstream ostr;
	MailOutputStream mos(ostr);
	mos << msg;
	mos.close();
	std::string s(ostr.str());
	assertTrue (s ==
		"From: john.doe@no.domain\r\n"
		"To: jane.doe@no.domain\r\n"
		"Subject: test\r\n"
		"\r\n"
		"This is a test.\r\n"
		"\r\n..\r\n"
		"\rThis.is.\r\ngarbage\r.\r\n"
		"..This line starts with a period.\r\n"
		"\r\n"
		"..and this one too\r\n"
		"..\r\n"
		".\r\n"
	);
}


void MailStreamTest::testWriteBlocksAsCharacters()
{
	Poco::Random rnd;
	rnd.seed(SEED);
	for (int round = 0; round < ROUNDS; ++round)
	{
		const std::string data = randomText(rnd, rnd.next(MAX_TEXT_LENGTH));
		writeBothWays(data, randomBlockLengths(rnd, data.size()));
	}
}


void MailStreamTest::testWriteSplitAtEveryPosition()
{
	const std::string data("a\r\n.b\r\n..c\r\n.\r\nd\n.e");
	for (std::size_t pos = 0; pos <= data.size(); ++pos)
	{
		assertEqual ("a\r\n..b\r\n...c\r\n..\r\nd\r\n..e\r\n.\r\n", writeBothWays(data, {pos, data.size() - pos}));
	}
}


void MailStreamTest::testCloseAfterBlockWrite()
{
	assertEqual ("abc\r\r\n.\r\n", writeBothWays("abc\r", {4}));
	assertEqual ("abc\r\n.\r\n", writeBothWays("abc\n", {4}));
	assertEqual ("abc\r\n.\r\n", writeBothWays("abc\r\n", {5}));
}


void MailStreamTest::testReadBlocksAsCharacters()
{
	Poco::Random rnd;
	rnd.seed(SEED);
	for (int round = 0; round < ROUNDS; ++round)
	{
		const std::string body = randomText(rnd, rnd.next(MAX_TEXT_LENGTH));
		const std::string data = dotStuffed(body) + "\r\n.\r\n" + EXTRA_DATA;
		const Poco::UInt32 seed = rnd.next();

		std::istringstream blockStr(data);
		std::istringstream charStr(data);
		assertEqual (body + "\r\n", readBothWays(blockStr, charStr, seed).bytes);
		assertEqual (EXTRA_DATA, rest(blockStr));
		assertEqual (EXTRA_DATA, rest(charStr));

		WindowStreamBuf blockWindowBuf(data);
		std::istream blockWindowStr(&blockWindowBuf);
		WindowStreamBuf charWindowBuf(data);
		std::istream charWindowStr(&charWindowBuf);
		assertEqual (body + "\r\n", readBothWays(blockWindowStr, charWindowStr, seed).bytes);
		assertEqual (EXTRA_DATA, rest(blockWindowStr));
		assertEqual (EXTRA_DATA, rest(charWindowStr));

		UnbufferedSourceBuf blockUnbufferedBuf(data);
		std::istream blockUnbufferedStr(&blockUnbufferedBuf);
		UnbufferedSourceBuf charUnbufferedBuf(data);
		std::istream charUnbufferedStr(&charUnbufferedBuf);
		assertEqual (body + "\r\n", readBothWays(blockUnbufferedStr, charUnbufferedStr, seed).bytes);
		assertEqual (EXTRA_DATA, rest(blockUnbufferedStr));
		assertEqual (EXTRA_DATA, rest(charUnbufferedStr));

		// With unget() the bytes contain characters twice; both paths give the same result.
		std::istringstream blockUngetStr(data);
		std::istringstream charUngetStr(data);
		readBothWays(blockUngetStr, charUngetStr, seed, std::ios::goodbit, RandomStreamReader::Unget::YES);

		WindowStreamBuf blockUngetWindowBuf(data);
		std::istream blockUngetWindowStr(&blockUngetWindowBuf);
		WindowStreamBuf charUngetWindowBuf(data);
		std::istream charUngetWindowStr(&charUngetWindowBuf);
		readBothWays(blockUngetWindowStr, charUngetWindowStr, seed, std::ios::goodbit, RandomStreamReader::Unget::YES);

		UnbufferedSourceBuf blockUngetUnbufferedBuf(data);
		std::istream blockUngetUnbufferedStr(&blockUngetUnbufferedBuf);
		UnbufferedSourceBuf charUngetUnbufferedBuf(data);
		std::istream charUngetUnbufferedStr(&charUngetUnbufferedBuf);
		readBothWays(blockUngetUnbufferedStr, charUngetUnbufferedStr, seed, std::ios::goodbit, RandomStreamReader::Unget::YES);
	}
}


void MailStreamTest::testReadWithoutTerminatingLine()
{
	Poco::Random rnd;
	rnd.seed(SEED);
	for (int round = 0; round < ROUNDS; ++round)
	{
		const std::string body = randomText(rnd, rnd.next(MAX_TEXT_LENGTH));
		const std::string data = dotStuffed(body);
		const Poco::UInt32 seed = rnd.next();

		std::istringstream blockStr(data);
		std::istringstream charStr(data);
		const RandomStreamReader::Result result = readBothWays(blockStr, charStr, seed);
		assertEqual (body, result.bytes);
		assertTrue (result.state.starts_with("eof "));
		assertEqual ("eof fail ", result.sourceState);

		WindowStreamBuf blockWindowBuf(data);
		std::istream blockWindowStr(&blockWindowBuf);
		WindowStreamBuf charWindowBuf(data);
		std::istream charWindowStr(&charWindowBuf);
		assertEqual (body, readBothWays(blockWindowStr, charWindowStr, seed).bytes);
	}
}


void MailStreamTest::testReadHighBytes()
{
	const std::string data("\xff" "a\x80\r\n\x80\xff\r\n.\r\n");

	std::istringstream charStr(data);
	MailInputStream charMail(charStr);
	assertEqual (0xFF, charMail.get());
	assertEqual ('a', charMail.get());
	assertEqual (0x80, charMail.get());
	assertEqual ('\r', charMail.get());
	assertEqual ('\n', charMail.get());
	assertEqual (0x80, charMail.get());
	assertEqual (0xFF, charMail.get());

	std::istringstream blockStr(data);
	MailInputStream blockMail(blockStr);
	std::string buffer(data.size(), '\0');
	blockMail.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
	assertEqual ("\xff" "a\x80\r\n\x80\xff\r\n", buffer.substr(0, static_cast<std::size_t>(blockMail.gcount())));
}


void MailStreamTest::testUngetAfterRead()
{
	std::istringstream istr("abc\r\ndef\r\n.\r\n");
	MailInputStream mis(istr);
	char buffer[3];
	mis.read(buffer, 3);
	mis.unget();
	assertTrue (mis.good());
	assertEqual ('c', mis.get());
	mis.read(buffer, 3);
	mis.unget();
	assertTrue (mis.good());
	assertEqual ('d', mis.get());
}


void MailStreamTest::testReadSourceException()
{
	const std::string data(dotStuffed("ab\r\n.c\r\n\r\n..\r\nd\x80\xff\re\nf") + "\r\n.\r\n");
	for (std::size_t failAt = 0; failAt < data.size(); ++failAt)
	{
		std::istringstream blockCutStr(data.substr(0, failAt));
		std::istringstream charCutStr(data.substr(0, failAt));
		const std::string cut = readBothWays(blockCutStr, charCutStr, SEED).bytes;

		for (const std::ios::iostate sourceExceptions: {std::ios::goodbit, std::ios::badbit})
		{
			for (const std::ios::iostate mailExceptions: {std::ios::goodbit, std::ios::badbit})
			{
				WindowStreamBuf blockBuf(data, failAt);
				std::istream blockStr(&blockBuf);
				blockStr.exceptions(sourceExceptions);
				WindowStreamBuf charBuf(data, failAt);
				std::istream charStr(&charBuf);
				charStr.exceptions(sourceExceptions);
				const RandomStreamReader::Result result = readBothWays(blockStr, charStr, SEED, mailExceptions);
				assertEqual ("fail bad ", result.sourceState);
				if (sourceExceptions == std::ios::goodbit)
				{
					assertEqual (cut, result.bytes);
					assertFalse (result.thrown);
					assertTrue (result.state.starts_with("eof "));
				}
				else
				{
					assertTrue (cut.starts_with(result.bytes));
					assertTrue (result.thrown == (mailExceptions == std::ios::badbit));
					assertEqual ("fail bad ", result.state);
				}
			}
		}
	}
}


std::string MailStreamTest::writeBothWays(const std::string& data, const std::vector<std::size_t>& blockLengths)
{
	std::ostringstream blockOut;
	MailOutputStream blockStr(blockOut);
	std::size_t pos = 0;
	for (const std::size_t length: blockLengths)
	{
		blockStr.write(data.data() + pos, static_cast<std::streamsize>(length));
		pos += length;
	}
	blockStr.close();
	assertEqual (data.size(), pos);

	std::ostringstream charOut;
	MailOutputStream charStr(charOut);
	for (const char c: data) charStr.put(c);
	charStr.close();

	assertEqual (charOut.str(), blockOut.str());
	assertEqual (RandomStreamReader::state(charStr), RandomStreamReader::state(blockStr));
	assertEqual (RandomStreamReader::state(charOut), RandomStreamReader::state(blockOut));
	return blockOut.str();
}


RandomStreamReader::Result MailStreamTest::readBothWays(std::istream& blockSource, std::istream& charSource, Poco::UInt32 seed, std::ios::iostate exceptions, RandomStreamReader::Unget unget)
{
	MailInputStream blockStr(blockSource);
	blockStr.exceptions(exceptions);
	const RandomStreamReader::Result blockResult = RandomStreamReader::read(blockStr, blockSource, seed, RandomStreamReader::ReadMode::BLOCKS, unget);
	MailInputStream charStr(charSource);
	charStr.exceptions(exceptions);
	const RandomStreamReader::Result charResult = RandomStreamReader::read(charStr, charSource, seed, RandomStreamReader::ReadMode::CHARACTERS, unget);
	assertEqual (charResult.bytes, blockResult.bytes);
	assertTrue (charResult.peeks == blockResult.peeks);
	assertTrue (charResult.thrown == blockResult.thrown);
	assertEqual (charResult.state, blockResult.state);
	assertEqual (charResult.sourceState, blockResult.sourceState);
	return blockResult;
}


void MailStreamTest::setUp()
{
}


void MailStreamTest::tearDown()
{
}


CppUnit::Test* MailStreamTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("MailStreamTest");

	CppUnit_addTest(pSuite, MailStreamTest, testMailInputStream);
	CppUnit_addTest(pSuite, MailStreamTest, testMailOutputStream);
	CppUnit_addTest(pSuite, MailStreamTest, testWriteBlocksAsCharacters);
	CppUnit_addTest(pSuite, MailStreamTest, testWriteSplitAtEveryPosition);
	CppUnit_addTest(pSuite, MailStreamTest, testCloseAfterBlockWrite);
	CppUnit_addTest(pSuite, MailStreamTest, testReadBlocksAsCharacters);
	CppUnit_addTest(pSuite, MailStreamTest, testReadWithoutTerminatingLine);
	CppUnit_addTest(pSuite, MailStreamTest, testReadHighBytes);
	CppUnit_addTest(pSuite, MailStreamTest, testUngetAfterRead);
	CppUnit_addTest(pSuite, MailStreamTest, testReadSourceException);

	return pSuite;
}
