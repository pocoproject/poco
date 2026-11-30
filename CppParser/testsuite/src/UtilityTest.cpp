//
// UtilityTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "UtilityTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestCase.h"
#include "CppUnit/TestSuite.h"
#include "Poco/CppParser/NameSpace.h"
#include "Poco/CppParser/Symbol.h"
#include "Poco/CppParser/Utility.h"
#include "Poco/Environment.h"
#include "Poco/Exception.h"
#include "Poco/File.h"
#include "Poco/NumberFormatter.h"
#include "Poco/Path.h"
#include "Poco/String.h"
#include "Poco/TemporaryFile.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>


using Poco::CppParser::NameSpace;
using Poco::CppParser::Utility;
using Poco::Environment;
using Poco::File;
using Poco::NumberFormatter;
using Poco::Path;
using Poco::TemporaryFile;
using namespace std::string_literals;


namespace {
#if defined(_WIN32)
	constexpr bool CASELESS_SEARCH = true;
#else
	constexpr bool CASELESS_SEARCH = false;
#endif


	class FileListUtility: public Utility
		/// Gives the tests the file list that Utility::parseDir() parses.
	{
	public:
		FileListUtility() = delete;
		~FileListUtility() = delete;

		using Utility::buildFileList;
	};


	class PreprocessUtility: public Utility
		/// Gives the tests the preprocessor call of Utility::parse().
	{
	public:
		PreprocessUtility() = delete;
		~PreprocessUtility() = delete;

		using Utility::preprocessFile;
	};


	[[nodiscard]] std::string lines(const std::set<std::string>& paths)
	{
		return Poco::cat("\n"s, paths.begin(), paths.end());
	}


	// A search that ignores the letter case also lists the directories that it passes through by a name.
	[[nodiscard]] std::string directoryLines(std::set<std::string> listed, const std::set<std::string>& passedByName)
	{
		if constexpr (CASELESS_SEARCH) listed.insert(passedByName.begin(), passedByName.end());
		return lines(listed);
	}


	// Poco paths are UTF-8, which std::filesystem::path takes as char8_t since C++20.
	[[nodiscard]] std::filesystem::path toFilesystemPath(const std::string& path)
	{
		return {std::u8string(path.begin(), path.end())};
	}


	// The options after Utility::addLanguageStandard(), separated by spaces.
	[[nodiscard]] std::string withLanguageStandard(const std::string& exec, std::vector<std::string> options)
	{
		Utility::addLanguageStandard(exec, options);
		return Poco::cat(" "s, options.begin(), options.end());
	}


	// The program that preprocesses includes of the form #include "<name>" is built next to the test runner.
	[[nodiscard]] std::string testPreprocessor()
	{
		std::string name("CppParserTestPreprocessor");
#if defined(_DEBUG)
		name += "d";
#endif
#if defined(POCO_OS_FAMILY_WINDOWS)
		name += ".exe";
#endif
		Path preprocessor(Path::self());
		preprocessor.setFileName(name);
		return preprocessor.toString();
	}


	void writeFile(const std::string& path, const std::string& content)
	{
		File(Path(path).parent()).createDirectories();
		std::ofstream ostr(path);
		ostr << content;
	}


	[[nodiscard]] std::string readFile(const std::string& path)
	{
		std::ifstream istr(path);
		std::ostringstream content;
		content << istr.rdbuf();
		return content.str();
	}


	// The line number that Utility::parse() gives a class on the first line of a header, or 0 if it finds none.
	[[nodiscard]] int firstLineNumber(const std::string& className)
	{
		const std::string header = "ref/"s + className + ".h"s;
		writeFile(header, "class "s + className + "\n{\n};\n"s);
		NameSpace::SymbolTable st;
		Utility::parse(header, st, testPreprocessor(), "%.i"s, ""s);
		const auto it = st.find(className);
		return it == st.end() ? 0 : it->second->getLineNumber();
	}


	[[nodiscard]] std::string currentDirectoryEntries()
	{
		std::vector<std::string> names;
		File(Path::current()).list(names);
		return lines({names.begin(), names.end()});
	}
}


UtilityTest::UtilityTest(const std::string& name): CppUnit::TestCase(name)
{
}


UtilityTest::~UtilityTest() = default;


void UtilityTest::testCollectDependenciesWildcardFileName()
{
	std::set<std::string> files;
	std::set<std::string> directories;
	Utility::collectDependencies({"inc/*.h"s}, {}, files, directories);
	assertEqual (lines({inRoot("inc/B.h"), inRoot("inc/Skip.h"), inRoot("inc/X.h")}), lines(files));
	assertEqual (directoryLines({inRoot("inc/")}, {inRoot("")}), lines(directories));
}


void UtilityTest::testCollectDependenciesWildcardDirectory()
{
	std::set<std::string> files;
	std::set<std::string> directories;
	Utility::collectDependencies({"inc/*/A.h"s}, {}, files, directories);
	assertEqual (lines({inRoot("inc/one/A.h")}), lines(files));
	assertEqual (directoryLines({inRoot("inc/"), inRoot("inc/two/")}, {inRoot(""), inRoot("inc/one/")}),
		lines(directories));
}


void UtilityTest::testCollectDependenciesLiteralPaths()
{
	std::set<std::string> files;
	std::set<std::string> directories;
	Utility::collectDependencies({"inc/B.h"s}, {}, files, directories);
	assertEqual (lines({inRoot("inc/B.h")}), lines(files));
	assertEqual (directoryLines({}, {inRoot(""), inRoot("inc/")}), lines(directories));

	directories.clear();
	files.clear();
	Utility::collectDependencies({"missing/C.h"s}, {}, files, directories);
	assertEqual (""s, lines(files));
	assertEqual (lines({inRoot("")}), lines(directories));

	directories.clear();
	Utility::collectDependencies({"inc/missing/C.h"s}, {}, files, directories);
	assertEqual (""s, lines(files));
	assertEqual (directoryLines({inRoot("inc/")}, {inRoot("")}), lines(directories));
}


void UtilityTest::testCollectDependenciesExcludePattern()
{
	std::set<std::string> files;
	std::set<std::string> directories;
	Utility::collectDependencies({"inc/*.h"s}, {"*Skip.h"s}, files, directories);
	assertEqual (lines({inRoot("inc/B.h"), inRoot("inc/X.h")}), lines(files));
	assertEqual (directoryLines({inRoot("inc/")}, {inRoot("")}), lines(directories));
}


void UtilityTest::testCollectDependenciesParentDirectory()
{
	std::filesystem::current_path(toFilesystemPath(inRoot("work/")));

	std::set<std::string> files;
	std::set<std::string> directories;
	Utility::collectDependencies({"../inc/*.h"s}, {}, files, directories);
	assertEqual (lines({inRoot("inc/B.h"), inRoot("inc/Skip.h"), inRoot("inc/X.h")}), lines(files));
	assertEqual (directoryLines({inRoot("inc/")}, {inRoot("")}), lines(directories));

	directories.clear();
	files.clear();
	Utility::collectDependencies({"../missing/C.h"s}, {}, files, directories);
	assertEqual (""s, lines(files));
	assertEqual (lines({inRoot("")}), lines(directories));
}


void UtilityTest::testCollectDependenciesAbsolutePattern()
{
	// The search passes by name through every directory from the root of the file system to the temporary directory.
	Path passed(_root);
	std::set<std::string> passedByName{passed.toString()};
	while (passed.depth() > 0)
	{
		passed.popDirectory();
		passedByName.insert(passed.toString());
	}

	std::set<std::string> files;
	std::set<std::string> directories;
	Utility::collectDependencies({inRoot("inc/*.h")}, {}, files, directories);
	assertEqual (lines({inRoot("inc/B.h"), inRoot("inc/Skip.h"), inRoot("inc/X.h")}), lines(files));
	assertEqual (directoryLines({inRoot("inc/")}, passedByName), lines(directories));
}


void UtilityTest::testCollectDependenciesDanglingLink()
{
#if defined(POCO_OS_FAMILY_UNIX)
	std::filesystem::create_directory_symlink("../target"s, "inc/link"s);
	std::filesystem::create_symlink("work/missing/A"s, "chain"s);
	std::filesystem::create_directory_symlink("../chain"s, "inc/chained"s);

	std::set<std::string> files;
	std::set<std::string> directories;
	Utility::collectDependencies({"inc/link/A.h"s}, {}, files, directories);
	assertEqual (""s, lines(files));
	assertEqual (lines({inRoot(""), inRoot("inc/")}), lines(directories));

	directories.clear();
	Utility::collectDependencies({"inc/chained/A.h"s}, {}, files, directories);
	assertEqual (""s, lines(files));
	assertEqual (lines({inRoot(""), inRoot("inc/"), inRoot("work/")}), lines(directories));

	directories.clear();
	Utility::collectDependencies({"inc/*/A.h"s}, {}, files, directories);
	assertEqual (lines({inRoot("inc/one/A.h")}), lines(files));
	assertEqual (lines({inRoot(""), inRoot("inc/"), inRoot("inc/two/"), inRoot("work/")}), lines(directories));

	std::filesystem::create_directory("real"s);
	std::filesystem::create_directory_symlink("real"s, "alias"s);
	std::filesystem::create_directory_symlink("../alias/missing"s, "inc/through"s);

	directories.clear();
	files.clear();
	Utility::collectDependencies({"inc/through/A.h"s}, {}, files, directories);
	assertEqual (""s, lines(files));
	assertEqual (lines({inRoot("alias/"), inRoot("inc/")}), lines(directories));

	std::filesystem::create_directories("sub/real"s);
	std::filesystem::create_directory_symlink("sub/real"s, "nested"s);
	std::filesystem::create_directory_symlink("../nested/../missing/x"s, "inc/updown"s);

	directories.clear();
	Utility::collectDependencies({"inc/updown/A.h"s}, {}, files, directories);
	assertEqual (""s, lines(files));
	assertEqual (lines({inRoot("inc/"), inRoot("sub/")}), lines(directories));

	std::filesystem::create_symlink("loopB"s, "loopA"s);
	std::filesystem::create_symlink("loopA"s, "loopB"s);
	std::filesystem::create_directory_symlink("../loopA"s, "inc/looped"s);

	directories.clear();
	Utility::collectDependencies({"inc/looped/A.h"s}, {}, files, directories);
	assertEqual (""s, lines(files));
	assertEqual (lines({inRoot(""), inRoot("inc/")}), lines(directories));
#endif
}


void UtilityTest::testCollectDependenciesLinkTargetNotSearchable()
{
#if defined(POCO_OS_FAMILY_UNIX)
	std::filesystem::create_directory("locked"s);
	std::filesystem::create_directory_symlink("../locked/x/y"s, "inc/link"s);

	// The link is followed as far as the target path can be searched.
	std::filesystem::permissions("locked"s, std::filesystem::perms::owner_read);
	std::set<std::string> files;
	std::set<std::string> directories;
	Utility::collectDependencies({"inc/link/A.h"s}, {}, files, directories);
	std::filesystem::permissions("locked"s, std::filesystem::perms::owner_all);
	assertEqual (""s, lines(files));
	assertEqual (lines({inRoot("inc/"), inRoot("locked/")}), lines(directories));
#endif
}


void UtilityTest::testCollectDependenciesCaseOnlyRename()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// Only a file system that ignores letter case, as macOS does by default, shows this limit.
	if (!File("inc/b.h"s).exists()) return;

	std::set<std::string> files;
	std::set<std::string> directories;
	Utility::collectDependencies({"inc/B.h"s}, {}, files, directories);
	assertEqual (lines({inRoot("inc/B.h")}), lines(files));
	assertEqual (""s, lines(directories));

	// The listed file is still found under its old name, and no directory is listed, but the list changes.
	File("inc/B.h"s).renameTo("inc/b.h"s);
	assertTrue (File(inRoot("inc/B.h")).exists());
	files.clear();
	Utility::collectDependencies({"inc/B.h"s}, {}, files, directories);
	assertEqual (""s, lines(files));
	assertEqual (lines({inRoot("inc/")}), lines(directories));
#endif
}


void UtilityTest::testCollectDependenciesHomeAndDeviceNames()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// Parsed alone, the relative paths "~/A.h" and "dev:/A.h" would name a file in the home directory and on a device.
	for (const auto& name: {"~"s, "dev:"s})
	{
		std::filesystem::create_directory(name);
		assertTrue (File(name + "/A.h"s).createFile());
	}

	std::set<std::string> files;
	std::set<std::string> directories;
	Utility::collectDependencies({"*/A.h"s}, {}, files, directories);
	assertEqual (lines({_root + "dev:/A.h"s, _root + "~/A.h"s}), lines(files));
	assertEqual (lines({inRoot(""), inRoot("inc/"), inRoot("work/")}), lines(directories));
#endif
}


void UtilityTest::testCollectDependenciesFilesAsParsed()
{
	const std::vector<std::string> includePattern{"inc/*.h"s, "inc/*/A.h"s, "inc/B.h"s, "missing/C.h"s};
	const std::vector<std::string> excludePattern{"*Skip.h"s};
	std::set<std::string> parsed;
	FileListUtility::buildFileList(parsed, includePattern, excludePattern);
	std::set<std::string> parsedAbsolute;
	for (const auto& file: parsed)
	{
		parsedAbsolute.insert(Path(file).absolute().toString());
	}

	std::set<std::string> files;
	std::set<std::string> directories;
	Utility::collectDependencies(includePattern, excludePattern, files, directories);
	assertEqual (lines(parsedAbsolute), lines(files));
	assertEqual (lines({inRoot("inc/B.h"), inRoot("inc/X.h"), inRoot("inc/one/A.h")}), lines(files));
	assertEqual (directoryLines({inRoot(""), inRoot("inc/"), inRoot("inc/two/")}, {inRoot("inc/one/")}),
		lines(directories));
}


void UtilityTest::testAddLanguageStandard()
{
	assertEqual ("-E -C -std=c++20"s, withLanguageStandard("g++"s, {"-E"s, "-C"s}));
	assertEqual ("-std=c++20"s, withLanguageStandard("/usr/bin/clang++"s, {}));
	assertEqual ("/nologo /P /std:c++20"s, withLanguageStandard("cl"s, {"/nologo"s, "/P"s}));
	assertEqual ("/std:c++20"s, withLanguageStandard("CL.EXE"s, {}));
	assertEqual ("/std:c++20"s, withLanguageStandard("clang-cl"s, {}));
	assertEqual ("/std:c++20"s, withLanguageStandard("/usr/bin/clang-cl-18"s, {}));

	// An option that already selects a language standard is kept, and no other is added.
	assertEqual ("-std=c++23 -E"s, withLanguageStandard("g++"s, {"-std=c++23"s, "-E"s}));
	assertEqual ("-std=gnu++20"s, withLanguageStandard("g++"s, {"-std=gnu++20"s}));
	assertEqual ("--std=c++20"s, withLanguageStandard("g++"s, {"--std=c++20"s}));
	assertEqual ("/std:c++latest"s, withLanguageStandard("cl"s, {"/std:c++latest"s}));
	assertEqual ("-std:c++20"s, withLanguageStandard("clang-cl"s, {"-std:c++20"s}));
}


void UtilityTest::testPreprocessFileCompilerPath()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// The preprocessor is found only in the configured directory, and it runs cat from PATH.
	File(inRoot("bin/")).createDirectories();
	{
		std::ofstream script(inRoot("bin/pocotestcpp"));
		script << "#!/bin/sh\nfor last; do :; done\ncat \"$last\" > \"$1\"\n";
	}
	File(inRoot("bin/pocotestcpp")).setExecutable(true);
	const std::string savedPath = Environment::get("PATH", "");

	assertEqual ("B.i"s, PreprocessUtility::preprocessFile(inRoot("inc/B.h"), "pocotestcpp", inRoot("%.i"), inRoot("bin")));
	assertTrue (File(inRoot("B.i")).exists());
	assertEqual (savedPath, Environment::get("PATH", ""));
#endif
}


void UtilityTest::testPreprocessFileNameWithSpace()
{
	File(inRoot("with space/")).createDirectories();
	assertTrue (File(inRoot("with space/B.h")).createFile());

	// The preprocessor receives the name of the file as one argument, as it is written.
	assertEqual ("B.i"s, PreprocessUtility::preprocessFile(inRoot("with space/B.h"), testPreprocessor(), inRoot("%.i"), ""s));
	assertTrue (File(inRoot("B.i")).exists());
}


void UtilityTest::testParseDirParsesAllHeaders()
{
	constexpr int HEADER_COUNT = 12;
	std::vector<std::string> classes{"ParseDirSameA"s, "ParseDirSameB"s};
	for (int i = 0; i < HEADER_COUNT; ++i)
	{
		const std::string number = NumberFormatter::format0(i, 2);
		classes.push_back("ParseDirAll"s + number);
		writeFile("par/a/H"s + number + ".h"s, "class "s + classes.back() + "\n{\n};\n"s);
	}
	writeFile("par/a/Same.h"s, "class ParseDirSameA\n{\n};\n"s);
	writeFile("par/b/Same.h"s, "class ParseDirSameB\n{\n};\n"s);
	const int firstLine = firstLineNumber("ParseDirReferenceAll"s);
	const std::string entries = currentDirectoryEntries();

	NameSpace::SymbolTable st;
	Utility::parseDir({"par/*/*.h"s}, {}, st, testPreprocessor(), "%.i"s, ""s);
	assertTrue (std::ranges::all_of(classes, [&st](const std::string& name) { return st.contains(name); }));
	const auto itSameA = st.find("ParseDirSameA"s);
	assertEqual (inRoot("par/a/Same.h"), itSameA->second->getFile());
	assertEqual (firstLine, itSameA->second->getLineNumber());
	const auto itSameB = st.find("ParseDirSameB"s);
	assertEqual (inRoot("par/b/Same.h"), itSameB->second->getFile());
	assertEqual (firstLine, itSameB->second->getLineNumber());
	assertEqual (entries, currentDirectoryEntries());
}


void UtilityTest::testParseDirHeaderIncludedByAnotherHeader()
{
	File(inRoot("inc2/sub/")).createDirectories();
	writeFile("inc2/A.h"s, "#include \"B.h\"\nclass ParseDirIncluderA\n{\n};\n"s);
	writeFile("inc2/B.h"s, "class ParseDirIncludedB\n{\n};\n"s);
	writeFile("inc2/C.h"s, "#include \"sub/../B.h\"\nclass ParseDirIncluderC\n{\n};\n"s);
	const int firstLine = firstLineNumber("ParseDirReferenceIncluded"s);

	NameSpace::SymbolTable st;
	Utility::parseDir({"inc2/*.h"s}, {}, st, testPreprocessor(), "%.i"s, ""s);
	assertTrue (st.count("ParseDirIncludedB"s) == 1);
	assertEqual (inRoot("inc2/B.h"), st.find("ParseDirIncludedB"s)->second->getFile());
	// The classes are on the second line of their headers.
	for (const auto& name: {"ParseDirIncluderA"s, "ParseDirIncluderC"s})
	{
		const auto it = st.find(name);
		assertTrue (it != st.end());
		assertEqual (firstLine + 1, it->second->getLineNumber());
	}
}


void UtilityTest::testParseDirPreprocessorFailure()
{
	writeFile("fail/A.h"s, "class ParseDirFailA\n{\n};\n"s);
	writeFile("fail/B.h"s, "#include \"missing.h\"\n"s);
	const std::string entries = currentDirectoryEntries();

	NameSpace::SymbolTable st;
	try
	{
		Utility::parseDir({"fail/*.h"s}, {}, st, testPreprocessor(), "%.i"s, ""s);
		fail("a failing preprocessor must throw");
	}
	catch (Poco::RuntimeException&)
	{
	}
	assertEqual (entries, currentDirectoryEntries());
}


void UtilityTest::testParseDirRunsPreprocessorOnce()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// The preprocessor appends a line to a file for each run.
	writeFile(inRoot("bin/countingcpp"), "#!/bin/sh\necho run >> \""s + inRoot("runs") + "\"\nexec \""s + testPreprocessor() + "\" \"$@\"\n"s);
	File(inRoot("bin/countingcpp")).setExecutable(true);
	constexpr int HEADER_COUNT = 5;
	std::vector<std::string> classes;
	for (int i = 0; i < HEADER_COUNT; ++i)
	{
		classes.push_back("ParseDirOnce"s + NumberFormatter::format(i));
		writeFile("once/"s + classes.back() + ".h"s, "class "s + classes.back() + "\n{\n};\n"s);
	}
	// The second header gets its text through the spelling of the first header's include, which passes a link.
	std::filesystem::create_directory_symlink("."s, "once/link"s);
	writeFile("once/ParseDirOnce0.h"s, "#include \"link/ParseDirOnce1.h\"\nclass ParseDirOnce0\n{\n};\n"s);

	NameSpace::SymbolTable st;
	Utility::parseDir({"once/*.h"s}, {}, st, inRoot("bin/countingcpp"), "%.i"s, ""s);
	assertEqual ("run\n"s, readFile(inRoot("runs")));
	assertTrue (std::ranges::all_of(classes, [&st](const std::string& name) { return st.count(name) == 1; }));
#endif
}


void UtilityTest::testParseDirHeaderWithoutSymbolsIsPreprocessedAlone()
{
#if defined(POCO_OS_FAMILY_UNIX)
	// The preprocessor counts its runs and, in the run on all headers, drops ParseDirHiddenB, as an include guard does.
	writeFile(inRoot("bin/hidingcpp"), "#!/bin/sh\necho run >> \""s + inRoot("runs") + "\"\n\""s + testPreprocessor() +
		"\" \"$@\" || exit 1\nfor last; do :; done\nif grep -q '^#include' \"$last\"; then\n"
		"\tsed -e '/ParseDirHiddenB/,/^};/d' \"$1\" > \"$1.tmp\"\n\tmv \"$1.tmp\" \"$1\"\nfi\n"s);
	File(inRoot("bin/hidingcpp")).setExecutable(true);
	writeFile("hid/A.h"s, "class ParseDirHiddenA\n{\n};\n"s);
	writeFile("hid/B.h"s, "class ParseDirHiddenB\n{\n};\n"s);
	writeFile("hid/C.h"s, "class ParseDirHiddenC\n{\n};\n"s);
	writeFile(inRoot("runs"), ""s);
	const std::string entries = currentDirectoryEntries();

	NameSpace::SymbolTable st;
	Utility::parseDir({"hid/*.h"s}, {}, st, inRoot("bin/hidingcpp"), "%.i"s, ""s);
	assertTrue (st.contains("ParseDirHiddenA"s));
	assertTrue (st.count("ParseDirHiddenB"s) == 1);
	assertTrue (st.contains("ParseDirHiddenC"s));
	assertEqual ("run\nrun\n"s, readFile(inRoot("runs")));
	assertEqual (entries, currentDirectoryEntries());
#endif
}


void UtilityTest::testParseDirLineOfMarkerFormInComment()
{
	writeFile("cmt/A.h"s, "class ParseDirCommentBefore\n{\n};\n/*\n# 1 \"no-such-file.h\"\n*/\nclass ParseDirCommentAfter\n{\n};\n"s);

	NameSpace::SymbolTable st;
	Utility::parseDir({"cmt/*.h"s}, {}, st, testPreprocessor(), "%.i"s, ""s);
	assertTrue (st.contains("ParseDirCommentBefore"s));
	assertTrue (st.contains("ParseDirCommentAfter"s));
}


void UtilityTest::setUp()
{
	_savedCwd = Path::current();
	_tempDir = TemporaryFile::tempName();
	Path tempDir(_tempDir);
	tempDir.makeDirectory();
	File(Path(tempDir, Path("work/", Path::PATH_UNIX))).createDirectories();
	for (const auto& file: {"inc/B.h"s, "inc/X.h"s, "inc/Skip.h"s, "inc/one/A.h"s, "inc/two/Other.h"s})
	{
		const Path path(tempDir, Path(file, Path::PATH_UNIX));
		File(path.parent()).createDirectories();
		assertTrue (File(path).createFile());
	}
	std::filesystem::current_path(toFilesystemPath(_tempDir));
	_root = Path::current();
}


void UtilityTest::tearDown()
{
	std::filesystem::current_path(toFilesystemPath(_savedCwd));
	File tempDir(_tempDir);
	if (tempDir.exists()) tempDir.remove(true);
}


std::string UtilityTest::inRoot(const std::string& relativePath) const
{
	return Path(Path(_root), Path(relativePath, Path::PATH_UNIX)).toString();
}


CppUnit::Test* UtilityTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("UtilityTest");

	CppUnit_addTest(pSuite, UtilityTest, testCollectDependenciesWildcardFileName);
	CppUnit_addTest(pSuite, UtilityTest, testCollectDependenciesWildcardDirectory);
	CppUnit_addTest(pSuite, UtilityTest, testCollectDependenciesLiteralPaths);
	CppUnit_addTest(pSuite, UtilityTest, testCollectDependenciesExcludePattern);
	CppUnit_addTest(pSuite, UtilityTest, testCollectDependenciesParentDirectory);
	CppUnit_addTest(pSuite, UtilityTest, testCollectDependenciesAbsolutePattern);
	CppUnit_addTest(pSuite, UtilityTest, testCollectDependenciesDanglingLink);
	CppUnit_addTest(pSuite, UtilityTest, testCollectDependenciesLinkTargetNotSearchable);
	CppUnit_addTest(pSuite, UtilityTest, testCollectDependenciesCaseOnlyRename);
	CppUnit_addTest(pSuite, UtilityTest, testCollectDependenciesHomeAndDeviceNames);
	CppUnit_addTest(pSuite, UtilityTest, testCollectDependenciesFilesAsParsed);
	CppUnit_addTest(pSuite, UtilityTest, testAddLanguageStandard);
	CppUnit_addTest(pSuite, UtilityTest, testPreprocessFileCompilerPath);
	CppUnit_addTest(pSuite, UtilityTest, testPreprocessFileNameWithSpace);
	CppUnit_addTest(pSuite, UtilityTest, testParseDirParsesAllHeaders);
	CppUnit_addTest(pSuite, UtilityTest, testParseDirHeaderIncludedByAnotherHeader);
	CppUnit_addTest(pSuite, UtilityTest, testParseDirPreprocessorFailure);
	CppUnit_addTest(pSuite, UtilityTest, testParseDirRunsPreprocessorOnce);
	CppUnit_addTest(pSuite, UtilityTest, testParseDirHeaderWithoutSymbolsIsPreprocessedAlone);
	CppUnit_addTest(pSuite, UtilityTest, testParseDirLineOfMarkerFormInComment);

	return pSuite;
}
