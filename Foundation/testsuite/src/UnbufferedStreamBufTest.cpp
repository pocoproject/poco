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
#include "Poco/NullStream.h"
#include "Poco/LineEndingConverter.h"
#include "Poco/LogStream.h"
#include "Poco/Logger.h"
#include "Poco/AutoPtr.h"
#include "Poco/Exception.h"
#include "Poco/Random.h"
#include "TestChannel.h"
#include <algorithm>
#include <iomanip>
#include <iterator>
#include <memory>
#include <optional>
#include <sstream>
#include <streambuf>
#include <string_view>


using Poco::LineEnding;


namespace {

	using StreamResult = UnbufferedStreamBufTest::StreamResult;
	using ReadOperation = UnbufferedStreamBufTest::ReadOperation;
	using Hook = UnbufferedStreamBufTest::Hook;
	using WriteOperation = UnbufferedStreamBufTest::WriteOperation;
	using InputFilter = UnbufferedStreamBufTest::InputFilter;
	using OutputFilter = UnbufferedStreamBufTest::OutputFilter;
	using FilterUse = UnbufferedStreamBufTest::FilterUse;

	constexpr Poco::UInt32 SEED = 42;
	constexpr Poco::UInt32 WINDOW_SEED = 7;

	constexpr std::size_t DATA_LENGTHS[] = {0, 1, 2, 3, 8, 64, 257, 1000, 3000};
	constexpr int WRITE_ROUNDS = 3;
	constexpr int MAX_BLOCK_SIZE_BITS = 9;
	constexpr std::streamsize MAX_BLOCK_SIZE = std::streamsize{1} << MAX_BLOCK_SIZE_BITS;
	constexpr Poco::UInt32 ALL_PERCENT = 100;
	constexpr Poco::UInt32 HOOK_PERCENT = 20;
	constexpr std::streamsize MAX_HOOK_VALUE = 20;
	constexpr Poco::UInt32 MAX_WINDOW = 7;
	constexpr std::size_t NEVER = std::string::npos;
	constexpr Poco::UInt32 READ_OPERATIONS = 8; /// peek(), get(), and read() for the other six
	constexpr char SENTINEL = '#'; /// a character that makeData() does not produce

	constexpr char UNGET_DATA[] = "ab\r\ncdef";
	constexpr std::streamsize UNGET_LENGTH = sizeof(UNGET_DATA) - 1;
	constexpr std::streamsize UNGET_READ_LENGTH = 3;

	constexpr std::size_t WRITE_FAILS_AFTER = 4;

	constexpr std::size_t EXCEPTION_DATA_LENGTH = 200;
	constexpr std::size_t FAIL_POSITIONS[] = {0, 1, 5, 13, 100, NEVER};
	constexpr std::size_t READ_AHEAD_DATA_LENGTH = 3000;

	constexpr std::streamsize START_POSITIONS[] = {-4, -3, -2, -1, 0, 1};
	constexpr std::string_view LINE_BLOCKS[] = {"\n", "a\n", "ab", "abc", "abcd", "ab\ncd", "abc\nd"};

	constexpr char TIED_DATA[] = "abcdef";
	constexpr std::streamsize TIED_READ_LENGTH = 4;

	constexpr char LOGGER_NAME[] = "UnbufferedStreamBufTest";


	enum class SourceKind
	{
		STRING_BUFFER,        /// std::stringbuf: all data in the get area
		FAILED_STREAM,        /// std::stringbuf behind a stream with failbit set
		WINDOWS,              /// a few characters per underflow()
		NO_GET_AREA,          /// characters only through underflow() and uflow()
		SHOWMANYC_POSITIVE,   /// windows; showmanyc() counts the rest while the get area is empty
		SHOWMANYC_UNKNOWN,    /// windows; showmanyc() returns -1
		SHOWMANYC_THROWS,     /// windows; showmanyc() throws
		SHOWMANYC_PLUS_ONE,   /// windows; showmanyc() counts the rest plus one while the get area is empty
		SHOWMANYC_OVERSTATED, /// windows; underflow() throws at the end, showmanyc() counts the data beyond it
		FAILING               /// windows; underflow() and showmanyc() throw at the end
	};


	struct SourceKindName
		/// A source kind and its name in failure messages.
	{
		SourceKind kind;
		const char* name;
	};


	constexpr SourceKindName SOURCE_KINDS[] = {
		{SourceKind::STRING_BUFFER, "string buffer"},
		{SourceKind::FAILED_STREAM, "failed stream"},
		{SourceKind::WINDOWS, "windows"},
		{SourceKind::NO_GET_AREA, "no get area"},
		{SourceKind::SHOWMANYC_POSITIVE, "showmanyc() positive"},
		{SourceKind::SHOWMANYC_UNKNOWN, "showmanyc() -1"},
		{SourceKind::SHOWMANYC_THROWS, "showmanyc() throws"},
		{SourceKind::SHOWMANYC_PLUS_ONE, "showmanyc() plus one"},
		{SourceKind::FAILING, "failing"}
	};


	constexpr SourceKindName EXCEPTION_SOURCE_KINDS[] = {
		{SourceKind::WINDOWS, "windows"},
		{SourceKind::FAILING, "failing"}
	};


	struct ExceptionCase
		/// The exceptions() masks of the source and the filter stream.
	{
		std::ios::iostate sourceExceptions;
		std::ios::iostate filterExceptions;
	};


	constexpr ExceptionCase EXCEPTION_CASES[] = {
		{std::ios::goodbit, std::ios::goodbit},
		{std::ios::badbit, std::ios::badbit},
		{std::ios::badbit, std::ios::goodbit},
		{std::ios::failbit, std::ios::goodbit},
		{std::ios::eofbit, std::ios::goodbit}
	};


	struct NewLineSetting
		/// A new line setting of a line ending converter and its name.
	{
		std::string name;
		std::string characters;
	};


	struct WriteBlock
		/// One write() of the block path; the per-character path puts the
		/// same characters. The hook is called after the block with hookValue.
	{
		std::size_t size = 0;
		std::optional<std::streamsize> hookValue;
	};


	class SourceStreamBuf: public std::streambuf
		/// An input stream buffer over a string that hands out the data
		/// as its kind says, and throws a Poco::IOException from underflow()
		/// once a given number of characters has been handed out.
	{
	public:
		SourceStreamBuf() = delete;

		SourceStreamBuf(SourceKind kind, const std::string& data, std::size_t failAt);
			/// Creates the stream buffer; failAt is NEVER for a source
			/// that reports the end of the data.

		~SourceStreamBuf() override = default;

		[[nodiscard]] std::size_t givenOut() const;
			/// Returns the number of characters handed out to the get area,
			/// or through uflow() without a get area.

		[[nodiscard]] int underflowCalls() const;
			/// Returns the number of underflow() calls that had to get
			/// new characters.

	protected:
		int_type underflow() override;
		int_type uflow() override;
		std::streamsize showmanyc() override;

	private:
		SourceKind _kind;
		std::string _data;
		std::size_t _failAt;
		std::size_t _next = 0;
		int _underflowCalls = 0;
		Poco::Random _windowSizes;
	};


	SourceStreamBuf::SourceStreamBuf(SourceKind kind, const std::string& data, std::size_t failAt):
		_kind(kind),
		_data(data),
		_failAt((kind == SourceKind::FAILING || kind == SourceKind::SHOWMANYC_OVERSTATED) ? std::min(failAt, data.size()) : failAt)
	{
		_windowSizes.seed(WINDOW_SEED);
	}


	std::size_t SourceStreamBuf::givenOut() const
	{
		return _next;
	}


	int SourceStreamBuf::underflowCalls() const
	{
		return _underflowCalls;
	}


	SourceStreamBuf::int_type SourceStreamBuf::underflow()
	{
		if (gptr() != egptr()) return traits_type::to_int_type(*gptr());

		++_underflowCalls;
		if (_next >= _failAt) throw Poco::IOException("source failure");
		if (_next == _data.size()) return traits_type::eof();
		if (_kind == SourceKind::NO_GET_AREA) return traits_type::to_int_type(_data[_next]);

		const std::size_t windowSize = std::size_t{1} + _windowSizes.next(MAX_WINDOW);
		const std::size_t window = std::min({windowSize, _data.size() - _next, _failAt - _next});
		char* pWindow = _data.data() + _next;
		setg(pWindow, pWindow, pWindow + window);
		_next += window;
		return traits_type::to_int_type(*pWindow);
	}


	SourceStreamBuf::int_type SourceStreamBuf::uflow()
	{
		if (_kind != SourceKind::NO_GET_AREA) return std::streambuf::uflow();

		const int_type c = underflow();
		if (!traits_type::eq_int_type(c, traits_type::eof())) ++_next;
		return c;
	}


	std::streamsize SourceStreamBuf::showmanyc()
	{
		switch (_kind)
		{
		case SourceKind::SHOWMANYC_POSITIVE:
			return static_cast<std::streamsize>(std::min(_data.size(), _failAt) - _next);
		case SourceKind::SHOWMANYC_UNKNOWN:
			// By the standard, -1 promises that underflow() fails. This source breaks the
			// promise; the filters must not rely on it and leave the rest to get().
			return -1;
		case SourceKind::SHOWMANYC_THROWS:
			throw Poco::IOException("showmanyc() failure");
		case SourceKind::SHOWMANYC_PLUS_ONE:
			return static_cast<std::streamsize>(_data.size() - _next) + 1;
		case SourceKind::SHOWMANYC_OVERSTATED:
			return static_cast<std::streamsize>(_data.size() - _next);
		case SourceKind::FAILING:
			if (_next >= _failAt) throw Poco::IOException("source failure");
			return 0;
		default:
			return 0;
		}
	}


	class Source
		/// A source stream of the given kind over the given data.
	{
	public:
		Source() = delete;

		Source(SourceKind kind, const std::string& data, std::size_t failAt = NEVER);
			/// Creates the source stream.

		~Source() = default;

		Source(const Source&) = delete;
		Source& operator = (const Source&) = delete;

		[[nodiscard]] std::istream& stream();
			/// Returns the source stream.

	private:
		std::unique_ptr<std::streambuf> _pBuffer;
		std::istream _stream;
	};


	Source::Source(SourceKind kind, const std::string& data, std::size_t failAt):
		_pBuffer(kind == SourceKind::STRING_BUFFER || kind == SourceKind::FAILED_STREAM
			? std::unique_ptr<std::streambuf>(std::make_unique<std::stringbuf>(data, std::ios::in))
			: std::unique_ptr<std::streambuf>(std::make_unique<SourceStreamBuf>(kind, data, failAt))),
		_stream(_pBuffer.get())
	{
		if (kind == SourceKind::FAILED_STREAM) _stream.setstate(std::ios::failbit);
	}


	std::istream& Source::stream()
	{
		return _stream;
	}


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


	class FailingStreamBuf: public Poco::UnbufferedStreamBuf
		/// An output stream buffer that overrides only writeToDevice(),
		/// whose device fails after accepting a number of characters.
	{
	public:
		FailingStreamBuf() = delete;

		explicit FailingStreamBuf(std::size_t failAfter);
			/// Creates the stream buffer; the device accepts failAfter characters.

		~FailingStreamBuf() override = default;

		[[nodiscard]] const std::string& data() const;
			/// Returns the characters the device accepted.

		[[nodiscard]] int calls() const;
			/// Returns the number of writeToDevice() calls.

	private:
		int writeToDevice(char c) override;

		std::size_t _failAfter;
		std::string _data;
		int _calls = 0;
	};


	FailingStreamBuf::FailingStreamBuf(std::size_t failAfter):
		_failAfter(failAfter)
	{
	}


	const std::string& FailingStreamBuf::data() const
	{
		return _data;
	}


	int FailingStreamBuf::calls() const
	{
		return _calls;
	}


	int FailingStreamBuf::writeToDevice(char c)
	{
		++_calls;
		if (_data.size() == _failAfter) return char_traits::eof();
		_data += c;
		return charToInt(c);
	}


	class SyncCountingStreamBuf: public std::streambuf
		/// An output stream buffer that counts the calls of sync().
	{
	public:
		SyncCountingStreamBuf() = default;

		~SyncCountingStreamBuf() override = default;

		[[nodiscard]] int syncCalls() const;
			/// Returns the number of sync() calls.

	protected:
		int sync() override;

	private:
		int _syncCalls = 0;
	};


	int SyncCountingStreamBuf::syncCalls() const
	{
		return _syncCalls;
	}


	int SyncCountingStreamBuf::sync()
	{
		++_syncCalls;
		return 0;
	}


	[[nodiscard]] std::string makeData(Poco::Random& rng, std::size_t length)
		/// Returns random data with many CR, LF, dots, 0x80, 0xFF and 0x00.
	{
		static constexpr char SPECIAL[] = {'\r', '\n', '.', '\x80', '\xff', '\0'};
		static constexpr char LETTERS[] = {'a', 'b', 'x', 'Y', 'Z'};
		std::string data;
		for (std::size_t i = 0; i < length; ++i)
		{
			data += rng.nextBool()
				? SPECIAL[rng.next(static_cast<Poco::UInt32>(std::size(SPECIAL)))]
				: LETTERS[rng.next(static_cast<Poco::UInt32>(std::size(LETTERS)))];
		}
		return data;
	}


	[[nodiscard]] std::streamsize randomBlockSize(Poco::Random& rng)
		/// Returns a block size from 0 to MAX_BLOCK_SIZE; small sizes are frequent.
	{
		const Poco::UInt32 bits = rng.next(static_cast<Poco::UInt32>(MAX_BLOCK_SIZE_BITS) + 1);
		return static_cast<std::streamsize>(rng.next((Poco::UInt32{1} << bits) + 1));
	}


	[[nodiscard]] std::vector<WriteBlock> makeWritePlan(Poco::Random& rng, std::size_t length)
		/// Splits length characters into random blocks, some followed by a hook call.
	{
		std::vector<WriteBlock> plan;
		std::size_t total = 0;
		while (total < length)
		{
			WriteBlock block;
			block.size = std::min(static_cast<std::size_t>(randomBlockSize(rng)), length - total);
			if (rng.next(ALL_PERCENT) < HOOK_PERCENT)
			{
				block.hookValue = static_cast<std::streamsize>(rng.next(static_cast<Poco::UInt32>(2 * MAX_HOOK_VALUE + 1))) - MAX_HOOK_VALUE;
			}
			total += block.size;
			plan.push_back(block);
		}
		return plan;
	}


	[[nodiscard]] std::vector<NewLineSetting> newLineSettings()
	{
		return {
			{"CR", LineEnding::NEWLINE_CR},
			{"CRLF", LineEnding::NEWLINE_CRLF},
			{"LF", LineEnding::NEWLINE_LF},
			{"empty", ""},
			{"<br>CRLF", "<br>\r\n"},
			{"high bytes", "\x80\xff"}
		};
	}


	void noHook(std::streamsize)
	{
	}


	void writePerCharacter(std::ostream& ostr, const std::string& data, const std::vector<WriteBlock>& plan, const Hook& hook)
	{
		std::size_t pos = 0;
		for (const auto& block: plan)
		{
			for (std::size_t i = 0; i < block.size; ++i) ostr.put(data[pos++]);
			if (block.hookValue.has_value()) hook(*block.hookValue);
		}
	}


	void writeInBlocks(std::ostream& ostr, const std::string& data, const std::vector<WriteBlock>& plan, const Hook& hook)
	{
		std::size_t pos = 0;
		for (const auto& block: plan)
		{
			ostr.write(data.data() + pos, static_cast<std::streamsize>(block.size));
			pos += block.size;
			if (block.hookValue.has_value()) hook(*block.hookValue);
		}
	}


	void readPerCharacter(std::istream& istr, std::string& bytes)
	{
		char c = 0;
		while (istr.get(c)) bytes += c;
	}


	void readInBlocks(std::istream& istr, Poco::Random& rng, std::string& bytes)
		/// Reads with read() in random block sizes, mixed with peek() and
		/// get() at random points.
	{
		// read() reports none of the characters it stored before an exception from the
		// stream buffer; they come before the first SENTINEL in the buffer.
		const auto appendStored = [&bytes](const char* buffer, std::streamsize length)
		{
			bytes.append(buffer, std::find(buffer, buffer + length, SENTINEL));
		};
		char buffer[MAX_BLOCK_SIZE];
		while (istr.good())
		{
			switch (rng.next(READ_OPERATIONS))
			{
			case 0:
				istr.peek();
				break;
			case 1:
				if (char c = 0; istr.get(c)) bytes += c;
				break;
			default:
			{
				const std::streamsize length = randomBlockSize(rng);
				std::fill_n(buffer, length, SENTINEL);
				try
				{
					istr.read(buffer, length);
				}
				catch (...)
				{
					appendStored(buffer, length);
					throw;
				}
				if (istr.bad()) appendStored(buffer, length);
				else bytes.append(buffer, static_cast<std::size_t>(istr.gcount()));
				break;
			}
			}
		}
		// Sets failbit where peek() stopped at the end of the input, as the
		// last get() of the per-character loop does.
		istr.get();
	}


	[[nodiscard]] StreamResult runRead(const InputFilter& filter, std::istream& source, const ReadOperation& read)
		/// Runs read on a filter stream over source; the result holds the
		/// bytes read and whether read threw.
	{
		std::string bytes;
		bool threw = false;
		StreamResult result = filter(source, [&read, &bytes, &threw](std::istream& istr)
		{
			try
			{
				read(istr, bytes);
			}
			catch (const Poco::IOException&)
			{
				threw = true;
			}
		});
		result.bytes = bytes;
		result.threw = threw;
		return result;
	}


	[[nodiscard]] std::ios::iostate withImpliedFailbit(std::ios::iostate state)
		/// Returns the state as good(), eof(), fail() and bad() report it: fail() is
		/// also true with badbit alone. After an exception from the stream buffer,
		/// get() sets failbit besides badbit in libstdc++, but not in libc++.
	{
		return ((state & std::ios::badbit) != 0) ? (state | std::ios::failbit) : state;
	}


	[[nodiscard]] std::string describe(const StreamResult& result)
	{
		std::string text = "bytes " + std::to_string(result.bytes.size());
		for (const auto& output: result.outputs) text += ", output " + std::to_string(output.size());
		for (const auto counter: result.counters) text += ", counter " + std::to_string(counter);
		for (const auto state: result.states) text += ", state " + std::to_string(static_cast<int>(state));
		if (result.threw) text += ", threw";
		return text;
	}


	[[nodiscard]] std::string exceptionContext(const std::string& name, std::size_t failAt, std::ios::iostate sourceExceptions, std::ios::iostate filterExceptions)
	{
		return name + ", fail at " + (failAt == NEVER ? std::string("never") : std::to_string(failAt))
			+ ", source exceptions " + std::to_string(static_cast<int>(sourceExceptions))
			+ ", filter exceptions " + std::to_string(static_cast<int>(filterExceptions));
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


	[[nodiscard]] StreamResult writeThroughCounting(const WriteOperation& write)
	{
		std::ostringstream sink;
		Poco::CountingOutputStream filter(sink);
		StreamResult result;
		write(filter, [&filter, &result](std::streamsize value)
		{
			// Recorded before each change, so that setCurrentLineNumber() cannot hide a difference in lines().
			result.counters.insert(result.counters.end(), {filter.chars(), filter.lines(), filter.pos()});
			if (value % 2 == 0) filter.addPos(value);
			else filter.setCurrentLineNumber(value);
		});
		result.outputs = {sink.str()};
		result.counters.insert(result.counters.end(), {filter.chars(), filter.lines(), filter.pos()});
		result.states = {filter.rdstate(), sink.rdstate()};
		return result;
	}


	[[nodiscard]] StreamResult writeThroughTee(const WriteOperation& write)
	{
		std::ostringstream sink1;
		std::ostringstream sink2;
		Poco::TeeOutputStream filter(sink1);
		filter.addStream(sink2);
		write(filter, noHook);
		StreamResult result;
		result.outputs = {sink1.str(), sink2.str()};
		result.states = {filter.rdstate(), sink1.rdstate(), sink2.rdstate()};
		return result;
	}


	[[nodiscard]] StreamResult writeThroughNull(const WriteOperation& write)
	{
		Poco::NullOutputStream filter;
		write(filter, noHook);
		StreamResult result;
		result.states = {filter.rdstate()};
		return result;
	}


	[[nodiscard]] OutputFilter writeThroughLineEndingConverter(const std::string& newLine)
	{
		return [newLine](const WriteOperation& write)
		{
			std::ostringstream sink;
			Poco::OutputLineEndingConverter filter(sink, newLine);
			write(filter, noHook);
			StreamResult result;
			result.outputs = {sink.str()};
			result.states = {filter.rdstate(), sink.rdstate()};
			return result;
		};
	}


	[[nodiscard]] StreamResult writeThroughLogStream(const WriteOperation& write)
		/// The output is the text of the logged messages, each followed by an LF.
	{
		Poco::AutoPtr<TestChannel> pChannel = new TestChannel;
		StreamResult result;
		{
			Poco::Logger& logger = Poco::Logger::get(LOGGER_NAME);
			logger.setChannel(pChannel);
			logger.setLevel(Poco::Message::PRIO_TRACE);
			Poco::LogStream filter(logger);
			write(filter, noHook);
			// Logs the message that has no line break yet.
			filter.put('\n');
			result.states = {filter.rdstate()};
		}
		// Destroyed because LoggerTest checks the number of loggers.
		Poco::Logger::destroy(LOGGER_NAME);
		std::string messages;
		for (const auto& message: pChannel->list()) messages += message.getText() + '\n';
		result.outputs = {messages};
		return result;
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


void UnbufferedStreamBufTest::testWriteFailureStopsAtSameCharacter()
{
	const std::string data = "abcdefghij";

	FailingStreamBuf perCharacterBuffer(WRITE_FAILS_AFTER);
	std::ostream perCharacter(&perCharacterBuffer);
	for (const char c: data) perCharacter.put(c);

	FailingStreamBuf blockBuffer(WRITE_FAILS_AFTER);
	std::ostream block(&blockBuffer);
	block.write(data.data(), static_cast<std::streamsize>(data.size()));

	assertTrue (perCharacter.bad());
	assertTrue (block.bad());
	assertEqual (data.substr(0, WRITE_FAILS_AFTER), perCharacterBuffer.data());
	assertEqual (perCharacterBuffer.data(), blockBuffer.data());
	assertEqual (perCharacterBuffer.calls(), blockBuffer.calls());
}


void UnbufferedStreamBufTest::testCountingOutputStreamWrite()
{
	checkWrite(writeThroughCounting, "CountingOutputStream");
}


void UnbufferedStreamBufTest::testCountingOutputStreamFormatted()
{
	const auto format = [](std::ostream& ostr)
	{
		ostr << std::setfill('.') << std::setw(12) << "line\none" << '\n'
			<< std::left << std::setw(9) << 12345 << std::setw(7) << -7.5
			<< std::right << std::setw(20) << std::string("text\r\nmore")
			<< std::setfill('\n') << std::setw(5) << 'c' << std::hex << std::showbase << 255;
	};
	std::ostringstream text;
	format(text);

	const StreamResult perCharacter = writeThroughCounting([&text](std::ostream& ostr, const Hook&)
	{
		for (const char c: text.str()) ostr.put(c);
	});
	const StreamResult formatted = writeThroughCounting([&format](std::ostream& ostr, const Hook&)
	{
		format(ostr);
	});
	assertEqual (text.str(), perCharacter.outputs[0]);
	assertSameResult(perCharacter, formatted, "CountingOutputStream formatted");
}


void UnbufferedStreamBufTest::testTeeOutputStreamWrite()
{
	checkWrite(writeThroughTee, "TeeOutputStream");
}


void UnbufferedStreamBufTest::testNullOutputStreamWrite()
{
	checkWrite(writeThroughNull, "NullOutputStream");
}


void UnbufferedStreamBufTest::testOutputLineEndingConverterWrite()
{
	for (const auto& [name, newLine]: newLineSettings())
	{
		checkWrite(writeThroughLineEndingConverter(newLine), "OutputLineEndingConverter " + name);
	}
}


void UnbufferedStreamBufTest::testLogStreamWrite()
{
	checkWrite(writeThroughLogStream, "LogStream");
}


void UnbufferedStreamBufTest::testCountingInputStreamRead()
{
	checkRead(readThroughCounting, "CountingInputStream");
}


void UnbufferedStreamBufTest::testTeeInputStreamRead()
{
	checkRead(readThroughTee, "TeeInputStream");
}


void UnbufferedStreamBufTest::testInputLineEndingConverterRead()
{
	for (const auto& [name, newLine]: newLineSettings())
	{
		checkRead(readThroughLineEndingConverter(newLine), "InputLineEndingConverter " + name);
	}
}


void UnbufferedStreamBufTest::testInputLineEndingConverterHighByteNewLine()
{
	const std::string newLine = "\x80\xff";
	std::istringstream source("a\r\nb\nc");
	Poco::InputLineEndingConverter converter(source, newLine);
	std::string text;
	int c = converter.get();
	while (c != std::char_traits<char>::eof())
	{
		assertTrue (c >= 0);
		text += static_cast<char>(c);
		c = converter.get();
	}
	assertEqual ("a" + newLine + "b" + newLine + "c", text);
}


void UnbufferedStreamBufTest::testReadTakesNoMoreFromSource()
{
	checkReadAhead(readThroughPerCharacterBuffer, "per character");
	checkReadAhead(readThroughCounting, "CountingInputStream");
	checkReadAhead(readThroughTee, "TeeInputStream");
	for (const auto& [name, newLine]: newLineSettings())
	{
		checkReadAhead(readThroughLineEndingConverter(newLine), "InputLineEndingConverter " + name);
	}
}


void UnbufferedStreamBufTest::testCountingInputStreamSourceException()
{
	checkSourceException(readThroughCounting, "CountingInputStream", [this](const StreamResult& result, const std::string& passed)
	{
		assertEqual (passed.size(), result.counters[0]);
	});
}


void UnbufferedStreamBufTest::testTeeInputStreamSourceException()
{
	checkSourceException(readThroughTee, "TeeInputStream", [this](const StreamResult& result, const std::string& passed)
	{
		assertEqual (passed, result.outputs[0]);
	});
}


void UnbufferedStreamBufTest::testInputLineEndingConverterSourceException()
{
	for (const auto& [name, newLine]: newLineSettings())
	{
		checkSourceException(readThroughLineEndingConverter(newLine), "InputLineEndingConverter " + name, [](const StreamResult&, const std::string&)
		{
		});
	}
}


void UnbufferedStreamBufTest::testCountingInputStreamOverstatedSource()
{
	checkOverstatedSource(readThroughCounting, "CountingInputStream", [this](const StreamResult& perCharacter, const StreamResult& block)
	{
		// sgetn() reports none of the characters it took from the source before the exception.
		assertTrue (perCharacter.bytes.starts_with(block.bytes));
		assertTrue (block.counters[0] <= perCharacter.counters[0]);
	});
}


void UnbufferedStreamBufTest::testTeeInputStreamOverstatedSource()
{
	checkOverstatedSource(readThroughTee, "TeeInputStream", [this](const StreamResult& perCharacter, const StreamResult& block)
	{
		// sgetn() reports none of the characters it took from the source before the exception.
		assertTrue (perCharacter.bytes.starts_with(block.bytes));
		assertTrue (perCharacter.outputs[0].starts_with(block.outputs[0]));
	});
}


void UnbufferedStreamBufTest::testInputLineEndingConverterOverstatedSource()
{
	for (const auto& [name, newLine]: newLineSettings())
	{
		checkOverstatedSource(readThroughLineEndingConverter(newLine), "InputLineEndingConverter " + name, [this](const StreamResult& perCharacter, const StreamResult& block)
		{
			assertEqual (perCharacter.bytes, block.bytes);
		});
	}
}


void UnbufferedStreamBufTest::testPerCharacterRead()
{
	checkRead(readThroughPerCharacterBuffer, "per character");
}


void UnbufferedStreamBufTest::testCountingNegativePosition()
{
	const auto counters = [](const Poco::CountingOutputStream& ostr)
	{
		return std::vector<std::streamsize>{ostr.chars(), ostr.lines(), ostr.pos()};
	};
	for (const auto position: START_POSITIONS)
	{
		for (const auto block: LINE_BLOCKS)
		{
			const std::string context = "position " + std::to_string(position) + ", block of " + std::to_string(block.size());
			Poco::CountingOutputStream perCharacter;
			Poco::CountingOutputStream blocks;
			perCharacter.addPos(position);
			blocks.addPos(position);
			for (const char c: block) perCharacter.put(c);
			blocks.write(block.data(), static_cast<std::streamsize>(block.size()));
			if (counters(perCharacter) != counters(blocks)) failmsg(context);
			perCharacter.put('z');
			blocks.put('z');
			if (counters(perCharacter) != counters(blocks)) failmsg(context + ", then one character");
		}
	}
}


void UnbufferedStreamBufTest::testReadFlushesTiedStream()
{
	const auto check = [this](const InputFilter& filter, const std::string& name)
	{
		SyncCountingStreamBuf tiedBuffer;
		std::ostream tied(&tiedBuffer);
		std::istringstream source(TIED_DATA);
		source.tie(&tied);
		filter(source, [this](std::istream& istr)
		{
			char buffer[TIED_READ_LENGTH];
			assertEqual (TIED_READ_LENGTH, istr.read(buffer, TIED_READ_LENGTH).gcount());
		});
		if (tiedBuffer.syncCalls() == 0) failmsg(name + ": read() did not flush the stream tied to the source");
	};
	check(readThroughCounting, "CountingInputStream");
	check(readThroughTee, "TeeInputStream");
	check(readThroughLineEndingConverter(LineEnding::NEWLINE_LF), "InputLineEndingConverter");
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


void UnbufferedStreamBufTest::checkWrite(const OutputFilter& filter, const std::string& name)
{
	Poco::Random rng;
	rng.seed(SEED);
	for (int round = 0; round < WRITE_ROUNDS; ++round)
	{
		for (const auto length: DATA_LENGTHS)
		{
			const std::string data = makeData(rng, length);
			const std::vector<WriteBlock> plan = makeWritePlan(rng, length);
			const StreamResult perCharacter = filter([&data, &plan](std::ostream& ostr, const Hook& hook)
			{
				writePerCharacter(ostr, data, plan, hook);
			});
			const StreamResult block = filter([&data, &plan](std::ostream& ostr, const Hook& hook)
			{
				writeInBlocks(ostr, data, plan, hook);
			});
			assertSameResult(perCharacter, block, name + ", length " + std::to_string(length));
		}
	}
}


void UnbufferedStreamBufTest::checkRead(const InputFilter& filter, const std::string& name)
{
	Poco::Random rng;
	rng.seed(SEED);
	for (const auto& [kind, kindName]: SOURCE_KINDS)
	{
		for (const auto length: DATA_LENGTHS)
		{
			const std::string data = makeData(rng, length);
			Source perCharacterSource(kind, data);
			const StreamResult perCharacter = runRead(filter, perCharacterSource.stream(), readPerCharacter);
			Source blockSource(kind, data);
			const StreamResult block = runRead(filter, blockSource.stream(), [&rng](std::istream& istr, std::string& bytes)
			{
				readInBlocks(istr, rng, bytes);
			});
			assertSameResult(perCharacter, block, name + ", " + kindName + ", length " + std::to_string(length));
			if (kind != SourceKind::FAILED_STREAM && kind != SourceKind::FAILING)
			{
				// Also where showmanyc() throws, the source ends at the end of the data, not bad.
				assertTrue (block.states[1] == (std::ios::eofbit | std::ios::failbit));
			}
		}
	}
}


void UnbufferedStreamBufTest::checkReadAhead(const InputFilter& filter, const std::string& name)
{
	Poco::Random rng;
	rng.seed(SEED);
	const std::string data = makeData(rng, READ_AHEAD_DATA_LENGTH);

	// What the source has handed out after k characters through get(), at index k.
	std::vector<std::size_t> givenOut{0};
	std::vector<int> underflowCalls{0};
	SourceStreamBuf perCharacterBuffer(SourceKind::WINDOWS, data, NEVER);
	std::istream perCharacterSource(&perCharacterBuffer);
	const StreamResult perCharacter = runRead(filter, perCharacterSource, [&](std::istream& istr, std::string& bytes)
	{
		char c = 0;
		while (istr.get(c))
		{
			bytes += c;
			givenOut.push_back(perCharacterBuffer.givenOut());
			underflowCalls.push_back(perCharacterBuffer.underflowCalls());
		}
	});

	SourceStreamBuf blockBuffer(SourceKind::WINDOWS, data, NEVER);
	std::istream blockSource(&blockBuffer);
	const StreamResult block = runRead(filter, blockSource, [&](std::istream& istr, std::string& bytes)
	{
		char buffer[MAX_BLOCK_SIZE];
		while (istr.good())
		{
			istr.read(buffer, randomBlockSize(rng));
			bytes.append(buffer, static_cast<std::size_t>(istr.gcount()));
			assertTrue (bytes.size() < givenOut.size());
			// At the end of the input, both paths have asked the source for more.
			const std::size_t limit = istr.eof() ? perCharacterBuffer.givenOut() : givenOut[bytes.size()];
			const int callLimit = istr.eof() ? perCharacterBuffer.underflowCalls() : underflowCalls[bytes.size()];
			assertTrue (blockBuffer.givenOut() <= limit);
			assertTrue (blockBuffer.underflowCalls() <= callLimit);
		}
	});
	assertSameResult(perCharacter, block, name);
}


void UnbufferedStreamBufTest::checkSourceException(const InputFilter& filter, const std::string& name, const std::function<void(const StreamResult&, const std::string&)>& checkPassed)
{
	Poco::Random rng;
	rng.seed(SEED);
	const std::string data = makeData(rng, EXCEPTION_DATA_LENGTH);
	for (const auto& [kind, kindName]: EXCEPTION_SOURCE_KINDS)
	{
		for (const auto failAt: FAIL_POSITIONS)
		{
			for (const auto& [sourceExceptions, filterExceptions]: EXCEPTION_CASES)
			{
				const std::string context = exceptionContext(name + ", " + kindName, failAt, sourceExceptions, filterExceptions);
				// A failing source throws at the end of the data at the latest.
				const bool sourceFails = (kind == SourceKind::FAILING) || (failAt != NEVER);

				Source perCharacterSource(kind, data, failAt);
				perCharacterSource.stream().exceptions(sourceExceptions);
				const StreamResult perCharacter = runRead(filter, perCharacterSource.stream(), [filterExceptions](std::istream& istr, std::string& bytes)
				{
					istr.exceptions(filterExceptions);
					readPerCharacter(istr, bytes);
				});

				Source blockSource(kind, data, failAt);
				blockSource.stream().exceptions(sourceExceptions);
				const StreamResult block = runRead(filter, blockSource.stream(), [filterExceptions, &rng](std::istream& istr, std::string& bytes)
				{
					istr.exceptions(filterExceptions);
					readInBlocks(istr, rng, bytes);
				});

				assertSameResult(perCharacter, block, context);
				for (const StreamResult* pResult: {&perCharacter, &block})
				{
					checkPassed(*pResult, data.substr(0, failAt));
					if (sourceFails && sourceExceptions == std::ios::goodbit)
					{
						assertTrue ((pResult->states[1] & std::ios::badbit) != 0);
						assertTrue (withImpliedFailbit(pResult->states[0]) == (std::ios::eofbit | std::ios::failbit));
						assertFalse (pResult->threw);
					}
					else if (sourceFails && sourceExceptions == std::ios::badbit)
					{
						assertTrue ((pResult->states[0] & std::ios::badbit) != 0);
						assertEqual (filterExceptions == std::ios::badbit, pResult->threw);
					}
				}
			}
		}
	}
}


void UnbufferedStreamBufTest::checkOverstatedSource(const InputFilter& filter, const std::string& name, const std::function<void(const StreamResult&, const StreamResult&)>& compare)
{
	Poco::Random rng;
	rng.seed(SEED);
	const std::string data = makeData(rng, EXCEPTION_DATA_LENGTH);
	for (const auto failAt: FAIL_POSITIONS)
	{
		for (const auto& [sourceExceptions, filterExceptions]: EXCEPTION_CASES)
		{
			const std::string context = exceptionContext(name, failAt, sourceExceptions, filterExceptions);

			Source perCharacterSource(SourceKind::SHOWMANYC_OVERSTATED, data, failAt);
			perCharacterSource.stream().exceptions(sourceExceptions);
			const StreamResult perCharacter = runRead(filter, perCharacterSource.stream(), [filterExceptions](std::istream& istr, std::string& bytes)
			{
				istr.exceptions(filterExceptions);
				readPerCharacter(istr, bytes);
			});

			Source blockSource(SourceKind::SHOWMANYC_OVERSTATED, data, failAt);
			blockSource.stream().exceptions(sourceExceptions);
			const StreamResult block = runRead(filter, blockSource.stream(), [filterExceptions, &rng](std::istream& istr, std::string& bytes)
			{
				istr.exceptions(filterExceptions);
				readInBlocks(istr, rng, bytes);
			});

			// The block path leaves badbit on the source, and the next get() adds failbit, which throws
			// if the source throws on failbit but not on badbit. get() of libc++ does not add failbit
			// after an exception, so there the filter stream ends bad in the block path only.
			const bool filterStatesMayDiffer = (sourceExceptions & (std::ios::failbit | std::ios::badbit)) == std::ios::failbit;
			for (std::size_t i = filterStatesMayDiffer ? 1 : 0; i < perCharacter.states.size(); ++i)
			{
				if (withImpliedFailbit(perCharacter.states[i]) != withImpliedFailbit(block.states[i]))
				{
					failmsg(context + ": per character " + describe(perCharacter) + "; blocks " + describe(block));
				}
			}
			const bool throws = (sourceExceptions & std::ios::badbit) != 0 && (filterExceptions & std::ios::badbit) != 0;
			for (const StreamResult* pResult: {&perCharacter, &block})
			{
				assertTrue ((pResult->states[0] & (std::ios::failbit | std::ios::badbit)) != 0);
				assertTrue ((pResult->states[1] & std::ios::badbit) != 0);
				assertEqual (throws, pResult->threw);
			}
			compare(perCharacter, block);
		}
	}
}


void UnbufferedStreamBufTest::assertSameResult(const StreamResult& perCharacter, const StreamResult& block, const std::string& context)
{
	if (perCharacter.bytes != block.bytes || perCharacter.outputs != block.outputs || perCharacter.counters != block.counters
		|| !std::ranges::equal(perCharacter.states, block.states, {}, withImpliedFailbit, withImpliedFailbit)
		|| perCharacter.threw != block.threw)
	{
		failmsg(context + ": per character " + describe(perCharacter) + "; blocks " + describe(block));
	}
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
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testWriteFailureStopsAtSameCharacter);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testCountingOutputStreamWrite);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testCountingOutputStreamFormatted);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testTeeOutputStreamWrite);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testNullOutputStreamWrite);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testOutputLineEndingConverterWrite);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testLogStreamWrite);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testCountingInputStreamRead);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testTeeInputStreamRead);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testInputLineEndingConverterRead);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testInputLineEndingConverterHighByteNewLine);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testReadTakesNoMoreFromSource);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testCountingInputStreamSourceException);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testTeeInputStreamSourceException);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testInputLineEndingConverterSourceException);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testCountingInputStreamOverstatedSource);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testTeeInputStreamOverstatedSource);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testInputLineEndingConverterOverstatedSource);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testPerCharacterRead);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testCountingNegativePosition);
	CppUnit_addTest(pSuite, UnbufferedStreamBufTest, testReadFlushesTiedStream);

	return pSuite;
}
