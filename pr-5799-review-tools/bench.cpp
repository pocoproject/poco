// Benchmark of the Poco Base64 and HexBinary coders (stream and in-memory paths).
//
// Usage: bench [--min-time-ms N] [--samples K] [substring-filter]
// Prints "<scenario> <size> <ns per call>" per scenario and size; size is the
// number of raw (decoded) bytes. Build with -DNO_MEM_API for a library without
// the static encode()/decode() functions.

#include "Poco/Base64Decoder.h"
#include "Poco/Base64Encoder.h"
#include "Poco/HexBinaryDecoder.h"
#include "Poco/HexBinaryEncoder.h"
#include "Poco/MemoryStream.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <istream>
#include <iterator>
#include <limits>
#include <optional>
#include <random>
#include <span>
#include <sstream>
#include <streambuf>
#include <string>
#include <string_view>
#include <vector>
#include <unistd.h>


namespace {


using Clock = std::chrono::steady_clock;

constexpr std::array<std::size_t, 5> ALL_SIZES{16, 32, 4096, 65536, 16777216};
constexpr std::array<std::size_t, 3> MSTREAM_SIZES{4096, 65536, 16777216};
constexpr std::array<std::size_t, 2> LINE_SIZES{65536, 16777216};
constexpr std::array<std::size_t, 1> CHAR_SIZES{65536};
constexpr std::array<std::size_t, 2> FILE_SIZES{65536, 16777216};
constexpr std::array<std::size_t, 1> CUSTOM_SOURCE_SIZES{65536};
constexpr std::size_t MAX_SIZE = 16777216;


struct Options
{
	std::chrono::milliseconds minTime{20};
	int samples = 3;
	std::string filter;
};


volatile std::uint64_t sink = 0;


std::uint64_t checksum(std::string_view result)
{
	if (result.empty()) return 0;
	return result.size()
		+ static_cast<unsigned char>(result.front())
		+ static_cast<unsigned char>(result[result.size() / 2])
		+ static_cast<unsigned char>(result.back());
}


template <typename Fn>
double nsPerCall(Fn& fn, const Options& opt)
{
	auto runFor = [&fn](std::uint64_t iterations)
	{
		std::uint64_t sum = 0;
		const auto start = Clock::now();
		for (std::uint64_t i = 0; i < iterations; ++i) sum += checksum(fn());
		const std::chrono::duration<double, std::nano> elapsed = Clock::now() - start;
		sink = sink + sum;
		return elapsed;
	};

	std::uint64_t iterations = 1;
	while (runFor(iterations) < opt.minTime) iterations *= 2;

	double best = std::numeric_limits<double>::infinity();
	for (int s = 0; s < opt.samples; ++s)
	{
		best = std::min(best, runFor(iterations).count() / static_cast<double>(iterations));
	}
	return best;
}


[[noreturn]] void fail(const char* name, std::size_t size, const char* what)
{
	std::fprintf(stderr, "%s %zu: %s\n", name, size, what);
	std::abort();
}


template <typename Fn, typename Check>
void run(const char* name, std::size_t size, const Options& opt, Fn fn, Check isCorrect)
{
	if (!isCorrect(fn())) fail(name, size, "result verification failed");
	std::printf("%s %zu %.1f\n", name, size, nsPerCall(fn, opt));
	std::fflush(stdout);
}


bool selected(const char* name, const Options& opt)
{
	return std::string_view(name).find(opt.filter) != std::string_view::npos;
}


std::string_view input(std::size_t size)
{
	static const std::string data = []
	{
		std::mt19937_64 rng(0x5799);
		std::string bytes(MAX_SIZE, '\0');
		for (char& c : bytes) c = static_cast<char>(rng());
		return bytes;
	}();
	return std::string_view(data).substr(0, size);
}


template <typename Encoder>
std::string encodeStream(std::string_view data, int lineLength)
{
	std::ostringstream os;
	Encoder enc(os);
	enc.rdbuf()->setLineLength(lineLength);
	enc.write(data.data(), static_cast<std::streamsize>(data.size()));
	enc.close();
	return std::move(os).str();
}


template <typename Decoder>
std::string decodeStream(std::string_view encoded)
{
	std::istringstream is{std::string(encoded)};
	Decoder dec(is);
	return std::string(std::istreambuf_iterator<char>(dec), std::istreambuf_iterator<char>());
}


template <typename Encoder, typename Decoder>
void encStream(const char* name, const Options& opt)
{
	if (!selected(name, opt)) return;
	for (std::size_t size : ALL_SIZES)
	{
		const std::string_view data = input(size);
		run(name, size, opt,
			[data]
			{
				std::ostringstream os;
				Encoder enc(os);
				enc.rdbuf()->setLineLength(0);
				enc.write(data.data(), static_cast<std::streamsize>(data.size()));
				enc.close();
				return std::move(os).str();
			},
			[data](const std::string& r) { return decodeStream<Decoder>(r) == data; });
	}
}


template <typename Encoder, typename Decoder>
void decStream(const char* name, const Options& opt)
{
	if (!selected(name, opt)) return;
	for (std::size_t size : ALL_SIZES)
	{
		const std::string_view data = input(size);
		const std::string encoded = encodeStream<Encoder>(data, 0);
		std::vector<char> buf(size);
		run(name, size, opt,
			[&encoded, &buf, name, size]
			{
				std::istringstream is(encoded);
				Decoder dec(is);
				dec.read(buf.data(), static_cast<std::streamsize>(size));
				if (dec.gcount() != static_cast<std::streamsize>(size)) fail(name, size, "short read");
				return std::string_view(buf.data(), size);
			},
			[data](std::string_view r) { return r == data; });
	}
}


template <typename Encoder, typename Decoder>
void encMStream(const char* name, std::span<const std::size_t> sizes, std::optional<int> lineLength, const Options& opt)
{
	if (!selected(name, opt)) return;
	for (std::size_t size : sizes)
	{
		const std::string_view data = input(size);
		// Enough for hex (2 per byte) and Base64 with CRLF after every 72 characters.
		std::vector<char> out(2 * size + 64);
		run(name, size, opt,
			[data, &out, lineLength]
			{
				Poco::MemoryOutputStream os(out.data(), static_cast<std::streamsize>(out.size()));
				Encoder enc(os);
				if (lineLength) enc.rdbuf()->setLineLength(*lineLength);
				enc.write(data.data(), static_cast<std::streamsize>(data.size()));
				enc.close();
				return std::string_view(out.data(), static_cast<std::size_t>(os.charsWritten()));
			},
			[data](std::string_view r) { return decodeStream<Decoder>(r) == data; });
	}
}


template <typename Encoder, typename Decoder>
void decMStream(const char* name, std::span<const std::size_t> sizes, int lineLength, const Options& opt)
{
	if (!selected(name, opt)) return;
	for (std::size_t size : sizes)
	{
		const std::string_view data = input(size);
		const std::string encoded = encodeStream<Encoder>(data, lineLength);
		std::vector<char> buf(size);
		run(name, size, opt,
			[&encoded, &buf, name, size]
			{
				Poco::MemoryInputStream is(encoded.data(), static_cast<std::streamsize>(encoded.size()));
				Decoder dec(is);
				dec.read(buf.data(), static_cast<std::streamsize>(size));
				if (dec.gcount() != static_cast<std::streamsize>(size)) fail(name, size, "short read");
				return std::string_view(buf.data(), size);
			},
			[data](std::string_view r) { return r == data; });
	}
}


template <typename Encoder, typename Decoder>
void encPut(const char* name, const Options& opt)
{
	if (!selected(name, opt)) return;
	for (std::size_t size : CHAR_SIZES)
	{
		const std::string_view data = input(size);
		std::vector<char> out(2 * size + 64);
		run(name, size, opt,
			[data, &out]
			{
				Poco::MemoryOutputStream os(out.data(), static_cast<std::streamsize>(out.size()));
				Encoder enc(os);
				enc.rdbuf()->setLineLength(0);
				for (char c : data) enc.put(c);
				enc.close();
				return std::string_view(out.data(), static_cast<std::size_t>(os.charsWritten()));
			},
			[data](std::string_view r) { return decodeStream<Decoder>(r) == data; });
	}
}


template <typename Encoder, typename Decoder>
void decGet(const char* name, const Options& opt)
{
	if (!selected(name, opt)) return;
	for (std::size_t size : CHAR_SIZES)
	{
		const std::string_view data = input(size);
		const std::string encoded = encodeStream<Encoder>(data, 0);
		std::vector<char> buf(size);
		run(name, size, opt,
			[&encoded, &buf, name, size]
			{
				Poco::MemoryInputStream is(encoded.data(), static_cast<std::streamsize>(encoded.size()));
				Decoder dec(is);
				std::size_t n = 0;
				for (int c = dec.get(); c != std::char_traits<char>::eof(); c = dec.get())
				{
					if (n == buf.size()) fail(name, size, "too many bytes");
					buf[n++] = static_cast<char>(c);
				}
				if (n != size) fail(name, size, "short read");
				return std::string_view(buf.data(), size);
			},
			[data](std::string_view r) { return r == data; });
	}
}


// Delivers its data in pieces of 64 characters, as a socket stream buffer does.
class PiecewiseBuf: public std::streambuf
{
public:
	explicit PiecewiseBuf(std::string_view data): _data(data)
	{
	}

	void reset()
	{
		_pos = 0;
		setg(nullptr, nullptr, nullptr);
	}

protected:
	int_type underflow() override
	{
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
};


// Has no get area, so in_avail() is always 0.
class UnbufferedBuf: public std::streambuf
{
public:
	explicit UnbufferedBuf(std::string_view data): _data(data)
	{
	}

	void reset()
	{
		_pos = 0;
	}

protected:
	int_type underflow() override
	{
		return _pos < _data.size() ? traits_type::to_int_type(_data[_pos]) : traits_type::eof();
	}

	int_type uflow() override
	{
		return _pos < _data.size() ? traits_type::to_int_type(_data[_pos++]) : traits_type::eof();
	}

private:
	std::string_view _data;
	std::size_t _pos = 0;
};


// A file under /tmp that holds the given content; removed by the destructor.
class TempFile
{
public:
	explicit TempFile(std::string_view content)
	{
		char path[] = "/tmp/poco-bench-XXXXXX";
		const int fd = ::mkstemp(path);
		if (fd < 0) fail(path, content.size(), "cannot create temporary file");
		::close(fd);
		_path = path;
		std::ofstream file(_path, std::ios::binary);
		file.write(content.data(), static_cast<std::streamsize>(content.size()));
		if (!file) fail(path, content.size(), "cannot write temporary file");
	}

	~TempFile()
	{
		std::remove(_path.c_str());
	}

	TempFile(const TempFile&) = delete;
	TempFile& operator = (const TempFile&) = delete;

	const std::string& path() const
	{
		return _path;
	}

private:
	std::string _path;
};


// One read() of size bytes per call from source, which rewind() sets back to the start.
template <typename Decoder, typename Rewind>
void decFromSource(const char* name, std::size_t size, std::istream& source, Rewind rewind, const Options& opt)
{
	const std::string_view data = input(size);
	std::vector<char> buf(size);
	run(name, size, opt,
		[&source, &rewind, &buf, name, size]
		{
			rewind();
			Decoder dec(source);
			dec.read(buf.data(), static_cast<std::streamsize>(size));
			if (dec.gcount() != static_cast<std::streamsize>(size)) fail(name, size, "short read");
			return std::string_view(buf.data(), size);
		},
		[data](std::string_view r) { return r == data; });
}


template <typename Encoder, typename Decoder>
void decFile(const char* name, const Options& opt)
{
	if (!selected(name, opt)) return;
	for (std::size_t size : FILE_SIZES)
	{
		const TempFile file(encodeStream<Encoder>(input(size), 0));
		std::ifstream source(file.path(), std::ios::binary);
		if (!source) fail(name, size, "cannot open temporary file");
		decFromSource<Decoder>(name, size, source,
			[&source]
			{
				source.clear();
				source.seekg(0);
			},
			opt);
	}
}


template <typename Encoder, typename Decoder, typename SourceBuf>
void decCustomSource(const char* name, const Options& opt)
{
	if (!selected(name, opt)) return;
	for (std::size_t size : CUSTOM_SOURCE_SIZES)
	{
		const std::string encoded = encodeStream<Encoder>(input(size), 0);
		SourceBuf sourceBuf(encoded);
		std::istream source(&sourceBuf);
		decFromSource<Decoder>(name, size, source, [&sourceBuf] { sourceBuf.reset(); }, opt);
	}
}


#ifndef NO_MEM_API


template <typename Encoder, typename Decoder>
void encMem(const char* name, const Options& opt)
{
	if (!selected(name, opt)) return;
	for (std::size_t size : ALL_SIZES)
	{
		const std::string_view data = input(size);
		run(name, size, opt,
			[data] { return Encoder::encode(data); },
			[data](const std::string& r) { return decodeStream<Decoder>(r) == data; });
	}
}


template <typename Encoder, typename Decoder>
void decMem(const char* name, const Options& opt)
{
	if (!selected(name, opt)) return;
	for (std::size_t size : ALL_SIZES)
	{
		const std::string_view data = input(size);
		const std::string encoded = encodeStream<Encoder>(data, 0);
		run(name, size, opt,
			[&encoded] { return Decoder::decode(encoded); },
			[data](const std::string& r) { return r == data; });
	}
}


#endif // NO_MEM_API


[[noreturn]] void usage(const char* prog)
{
	std::fprintf(stderr, "usage: %s [--min-time-ms N] [--samples K] [substring-filter]\n", prog);
	std::exit(2);
}


int positiveNumber(const char* prog, const char* text)
{
	char* end = nullptr;
	const long value = std::strtol(text, &end, 10);
	if (end == text || *end != '\0' || value < 1 || value > std::numeric_limits<int>::max()) usage(prog);
	return static_cast<int>(value);
}


} // namespace


int main(int argc, char** argv)
{
	using Poco::Base64Decoder;
	using Poco::Base64Encoder;
	using Poco::HexBinaryDecoder;
	using Poco::HexBinaryEncoder;

	Options opt;
	bool haveFilter = false;
	for (int i = 1; i < argc; ++i)
	{
		const std::string_view arg = argv[i];
		if (arg == "--min-time-ms" && i + 1 < argc)
			opt.minTime = std::chrono::milliseconds(positiveNumber(argv[0], argv[++i]));
		else if (arg == "--samples" && i + 1 < argc)
			opt.samples = positiveNumber(argv[0], argv[++i]);
		else if (!arg.starts_with("--") && !haveFilter)
		{
			opt.filter = arg;
			haveFilter = true;
		}
		else
			usage(argv[0]);
	}

	encStream<HexBinaryEncoder, HexBinaryDecoder>("hex_enc_stream", opt);
	encStream<Base64Encoder, Base64Decoder>("b64_enc_stream", opt);
	decStream<HexBinaryEncoder, HexBinaryDecoder>("hex_dec_stream", opt);
	decStream<Base64Encoder, Base64Decoder>("b64_dec_stream", opt);

	encMStream<HexBinaryEncoder, HexBinaryDecoder>("hex_enc_mstream", MSTREAM_SIZES, 0, opt);
	encMStream<Base64Encoder, Base64Decoder>("b64_enc_mstream", MSTREAM_SIZES, 0, opt);
	decMStream<HexBinaryEncoder, HexBinaryDecoder>("hex_dec_mstream", MSTREAM_SIZES, 0, opt);
	decMStream<Base64Encoder, Base64Decoder>("b64_dec_mstream", MSTREAM_SIZES, 0, opt);

	encMStream<Base64Encoder, Base64Decoder>("b64_enc_mstream_l72", LINE_SIZES, std::nullopt, opt);
	decMStream<Base64Encoder, Base64Decoder>("b64_dec_mstream_l76", LINE_SIZES, 76, opt);

	encPut<HexBinaryEncoder, HexBinaryDecoder>("hex_enc_put", opt);
	encPut<Base64Encoder, Base64Decoder>("b64_enc_put", opt);
	decGet<HexBinaryEncoder, HexBinaryDecoder>("hex_dec_get", opt);
	decGet<Base64Encoder, Base64Decoder>("b64_dec_get", opt);

	decFile<HexBinaryEncoder, HexBinaryDecoder>("hex_dec_filebuf", opt);
	decFile<Base64Encoder, Base64Decoder>("b64_dec_filebuf", opt);
	decCustomSource<HexBinaryEncoder, HexBinaryDecoder, PiecewiseBuf>("hex_dec_smallbuf", opt);
	decCustomSource<Base64Encoder, Base64Decoder, PiecewiseBuf>("b64_dec_smallbuf", opt);
	decCustomSource<HexBinaryEncoder, HexBinaryDecoder, UnbufferedBuf>("hex_dec_unbuf", opt);
	decCustomSource<Base64Encoder, Base64Decoder, UnbufferedBuf>("b64_dec_unbuf", opt);

#ifndef NO_MEM_API
	encMem<HexBinaryEncoder, HexBinaryDecoder>("hex_enc_mem", opt);
	decMem<HexBinaryEncoder, HexBinaryDecoder>("hex_dec_mem", opt);
	encMem<Base64Encoder, Base64Decoder>("b64_enc_mem", opt);
	decMem<Base64Encoder, Base64Decoder>("b64_dec_mem", opt);
#endif

	return 0;
}
