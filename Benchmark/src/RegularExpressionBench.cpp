//
// RegularExpressionBench.cpp
//
// Benchmarks comparing Poco::RegularExpression with std::regex
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include <benchmark/benchmark.h>
#include "Poco/Random.h"
#include "Poco/RegularExpression.h"
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <regex>
#include <string>
#include <vector>


using Poco::RegularExpression;


namespace {


//
// Both engines get the same patterns and the same subjects. The patterns stay within the syntax
// that PCRE2 and ECMAScript share. Before a benchmark is timed, the results of both engines are
// compared, and the benchmark is skipped with an error if they differ.
//
// Naming: Regex_<Implementation>_<Test>
//


struct PocoEngine
	/// Poco::RegularExpression behind the interface that the benchmarks use.
{
	static constexpr const char* NAME = "Poco";

	using Regex = RegularExpression;
	using Captures = RegularExpression::MatchVec;

	[[nodiscard]] static int options(bool caseless);
		/// Returns the options of a pattern that ignores case, or of one that does not.

	[[nodiscard]] static bool matches(const Regex& re, const std::string& subject);
		/// Returns true if the complete subject matches.

	[[nodiscard]] static std::size_t capture(const Regex& re, const std::string& subject, Captures& captures);
		/// Stores the positions of the first match and of its groups in captures.
		/// Returns their number.

	[[nodiscard]] static std::vector<std::string> groups(const Regex& re, const std::string& subject);
		/// Returns the first match and its groups as strings.

	[[nodiscard]] static std::size_t search(const Regex& re, const std::string& subject);
		/// Returns the position of the first match.

	[[nodiscard]] static std::size_t count(const Regex& re, const std::string& subject);
		/// Returns the number of matches.

	[[nodiscard]] static std::string replace(const Regex& re, const std::string& subject, const std::string& replacement);
		/// Returns the subject with all matches replaced.
		/// subst() works in place, so the subject is copied first.
};


struct StdEngine
	/// std::regex behind the interface that the benchmarks use.
{
	static constexpr const char* NAME = "Std";

	using Regex = std::regex;
	using Captures = std::smatch;

	[[nodiscard]] static std::regex::flag_type options(bool caseless);

	[[nodiscard]] static bool matches(const Regex& re, const std::string& subject);

	[[nodiscard]] static std::size_t capture(const Regex& re, const std::string& subject, Captures& captures);

	[[nodiscard]] static std::vector<std::string> groups(const Regex& re, const std::string& subject);
		/// Returns the first match and its groups as strings.

	[[nodiscard]] static std::size_t search(const Regex& re, const std::string& subject);

	[[nodiscard]] static std::size_t count(const Regex& re, const std::string& subject);

	[[nodiscard]] static std::string replace(const Regex& re, const std::string& subject, const std::string& replacement);
};


int PocoEngine::options(bool caseless)
{
	return caseless ? RegularExpression::RE_CASELESS : 0;
}


bool PocoEngine::matches(const Regex& re, const std::string& subject)
{
	return re.match(subject);
}


std::size_t PocoEngine::capture(const Regex& re, const std::string& subject, Captures& captures)
{
	return static_cast<std::size_t>(re.match(subject, 0, captures));
}


std::vector<std::string> PocoEngine::groups(const Regex& re, const std::string& subject)
{
	std::vector<std::string> result;
	re.split(subject, result);
	return result;
}


std::size_t PocoEngine::search(const Regex& re, const std::string& subject)
{
	RegularExpression::Match match;
	re.match(subject, match);
	return match.offset;
}


std::size_t PocoEngine::count(const Regex& re, const std::string& subject)
{
	std::size_t result = 0;
	std::string::size_type offset = 0;
	RegularExpression::Match match;
	while (offset < subject.size() && re.match(subject, offset, match) > 0)
	{
		++result;
		offset = match.offset + (match.length > 0 ? match.length : 1);
	}
	return result;
}


std::string PocoEngine::replace(const Regex& re, const std::string& subject, const std::string& replacement)
{
	std::string result(subject);
	re.subst(result, replacement, RegularExpression::RE_GLOBAL);
	return result;
}


std::regex::flag_type StdEngine::options(bool caseless)
{
	return caseless ? (std::regex::ECMAScript | std::regex::icase) : std::regex::ECMAScript;
}


bool StdEngine::matches(const Regex& re, const std::string& subject)
{
	return std::regex_match(subject, re);
}


std::size_t StdEngine::capture(const Regex& re, const std::string& subject, Captures& captures)
{
	return std::regex_search(subject, captures, re) ? captures.size() : 0;
}


std::vector<std::string> StdEngine::groups(const Regex& re, const std::string& subject)
{
	std::vector<std::string> result;
	std::smatch match;
	if (std::regex_search(subject, match, re))
	{
		for (const auto& group: match)
			result.push_back(group.str());
	}
	return result;
}


std::size_t StdEngine::search(const Regex& re, const std::string& subject)
{
	std::smatch match;
	return std::regex_search(subject, match, re) ? static_cast<std::size_t>(match.position(0)) : std::string::npos;
}


std::size_t StdEngine::count(const Regex& re, const std::string& subject)
{
	return static_cast<std::size_t>(std::distance(std::sregex_iterator(subject.begin(), subject.end(), re), std::sregex_iterator()));
}


std::string StdEngine::replace(const Regex& re, const std::string& subject, const std::string& replacement)
{
	return std::regex_replace(subject, re, replacement);
}


struct LineCase
	/// A pattern for a short subject.
{
	const char* name;
	const char* pattern;
	const char* match;    // a subject that the pattern matches completely
	const char* mismatch; // a subject that the pattern does not match completely
};


constexpr LineCase LINE_CASES[] =
{
	{
		"Date",
		R"((\d{4})-(\d{2})-(\d{2}))",
		"2026-12-01",
		"2026-12-0x"
	},
	{
		"Email",
		R"(([a-zA-Z0-9._%+-]+)@([a-zA-Z0-9.-]+)\.([a-zA-Z]{2,}))",
		"john.doe@mail.example.com",
		"john.doe@mail.example.c"
	},
	{
		"IPv4",
		R"((?:(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\.){3}(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d))",
		"192.168.100.254",
		"192.168.100.256"
	},
	{
		"URI",
		R"(([a-z][a-z0-9+.-]*)://([^/?#:]+)(?::(\d+))?([^?#]*)(?:\?([^#]*))?(?:#(.*))?)",
		"https://pocoproject.org:8443/docs/Poco.RegularExpression.html?name=value&other=42#details",
		"https//pocoproject.org:8443/docs/Poco.RegularExpression.html?name=value&other=42#details"
	},
	{
		"LogLine",
		R"((\d{4}-\d{2}-\d{2}) (\d{2}:\d{2}:\d{2})\.(\d{3}) \[([^\]]+)\] (\w+) ([\w.]+): (.*))",
		"2026-12-01 10:14:43.123 [worker-7] ERROR net.http: connection to 10.0.3.17:8080 refused after 3 attempts",
		"2026-12-01 10:14:43.123 [worker-7] net.http: connection to 10.0.3.17:8080 refused after 3 attempts"
	}
};


struct TextCase
	/// A pattern for a text of many lines.
{
	const char* name;
	const char* pattern;
	bool caseless;
	const char* replacement; // nullptr: no replacement benchmark
};


// The match is in the last line of the text only.
constexpr TextCase SEARCH_CASES[] =
{
	{"Literal", "disk failure", false, nullptr},
	{"Pattern", R"(([A-Z]+) ([\w.]+): disk failure code=(\w+))", false, nullptr}
};


constexpr const char* NUMBER_PATTERN = R"(\d+)";


// The matches are all over the text.
constexpr TextCase SCAN_CASES[] =
{
	{"Number", NUMBER_PATTERN, false, "#"},
	{"Email", R"(([a-zA-Z0-9._%+-]+)@([a-zA-Z0-9.-]+)\.([a-zA-Z]{2,}))", false, "$2:$1"},
	{"Keyword", "ERROR|WARN|FATAL", false, nullptr},
	{"Caseless", "error", true, nullptr}
};


// a few lines, a text that fits into the first-level cache, and a large text
constexpr std::int64_t TEXT_SIZES[] = {1024, 8 * 1024, 64 * 1024};


// the subject of Replace_None: a short line without a match of NUMBER_PATTERN
constexpr const char* NO_NUMBER_LINE = "connection to the database refused, retrying later";


// the same text in every run
constexpr Poco::UInt32 TEXT_SEED = 12345;


[[nodiscard]] const std::string& logText(std::size_t size)
	/// Returns a log of the given size. Its last line is the only one that reports
	/// a disk failure, and its first lines have every message once.
{
	static std::map<std::size_t, std::string> texts;
	std::string& text = texts[size];
	if (!text.empty()) return text;

	static const std::string LAST_LINE = "2026-12-01 23:59:59.999 [main] FATAL storage.raid: disk failure code=E1234\n";
	constexpr const char* LEVELS[] = {"INFO", "DEBUG", "INFO", "WARN", "INFO", "DEBUG", "INFO", "ERROR"};
	constexpr const char* SOURCES[] = {"net.http", "data.sql", "util.timer", "app.session"};
	constexpr const char* MESSAGES[] =
	{
		"request 4711 from 10.0.3.17 took 12.5 ms",
		"user john.doe@example.com logged in",
		"connection pool has 8 of 32 sessions in use",
		"an error occurred, retrying in 250 ms",
		"mail to jane_roe+news@mail.example.org queued",
		"cache holds 1024 entries"
	};

	Poco::Random random;
	random.seed(TEXT_SEED);

	unsigned line = 0;
	while (text.size() + LAST_LINE.size() < size)
	{
		text += "2026-12-01 10:";
		text += std::to_string(10 + line / 60 % 50);
		text += ':';
		text += std::to_string(10 + line % 50);
		text += '.';
		text += std::to_string(100 + random.next(900));
		text += " [worker-";
		text += std::to_string(random.next(16));
		text += "] ";
		text += LEVELS[random.next(static_cast<Poco::UInt32>(std::size(LEVELS)))];
		text += ' ';
		text += SOURCES[random.next(static_cast<Poco::UInt32>(std::size(SOURCES)))];
		text += ": ";
		text += MESSAGES[line % std::size(MESSAGES)];
		text += '\n';
		++line;
	}
	text.resize(size - LAST_LINE.size(), ' ');
	text += LAST_LINE;
	return text;
}


[[nodiscard]] bool consistent(const std::string& test, const std::function<bool()>& sameResults)
	/// Returns true if both engines have the same results in a test.
	/// Every test is checked once.
{
	static std::map<std::string, bool> checked;
	auto it = checked.find(test);
	if (it == checked.end())
		it = checked.emplace(test, sameResults()).first;
	return it->second;
}


template <typename Check>
[[nodiscard]] bool sameResults(const char* pattern, bool caseless, Check check)
	/// Returns true if check has the same result for both engines.
	/// It takes an engine and its regular expression.
{
	const PocoEngine::Regex pocoRegex(pattern, PocoEngine::options(caseless));
	const StdEngine::Regex stdRegex(pattern, StdEngine::options(caseless));
	return check(PocoEngine(), pocoRegex) == check(StdEngine(), stdRegex);
}


template <typename Engine>
void compile(benchmark::State& state, const LineCase& test)
	/// Constructs a regular expression from a pattern.
{
	const std::string pattern(test.pattern);
	for (auto _ : state)
	{
		typename Engine::Regex re(pattern, Engine::options(false));
		benchmark::DoNotOptimize(re);
	}
}


template <typename Engine>
void match(benchmark::State& state, const LineCase& test, const char* text, bool expected)
	/// Matches a complete subject.
{
	const std::string subject(text);
	const typename Engine::Regex re(test.pattern, Engine::options(false));
	if (Engine::matches(re, subject) != expected)
	{
		state.SkipWithError("unexpected result");
		return;
	}
	for (auto _ : state)
	{
		bool result = Engine::matches(re, subject);
		benchmark::DoNotOptimize(result);
	}
}


template <typename Engine>
void capture(benchmark::State& state, const LineCase& test)
	/// Finds the positions of the groups in a subject.
{
	const std::string subject(test.match);
	const typename Engine::Regex re(test.pattern, Engine::options(false));
	const bool same = consistent(std::string("Capture_") + test.name, [&test, &subject]
	{
		return sameResults(test.pattern, false, [&subject](auto engine, const auto& regex)
		{
			return engine.groups(regex, subject);
		});
	});
	if (!same)
	{
		state.SkipWithError("the engines have different results");
		return;
	}
	typename Engine::Captures captures;
	for (auto _ : state)
	{
		std::size_t result = Engine::capture(re, subject, captures);
		benchmark::DoNotOptimize(result);
		benchmark::DoNotOptimize(captures);
	}
}


void setThroughput(benchmark::State& state)
	/// Reports the throughput. The size of the text is the argument of the benchmark.
{
	state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) * state.range(0));
}


template <typename Engine>
void search(benchmark::State& state, const TextCase& test)
	/// Finds the first match in a text. The match is in the last line.
{
	const std::string& text = logText(static_cast<std::size_t>(state.range(0)));
	const typename Engine::Regex re(test.pattern, Engine::options(test.caseless));
	const bool same = consistent(std::string("Search_") + test.name + std::to_string(text.size()), [&test, &text]
	{
		return sameResults(test.pattern, test.caseless, [&text](auto engine, const auto& regex)
		{
			return engine.search(regex, text);
		});
	});
	if (!same || Engine::search(re, text) == std::string::npos)
	{
		state.SkipWithError("the engines have different results, or there is no match");
		return;
	}
	for (auto _ : state)
	{
		std::size_t result = Engine::search(re, text);
		benchmark::DoNotOptimize(result);
	}
	setThroughput(state);
}


template <typename Engine>
void findAll(benchmark::State& state, const TextCase& test)
	/// Counts the matches in a text.
{
	const std::string& text = logText(static_cast<std::size_t>(state.range(0)));
	const typename Engine::Regex re(test.pattern, Engine::options(test.caseless));
	const bool same = consistent(std::string("FindAll_") + test.name + std::to_string(text.size()), [&test, &text]
	{
		return sameResults(test.pattern, test.caseless, [&text](auto engine, const auto& regex)
		{
			return engine.count(regex, text);
		});
	});
	if (!same || Engine::count(re, text) == 0)
	{
		state.SkipWithError("the engines have different results, or there is no match");
		return;
	}
	std::size_t matches = 0;
	for (auto _ : state)
	{
		matches = Engine::count(re, text);
		benchmark::DoNotOptimize(matches);
	}
	state.counters["matches"] = static_cast<double>(matches);
	setThroughput(state);
}


template <typename Engine>
void replaceAll(benchmark::State& state, const TextCase& test)
	/// Replaces all matches in a text.
{
	const std::string& text = logText(static_cast<std::size_t>(state.range(0)));
	const std::string replacement(test.replacement);
	const typename Engine::Regex re(test.pattern, Engine::options(test.caseless));
	const bool same = consistent(std::string("Replace_") + test.name + std::to_string(text.size()), [&test, &text, &replacement]
	{
		return sameResults(test.pattern, test.caseless, [&text, &replacement](auto engine, const auto& regex)
		{
			return engine.replace(regex, text, replacement);
		});
	});
	if (!same || Engine::replace(re, text, replacement) == text)
	{
		state.SkipWithError("the engines have different results, or there is no match");
		return;
	}
	for (auto _ : state)
	{
		std::string result = Engine::replace(re, text, replacement);
		benchmark::DoNotOptimize(result);
	}
	setThroughput(state);
}


template <typename Engine>
void replaceNone(benchmark::State& state)
	/// Replaces the matches in a short line that has none.
{
	const std::string subject(NO_NUMBER_LINE);
	const std::string replacement("#");
	const typename Engine::Regex re(NUMBER_PATTERN, Engine::options(false));
	if (Engine::replace(re, subject, replacement) != subject)
	{
		state.SkipWithError("unexpected match");
		return;
	}
	for (auto _ : state)
	{
		std::string result = Engine::replace(re, subject, replacement);
		benchmark::DoNotOptimize(result);
	}
}


template <typename Engine>
void registerBenchmarks()
	/// Registers the benchmarks of one engine.
{
	const std::string prefix = std::string("Regex_") + Engine::NAME + "_";
	for (const auto& test: LINE_CASES)
	{
		const LineCase* pTest = &test;
		benchmark::RegisterBenchmark(prefix + "Compile_" + test.name, [pTest](benchmark::State& state) { compile<Engine>(state, *pTest); });
		benchmark::RegisterBenchmark(prefix + "Match_" + test.name, [pTest](benchmark::State& state) { match<Engine>(state, *pTest, pTest->match, true); });
		benchmark::RegisterBenchmark(prefix + "Mismatch_" + test.name, [pTest](benchmark::State& state) { match<Engine>(state, *pTest, pTest->mismatch, false); });
		benchmark::RegisterBenchmark(prefix + "Capture_" + test.name, [pTest](benchmark::State& state) { capture<Engine>(state, *pTest); });
	}
	for (const auto& test: SEARCH_CASES)
	{
		const TextCase* pTest = &test;
		benchmark::RegisterBenchmark(prefix + "Search_" + test.name, [pTest](benchmark::State& state) { search<Engine>(state, *pTest); })
			->ArgsProduct({{std::begin(TEXT_SIZES), std::end(TEXT_SIZES)}});
	}
	for (const auto& test: SCAN_CASES)
	{
		const TextCase* pTest = &test;
		benchmark::RegisterBenchmark(prefix + "FindAll_" + test.name, [pTest](benchmark::State& state) { findAll<Engine>(state, *pTest); })
			->ArgsProduct({{std::begin(TEXT_SIZES), std::end(TEXT_SIZES)}});
		if (test.replacement != nullptr)
		{
			benchmark::RegisterBenchmark(prefix + "Replace_" + test.name, [pTest](benchmark::State& state) { replaceAll<Engine>(state, *pTest); })
				->ArgsProduct({{std::begin(TEXT_SIZES), std::end(TEXT_SIZES)}});
		}
	}
	benchmark::RegisterBenchmark(prefix + "Replace_None", replaceNone<Engine>);
}


bool registerRegularExpressionBenchmarks()
{
	registerBenchmarks<PocoEngine>();
	registerBenchmarks<StdEngine>();
	return true;
}


[[maybe_unused]] const bool REGULAR_EXPRESSION_BENCHMARKS_REGISTERED = registerRegularExpressionBenchmarks();


} // namespace
