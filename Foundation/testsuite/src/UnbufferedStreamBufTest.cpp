//
// UnbufferedStreamBufTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "UnbufferedStreamBufTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/UnbufferedStreamBuf.h"
#include "Poco/CountingStream.h"
#include "Poco/TeeStream.h"
#include "Poco/LineEndingConverter.h"
#include <sstream>


using Poco::LineEnding;


namespace {

	using StreamResult = UnbufferedStreamBufTest::StreamResult;
	using InputFilter = UnbufferedStreamBufTest::InputFilter;
	using FilterUse = UnbufferedStreamBufTest::FilterUse;

	constexpr char UNGET_DATA[] = "ab\r\ncdef";
	constexpr std::streamsize UNGET_LENGTH = sizeof(UNGET_DATA) - 1;
	constexpr std::streamsize UNGET_READ_LENGTH = 3;


	class PerCharacterStreamBuf: public Poco::UnbufferedStreamBuf
		/// Reads from a stream with get(); overrides only readFromDevice().
	{
	public:
		PerCharacterStreamBuf() = delete;

		explicit PerCharacterStreamBuf(std::istream& istr);
			/// Creates the stream buffer over istr.

		~PerCharacterStreamBuf() override = default;

	private:
		int readFromDevice() override;

		std::istream& _istr;
	};


	PerCharacterStreamBuf::PerCharacterStreamBuf(std::istream& istr):
		_istr(istr)
	{
	}


	int PerCharacterStreamBuf::readFromDevice()
	{
		return _istr.get();
	}


	[[nodiscard]] StreamResult readThroughPerCharacterBuffer(std::istream& source, const FilterUse& read)
	{
		PerCharacterStreamBuf buffer(source);
		std::istream filter(&buffer);
		read(filter);
		StreamResult result;
		result.states = {filter.rdstate(), source.rdstate()};
		return result;
	}


	[[nodiscard]] StreamResult readThroughCounting(std::istream& source, const FilterUse& read)
	{
		Poco::CountingInputStream filter(source);
		read(filter);
		StreamResult result;
		result.counters = {filter.chars(), filter.lines(), filter.pos()};
		result.states = {filter.rdstate(), source.rdstate()};
		return result;
	}


	[[nodiscard]] StreamResult readThroughTee(std::istream& source, const FilterUse& read)
	{
		std::ostringstream sink;
		Poco::TeeInputStream filter(source);
		filter.addStream(sink);
		read(filter);
		StreamResult result;
		result.outputs = {sink.str()};
		result.states = {filter.rdstate(), source.rdstate(), sink.rdstate()};
		return result;
	}


	[[nodiscard]] InputFilter readThroughLineEndingConverter(const std::string& newLine)
	{
		return [newLine](std::istream& source, const FilterUse& read)
		{
			Poco::InputLineEndingConverter filter(source, newLine);
			read(filter);
			StreamResult result;
			result.states = {filter.rdstate(), source.rdstate()};
			return result;
		};
	}

} // namespace


UnbufferedStreamBufTest::UnbufferedStreamBufTest(const std::string& name): CppUnit::TestCase(name)
{
}


UnbufferedStreamBufTest::~UnbufferedStreamBufTest() = default;


void UnbufferedStreamBufTest::testUngetPerCharacter()
{
	checkUnget(readThroughPerCharacterBuffer, [](const StreamResult&)
	{
	});
}


void UnbufferedStreamBufTest::testUngetCountingInputStream()
{
	checkUnget(readThroughCounting, [this](const StreamResult& result)
	{
		// The character read again is not counted again.
		assertTrue (result.counters == std::vector<std::streamsize>({UNGET_READ_LENGTH, 1, UNGET_READ_LENGTH}));
	});
}


void UnbufferedStreamBufTest::testUngetTeeInputStream()
{
	checkUnget(readThroughTee, [this](const StreamResult& result)
	{
		// The character read again is not teed again.
		assertEqual (std::string(UNGET_DATA, static_cast<std::size_t>(UNGET_READ_LENGTH)), result.outputs[0]);
	});
}


void UnbufferedStreamBufTest::testUngetInputLineEndingConverter()
{
	// The CRLF of the data becomes the new line, so that unget() gives back a character of it.
	checkUnget(readThroughLineEndingConverter(LineEnding::NEWLINE_CRLF), [](const StreamResult&)
	{
	});
}


void UnbufferedStreamBufTest::checkUnget(const InputFilter& filter, const std::function<void(const StreamResult&)>& checkAfterUnget)
{
	const auto run = [&filter](const FilterUse& use)
	{
		std::istringstream source(UNGET_DATA);
		return filter(source, use);
	};

	run([this](std::istream& istr)
	{
		const int c = istr.get();
		assertTrue (istr.unget().good());
		assertEqual (c, istr.get());
	});
	checkAfterUnget(run([this](std::istream& istr)
	{
		char buffer[UNGET_READ_LENGTH];
		assertTrue (istr.read(buffer, UNGET_READ_LENGTH).good());
		assertTrue (istr.unget().good());
		assertEqual (buffer[UNGET_READ_LENGTH - 1], istr.get());
	}));
	run([this](std::istream& istr)
	{
		assertTrue (istr.unget().bad());
		istr.clear();
		assertEqual (UNGET_DATA[0], istr.get());
	});
	run([this](std::istream& istr)
	{
		assertEqual (UNGET_DATA[0], istr.peek());
		assertTrue (istr.unget().bad());
	});
	run([this](std::istream& istr)
	{
		assertTrue (istr.putback('x').good());
		assertEqual ('x', istr.get());
	});
	run([this](std::istream& istr)
	{
		char buffer[UNGET_READ_LENGTH];
		istr.putback('x');
		assertTrue (istr.read(buffer, UNGET_READ_LENGTH).good());
		assertEqual ('x', buffer[0]);
		assertTrue (istr.unget().good());
		assertEqual (buffer[UNGET_READ_LENGTH - 1], istr.get());
	});
	run([this](std::istream& istr)
	{
		char buffer[UNGET_LENGTH + 1];
		istr.read(buffer, UNGET_LENGTH + 1);
		assertEqual (UNGET_LENGTH, istr.gcount());
		istr.clear();
		assertTrue (istr.unget().good());
		assertEqual (UNGET_DATA[UNGET_LENGTH - 1], istr.get());
	});
}


void UnbufferedStreamBufTest::setUp()
{
}


void UnbufferedStreamBufTest::tearDown()
{
}


CppUnit::Test* UnbufferedStreamBufTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("UnbufferedStreamBufTest");

	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testUngetPerCharacter);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testUngetCountingInputStream);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testUngetTeeInputStream);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testUngetInputLineEndingConverter);

	return pSuite;
}
