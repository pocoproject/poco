//
// ZipTest.h
//
// Definition of the ZipTest class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier: BSL-1.0
//


#ifndef ZipTest_INCLUDED
#define ZipTest_INCLUDED


#include "Poco/Zip/Zip.h"
#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Zip/Decompress.h"
#include "CppUnit/TestCase.h"
#include <istream>
#include <string>
#include <string_view>
#include <vector>


#if defined(POCO_OS_FAMILY_UNIX) && POCO_OS != POCO_OS_VXWORKS
#define POCO_ZIP_TEST_SYMBOLIC_LINKS 1 // the platform where Decompress creates and Compress reads symbolic links
#endif


class ZipTest: public CppUnit::TestCase
{
public:
	explicit ZipTest(const std::string& name);
	~ZipTest() override;

	void testSkipSingleFile();
	void testDecompressSingleFile();
	void testDecompressSingleFileInDir();
	void testDecompress();
	void testDecompressConsistency();
	void testDecompressFlat();
	void testDecompressVuln();
	void testDecompressFlatVuln();
	void testCrcAndSizeAfterData();
	void testCrcAndSizeAfterDataWithArchive();
	void testCrcAndSizeAfterDataEncapsulated();

	static constexpr Poco::UInt64 KB = 1024;
	static constexpr Poco::UInt64 MB = 1024*KB;
	void verifyDataFile(const std::string& path, Poco::UInt64 size);
	void testDecompressZip64();
	void testValidPath();
	void testMalformedZip64();
	void testZip64ExtensibleData();
	void testUnknownMethodAndHostSystem();
	void testUnsupportedVersionNeeded();
	void testDuplicateEndOfCentralDirectory();
	void testIllegalHeader();
	void testReplaceUnsupportedMethod();
	void testOutputStreamRejectsUnsupportedEntry();
	void testDecompressFailedEntryWithDataDescriptor();
	void testSizeOrOffsetOutOfRange();
	void testKeepEntryBeyondEndOfArchive();
	void testKeepEntryWithUnreadDataDescriptor();
	void testKeepEntryWithoutRoomForZip64Field();
	void testKeepEntryKeepsOtherExtraFields();
	void testKeepEntryKeepsCentralExtraFields();
	void testSetZip64DataAddsZip64ExtraField();
	void testSetZip64DataWithoutRoomLeavesHeaderUnchanged();
	void testFileInfoSetZip64DataKeepsOtherExtraFields();
	void testReplaceNestedFileBeforeDirectoryKeepsDirectoryMetadata();
	void testManipulatorDifferingLocalAndCentralOrder();
	void testCommitKeepsTemporaryFileItDidNotOpen();
	void testDataDescriptorEntryAbove4GiB();
	void testEmptyFileName();
	void testDuplicateFileNames();
	void testTruncatedArchive();
	void testTruncatedDataDescriptor();
	void testDataDescriptorCompressedSizeOutOfRange();
	void testSyncAtEndOfArchive();
	void testNulCharacterInName();
	void testNulCharacterInNewName();
	void testDuplicateNamesDataOffsets();
	void testParseContinuesAtEndOfEntryData();
	void testDecompressTruncatedEntryData();
	void testUnixMode();
	void testUnixModeOfHostOSX();
	void testSetUnixMode();
	void testDecompressSymbolicLinkModes();
	void testDecompressRefusesEscapingSymbolicLinks();
	void testDecompressSymbolicLinkUnrestricted();
	void testDecompressSymbolicLinkWithoutCentralDirectory();
	void testDecompressDeflatedSymbolicLink();
	void testDecompressFlatSymbolicLinks();
	void testDecompressTwiceKeepsSymbolicLinkTarget();
	void testDecompressRefusesEntryBelowSymbolicLink();
	void testDecompressFileBelowSymbolicLinkEntry();
	void testDecompressSymbolicLinkReplacedByDirectory();
	void testDecompressSymbolicLinkOverwrittenByFile();
	void testDecompressRefusesOutputDirectoryAsEntry();
	void testDecompressSymbolicLinkTargetWithSlash();
	void testDecompressSymbolicLinkInReadOnlyDirectory();
	void testDecompressDuplicateNamesWithSymbolicLink();
	void testDecompressDuplicateNamesWithoutPositions();
	void testDecompressSymbolicLinkWithUnsupportedMethod();
	void testDecompressRecordsWithSameOffset();
	void testDecompressRecordNameDiffersFromLocalEntry();
	void testDecompressLinkRecordWithoutExtractedFile();
	void testDecompressSymbolicLinkWithCrcMismatch();
	void testDecompressSymbolicLinksWithUnadjustedOffsets();
	void testDecompressSymbolicLinkOnCaseInsensitiveFileSystem();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

	static std::string getTestFile(const std::string& directory, const std::string& type);

	struct EntryOrder
		/// Entry names read from the local file headers and the central directory, in file order.
	{
		std::vector<std::string> local;
		std::vector<std::string> central;
	};

	static std::string fileContent(const std::string& path);
		/// Returns the content of the file at path.

	[[nodiscard]] static EntryOrder entryOrder(const std::string& path);
		/// Parses the archive at path sequentially and returns its entry names in local header and central directory order.

#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	static std::string linkTarget(const std::string& path);
		/// Returns the target of the symbolic link at path.
#endif

private:
	void verifyTruncatedArchive(const std::vector<std::string>& records, std::string_view fileComment = {}, std::string_view archiveComment = {});
		/// Checks that a prefix of the archive made of the records is read, with the entry, the file
		/// comment and as much of the archive comment as it holds, exactly when it ends at a record
		/// boundary, within a record signature or within the archive comment, and that every other
		/// prefix is rejected with an IOException. The last record has the archive comment.

	Poco::Zip::Decompress::ZipMapping extract(std::istream& archive, const std::string& outputDir, Poco::Zip::Decompress::SymbolicLinkMode mode, bool flattenDirs = false, bool keepIncompleteFiles = false, bool checkConsistency = true);
		/// Extracts archive into outputDir, sets _errCnt to the number of EError events of this call,
		/// _lastError to the message of the last one, and returns the mapping.

	Poco::Zip::Decompress::ZipMapping extract(const std::string& archive, const std::string& outputDir, Poco::Zip::Decompress::SymbolicLinkMode mode, bool flattenDirs = false, bool keepIncompleteFiles = false, bool checkConsistency = true);
		/// Extracts archive from a seekable stream, as extract(std::istream&, ...) does.

	void onDecompressError(const void* pSender, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>& info);

	int _errCnt;
	std::string _lastError;
};


#endif // ZipTest_INCLUDED
