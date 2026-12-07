//
// HexBinaryTest.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "HexBinaryTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/HexBinaryEncoder.h"
#include "Poco/HexBinaryDecoder.h"
#include "Poco/Exception.h"
#include "Poco/StreamCopier.h"
#include <algorithm>
#include <iterator>
#include <sstream>
#include <streambuf>
#include <random>


using Poco::HexBinaryEncoder;
using Poco::HexBinaryDecoder;
using Poco::DataFormatException;


namespace
{
        constexpr std::size_t MAX_RANDOM_DATA_SIZE = 300;
        constexpr unsigned int MAX_RANDOM_BYTE_VALUE = 0xFF;
        constexpr std::mt19937::result_type HEX_BINARY_RANDOM_SEED = 0x4815587;
	constexpr std::mt19937::result_type HEX_BINARY_LARGE_INPUT_SEED = 0x4815588;

	constexpr std::size_t DECODER_BLOCK_SIZE = 4096;
		/// Maximum number of characters that the stream decoder reads as one block.

	std::string decode(const std::string& encoded)
		/// Returns the decoded data, or the message of the DataFormatException thrown.
	{
		std::istringstream istr(encoded);
		HexBinaryDecoder decoder(istr);
		decoder.exceptions(std::ios::badbit);
		std::string result;
		try
		{
			Poco::StreamCopier::copyToString(decoder, result);
		}
		catch (DataFormatException& exc)
		{
			// A build with ENABLE_TRACE appends a stack trace after a line break.
			const std::string& msg = exc.message();
			return "exception: " + msg.substr(0, msg.find('\n'));
		}
		return result;
	}


	class ThrowingSink: public std::streambuf
		/// A sink that throws from overflow() and xsputn() while it is armed,
		/// and stores the characters it gets otherwise.
	{
	public:
		void arm(bool armed)
		{
			_armed = armed;
		}

		[[nodiscard]] const std::string& str() const
		{
			return _output;
		}

	protected:
		int_type overflow(int_type c) override
		{
			if (_armed) throw Poco::IOException("sink failed");
			if (!traits_type::eq_int_type(c, traits_type::eof())) _output.push_back(traits_type::to_char_type(c));
			return traits_type::not_eof(c);
		}

		std::streamsize xsputn(const char* data, std::streamsize count) override
		{
			if (_armed) throw Poco::IOException("sink failed");
			_output.append(data, static_cast<std::size_t>(count));
			return count;
		}

	private:
		bool _armed = true;
		std::string _output;
	};


	class PieceSource: public std::streambuf
		/// A source that delivers its input in pieces of PIECE_SIZE characters
		/// and counts the underflow() calls that ask for the next piece.
	{
	public:
		explicit PieceSource(const std::string& input): _input(input)
		{
			setg(_piece, _piece, _piece);
		}

		[[nodiscard]] int underflows() const
		{
			return _underflows;
		}

	protected:
		int_type underflow() override
		{
			++_underflows;
			if (_next == _input.size()) return traits_type::eof();
			const std::size_t size = std::min(PIECE_SIZE, _input.size() - _next);
			_input.copy(_piece, size, _next);
			_next += size;
			setg(_piece, _piece, _piece + size);
			return traits_type::to_int_type(_piece[0]);
		}

	private:
		static constexpr std::size_t PIECE_SIZE = 16;

		std::string _input;
		std::size_t _next = 0;
		char _piece[PIECE_SIZE] = {};
		int _underflows = 0;
	};


	std::string encode(const std::string& data, int lineLength)
		/// Returns data encoded with lines of lineLength characters.
	{
		std::ostringstream ostr;
		HexBinaryEncoder encoder(ostr);
		encoder.rdbuf()->setLineLength(lineLength);
		encoder.write(data.data(), static_cast<std::streamsize>(data.size()));
		encoder.close();
		return ostr.str();
	}


	std::string testData(std::size_t size)
		/// Returns size bytes of varying values.
	{
		std::string data;
		for (std::size_t i = 0; i < size; ++i)
		{
			data += static_cast<char>(i * 37 + 11);
		}
		return data;
	}


	std::string unread(std::istream& source)
		/// Returns the characters that the decoder has left in source.
	{
		return std::string(std::istreambuf_iterator<char>(source), std::istreambuf_iterator<char>());
	}


	std::string messageOf(const DataFormatException& exc)
		/// Returns the message of exc without the stack trace that a build
		/// with ENABLE_TRACE appends after a line break.
	{
		return exc.message().substr(0, exc.message().find('\n'));
	}


	std::string readWithGet(std::istream& decoder)
		/// Reads decoder to the end with get(), and returns the message of the
		/// DataFormatException thrown.
	{
		try
		{
			while (decoder.get() != std::char_traits<char>::eof())
			{
			}
		}
		catch (DataFormatException& exc)
		{
			return messageOf(exc);
		}
		return "no exception";
	}


	std::string readWithRead(std::istream& decoder, std::streamsize count)
		/// Reads count bytes from decoder with one read(), and returns the
		/// message of the DataFormatException thrown.
	{
		std::string buffer(static_cast<std::size_t>(count), '\0');
		try
		{
			decoder.read(buffer.data(), count);
		}
		catch (DataFormatException& exc)
		{
			return messageOf(exc);
		}
		return "no exception";
	}


	std::string withSpaces(std::string encoded)
		/// Returns encoded with spaces at the positions around the end of the
		/// first block of the stream decoder and at the end of the second block.
	{
		const std::size_t positions[] = {DECODER_BLOCK_SIZE - 1, DECODER_BLOCK_SIZE, DECODER_BLOCK_SIZE + 1, 2 * DECODER_BLOCK_SIZE};
		for (const std::size_t pos: positions)
		{
			encoded.insert(pos, 1, ' ');
		}
		return encoded;
	}


	std::string decodeWithRead(std::streambuf& source, std::streamsize count)
		/// Decodes source with read() calls of count bytes until a read()
		/// returns fewer bytes, and returns the bytes read.
	{
		std::istream istr(&source);
		HexBinaryDecoder decoder(istr);
		std::string result;
		std::string buffer(static_cast<std::size_t>(count), '\0');
		do
		{
			decoder.read(buffer.data(), count);
			result.append(buffer, 0, static_cast<std::size_t>(decoder.gcount()));
		}
		while (decoder.gcount() == count);
		return result;
	}


	std::string decodeWithGet(std::streambuf& source)
		/// Decodes source with get() until the end, and returns the bytes read.
	{
		std::istream istr(&source);
		HexBinaryDecoder decoder(istr);
		std::string result;
		for (int c = decoder.get(); c != std::char_traits<char>::eof(); c = decoder.get())
		{
			result += static_cast<char>(c);
		}
		return result;
	}


	class CountingSink: public std::streambuf
		/// A sink that accepts every character and counts the characters
		/// and the line feeds it gets.
	{
	public:
		[[nodiscard]] Poco::UInt64 characters() const
		{
			return _characters;
		}

		[[nodiscard]] Poco::UInt64 lineFeeds() const
		{
			return _lineFeeds;
		}

	protected:
		int_type overflow(int_type c) override
		{
			if (!traits_type::eq_int_type(c, traits_type::eof()))
			{
				++_characters;
				if (traits_type::to_char_type(c) == '\n') ++_lineFeeds;
			}
			return traits_type::not_eof(c);
		}

		std::streamsize xsputn(const char* data, std::streamsize count) override
		{
			_characters += static_cast<Poco::UInt64>(count);
			_lineFeeds += static_cast<Poco::UInt64>(std::count(data, data + count, '\n'));
			return count;
		}

	private:
		Poco::UInt64 _characters = 0;
		Poco::UInt64 _lineFeeds = 0;
	};
}


HexBinaryTest::HexBinaryTest(const std::string& name): CppUnit::TestCase(name)
{
}


HexBinaryTest::~HexBinaryTest()
{
}



class LimitedWriteBuffer: public std::streambuf
{
public:
        explicit LimitedWriteBuffer(std::size_t limit): _limit(limit) {}

        [[nodiscard]] const std::string& str() const { return _output; }

protected:
        std::streamsize xsputn(const char* data, std::streamsize count) override
        {
                if (count <= 0 || _output.size() >= _limit) return 0;

                const std::size_t remaining = _limit - _output.size();
                const std::size_t accepted =
                        static_cast<std::size_t>(count) < remaining
                        ? static_cast<std::size_t>(count) : remaining;

                _output.append(data, accepted);
                return static_cast<std::streamsize>(accepted);
        }

        int_type overflow(int_type c = traits_type::eof()) override
        {
                if (traits_type::eq_int_type(c, traits_type::eof()))
                        return traits_type::not_eof(c);

                if (_output.size() >= _limit) return traits_type::eof();

                _output.push_back(traits_type::to_char_type(c));
                return c;
        }

        int sync() override { return 0; }

private:
        std::size_t _limit;
        std::string _output;
};

void HexBinaryTest::testEncoder()
{

        {
                // A partial hexadecimal byte must not be retried.
                LimitedWriteBuffer output(3);
                std::ostream sink(&output);

                const char input[] = {
                        static_cast<char>(0xAB),
                        static_cast<char>(0xCD)
                };

                {
                        HexBinaryEncoder encoder(sink);
                        encoder.rdbuf()->setLineLength(0);

                        assertEqual(
                                std::streamsize(1),
                                encoder.rdbuf()->sputn(input, 2)
                        );

                        assertEqual(std::string("abc"), output.str());
                        assertEqual(
                                std::streamsize(0),
                                encoder.rdbuf()->sputn(input, 2)
                        );
                        assertTrue(encoder.close() ==
                                std::char_traits<char>::eof());
                }

                assertEqual(std::string("abc"), output.str());
        }

        {
                // A failed single-character write must not be retried.
                LimitedWriteBuffer output(1);
                std::ostream sink(&output);

                {
                        HexBinaryEncoder encoder(sink);
                        encoder.put(static_cast<char>(0xAB));

                        assertTrue(encoder.bad());
                        assertTrue(encoder.close() ==
                                std::char_traits<char>::eof());
                }

                assertEqual(std::string("a"), output.str());
        }

	{
		std::ostringstream str;
		HexBinaryEncoder encoder(str);
		encoder << std::string("\00\01\02\03\04\05", 6);
		encoder.close();
		assertTrue (str.str() == "000102030405");
	}
	{
		std::ostringstream str;
		HexBinaryEncoder encoder(str);
		encoder << std::string("\00\01\02\03", 4);
		encoder.close();
		assertTrue (str.str() == "00010203");
	}
	{
		std::ostringstream str;
		HexBinaryEncoder encoder(str);
		encoder << "ABCDEF";
		encoder << char(0xaa) << char(0xbb);
		encoder.close();
		assertTrue (str.str() == "414243444546aabb");
	}
	{
		std::ostringstream str;
		HexBinaryEncoder encoder(str);
		encoder.rdbuf()->setUppercase();
		encoder << "ABCDEF";
		encoder << char(0xaa) << char(0xbb);
		encoder.close();
		assertTrue (str.str() == "414243444546AABB");
	}

        {
                // Exercise the bulk encoder across its 1024-byte chunk boundary.
                std::string src(1025, static_cast<char>(0xAB));
                std::ostringstream str;
                HexBinaryEncoder encoder(str);
                encoder.rdbuf()->setLineLength(0);
                encoder.write(src.data(), static_cast<std::streamsize>(src.size()));
                encoder.close();

                std::string expected;
                expected.reserve(src.size() * 2);
                for (std::size_t i = 0; i < src.size(); ++i)
                        expected += "ab";

                assertTrue(str.str() == expected);
        }
        {
                // Verify line wrapping in the bulk encoder.
                std::ostringstream str;
                HexBinaryEncoder encoder(str);
                encoder.rdbuf()->setLineLength(4);

                const char src[] = {
                        char(0x01), char(0x23), char(0x45), char(0x67)
                };

                encoder.write(src, sizeof(src));
                encoder.close();

                assertTrue(str.str() == "0123\n4567\n");
        }


        {
                // Test the in-memory Hex encoder.
                assertTrue(HexBinaryEncoder::encode(std::string_view()).empty());

                const std::string data("\x00\x01\xAB\xCD", 4);

                assertEqual(
                        std::string("0001abcd"),
                        HexBinaryEncoder::encode(data)
                );

                assertEqual(
                        std::string("0001ABCD"),
                        HexBinaryEncoder::encode(data, true)
                );

                // Test every possible byte value, including null bytes.
                std::string allBytes;
                for (int i = 0; i < 256; ++i)
                        allBytes += static_cast<char>(i);

                const std::string encoded = HexBinaryEncoder::encode(allBytes);
                assertEqual(std::size_t(512), encoded.size());
                assertEqual(allBytes, HexBinaryDecoder::decode(encoded));
        }


        {
                // Verify that bulk encoding honors uppercase mode.
                const std::string data("\x00\xab\xcd\xef\x12\x34", 6);

                std::ostringstream output;
                HexBinaryEncoder encoder(output);
                encoder.rdbuf()->setLineLength(0);
                encoder.rdbuf()->setUppercase();
                encoder.write(
                        data.data(),
                        static_cast<std::streamsize>(data.size())
                );
                encoder.close();

                assertTrue(output.str() == "00ABCDEF1234");
                assertTrue(
                        output.str() == HexBinaryEncoder::encode(data, true)
                );
        }

}


void HexBinaryTest::testDecoder()
{
	{
		std::istringstream istr("000102030405");
		HexBinaryDecoder decoder(istr);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == 4);
		assertTrue (decoder.good() && decoder.get() == 5);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("0001020304");
		HexBinaryDecoder decoder(istr);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == 4);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("0a0bcdef");
		HexBinaryDecoder decoder(istr);
		assertTrue (decoder.good() && decoder.get() == 0x0a);
		assertTrue (decoder.good() && decoder.get() == 0x0b);
		assertTrue (decoder.good() && decoder.get() == 0xcd);
		assertTrue (decoder.good() && decoder.get() == 0xef);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("0A0BCDEF");
		HexBinaryDecoder decoder(istr);
		assertTrue (decoder.good() && decoder.get() == 0x0a);
		assertTrue (decoder.good() && decoder.get() == 0x0b);
		assertTrue (decoder.good() && decoder.get() == 0xcd);
		assertTrue (decoder.good() && decoder.get() == 0xef);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("00 01 02 03");
		HexBinaryDecoder decoder(istr);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("414243444546");
		HexBinaryDecoder decoder(istr);
		std::string s;
		decoder >> s;
		assertTrue (s == "ABCDEF");
		assertTrue (decoder.eof());
		assertTrue (!decoder.fail());
	}
	{
		std::istringstream istr("4041\r\n4243\r\n4445");
		HexBinaryDecoder decoder(istr);
		std::string s;
		decoder >> s;
		assertTrue (s == "@ABCDE");
		assertTrue (decoder.eof());
		assertTrue (!decoder.fail());
	}
	{
		std::istringstream istr("AABB#CCDD");
		HexBinaryDecoder decoder(istr);
		std::string s;
		try
		{
			decoder >> s;
			assertTrue (decoder.bad());
		}
		catch (DataFormatException&)
		{
		}
		assertTrue (!decoder.eof());
	}
	{
		// istream::read() goes through xsgetn; badbit must be set
		// when a mid-read decoder error occurs.
		std::istringstream istr("AABB#CCDD");
		HexBinaryDecoder decoder(istr);
		char buf[16];
		try
		{
			decoder.read(buf, sizeof(buf));
			assertTrue (decoder.bad());
		}
		catch (DataFormatException&)
		{
		}
		assertTrue (!decoder.eof());
	}
	{
		// exceptions(badbit) opt-in must still rethrow the decoder
		// exception when the failure occurs mid-read via xsgetn.
		std::istringstream istr("AABB#CCDD");
		HexBinaryDecoder decoder(istr);
		decoder.exceptions(std::ios::badbit);
		char buf[16];
		bool threw = false;
		try
		{
			decoder.read(buf, sizeof(buf));
		}
		catch (DataFormatException&)
		{
			threw = true;
		}
		assertTrue (threw);
	}

        {
                // Test the in-memory Hex decoder.
                assertTrue(HexBinaryDecoder::decode(std::string_view()).empty());

                assertEqual(
                        std::string("ABCD"),
                        HexBinaryDecoder::decode("41424344")
                );

                assertEqual(
                        std::string("ABCD"),
                        HexBinaryDecoder::decode("41 42\r\n43\t44")
                );

                // Invalid characters must produce DataFormatException.
                bool invalidCaught = false;
                try
                {
                        (void) HexBinaryDecoder::decode("0g");
                }
                catch (const DataFormatException&)
                {
                        invalidCaught = true;
                }
                assertTrue(invalidCaught);

                // An odd number of hexadecimal digits must be rejected.
                bool oddLengthCaught = false;
                try
                {
                        (void) HexBinaryDecoder::decode("414");
                }
                catch (const DataFormatException&)
                {
                        oddLengthCaught = true;
                }
                assertTrue(oddLengthCaught);
        }

}


void HexBinaryTest::testEncodeDecode()
{
        {
                // Verify bulk decoding when a character is already pending from peek().
                std::istringstream istr("000102030405");
                HexBinaryDecoder decoder(istr);

                assertTrue(decoder.peek() == 0);

                char decoded[6];
                decoder.read(decoded, sizeof(decoded));

                assertTrue(decoder.gcount() == 6);
                assertTrue(
                        std::string(decoded, sizeof(decoded)) ==
                        std::string("\0\1\2\3\4\5", 6)
                );
        }

	{
		std::stringstream str;
		HexBinaryEncoder encoder(str);
		encoder << "The quick brown fox ";
		encoder << "jumped over the lazy dog.";
		encoder.close();
		HexBinaryDecoder decoder(str);
		std::string s;
		int c = decoder.get();
		while (c != -1) { s += char(c); c = decoder.get(); }
		assertTrue (s == "The quick brown fox jumped over the lazy dog.");
	}
	{
		std::string src;
		for (int i = 0; i < 255; ++i) src += char(i);
		std::stringstream str;
		HexBinaryEncoder encoder(str);
		encoder.write(src.data(), (std::streamsize) src.size());
		encoder.close();
		HexBinaryDecoder decoder(str);
		std::string s;
		int c = decoder.get();
		while (c != -1) { s += char(c); c = decoder.get(); }
		assertTrue (s == src);
	}

        {
                // Compare bulk and single-character operations for every
                // input size from 0 through 300 bytes.
                std::mt19937 rng(HEX_BINARY_RANDOM_SEED);

                for (std::size_t size = 0; size <= MAX_RANDOM_DATA_SIZE; ++size)
                {
                        std::string src(size, '\0');
                        for (char& c: src)
                                c = static_cast<char>(rng() & MAX_RANDOM_BYTE_VALUE);

                        // Bulk encoding using write().
                        std::ostringstream bulkOutput;
                        HexBinaryEncoder bulkEncoder(bulkOutput);
                        bulkEncoder.rdbuf()->setLineLength(0);
                        bulkEncoder.write(src.data(), static_cast<std::streamsize>(size));
                        bulkEncoder.close();

                        // Single-character encoding using put().
                        std::ostringstream singleOutput;
                        HexBinaryEncoder singleEncoder(singleOutput);
                        singleEncoder.rdbuf()->setLineLength(0);

                        for (char c: src)
                                singleEncoder.put(c);

                        singleEncoder.close();

                        assertTrue(bulkOutput.str() == singleOutput.str());

                        // Compare the in-memory functions with the stream implementations.
                        const std::string memoryEncoded = HexBinaryEncoder::encode(src);
                        assertTrue(memoryEncoded == bulkOutput.str());
                        assertTrue(HexBinaryDecoder::decode(memoryEncoded) == src);

                        // Bulk decoding using read().
                        std::istringstream bulkInput(bulkOutput.str());
                        HexBinaryDecoder bulkDecoder(bulkInput);

                        std::string bulkDecoded(size, '\0');

                        if (size > 0)
                                bulkDecoder.read(&bulkDecoded[0], static_cast<std::streamsize>(size));

                        assertTrue(bulkDecoder.gcount() == static_cast<std::streamsize>(size));
                        assertTrue(bulkDecoded == src);

                        // Single-character decoding using get().
                        std::istringstream singleInput(bulkOutput.str());
                        HexBinaryDecoder singleDecoder(singleInput);

                        std::string singleDecoded;

                        for (int c = singleDecoder.get(); c != std::char_traits<char>::eof();
                                c = singleDecoder.get())
                        {
                                singleDecoded += static_cast<char>(c);
                        }

                        assertTrue(singleDecoded == src);

                        // Mixed peek() and read().
                        if (size > 0)
                        {
                                std::istringstream mixedInput(bulkOutput.str());
                                HexBinaryDecoder mixedDecoder(mixedInput);

                                assertTrue(
                                        mixedDecoder.peek() ==
                                        static_cast<unsigned char>(src[0])
                                );

                                std::string mixedDecoded(size, '\0');
                                mixedDecoder.read(
                                        &mixedDecoded[0],
                                        static_cast<std::streamsize>(size)
                                );

                                assertTrue(
                                        mixedDecoder.gcount() == static_cast<std::streamsize>(size)
                                );
                                assertTrue(mixedDecoded == src);
                        }
                }
        }

}


void HexBinaryTest::testDecoderMalformed()
{
	assertEqual (std::string("AB"), decode("4142"));
	assertEqual (std::string("AB"), decode("41 42"));
	assertEqual (std::string("exception: invalid hex digit 'g' at position 1"), decode("0g"));
	assertEqual (std::string("exception: invalid hex digit 'z' at position 4"), decode("00 1z"));
	assertEqual (std::string("exception: odd number of hex digits"), decode("414"));
}


void HexBinaryTest::testEncoderSinkThrows()
{
	static constexpr int eof = std::char_traits<char>::eof();
	const std::string data(100, 'x');
	const auto size = static_cast<std::streamsize>(data.size());

	{
		// The sink throws while the byte from put() is written.
		ThrowingSink output;
		std::ostream sink(&output);
		HexBinaryEncoder encoder(sink);
		encoder.put('a');
		assertTrue(encoder.bad());

		output.arm(false);
		encoder.clear();
		encoder.write(data.data(), size);
		assertTrue(encoder.bad());
		assertTrue(encoder.close() == eof);
		assertTrue(output.str().empty());
	}

	{
		// The same, with the stream buffer written directly.
		ThrowingSink output;
		std::ostream sink(&output);
		HexBinaryEncoder encoder(sink);
		encoder.put('a');
		assertTrue(encoder.bad());

		output.arm(false);
		assertEqual(static_cast<std::streamsize>(0), encoder.rdbuf()->sputn(data.data(), size));
		assertTrue(encoder.close() == eof);
		assertTrue(output.str().empty());
	}

	{
		// The sink throws from the block output of write() after put() has succeeded.
		ThrowingSink output;
		output.arm(false);
		std::ostream sink(&output);
		HexBinaryEncoder encoder(sink);
		encoder.put('a');
		output.arm(true);
		encoder.write(data.data(), size);
		assertTrue(encoder.bad());

		output.arm(false);
		encoder.clear();
		assertTrue(encoder.close() == eof);
		assertEqual(std::string("61"), output.str());
	}
}


void HexBinaryTest::testDecoderSourceConsumption()
{
	static constexpr std::streamsize MAX_READ = 1000;
	const std::string encoded = encode(testData(100), 16);

	// read() consumes the same characters as get() for the same bytes.
	const std::streamsize counts[] = {1, 2, 3, 4, 5, 30, 31};
	for (const std::streamsize count: counts)
	{
		std::istringstream sourceGet(encoded);
		HexBinaryDecoder decoderGet(sourceGet);
		std::string bytesGet;
		for (std::streamsize i = 0; i < count; ++i)
		{
			bytesGet += static_cast<char>(decoderGet.get());
		}

		std::istringstream sourceRead(encoded);
		HexBinaryDecoder decoderRead(sourceRead);
		std::string bytesRead(static_cast<std::size_t>(count), '\0');
		decoderRead.read(bytesRead.data(), count);
		assertEqual(count, decoderRead.gcount());
		assertEqual(bytesGet, bytesRead);
		assertEqual(unread(sourceGet), unread(sourceRead));
	}

	{
		// After an invalid character, read() leaves the same characters in the source as get().
		std::string invalid = encoded;
		invalid.insert(40, 1, 'g');
		std::istringstream sourceGet(invalid);
		HexBinaryDecoder decoderGet(sourceGet);
		decoderGet.exceptions(std::ios::badbit);
		std::istringstream sourceRead(invalid);
		HexBinaryDecoder decoderRead(sourceRead);
		decoderRead.exceptions(std::ios::badbit);

		const std::string message = readWithGet(decoderGet);
		assertEqual(std::string("invalid hex digit 'g' at position 40"), message);
		assertEqual(message, readWithRead(decoderRead, MAX_READ));
		assertEqual(invalid.substr(41), unread(sourceGet));
		assertEqual(invalid.substr(41), unread(sourceRead));
	}

	{
		// read() does not ask the source for more input once the invalid character is buffered.
		const std::string valid = encode(testData(150), 0);
		const std::string input = valid.substr(0, 10) + 'g' + valid.substr(10, 200);
		PieceSource sourceGet(input);
		std::istream istrGet(&sourceGet);
		HexBinaryDecoder decoderGet(istrGet);
		decoderGet.exceptions(std::ios::badbit);
		PieceSource sourceRead(input);
		std::istream istrRead(&sourceRead);
		HexBinaryDecoder decoderRead(istrRead);
		decoderRead.exceptions(std::ios::badbit);

		const std::string message = readWithGet(decoderGet);
		assertEqual(std::string("invalid hex digit 'g' at position 10"), message);
		assertEqual(message, readWithRead(decoderRead, MAX_READ));
		assertEqual(sourceGet.underflows(), sourceRead.underflows());
	}
}


void HexBinaryTest::testDecoderLargeInput()
{
	static constexpr std::size_t DATA_SIZE = 10000;
	static constexpr std::streamsize READ_SIZE = 1000;
	static constexpr int MIME_LINE_LENGTH = 76;
	static constexpr int SHORT_LINE_LENGTH = 5;

	std::mt19937 rng(HEX_BINARY_LARGE_INPUT_SEED);
	std::string data(DATA_SIZE, '\0');
	for (char& byte: data)
	{
		byte = static_cast<char>(rng() & MAX_RANDOM_BYTE_VALUE);
	}
	const auto dataSize = static_cast<std::streamsize>(DATA_SIZE);

	for (const int lineLength: {0, MIME_LINE_LENGTH, SHORT_LINE_LENGTH})
	{
		const std::string encoded = encode(data, lineLength);
		for (const std::string& input: {encoded, withSpaces(encoded)})
		{
			// One read() of more bytes than the data returns the data, so gcount() is the data size.
			std::stringbuf sourceOnce(input);
			assertTrue(decodeWithRead(sourceOnce, dataSize + 1) == data);
			std::stringbuf sourceChunks(input);
			assertTrue(decodeWithRead(sourceChunks, READ_SIZE) == data);
			std::stringbuf sourceGet(input);
			assertTrue(decodeWithGet(sourceGet) == data);
			PieceSource sourcePieces(input);
			assertTrue(decodeWithRead(sourcePieces, dataSize + 1) == data);
		}
	}
}


void HexBinaryTest::testEncoderLinePositionLimit()
{
	static constexpr Poco::UInt64 OUTPUT_BEFORE_LIMIT = (Poco::UInt64{1} << 31) + (Poco::UInt64{1} << 20);
	static constexpr Poco::UInt64 BYTE_CHARACTERS = 2;
	static constexpr Poco::UInt64 CHUNK_SIZE = Poco::UInt64{1} << 20;
	static constexpr int LINE_LENGTH = 8;
	static constexpr Poco::UInt64 TAIL_SIZE = 24;

	CountingSink output;
	std::ostream sink(&output);
	HexBinaryEncoder encoder(sink);
	encoder.rdbuf()->setLineLength(0);

	// Without a line length, the output goes past the largest int line position.
	const std::string chunk(static_cast<std::size_t>(CHUNK_SIZE), '\0');
	Poco::UInt64 left = OUTPUT_BEFORE_LIMIT / BYTE_CHARACTERS;
	while (left > 0)
	{
		const Poco::UInt64 size = std::min(left, CHUNK_SIZE);
		encoder.write(chunk.data(), static_cast<std::streamsize>(size));
		left -= size;
	}
	assertEqual(OUTPUT_BEFORE_LIMIT, output.characters());
	assertEqual(Poco::UInt64{0}, output.lineFeeds());

	encoder.rdbuf()->setLineLength(LINE_LENGTH);
	encoder.write(chunk.data(), static_cast<std::streamsize>(TAIL_SIZE));
	encoder.close();
	assertTrue(encoder.good());

	// The line position is past every line length, so the first byte ends
	// a line; after it, a line ends after every LINE_LENGTH characters.
	const Poco::UInt64 tailCharacters = TAIL_SIZE * BYTE_CHARACTERS;
	const Poco::UInt64 expectedLineFeeds = 1 + (tailCharacters - BYTE_CHARACTERS) / LINE_LENGTH;
	assertEqual(expectedLineFeeds, output.lineFeeds());
}


void HexBinaryTest::setUp()
{
}


void HexBinaryTest::tearDown()
{
}


CppUnit::Test* HexBinaryTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HexBinaryTest");

	CppUnit_addTest(pSuite, HexBinaryTest, testEncoder);
	CppUnit_addTest(pSuite, HexBinaryTest, testDecoder);
	CppUnit_addTest(pSuite, HexBinaryTest, testEncodeDecode);
	CppUnit_addTest(pSuite, HexBinaryTest, testDecoderMalformed);
	CppUnit_addTest(pSuite, HexBinaryTest, testEncoderSinkThrows);
	CppUnit_addTest(pSuite, HexBinaryTest, testDecoderSourceConsumption);
	CppUnit_addTest(pSuite, HexBinaryTest, testDecoderLargeInput);
	CppUnit_addLongTest(pSuite, HexBinaryTest, testEncoderLinePositionLimit);

	return pSuite;
}
