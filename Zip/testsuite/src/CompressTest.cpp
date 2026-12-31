//
// CompressTest.cpp
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier: BSL-1.0
//


#include "CompressTest.h"
#include "ZipTest.h"
#include "Poco/Zip/Compress.h"
#include "Poco/Zip/Decompress.h"
#include "Poco/Zip/ZipException.h"
#include "Poco/Zip/ZipFileInfo.h"
#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Zip/ZipManipulator.h"
#include "Poco/Zip/ZipStream.h"
#include "Poco/Zip/ZipUtil.h"
#include "Poco/DateTime.h"
#include "Poco/Delegate.h"
#include "Poco/Exception.h"
#include "Poco/File.h"
#include "Poco/FileStream.h"
#include "Poco/StreamCopier.h"
#include "Poco/TemporaryFile.h"
#include "Poco/MemoryStream.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>


using namespace Poco::Zip;


namespace
{
	std::string readEntry(const std::string& archive, const std::string& name)
		/// Returns the uncompressed data of the entry name of the archive.
		/// Throws a NotFoundException if the archive has no such entry.
	{
		std::istringstream archiveIn(archive);
		const ZipArchive zipArchive(archiveIn);
		const auto it = zipArchive.findHeader(name);
		if (it == zipArchive.headerEnd())
			throw Poco::NotFoundException(name);
		std::istringstream entryIn(archive);
		ZipInputStream zipIn(entryIn, it->second);
		std::ostringstream out(std::ios::binary);
		Poco::StreamCopier::copyStream(zipIn, out);
		return out.str();
	}


	void createFile(const Poco::Path& path, const std::string& content)
		/// Creates the file at path with the given content.
	{
		Poco::FileOutputStream ostr(path.toString());
		ostr << content;
	}


	class AddOnDoneCallback
		/// Appends entries to a ZipManipulator when EDone fires for a trigger entry.
	{
	public:
		AddOnDoneCallback() = delete;

		AddOnDoneCallback(ZipManipulator& manipulator, const std::string& filePath, const std::string& triggerName, int count);
			/// Creates the callback that adds count entries from filePath to manipulator
			/// when EDone fires for triggerName.

		void onDone(const void*, const ZipLocalFileHeader& hdr);
			/// Handles the EDone event and appends entries on the first notification for the trigger entry.

	private:
		ZipManipulator& _manipulator;
		std::string     _filePath;
		std::string     _triggerName;
		int             _count;
		bool            _added;
	};


	AddOnDoneCallback::AddOnDoneCallback(ZipManipulator& manipulator, const std::string& filePath, const std::string& triggerName, int count):
		_manipulator(manipulator),
		_filePath(filePath),
		_triggerName(triggerName),
		_count(count),
		_added(false)
	{
	}


	void AddOnDoneCallback::onDone(const void*, const ZipLocalFileHeader& hdr)
	{
		if (!_added && hdr.getFileName() == _triggerName)
		{
			_added = true;
			// Append enough entries to force _changeOrder reallocation while it is traversed.
			for (int i = 0; i < _count; ++i)
			{
				_manipulator.addFile("cb-" + std::to_string(i) + ".txt", _filePath);
			}
		}
	}


	// The MS-DOS directory attribute in the low byte of the external file attributes.
	constexpr Poco::UInt32 MSDOS_DIRECTORY_ATTRIBUTE = 0x10;

	// The MS-DOS read-only attribute in the low byte of the external file attributes.
	constexpr Poco::UInt32 MSDOS_READ_ONLY_ATTRIBUTE = 0x01;

	// The position of the Unix mode in the upper 16 bits of the external file attributes.
	constexpr int UNIX_MODE_SHIFT = 16;


	[[nodiscard]] Poco::UInt32 externalFileAttributes(const ZipFileInfo& info)
		/// Returns the external file attributes from the central directory header of info.
	{
		constexpr Poco::UInt32 EXTERNAL_FILE_ATTRIBUTES_POS = 38;
		return ZipUtil::get32BitValue(info.createHeader().data(), EXTERNAL_FILE_ATTRIBUTES_POS);
	}


#if defined(POCO_OS_FAMILY_UNIX)
	// The set-user-ID, set-group-ID and sticky bits, which a file system may refuse to set.
	constexpr Poco::UInt16 SPECIAL_PERMISSIONS = 07000;


	[[nodiscard]] Poco::UInt16 setPermissions(const Poco::Path& path, Poco::UInt16 permissions)
		/// Sets the permissions of the file at path and returns those that the file system reports
		/// afterwards.
	{
		const std::filesystem::path fsPath(path.toString());
		std::filesystem::permissions(fsPath, static_cast<std::filesystem::perms>(permissions));
		return static_cast<Poco::UInt16>(std::filesystem::status(fsPath).permissions() & std::filesystem::perms::mask);
	}
#endif


#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	void createLinkTree(const Poco::Path& root)
		/// Creates below the existing directory root: file.txt ("file content"), dir/inner.txt
		/// ("inner content") and the symbolic links link-file -> file.txt, link-dir -> dir and
		/// dangling -> missing.txt (with Poco::File::linkTo()).
	{
		Poco::Path rootDir(root);
		rootDir.makeDirectory();
		Poco::Path dir(rootDir);
		dir.pushDirectory("dir");
		Poco::File(dir).createDirectories();
		{
			Poco::FileOutputStream ostr(Poco::Path(rootDir, "file.txt").toString());
			ostr << "file content";
		}
		{
			Poco::FileOutputStream ostr(Poco::Path(dir, "inner.txt").toString());
			ostr << "inner content";
		}
		Poco::File("file.txt").linkTo(Poco::Path(rootDir, "link-file").toString());
		Poco::File("dir").linkTo(Poco::Path(rootDir, "link-dir").toString());
		Poco::File("missing.txt").linkTo(Poco::Path(rootDir, "dangling").toString());
	}
#endif
}


CompressTest::CompressTest(const std::string& name): CppUnit::TestCase(name)
{
}


CompressTest::~CompressTest() = default;


void CompressTest::testSingleFile()
{
	Poco::TemporaryFile zipFile;
	Poco::FileOutputStream out(zipFile.path());
	Poco::Path theFile(ZipTest::getTestFile("data", "test.zip"));
	Compress c(out, true);
	c.addFile(theFile, theFile.getFileName());
	ZipArchive a(c.close());
}


void CompressTest::testDirectory()
{
	Poco::TemporaryFile zipFile;
	Poco::FileOutputStream out(zipFile.path());
	Poco::File aFile("some/");
	if (aFile.exists()) aFile.remove(true);
	Poco::File aDir("some/recursive/dir/");
	aDir.createDirectories();
	Poco::File aDir2("some/other/recursive/dir/");
	aDir2.createDirectories();
	Poco::File aF("some/recursive/dir/test.file");
	assertTrue (aF.createFile());
	Poco::FileOutputStream fos(aF.path());
	fos << "just some test data";
	fos.close();

	Poco::Path theFile(aFile.path());
	theFile.makeDirectory();
	Compress c(out, true);
	c.addRecursive(theFile, ZipCommon::CL_MAXIMUM, false, theFile);
	ZipArchive a(c.close());
	Poco::File(aFile).remove(true);
}


void CompressTest::testDataEndsWithPartOfDataDescriptorSignature()
{
	const std::string contents[] = {"helloP", "helloPK", "helloPK\7", "helloPK\7PK\7"};
	for (const std::string& content: contents)
	{
		// Without seeking, Compress writes a data descriptor directly after the data of the entry.
		std::istringstream in(content);
		std::ostringstream out(std::ios::binary);
		Compress c(out, false);
		c.addFile(in, Poco::DateTime(), Poco::Path("a.txt"), ZipCommon::CM_STORE);
		c.close();
		assertEqual (content, readEntry(out.str(), "a.txt"));
	}
}


void CompressTest::testManipulator()
{
	Poco::TemporaryFile dir; // for the archive and its backup
	dir.createDirectories();
	const std::string zipFile(Poco::Path(Poco::Path::forDirectory(dir.path()), "appinf.zip").toString());
	{
		Poco::FileOutputStream out(zipFile);
		Poco::Path theFile(ZipTest::getTestFile("data", "test.zip"));
		Compress c(out, true);
		c.addFile(theFile, theFile.getFileName());
		ZipArchive a(c.close());
	}
	ZipManipulator zm(zipFile, true);
	zm.renameFile("test.zip", "renamedtest.zip");
	zm.addFile("doc/othertest.zip", ZipTest::getTestFile("data", "test.zip"));
	ZipArchive archive=zm.commit();
	assertTrue (archive.findHeader("doc/othertest.zip") != archive.headerEnd());
}


void CompressTest::testManipulatorDel()
{
	Poco::TemporaryFile dir; // for the archive and its backup
	dir.createDirectories();
	const std::string zipFile(Poco::Path(Poco::Path::forDirectory(dir.path()), "appinf.zip").toString());
	{
		Poco::FileOutputStream out(zipFile);
		Poco::Path theFile(ZipTest::getTestFile("data", "test.zip"));
		Compress c(out, true);
		c.addFile(theFile, theFile.getFileName());
		ZipArchive a(c.close());
	}
	ZipManipulator zm(zipFile, true);
	zm.deleteFile("test.zip");
	zm.addFile("doc/data.zip", ZipTest::getTestFile("data", "data.zip"));
	ZipArchive archive=zm.commit();
	assertTrue (archive.findHeader("test.zip") == archive.headerEnd());
	assertTrue (archive.findHeader("doc/data.zip") != archive.headerEnd());
}


void CompressTest::testManipulatorReplace()
{
	Poco::TemporaryFile dir; // for the archive and its backup
	dir.createDirectories();
	const std::string zipFile(Poco::Path(Poco::Path::forDirectory(dir.path()), "appinf.zip").toString());
	{
		Poco::FileOutputStream out(zipFile);
		Poco::Path theFile(ZipTest::getTestFile("data", "test.zip"));
		Compress c(out, true);
		c.addFile(theFile, theFile.getFileName());
		ZipArchive a(c.close());
	}
	ZipManipulator zm(zipFile, true);
	zm.replaceFile("test.zip", ZipTest::getTestFile("data", "doc.zip"));

	ZipArchive archive=zm.commit();
	assertTrue (archive.findHeader("test.zip") != archive.headerEnd());
	assertTrue (archive.findHeader("doc.zip") == archive.headerEnd());
}


void CompressTest::testManipulatorZip64DataDescriptor()
{
	Poco::TemporaryFile tempFile;
	const std::string zipFile(tempFile.path());
	{
		// A non-seekable output with forced Zip64 writes a Zip64 data descriptor after each entry.
		Poco::FileOutputStream out(zipFile, std::ios::trunc);
		Compress c(out, false, true);
		c.addFile(ZipTest::getTestFile("data", "test.zip"), "first.zip");
		c.addFile(ZipTest::getTestFile("data", "data.zip"), "second.zip");
		ZipArchive a(c.close());
	}
	{
		ZipManipulator zm(zipFile, false);
		zm.renameFile("first.zip", "renamed.zip");
		ZipArchive archive = zm.commit();
	}
	Poco::FileInputStream in(zipFile);
	ZipArchive archive(in);
	int entries = 0;
	for (ZipArchive::FileInfos::const_iterator it = archive.fileInfoBegin(); it != archive.fileInfoEnd(); ++it)
	{
		// The central directory must point at the local header of each entry.
		char signature[ZipCommon::HEADER_SIZE];
		in.clear();
		in.seekg(static_cast<std::streamoff>(it->second.getOffset()));
		in.read(signature, ZipCommon::HEADER_SIZE);
		assertTrue (in.gcount() == ZipCommon::HEADER_SIZE);
		assertTrue (std::memcmp(signature, ZipLocalFileHeader::HEADER, ZipCommon::HEADER_SIZE) == 0);
		++entries;
	}
	assertEqual (2, entries);
}


void CompressTest::testManipulatorCopiesEntriesWithExtraField()
{
	// Info-ZIP writes the extra fields UT and ux for every entry of both archives, and in extra-field-zip64.zip a ZIP64
	// extra field after them.
	struct Entry
	{
		std::string sourceName;
		std::string name;
		std::string content;
	};
	const Entry entries[] =
	{
		{"kept.txt", "kept.txt", "kept kept kept kept kept kept kept kept kept kept kept kept\n"},
		{"renamed.txt", "new.txt", "renamed renamed renamed renamed renamed renamed renamed renamed\n"}
	};
	const std::string archiveNames[] = {"extra-field.zip", "extra-field-zip64.zip"};
	for (const auto& archiveName: archiveNames)
	{
		const std::string sourceFile(ZipTest::getTestFile("data", archiveName));
		Poco::TemporaryFile zipFile;
		Poco::File(sourceFile).copyTo(zipFile.path());
		{
			ZipManipulator zm(zipFile.path(), false);
			zm.renameFile("renamed.txt", "new.txt");
			zm.deleteFile("deleted.txt");
			zm.commit();
		}
		Poco::FileInputStream sourceIn(sourceFile);
		ZipArchive source(sourceIn);
		Poco::FileInputStream in(zipFile.path());
		ZipArchive archive(in);
		archive.checkConsistency();
		assertTrue (archive.findHeader("deleted.txt") == archive.headerEnd());
		for (const auto& entry: entries)
		{
			auto itSource = source.findHeader(entry.sourceName);
			assertTrue (itSource != source.headerEnd());
			assertTrue (itSource->second.hasExtraField());
			assertEqual (archiveName == "extra-field-zip64.zip", itSource->second.needsZip64());
			auto it = archive.findHeader(entry.name);
			assertTrue (it != archive.headerEnd());
			ZipInputStream zipIn(in, it->second);
			std::ostringstream out(std::ios::binary);
			Poco::StreamCopier::copyStream(zipIn, out);
			assertEqual (entry.content, out.str());
			assertEqual (itSource->second.getExtraField(), it->second.getExtraField());
			const auto itSourceInfo = source.findFileInfo(entry.sourceName);
			assertTrue (itSourceInfo != source.fileInfoEnd());
			assertTrue (itSourceInfo->second.hasExtraField());
			const auto itInfo = archive.findFileInfo(entry.name);
			assertTrue (itInfo != archive.fileInfoEnd());
			const std::string& sourceCentralExtra = itSourceInfo->second.getExtraField();
			if (archiveName == "extra-field-zip64.zip")
			{
				constexpr std::size_t ZIP64_UNCOMPRESSED_SIZE_FIELD = ZipCommon::EXTRA_FIELD_HEADER_SIZE + ZipCommon::ZIP64_VALUE_SIZE;
				assertTrue (sourceCentralExtra.size() > ZIP64_UNCOMPRESSED_SIZE_FIELD);
				assertEqual (sourceCentralExtra.substr(0, sourceCentralExtra.size() - ZIP64_UNCOMPRESSED_SIZE_FIELD), itInfo->second.getExtraField());
			}
			else
			{
				assertEqual (sourceCentralExtra, itInfo->second.getExtraField());
			}
		}
	}
}


void CompressTest::testManipulatorKeepsAttributesOfCopiedEntries()
{
	// Positions in the central directory header; the version made by holds the host system in its upper byte.
	constexpr Poco::UInt32 VERSION_MADE_BY_POS = 4;
	constexpr Poco::UInt32 INTERNAL_FILE_ATTRIBUTES_POS = 36;
	constexpr Poco::UInt32 EXTERNAL_FILE_ATTRIBUTES_POS = 38;
	constexpr Poco::UInt32 UNIX_FILE_TYPE_MASK = 0170000;
	constexpr Poco::UInt32 UNIX_SYMBOLIC_LINK = 0120000;

	// Info-ZIP on Unix wrote attributes.zip with "zip -y": link.txt is a symbolic link to target.txt
	// and tool.sh has the mode 0755.
	const std::pair<std::string, std::string> entries[] =
	{
		{"link.txt", "link.txt"},
		{"tool.sh", "renamed-tool.sh"}
	};
	const std::string sourceFile(ZipTest::getTestFile("data", "attributes.zip"));
	Poco::TemporaryFile zipFile;
	Poco::File(sourceFile).copyTo(zipFile.path());
	{
		ZipManipulator zm(zipFile.path(), false);
		zm.renameFile("tool.sh", "renamed-tool.sh");
		zm.deleteFile("deleted.txt");
		zm.commit();
	}
	Poco::FileInputStream sourceIn(sourceFile);
	ZipArchive source(sourceIn);
	Poco::FileInputStream in(zipFile.path());
	ZipArchive archive(in);
	assertTrue (archive.findFileInfo("deleted.txt") == archive.fileInfoEnd());
	for (const auto& [sourceName, name]: entries)
	{
		const auto itSource = source.findFileInfo(sourceName);
		assertTrue (itSource != source.fileInfoEnd());
		const auto it = archive.findFileInfo(name);
		assertTrue (it != archive.fileInfoEnd());
		const std::string sourceHeader = itSource->second.createHeader();
		const std::string header = it->second.createHeader();
		assertEqual (ZipUtil::get16BitValue(sourceHeader.data(), VERSION_MADE_BY_POS), ZipUtil::get16BitValue(header.data(), VERSION_MADE_BY_POS));
		assertEqual (ZipUtil::get16BitValue(sourceHeader.data(), INTERNAL_FILE_ATTRIBUTES_POS), ZipUtil::get16BitValue(header.data(), INTERNAL_FILE_ATTRIBUTES_POS));
		assertEqual (ZipUtil::get32BitValue(sourceHeader.data(), EXTERNAL_FILE_ATTRIBUTES_POS), ZipUtil::get32BitValue(header.data(), EXTERNAL_FILE_ATTRIBUTES_POS));
	}
	const auto itLink = archive.findFileInfo("link.txt");
	assertTrue (itLink != archive.fileInfoEnd());
	const std::string linkHeader = itLink->second.createHeader();
	const Poco::UInt32 linkMode = ZipUtil::get32BitValue(linkHeader.data(), EXTERNAL_FILE_ATTRIBUTES_POS) >> 16;
	assertEqual (UNIX_SYMBOLIC_LINK, linkMode & UNIX_FILE_TYPE_MASK);
}


void CompressTest::testManipulatorCopiesEntriesWithZip64DataDescriptor()
{
	struct Entry
	{
		std::string sourceName;
		std::string name;
		std::string content;
	};
	const Entry entries[] =
	{
		{"kept.txt", "kept.txt", "kept kept kept kept kept kept kept kept kept kept kept kept\n"},
		{"renamed.txt", "new.txt", "renamed renamed renamed renamed renamed renamed renamed renamed\n"},
		{"last.txt", "last.txt", "last last last last last last last last last last last last\n"}
	};
	Poco::TemporaryFile zipFile;
	{
		// Without seeking, Compress writes the CRC and the sizes of every entry into a data
		// descriptor after the entry data, and forceZip64 makes it a ZIP64 data descriptor.
		Poco::FileOutputStream out(zipFile.path());
		Compress c(out, false, true);
		for (const auto& entry: entries)
		{
			std::istringstream in(entry.content);
			c.addFile(in, Poco::DateTime(), entry.sourceName);
		}
		c.close();
	}
	{
		ZipManipulator zm(zipFile.path(), false);
		zm.renameFile("renamed.txt", "new.txt");
		zm.commit();
	}
	Poco::FileInputStream in(zipFile.path());
	ZipArchive archive(in);
	archive.checkConsistency();
	for (const auto& entry: entries)
	{
		auto it = archive.findHeader(entry.name);
		assertTrue (it != archive.headerEnd());
		assertTrue (it->second.searchCRCAndSizesAfterData());
		assertTrue (it->second.needsZip64());
		// The entry data is found by the position from the central directory; ZipArchive leaves its
		// stream in the failed state, so every entry is read from a stream of its own.
		Poco::FileInputStream entryIn(zipFile.path());
		ZipInputStream zipIn(entryIn, it->second);
		std::ostringstream out(std::ios::binary);
		Poco::StreamCopier::copyStream(zipIn, out);
		assertEqual (entry.content, out.str());
	}
}


void CompressTest::testManipulatorPreservesEntryOrder()
{
	Poco::TemporaryFile dir;
	dir.createDirectories();
	const Poco::Path dirPath = Poco::Path::forDirectory(dir.path());
	const std::string zipFile = Poco::Path(dirPath, "ordered.zip").toString();
	const Poco::Path replacementFile(dirPath, "replacement.txt");
	const Poco::Path addedFirstFile(dirPath, "added-first.txt");
	const Poco::Path addedSecondFile(dirPath, "added-second.txt");
	createFile(replacementFile, "replaced m");
	createFile(addedFirstFile, "added first");
	createFile(addedSecondFile, "added second");

	const std::pair<std::string, std::string> sourceEntries[] =
	{
		{"z/manifest.mf", "manifest"},
		{"m.txt", "original m"},
		{"deleted.txt", "deleted"},
		{"renamed.txt", "renamed"},
		{"a.txt", "first alphabetically"}
	};
	{
		Poco::FileOutputStream out(zipFile);
		Compress c(out, true);
		for (const auto& [name, content]: sourceEntries)
		{
			std::istringstream in(content);
			c.addFile(in, Poco::DateTime(), Poco::Path(name));
		}
		c.close();
	}

	const ZipTest::EntryOrder sourceOrder = ZipTest::entryOrder(zipFile);
	const std::vector<std::string> expectedSourceOrder =
	{
		"z/manifest.mf",
		"m.txt",
		"deleted.txt",
		"renamed.txt",
		"a.txt"
	};
	assertTrue (expectedSourceOrder == sourceOrder.local);
	assertTrue (expectedSourceOrder == sourceOrder.central);

	{
		ZipManipulator zm(zipFile, false);
		zm.deleteFile("deleted.txt");
		zm.replaceFile("m.txt", replacementFile.toString());
		zm.renameFile("renamed.txt", "b.txt");
		zm.addFile("z-added.txt", addedFirstFile.toString());
		zm.addFile("0-added.txt", addedSecondFile.toString());
		zm.commit();
	}

	const ZipTest::EntryOrder resultOrder = ZipTest::entryOrder(zipFile);
	const std::vector<std::string> expectedResultOrder =
	{
		"z/manifest.mf",
		"m.txt",
		"b.txt",
		"a.txt",
		"z-added.txt",
		"0-added.txt"
	};
	assertTrue (expectedResultOrder == resultOrder.local);
	assertTrue (expectedResultOrder == resultOrder.central);

	Poco::FileInputStream in(zipFile);
	ZipArchive archive(in);
	archive.checkConsistency();
	const std::string archiveData = ZipTest::fileContent(zipFile);
	assertEqual (std::string("manifest"), readEntry(archiveData, "z/manifest.mf"));
	assertEqual (std::string("replaced m"), readEntry(archiveData, "m.txt"));
	assertEqual (std::string("renamed"), readEntry(archiveData, "b.txt"));
	assertEqual (std::string("first alphabetically"), readEntry(archiveData, "a.txt"));
	assertEqual (std::string("added first"), readEntry(archiveData, "z-added.txt"));
	assertEqual (std::string("added second"), readEntry(archiveData, "0-added.txt"));
}


void CompressTest::testManipulatorCallbackAddsEntries()
{
	Poco::TemporaryFile dir;
	dir.createDirectories();
	const Poco::Path dirPath = Poco::Path::forDirectory(dir.path());
	const std::string zipFile = Poco::Path(dirPath, "callback.zip").toString();
	const Poco::Path initialAddFile(dirPath, "initial.txt");
	const Poco::Path callbackFile(dirPath, "callback.txt");
	createFile(initialAddFile, "initial add");
	createFile(callbackFile, "callback add");

	{
		Poco::FileOutputStream out(zipFile);
		Compress c(out, true);
		std::istringstream in("kept");
		c.addFile(in, Poco::DateTime(), Poco::Path("kept.txt"));
		c.close();
	}

	{
		ZipManipulator zm(zipFile, false);
		AddOnDoneCallback callback(zm, callbackFile.toString(), "initial.txt", 16);
		auto listener = Poco::Delegate<AddOnDoneCallback, const ZipLocalFileHeader>(&callback, &AddOnDoneCallback::onDone);
		zm.EDone += listener;
		zm.addFile("initial.txt", initialAddFile.toString());
		zm.commit();
		zm.EDone -= listener;
	}

	const ZipTest::EntryOrder resultOrder = ZipTest::entryOrder(zipFile);
	std::vector<std::string> expected = {"kept.txt", "initial.txt"};
	for (int i = 0; i < 16; ++i)
	{
		expected.push_back("cb-" + std::to_string(i) + ".txt");
	}
	assertTrue (expected == resultOrder.local);
	assertTrue (expected == resultOrder.central);

	Poco::FileInputStream in(zipFile);
	ZipArchive archive(in);
	archive.checkConsistency();
	const std::string archiveData = ZipTest::fileContent(zipFile);
	assertEqual (std::string("kept"), readEntry(archiveData, "kept.txt"));
	assertEqual (std::string("initial add"), readEntry(archiveData, "initial.txt"));
	assertEqual (std::string("callback add"), readEntry(archiveData, "cb-15.txt"));
}


void CompressTest::testSetZipComment()
{
	std::string comment("Testing...123...");
	Poco::TemporaryFile zipFile;
	Poco::FileOutputStream out(zipFile.path());
	Poco::Path theFile(ZipTest::getTestFile("data", "test.zip"));
	Compress c(out, true);
	c.addFile(theFile, theFile.getFileName());
	c.setZipComment(comment);
	ZipArchive a(c.close());
	assertTrue (a.getZipComment() == comment);
}


void CompressTest::testCloseReportsFailedWrite()
{
	const Poco::DateTime lastModifiedAt(2024, 1, 1);
	for (const bool forceZip64: {false, true})
	{
		std::size_t archiveSize = 0;
		{
			std::istringstream in("data");
			std::ostringstream out;
			Compress c(out, false, forceZip64);
			c.addFile(in, lastModifiedAt, "a.txt", ZipCommon::CM_STORE);
			c.close();
			archiveSize = out.str().size();
		}

		// The last byte of the end of central directory record cannot be written; a repeated close() reports it too.
		std::istringstream in("data");
		std::string buffer(archiveSize - 1, '\0');
		Poco::MemoryOutputStream out(buffer.data(), static_cast<std::streamsize>(buffer.size()));
		Compress c(out, false, forceZip64);
		c.addFile(in, lastModifiedAt, "a.txt", ZipCommon::CM_STORE);
		for (int call = 0; call < 2; ++call)
		{
			try
			{
				c.close();
				fail("close() must report that the archive could not be written completely");
			}
			catch (const Poco::IOException&)
			{
			}
		}
	}
}


void CompressTest::testAddSymbolicLink()
{
	// Position of the host system of the version needed to extract in the central directory header.
	constexpr Poco::UInt32 VERSION_NEEDED_HOST_POS = 7;

	const std::string longTarget(ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE, 'x');
	const std::pair<std::string, std::string> links[] =
	{
		{"link.txt", "target.txt"},
		{"a/b/link", "../../outside"},
		{"long", longTarget}
	};
	std::ostringstream out(std::ios::binary);
	Compress c(out, true);
	std::istringstream content("content");
	c.addFile(content, Poco::DateTime(), "target.txt");
	for (const auto& [name, target]: links)
	{
		c.addSymbolicLink(target, Poco::DateTime(), name);
	}
	c.close();

	const std::string data = out.str();
	std::istringstream in(data);
	ZipArchive archive(in);
	for (const auto& [name, target]: links)
	{
		const auto it = archive.findFileInfo(name);
		assertTrue (it != archive.fileInfoEnd());
		assertTrue (it->second.isSymbolicLink());
		assertEqual (0120777, static_cast<int>(it->second.getUnixMode()));
		assertTrue (ZipCommon::HS_UNIX == it->second.getHostSystem());
		assertTrue (ZipCommon::CM_STORE == it->second.getCompressionMethod());
		assertEqual (0, static_cast<int>(it->second.createHeader()[VERSION_NEEDED_HOST_POS]));
		assertEqual (target, readEntry(data, name));
	}
	const auto itTarget = archive.findFileInfo("target.txt");
	assertTrue (itTarget != archive.fileInfoEnd());
	assertTrue (!itTarget->second.isSymbolicLink());
	assertTrue (ZipCommon::HS_FAT == itTarget->second.getHostSystem());
	assertEqual (0, static_cast<int>(itTarget->second.getUnixMode()));
	assertTrue (archive.findFileInfo("a/b/") != archive.fileInfoEnd());
	archive.checkConsistency();
}


void CompressTest::testAddSymbolicLinkRejectsIllegalTargets()
{
	const std::pair<std::string, Poco::Path> links[] =
	{
		{"", Poco::Path("empty")},
		{std::string("a\0b", 3), Poco::Path("nul")},
		{std::string(ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE + 1, 'x'), Poco::Path("long")},
		{"target", Poco::Path("dir/")}
	};
	std::ostringstream out(std::ios::binary);
	Compress c(out, true);
	for (const auto& [target, name]: links)
	{
		try
		{
			c.addSymbolicLink(target, Poco::DateTime(), name);
			fail("symbolic link " + name.toString() + " must be rejected");
		}
		catch (ZipException&)
		{
		}
	}
	c.close();

	std::istringstream in(out.str());
	const ZipArchive archive(in);
	assertTrue (archive.fileInfoBegin() == archive.fileInfoEnd());
}


void CompressTest::testAddRecursivePreservesSymbolicLinks()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	Poco::TemporaryFile root;
	root.createDirectories();
	createLinkTree(root.path());
	std::ostringstream out(std::ios::binary);
	Compress c(out, true);
	assertTrue (!c.getPreserveSymbolicLinks());
	c.setPreserveSymbolicLinks(true);
	c.addRecursive(Poco::Path::forDirectory(root.path()), ZipCommon::CM_DEFLATE);
	c.close();

	const std::string data = out.str();
	std::istringstream in(data);
	const ZipArchive archive(in);
	const std::pair<std::string, std::string> links[] =
	{
		{"link-file", "file.txt"},
		{"link-dir", "dir"},
		{"dangling", "missing.txt"}
	};
	for (const auto& [name, target]: links)
	{
		const auto it = archive.findFileInfo(name);
		assertTrue (it != archive.fileInfoEnd());
		assertTrue (it->second.isSymbolicLink());
		assertEqual (target, readEntry(data, name));
	}
	const std::string files[] = {"file.txt", "dir/inner.txt"};
	for (const auto& name: files)
	{
		const auto it = archive.findFileInfo(name);
		assertTrue (it != archive.fileInfoEnd());
		assertTrue (!it->second.isSymbolicLink());
	}
	assertTrue (archive.findFileInfo("link-dir/") == archive.fileInfoEnd());
	assertTrue (archive.findFileInfo("link-dir/inner.txt") == archive.fileInfoEnd());

	// Decompress creates the same links.
	Poco::TemporaryFile outputDir;
	std::istringstream extractIn(data);
	Decompress dec(extractIn, outputDir.path());
	dec.setSymbolicLinkMode(Decompress::SymbolicLinkMode::CONTAINED);
	dec.decompressAllFiles();
	const Poco::Path outputPath = Poco::Path::forDirectory(outputDir.path());
	for (const auto& [name, target]: links)
	{
		assertTrue (dec.mapping().contains(name));
		assertEqual (target, ZipTest::linkTarget(Poco::Path(outputPath, name).toString()));
	}
	assertEqual ("inner content", ZipTest::fileContent(Poco::Path(outputPath, Poco::Path("link-dir/inner.txt")).toString()));
#endif
}


void CompressTest::testAddRecursiveFollowsSymbolicLinksByDefault()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	Poco::TemporaryFile root;
	root.createDirectories();
	createLinkTree(root.path());
	// A dangling link cannot be followed.
	Poco::File(Poco::Path(Poco::Path::forDirectory(root.path()), "dangling")).remove();
	std::ostringstream out(std::ios::binary);
	Compress c(out, true);
	c.addRecursive(Poco::Path::forDirectory(root.path()), ZipCommon::CM_DEFLATE);
	c.close();

	const std::string data = out.str();
	std::istringstream in(data);
	const ZipArchive archive(in);
	const auto it = archive.findFileInfo("link-file");
	assertTrue (it != archive.fileInfoEnd());
	assertTrue (!it->second.isSymbolicLink());
	assertEqual (std::string("file content"), readEntry(data, "link-file"));
	assertEqual (std::string("inner content"), readEntry(data, "link-dir/inner.txt"));
#endif
}


void CompressTest::testAddFilePreservesSymbolicLink()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	Poco::TemporaryFile dir;
	dir.createDirectories();
	Poco::Path dirPath = Poco::Path::forDirectory(dir.path());
	dirPath.makeAbsolute();
	const Poco::Path file(dirPath, "file.txt");
	const Poco::Path dangling(dirPath, "dangling");
	const Poco::Path absolute(dirPath, "absolute");
	{
		Poco::FileOutputStream ostr(file.toString());
		ostr << "file content";
	}
	Poco::File("missing.txt").linkTo(dangling.toString());
	Poco::File(file).linkTo(absolute.toString());
	std::ostringstream out(std::ios::binary);
	Compress c(out, true);
	c.setPreserveSymbolicLinks(true);
	c.addFile(dangling, "stored/dangling");
	c.addFile(absolute, "absolute");
	c.close();

	const std::string data = out.str();
	std::istringstream in(data);
	const ZipArchive archive(in);
	const std::pair<std::string, std::string> links[] =
	{
		{"stored/dangling", "missing.txt"},
		{"absolute", file.toString()}
	};
	for (const auto& [name, target]: links)
	{
		const auto it = archive.findFileInfo(name);
		assertTrue (it != archive.fileInfoEnd());
		assertTrue (it->second.isSymbolicLink());
		assertEqual (target, readEntry(data, name));
	}
#endif
}


void CompressTest::testAddFilePreservesUnixMode()
{
	Poco::TemporaryFile dir;
	dir.createDirectories();
	const Poco::Path dirPath = Poco::Path::forDirectory(dir.path());
	std::ostringstream out(std::ios::binary);
	Compress c(out, true);
	c.setPreserveUnixMode(true);
	assertTrue (c.getPreserveUnixMode());
#if defined(POCO_OS_FAMILY_UNIX)
	// Position of the host system of the version needed to extract in the central directory header.
	constexpr Poco::UInt32 VERSION_NEEDED_HOST_POS = 7;

	struct Entry
	{
		std::string name;
		Poco::UInt16 permissions;
		Poco::UInt32 msdosAttributes;
	};
	const Entry entries[] =
	{
		{"tool", 0755, 0},
		{"data.txt", 0640, 0},
		{"readonly.txt", 0444, MSDOS_READ_ONLY_ATTRIBUTE},
		{"setuid", 04755, 0}
	};
	std::map<std::string, Poco::UInt16> modes;
	for (const auto& entry: entries)
	{
		const Poco::Path file(dirPath, entry.name);
		createFile(file, "content");
		const Poco::UInt16 permissions = setPermissions(file, entry.permissions);
		if ((entry.permissions & SPECIAL_PERMISSIONS) == 0)
			assertEqual (entry.permissions, permissions);
		modes[entry.name] = static_cast<Poco::UInt16>(ZipFileInfo::UNIX_REGULAR_FILE_TYPE | permissions);
		c.addFile(file, entry.name);
	}
	c.close();

	std::istringstream in(out.str());
	const ZipArchive archive(in);
	for (const auto& entry: entries)
	{
		const auto it = archive.findFileInfo(entry.name);
		assertTrue (it != archive.fileInfoEnd());
		const Poco::UInt16 mode = modes.at(entry.name);
		assertEqual (mode, it->second.getUnixMode());
		assertTrue (ZipCommon::HS_UNIX == it->second.getHostSystem());
		assertEqual (0, static_cast<int>(it->second.createHeader()[VERSION_NEEDED_HOST_POS]));
		assertEqual ((static_cast<Poco::UInt32>(mode) << UNIX_MODE_SHIFT) | entry.msdosAttributes, externalFileAttributes(it->second));
		const auto itHeader = archive.findHeader(entry.name);
		assertTrue (itHeader != archive.headerEnd());
		assertTrue (ZipCommon::HS_FAT == itHeader->second.getHostSystem());
	}
#else
	const Poco::Path file(dirPath, "file.txt");
	createFile(file, "content");
	c.addFile(file, "file.txt");
	c.close();

	std::istringstream in(out.str());
	const ZipArchive archive(in);
	const auto it = archive.findFileInfo("file.txt");
	assertTrue (it != archive.fileInfoEnd());
	assertTrue (ZipCommon::HS_FAT == it->second.getHostSystem());
	assertEqual (0u, externalFileAttributes(it->second));
#endif
}


void CompressTest::testAddRecursivePreservesUnixMode()
{
#if defined(POCO_OS_FAMILY_UNIX)
	struct Entry
	{
		std::string name;
		Poco::UInt16 fileType;
		Poco::UInt16 permissions;
		Poco::UInt32 msdosAttributes;
	};
	const Entry entries[] =
	{
		{"", ZipFileInfo::UNIX_DIRECTORY_TYPE, 0700, MSDOS_DIRECTORY_ATTRIBUTE},
		{"bin/", ZipFileInfo::UNIX_DIRECTORY_TYPE, 0750, MSDOS_DIRECTORY_ATTRIBUTE},
		{"sticky/", ZipFileInfo::UNIX_DIRECTORY_TYPE, 01755, MSDOS_DIRECTORY_ATTRIBUTE},
		{"readonly/", ZipFileInfo::UNIX_DIRECTORY_TYPE, 0555, MSDOS_DIRECTORY_ATTRIBUTE | MSDOS_READ_ONLY_ATTRIBUTE},
		{"bin/tool", ZipFileInfo::UNIX_REGULAR_FILE_TYPE, 0755, 0},
		{"data.txt", ZipFileInfo::UNIX_REGULAR_FILE_TYPE, 0640, 0}
	};
	Poco::TemporaryFile root;
	root.createDirectories();
	const Poco::Path rootPath = Poco::Path::forDirectory(root.path());
	std::map<std::string, Poco::UInt16> modes;
	for (const auto& entry: entries)
	{
		const Poco::Path path(rootPath, Poco::Path(entry.name));
		if (entry.fileType == ZipFileInfo::UNIX_DIRECTORY_TYPE)
			Poco::File(path).createDirectories();
		else
			createFile(path, "content");
		const Poco::UInt16 permissions = setPermissions(path, entry.permissions);
		if ((entry.permissions & SPECIAL_PERMISSIONS) == 0)
			assertEqual (entry.permissions, permissions);
		modes[entry.name] = static_cast<Poco::UInt16>(entry.fileType | permissions);
	}

	// Without the root, and with the root as a/b/ below a parent directory entry a/.
	const std::pair<bool, std::string> archives[] = {{true, ""}, {false, "a/b/"}};
	for (const auto& [excludeRoot, prefix]: archives)
	{
		std::ostringstream out(std::ios::binary);
		Compress c(out, true);
		c.setPreserveUnixMode(true);
		c.addRecursive(rootPath, ZipCommon::CM_DEFLATE, ZipCommon::CL_MAXIMUM, excludeRoot, Poco::Path(prefix));
		c.close();

		std::istringstream in(out.str());
		const ZipArchive archive(in);
		const auto entryCount = std::distance(archive.fileInfoBegin(), archive.fileInfoEnd());
		for (const auto& entry: entries)
		{
			if (excludeRoot && entry.name.empty())
				continue;
			const auto it = archive.findFileInfo(prefix + entry.name);
			assertTrue (it != archive.fileInfoEnd());
			const Poco::UInt16 mode = modes.at(entry.name);
			assertEqual (mode, it->second.getUnixMode());
			assertEqual ((static_cast<Poco::UInt32>(mode) << UNIX_MODE_SHIFT) | entry.msdosAttributes, externalFileAttributes(it->second));
		}
		if (excludeRoot)
		{
			assertEqual (5, entryCount);
		}
		else
		{
			assertEqual (7, entryCount);
			const auto itParent = archive.findFileInfo("a/");
			assertTrue (itParent != archive.fileInfoEnd());
			assertTrue (ZipCommon::HS_FAT == itParent->second.getHostSystem());
			assertEqual (MSDOS_DIRECTORY_ATTRIBUTE, externalFileAttributes(itParent->second));
		}
	}
#endif
}


void CompressTest::testDefaultAttributes()
{
	Poco::TemporaryFile root;
	root.createDirectories();
	const Poco::Path rootPath = Poco::Path::forDirectory(root.path());
	const Poco::Path file(rootPath, "file.txt");
	Poco::File(Poco::Path(rootPath, Poco::Path("dir/"))).createDirectories();
	createFile(file, "content");
	createFile(Poco::Path(rootPath, Poco::Path("dir/inner.txt")), "inner content");
	std::ostringstream out(std::ios::binary);
	Compress c(out, true);
	assertTrue (!c.getPreserveUnixMode());
	c.addFile(file, "a/b/single.txt");
	std::istringstream content("content");
	c.addFile(content, Poco::DateTime(), "s/t/file");
	c.addDirectory(Poco::Path("d/"), Poco::DateTime());
	c.addRecursive(rootPath, ZipCommon::CM_DEFLATE, ZipCommon::CL_MAXIMUM, false, Poco::Path("tree/"));
	c.close();

	std::istringstream in(out.str());
	const ZipArchive archive(in);
	for (auto it = archive.fileInfoBegin(); it != archive.fileInfoEnd(); ++it)
	{
		assertTrue (ZipCommon::HS_FAT == it->second.getHostSystem());
		const Poco::UInt32 attributes = it->second.isDirectory() ? MSDOS_DIRECTORY_ATTRIBUTE : 0;
		assertEqual (attributes, externalFileAttributes(it->second));
	}
	// a/, a/b/, a/b/single.txt, s/, s/t/, s/t/file, d/, tree/, tree/file.txt, tree/dir/ and tree/dir/inner.txt
	assertEqual (11, std::distance(archive.fileInfoBegin(), archive.fileInfoEnd()));
}


void CompressTest::testPreserveUnixModeSkipsEntriesWithoutFile()
{
#if defined(POCO_OS_FAMILY_UNIX)
	Poco::TemporaryFile root;
	root.createDirectories();
	const Poco::Path rootPath = Poco::Path::forDirectory(root.path());
	const Poco::Path file(rootPath, "file.txt");
	const Poco::Path treePath(rootPath, Poco::Path("tree/"));
	const Poco::Path tool(treePath, "tool");
	const Poco::Path subdir(treePath, Poco::Path("sub/"));
	Poco::File(subdir).createDirectories();
	createFile(file, "content");
	createFile(tool, "content");
	assertEqual (0640, setPermissions(file, 0640));
	assertEqual (0755, setPermissions(tool, 0755));
	assertEqual (0750, setPermissions(subdir, 0750));

	std::ostringstream out(std::ios::binary);
	Compress c(out, true);
	c.setPreserveUnixMode(true);
	std::istringstream content("content");
	c.addFile(content, Poco::DateTime(), "stream.txt");
	c.addDirectory(Poco::Path("dir/"), Poco::DateTime());
	c.addFile(file, "a/b/file");
	// The directory entry a/ exists already, so the root of the tree gets no entry of its own.
	c.addRecursive(treePath, ZipCommon::CM_DEFLATE, ZipCommon::CL_MAXIMUM, false, Poco::Path("a/"));
	c.close();

	std::istringstream in(out.str());
	const ZipArchive archive(in);
	const std::pair<std::string, Poco::UInt32> entriesWithoutMode[] =
	{
		{"stream.txt", 0},
		{"dir/", MSDOS_DIRECTORY_ATTRIBUTE},
		{"a/", MSDOS_DIRECTORY_ATTRIBUTE},
		{"a/b/", MSDOS_DIRECTORY_ATTRIBUTE}
	};
	for (const auto& [name, attributes]: entriesWithoutMode)
	{
		const auto it = archive.findFileInfo(name);
		assertTrue (it != archive.fileInfoEnd());
		assertTrue (ZipCommon::HS_FAT == it->second.getHostSystem());
		assertEqual (attributes, externalFileAttributes(it->second));
	}
	const std::pair<std::string, Poco::UInt16> entriesWithMode[] =
	{
		{"a/b/file", 0100640},
		{"a/tool", 0100755},
		{"a/sub/", 040750}
	};
	for (const auto& [name, mode]: entriesWithMode)
	{
		const auto it = archive.findFileInfo(name);
		assertTrue (it != archive.fileInfoEnd());
		assertEqual (mode, it->second.getUnixMode());
	}
#endif
}


void CompressTest::testPreserveUnixModeOfSymbolicLinks()
{
#if defined(POCO_OS_FAMILY_UNIX) && defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	Poco::TemporaryFile root;
	root.createDirectories();
	const Poco::Path rootPath = Poco::Path::forDirectory(root.path());
	const Poco::Path file(rootPath, "file");
	const Poco::Path dir(rootPath, Poco::Path("dir/"));
	Poco::File(dir).createDirectories();
	createFile(file, "content");
	assertEqual (0755, setPermissions(file, 0755));
	assertEqual (0750, setPermissions(dir, 0750));
	const Poco::Path linkToFile(rootPath, "link-file");
	const Poco::Path linkToDir(rootPath, "link-dir");
	Poco::File("file").linkTo(linkToFile.toString());
	Poco::File("dir").linkTo(linkToDir.toString());
	for (const auto& link: {linkToFile, linkToDir})
	{
		// macOS and the BSDs change the permissions of the link itself, so that its mode differs from
		// 0120777; Linux does not support it, and the error is ignored.
		std::error_code error;
		std::filesystem::permissions(link.toString(), std::filesystem::perms::owner_all, std::filesystem::perm_options::replace | std::filesystem::perm_options::nofollow, error);
	}
	const auto linkMode = [](const Poco::Path& link)
	{
		const std::filesystem::perms permissions = std::filesystem::symlink_status(link.toString()).permissions() & std::filesystem::perms::mask;
		return static_cast<Poco::UInt16>(ZipFileInfo::UNIX_SYMBOLIC_LINK_TYPE | static_cast<Poco::UInt16>(permissions));
	};
	const auto compress = [&rootPath](bool preserveUnixMode, bool preserveSymbolicLinks)
	{
		std::ostringstream out(std::ios::binary);
		Compress c(out, true);
		c.setPreserveUnixMode(preserveUnixMode);
		c.setPreserveSymbolicLinks(preserveSymbolicLinks);
		c.addRecursive(rootPath, ZipCommon::CM_DEFLATE);
		c.addSymbolicLink("file", Poco::DateTime(), "added-link");
		c.close();
		return out.str();
	};
	const auto unixMode = [this](const ZipArchive& archive, const std::string& name)
	{
		const auto it = archive.findFileInfo(name);
		assertTrue (it != archive.fileInfoEnd());
		return it->second.getUnixMode();
	};

	{
		// The links are followed.
		std::istringstream in(compress(true, false));
		const ZipArchive archive(in);
		assertEqual (0100755, unixMode(archive, "link-file"));
		assertEqual (040750, unixMode(archive, "link-dir/"));
		assertEqual (0120777, unixMode(archive, "added-link"));
	}
	{
		// The links are stored as links.
		std::istringstream in(compress(true, true));
		const ZipArchive archive(in);
		assertEqual (linkMode(linkToFile), unixMode(archive, "link-file"));
		assertEqual (linkMode(linkToDir), unixMode(archive, "link-dir"));
		assertTrue (archive.findFileInfo("link-dir/") == archive.fileInfoEnd());
		assertEqual (0120777, unixMode(archive, "added-link"));
	}
	{
		// The links are stored as links, without the Unix mode option.
		std::istringstream in(compress(false, true));
		const ZipArchive archive(in);
		assertEqual (0120777, unixMode(archive, "link-file"));
		assertEqual (0120777, unixMode(archive, "link-dir"));
		assertEqual (0120777, unixMode(archive, "added-link"));
	}
#endif
}


void CompressTest::setUp()
{
}


void CompressTest::tearDown()
{
}


CppUnit::Test* CompressTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("CompressTest");

	CppUnit_addTest(pSuite, CompressTest, testSingleFile);
	CppUnit_addTest(pSuite, CompressTest, testDirectory);
	CppUnit_addTest(pSuite, CompressTest, testDataEndsWithPartOfDataDescriptorSignature);
	CppUnit_addTest(pSuite, CompressTest, testManipulator);
	CppUnit_addTest(pSuite, CompressTest, testManipulatorDel);
	CppUnit_addTest(pSuite, CompressTest, testManipulatorReplace);
	CppUnit_addTest(pSuite, CompressTest, testManipulatorZip64DataDescriptor);
	CppUnit_addTest(pSuite, CompressTest, testManipulatorCopiesEntriesWithExtraField);
	CppUnit_addTest(pSuite, CompressTest, testManipulatorKeepsAttributesOfCopiedEntries);
	CppUnit_addTest(pSuite, CompressTest, testManipulatorCopiesEntriesWithZip64DataDescriptor);
	CppUnit_addTest(pSuite, CompressTest, testManipulatorPreservesEntryOrder);
	CppUnit_addTest(pSuite, CompressTest, testManipulatorCallbackAddsEntries);
	CppUnit_addTest(pSuite, CompressTest, testSetZipComment);
	CppUnit_addTest(pSuite, CompressTest, testCloseReportsFailedWrite);
	CppUnit_addTest(pSuite, CompressTest, testAddSymbolicLink);
	CppUnit_addTest(pSuite, CompressTest, testAddSymbolicLinkRejectsIllegalTargets);
	CppUnit_addTest(pSuite, CompressTest, testAddRecursivePreservesSymbolicLinks);
	CppUnit_addTest(pSuite, CompressTest, testAddRecursiveFollowsSymbolicLinksByDefault);
	CppUnit_addTest(pSuite, CompressTest, testAddFilePreservesSymbolicLink);
	CppUnit_addTest(pSuite, CompressTest, testAddFilePreservesUnixMode);
	CppUnit_addTest(pSuite, CompressTest, testAddRecursivePreservesUnixMode);
	CppUnit_addTest(pSuite, CompressTest, testDefaultAttributes);
	CppUnit_addTest(pSuite, CompressTest, testPreserveUnixModeSkipsEntriesWithoutFile);
	CppUnit_addTest(pSuite, CompressTest, testPreserveUnixModeOfSymbolicLinks);

	return pSuite;
}
