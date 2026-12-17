//
// Base64Test.cpp
//
// Copyright (c) 2004-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Base64Test.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Base64Encoder.h"
#include "Poco/Base64Decoder.h"
#include "Poco/Exception.h"
#include "Poco/StreamCopier.h"
#include <sstream>
#include <streambuf>
#include <random>


using Poco::Base64Encoder;
using Poco::Base64Decoder;
using Poco::DataFormatException;


namespace
{
        constexpr std::size_t MAX_RANDOM_DATA_SIZE = 300;
        constexpr int MAX_RANDOM_BYTE_VALUE = 0xFF;
        constexpr std::mt19937::result_type BASE64_RANDOM_SEED = 0x4815587;
        constexpr std::mt19937::result_type BASE64_DECODE_RANDOM_SEED = 0x4815588;

	std::string decode(const std::string& encoded, int options = 0)
		/// Returns the decoded data, or the message of the DataFormatException thrown.
	{
		std::istringstream istr(encoded);
		Base64Decoder decoder(istr, options);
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


Base64Test::Base64Test(const std::string& name): CppUnit::TestCase(name)
{
}


Base64Test::~Base64Test()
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

void Base64Test::testEncoder()
{

        {
                // A partial Base64 group must not be retried by close()
                // or by the encoder destructor.
                LimitedWriteBuffer output(2);
                std::ostream sink(&output);

                {
                        Base64Encoder encoder(sink);
                        encoder.rdbuf()->setLineLength(0);
                        encoder.write("abc", 3);

                        assertTrue(encoder.bad());
                        assertEqual(std::string("YW"), output.str());
                        assertTrue(encoder.close() ==
                                std::char_traits<char>::eof());
                }

                assertEqual(std::string("YW"), output.str());
        }

        {
                // Report completed groups before a later partial group.
                LimitedWriteBuffer output(5);
                std::ostream sink(&output);

                {
                        Base64Encoder encoder(sink);
                        encoder.rdbuf()->setLineLength(0);

                        assertEqual(
                                std::streamsize(3),
                                encoder.rdbuf()->sputn("abcdef", 6)
                        );

                        assertEqual(std::string("YWJjZ"), output.str());
                        assertEqual(
                                std::streamsize(0),
                                encoder.rdbuf()->sputn("ghi", 3)
                        );
                        assertTrue(encoder.close() ==
                                std::char_traits<char>::eof());
                }

                assertEqual(std::string("YWJjZ"), output.str());
        }

	{
		std::ostringstream str;
		Base64Encoder encoder(str);
		encoder << std::string("\00\01\02\03\04\05", 6);
		encoder.close();
		assertTrue (str.str() == "AAECAwQF");
	}
	{
		std::ostringstream str;
		Base64Encoder encoder(str);
		encoder << std::string("\00\01\02\03", 4);
		encoder.close();
		assertTrue (str.str() == "AAECAw==");
	}
	{
		std::ostringstream str;
		Base64Encoder encoder(str);
		encoder << "ABCDEF";
		encoder.close();
		assertTrue (str.str() == "QUJDREVG");
	}
	{
		std::ostringstream str;
		Base64Encoder encoder(str);
		encoder << "!@#$%^&*()_~<>";
		encoder.close();
		assertTrue (str.str() == "IUAjJCVeJiooKV9+PD4=");
	}

        {
                // Compare bulk and single-character Base64 encoding.
                const int optionSets[] = {
                        0,
                        Poco::BASE64_URL_ENCODING,
                        Poco::BASE64_NO_PADDING,
                        Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING
                };

                for (int options: optionSets)
                {
                        for (std::size_t size = 0; size <= MAX_RANDOM_DATA_SIZE; ++size)
                        {
                                std::string data(size, '\0');
                                static std::mt19937 rng(BASE64_RANDOM_SEED);
                                std::uniform_int_distribution<int> byteDistribution(0, MAX_RANDOM_BYTE_VALUE);

                                for (std::size_t i = 0; i < size; ++i)
                                        data[i] = static_cast<char>(byteDistribution(rng));

                                // Bulk encoding using several differently sized writes.
                                std::ostringstream bulkOutput;
                                Base64Encoder bulkEncoder(bulkOutput, options);

                                std::size_t offset = 0;
                                while (offset < size)
                                {
                                        std::size_t chunk = offset % 5 + 1;
                                        if (chunk > size - offset)
                                                chunk = size - offset;

                                        bulkEncoder.write(
                                                data.data() + offset,
                                                static_cast<std::streamsize>(chunk)
                                        );

                                        offset += chunk;
                                }

                                bulkEncoder.close();

                                // Reference encoding using individual character writes.
                                std::ostringstream singleOutput;
                                Base64Encoder singleEncoder(singleOutput, options);

                                for (char c: data)
                                        singleEncoder.put(c);

                                singleEncoder.close();

                                assertTrue(bulkOutput.str() == singleOutput.str());

                                // Verify that the bulk output decodes to the original input.
                                std::istringstream encodedInput(bulkOutput.str());
                                Base64Decoder decoder(encodedInput, options);

                                std::string decoded;
                                Poco::StreamCopier::copyToString(decoder, decoded);

                                assertTrue(decoded == data);
                        }
                }
        }


        {
                // Exercise Base64 encoding across multiple internal chunks.
                std::string data(4097, '\0');

                for (std::size_t i = 0; i < data.size(); ++i)
                        data[i] = static_cast<char>((i * 37 + 19) & 0xFF);

                const int options[] = {
                        0,
                        Poco::BASE64_URL_ENCODING,
                        Poco::BASE64_NO_PADDING,
                        Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING
                };

                for (int option: options)
                {
                        std::ostringstream bulkOutput;
                        Base64Encoder bulkEncoder(bulkOutput, option);
                        bulkEncoder.write(data.data(), data.size());
                        bulkEncoder.close();

                        std::ostringstream singleOutput;
                        Base64Encoder singleEncoder(singleOutput, option);

                        for (char c: data)
                                singleEncoder.put(c);

                        singleEncoder.close();

                        assertTrue(bulkOutput.str() == singleOutput.str());

                        std::istringstream input(bulkOutput.str());
                        Base64Decoder decoder(input, option);

                        std::string decoded;
                        Poco::StreamCopier::copyToString(decoder, decoded);

                        assertTrue(decoded == data);
                }
        }


        {
                // Test the in-memory Base64 encoder.
                assertTrue(Base64Encoder::encode(std::string_view()).empty());

                assertTrue(Base64Encoder::encode("f") == "Zg==");
                assertTrue(Base64Encoder::encode("fo") == "Zm8=");
                assertTrue(Base64Encoder::encode("foo") == "Zm9v");
                assertTrue(Base64Encoder::encode("foob") == "Zm9vYg==");
                assertTrue(Base64Encoder::encode("fooba") == "Zm9vYmE=");
                assertTrue(Base64Encoder::encode("foobar") == "Zm9vYmFy");

                const std::string special("\xFB\xFF", 2);

                assertTrue(Base64Encoder::encode(special) == "+/8=");
                assertTrue(
                        Base64Encoder::encode(special, Poco::BASE64_URL_ENCODING)
                        == "-_8="
                );

                assertTrue(
                        Base64Encoder::encode("f", Poco::BASE64_NO_PADDING) == "Zg"
                );

                assertTrue(
                        Base64Encoder::encode(
                                "fo",
                                Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING
                        ) == "Zm8"
                );

                // Compare in-memory encoding with stream encoding for
                // randomized binary data of sizes 0 through 300.
                const int optionSets[] = {
                        0,
                        Poco::BASE64_URL_ENCODING,
                        Poco::BASE64_NO_PADDING,
                        Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING
                };

                for (int options: optionSets)
                {
                        for (std::size_t size = 0; size <= MAX_RANDOM_DATA_SIZE; ++size)
                        {
                                std::string data(size, '\0');
                                static std::mt19937 rng(BASE64_RANDOM_SEED);
                                std::uniform_int_distribution<int> byteDistribution(0, MAX_RANDOM_BYTE_VALUE);

                                for (std::size_t i = 0; i < size; ++i)
                                        data[i] = static_cast<char>(byteDistribution(rng));

                                const std::string memoryEncoded =
                                        Base64Encoder::encode(data, options);

                                std::ostringstream streamOutput;
                                Base64Encoder streamEncoder(streamOutput, options);
                                streamEncoder.rdbuf()->setLineLength(0);
                                streamEncoder.write(
                                        data.data(),
                                        static_cast<std::streamsize>(data.size())
                                );
                                streamEncoder.close();

                                assertTrue(memoryEncoded == streamOutput.str());
                        }
                }
        }


        {
                // Non-multiple-of-four line lengths must behave identically
                // for bulk and single-character writes.
                const std::string data = "abcdefghijklmno";

                std::ostringstream bulkOutput;
                Base64Encoder bulkEncoder(bulkOutput);
                bulkEncoder.rdbuf()->setLineLength(5);
                bulkEncoder.write(
                        data.data(),
                        static_cast<std::streamsize>(data.size())
                );
                bulkEncoder.close();

                std::ostringstream singleOutput;
                Base64Encoder singleEncoder(singleOutput);
                singleEncoder.rdbuf()->setLineLength(5);

                for (char c: data)
                        singleEncoder.put(c);

                singleEncoder.close();

                assertTrue(bulkOutput.str() == singleOutput.str());
                assertTrue(
                        bulkOutput.str() ==
                        "YWJjZGVm\r\nZ2hpamts\r\nbW5v"
                );
        }

}


void Base64Test::testEncoderURL()
{
	{
		std::ostringstream str;
		Base64Encoder encoder(str, Poco::BASE64_URL_ENCODING);
		encoder << std::string("\00\01\02\03\04\05", 6);
		encoder.close();
		assertTrue (str.str() == "AAECAwQF");
	}
	{
		std::ostringstream str;
		Base64Encoder encoder(str, Poco::BASE64_URL_ENCODING);
		encoder << std::string("\00\01\02\03", 4);
		encoder.close();
		assertTrue (str.str() == "AAECAw==");
	}
	{
		std::ostringstream str;
		Base64Encoder encoder(str, Poco::BASE64_URL_ENCODING);
		encoder << "ABCDEF";
		encoder.close();
		assertTrue (str.str() == "QUJDREVG");
	}
	{
		std::ostringstream str;
		Base64Encoder encoder(str, Poco::BASE64_URL_ENCODING);
		encoder << "!@#$%^&*()_~<>";
		encoder.close();
		assertTrue (str.str() == "IUAjJCVeJiooKV9-PD4=");
	}
}


void Base64Test::testEncoderNoPadding()
{
	{
		std::ostringstream str;
		Base64Encoder encoder(str, Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING);
		encoder << std::string("\00\01\02\03\04\05", 6);
		encoder.close();
		assertTrue (str.str() == "AAECAwQF");
	}
	{
		std::ostringstream str;
		Base64Encoder encoder(str, Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING);
		encoder << std::string("\00\01\02\03", 4);
		encoder.close();
		assertTrue (str.str() == "AAECAw");
	}
	{
		std::ostringstream str;
		Base64Encoder encoder(str, Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING);
		encoder << "ABCDEF";
		encoder.close();
		assertTrue (str.str() == "QUJDREVG");
	}
	{
		std::ostringstream str;
		Base64Encoder encoder(str, Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING);
		encoder << "!@#$%^&*()_~<>";
		encoder.close();
		assertTrue (str.str() == "IUAjJCVeJiooKV9-PD4");
	}
}


void Base64Test::testDecoder()
{
	{
		std::istringstream istr("AAECAwQF");
		Base64Decoder decoder(istr);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == 4);
		assertTrue (decoder.good() && decoder.get() == 5);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("AAECAwQ=");
		Base64Decoder decoder(istr);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == 4);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("AAECAw==");
		Base64Decoder decoder(istr);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("QUJDREVG");
		Base64Decoder decoder(istr);
		std::string s;
		decoder >> s;
		assertTrue (s == "ABCDEF");
		assertTrue (decoder.eof());
		assertTrue (!decoder.fail());
	}
	{
		std::istringstream istr("QUJ\r\nDRE\r\nVG");
		Base64Decoder decoder(istr);
		std::string s;
		decoder >> s;
		assertTrue (s == "ABCDEF");
		assertTrue (decoder.eof());
		assertTrue (!decoder.fail());
	}
	{
		std::istringstream istr("QUJD#REVG");
		Base64Decoder decoder(istr);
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
		std::istringstream istr("QUJD#REVG");
		Base64Decoder decoder(istr);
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
		std::istringstream istr("QUJD#REVG");
		Base64Decoder decoder(istr);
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
                // Test the in-memory Base64 decoder.
                assertTrue(Base64Decoder::decode(std::string_view()).empty());

                const char* encoded[] = {
                        "", "Zg==", "Zm8=", "Zm9v",
                        "Zm9vYg==", "Zm9vYmE=", "Zm9vYmFy"
                };

                const char* decoded[] = {
                        "", "f", "fo", "foo", "foob", "fooba", "foobar"
                };

                for (std::size_t i = 0; i < 7; ++i)
                        assertTrue(Base64Decoder::decode(encoded[i]) == decoded[i]);

                assertTrue(Base64Decoder::decode(" Zm9v\r\nYmFy\t") == "foobar");

                assertTrue(
                        Base64Decoder::decode("-_8=", Poco::BASE64_URL_ENCODING)
                        == std::string("\xFB\xFF", 2)
                );

                assertTrue(
                        Base64Decoder::decode("Zg", Poco::BASE64_NO_PADDING) == "f"
                );

                assertTrue(
                        Base64Decoder::decode(
                                "Zm8",
                                Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING
                        ) == "fo"
                );

                // Compare in-memory decoding across every input size
                // and supported option combination.
                const int optionSets[] = {
                        0,
                        Poco::BASE64_URL_ENCODING,
                        Poco::BASE64_NO_PADDING,
                        Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING
                };

                for (int options: optionSets)
                {
                        for (std::size_t size = 0; size <= MAX_RANDOM_DATA_SIZE; ++size)
                        {
                                std::string data(size, '\0');
                                static std::mt19937 rng(BASE64_RANDOM_SEED);
                                std::uniform_int_distribution<int> byteDistribution(0, MAX_RANDOM_BYTE_VALUE);

                                for (std::size_t i = 0; i < size; ++i)
                                        data[i] = static_cast<char>(byteDistribution(rng));

                                const std::string encodedData =
                                        Base64Encoder::encode(data, options);

                                assertTrue(
                                        Base64Decoder::decode(encodedData, options) == data
                                );
                        }
                }

                // Malformed data must throw DataFormatException.
                const std::string malformed[] = {
                        "A",
                        "A===",
                        "Zm$=",
                        "Zg==x"
                };

                for (const std::string& value: malformed)
                {
                        bool threw = false;

                        try
                        {
                                (void) Base64Decoder::decode(value);
                        }
                        catch (const DataFormatException&)
                        {
                                threw = true;
                        }

                        assertTrue(threw);
                }
        }


        {
                // Verify that stream and in-memory decoding report
                // identical errors and character positions.
                struct DecodeCase
                {
                        const char* input;
                        int options;
                };

                const DecodeCase cases[] = {
                        {"A", 0},
                        {"A===", 0},
                        {"Zm$=", 0},
                        {"Zg==x", 0},
                        {"YWJj====", 0},
                        {"YW=j", 0},
                        {"YQ==YQ==", 0},
                        {"YQ=", 0},
                        {"YQ===", 0},
                        {"YWJjY", 0},
                        {"YW\r\n*j", 0},
                        {"YW\x01j", 0},
                        {"QUJ\r\nDREVG", Poco::BASE64_URL_ENCODING},
                        {"Y", Poco::BASE64_NO_PADDING}
                };

                for (const DecodeCase& test: cases)
                {
                        const std::string streamResult =
                                decode(test.input, test.options);

                        std::string memoryResult;

                        try
                        {
                                memoryResult =
                                        Base64Decoder::decode(
                                                test.input, test.options
                                        );
                        }
                        catch (const DataFormatException& exc)
                        {
                                const std::string message = exc.message();

                                memoryResult = "exception: " +
                                        message.substr(0, message.find('\n'));
                        }

                        assertTrue(streamResult == memoryResult);
                }
        }

}


void Base64Test::testDecoderURL()
{
	{
		std::istringstream istr("AAECAwQF");
		Base64Decoder decoder(istr, Poco::BASE64_URL_ENCODING);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == 4);
		assertTrue (decoder.good() && decoder.get() == 5);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("AAECAwQ=");
		Base64Decoder decoder(istr, Poco::BASE64_URL_ENCODING);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == 4);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("AAECAw==");
		Base64Decoder decoder(istr, Poco::BASE64_URL_ENCODING);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("QUJDREVG");
		Base64Decoder decoder(istr, Poco::BASE64_URL_ENCODING);
		std::string s;
		decoder >> s;
		assertTrue (s == "ABCDEF");
		assertTrue (decoder.eof());
		assertTrue (!decoder.fail());
	}
	{
		std::istringstream istr("QUJ\r\nDRE\r\nVG");
		Base64Decoder decoder(istr, Poco::BASE64_URL_ENCODING);
		try
		{
			std::string s;
			decoder >> s;
			assertTrue (decoder.bad());
		}
		catch (DataFormatException&)
		{
		}
	}
	{
		std::istringstream istr("QUJD#REVG");
		Base64Decoder decoder(istr, Poco::BASE64_URL_ENCODING);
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
		std::istringstream istr("IUAjJCVeJiooKV9-PD4=");
		Base64Decoder decoder(istr, Poco::BASE64_URL_ENCODING);
		std::string s;
		decoder >> s;
		assertTrue (s == "!@#$%^&*()_~<>");
		assertTrue (decoder.eof());
		assertTrue (!decoder.fail());
	}
}


void Base64Test::testDecoderNoPadding()
{
	{
		std::istringstream istr("AAECAwQF");
		Base64Decoder decoder(istr, Poco::BASE64_NO_PADDING);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == 4);
		assertTrue (decoder.good() && decoder.get() == 5);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("AAECAwQ");
		Base64Decoder decoder(istr, Poco::BASE64_NO_PADDING);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == 4);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
	{
		std::istringstream istr("AAECAw");
		Base64Decoder decoder(istr, Poco::BASE64_NO_PADDING);
		assertTrue (decoder.good() && decoder.get() == 0);
		assertTrue (decoder.good() && decoder.get() == 1);
		assertTrue (decoder.good() && decoder.get() == 2);
		assertTrue (decoder.good() && decoder.get() == 3);
		assertTrue (decoder.good() && decoder.get() == -1);
	}
}


void Base64Test::testEncodeDecode()
{
	{
		std::stringstream str;
		Base64Encoder encoder(str);
		encoder << "The quick brown fox ";
		encoder << "jumped over the lazy dog.";
		encoder.close();
		Base64Decoder decoder(str);
		std::string s;
		int c = decoder.get();
		while (c != -1) { s += char(c); c = decoder.get(); }
		assertTrue (s == "The quick brown fox jumped over the lazy dog.");
	}
	{
		std::string src;
		for (int i = 0; i < 255; ++i) src += char(i);
		std::stringstream str;
		Base64Encoder encoder(str);
		encoder.write(src.data(), (std::streamsize) src.size());
		encoder.close();
		Base64Decoder decoder(str);
		std::string s;
		int c = decoder.get();
		while (c != -1) { s += char(c); c = decoder.get(); }
		assertTrue (s == src);
	}
        {
                // Compare bulk and single-character decoding, including
                // peek() followed by read(), for every input size 0-300.
                const int optionSets[] = {
                        0,
                        Poco::BASE64_URL_ENCODING,
                        Poco::BASE64_NO_PADDING,
                        Poco::BASE64_URL_ENCODING | Poco::BASE64_NO_PADDING
                };

                for (int options: optionSets)
                {
                        for (std::size_t size = 0; size <= MAX_RANDOM_DATA_SIZE; ++size)
                        {
                                std::string src(size, '\0');
                                static std::mt19937 rng(BASE64_DECODE_RANDOM_SEED);
                                std::uniform_int_distribution<int> byteDistribution(0, MAX_RANDOM_BYTE_VALUE);

                                for (std::size_t i = 0; i < size; ++i)
                                        src[i] = static_cast<char>(byteDistribution(rng));

                                // Encode the input using the bulk encoder.
                                std::ostringstream encodedOutput;
                                Base64Encoder encoder(encodedOutput, options);

                                if (size > 0)
                                        encoder.write(
                                                src.data(),
                                                static_cast<std::streamsize>(size)
                                        );

                                encoder.close();
                                const std::string encoded = encodedOutput.str();

                                // Decode using bulk read().
                                std::istringstream bulkInput(encoded);
                                Base64Decoder bulkDecoder(bulkInput, options);
                                std::string bulkDecoded(size, '\0');

                                if (size > 0)
                                        bulkDecoder.read(
                                                &bulkDecoded[0],
                                                static_cast<std::streamsize>(size)
                                        );

                                assertTrue(
                                        bulkDecoder.gcount() ==
                                        static_cast<std::streamsize>(size)
                                );
                                assertTrue(bulkDecoded == src);

                                // Decode using individual get() calls.
                                std::istringstream singleInput(encoded);
                                Base64Decoder singleDecoder(singleInput, options);
                                std::string singleDecoded;

                                for (int c = singleDecoder.get();
                                        c != std::char_traits<char>::eof();
                                        c = singleDecoder.get())
                                {
                                        singleDecoded += static_cast<char>(c);
                                }

                                assertTrue(singleDecoded == src);

                                // Verify that peek() followed by read()
                                // correctly consumes the pending character.
                                if (size > 0)
                                {
                                        std::istringstream mixedInput(encoded);
                                        Base64Decoder mixedDecoder(mixedInput, options);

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
                                                mixedDecoder.gcount() ==
                                                static_cast<std::streamsize>(size)
                                        );
                                        assertTrue(mixedDecoded == src);
                                }
                        }
                }
        }

}


void Base64Test::testDecoderMalformed()
{
	assertEqual (std::string("abc"), decode("YWJj"));
	assertEqual (std::string("ab"), decode("YWI="));
	assertEqual (std::string("a"), decode("YQ=="));
	assertEqual (std::string("a"), decode("YQ==\r\n"));
	assertEqual (std::string("exception: unexpected Base64 padding at position 4"), decode("YWJj===="));
	assertEqual (std::string("exception: Base64 data after padding: 'j' at position 3"), decode("YW=j"));
	assertEqual (std::string("exception: Base64 data after padding: 'Y' at position 4"), decode("YQ==YQ=="));
	assertEqual (std::string("exception: incomplete Base64 group at end of input"), decode("Y"));
	assertEqual (std::string("exception: incomplete Base64 group at end of input"), decode("YWJjY"));
	assertEqual (std::string("exception: invalid Base64 character '*' at position 2"), decode("YW*j"));
	assertEqual (std::string("exception: invalid Base64 character '*' at position 4"), decode("YW\r\n*j"));
	assertEqual (std::string("exception: invalid Base64 character 0x01 at position 2"), decode("YW\x01j"));

	assertEqual (std::string("a"), decode("YQ", Poco::BASE64_NO_PADDING));
	assertEqual (std::string("ab"), decode("YWI", Poco::BASE64_NO_PADDING));
	assertEqual (std::string("exception: incomplete Base64 group at end of input"), decode("Y", Poco::BASE64_NO_PADDING));
}


void Base64Test::setUp()
{
}


void Base64Test::tearDown()
{
}


CppUnit::Test* Base64Test::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("Base64Test");

	CppUnit_addTest(pSuite, Base64Test, testEncoder);
	CppUnit_addTest(pSuite, Base64Test, testEncoderURL);
	CppUnit_addTest(pSuite, Base64Test, testEncoderNoPadding);
	CppUnit_addTest(pSuite, Base64Test, testDecoder);
	CppUnit_addTest(pSuite, Base64Test, testDecoderURL);
	CppUnit_addTest(pSuite, Base64Test, testDecoderNoPadding);
	CppUnit_addTest(pSuite, Base64Test, testEncodeDecode);
	CppUnit_addTest(pSuite, Base64Test, testDecoderMalformed);

	return pSuite;
}
