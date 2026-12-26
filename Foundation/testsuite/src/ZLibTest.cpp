//
// ZLibTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ZLibTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/InflatingStream.h"
#include "Poco/DeflatingStream.h"
#include "Poco/CountingStream.h"
#include "Poco/FileStream.h"
#include "Poco/MemoryStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Buffer.h"
#include "Poco/Exception.h"
#include "Poco/Random.h"
#include "Poco/BinaryWriter.h"
#include "Poco/Types.h"
#if defined(POCO_OS_FAMILY_UNIX)
#include <unistd.h>
#endif
#include <array>
#include <cstddef>
#include <exception>
#include <initializer_list>
#include <ios>
#include <istream>
#include <ostream>
#include <sstream>
#include <string>

using Poco::InflatingInputStream;
using Poco::InflatingOutputStream;
using Poco::DeflatingOutputStream;
using Poco::DeflatingInputStream;
using Poco::InflatingStreamBuf;
using Poco::DeflatingStreamBuf;
using Poco::StreamCopier;


namespace
{
	class ReadCountingBuffer: public std::stringbuf
		/// A string buffer that counts the bytes read through xsgetn().
	{
	public:
		ReadCountingBuffer() = delete;

		explicit ReadCountingBuffer(const std::string& data);
			/// Creates the buffer with the given data.

		~ReadCountingBuffer() override = default;
			/// Destroys the buffer.

		[[nodiscard]] std::streamsize bytesRead() const;
			/// Returns the number of bytes read through xsgetn().

	protected:
		std::streamsize xsgetn(char* buffer, std::streamsize size) override;

	private:
		std::streamsize _bytesRead = 0;
	};


	ReadCountingBuffer::ReadCountingBuffer(const std::string& data):
		std::stringbuf(data)
	{
	}


	std::streamsize ReadCountingBuffer::bytesRead() const
	{
		return _bytesRead;
	}


	std::streamsize ReadCountingBuffer::xsgetn(char* buffer, std::streamsize size)
	{
		const std::streamsize n = std::stringbuf::xsgetn(buffer, size);
		_bytesRead += n;
		return n;
	}


	class FailingSyncBuffer: public std::stringbuf
		/// A string buffer whose sync() fails.
	{
	public:
		FailingSyncBuffer() = default;
			/// Creates the buffer.

		~FailingSyncBuffer() override = default;
			/// Destroys the buffer.

	protected:
		int sync() override;
	};


	int FailingSyncBuffer::sync()
	{
		return -1;
	}


	std::string compress(const std::string& data, DeflatingStreamBuf::StreamType type)
	{
		std::stringstream buffer;
		DeflatingOutputStream deflater(buffer, type);
		deflater << data;
		deflater.close();
		return buffer.str();
	}


	[[nodiscard]] std::string incompressible(std::size_t size)
	{
		Poco::Random rnd;
		rnd.seed(1);
		std::string data;
		data.reserve(size);
		while (data.size() < size)
		{
			data += rnd.nextChar();
		}
		return data;
	}


	[[nodiscard]] std::string storedBlock(const std::string& data, bool last)
	{
		// a deflate block that stores the data uncompressed (RFC 1951, section 3.2.4)
		const auto size = static_cast<Poco::UInt16>(data.size());
		std::ostringstream block;
		Poco::BinaryWriter writer(block, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		writer << static_cast<Poco::UInt8>(last ? 1 : 0) << size << static_cast<Poco::UInt16>(~size);
		writer.writeRaw(data);
		return block.str();
	}


	[[nodiscard]] std::string fixedHuffmanMatches(std::size_t literals, std::size_t matches, bool last)
	{
		// a deflate block with fixed Huffman codes (RFC 1951, section 3.2.6): literals 'a',
		// then matches of length 258 at distance 1, then the end of the block
		std::string stream;
		unsigned bits = 0;
		int count = 0;
		const auto put = [&](unsigned value, int length)
		{
			bits |= value << count;
			count += length;
			while (count >= 8)
			{
				stream += static_cast<char>(bits & 0xFF);
				bits >>= 8;
				count -= 8;
			}
		};
		const auto putCode = [&](unsigned code, int length)
		{
			// Huffman codes are packed starting with their most significant bit
			for (int i = length - 1; i >= 0; --i) put((code >> i) & 1, 1);
		};
		put(last ? 1 : 0, 1); // last block
		put(1, 2); // fixed Huffman codes
		for (std::size_t i = 0; i < literals; ++i) putCode(0x91, 8); // 'a'
		for (std::size_t i = 0; i < matches; ++i)
		{
			putCode(0xC5, 8); // length 258
			putCode(0, 5);    // distance 1
		}
		putCode(0, 7); // end of block
		if (count > 0) stream += static_cast<char>(bits);
		return stream;
	}


	bool readFails(std::istream& istr)
	{
		std::string data;
		try
		{
			istr >> data;
			return istr.bad();
		}
		catch (Poco::IOException&)
		{
			// libc++ lets the exception escape from the istream sentry instead of setting badbit
			return true;
		}
	}
}


ZLibTest::ZLibTest(const std::string& name): CppUnit::TestCase(name)
{
}


ZLibTest::~ZLibTest() = default;


void ZLibTest::testDeflate1()
{
	std::stringstream buffer;
	DeflatingOutputStream deflater(buffer);
	deflater << "abcdefabcdefabcdefabcdefabcdefabcdef" << std::endl;
	deflater << "abcdefabcdefabcdefabcdefabcdefabcdef" << std::endl;
	deflater.close();
	InflatingInputStream inflater(buffer);
	std::string data;
	inflater >> data;
	assertTrue (data == "abcdefabcdefabcdefabcdefabcdefabcdef");
	inflater >> data;
	assertTrue (data == "abcdefabcdefabcdefabcdefabcdefabcdef");
}


void ZLibTest::testDeflate2()
{
	std::stringstream buffer;
	DeflatingOutputStream deflater(buffer);
	deflater << "abcdefabcdefabcdefabcdefabcdefabcdef" << std::endl;
	deflater << "abcdefabcdefabcdefabcdefabcdefabcdef" << std::endl;
	deflater.close();
	std::stringstream buffer2;
	InflatingOutputStream inflater(buffer2);
	StreamCopier::copyStream(buffer, inflater);
	inflater.close();
	std::string data;
	buffer2 >> data;
	assertTrue (data == "abcdefabcdefabcdefabcdefabcdefabcdef");
	buffer2 >> data;
	assertTrue (data == "abcdefabcdefabcdefabcdefabcdefabcdef");
}


void ZLibTest::testDeflate3()
{
	std::stringstream buffer;
	buffer << "abcdefabcdefabcdefabcdefabcdefabcdef" << std::endl;
	buffer << "abcdefabcdefabcdefabcdefabcdefabcdef" << std::endl;
	DeflatingInputStream deflater(buffer);
	std::stringstream buffer2;
	StreamCopier::copyStream(deflater, buffer2);
	std::stringstream buffer3;
	InflatingOutputStream inflater(buffer3);
	StreamCopier::copyStream(buffer2, inflater);
	inflater.close();
	std::string data;
	buffer3 >> data;
	assertTrue (data == "abcdefabcdefabcdefabcdefabcdefabcdef");
	buffer3 >> data;
	assertTrue (data == "abcdefabcdefabcdefabcdefabcdefabcdef");
}


void ZLibTest::testDeflate4()
{
	Poco::Buffer<char> buffer(1024);
	Poco::MemoryOutputStream ostr(buffer.begin(), static_cast<std::streamsize>(buffer.size()));
	DeflatingOutputStream deflater(ostr, -10, DeflatingStreamBuf::BEST_SPEED);
	std::string data(36828, 'x');
	deflater << data;
	deflater.close();
	Poco::MemoryInputStream istr(buffer.begin(), ostr.charsWritten());
	InflatingInputStream inflater(istr, -10);
	std::string data2;
	inflater >> data2;
	assertTrue (data2 == data);
}


void ZLibTest::testInflatePreservesTrailingData()
{
	const std::string prefix = compress("payload", DeflatingStreamBuf::STREAM_ZLIB) + '!';
	// Exercise both a short final read and a full read with more data still in the source.
	for (int size: {1, 65536})
	{
		const std::string trailer(size, 'x');
		std::istringstream source(prefix + trailer);
		{
			InflatingInputStream inflater(source);
			std::string data;
			StreamCopier::copyToString(inflater, data);
			assertTrue (data == "payload");
			assertTrue (source.get() == '!');
		}
		std::string remaining;
		StreamCopier::copyToString(source, remaining);
		assertTrue (remaining == trailer);
	}
}


void ZLibTest::testInflateResetOnNonSeekableSource()
{
	const std::string second(65536, 'x');
	std::stringstream buffer;
	buffer << compress("first", DeflatingStreamBuf::STREAM_ZLIB);
	// Store the second member uncompressed so it spans several input buffer reads.
	DeflatingOutputStream deflater(buffer, DeflatingStreamBuf::STREAM_ZLIB, DeflatingStreamBuf::NO_COMPRESSION);
	deflater << second;
	deflater.close();

	Poco::CountingInputStream source(buffer);
	InflatingInputStream inflater(source);
	std::string data;
	StreamCopier::copyToString(inflater, data);
	assertTrue (data == "first");
	assertTrue (source.good());

	inflater.reset();
	data.clear();
	StreamCopier::copyToString(inflater, data);
	assertTrue (data == second);
}


#if defined(POCO_OS_FAMILY_WINDOWS) || defined(POCO_OS_FAMILY_UNIX)
void ZLibTest::testInflateFromPipeFileStream()
{
	Poco::FileInputStream source;
	Poco::FileOutputStream sink;
	std::array<Poco::FileIOS::NativeHandle, 2> handles;
#if defined(POCO_OS_FAMILY_WINDOWS)
	assertTrue (::CreatePipe(&handles[0], &handles[1], nullptr, 0) != 0);
#else
	assertTrue (::pipe(handles.data()) == 0);
#endif
	source.openHandle(handles[0], std::ios::in);
	sink.openHandle(handles[1], std::ios::out);
	sink << compress("first", DeflatingStreamBuf::STREAM_ZLIB) << compress("second", DeflatingStreamBuf::STREAM_ZLIB);
	sink.close();

	// Both members are in the file buffer. A failed seek on the pipe must preserve them.
	assertTrue (source.peek() != std::char_traits<char>::eof());
	std::istream probe(source.rdbuf());
	probe.seekg(0, std::ios::cur);
	assertTrue (probe.fail());
	probe.clear();
	probe.seekg(0);
	assertTrue (probe.fail());

	InflatingInputStream inflater(source);
	std::string data;
	StreamCopier::copyToString(inflater, data);
	assertTrue (data == "first");
	inflater.reset();
	data.clear();
	StreamCopier::copyToString(inflater, data);
	assertTrue (data == "second");
}
#endif


void ZLibTest::testInflateResetReusesBufferedInput()
{
	const std::string member = compress("member", DeflatingStreamBuf::STREAM_ZLIB);
	constexpr int MEMBER_COUNT = 16;
	std::string compressed;
	for (int i = 0; i < MEMBER_COUNT; ++i) compressed += member;
	ReadCountingBuffer buffer(compressed + '!');
	std::istream source(&buffer);
	InflatingInputStream inflater(source);
	for (int i = 0; i < MEMBER_COUNT; ++i)
	{
		if (i > 0) inflater.reset();
		std::string data;
		StreamCopier::copyToString(inflater, data);
		assertTrue (data == "member");
	}
	assertEqual (0, inflater.close());
	assertTrue (source.get() == '!');
	assertEqual (0, inflater.close());
	assertTrue (source.get() == std::char_traits<char>::eof());
	// After the first reset selects the next member, the remaining bytes fit in one read.
	assertTrue (buffer.bytesRead() <= 2 * static_cast<std::streamsize>(compressed.size() + 1));
}


void ZLibTest::testInflateCloseBeforeNormalEnd()
{
	const std::string first = compress("1", DeflatingStreamBuf::STREAM_ZLIB);
	for (bool damaged: {false, true})
	{
		std::string second = compress(std::string(8192, 'x'), DeflatingStreamBuf::STREAM_ZLIB);
		if (damaged) second.back() ^= 1; // Adler-32 mismatch
		std::istringstream source(first + second + std::string(65536, '!'));
		InflatingInputStream inflater(source);
		assertTrue (inflater.get() == '1');
		assertTrue (inflater.get() == std::char_traits<char>::eof());
		inflater.reset();

		if (damaged)
			assertTrue (readFails(inflater));
		else
			assertTrue (inflater.get() == 'x'); // leave more output in the inflater's buffer

		const std::streampos pos = source.tellg();
		assertTrue (pos > 0);
		assertEqual (0, inflater.close());
		assertTrue (source.tellg() == pos);
		inflater.clear();
		assertTrue (inflater.get() == std::char_traits<char>::eof());
	}
}


void ZLibTest::testGzipPreservesTrailingFileData()
{
	Poco::TemporaryFile file;
	{
		Poco::FileOutputStream output(file.path());
		output << compress("payload", DeflatingStreamBuf::STREAM_GZIP) << '!';
	}
	Poco::FileInputStream source(file.path());
	{
		InflatingInputStream inflater(source, InflatingStreamBuf::STREAM_GZIP);
		std::string data;
		StreamCopier::copyToString(inflater, data);
		assertTrue (data == "payload");
	}
	assertTrue (source.get() == '!');
}


void ZLibTest::testGzip1()
{
	std::stringstream buffer;
	DeflatingOutputStream deflater(buffer, DeflatingStreamBuf::STREAM_GZIP);
	deflater << "abcdefabcdefabcdefabcdefabcdefabcdef" << std::endl;
	deflater << "abcdefabcdefabcdefabcdefabcdefabcdef" << std::endl;
	deflater.close();
	InflatingInputStream inflater(buffer, InflatingStreamBuf::STREAM_GZIP);
	std::string data;
	inflater >> data;
	assertTrue (data == "abcdefabcdefabcdefabcdefabcdefabcdef");
	inflater >> data;
	assertTrue (data == "abcdefabcdefabcdefabcdefabcdefabcdef");
}


void ZLibTest::testGzip2()
{
	// created with gzip ("Hello, world!"):
	const unsigned char gzdata[] =
	{
		0x1f, 0x8b, 0x08, 0x08, 0xb0, 0x73, 0xd0, 0x41, 0x00, 0x03, 0x68, 0x77, 0x00, 0xf3, 0x48, 0xcd,
		0xc9, 0xc9, 0xd7, 0x51, 0x28, 0xcf, 0x2f, 0xca, 0x49, 0x51, 0xe4, 0x02, 0x00, 0x18, 0xa7, 0x55,
		0x7b, 0x0e, 0x00, 0x00, 0x00, 0x00
	};

	std::string gzstr(reinterpret_cast<const char*>(gzdata), sizeof(gzdata));
	std::istringstream istr(gzstr);
	InflatingInputStream inflater(istr, InflatingStreamBuf::STREAM_GZIP);
	std::string data;
	inflater >> data;
	assertTrue (data == "Hello,");
	inflater >> data;
	assertTrue (data == "world!");
}


void ZLibTest::testGzip3()
{
	std::stringstream buffer;
	DeflatingOutputStream deflater1(buffer, DeflatingStreamBuf::STREAM_GZIP);
	deflater1 << "abcdefabcdefabcdefabcdefabcdefabcdef" << std::endl;
	deflater1 << "abcdefabcdefabcdefabcdefabcdefabcdef" << std::endl;
	deflater1.close();
	DeflatingOutputStream deflater2(buffer, DeflatingStreamBuf::STREAM_GZIP);
	deflater2 << "bcdefabcdefabcdefabcdefabcdefabcdefa" << std::endl;
	deflater2 << "bcdefabcdefabcdefabcdefabcdefabcdefa" << std::endl;
	deflater2.close();
	InflatingInputStream inflater(buffer, InflatingStreamBuf::STREAM_GZIP);
	std::string data;
	inflater >> data;
	assertTrue (data == "abcdefabcdefabcdefabcdefabcdefabcdef");
	inflater >> data;
	assertTrue (data == "abcdefabcdefabcdefabcdefabcdefabcdef");
	data.clear();
	inflater >> data;
	assertTrue (data.empty());
	assertTrue (inflater.eof());
	inflater.reset();
	inflater >> data;
	assertTrue (data == "bcdefabcdefabcdefabcdefabcdefabcdefa");
	inflater >> data;
	assertTrue (data == "bcdefabcdefabcdefabcdefabcdefabcdefa");
}


void ZLibTest::testInflateResetAfterError()
{
	// a header followed by an invalid deflate block
	struct
	{
		InflatingStreamBuf::StreamType inflateType;
		DeflatingStreamBuf::StreamType deflateType;
		std::string corrupt;
	} cases[] =
	{
		{InflatingStreamBuf::STREAM_ZLIB, DeflatingStreamBuf::STREAM_ZLIB, std::string("\x78\x9c\xff\xff\xff\xff\xff\xff\xff\xff", 10)},
		{InflatingStreamBuf::STREAM_GZIP, DeflatingStreamBuf::STREAM_GZIP, std::string("\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\x03\xff\xff\xff\xff\xff\xff\xff\xff", 18)}
	};
	for (const auto& c: cases)
	{
		std::stringstream buffer;
		buffer << c.corrupt;
		InflatingInputStream inflater(buffer, c.inflateType);
		assertTrue (readFails(inflater));

		// the underlying stream is now positioned at the start of a valid stream
		buffer.clear();
		buffer << compress("abcdefabcdefabcdefabcdefabcdefabcdef\n", c.deflateType);

		// a retried read fails again without consuming the next stream
		inflater.clear();
		assertTrue (readFails(inflater));
		assertTrue (buffer.tellg() == static_cast<std::streamoff>(c.corrupt.size()));

		inflater.reset();
		std::string data;
		inflater >> data;
		assertTrue (data == "abcdefabcdefabcdefabcdefabcdefabcdef");
	}
}


void ZLibTest::testInflateResetAfterTrailerError()
{
	// two concatenated streams, the first one with a damaged checksum or length in its trailer
	struct
	{
		InflatingStreamBuf::StreamType inflateType;
		DeflatingStreamBuf::StreamType deflateType;
		std::size_t damaged; // offset of the damaged byte from the end of the first stream
	} cases[] =
	{
		{InflatingStreamBuf::STREAM_ZLIB, DeflatingStreamBuf::STREAM_ZLIB, 1}, // Adler-32
		{InflatingStreamBuf::STREAM_GZIP, DeflatingStreamBuf::STREAM_GZIP, 8}, // CRC-32
		{InflatingStreamBuf::STREAM_GZIP, DeflatingStreamBuf::STREAM_GZIP, 1}  // ISIZE
	};
	for (const auto& c: cases)
	{
		std::string first = compress("first\n", c.deflateType);
		first[first.size() - c.damaged] ^= 0x01;
		std::stringstream buffer(first + compress("second\n", c.deflateType));
		InflatingInputStream inflater(buffer, c.inflateType);
		assertTrue (readFails(inflater));

		inflater.reset();
		std::string data;
		inflater >> data;
		assertTrue (data == "second");
		data.clear();
		inflater >> data;
		assertTrue (data.empty());
		assertTrue (inflater.eof());
	}

	// a gzip stream with a damaged CRC-32 whose length field straddles the end of the
	// first 32768-byte read from the underlying stream, inflated with header auto-detection
	const std::size_t size = 32768 + 2; // the last 2 bytes of the length field are not in the first read
	std::string first = compress("first\n", DeflatingStreamBuf::STREAM_GZIP);
	const std::size_t extraLength = size - first.size() - 2; // XLEN takes 2 bytes
	first[3] |= 0x04; // FEXTRA
	first.insert(10, std::string(1, static_cast<char>(extraLength & 0xFF)) + static_cast<char>(extraLength >> 8) + std::string(extraLength, '\0'));
	assertTrue (first.size() == size);
	first[first.size() - 8] ^= 0x01;
	std::stringstream buffer(first + compress("second\n", DeflatingStreamBuf::STREAM_GZIP));
	InflatingInputStream inflater(buffer, 15 + 32);
	assertTrue (readFails(inflater));

	inflater.reset();
	std::string data;
	inflater >> data;
	assertTrue (data == "second");
}


void ZLibTest::testInflateResetAfterPartialRead()
{
	const std::string random = incompressible(50000); // larger than the input buffer
	const struct
	{
		InflatingStreamBuf::StreamType inflateType;
		DeflatingStreamBuf::StreamType deflateType;
	} types[] =
	{
		{InflatingStreamBuf::STREAM_ZLIB, DeflatingStreamBuf::STREAM_ZLIB},
		{InflatingStreamBuf::STREAM_GZIP, DeflatingStreamBuf::STREAM_GZIP}
	};
	const struct
	{
		std::string first;
		std::size_t read;
	} cases[] =
	{
		{std::string(40000, 'x'), 1},
		{std::string(40000, 'x'), 40000 - 500},
		{std::string(40000, 'x'), 40000 - 10}, // zlib has reached the end of the stream
		{"first-a first-b\n", 7},              // zlib has reached the end of the stream
		{random, 1}
	};
	for (const auto& t: types)
	{
		for (const auto& c: cases)
		{
			std::stringstream buffer(compress(c.first, t.deflateType) + compress(random, t.deflateType) + '!');
			InflatingInputStream inflater(buffer, t.inflateType);
			std::string data(c.read, '\0');
			inflater.read(&data[0], static_cast<std::streamsize>(data.size()));
			assertTrue (data == c.first.substr(0, c.read));

			inflater.reset();
			data.clear();
			StreamCopier::copyToString(inflater, data);
			assertTrue (data == random);
			assertEqual (0, inflater.close());
			assertTrue (buffer.get() == '!');
		}
	}

	// Skipping an unfinished member keeps the next member buffered until close().
	const std::string compressed =
		compress(std::string(40000, 'x'), DeflatingStreamBuf::STREAM_ZLIB) +
		compress("second\n", DeflatingStreamBuf::STREAM_ZLIB);
	ReadCountingBuffer counted(compressed + '!');
	std::istream source(&counted);
	InflatingInputStream inflater(source);
	assertTrue (inflater.get() == 'x');
	inflater.reset();
	std::string data;
	StreamCopier::copyToString(inflater, data);
	assertTrue (data == "second\n");
	assertEqual (0, inflater.close());
	assertTrue (source.get() == '!');
	assertEqual (static_cast<std::streamsize>(compressed.size() + 1), counted.bytesRead());
}


void ZLibTest::testInflateCloseAfterReset()
{
	// close() right after reset() returns the input read ahead to the source
	const std::string second = compress("second\n", DeflatingStreamBuf::STREAM_ZLIB);
	std::stringstream buffer(compress(std::string(40000, 'x'), DeflatingStreamBuf::STREAM_ZLIB) + second + '!');
	InflatingInputStream inflater(buffer);
	assertTrue (inflater.get() == 'x');
	inflater.reset();
	assertEqual (0, inflater.close());
	std::string data;
	StreamCopier::copyToString(buffer, data);
	assertTrue (data == second + '!');
}


void ZLibTest::testInflateResetUnreadData()
{
	std::stringstream buffer(
		compress("first-a first-b\n", DeflatingStreamBuf::STREAM_ZLIB) +
		compress("second\n", DeflatingStreamBuf::STREAM_ZLIB));
	InflatingInputStream inflater(buffer);
	std::string data;
	inflater >> data;
	assertTrue (data == "first-a");

	inflater.reset();
	data.clear();
	inflater >> data;
	assertTrue (data == "second");
	data.clear();
	inflater >> data;
	assertTrue (data.empty());
	assertTrue (inflater.eof());
}


void ZLibTest::testInflateResetBeforeRead()
{
	// a stream of which nothing has been read is not skipped
	std::stringstream buffer(
		compress("first\n", DeflatingStreamBuf::STREAM_ZLIB) +
		compress("second\n", DeflatingStreamBuf::STREAM_ZLIB));
	InflatingInputStream inflater(buffer);
	inflater.reset();
	std::string data;
	inflater >> data;
	assertTrue (data == "first");

	inflater.reset();
	inflater.reset();
	data.clear();
	inflater >> data;
	assertTrue (data == "second");
}


void ZLibTest::testInflateResetDamagedRest()
{
	const std::string valid = compress("second\n", DeflatingStreamBuf::STREAM_ZLIB);

	// the checksum in the trailer is damaged: reset() throws, and the next stream follows
	std::string first = compress(std::string(40000, 'x'), DeflatingStreamBuf::STREAM_ZLIB);
	first[first.size() - 1] ^= 0x01;
	std::stringstream buffer(first + valid);
	InflatingInputStream inflater(buffer);
	char c = 0;
	inflater.get(c);
	assertTrue (c == 'x');
	try
	{
		inflater.reset();
		fail("reset() must report the damaged trailer");
	}
	catch (Poco::IOException&)
	{
	}
	inflater.reset();
	std::string data;
	inflater >> data;
	assertTrue (data == "second");

	// the stream is truncated: reset() throws, and the next stream is read from the underlying stream
	std::stringstream truncated;
	truncated << first.substr(0, first.size() - 10);
	InflatingInputStream inflater2(truncated);
	inflater2.get(c);
	assertTrue (c == 'x');
	try
	{
		inflater2.reset();
		fail("reset() must report the missing rest");
	}
	catch (Poco::IOException&)
	{
	}
	truncated.clear();
	truncated << valid;
	inflater2.reset();
	data.clear();
	inflater2 >> data;
	assertTrue (data == "second");

	// a read has reached the end of the truncated stream before reset()
	std::stringstream truncated3;
	truncated3 << first.substr(0, first.size() - 10);
	InflatingInputStream inflater3(truncated3);
	assertTrue (readFails(inflater3) || inflater3.eof());
	truncated3.clear();
	truncated3 << valid;
	inflater3.reset();
	data.clear();
	inflater3 >> data;
	assertTrue (data == "second");
}


void ZLibTest::testInflateResetSkipFailure()
{
	// The underlying stream throws while reset() skips the rest: with failbit in exceptions(), the
	// short read at its end throws. The exception is passed on, and reads fail until the next reset(),
	// which does not skip. The first stream is larger than the input buffer, so that reset() reads
	// from the underlying stream.
	const std::string first = compress(incompressible(50000), DeflatingStreamBuf::STREAM_ZLIB);
	std::stringstream source(first + compress("second\n", DeflatingStreamBuf::STREAM_ZLIB));
	InflatingInputStream inflater(source);
	assertTrue (inflater.get() != std::char_traits<char>::eof());
	source.exceptions(std::ios::failbit);
	bool thrown = false;
	try
	{
		inflater.reset();
	}
	catch (std::exception&)
	{
		thrown = true;
	}
	assertTrue (thrown);
	source.exceptions(std::ios::goodbit);
	source.clear();
	source.seekg(static_cast<std::streamoff>(first.size()));
	assertTrue (readFails(inflater));
	inflater.reset();
	std::string data;
	inflater >> data;
	assertTrue (data == "second");
}


void ZLibTest::testInflateResetTruncatedChecksum()
{
	// The checksum is incomplete, and a read of reset() uses up the input buffer just as it fills its
	// own buffer: the next read returns 0, and only the read after it reports the early end. This
	// depends on the buffer sizes of InflatingStreamBuf: the zlib header and two stored blocks fill the
	// input buffer, and the data that reset() skips fills a whole number of its reads.
	constexpr std::size_t inputBufferSize = 32768;
	constexpr std::size_t streamBufferSize = 1024;
	constexpr std::size_t putbackSize = 4;
	constexpr std::size_t zlibHeaderSize = 2;
	constexpr std::size_t blockHeaderSize = 5;
	constexpr std::size_t blockSize = (inputBufferSize - zlibHeaderSize - 2 * blockHeaderSize) / 2;
	constexpr std::size_t headSize = 3 * (streamBufferSize - putbackSize); // three reads before reset()
	static_assert((2 * blockSize - headSize) % streamBufferSize == 0);
	std::string stored("\x78\x01", zlibHeaderSize);
	stored += storedBlock(std::string(blockSize, 'a'), false);
	stored += storedBlock(std::string(blockSize, 'b'), true);
	stored += std::string("\x01\x02", 2); // 2 of the 4 bytes of the checksum
	std::stringstream truncated(stored);
	InflatingInputStream inflater(truncated);
	std::string head(headSize, '\0');
	inflater.read(head.data(), static_cast<std::streamsize>(head.size()));
	assertTrue (head == std::string(headSize, 'a'));
	try
	{
		inflater.reset();
		fail("reset() must report the incomplete checksum");
	}
	catch (Poco::IOException&)
	{
	}
}


void ZLibTest::testInflateResetAtEndOfInput()
{
	const std::string second = compress("second\n", DeflatingStreamBuf::STREAM_ZLIB);

	// a read stops at the end of the input before the end of the stream: reset() does not skip
	const std::string first = compress("first-a first-b\n", DeflatingStreamBuf::STREAM_ZLIB);
	std::stringstream buffer;
	buffer << first.substr(0, first.size() - 4);
	InflatingInputStream inflater(buffer);
	std::string data;
	inflater >> data;
	assertTrue (data == "first-a");
	buffer.clear();
	buffer << second;
	inflater.reset();
	data.clear();
	inflater >> data;
	assertTrue (data == "second");

	// more input arrives after a read has stopped at the end of the input: reset() skips the rest
	const std::string big = compress(std::string(40000, 'x'), DeflatingStreamBuf::STREAM_ZLIB);
	std::stringstream buffer2;
	buffer2 << big.substr(0, 3);
	InflatingInputStream inflater2(buffer2);
	assertTrue (inflater2.get() == std::char_traits<char>::eof());
	buffer2.clear();
	buffer2 << big.substr(3) << second;
	inflater2.clear();
	assertTrue (inflater2.get() == 'x');
	inflater2.reset();
	data.clear();
	inflater2 >> data;
	assertTrue (data == "second");
}


void ZLibTest::testInflateOutputReset()
{
	const std::string random = incompressible(5000);
	const std::string second = "abcdefabcdefabcdefabcdefabcdefabcdef\n";
	for (const auto& first: {std::string("short first text\n"), random})
	{
		for (const bool flush: {false, true})
		{
			std::stringstream buffer;
			InflatingOutputStream inflater(buffer);
			inflater << compress(first, DeflatingStreamBuf::STREAM_ZLIB);
			if (flush) inflater.flush();
			inflater.rdbuf()->reset();
			assertTrue (buffer.str() == first);
			inflater << compress(second, DeflatingStreamBuf::STREAM_ZLIB);
			inflater.flush();
			assertTrue (inflater.good());
			assertTrue (buffer.str() == first + second);
		}
	}

	std::stringstream buffer;
	InflatingOutputStream inflater(buffer);
	inflater << compress("short first text\n", DeflatingStreamBuf::STREAM_ZLIB);
	inflater.rdbuf()->reset();
	inflater.close();
	assertTrue (buffer.str() == "short first text\n");
}


void ZLibTest::testInflateOutputResetAfterError()
{
	const std::string second = "abcdefabcdefabcdefabcdefabcdefabcdef\n";
	std::stringstream buffer;
	InflatingOutputStream inflater(buffer);
	inflater << "not a zlib stream";
	inflater.flush();
	assertTrue (inflater.bad());

	inflater.clear();
	inflater.rdbuf()->reset();
	inflater << compress(second, DeflatingStreamBuf::STREAM_ZLIB);
	inflater.flush();
	assertTrue (inflater.good());
	assertTrue (buffer.str() == second);

	// the error occurs when reset() inflates the pending data
	inflater.rdbuf()->reset();
	inflater << "not a zlib stream";
	try
	{
		inflater.rdbuf()->reset();
		fail("must throw");
	}
	catch (Poco::IOException&)
	{
	}
	inflater.rdbuf()->reset();
	inflater << compress(second, DeflatingStreamBuf::STREAM_ZLIB);
	inflater.flush();
	assertTrue (inflater.good());
	assertTrue (buffer.str() == second + second);
}


void ZLibTest::testInflateOutputIncomplete()
{
	// reset() and close() report an incomplete stream; close() detaches the output stream also when it throws
	const std::string compressed = compress("abcdefabcdefabcdefabcdefabcdefabcdef\n", DeflatingStreamBuf::STREAM_ZLIB);
	const std::string incomplete = compressed.substr(0, compressed.size() - 2);
	std::stringstream buffer;
	InflatingOutputStream inflater(buffer);
	inflater << incomplete;
	try
	{
		inflater.rdbuf()->reset();
		fail("reset() must report the incomplete stream");
	}
	catch (Poco::IOException&)
	{
	}
	inflater.rdbuf()->reset();
	inflater << incomplete;
	try
	{
		inflater.close();
		fail("close() must report the incomplete stream");
	}
	catch (Poco::IOException&)
	{
	}
	assertEqual (0, inflater.close());
}


void ZLibTest::testInflateOutputFlushFailure()
{
	const std::string compressed = compress("abcdefabcdefabcdefabcdefabcdefabcdef\n", DeflatingStreamBuf::STREAM_ZLIB);

	// flushing the output stream fails: reset() throws, and the next reset() succeeds
	std::stringstream buffer;
	InflatingOutputStream inflater(buffer);
	inflater << compressed;
	inflater.flush();
	buffer.setstate(std::ios::badbit);
	try
	{
		inflater.rdbuf()->reset();
		fail("reset() must report the failed flush");
	}
	catch (Poco::IOException&)
	{
	}
	inflater.rdbuf()->reset();

	// flushing the output stream throws: reset() passes the exception on, and the next reset() succeeds
	FailingSyncBuffer failingSync;
	std::ostream target(&failingSync);
	target.exceptions(std::ios::badbit);
	InflatingOutputStream inflater2(target);
	inflater2 << compressed;
	bool thrown = false;
	try
	{
		inflater2.rdbuf()->reset();
	}
	catch (std::exception&)
	{
		thrown = true;
	}
	assertTrue (thrown);
	inflater2.rdbuf()->reset();
}


void ZLibTest::testInflateOutputWriteAfterError()
{
	// after a failed write, writes fail until reset(), and the pending data is not inflated again
	const std::string text = "abcdefabcdefabcdefabcdefabcdefabcdef\n";
	std::stringstream buffer;
	buffer.setstate(std::ios::badbit);
	InflatingOutputStream inflater(buffer);
	inflater << compress(text, DeflatingStreamBuf::STREAM_ZLIB);
	inflater.flush();
	assertTrue (inflater.bad());
	buffer.clear();
	inflater.clear();
	inflater.flush();
	assertTrue (inflater.bad());

	inflater.clear();
	inflater.rdbuf()->reset();
	inflater << compress(text, DeflatingStreamBuf::STREAM_ZLIB);
	inflater.flush();
	assertTrue (inflater.good());
	assertTrue (buffer.str() == text);
}


void ZLibTest::testInflateOutputPendingOutput()
{
	// The input ends when the output buffer of 32768 bytes is full and two bytes of the last match are
	// pending: 262 + 126 * 258 = 32770 bytes. The stream ends with the byte that holds the last match.
	const std::string stream = fixedHuffmanMatches(262, 126, true);
	std::stringstream buffer;
	InflatingOutputStream inflater(buffer, -15);
	inflater.write(stream.data(), static_cast<std::streamsize>(stream.size()));
	assertEqual (0, inflater.close());
	assertTrue (buffer.str() == std::string(32770, 'a'));

	std::stringstream source(stream);
	InflatingInputStream inflater2(source, -15);
	std::string data;
	StreamCopier::copyToString(inflater2, data);
	assertTrue (data == std::string(32770, 'a'));

	// the input written before flush() ends with a block that fills the output buffer: 260 + 126 * 258 = 32768
	std::stringstream buffer2;
	InflatingOutputStream inflater3(buffer2, -15);
	inflater3 << fixedHuffmanMatches(260, 126, false);
	inflater3.flush();
	assertTrue (inflater3.good());
	inflater3 << storedBlock("", true);
	assertEqual (0, inflater3.close());
	assertTrue (buffer2.str() == std::string(32768, 'a'));
}


void ZLibTest::setUp()
{
}


void ZLibTest::tearDown()
{
}


CppUnit::Test* ZLibTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ZLibTest");

	CppUnit_addTest(pSuite, ZLibTest, testDeflate1);
	CppUnit_addTest(pSuite, ZLibTest, testDeflate2);
	CppUnit_addTest(pSuite, ZLibTest, testDeflate3);
	CppUnit_addTest(pSuite, ZLibTest, testDeflate4);
	CppUnit_addTest(pSuite, ZLibTest, testInflatePreservesTrailingData);
	CppUnit_addTest(pSuite, ZLibTest, testInflateResetOnNonSeekableSource);
#if defined(POCO_OS_FAMILY_WINDOWS) || defined(POCO_OS_FAMILY_UNIX)
	CppUnit_addTest(pSuite, ZLibTest, testInflateFromPipeFileStream);
#endif
	CppUnit_addTest(pSuite, ZLibTest, testInflateResetReusesBufferedInput);
	CppUnit_addTest(pSuite, ZLibTest, testInflateCloseBeforeNormalEnd);
	CppUnit_addTest(pSuite, ZLibTest, testGzipPreservesTrailingFileData);
	CppUnit_addTest(pSuite, ZLibTest, testGzip1);
	CppUnit_addTest(pSuite, ZLibTest, testGzip2);
	CppUnit_addTest(pSuite, ZLibTest, testGzip3);
	CppUnit_addTest(pSuite, ZLibTest, testInflateResetAfterError);
	CppUnit_addTest(pSuite, ZLibTest, testInflateResetAfterTrailerError);
	CppUnit_addTest(pSuite, ZLibTest, testInflateResetAfterPartialRead);
	CppUnit_addTest(pSuite, ZLibTest, testInflateCloseAfterReset);
	CppUnit_addTest(pSuite, ZLibTest, testInflateResetUnreadData);
	CppUnit_addTest(pSuite, ZLibTest, testInflateResetBeforeRead);
	CppUnit_addTest(pSuite, ZLibTest, testInflateResetDamagedRest);
	CppUnit_addTest(pSuite, ZLibTest, testInflateResetSkipFailure);
	CppUnit_addTest(pSuite, ZLibTest, testInflateResetTruncatedChecksum);
	CppUnit_addTest(pSuite, ZLibTest, testInflateResetAtEndOfInput);
	CppUnit_addTest(pSuite, ZLibTest, testInflateOutputReset);
	CppUnit_addTest(pSuite, ZLibTest, testInflateOutputResetAfterError);
	CppUnit_addTest(pSuite, ZLibTest, testInflateOutputIncomplete);
	CppUnit_addTest(pSuite, ZLibTest, testInflateOutputFlushFailure);
	CppUnit_addTest(pSuite, ZLibTest, testInflateOutputWriteAfterError);
	CppUnit_addTest(pSuite, ZLibTest, testInflateOutputPendingOutput);

	return pSuite;
}
