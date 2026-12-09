//
// ArchiveTest.cpp
//
// Library: SevenZip
// Package: SevenZip
// Module:  ArchiveTest
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ArchiveTest.h"
#include "Poco/SevenZip/Archive.h"
#include "Poco/SevenZip/ArchiveEntry.h"
#include "Poco/Environment.h"
#include "Poco/Exception.h"
#include "Poco/File.h"
#include "Poco/FileStream.h"
#include "Poco/Path.h"
#include "Poco/StreamCopier.h"
#include "Poco/TemporaryFile.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include <map>
#include <string_view>


using Poco::SevenZip::Archive;
using Poco::SevenZip::ArchiveEntry;


namespace
{
	// lzma2.7z and ppmd.7z hold the directory docs and the files hello.txt and docs/lines.txt:
	// 7z a -t7z -m0=lzma2 lzma2.7z hello.txt docs
	// 7z a -t7z -m0=PPMd ppmd.7z hello.txt docs
	constexpr std::string_view HELLO_CONTENT = "Hello, 7-Zip!\n";
	constexpr std::string_view LINE = "The quick brown fox jumps over the lazy dog.\n";
	constexpr int LINE_COUNT = 16;


	[[nodiscard]] std::string linesContent()
	{
		std::string content;
		for (int i = 0; i < LINE_COUNT; ++i)
		{
			content += LINE;
		}
		return content;
	}
}


ArchiveTest::ArchiveTest(const std::string& name):
	CppUnit::TestCase(name)
{
}


ArchiveTest::~ArchiveTest() = default;


void ArchiveTest::testListLZMA2()
{
	const Archive archive(getTestFile("lzma2.7z"));
	assertEqual (3, archive.size());

	std::map<std::string, ArchiveEntry> entries;
	for (const auto& entry: archive)
	{
		entries.emplace(entry.path(), entry);
	}
	assertTrue (entries.contains("hello.txt"));
	assertTrue (entries.contains("docs"));
	assertTrue (entries.contains("docs/lines.txt"));

	const ArchiveEntry& hello = entries.at("hello.txt");
	assertTrue (hello.isFile());
	assertEqual (HELLO_CONTENT.size(), hello.size());

	const ArchiveEntry& docs = entries.at("docs");
	assertTrue (docs.isDirectory());

	const ArchiveEntry& lines = entries.at("docs/lines.txt");
	assertTrue (lines.isFile());
	assertEqual (linesContent().size(), lines.size());
}


void ArchiveTest::testExtractLZMA2()
{
	Archive archive(getTestFile("lzma2.7z"));
	Poco::TemporaryFile destDir;
	archive.extract(destDir.path());

	Poco::Path destPath(destDir.path());
	destPath.makeDirectory();
	Poco::Path docsPath(destPath);
	docsPath.pushDirectory("docs");
	assertEqual (std::string(HELLO_CONTENT), fileContent(Poco::Path(destPath, "hello.txt").toString()));
	assertTrue (Poco::File(docsPath).isDirectory());
	assertEqual (linesContent(), fileContent(Poco::Path(docsPath, "lines.txt").toString()));
}


void ArchiveTest::testExtractPPMd()
{
	Archive archive(getTestFile("ppmd.7z"));
	Poco::TemporaryFile destDir;
	std::map<std::string, std::string> contents;
	for (const auto& entry: archive)
	{
		if (entry.isFile())
		{
			contents[entry.path()] = fileContent(archive.extract(entry, destDir.path()));
		}
	}
	assertEqual (2, contents.size());
	assertEqual (std::string(HELLO_CONTENT), contents.at("hello.txt"));
	assertEqual (linesContent(), contents.at("docs/lines.txt"));
}


void ArchiveTest::setUp()
{
}


void ArchiveTest::tearDown()
{
}


std::string ArchiveTest::getTestFile(const std::string& file)
{
	std::string buildPath = "data/" + file;
	if (Poco::File(buildPath).exists())
	{
		return buildPath;
	}

	std::string sourcePath = Poco::Environment::get("POCO_BASE", "") + "/SevenZip/testsuite/data/" + file;
	if (!Poco::File(sourcePath).exists())
	{
		throw Poco::FileNotFoundException("SevenZip test data", sourcePath);
	}
	return sourcePath;
}


std::string ArchiveTest::fileContent(const std::string& path)
{
	Poco::FileInputStream istr(path);
	std::string content;
	Poco::StreamCopier::copyToString(istr, content);
	return content;
}


CppUnit::Test* ArchiveTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ArchiveTest");

	CppUnit_addTest(pSuite, ArchiveTest, testListLZMA2);
	CppUnit_addTest(pSuite, ArchiveTest, testExtractLZMA2);
	CppUnit_addTest(pSuite, ArchiveTest, testExtractPPMd);

	return pSuite;
}
