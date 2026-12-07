// Differential tester of the Poco Base64 and HexBinary coders: the bulk stream
// paths (write(), read()) and the in-memory functions against the
// character-at-a-time stream paths (put(), get()).
//
// Usage: difftest <seed> <iterations> [--no-fail-inject] [--consume-check]
// --consume-check adds cases that compare how much of the source one read()
// and the same number of get() calls consume.
// Prints "hash=<16 hex digits> cases=<n> decode_errors=<n>" and exits with 0,
// or prints the first mismatch to stderr and exits with 1. The hash covers the
// results of the stream reference paths only, so it compares two library builds.
// Build with -DNO_MEM_API for a library without the static encode()/decode().

#include "Poco/Base64Decoder.h"
#include "Poco/Base64Encoder.h"
#include "Poco/Exception.h"
#include "Poco/HexBinaryDecoder.h"
#include "Poco/HexBinaryEncoder.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <istream>
#include <optional>
#include <ostream>
#include <random>
#include <sstream>
#include <streambuf>
#include <string>
#include <string_view>
#include <vector>


namespace {


// The main generator draws the case kind and a seed per case; each case draws
// from its own generator. A case whose draws depend on library output (the
// length of an encoding, the number of reads until an error) therefore cannot
// shift the draws of the cases after it.
using Rng = std::mt19937_64;

constexpr int EOF_CHAR = std::char_traits<char>::eof();

constexpr std::array<int, 11> B64_LINE_LENGTHS{0, 1, 2, 3, 4, 5, 7, 8, 72, 76, -1};
constexpr std::array<int, 8> HEX_LINE_LENGTHS{0, 1, 2, 3, 4, 5, 72, -1};
constexpr std::array<std::size_t, 6> WRITE_LIMITS{1, 3, 7, 64, 2000, 5000};
constexpr std::array<std::streamsize, 6> READ_LIMITS{1, 2, 3, 5, 64, 5000};
constexpr std::string_view WHITESPACE = " \r\n\t";
constexpr std::string_view B64_ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
constexpr std::string_view B64_URL_ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
constexpr std::string_view HEX_DIGITS = "0123456789abcdefABCDEF";
constexpr std::string_view B64_NOISE{"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/-_= \r\n\t\0*\x80\xff", 74};
constexpr std::string_view HEX_NOISE{"0123456789abcdefABCDEF \r\n\tgG\0\x80\xff", 31};


std::uint64_t uniform(Rng& rng, std::uint64_t lo, std::uint64_t hi)
{
	return lo + rng() % (hi - lo + 1);
}


bool chance(Rng& rng, unsigned percent)
{
	return rng() % 100 < percent;
}


template <typename T, std::size_t N>
T pick(Rng& rng, const std::array<T, N>& values)
{
	return values[rng() % N];
}


char pick(Rng& rng, std::string_view chars)
{
	return chars[rng() % chars.size()];
}


std::string randomBytes(Rng& rng, std::size_t length)
{
	std::string bytes(length, '\0');
	for (char& c : bytes) c = static_cast<char>(rng());
	return bytes;
}


std::string randomData(Rng& rng)
{
	const std::uint64_t p = rng() % 100;
	const std::uint64_t maxLength = p < 70 ? 64 : (p < 95 ? 600 : 5000);
	return randomBytes(rng, uniform(rng, 0, maxLength));
}


std::string randomString(Rng& rng, std::string_view chars, std::size_t maxLength)
{
	std::string text(uniform(rng, 0, maxLength), '\0');
	for (char& c : text) c = pick(rng, chars);
	return text;
}


// One of the fixed values, "not set" or a random value 1..200, with equal weights.
template <std::size_t N>
std::optional<int> randomLineLength(Rng& rng, const std::array<int, N>& fixed)
{
	const std::uint64_t i = rng() % (N + 2);
	if (i == N) return std::nullopt;
	if (i == N + 1) return static_cast<int>(uniform(rng, 1, 200));
	return fixed[i];
}


std::string escape(std::string_view bytes)
{
	constexpr std::size_t MAX_SHOWN = 200;
	std::string out = "(" + std::to_string(bytes.size()) + " bytes) \"";
	for (unsigned char c : bytes.substr(0, MAX_SHOWN))
	{
		if (c >= 0x20 && c < 0x7f && c != '\\' && c != '"')
		{
			out += static_cast<char>(c);
		}
		else
		{
			char hex[5];
			std::snprintf(hex, sizeof(hex), "\\x%02x", c);
			out += hex;
		}
	}
	out += '"';
	if (bytes.size() > MAX_SHOWN) out += "...";
	return out;
}


std::string firstLine(const std::string& text)
{
	return text.substr(0, text.find('\n'));
}


class Fnv1a
{
public:
	void add(std::string_view item)
	{
		const std::uint64_t length = item.size();
		for (int i = 0; i < 8; ++i) mix(static_cast<unsigned char>(length >> (8 * i)));
		for (char c : item) mix(static_cast<unsigned char>(c));
	}

	std::uint64_t value() const
	{
		return _hash;
	}

private:
	void mix(unsigned char byte)
	{
		_hash ^= byte;
		_hash *= 0x100000001b3ULL;
	}

	std::uint64_t _hash = 0xcbf29ce484222325ULL;
};


struct Case
{
	const char* kind;
	std::uint64_t iteration;
	std::string params;
};


[[noreturn]] void mismatch(const Case& c, std::string_view what, const std::string& expected, const std::string& actual)
{
	std::fprintf(stderr,
		"MISMATCH %s iteration %llu: %.*s\n  params:   %s\n  expected: %s\n  actual:   %s\n",
		c.kind, static_cast<unsigned long long>(c.iteration), static_cast<int>(what.size()), what.data(),
		c.params.c_str(), expected.c_str(), actual.c_str());
	std::exit(1);
}


// A sink that accepts limit characters in total and then fails.
class LimitedSink: public std::streambuf
{
public:
	explicit LimitedSink(std::size_t limit): _limit(limit)
	{
	}

	const std::string& content() const
	{
		return _content;
	}

protected:
	std::streamsize xsputn(const char* s, std::streamsize n) override
	{
		const std::size_t count = std::min(static_cast<std::size_t>(n), _limit - _content.size());
		_content.append(s, count);
		return static_cast<std::streamsize>(count);
	}

	int_type overflow(int_type c) override
	{
		if (traits_type::eq_int_type(c, traits_type::eof())) return traits_type::not_eof(c);
		if (_content.size() == _limit) return traits_type::eof();
		_content += traits_type::to_char_type(c);
		return c;
	}

	int sync() override
	{
		return 0;
	}

private:
	std::size_t _limit;
	std::string _content;
};


struct EncoderSpec
{
	bool hex = false;
	int options = 0;
	bool uppercase = false;
	std::optional<int> lineLength;
};


std::string describe(const EncoderSpec& spec)
{
	std::string text = spec.hex
		? "hex uppercase=" + std::to_string(spec.uppercase)
		: "base64 options=" + std::to_string(spec.options);
	text += " lineLength=" + (spec.lineLength ? std::to_string(*spec.lineLength) : std::string("unset"));
	return text;
}


// Runs fn(encoder) on a configured encoder over sink, then closes and destroys the encoder.
template <typename Fn>
void withEncoder(const EncoderSpec& spec, std::ostream& sink, Fn&& fn)
{
	if (spec.hex)
	{
		Poco::HexBinaryEncoder enc(sink);
		enc.rdbuf()->setUppercase(spec.uppercase);
		if (spec.lineLength) enc.rdbuf()->setLineLength(*spec.lineLength);
		fn(enc);
		enc.close();
	}
	else
	{
		Poco::Base64Encoder enc(sink, spec.options);
		if (spec.lineLength) enc.rdbuf()->setLineLength(*spec.lineLength);
		fn(enc);
		enc.close();
	}
}


void writePut(std::ostream& enc, std::string_view data)
{
	for (char c : data) enc.put(c);
}


void writeBulk(std::ostream& enc, std::string_view data, std::size_t limit, Rng& rng)
{
	std::size_t pos = 0;
	while (pos < data.size())
	{
		if (chance(rng, 10))
		{
			enc.put(data[pos]);
			++pos;
		}
		else
		{
			const std::size_t n = uniform(rng, 0, std::min(data.size() - pos, limit));
			enc.write(data.data() + pos, static_cast<std::streamsize>(n));
			pos += n;
		}
	}
}


std::string encodePut(const EncoderSpec& spec, std::string_view data)
{
	std::ostringstream sink;
	withEncoder(spec, sink, [data](std::ostream& enc) { writePut(enc, data); });
	return std::move(sink).str();
}


std::string encodeBulk(const EncoderSpec& spec, std::string_view data, std::size_t limit, Rng& rng)
{
	std::ostringstream sink;
	withEncoder(spec, sink, [&](std::ostream& enc) { writeBulk(enc, data, limit, rng); });
	return std::move(sink).str();
}


struct DecoderSpec
{
	bool hex = false;
	int options = 0;
};


std::string describe(const DecoderSpec& spec)
{
	return "decoder " + std::string(spec.hex ? "hex" : "base64 options=" + std::to_string(spec.options));
}


struct DecodeResult
{
	std::string bytes;
	std::optional<std::string> error;
};


std::string describe(const DecodeResult& result)
{
	return "bytes=" + escape(result.bytes) + " error=" + (result.error ? "\"" + *result.error + "\"" : std::string("none"));
}


// Runs fn(decoder) on a decoder over source that throws DataFormatException on invalid input.
template <typename Fn>
void withDecoder(const DecoderSpec& spec, std::istream& source, Fn&& fn)
{
	if (spec.hex)
	{
		Poco::HexBinaryDecoder dec(source);
		dec.exceptions(std::ios::badbit);
		fn(dec);
	}
	else
	{
		Poco::Base64Decoder dec(source, spec.options);
		dec.exceptions(std::ios::badbit);
		fn(dec);
	}
}


DecodeResult decodeGet(const DecoderSpec& spec, const std::string& input)
{
	DecodeResult result;
	std::istringstream source(input);
	withDecoder(spec, source, [&result](std::istream& dec)
	{
		try
		{
			for (int c = dec.get(); c != EOF_CHAR; c = dec.get()) result.bytes += static_cast<char>(c);
		}
		catch (const Poco::DataFormatException& exc)
		{
			result.error = firstLine(exc.message());
		}
	});
	return result;
}


DecodeResult decodeBulk(const DecoderSpec& spec, const std::string& input, std::streamsize limit, Rng& rng)
{
	DecodeResult result;
	std::istringstream source(input);
	withDecoder(spec, source, [&](std::istream& dec)
	{
		std::vector<char> buffer(static_cast<std::size_t>(limit));
		try
		{
			for (;;)
			{
				if (chance(rng, 10)) dec.peek();
				if (chance(rng, 5))
				{
					const int c = dec.get();
					if (c == EOF_CHAR) break;
					result.bytes += static_cast<char>(c);
					continue;
				}
				const auto k = static_cast<std::streamsize>(uniform(rng, 1, static_cast<std::uint64_t>(limit)));
				dec.read(buffer.data(), k);
				result.bytes.append(buffer.data(), static_cast<std::size_t>(dec.gcount()));
				if (dec.gcount() < k) break;
			}
		}
		catch (const Poco::DataFormatException& exc)
		{
			result.error = firstLine(exc.message());
		}
	});
	return result;
}


// Delivers its data in pieces of 64 characters, as a socket stream buffer does,
// and counts the underflow() calls.
class PiecewiseBuf: public std::streambuf
{
public:
	explicit PiecewiseBuf(std::string_view data): _data(data)
	{
	}

	std::size_t underflows() const
	{
		return _underflows;
	}

protected:
	int_type underflow() override
	{
		++_underflows;
		if (_pos == _data.size()) return traits_type::eof();
		const std::size_t n = std::min(_piece.size(), _data.size() - _pos);
		std::copy_n(_data.data() + _pos, n, _piece.data());
		_pos += n;
		setg(_piece.data(), _piece.data(), _piece.data() + n);
		return traits_type::to_int_type(_piece[0]);
	}

private:
	std::string_view _data;
	std::size_t _pos = 0;
	std::array<char, 64> _piece{};
	std::size_t _underflows = 0;
};


struct ConsumeResult
{
	DecodeResult decoded;
	std::string rest;
	std::size_t underflows = 0;
};


std::string describe(const ConsumeResult& result)
{
	return describe(result.decoded) + " rest=" + escape(result.rest) + " underflows=" + std::to_string(result.underflows);
}


// Runs read(decoder, result) on a decoder over a new source holding input, then
// collects what the decoder left in the source.
template <typename Fn>
ConsumeResult decodeFromSource(const DecoderSpec& spec, const std::string& input, bool piecewise, Fn&& read)
{
	ConsumeResult result;
	std::istringstream strings(input);
	PiecewiseBuf pieces(input);
	std::istream pieceStream(&pieces);
	std::istream& source = piecewise ? pieceStream : strings;
	withDecoder(spec, source, [&](std::istream& dec) { read(dec, result.decoded); });
	result.underflows = pieces.underflows();
	std::streambuf& buf = *source.rdbuf();
	for (int c = buf.sbumpc(); c != EOF_CHAR; c = buf.sbumpc()) result.rest += static_cast<char>(c);
	return result;
}


#ifndef NO_MEM_API


int effectiveLineLength(const EncoderSpec& spec)
{
	if (spec.lineLength) return *spec.lineLength;
	if (!spec.hex && (spec.options & Poco::BASE64_URL_ENCODING)) return 0;
	return 72;
}


DecodeResult decodeInMemory(const DecoderSpec& spec, const std::string& input)
{
	DecodeResult result;
	try
	{
		result.bytes = spec.hex
			? Poco::HexBinaryDecoder::decode(input)
			: Poco::Base64Decoder::decode(input, spec.options);
	}
	catch (const Poco::DataFormatException& exc)
	{
		result.error = firstLine(exc.message());
	}
	return result;
}


std::string encodeInMemory(const EncoderSpec& spec, std::string_view data)
{
	return spec.hex
		? Poco::HexBinaryEncoder::encode(data, spec.uppercase)
		: Poco::Base64Encoder::encode(data, spec.options);
}


#endif // NO_MEM_API


class Tester
{
public:
	Tester(bool failInject, bool consumeCheck): _failInject(failInject), _consumeCheck(consumeCheck)
	{
	}

	void runCase(std::uint64_t iteration, std::uint64_t kindDraw, Rng& rng)
	{
		if (_consumeCheck)
		{
			if (kindDraw < 20)
			{
				consumeCase({"DecConsume", iteration, {}}, rng);
				++_cases;
				return;
			}
			// Spreads 20..99 over 0..99, which keeps the ratios of the other kinds.
			kindDraw = (kindDraw - 20) * 5 / 4;
		}
		if (kindDraw < 25 || (kindDraw >= 95 && !_failInject))
			encodeCase({"EncB64", iteration, {}}, false, rng);
		else if (kindDraw < 40)
			encodeCase({"EncHex", iteration, {}}, true, rng);
		else if (kindDraw < 70)
			decodeCase({"DecB64", iteration, {}}, false, rng);
		else if (kindDraw < 95)
			decodeCase({"DecHex", iteration, {}}, true, rng);
		else
			failInjectCase({"FailInject", iteration, {}}, rng);
		++_cases;
	}

	void printSummary() const
	{
		std::printf("hash=%016llx cases=%llu decode_errors=%llu\n",
			static_cast<unsigned long long>(_hash.value()),
			static_cast<unsigned long long>(_cases),
			static_cast<unsigned long long>(_decodeErrors));
	}

private:
	static EncoderSpec randomEncoderSpec(bool hex, Rng& rng)
	{
		EncoderSpec spec;
		spec.hex = hex;
		if (hex)
		{
			spec.uppercase = rng() % 2 != 0;
			spec.lineLength = randomLineLength(rng, HEX_LINE_LENGTHS);
		}
		else
		{
			spec.options = static_cast<int>(rng() % 4);
			spec.lineLength = randomLineLength(rng, B64_LINE_LENGTHS);
		}
		return spec;
	}

	void encodeCase(Case c, bool hex, Rng& rng)
	{
		const std::string data = randomData(rng);
		const EncoderSpec spec = randomEncoderSpec(hex, rng);
		const std::size_t limit = pick(rng, WRITE_LIMITS);
		c.params = describe(spec) + " writeLimit=" + std::to_string(limit) + " data=" + escape(data);

		const std::string reference = encodePut(spec, data);
		_hash.add(reference);

		const std::string bulk = encodeBulk(spec, data, limit, rng);
		if (bulk != reference) mismatch(c, "bulk encoding differs", escape(reference), escape(bulk));

#ifndef NO_MEM_API
		if (effectiveLineLength(spec) <= 0)
		{
			const std::string memory = encodeInMemory(spec, data);
			if (memory != reference) mismatch(c, "in-memory encoding differs", escape(reference), escape(memory));
		}
#endif
	}

	static void mutateBase64(std::string& text, std::string_view alphabet, Rng& rng)
	{
		const std::uint64_t count = uniform(rng, 1, 4);
		for (std::uint64_t i = 0; i < count; ++i)
		{
			switch (rng() % 6)
			{
			case 0:
				insertRandom(text, WHITESPACE, rng);
				break;
			case 1:
				insertRandom(text, "=", rng);
				break;
			case 2:
				replaceRandom(text, rng);
				break;
			case 3:
				eraseRandom(text, rng);
				break;
			case 4:
				text.resize(uniform(rng, 0, text.size()));
				break;
			default:
				appendRandom(text, alphabet, 5, rng);
				break;
			}
		}
	}

	static void mutateHex(std::string& text, Rng& rng)
	{
		const std::uint64_t count = uniform(rng, 1, 4);
		for (std::uint64_t i = 0; i < count; ++i)
		{
			switch (rng() % 5)
			{
			case 0:
				insertRandom(text, WHITESPACE, rng);
				break;
			case 1:
				replaceRandom(text, rng);
				break;
			case 2:
				eraseRandom(text, rng);
				break;
			case 3:
				text.resize(uniform(rng, 0, text.size()));
				break;
			default:
				appendRandom(text, HEX_DIGITS, 3, rng);
				break;
			}
		}
	}

	static void insertRandom(std::string& text, std::string_view chars, Rng& rng)
	{
		const std::size_t pos = uniform(rng, 0, text.size());
		const char c = pick(rng, chars);
		text.insert(pos, 1, c);
	}

	static void replaceRandom(std::string& text, Rng& rng)
	{
		if (text.empty()) return;
		const std::size_t pos = uniform(rng, 0, text.size() - 1);
		text[pos] = static_cast<char>(rng() & 0xff);
	}

	static void eraseRandom(std::string& text, Rng& rng)
	{
		if (text.empty()) return;
		text.erase(uniform(rng, 0, text.size() - 1), 1);
	}

	static void appendRandom(std::string& text, std::string_view chars, std::uint64_t maxCount, Rng& rng)
	{
		const std::uint64_t count = uniform(rng, 1, maxCount);
		for (std::uint64_t i = 0; i < count; ++i) text += pick(rng, chars);
	}

	static DecoderSpec randomDecoderSpec(bool hex, Rng& rng)
	{
		DecoderSpec spec;
		spec.hex = hex;
		if (!hex) spec.options = static_cast<int>(rng() % 4);
		return spec;
	}

	// A valid encoding, a mutated encoding or a random string; appends its description to params.
	static std::string randomDecoderInput(const DecoderSpec& spec, std::string& params, Rng& rng)
	{
		std::string input;
		const std::uint64_t variant = rng() % 100;
		if (variant < 80)
		{
			const std::string data = randomData(rng);
			EncoderSpec encoder = randomEncoderSpec(spec.hex, rng);
			// A valid encoding uses the decoder's options; a mutated one keeps its own.
			if (variant < 40) encoder.options = spec.options;
			input = encodePut(encoder, data);
			params += std::string(variant < 40 ? "valid" : "mutated") + " encoding by " + describe(encoder);
			if (variant >= 40)
			{
				if (spec.hex)
					mutateHex(input, rng);
				else
					mutateBase64(input, (spec.options & Poco::BASE64_URL_ENCODING) ? B64_URL_ALPHABET : B64_ALPHABET, rng);
			}
		}
		else
		{
			input = randomString(rng, spec.hex ? HEX_NOISE : B64_NOISE, 80);
			params += "random string";
		}
		return input;
	}

	void decodeCase(Case c, bool hex, Rng& rng)
	{
		const DecoderSpec spec = randomDecoderSpec(hex, rng);
		const std::string input = randomDecoderInput(spec, c.params, rng);
		const std::streamsize limit = pick(rng, READ_LIMITS);
		c.params += " " + describe(spec) + " readLimit=" + std::to_string(limit) + " input=" + escape(input);

		const DecodeResult reference = decodeGet(spec, input);
		_hash.add(reference.bytes);
		_hash.add(reference.error.value_or(""));
		if (reference.error) ++_decodeErrors;

		const DecodeResult bulk = decodeBulk(spec, input, limit, rng);
		if (bulk.error != reference.error)
			mismatch(c, "bulk decoding error differs", describe(reference), describe(bulk));
		if (!reference.error && bulk.bytes != reference.bytes)
			mismatch(c, "bulk decoding differs", describe(reference), describe(bulk));
		if (reference.error && !std::string_view(reference.bytes).starts_with(bulk.bytes))
			mismatch(c, "bulk decoding before the error is not a prefix of the reference", describe(reference), describe(bulk));

#ifndef NO_MEM_API
		const DecodeResult memory = decodeInMemory(spec, input);
		if (memory.error != reference.error)
			mismatch(c, "in-memory decoding error differs", describe(reference), describe(memory));
		if (!reference.error && memory.bytes != reference.bytes)
			mismatch(c, "in-memory decoding differs", describe(reference), describe(memory));
#endif
	}

	void failInjectCase(Case c, Rng& rng)
	{
		const bool hex = rng() % 2 != 0;
		const EncoderSpec spec = randomEncoderSpec(hex, rng);
		const std::string data = randomBytes(rng, uniform(rng, 0, 200));
		const std::string complete = encodePut(spec, data);
		const std::size_t sinkLimit = uniform(rng, 0, complete.size() + 2);
		const std::size_t limit = pick(rng, WRITE_LIMITS);
		c.params = describe(spec) + " sinkLimit=" + std::to_string(sinkLimit) + " writeLimit=" + std::to_string(limit)
			+ " data=" + escape(data) + " complete=" + escape(complete);
		const std::string expected = complete.substr(0, std::min(sinkLimit, complete.size()));

		LimitedSink referenceSink(sinkLimit);
		std::ostream referenceStream(&referenceSink);
		withEncoder(spec, referenceStream, [&data](std::ostream& enc) { writePut(enc, data); });
		_hash.add(referenceSink.content());
		if (referenceSink.content() != expected)
			mismatch(c, "put() sink content differs", escape(expected), escape(referenceSink.content()));

		LimitedSink bulkSink(sinkLimit);
		std::ostream bulkStream(&bulkSink);
		withEncoder(spec, bulkStream, [&](std::ostream& enc) { writeBulk(enc, data, limit, rng); });
		if (bulkSink.content() != expected)
			mismatch(c, "write() sink content differs", escape(expected), escape(bulkSink.content()));
	}

	// Checks that one read() of k bytes takes as much from the source as k get() calls.
	void consumeCase(Case c, Rng& rng)
	{
		const bool hex = rng() % 2 != 0;
		const DecoderSpec spec = randomDecoderSpec(hex, rng);
		const std::string input = randomDecoderInput(spec, c.params, rng);
		const std::size_t decodedLength = decodeGet(spec, input).bytes.size();
		const std::size_t k = uniform(rng, 0, decodedLength + 3);
		const bool piecewise = rng() % 2 != 0;
		const bool peekFirst = k > 0 && chance(rng, 15);
		c.params += " " + describe(spec) + " source=" + (piecewise ? "piecewise" : "istringstream")
			+ " k=" + std::to_string(k) + " peekFirst=" + std::to_string(peekFirst) + " input=" + escape(input);

		const ConsumeResult reference = decodeFromSource(spec, input, piecewise, [k](std::istream& dec, DecodeResult& result)
		{
			try
			{
				for (std::size_t i = 0; i < k; ++i)
				{
					const int ch = dec.get();
					if (ch == EOF_CHAR) break;
					result.bytes += static_cast<char>(ch);
				}
			}
			catch (const Poco::DataFormatException& exc)
			{
				result.error = firstLine(exc.message());
			}
		});
		_hash.add(reference.decoded.bytes);
		_hash.add(reference.decoded.error.value_or(""));
		_hash.add(reference.rest);
		if (reference.decoded.error) ++_decodeErrors;

		const ConsumeResult block = decodeFromSource(spec, input, piecewise, [k, peekFirst](std::istream& dec, DecodeResult& result)
		{
			if (k == 0) return;
			std::string buffer(k, '\0');
			try
			{
				if (peekFirst) dec.peek();
				dec.read(buffer.data(), static_cast<std::streamsize>(k));
				result.bytes = buffer.substr(0, static_cast<std::size_t>(dec.gcount()));
			}
			catch (const Poco::DataFormatException& exc)
			{
				result.error = firstLine(exc.message());
			}
		});

		const std::optional<std::string>& error = reference.decoded.error;
		if (block.decoded.error != error)
			mismatch(c, "block read error differs", describe(reference), describe(block));
		if (!error && block.decoded.bytes != reference.decoded.bytes)
			mismatch(c, "block read bytes differ", describe(reference), describe(block));
		if (error && !std::string_view(reference.decoded.bytes).starts_with(block.decoded.bytes))
			mismatch(c, "block read bytes before the error are not a prefix of the reference", describe(reference), describe(block));
		if (block.rest != reference.rest)
			mismatch(c, "rest of the source differs", describe(reference), describe(block));
		if (block.underflows != reference.underflows)
			mismatch(c, "underflow() count of the source differs", describe(reference), describe(block));
	}

	bool _failInject;
	bool _consumeCheck;
	Fnv1a _hash;
	std::uint64_t _cases = 0;
	std::uint64_t _decodeErrors = 0;
};


[[noreturn]] void usage(const char* prog)
{
	std::fprintf(stderr, "usage: %s <seed> <iterations> [--no-fail-inject] [--consume-check]\n", prog);
	std::exit(2);
}


std::uint64_t number(const char* prog, const char* text)
{
	char* end = nullptr;
	const unsigned long long value = std::strtoull(text, &end, 10);
	if (end == text || *end != '\0') usage(prog);
	return value;
}


} // namespace


int main(int argc, char** argv)
{
	if (argc < 3) usage(argv[0]);
	const std::uint64_t seed = number(argv[0], argv[1]);
	const std::uint64_t iterations = number(argv[0], argv[2]);
	bool failInject = true;
	bool consumeCheck = false;
	for (int i = 3; i < argc; ++i)
	{
		const std::string_view arg = argv[i];
		if (arg == "--no-fail-inject")
			failInject = false;
		else if (arg == "--consume-check")
			consumeCheck = true;
		else
			usage(argv[0]);
	}

	Rng rng(seed);
	Tester tester(failInject, consumeCheck);
	for (std::uint64_t i = 0; i < iterations; ++i)
	{
		const std::uint64_t kindDraw = rng() % 100;
		Rng caseRng(rng());
		try
		{
			tester.runCase(i, kindDraw, caseRng);
		}
		catch (const Poco::Exception& exc)
		{
			std::fprintf(stderr, "UNEXPECTED EXCEPTION iteration %llu: %s\n", static_cast<unsigned long long>(i), exc.displayText().c_str());
			return 1;
		}
		catch (const std::exception& exc)
		{
			std::fprintf(stderr, "UNEXPECTED EXCEPTION iteration %llu: %s\n", static_cast<unsigned long long>(i), exc.what());
			return 1;
		}
	}
	tester.printSummary();
	return 0;
}
