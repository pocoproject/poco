//
// TestPreprocessor.cpp
//
// The program that UtilityTest starts in place of a preprocessor. It writes
// the file named by its last argument to the file named by its first
// argument, with line markers, and expands each line #include "<name>",
// a file only once.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ostream>
#include <set>
#include <span>
#include <string>
#include <string_view>


namespace {
	constexpr std::string_view INCLUDE_BEGIN("#include \"");


	[[nodiscard]] bool expand(const std::filesystem::path& file, std::ostream& out, std::set<std::filesystem::path>& read)
	{
		std::ifstream in(file);
		if (!in) return false;
		read.insert(std::filesystem::weakly_canonical(file));
		std::string line;
		int lineNumber = 0;
		while (std::getline(in, line))
		{
			++lineNumber;
			if (!line.starts_with(INCLUDE_BEGIN) || line.size() <= INCLUDE_BEGIN.size() || !line.ends_with('"'))
			{
				out << line << '\n';
				continue;
			}
			const std::filesystem::path name(line.substr(INCLUDE_BEGIN.size(), line.size() - INCLUDE_BEGIN.size() - 1));
			const std::filesystem::path included = name.is_absolute() ? name : file.parent_path() / name;
			// std::quoted() doubles the backslashes, as a preprocessor does in a line marker.
			out << "# 1 " << std::quoted(included.string()) << " 1\n";
			if (!read.contains(std::filesystem::weakly_canonical(included)) && !expand(included, out, read))
				return false;
			out << "# " << lineNumber + 1 << ' ' << std::quoted(file.string()) << " 2\n";
		}
		return true;
	}
}


int main(int argc, char** argv)
{
	// The program name, the output file and the file to preprocess.
	constexpr std::size_t MIN_ARGUMENTS = 3;
	const std::span<char*> arguments(argv, static_cast<std::size_t>(argc));
	if (arguments.size() < MIN_ARGUMENTS) return EXIT_FAILURE;

	try
	{
		std::ofstream out(arguments[1]);
		const std::filesystem::path file(arguments.back());
		out << "# 1 " << std::quoted(file.string()) << '\n';
		std::set<std::filesystem::path> read;
		if (!expand(file, out, read)) return EXIT_FAILURE;
		out.close();
		return out ? EXIT_SUCCESS : EXIT_FAILURE;
	}
	catch (const std::exception&)
	{
		return EXIT_FAILURE;
	}
}
