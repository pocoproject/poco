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

	return pSuite;
}
