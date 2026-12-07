// Reference benchmark of the Botan 3 and OpenSSL Base64 and hex coders, with
// the same command line, timing method and output format as bench.cpp.
//
// Usage: bench-ref [--min-time-ms N] [--samples K] [substring-filter]

#include <botan/base64.h>
#include <botan/hex.h>
#include <openssl/evp.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <string>
#include <string_view>
#include <vector>


namespace {


using Clock = std::chrono::steady_clock;

constexpr std::array<std::size_t, 5> ALL_SIZES{16, 32, 4096, 65536, 16777216};
constexpr std::size_t MAX_SIZE = 16777216;


struct Options
{
	std::chrono::milliseconds minTime{20};
	int samples = 3;
	std::string filter;
};


volatile std::uint64_t sink = 0;


template <typename Bytes>
std::string_view asView(const Bytes& bytes)
{
	return std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}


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
		for (std::uint64_t i = 0; i < iterations; ++i) sum += checksum(asView(fn()));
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
	if (!isCorrect(asView(fn()))) fail(name, size, "result verification failed");
	std::printf("%s %zu %.1f\n", name, size, nsPerCall(fn, opt));
	std::fflush(stdout);
}


bool selected(const char* name, const Options& opt)
{
	return std::string_view(name).find(opt.filter) != std::string_view::npos;
}


// The same bytes as in bench.cpp.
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


const std::uint8_t* bytesOf(std::string_view data)
{
	return reinterpret_cast<const std::uint8_t*>(data.data());
}


void botanHexEnc(const Options& opt)
{
	const char* name = "botan_hex_enc";
	if (!selected(name, opt)) return;
	for (std::size_t size : ALL_SIZES)
	{
		const std::string_view data = input(size);
		run(name, size, opt,
			[data] { return Botan::hex_encode(bytesOf(data), data.size(), false); },
			[data](std::string_view r) { return asView(Botan::hex_decode(r)) == data; });
	}
}


void botanHexDec(const Options& opt)
{
	const char* name = "botan_hex_dec";
	if (!selected(name, opt)) return;
	for (std::size_t size : ALL_SIZES)
	{
		const std::string_view data = input(size);
		const std::string encoded = Botan::hex_encode(bytesOf(data), data.size(), false);
		run(name, size, opt,
			[&encoded] { return Botan::hex_decode(std::string_view(encoded)); },
			[data](std::string_view r) { return r == data; });
	}
}


void botanB64Enc(const Options& opt)
{
	const char* name = "botan_b64_enc";
	if (!selected(name, opt)) return;
	for (std::size_t size : ALL_SIZES)
	{
		const std::string_view data = input(size);
		run(name, size, opt,
			[data] { return Botan::base64_encode(bytesOf(data), data.size()); },
			[data](std::string_view r) { return asView(Botan::base64_decode(r)) == data; });
	}
}


void botanB64Dec(const Options& opt)
{
	const char* name = "botan_b64_dec";
	if (!selected(name, opt)) return;
	for (std::size_t size : ALL_SIZES)
	{
		const std::string_view data = input(size);
		const std::string encoded = Botan::base64_encode(bytesOf(data), data.size());
		run(name, size, opt,
			[&encoded] { return Botan::base64_decode(std::string_view(encoded)); },
			[data](std::string_view r) { return r == data; });
	}
}


void opensslB64Enc(const Options& opt)
{
	const char* name = "openssl_b64_enc";
	if (!selected(name, opt)) return;
	for (std::size_t size : ALL_SIZES)
	{
		const std::string_view data = input(size);
		// EVP_EncodeBlock writes 4 characters per started group and a terminating NUL.
		std::vector<unsigned char> out(4 * ((size + 2) / 3) + 1);
		run(name, size, opt,
			[data, &out]
			{
				const int n = EVP_EncodeBlock(out.data(), bytesOf(data), static_cast<int>(data.size()));
				return std::string_view(reinterpret_cast<const char*>(out.data()), static_cast<std::size_t>(n));
			},
			[data](std::string_view r) { return asView(Botan::base64_decode(r)) == data; });
	}
}


void opensslB64Dec(const Options& opt)
{
	const char* name = "openssl_b64_dec";
	if (!selected(name, opt)) return;
	for (std::size_t size : ALL_SIZES)
	{
		const std::string_view data = input(size);
		const std::string encoded = Botan::base64_encode(bytesOf(data), data.size());
		// EVP_DecodeBlock writes 3 bytes per group, padding included.
		std::vector<unsigned char> out(3 * (encoded.size() / 4) + 3);
		run(name, size, opt,
			[&encoded, &out, name, size]
			{
				const int n = EVP_DecodeBlock(out.data(), bytesOf(encoded), static_cast<int>(encoded.size()));
				if (n < 0) fail(name, size, "EVP_DecodeBlock failed");
				return std::string_view(reinterpret_cast<const char*>(out.data()), static_cast<std::size_t>(n));
			},
			[data](std::string_view r) { return r.size() >= data.size() && r.substr(0, data.size()) == data; });
	}
}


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

	botanHexEnc(opt);
	botanHexDec(opt);
	botanB64Enc(opt);
	botanB64Dec(opt);
	opensslB64Enc(opt);
	opensslB64Dec(opt);

	return 0;
}
