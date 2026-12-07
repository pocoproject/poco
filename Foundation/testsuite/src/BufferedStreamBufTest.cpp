//
// BufferedStreamBufTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "BufferedStreamBufTest.h"
#include "StreamTestData.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/BufferedStreamBuf.h"
#include "Poco/BufferedBidirectionalStreamBuf.h"
#include "Poco/FIFOBuffer.h"
#include "Poco/FIFOBufferStream.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <istream>
#include <limits>
#include <optional>
#include <ostream>
#include <vector>


using Poco::BufferedStreamBuf;
using Poco::BufferedBidirectionalStreamBuf;
using Poco::FIFOBuffer;
using Poco::FIFOBufferStream;


namespace
{
	constexpr std::streamsize BUFFER_SIZE = 64;
	constexpr std::size_t DATA_SIZE = 200;
	constexpr std::streamsize MAX_WRITES[] = {1, 7, 10};

	// Fits the buffer, so the stream holds all of it until the flush.
	constexpr std::size_t PARTIAL_DATA_SIZE = 50;
	constexpr std::streamsize PARTIAL_MAX_WRITE = 7;
	constexpr std::streamsize ACCEPTED_BEFORE_FAILURE = 10;
	// Poco devices such as FileStreamBuf report a failure with -1.
	constexpr std::streamsize FAILURE_RESULTS[] = {0, -1};

	constexpr std::size_t FIFO_SIZE = 16;
	// FIFOBufferStreamBuf's buffer is 4 bytes larger than the FIFO, so these
	// bytes stay buffered until the flush and do not fit into the FIFO.
	constexpr std::size_t FIFO_EXCESS = 2;
	// The buffer of a FIFOBufferStreamBuf on a FIFO of FIFO_SIZE bytes.
	constexpr std::size_t FIFO_STREAM_BUFFER_SIZE = FIFO_SIZE + 4;
	constexpr std::streamsize FIFO_BLOCK_SIZE = 50;

	constexpr std::streamsize NO_LIMIT = std::numeric_limits<std::streamsize>::max();
	constexpr std::streamsize DEVICE_LIMITS[] = {7, NO_LIMIT};
	constexpr std::streamsize BLOCK_SIZES[] = {63, 64, 65, 200, 641};
	constexpr std::streamsize PENDING_SIZES[] = {0, 1, 63};
	constexpr std::streamsize TEN_BUFFERS = 10 * BUFFER_SIZE;
	constexpr std::streamsize LARGE_BLOCK_SIZE = 200000;
	// The most a direct transfer passes to one device call.
	constexpr std::streamsize MAX_DIRECT_TRANSFER = 65536;

	// Bytes accepted before the device fails, from the first buffered byte:
	// in the flush of the pending bytes and in the chunks before the last one.
	constexpr std::streamsize FAILURE_BLOCK_SIZE = 641;
	constexpr std::streamsize FAILURE_OFFSETS[] = {10, 74, 353, 630};
	constexpr std::streamsize LAST_CHUNK_FAILURE_OFFSET = 640;
	// A failure result of the device, or no value for an exception.
	constexpr std::optional<std::streamsize> WRITE_FAILURES[] = {0, -1, std::nullopt};

	// Characters that can be put back after a refill or a direct read.
	constexpr std::size_t PUTBACK_SIZE = 4;
	constexpr std::size_t READ_SOURCE_SIZE = 1000;
	constexpr std::size_t DIRECT_READ_SIZE = 200;
	constexpr std::size_t READ_BEFORE_FAILURE = 100;
	// Fits the buffer, so that one refill reads all of it.
	constexpr std::size_t SHORT_SOURCE_SIZE = 10;
	constexpr std::size_t SHORT_SOURCE_CONSUMED = 3;


	template <typename BufferBase>
	class ShortWriteStreamBuf: public BufferBase
		/// An output streambuf with a BUFFER_SIZE byte buffer whose device
		/// accepts at most a given number of bytes per writeToDevice() call
		/// and collects them in a string. The device can be made to fail
		/// after a number of bytes until recover() is called.
	{
	public:
		ShortWriteStreamBuf() = delete;

		explicit ShortWriteStreamBuf(std::streamsize maxWrite);
			/// Creates the streambuf; the device accepts at most maxWrite
			/// bytes per call.

		~ShortWriteStreamBuf() override = default;
			/// Destroys the streambuf.

		void failAfter(std::streamsize bytes, std::streamsize result);
			/// After accepting the given number of bytes, writeToDevice()
			/// returns result, which must be 0 or negative; a further call
			/// before recover() throws a Poco::IllegalStateException.

		void throwAfter(std::streamsize bytes);
			/// After accepting the given number of bytes, writeToDevice()
			/// throws a Poco::IOException.

		void recover();
			/// Makes the device accept data again.

		[[nodiscard]] const std::string& data() const;
			/// Returns the bytes the device accepted.

		[[nodiscard]] bool calledAfterFailure() const;
			/// Returns true if writeToDevice() was called again after it had
			/// returned the failAfter() result and before recover() was called.

		[[nodiscard]] std::string pending() const;
			/// Returns the bytes in the buffer.

		[[nodiscard]] const std::vector<std::streamsize>& writeLengths() const;
			/// Returns the length passed to each writeToDevice() call.

	private:
		std::streamsize writeToDevice(const char* buffer, std::streamsize length) override;

		std::streamsize _maxWrite;
		std::optional<std::streamsize> _budget;
		std::streamsize _failResult = 0;
		bool _throw = false;
		bool _failureReported = false;
		bool _calledAfterFailure = false;
		std::string _data;
		std::vector<std::streamsize> _writeLengths;
	};


	class DirectWriteStreamBuf: public ShortWriteStreamBuf<BufferedBidirectionalStreamBuf>
		/// A ShortWriteStreamBuf that passes blocks of at least the buffer
		/// size to the device directly.
	{
	public:
		DirectWriteStreamBuf() = delete;

		explicit DirectWriteStreamBuf(std::streamsize maxWrite);
			/// Creates the streambuf; the device accepts at most maxWrite
			/// bytes per call.

		~DirectWriteStreamBuf() override = default;
			/// Destroys the streambuf.
	};


	template <typename BufferBase>
	class ReadSourceStreamBuf: public BufferBase
		/// An input streambuf with a BUFFER_SIZE byte buffer whose device
		/// delivers the bytes of a string, at most a given number per
		/// readFromDevice() call. The device can be made to fail after a
		/// number of bytes until recover() is called.
	{
	public:
		ReadSourceStreamBuf() = delete;

		ReadSourceStreamBuf(const std::string& source, std::streamsize maxRead);
			/// Creates the streambuf; the device delivers at most maxRead
			/// bytes of source per call.

		~ReadSourceStreamBuf() override = default;
			/// Destroys the streambuf.

		void failAfter(std::streamsize bytes, std::streamsize result);
			/// After delivering the given number of bytes, the device
			/// returns result, which must be 0 or negative.

		void throwAfter(std::streamsize bytes);
			/// After delivering the given number of bytes, the device
			/// throws a Poco::IOException.

		void recover();
			/// Makes the device deliver data again.

		[[nodiscard]] const std::vector<std::streamsize>& readLengths() const;
			/// Returns the length passed to each readFromDevice() call.

	protected:
		[[nodiscard]] std::streamsize readSource(char* buffer, std::streamsize length);
			/// Delivers at most length bytes of source as the device does.

	private:
		std::streamsize readFromDevice(char* buffer, std::streamsize length) override;

		std::string _source;
		std::size_t _offset = 0;
		std::streamsize _maxRead;
		std::optional<std::streamsize> _budget;
		std::streamsize _failResult = 0;
		bool _throw = false;
		std::vector<std::streamsize> _readLengths;
	};


	class DirectReadStreamBuf: public ReadSourceStreamBuf<BufferedBidirectionalStreamBuf>
		/// A ReadSourceStreamBuf that reads blocks of at least the buffer
		/// size from the device directly.
	{
	public:
		DirectReadStreamBuf() = delete;

		DirectReadStreamBuf(const std::string& source, std::streamsize maxRead);
			/// Creates the streambuf; the device delivers at most maxRead
			/// bytes of source per call.

		~DirectReadStreamBuf() override = default;
			/// Destroys the streambuf.

		[[nodiscard]] const std::vector<std::streamsize>& blockReadLengths() const;
			/// Returns the length passed to each readBlockFromDevice() call.

	private:
		std::streamsize readBlockFromDevice(char* buffer, std::streamsize length) override;

		std::vector<std::streamsize> _blockReadLengths;
	};


	class FIFOBufferStreamBufProbe: public Poco::FIFOBufferStreamBuf
		/// A FIFOBufferStreamBuf that makes getDirectTransfer() public.
	{
	public:
		FIFOBufferStreamBufProbe() = delete;

		using Poco::FIFOBufferStreamBuf::FIFOBufferStreamBuf;

		~FIFOBufferStreamBufProbe() override = default;
			/// Destroys the streambuf.

		using Poco::FIFOBufferStreamBuf::getDirectTransfer;
	};


	struct WriteOutcome
		/// What writing a block to a failing device leaves behind.
	{
		std::streamsize result = 0;
		bool thrown = false;
		std::string written;
		std::string kept;
		bool calledAfterFailure = false;
		int syncResult = 0;
		std::string writtenAfterRecovery;
	};


	template <typename BufferBase>
	ShortWriteStreamBuf<BufferBase>::ShortWriteStreamBuf(std::streamsize maxWrite):
		BufferBase(BUFFER_SIZE, std::ios::out),
		_maxWrite(maxWrite)
	{
	}


	template <typename BufferBase>
	void ShortWriteStreamBuf<BufferBase>::failAfter(std::streamsize bytes, std::streamsize result)
	{
		_budget = bytes;
		_failResult = result;
		_throw = false;
		_failureReported = false;
	}


	template <typename BufferBase>
	void ShortWriteStreamBuf<BufferBase>::throwAfter(std::streamsize bytes)
	{
		_budget = bytes;
		_throw = true;
	}


	template <typename BufferBase>
	void ShortWriteStreamBuf<BufferBase>::recover()
	{
		_budget.reset();
		_failureReported = false;
	}


	template <typename BufferBase>
	const std::string& ShortWriteStreamBuf<BufferBase>::data() const
	{
		return _data;
	}


	template <typename BufferBase>
	bool ShortWriteStreamBuf<BufferBase>::calledAfterFailure() const
	{
		return _calledAfterFailure;
	}


	template <typename BufferBase>
	std::string ShortWriteStreamBuf<BufferBase>::pending() const
	{
		return std::string(this->pbase(), this->pptr());
	}


	template <typename BufferBase>
	const std::vector<std::streamsize>& ShortWriteStreamBuf<BufferBase>::writeLengths() const
	{
		return _writeLengths;
	}


	template <typename BufferBase>
	std::streamsize ShortWriteStreamBuf<BufferBase>::writeToDevice(const char* buffer, std::streamsize length)
	{
		_writeLengths.push_back(length);
		std::streamsize n = std::min(length, _maxWrite);
		if (_budget.has_value())
		{
			if (*_budget == 0)
			{
				if (_throw) throw Poco::IOException("device failure");
				if (_failureReported)
				{
					// A buffer that ignores the failure would call the device forever.
					_calledAfterFailure = true;
					throw Poco::IllegalStateException("writeToDevice() called again after a failure");
				}
				_failureReported = true;
				return _failResult;
			}
			n = std::min(n, *_budget);
			*_budget -= n;
		}
		_data.append(buffer, static_cast<std::size_t>(n));
		return n;
	}


	DirectWriteStreamBuf::DirectWriteStreamBuf(std::streamsize maxWrite):
		ShortWriteStreamBuf<BufferedBidirectionalStreamBuf>(maxWrite)
	{
		setDirectTransfer(std::ios::out);
	}


	template <typename BufferBase>
	ReadSourceStreamBuf<BufferBase>::ReadSourceStreamBuf(const std::string& source, std::streamsize maxRead):
		BufferBase(BUFFER_SIZE, std::ios::in),
		_source(source),
		_maxRead(maxRead)
	{
	}


	template <typename BufferBase>
	void ReadSourceStreamBuf<BufferBase>::failAfter(std::streamsize bytes, std::streamsize result)
	{
		_budget = bytes;
		_failResult = result;
		_throw = false;
	}


	template <typename BufferBase>
	void ReadSourceStreamBuf<BufferBase>::throwAfter(std::streamsize bytes)
	{
		_budget = bytes;
		_throw = true;
	}


	template <typename BufferBase>
	void ReadSourceStreamBuf<BufferBase>::recover()
	{
		_budget.reset();
	}


	template <typename BufferBase>
	const std::vector<std::streamsize>& ReadSourceStreamBuf<BufferBase>::readLengths() const
	{
		return _readLengths;
	}


	template <typename BufferBase>
	std::streamsize ReadSourceStreamBuf<BufferBase>::readFromDevice(char* buffer, std::streamsize length)
	{
		_readLengths.push_back(length);
		return readSource(buffer, length);
	}


	template <typename BufferBase>
	std::streamsize ReadSourceStreamBuf<BufferBase>::readSource(char* buffer, std::streamsize length)
	{
		std::streamsize n = std::min(length, _maxRead);
		if (_budget.has_value())
		{
			if (*_budget == 0)
			{
				if (_throw) throw Poco::IOException("device failure");
				return _failResult;
			}
			n = std::min(n, *_budget);
		}
		n = std::min(n, static_cast<std::streamsize>(_source.size() - _offset));
		_source.copy(buffer, static_cast<std::size_t>(n), _offset);
		_offset += static_cast<std::size_t>(n);
		if (_budget.has_value()) *_budget -= n;
		return n;
	}


	DirectReadStreamBuf::DirectReadStreamBuf(const std::string& source, std::streamsize maxRead):
		ReadSourceStreamBuf<BufferedBidirectionalStreamBuf>(source, maxRead)
	{
		setDirectTransfer(std::ios::in);
	}


	const std::vector<std::streamsize>& DirectReadStreamBuf::blockReadLengths() const
	{
		return _blockReadLengths;
	}


	std::streamsize DirectReadStreamBuf::readBlockFromDevice(char* buffer, std::streamsize length)
	{
		_blockReadLengths.push_back(length);
		return readSource(buffer, length);
	}


	[[nodiscard]] std::string drain(FIFOBuffer& fifo)
		/// Removes the bytes in the FIFO and returns them.
	{
		std::string data(fifo.used(), '\0');
		data.resize(fifo.read(data.data(), data.size()));
		return data;
	}


	template <typename StreamBuf>
	[[nodiscard]] WriteOutcome writeToFailingDevice(const std::string& input, std::streamsize pending, std::streamsize maxWrite, std::streamsize budget, std::optional<std::streamsize> failure)
		/// Writes the first pending bytes of input, then the rest as one block,
		/// to a device that accepts at most maxWrite bytes per call and fails
		/// after budget bytes, with the failure result or, if there is none,
		/// with an exception. Then recovers the device and flushes the buffer.
	{
		StreamBuf buf(maxWrite);
		if (failure.has_value())
			buf.failAfter(budget, *failure);
		else
			buf.throwAfter(budget);

		WriteOutcome outcome;
		outcome.result = buf.sputn(input.data(), pending);
		try
		{
			outcome.result += buf.sputn(input.data() + pending, static_cast<std::streamsize>(input.size()) - pending);
		}
		catch (const Poco::IOException&)
		{
			outcome.thrown = true;
		}
		outcome.written = buf.data();
		outcome.kept = buf.pending();
		outcome.calledAfterFailure = buf.calledAfterFailure();

		buf.recover();
		outcome.syncResult = buf.pubsync();
		outcome.writtenAfterRecovery = buf.data();
		return outcome;
	}


	[[nodiscard]] std::string readBlock(std::streambuf& buf, std::streamsize length)
		/// Reads at most length bytes with one sgetn() call and returns them.
	{
		std::string block(static_cast<std::size_t>(length), '\0');
		block.resize(static_cast<std::size_t>(buf.sgetn(block.data(), length)));
		return block;
	}


	[[nodiscard]] std::string ungetAll(std::streambuf& buf)
		/// Puts back characters until putback fails and returns them in the
		/// order in which they were put back.
	{
		std::string result;
		int c = buf.sungetc();
		while (c != std::char_traits<char>::eof())
		{
			result += static_cast<char>(c);
			c = buf.sungetc();
		}
		return result;
	}
}


BufferedStreamBufTest::BufferedStreamBufTest(const std::string& name): CppUnit::TestCase(name)
{
}


BufferedStreamBufTest::~BufferedStreamBufTest() = default;


void BufferedStreamBufTest::testShortWrites()
{
	checkShortWrites<BufferedStreamBuf>();
}


void BufferedStreamBufTest::testBidirectionalShortWrites()
{
	checkShortWrites<BufferedBidirectionalStreamBuf>();
}


void BufferedStreamBufTest::testFailureAfterPartialWrite()
{
	checkFailureAfterPartialWrite<BufferedStreamBuf>();
}


void BufferedStreamBufTest::testBidirectionalFailureAfterPartialWrite()
{
	checkFailureAfterPartialWrite<BufferedBidirectionalStreamBuf>();
}


void BufferedStreamBufTest::testExceptionAfterPartialWrite()
{
	checkExceptionAfterPartialWrite<BufferedStreamBuf>();
}


void BufferedStreamBufTest::testBidirectionalExceptionAfterPartialWrite()
{
	checkExceptionAfterPartialWrite<BufferedBidirectionalStreamBuf>();
}


void BufferedStreamBufTest::testUngetAfterEndOfInput()
{
	checkUngetAfterEndOfInput<BufferedStreamBuf>();
}


void BufferedStreamBufTest::testBidirectionalUngetAfterEndOfInput()
{
	checkUngetAfterEndOfInput<BufferedBidirectionalStreamBuf>();
}


void BufferedStreamBufTest::testFIFOBufferStreamDrainedAfterFull()
{
	FIFOBuffer fifo(FIFO_SIZE);
	FIFOBufferStream stream(fifo);
	const std::string input = makeData(FIFO_SIZE + FIFO_EXCESS);

	stream << input;
	stream.flush();
	assertTrue (stream.bad());
	assertTrue (fifo.isFull());

	std::string received = drain(fifo);
	stream.clear();
	stream.flush();
	assertTrue (stream.good());
	received += drain(fifo);
	assertEqual (input, received);
}


void BufferedStreamBufTest::testDirectWriteKeepsData()
{
	for (const auto maxWrite: DEVICE_LIMITS)
	{
		for (const auto pending: PENDING_SIZES)
		{
			for (const auto size: BLOCK_SIZES)
			{
				const std::string input = makeData(static_cast<std::size_t>(pending + size));
				DirectWriteStreamBuf buf(maxWrite);
				assertEqual (pending, buf.sputn(input.data(), pending));
				assertEqual (size, buf.sputn(input.data() + pending, size));
				assertEqual (0, buf.pubsync());
				assertEqual (input, buf.data());
			}
		}
	}
}


void BufferedStreamBufTest::testDirectWriteCallLengths()
{
	const std::string input = makeData(static_cast<std::size_t>(TEN_BUFFERS));
	DirectWriteStreamBuf buf(NO_LIMIT);
	assertEqual (TEN_BUFFERS, buf.sputn(input.data(), TEN_BUFFERS));
	assertTrue (buf.writeLengths() == std::vector<std::streamsize>{TEN_BUFFERS});
	assertEqual (input, buf.data());

	ShortWriteStreamBuf<BufferedBidirectionalStreamBuf> reference(NO_LIMIT);
	assertEqual (TEN_BUFFERS, reference.sputn(input.data(), TEN_BUFFERS));
	assertEqual (0, reference.pubsync());
	assertTrue (reference.writeLengths() == std::vector<std::streamsize>(TEN_BUFFERS / BUFFER_SIZE, BUFFER_SIZE));

	const std::string large = makeData(static_cast<std::size_t>(LARGE_BLOCK_SIZE));
	DirectWriteStreamBuf largeBuf(NO_LIMIT);
	assertEqual (LARGE_BLOCK_SIZE, largeBuf.sputn(large.data(), LARGE_BLOCK_SIZE));
	assertEqual (MAX_DIRECT_TRANSFER, *std::max_element(largeBuf.writeLengths().begin(), largeBuf.writeLengths().end()));
	assertEqual (large, largeBuf.data());
}


void BufferedStreamBufTest::testDirectWriteFailureMatchesBuffered()
{
	for (const auto pending: PENDING_SIZES)
	{
		const std::string input = makeData(static_cast<std::size_t>(pending + FAILURE_BLOCK_SIZE));
		for (const auto maxWrite: DEVICE_LIMITS)
		{
			checkDirectWriteFailures(input, pending, maxWrite);

			// In the last chunk the buffered path makes no device call: a failure
			// result gives the same outcome, an exception does not.
			for (const auto failResult: FAILURE_RESULTS)
			{
				checkDirectWriteFailure(input, pending, maxWrite, LAST_CHUNK_FAILURE_OFFSET, failResult);
			}
			const WriteOutcome outcome = writeToFailingDevice<DirectWriteStreamBuf>(input, pending, maxWrite, LAST_CHUNK_FAILURE_OFFSET, std::nullopt);
			assertTrue (outcome.thrown);
			assertEqual (input, outcome.writtenAfterRecovery);
		}
	}
}


void BufferedStreamBufTest::testDirectReadKeepsData()
{
	for (const auto maxRead: DEVICE_LIMITS)
	{
		for (const auto size: BLOCK_SIZES)
		{
			const std::string source = makeData(static_cast<std::size_t>(3 * size));
			DirectReadStreamBuf buf(source, maxRead);
			std::istream istr(&buf);
			std::string block(static_cast<std::size_t>(size), '\0');
			std::string received;

			received += static_cast<char>(istr.get());
			assertEqual (source[received.size()], static_cast<char>(istr.peek()));
			istr.read(block.data(), size);
			received.append(block, 0, static_cast<std::size_t>(istr.gcount()));
			assertEqual (source[received.size()], static_cast<char>(istr.peek()));
			received += static_cast<char>(istr.get());
			istr.read(block.data(), size);
			received.append(block, 0, static_cast<std::size_t>(istr.gcount()));
			int c = istr.get();
			while (c != std::char_traits<char>::eof())
			{
				received += static_cast<char>(c);
				c = istr.get();
			}
			assertEqual (source, received);
		}
	}
}


void BufferedStreamBufTest::testDirectReadCallLengths()
{
	const std::string source = makeData(static_cast<std::size_t>(TEN_BUFFERS));
	DirectReadStreamBuf buf(source, NO_LIMIT);
	assertEqual (source, readBlock(buf, TEN_BUFFERS));
	assertTrue (buf.blockReadLengths() == std::vector<std::streamsize>{TEN_BUFFERS});

	const std::string large = makeData(static_cast<std::size_t>(LARGE_BLOCK_SIZE));
	DirectReadStreamBuf largeBuf(large, NO_LIMIT);
	assertEqual (large, readBlock(largeBuf, LARGE_BLOCK_SIZE));
	assertEqual (MAX_DIRECT_TRANSFER, *std::max_element(largeBuf.blockReadLengths().begin(), largeBuf.blockReadLengths().end()));
}


void BufferedStreamBufTest::testDirectReadCallsReadBlockFromDevice()
{
	const std::string source = makeData(READ_SOURCE_SIZE);
	DirectReadStreamBuf buf(source, NO_LIMIT);
	assertEqual (source.substr(0, static_cast<std::size_t>(TEN_BUFFERS)), readBlock(buf, TEN_BUFFERS));
	assertTrue (buf.blockReadLengths() == std::vector<std::streamsize>{TEN_BUFFERS});
	assertTrue (buf.readLengths().empty());

	std::string rest;
	int c = buf.sbumpc();
	while (c != std::char_traits<char>::eof())
	{
		rest += static_cast<char>(c);
		c = buf.sbumpc();
	}
	assertEqual (source.substr(static_cast<std::size_t>(TEN_BUFFERS)), rest);
	assertTrue (buf.blockReadLengths() == std::vector<std::streamsize>{TEN_BUFFERS});
	assertFalse (buf.readLengths().empty());
}


void BufferedStreamBufTest::testUngetAfterDirectRead()
{
	const std::string source = makeData(READ_SOURCE_SIZE);
	DirectReadStreamBuf buf(source, NO_LIMIT);
	assertEqual (source.substr(0, DIRECT_READ_SIZE), readBlock(buf, static_cast<std::streamsize>(DIRECT_READ_SIZE)));

	const std::size_t putbackStart = DIRECT_READ_SIZE - PUTBACK_SIZE;
	std::string expected = source.substr(putbackStart, PUTBACK_SIZE);
	std::ranges::reverse(expected);
	assertEqual (expected, ungetAll(buf));
	assertEqual (source.substr(putbackStart), readBlock(buf, static_cast<std::streamsize>(source.size() - putbackStart)));
}


void BufferedStreamBufTest::testUngetAfterShortDirectRead()
{
	for (std::size_t directBytes = 1; directBytes < PUTBACK_SIZE; ++directBytes)
	{
		const std::string source = makeData(1 + directBytes);
		DirectReadStreamBuf buf(source, 1);
		assertEqual (source[0], static_cast<char>(buf.sbumpc()));
		assertEqual (source.substr(1), readBlock(buf, TEN_BUFFERS));

		std::string expected = source.substr(1);
		std::ranges::reverse(expected);
		assertEqual (expected, ungetAll(buf));
	}
}


void BufferedStreamBufTest::testEndOfInputAtDirectReadKeepsPutback()
{
	const std::string source = makeData(SHORT_SOURCE_SIZE);
	DirectReadStreamBuf buf(source, NO_LIMIT);
	for (std::size_t i = 0; i < SHORT_SOURCE_CONSUMED; ++i)
	{
		assertEqual (source[i], static_cast<char>(buf.sbumpc()));
	}
	assertEqual (source.substr(SHORT_SOURCE_CONSUMED), readBlock(buf, TEN_BUFFERS));

	std::string expected = source;
	std::ranges::reverse(expected);
	assertEqual (expected, ungetAll(buf));
}


void BufferedStreamBufTest::testDirectReadDeviceFailure()
{
	const std::string source = makeData(READ_SOURCE_SIZE);
	for (const auto failResult: FAILURE_RESULTS)
	{
		DirectReadStreamBuf buf(source, NO_LIMIT);
		buf.failAfter(static_cast<std::streamsize>(READ_BEFORE_FAILURE), failResult);
		assertEqual (source.substr(0, READ_BEFORE_FAILURE), readBlock(buf, TEN_BUFFERS));

		buf.recover();
		assertEqual (source.substr(READ_BEFORE_FAILURE), readBlock(buf, static_cast<std::streamsize>(source.size() - READ_BEFORE_FAILURE)));
	}
}


void BufferedStreamBufTest::testDirectReadException()
{
	const std::string source = makeData(READ_SOURCE_SIZE);
	DirectReadStreamBuf buf(source, NO_LIMIT);
	buf.throwAfter(static_cast<std::streamsize>(READ_BEFORE_FAILURE));
	std::string block(static_cast<std::size_t>(TEN_BUFFERS), '\0');
	try
	{
		buf.sgetn(block.data(), TEN_BUFFERS);
		fail("sgetn must throw");
	}
	catch (const Poco::IOException&)
	{
	}

	const std::size_t putbackStart = READ_BEFORE_FAILURE - PUTBACK_SIZE;
	std::string expected = source.substr(putbackStart, PUTBACK_SIZE);
	std::ranges::reverse(expected);
	assertEqual (expected, ungetAll(buf));

	buf.recover();
	assertEqual (source.substr(putbackStart), readBlock(buf, static_cast<std::streamsize>(source.size() - putbackStart)));
}


void BufferedStreamBufTest::testFIFOBufferStreamDirectWriteFull()
{
	FIFOBuffer fifo(FIFO_SIZE);
	FIFOBufferStream stream(fifo);
	assertTrue (FIFOBufferStreamBufProbe(fifo).getDirectTransfer() == (std::ios::in | std::ios::out));
	const std::string input = makeData(static_cast<std::size_t>(FIFO_BLOCK_SIZE));

	stream.write(input.data(), FIFO_BLOCK_SIZE);
	assertTrue (stream.bad());
	assertTrue (fifo.isFull());

	// As through the buffer: the FIFO takes FIFO_SIZE bytes, the rest of the
	// first chunk stays buffered.
	std::string received = drain(fifo);
	stream.clear();
	stream.flush();
	assertTrue (stream.good());
	received += drain(fifo);
	assertEqual (input.substr(0, FIFO_STREAM_BUFFER_SIZE), received);
}


void BufferedStreamBufTest::checkDirectWriteFailure(const std::string& input, std::streamsize pending, std::streamsize maxWrite, std::streamsize budget, std::optional<std::streamsize> failure)
{
	const WriteOutcome expected = writeToFailingDevice<ShortWriteStreamBuf<BufferedBidirectionalStreamBuf>>(input, pending, maxWrite, budget, failure);
	const WriteOutcome actual = writeToFailingDevice<DirectWriteStreamBuf>(input, pending, maxWrite, budget, failure);
	assertEqual (expected.result, actual.result);
	assertEqual (expected.thrown, actual.thrown);
	assertEqual (expected.written, actual.written);
	assertEqual (expected.kept, actual.kept);
	assertFalse (actual.calledAfterFailure);
	assertEqual (expected.syncResult, actual.syncResult);
	assertEqual (expected.writtenAfterRecovery, actual.writtenAfterRecovery);
}


void BufferedStreamBufTest::checkDirectWriteFailures(const std::string& input, std::streamsize pending, std::streamsize maxWrite)
{
	for (const auto budget: FAILURE_OFFSETS)
	{
		for (const auto& failure: WRITE_FAILURES)
		{
			checkDirectWriteFailure(input, pending, maxWrite, budget, failure);
		}
	}
}


template <typename BufferBase>
void BufferedStreamBufTest::checkShortWrites()
{
	const std::string input = makeData(DATA_SIZE);
	for (const auto maxWrite: MAX_WRITES)
	{
		ShortWriteStreamBuf<BufferBase> buf(maxWrite);
		std::ostream os(&buf);
		os << input;
		os.flush();
		assertTrue (os.good());
		assertEqual (input, buf.data());
	}
}


template <typename BufferBase>
void BufferedStreamBufTest::checkFailureAfterPartialWrite()
{
	const std::string input = makeData(PARTIAL_DATA_SIZE);
	for (const auto failResult: FAILURE_RESULTS)
	{
		ShortWriteStreamBuf<BufferBase> buf(PARTIAL_MAX_WRITE);
		buf.failAfter(ACCEPTED_BEFORE_FAILURE, failResult);
		std::ostream os(&buf);
		os << input;
		os.flush();
		assertTrue (os.bad());
		assertFalse (buf.calledAfterFailure());
		assertEqual (input.substr(0, static_cast<std::size_t>(ACCEPTED_BEFORE_FAILURE)), buf.data());

		buf.recover();
		os.clear();
		os.flush();
		assertTrue (os.good());
		assertEqual (input, buf.data());
	}
}


template <typename BufferBase>
void BufferedStreamBufTest::checkExceptionAfterPartialWrite()
{
	const std::string input = makeData(PARTIAL_DATA_SIZE);
	ShortWriteStreamBuf<BufferBase> buf(PARTIAL_MAX_WRITE);
	buf.throwAfter(ACCEPTED_BEFORE_FAILURE);
	std::ostream os(&buf);
	os.exceptions(std::ios::badbit);
	os << input;
	try
	{
		os.flush();
		fail("flush must throw");
	}
	catch (const Poco::IOException&)
	{
	}
	assertTrue (os.bad());
	assertEqual (input.substr(0, static_cast<std::size_t>(ACCEPTED_BEFORE_FAILURE)), buf.data());

	buf.recover();
	os.clear();
	os.flush();
	assertTrue (os.good());
	assertEqual (input, buf.data());
}


template <typename BufferBase>
void BufferedStreamBufTest::checkUngetAfterEndOfInput()
{
	const std::string source = makeData(DATA_SIZE);
	const std::string tail = source.substr(DATA_SIZE - PUTBACK_SIZE);
	std::string expected = tail;
	std::ranges::reverse(expected);
	for (const auto failResult: FAILURE_RESULTS)
	{
		ReadSourceStreamBuf<BufferBase> buf(source, NO_LIMIT);
		buf.failAfter(static_cast<std::streamsize>(DATA_SIZE), failResult);
		assertEqual (source, readBlock(buf, static_cast<std::streamsize>(DATA_SIZE)));
		assertEqual (std::char_traits<char>::eof(), buf.sgetc());
		assertEqual (expected, ungetAll(buf));
		assertEqual (tail, readBlock(buf, TEN_BUFFERS));
	}

	ReadSourceStreamBuf<BufferBase> buf(source, NO_LIMIT);
	buf.throwAfter(static_cast<std::streamsize>(DATA_SIZE));
	std::string block(static_cast<std::size_t>(TEN_BUFFERS), '\0');
	try
	{
		buf.sgetn(block.data(), TEN_BUFFERS);
		fail("sgetn must throw");
	}
	catch (const Poco::IOException&)
	{
	}
	assertEqual (source, block.substr(0, DATA_SIZE));
	assertEqual (expected, ungetAll(buf));
	buf.recover();
	assertEqual (tail, readBlock(buf, TEN_BUFFERS));
}


void BufferedStreamBufTest::setUp()
{
}


void BufferedStreamBufTest::tearDown()
{
}


CppUnit::Test* BufferedStreamBufTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("BufferedStreamBufTest");

	CppUnit_addTest(pSuite, BufferedStreamBufTest, testShortWrites);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testBidirectionalShortWrites);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testFailureAfterPartialWrite);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testBidirectionalFailureAfterPartialWrite);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testExceptionAfterPartialWrite);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testBidirectionalExceptionAfterPartialWrite);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testUngetAfterEndOfInput);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testBidirectionalUngetAfterEndOfInput);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testFIFOBufferStreamDrainedAfterFull);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testDirectWriteKeepsData);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testDirectWriteCallLengths);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testDirectWriteFailureMatchesBuffered);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testDirectReadKeepsData);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testDirectReadCallLengths);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testDirectReadCallsReadBlockFromDevice);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testUngetAfterDirectRead);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testUngetAfterShortDirectRead);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testEndOfInputAtDirectReadKeepsPutback);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testDirectReadDeviceFailure);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testDirectReadException);
	CppUnit_addTest(pSuite, BufferedStreamBufTest, testFIFOBufferStreamDirectWriteFull);

	return pSuite;
}
