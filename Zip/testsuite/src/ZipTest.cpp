//
// ZipTest.cpp
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier: BSL-1.0
//


#include "ZipTest.h"
#include "Poco/Zip/Compress.h"
#include "Poco/Zip/Keep.h"
#include "Poco/Zip/SkipCallback.h"
#include "Poco/Zip/ParseCallback.h"
#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Zip/ZipException.h"
#include "Poco/Zip/ZipArchive.h"
#include "Poco/Zip/ZipArchiveInfo.h"
#include "Poco/Zip/ZipStream.h"
#include "Poco/Zip/Decompress.h"
#include "Poco/Zip/ZipCommon.h"
#include "Poco/Zip/ZipFileInfo.h"
#include "Poco/Zip/ZipArchiveInfo.h"
#include "Poco/Zip/ZipDataInfo.h"
#include "Poco/Zip/ZipManipulator.h"
#include "Poco/Zip/ZipUtil.h"
#include "Poco/StreamCopier.h"
#include "Poco/File.h"
#include "Poco/FileStream.h"
#include "Poco/URI.h"
#include "Poco/Path.h"
#include "Poco/Delegate.h"
#include "Poco/StreamCopier.h"
#include "Poco/Environment.h"
#include "Poco/BinaryWriter.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Exception.h"
#include "Poco/Checksum.h"
#include "Poco/DateTime.h"
#include "Poco/Buffer.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
#include <unistd.h>
#endif
#include <algorithm>
#include <cstddef>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <limits>
#include <set>
#include <sstream>
#include <streambuf>
#include <string>
#include <string_view>
#include <utility>
#include <vector>


using namespace Poco::Zip;


namespace
{
	// The archives built below hold one entry, a.txt, stored with the content "hello".
	constexpr std::string_view ENTRY_NAME = "a.txt";
	constexpr std::string_view ENTRY_DATA = "hello";
	constexpr std::string_view DEFLATED_DATA("\xcb\x48\xcd\xc9\xc9\x07\x00", 7); // raw deflate stream of ENTRY_DATA
	constexpr Poco::UInt32 ENTRY_CRC = 0x3610A686;
	constexpr Poco::UInt32 ENTRY_SIZE = static_cast<Poco::UInt32>(ENTRY_DATA.size());
	constexpr Poco::UInt16 ENTRY_NAME_LENGTH = static_cast<Poco::UInt16>(ENTRY_NAME.size());
	constexpr Poco::UInt16 ENTRY_TIME = 0;
	constexpr Poco::UInt16 ENTRY_DATE = 0x0021; // 1980-01-01
	constexpr Poco::UInt16 ENTRY_COUNT = 1;
	constexpr Poco::UInt32 CENTRAL_DIRECTORY_SIZE = 46 + ENTRY_NAME_LENGTH; // fixed fields and the name

	// ZipLocalFileHeader reads the upper byte of the version needed to extract as the host system.
	constexpr Poco::UInt16 VERSION_20 = 0x0014;
	constexpr Poco::UInt16 VERSION_45 = 0x002D;

	constexpr Poco::UInt16 ENCRYPTION_FLAG = 0x0001;      // the entry data is encrypted
	constexpr Poco::UInt16 DATA_DESCRIPTOR_FLAG = 0x0008; // CRC-32 and sizes follow the data

	constexpr Poco::UInt16 VERSION_20_UNIX = 0x0314; // version made by 2.0, host system Unix
	constexpr Poco::UInt32 SYMBOLIC_LINK_ATTRIBUTES = static_cast<Poco::UInt32>(ZipFileInfo::UNIX_SYMBOLIC_LINK_MODE) << 16;

	constexpr Poco::UInt64 OUT_OF_RANGE = static_cast<Poco::UInt64>(1) << 62; // above the limit for sizes and offsets

	constexpr Poco::UInt16 OTHER_EXTRA_ID = 0x6666; // an extra field that Zip does not interpret


	std::string zip64ExtraField(std::initializer_list<Poco::UInt64> values)
		/// Returns a ZIP64 extra field that holds the given values.
	{
		std::ostringstream ostr;
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		writer << ZipCommon::ZIP64_EXTRA_ID << static_cast<Poco::UInt16>(values.size() * ZipCommon::ZIP64_VALUE_SIZE);
		for (const Poco::UInt64 value: values)
		{
			writer << value;
		}
		return ostr.str();
	}


	std::string otherExtraField(std::string_view data)
		/// Returns an extra field with the ID OTHER_EXTRA_ID that holds data.
	{
		std::ostringstream ostr;
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		writer << OTHER_EXTRA_ID << static_cast<Poco::UInt16>(data.size());
		writer.writeRaw(data.data(), static_cast<std::streamsize>(data.size()));
		return ostr.str();
	}


	struct Entry
		/// The fields of a local file header and a central directory entry that the tests change.
	{
		Poco::UInt16 versionMadeBy = VERSION_20;     // central directory entry only
		Poco::UInt16 versionNeeded = VERSION_20;
		Poco::UInt16 flags = 0;
		ZipCommon::CompressionMethod method = ZipCommon::CM_STORE;
		std::string_view name = ENTRY_NAME;
		std::string_view data = ENTRY_DATA;          // written after the local file header
		Poco::UInt32 crc = ENTRY_CRC;
		Poco::UInt32 compressedSize = ENTRY_SIZE;
		Poco::UInt32 uncompressedSize = ENTRY_SIZE;
		Poco::UInt32 externalAttributes = 0;         // central directory entry only
		Poco::UInt32 localHeaderOffset = 0;          // central directory entry only
		std::string extraField{};
		std::string_view comment{};                  // central directory entry only
	};


	std::string localFile(const Entry& entry)
		/// Returns the local file header of the entry, followed by its data.
	{
		std::ostringstream ostr;
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		writer.writeRaw(ZipLocalFileHeader::HEADER, ZipCommon::HEADER_SIZE);
		writer << entry.versionNeeded << entry.flags << static_cast<Poco::UInt16>(entry.method);
		writer << ENTRY_TIME << ENTRY_DATE << entry.crc << entry.compressedSize << entry.uncompressedSize;
		writer << static_cast<Poco::UInt16>(entry.name.size()) << static_cast<Poco::UInt16>(entry.extraField.size());
		writer.writeRaw(entry.name.data(), entry.name.size());
		writer.writeRaw(entry.extraField.data(), entry.extraField.size());
		writer.writeRaw(entry.data.data(), entry.data.size());
		return ostr.str();
	}


	std::string centralDirectoryEntry(const Entry& entry)
		/// Returns the central directory header of the entry.
	{
		std::ostringstream ostr;
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		writer.writeRaw(ZipFileInfo::HEADER, ZipCommon::HEADER_SIZE);
		writer << entry.versionMadeBy << entry.versionNeeded << entry.flags << static_cast<Poco::UInt16>(entry.method);
		writer << ENTRY_TIME << ENTRY_DATE << entry.crc << entry.compressedSize << entry.uncompressedSize;
		writer << static_cast<Poco::UInt16>(entry.name.size()) << static_cast<Poco::UInt16>(entry.extraField.size());
		writer << static_cast<Poco::UInt16>(entry.comment.size());
		writer.writeRaw(std::string(4, '\0'));                 // disk, internal attributes
		writer << entry.externalAttributes;
		writer << entry.localHeaderOffset;
		writer.writeRaw(entry.name.data(), entry.name.size());
		writer.writeRaw(entry.extraField.data(), entry.extraField.size());
		writer.writeRaw(entry.comment.data(), entry.comment.size());
		return ostr.str();
	}


	std::string endOfCentralDirectory(Poco::UInt32 directoryOffset, std::string_view comment = {}, Poco::UInt16 entryCount = ENTRY_COUNT, Poco::UInt32 directorySize = CENTRAL_DIRECTORY_SIZE)
		/// Returns the end of central directory record of disk 0 with the given archive comment.
	{
		std::ostringstream ostr;
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		writer.writeRaw(ZipArchiveInfo::HEADER, ZipCommon::HEADER_SIZE);
		writer.writeRaw(std::string(4, '\0'));                 // number of this disk, disk with the directory
		writer << entryCount << entryCount << directorySize << directoryOffset;
		writer << static_cast<Poco::UInt16>(comment.size());
		writer.writeRaw(comment.data(), comment.size());
		return ostr.str();
	}


	std::string zip64EndOfCentralDirectory(Poco::UInt64 recordOffset, Poco::UInt64 directoryOffset)
		/// Returns the ZIP64 end of central directory record of disk 0, which starts at
		/// recordOffset, followed by its locator.
	{
		constexpr Poco::UInt64 RECORD_SIZE = 44; // the record without its signature and this field
		std::ostringstream ostr;
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		writer.writeRaw(ZipArchiveInfo64::HEADER, ZipCommon::HEADER_SIZE);
		writer << RECORD_SIZE << VERSION_45 << VERSION_45;
		writer.writeRaw(std::string(8, '\0'));                 // number of this disk, disk with the directory
		writer << static_cast<Poco::UInt64>(ENTRY_COUNT) << static_cast<Poco::UInt64>(ENTRY_COUNT);
		writer << static_cast<Poco::UInt64>(CENTRAL_DIRECTORY_SIZE) << directoryOffset;
		writer.writeRaw(ZipArchiveInfo64::LOCATOR_HEADER, ZipCommon::HEADER_SIZE);
		writer.writeRaw(std::string(4, '\0'));                 // disk with the ZIP64 record
		writer << recordOffset << static_cast<Poco::UInt32>(1); // total number of disks
		return ostr.str();
	}


	std::string singleEntryArchive(ZipCommon::CompressionMethod method)
		/// Returns a complete archive that holds the entry.
	{
		std::string data = localFile({.method = method});
		const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
		data += centralDirectoryEntry({.method = method});
		data += endOfCentralDirectory(directoryOffset);
		return data;
	}


	void createDataFile(const std::string& path, Poco::UInt64 size)
		/// Creates the file at path with size bytes, which have the value n (modulo 256) in the n-th MB.
		/// Throws a FileException if the file cannot be created or written.
	{
		Poco::FileOutputStream out(path, std::ios::trunc);
		Poco::Buffer<char> buffer(ZipTest::MB);
		for (int i = 0; size != 0; ++i)
		{
			std::memset(buffer.begin(), i, buffer.size());
			const Poco::UInt64 bytesToWrite = std::min(size, static_cast<Poco::UInt64>(buffer.size()));
			out.write(buffer.begin(), static_cast<std::streamsize>(bytesToWrite));
			size -= bytesToWrite;
		}
		out.close();
		if (!out)
			throw Poco::WriteFileException(path);
	}


	struct DataFile
		/// A file that createZip64Archive() stores.
	{
		const char* name = nullptr;
		Poco::UInt64 size = 0;
	};


	constexpr DataFile ZIP64_DATA_FILES[] =
	{
		{"data1.bin", 4096*ZipTest::KB + 1},
		{"data2.bin", 16*ZipTest::KB},
		{"data3.bin", 4096*ZipTest::KB - 1}
	};
		/// The files of the archive that createZip64Archive() writes.


	ZipArchive createZip64Archive(const std::string& archivePath, const std::string& dataDir)
		/// Creates the directory dataDir with a file for each entry of ZIP64_DATA_FILES, filled as
		/// ZipTest::verifyDataFile() expects, and stores the files under their names in the new archive
		/// archivePath, with ZIP64 extra fields. Returns the archive.
	{
		const Poco::Path dataPath(Poco::Path::forDirectory(dataDir));
		Poco::File(dataPath).createDirectories();
		Poco::FileOutputStream out(archivePath, std::ios::trunc);
		Compress c(out, true, true);
		for (const auto& [name, size]: ZIP64_DATA_FILES)
		{
			const Poco::Path file(dataPath, name);
			createDataFile(file.toString(), size);
			c.addFile(file, name, ZipCommon::CM_STORE);
		}
		return c.close();
	}


	class SkipDataCallback: public ParseCallback
		/// Skips the data of the entry and leaves its data descriptor to the header.
	{
	public:
		bool handleZipEntry(std::istream& zipStream, const ZipLocalFileHeader&) override
		{
			zipStream.seekg(ENTRY_SIZE, std::ios_base::cur);
			return true;
		}
	};


	class CopyHeadersCallback: public SkipCallback
		/// Copies the header of each entry before its data descriptor is read, and skips the data.
	{
	public:
		bool handleZipEntry(std::istream& zipStream, const ZipLocalFileHeader& hdr) override
		{
			_headers.push_back(hdr);
			return SkipCallback::handleZipEntry(zipStream, hdr);
		}

		[[nodiscard]] const std::vector<ZipLocalFileHeader>& headers() const
		{
			return _headers;
		}

	private:
		std::vector<ZipLocalFileHeader> _headers;
	};


	class OffsetStreamBuf: public std::streambuf
		/// Serves the data as if it started at the given offset of the stream.
	{
	public:
		OffsetStreamBuf(std::string data, std::streamoff offset):
			_data(std::move(data)),
			_offset(offset)
		{
			setg(_data.data(), _data.data(), _data.data() + _data.size());
		}

	protected:
		pos_type seekoff(off_type off, std::ios_base::seekdir dir, std::ios_base::openmode which) override
		{
			if (dir == std::ios_base::cur)
				off += _offset + (gptr() - eback());
			else if (dir == std::ios_base::end)
				off += _offset + static_cast<off_type>(_data.size());
			return seekpos(pos_type(off), which);
		}

		pos_type seekpos(pos_type pos, std::ios_base::openmode which) override
		{
			const off_type index = static_cast<off_type>(pos) - _offset;
			if ((which & std::ios_base::in) == 0 || index < 0 || index > static_cast<off_type>(_data.size()))
				return pos_type(static_cast<off_type>(-1));
			setg(eback(), eback() + index, egptr());
			return pos;
		}

	private:
		std::string _data;
		std::streamoff _offset;
	};


	struct ArchiveEntry
		/// An entry for createArchive().
	{
		std::string name;                    // a name that ends with '/' is added with Compress::addDirectory()
		std::string content{};
		bool symbolicLink = false;
		ZipCommon::CompressionMethod method = ZipCommon::CM_STORE;
	};


	std::string createArchive(const std::vector<ArchiveEntry>& entries)
		/// Returns the archive that Compress writes from entries with addFile(std::istream&, ...), with
		/// the central directory entries of the symbolic links given the Unix mode of a symbolic link.
		/// The content is not checked, so the tests can use targets that addSymbolicLink() refuses.
	{
		std::ostringstream out(std::ios::binary);
		Compress compress(out, true);
		std::set<std::string> links;
		for (const ArchiveEntry& entry: entries)
		{
			if (entry.name.ends_with('/'))
			{
				compress.addDirectory(Poco::Path(entry.name), Poco::DateTime());
			}
			else
			{
				std::istringstream content(entry.content);
				compress.addFile(content, Poco::DateTime(), Poco::Path(entry.name), entry.method);
			}
			if (entry.symbolicLink)
				links.insert(entry.name);
		}
		compress.close();

		const std::string_view signature(ZipFileInfo::HEADER, ZipCommon::HEADER_SIZE);
		std::string data = out.str();
		std::size_t pos = data.find(signature);
		while (pos < data.size() && std::string_view(data).substr(pos).starts_with(signature))
		{
			std::istringstream istr(data.substr(pos));
			ZipFileInfo info(istr, false);
			if (links.contains(info.getFileName()))
			{
				info.setUnixMode(ZipFileInfo::UNIX_SYMBOLIC_LINK_MODE);
				data.replace(pos, info.getHeaderSize(), info.createHeader());
			}
			pos += info.getHeaderSize();
		}
		return data;
	}


#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	Entry storedEntry(std::string_view name, std::string_view data, bool symbolicLink = false)
		/// Returns a stored entry with the CRC and the size of data. If symbolicLink is true, its
		/// central directory record has the Unix mode of a symbolic link.
	{
		Poco::Checksum crc(Poco::Checksum::TYPE_CRC32);
		crc.update(data.data(), static_cast<unsigned>(data.size()));
		const auto size = static_cast<Poco::UInt32>(data.size());
		return {
			.versionMadeBy = symbolicLink ? VERSION_20_UNIX : VERSION_20,
			.name = name,
			.data = data,
			.crc = crc.checksum(),
			.compressedSize = size,
			.uncompressedSize = size,
			.externalAttributes = symbolicLink ? SYMBOLIC_LINK_ATTRIBUTES : 0
		};
	}


	struct Record
		/// A central directory record for archiveOf().
	{
		std::size_t localEntry;                      // index of the local entry whose offset the record gets
		Entry entry;
	};


	std::string archiveOf(const std::vector<Entry>& localEntries, const std::vector<Record>& records, std::string_view prefix = {})
		/// Returns prefix, the local entries and the central directory records, in the given orders.
		/// The offsets in the records count from the end of prefix.
	{
		std::string data(prefix);
		std::vector<Poco::UInt32> offsets;
		for (const Entry& entry: localEntries)
		{
			offsets.push_back(static_cast<Poco::UInt32>(data.size() - prefix.size()));
			data += localFile(entry);
		}
		const auto directoryOffset = static_cast<Poco::UInt32>(data.size() - prefix.size());
		for (const auto& [localEntry, entry]: records)
		{
			Entry record = entry;
			record.localHeaderOffset = offsets.at(localEntry);
			data += centralDirectoryEntry(record);
		}
		const auto directorySize = static_cast<Poco::UInt32>(data.size() - prefix.size() - directoryOffset);
		return data + endOfCentralDirectory(directoryOffset, {}, static_cast<Poco::UInt16>(records.size()), directorySize);
	}


	std::vector<Record> recordsOf(const std::vector<Entry>& entries)
		/// Returns one central directory record per entry, in the same order.
	{
		std::vector<Record> records;
		records.reserve(entries.size());
		for (std::size_t i = 0; i < entries.size(); ++i)
		{
			records.push_back({i, entries[i]});
		}
		return records;
	}


	class NonSeekableStreamBuf: public std::streambuf
		/// Serves the data without positions: the seek functions of std::streambuf fail.
	{
	public:
		explicit NonSeekableStreamBuf(std::string data):
			_data(std::move(data))
		{
			setg(_data.data(), _data.data(), _data.data() + _data.size());
		}

	private:
		std::string _data;
	};
#endif
}


ZipTest::ZipTest(const std::string& name): CppUnit::TestCase(name)
{
}


ZipTest::~ZipTest() = default;


void ZipTest::testSkipSingleFile()
{
	std::string testFile = getTestFile("data", "test.zip");
	Poco::FileInputStream inp(testFile);
	assertTrue (inp.good());
	SkipCallback skip;
	ZipLocalFileHeader hdr(inp, false, skip);
	assertTrue (ZipCommon::HS_FAT == hdr.getHostSystem());
	int major = hdr.getMajorVersionNumber();
	assertTrue (major <= 2);
	std::size_t hdrSize = hdr.getHeaderSize();
	assertTrue (hdrSize > 30);
	assertTrue (!hdr.isEncrypted());
}


void ZipTest::testCrcAndSizeAfterDataEncapsulated()
{
	// touch empty.txt
	// zip -fd foo.zip empty.txt
	// zip -fd encapsulated.zip foo.zip
	std::string testFile = getTestFile("data", "encapsulated.zip");
	Poco::FileInputStream inp(testFile);
	assertTrue(inp.good());

	ZipArchive arch(inp);
	ZipArchive::FileHeaders::const_iterator it = arch.findHeader("foo.zip");
	assertTrue(it != arch.headerEnd());
	inp.clear(); // inp eof(), should clear

	ZipInputStream zipin(inp, it->second);
	std::ostringstream out(std::ios::binary);
	Poco::StreamCopier::copyStream(zipin, out);

	std::string result = out.str();
	// sub zip
	std::istringstream istr(result);
	ZipArchive subArch(istr);
	it = subArch.findHeader("empty.txt");
	assertTrue(it != subArch.headerEnd());
	assertTrue(it->second.getCompressedSize() == 0);
	assertTrue(it->second.getUncompressedSize() == 0);
}


void ZipTest::testDecompressSingleFile()
{
	std::string testFile = getTestFile("data", "test.zip");
	Poco::FileInputStream inp(testFile);
	assertTrue (inp.good());
	ZipArchive arch(inp);
	ZipArchive::FileHeaders::const_iterator it = arch.findHeader("testfile.txt");
	assertTrue (it != arch.headerEnd());
	ZipInputStream zipin (inp, it->second);
	std::ostringstream out(std::ios::binary);
	Poco::StreamCopier::copyStream(zipin, out);
	assertTrue (!out.str().empty());
}


void ZipTest::testDecompressSingleFileInDir()
{
	std::string testFile = getTestFile("data","test.zip");
	Poco::FileInputStream inp(testFile);
	assertTrue (inp.good());
	ZipArchive arch(inp);
	ZipArchive::FileHeaders::const_iterator it = arch.findHeader("testdir/testfile.txt");
	assertTrue (it != arch.headerEnd());
	ZipInputStream zipin (inp, it->second);
	std::ostringstream out(std::ios::binary);
	Poco::StreamCopier::copyStream(zipin, out);
	assertTrue (!out.str().empty());
}


void ZipTest::testCrcAndSizeAfterData()
{
	std::string testFile = getTestFile("data", "data.zip");
	Poco::FileInputStream inp(testFile);
	assertTrue (inp.good());
	Poco::TemporaryFile outputDir;
	Decompress dec(inp, outputDir.path());
	dec.EError += Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	dec.decompressAllFiles();
	dec.EError -= Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	assertTrue (_errCnt == 0);
	assertTrue (!dec.mapping().empty());
}


void ZipTest::testCrcAndSizeAfterDataWithArchive()
{
	std::string testFile = getTestFile("data", "data.zip");
	Poco::FileInputStream inp(testFile);
	assertTrue (inp.good());
	Poco::Zip::ZipArchive zip(inp);
	inp.clear();
	inp.seekg(0);
	Poco::TemporaryFile outputFile;
	Poco::Zip::ZipArchive::FileHeaders::const_iterator it = zip.headerBegin();
	for ( ; it!=zip.headerEnd(); ++it)
	{
		Poco::Zip::ZipInputStream zipis(inp,it->second);
		Poco::Path path(it->second.getFileName());
		if (path.isFile())
		{
			Poco::FileOutputStream os(outputFile.path());
			Poco::StreamCopier::copyStream(zipis,os);
		}
	}
}


std::string ZipTest::getTestFile(const std::string& directory, const std::string& file)
{
	std::ostringstream ostr;
	ostr << directory << '/' << file;
	std::string validDir(ostr.str());
	Poco::Path pathPattern(validDir);
	if (Poco::File(pathPattern).exists())
	{
		return validDir;
	}

	ostr.str("");
	ostr << "/Zip/testsuite/" << directory << '/' << file;
	validDir = Poco::Environment::get("POCO_BASE") + ostr.str();
	pathPattern = validDir;

	if (!Poco::File(pathPattern).exists())
	{
		std::cout << "Can't find " << validDir << std::endl;
		throw Poco::NotFoundException("cannot locate directory containing valid Zip test files");
	}
	return validDir;
}


std::string ZipTest::fileContent(const std::string& path)
{
	Poco::FileInputStream in(path);
	std::string content;
	Poco::StreamCopier::copyToString(in, content);
	return content;
}


ZipTest::EntryOrder ZipTest::entryOrder(const std::string& path)
{
	Poco::FileInputStream in(path);
	SkipCallback skip;
	EntryOrder order;
	while (in.good() && !in.eof())
	{
		char header[ZipCommon::HEADER_SIZE] = {'\x00', '\x00', '\x00', '\x00'};
		in.read(header, ZipCommon::HEADER_SIZE);
		if (in.gcount() != ZipCommon::HEADER_SIZE)
			break;
		if (std::memcmp(header, ZipLocalFileHeader::HEADER, ZipCommon::HEADER_SIZE) == 0)
		{
			const ZipLocalFileHeader entry(in, true, skip);
			order.local.push_back(entry.getFileName());
		}
		else if (std::memcmp(header, ZipFileInfo::HEADER, ZipCommon::HEADER_SIZE) == 0)
		{
			const ZipFileInfo info(in, true);
			order.central.push_back(info.getFileName());
		}
		else if (std::memcmp(header, ZipArchiveInfo::HEADER, ZipCommon::HEADER_SIZE) == 0)
		{
			[[maybe_unused]] const ZipArchiveInfo info(in, true);
		}
		else if (std::memcmp(header, ZipArchiveInfo64::HEADER, ZipCommon::HEADER_SIZE) == 0)
		{
			[[maybe_unused]] const ZipArchiveInfo64 info(in, true);
		}
		else
		{
			throw ZipException("Unexpected header in zip file");
		}
	}
	return order;
}


#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
std::string ZipTest::linkTarget(const std::string& path)
{
	// readlink() truncates silently; a target that fills the buffer is longer than the limit.
	char buffer[ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE + 1];
	const ssize_t length = ::readlink(path.c_str(), buffer, sizeof(buffer));
	if (length < 0)
		throw Poco::IOException("Cannot read symbolic link", path);
	if (static_cast<std::size_t>(length) == sizeof(buffer))
		throw Poco::IOException("Symbolic link target too long", path);
	return std::string(buffer, static_cast<std::size_t>(length));
}
#endif


void ZipTest::testDecompress()
{
	std::string testFile = getTestFile("data", "test.zip");
	Poco::FileInputStream inp(testFile);
	assertTrue (inp.good());
	Poco::TemporaryFile outputDir;
	Decompress dec(inp, outputDir.path());
	dec.EError += Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	dec.decompressAllFiles();
	dec.EError -= Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	assertTrue (_errCnt == 0);
	assertTrue (!dec.mapping().empty());
}


void ZipTest::testDecompressFlat()
{
	std::string testFile = getTestFile("data", "test.zip");
	Poco::FileInputStream inp(testFile);
	assertTrue (inp.good());
	Poco::TemporaryFile outputDir;
	Decompress dec(inp, outputDir.path(), true);
	dec.EError += Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	dec.decompressAllFiles();
	dec.EError -= Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	assertTrue (_errCnt == 0);
	assertTrue (!dec.mapping().empty());
}


void ZipTest::testDecompressVuln()
{
	std::string testFile = getTestFile("data", "vuln.zip");
	Poco::FileInputStream inp(testFile);
	assertTrue (inp.good());
	Poco::TemporaryFile outputDir;
	Decompress dec(inp, outputDir.path());
	dec.EError += Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	dec.decompressAllFiles();
	dec.EError -= Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	assertTrue (_errCnt == 1);
	assertTrue (dec.mapping().empty());
}


void ZipTest::testDecompressFlatVuln()
{
	std::string testFile = getTestFile("data", "vuln.zip");
	Poco::FileInputStream inp(testFile);
	assertTrue (inp.good());
	Poco::TemporaryFile outputDir;
	Decompress dec(inp, outputDir.path(), true);
	dec.EError += Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	dec.decompressAllFiles();
	dec.EError -= Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	assertTrue (_errCnt == 0);
	assertTrue (!dec.mapping().empty());
}


void ZipTest::verifyDataFile(const std::string& path, Poco::UInt64 size)
{
	Poco::FileInputStream in(path);
	assertTrue ( ! in.fail() );
	Poco::Buffer<char> buffer1(MB);
	Poco::Buffer<char> buffer2(MB);
	for (int i = 0; size != 0; i++)
	{
		std::memset(buffer1.begin(), i, buffer1.size());
		std::memset(buffer2.begin(), 0, buffer2.size());
		Poco::UInt64 bytesToRead = std::min(size, static_cast<Poco::UInt64>(buffer2.size()));
		in.read(buffer2.begin(), bytesToRead);
		assertTrue (!in.fail() );
		assertTrue (std::memcmp(buffer1.begin(), buffer2.begin(), static_cast<std::size_t>(bytesToRead)) == 0);
		size -= bytesToRead;
	}
	char c;
	in.read(&c, 1);
	assertTrue ( in.eof() );
}


void ZipTest::testDecompressZip64()
{
	Poco::TemporaryFile dataDir;
	Poco::TemporaryFile zipFile;
	const ZipArchive archive = createZip64Archive(zipFile.path(), dataDir.path());
	Poco::TemporaryFile outputDir;
	Poco::FileInputStream in(zipFile.path());
	Decompress c(in, outputDir.path());
	c.decompressAllFiles();
	for (const auto& [name, size]: ZIP64_DATA_FILES)
	{
		const auto it = archive.findHeader(name);
		assertTrue (it != archive.headerEnd());
		assertEqual (size, it->second.getUncompressedSize());
		assertEqual (size, it->second.getCompressedSize());
		verifyDataFile(Poco::Path(Poco::Path::forDirectory(outputDir.path()), name).toString(), size);
	}
}


void ZipTest::testDecompressConsistency()
{
	// test archives with borked file headers, but correct directory
	const std::string testArchives[] =
	{
		"consistency-crc32.zip",
		"consistency-uncompressed.zip"
	};


	for (const std::string &archive : testArchives)
	{
		//
		// test decompressing all files
		//
		{
			Poco::FileInputStream inputStream(getTestFile("data", archive));
			assertTrue (inputStream.good());

			Poco::TemporaryFile outputDir;
			Decompress dec(inputStream, outputDir.path());

			try {
				dec.decompressAllFiles();
				assertTrue (false);
			}
			catch (const ZipException &e)
			{
			}
		}

		
		//
		// test decompressing all files (ignore consistency check)
		//
		{
			Poco::FileInputStream inputStream(getTestFile("data", archive));
			assertTrue (inputStream.good());

			Poco::TemporaryFile outputDir;
			Decompress dec(inputStream, outputDir.path());

			// should not throw since consistency checks are ignored
			try {
				dec.decompressAllFiles(false);
			}
			catch (const ZipException &e)
			{
				assertTrue (false);
			}
		}


		//
		// test decompressing single file
		//
		{
			Poco::FileInputStream inputStream(getTestFile("data", archive));
			assertTrue (inputStream.good());

			ZipArchive archive(inputStream);

			// File decompression code is skipped since
			// we are not expecting archive to be processed further
			try
			{
				archive.checkConsistency();
				assertTrue (false);
			}
			catch (const ZipException &e)
			{
			}
		}
	};
}

void ZipTest::testValidPath()
{
	assertTrue (ZipCommon::isValidPath("."));
	assertTrue (ZipCommon::isValidPath("file.txt"));
	assertTrue (ZipCommon::isValidPath(".file.txt"));
	assertTrue (ZipCommon::isValidPath("..file.txt"));
	assertTrue (ZipCommon::isValidPath("file.txt.."));
	assertTrue (ZipCommon::isValidPath(".file..txt"));
	assertTrue (ZipCommon::isValidPath("~file..txt"));
	assertTrue (ZipCommon::isValidPath("~file/~"));
	assertTrue (ZipCommon::isValidPath("dir/~"));
	assertTrue (ZipCommon::isValidPath("some"));
	assertTrue (ZipCommon::isValidPath("some/dir"));
	assertTrue (ZipCommon::isValidPath("some/dir/or/another"));
	assertTrue (ZipCommon::isValidPath("some/dir/./another"));
	assertTrue (ZipCommon::isValidPath("some/dir/or/another/file.txt"));
	assertTrue (ZipCommon::isValidPath("s~me\\d.r\\.or..\\an..her\\file.txt"));
	assertTrue (ZipCommon::isValidPath("some\\dir\\or\\another"));
	assertTrue (ZipCommon::isValidPath("some\\dir\\or\\another\\file.txt"));
	assertTrue (ZipCommon::isValidPath("s~me\\d.r/.or..\\an..her\\file.txt"));

	assertTrue (!ZipCommon::isValidPath("/../"));
	assertTrue (!ZipCommon::isValidPath("/"));
	assertTrue (!ZipCommon::isValidPath("\\..\\"));
	assertTrue (!ZipCommon::isValidPath("/..\\"));
	assertTrue (!ZipCommon::isValidPath("\\../"));
	assertTrue (!ZipCommon::isValidPath(".."));
	assertTrue (!ZipCommon::isValidPath("~/"));
	assertTrue (!ZipCommon::isValidPath("~/~"));
	assertTrue (!ZipCommon::isValidPath("/~"));
	assertTrue (!ZipCommon::isValidPath("/file.txt"));
	assertTrue (!ZipCommon::isValidPath("~/file.txt"));
	assertTrue (!ZipCommon::isValidPath("some/dir/or/../another/file.txt"));
	assertTrue (!ZipCommon::isValidPath("C:\\Windows\\system32"));
	assertTrue (!ZipCommon::isValidPath(std::string("a\0b", 3)));
	assertTrue (!ZipCommon::isValidPath(std::string("..\0/x", 5)));
}


Decompress::ZipMapping ZipTest::extract(std::istream& archive, const std::string& outputDir, Decompress::SymbolicLinkMode mode, bool flattenDirs, bool keepIncompleteFiles, bool checkConsistency)
{
	_errCnt = 0;
	_lastError.clear();
	Decompress dec(archive, outputDir, flattenDirs, keepIncompleteFiles);
	dec.setSymbolicLinkMode(mode);
	dec.EError += Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	dec.decompressAllFiles(checkConsistency);
	dec.EError -= Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	return dec.mapping();
}


Decompress::ZipMapping ZipTest::extract(const std::string& archive, const std::string& outputDir, Decompress::SymbolicLinkMode mode, bool flattenDirs, bool keepIncompleteFiles, bool checkConsistency)
{
	std::istringstream istr(archive);
	return extract(istr, outputDir, mode, flattenDirs, keepIncompleteFiles, checkConsistency);
}


void ZipTest::onDecompressError(const void* pSender, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>& info)
{
	++_errCnt;
	_lastError = info.second;
}


void ZipTest::setUp()
{
	_errCnt = 0;
}


void ZipTest::tearDown()
{
}


void ZipTest::testMalformedZip64()
{
	// A ZIP64 end of central directory record whose declared size is far larger
	// than the data present must not drive an allocation from that number, and a
	// truncated ZIP64 extra field must not be read past the bytes available.
	{
		std::string data;
		data.append("PK\x06\x06", 4);                        // ZIP64 end of central directory
		const char hugeSize[8] = { '\xff', '\xff', '\xff', '\xff', '\xff', '\xff', '\xff', '\x7f' };
		data.append(hugeSize, 8);                             // record size: ~2^63
		data.append(48, '\0');                                // the fixed part and a little payload, then EOF
		std::istringstream istr(data);
		try
		{
			ZipArchive arch(istr);
			fail("malformed ZIP64 record must be rejected");
		}
		catch (Poco::Exception&)
		{
		}
	}

	// A declared record size above the largest std::streamsize is rejected as
	// truncated before it is converted to a stream count.
	{
		std::string data;
		data.append("PK\x06\x06", 4);                        // ZIP64 end of central directory
		data.append(8, '\xff');                              // record size: 2^64 - 1
		data.append(44, '\0');                               // fixed fields, then EOF
		std::istringstream istr(data);
		try
		{
			ZipArchiveInfo64 info(istr, false);
			fail("ZIP64 record size above the stream limit must be rejected");
		}
		catch (Poco::DataFormatException&)
		{
		}
	}

	// A central directory header whose ZIP64 extra field declares more bytes
	// than the field actually holds must not be read past that field.
	{
		std::string data;
		data.append("PK\x01\x02", 4);                          // central directory header
		data.append(2, '\0');                                  // version made by
		data.append("\x2d\x00", 2);                            // version needed 4.5
		data.append(2, '\0');                                  // general purpose flags
		data.append(2, '\0');                                  // compression method
		data.append(4, '\0');                                  // time and date
		data.append(4, '\0');                                  // crc32
		const char magic[4] = { '\xff', '\xff', '\xff', '\xff' };
		data.append(magic, 4);                                 // compressed size
		data.append(magic, 4);                                 // uncompressed size
		data.append("\x01\x00", 2);                            // file name length
		data.append("\x08\x00", 2);                            // extra field length: 8
		data.append(2, '\0');                                  // file comment length
		data.append(2, '\0');                                  // disk number start
		data.append(2, '\0');                                  // internal attributes
		data.append(4, '\0');                                  // external attributes
		data.append(magic, 4);                                 // local header offset
		data.append("a", 1);                                   // file name
		data.append("\x01\x00", 2);                            // extra field id: ZIP64
		data.append("\x18\x00", 2);                            // declared size 24, 4 present
		data.append(4, '\0');
		std::istringstream istr(data);
		try
		{
			ZipArchive arch(istr);
		}
		catch (Poco::Exception&)
		{
			// Rejecting the archive is fine, reading out of bounds is not. Under
			// AddressSanitizer this is what catches a regression.
		}
	}

	// The same mismatch in a local file header. The compressed size is left at
	// zero so the entry is skipped normally and the extra field is the only
	// thing under test.
	{
		std::string data;
		data.append("PK\x03\x04", 4);
		data.append("\x2d\x00", 2);                            // version needed 4.5
		data.append(2, '\0');                                  // general purpose flags
		data.append(2, '\0');                                  // compression method: store
		data.append(4, '\0');                                  // time and date
		data.append(4, '\0');                                  // crc32
		data.append(4, '\0');                                  // compressed size: 0
		const char magic[4] = { '\xff', '\xff', '\xff', '\xff' };
		data.append(magic, 4);                                 // uncompressed size: magic
		data.append("\x01\x00", 2);                            // file name length
		data.append("\x08\x00", 2);                            // extra field length: 8
		data.append("a", 1);                                   // file name
		data.append("\x01\x00", 2);                            // extra field id: ZIP64
		data.append("\x10\x00", 2);                            // declared size 16, 4 present
		data.append(4, '\0');
		std::istringstream istr(data);
		try
		{
			ZipArchive arch(istr);
			// The declared ZIP64 size exceeds the field, so no value may have
			// been taken from beyond it: the header value stays untouched.
			auto it = arch.headerBegin();
			if (it != arch.headerEnd())
				assertTrue (it->second.getUncompressedSize() == ZipCommon::ZIP64_MAGIC);
		}
		catch (Poco::Exception&)
		{
		}
	}

}


void ZipTest::testZip64ExtensibleData()
{
	// The extensible data sector of a ZIP64 end of central directory record,
	// larger than one copy buffer here, is read in full and written back unchanged.
	std::string sector(10000, '\0');
	for (std::size_t i = 0; i < sector.size(); ++i)
		sector[i] = static_cast<char>('a' + i % 26);

	std::string data;
	data.append("PK\x06\x06", 4);                            // ZIP64 end of central directory
	const char recordSize[8] = { '\x3c', '\x27', 0, 0, 0, 0, 0, 0 };
	data.append(recordSize, 8);                              // record size: 44 + 10000
	data.append(44, '\0');                                   // fixed fields
	data.append(sector);                                     // extensible data sector
	data.append("PK\x06\x07", 4);                            // ZIP64 end of central directory locator
	data.append(16, '\0');
	std::istringstream istr(data);
	ZipArchiveInfo64 info(istr, false);
	assertEqual (data, info.createHeader());

	// The same record without its last sector byte is truncated.
	std::istringstream truncated(data.substr(0, 4 + 8 + 44 + sector.size() - 1));
	try
	{
		ZipArchiveInfo64 truncatedInfo(truncated, false);
		fail("truncated ZIP64 extensible data must be rejected");
	}
	catch (Poco::DataFormatException&)
	{
	}
}


void ZipTest::testUnknownMethodAndHostSystem()
{
	// A compression method or host system beyond the enumerators of ZipCommon is
	// read as it is, and the entry is rejected as unsupported.
	std::string data;
	data.append("PK\x03\x04", 4);                          // local file header
	data.append("\x14\x00", 2);                            // version needed 2.0, host FAT
	data.append(2, '\0');                                  // general purpose flags
	data.append("\x6f\x6d", 2);                            // compression method 0x6d6f
	data.append(4, '\0');                                  // time and date
	data.append(4, '\0');                                  // crc32
	data.append(4, '\0');                                  // compressed size
	data.append(4, '\0');                                  // uncompressed size
	data.append("\x01\x00", 2);                            // file name length
	data.append(2, '\0');                                  // extra field length
	data.append("a", 1);                                   // file name
	data.append("PK\x01\x02", 4);                          // central directory header
	data.append("\x14\x7f", 2);                            // version made by 2.0, host system 0x7f
	data.append("\x14\x00", 2);                            // version needed 2.0
	data.append(2, '\0');                                  // general purpose flags
	data.append("\x6f\x6d", 2);                            // compression method 0x6d6f
	data.append(4, '\0');                                  // time and date
	data.append(4, '\0');                                  // crc32
	data.append(4, '\0');                                  // compressed size
	data.append(4, '\0');                                  // uncompressed size
	data.append("\x01\x00", 2);                            // file name length
	data.append(2, '\0');                                  // extra field length
	data.append(2, '\0');                                  // file comment length
	data.append(2, '\0');                                  // disk number start
	data.append(2, '\0');                                  // internal attributes
	data.append(4, '\0');                                  // external attributes
	data.append(4, '\0');                                  // local header offset
	data.append("a", 1);                                   // file name
	std::istringstream istr(data);
	ZipArchive arch(istr);

	ZipArchive::FileHeaders::const_iterator it = arch.findHeader("a");
	assertTrue (it != arch.headerEnd());
	const ZipCommon::CompressionMethod method = it->second.getCompressionMethod();
	assertEqual (0x6d6f, static_cast<int>(method));
	assertTrue (!it->second.hasSupportedCompressionMethod());

	ZipArchive::FileInfos::const_iterator info = arch.findFileInfo("a");
	assertTrue (info != arch.fileInfoEnd());
	const ZipCommon::CompressionMethod infoMethod = info->second.getCompressionMethod();
	const ZipCommon::HostSystem hostSystem = info->second.getHostSystem();
	assertEqual (0x6d6f, static_cast<int>(infoMethod));
	assertEqual (0x7f, static_cast<int>(hostSystem));

	istr.clear();
	try
	{
		ZipInputStream zipin(istr, it->second);
		fail("an unsupported compression method must be rejected");
	}
	catch (ZipException&)
	{
	}
}


void ZipTest::testUnsupportedVersionNeeded()
{
	const Poco::UInt16 unsupportedVersions[] =
	{
		0x1214, // host system 18, version 2.0
		0x0033, // version 5.1
		0x00FF  // version 25.5
	};
	for (const Poco::UInt16 versionNeeded: unsupportedVersions)
	{
		std::istringstream istr(localFile({.versionNeeded = versionNeeded}));
		try
		{
			ZipArchive arch(istr);
			fail("unsupported version needed to extract must be rejected");
		}
		catch (const ZipException&)
		{
		}
	}

	std::istringstream istr(localFile({.versionNeeded = VERSION_45}));
	ZipArchive arch(istr);
	assertEqual (1, std::distance(arch.headerBegin(), arch.headerEnd()));
}


void ZipTest::testDuplicateEndOfCentralDirectory()
{
	{
		std::string data = localFile({});
		const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
		data += centralDirectoryEntry({});
		data += endOfCentralDirectory(directoryOffset);
		data += endOfCentralDirectory(directoryOffset);
		std::istringstream istr(data);
		try
		{
			ZipArchive arch(istr);
			fail("a second end of central directory record for disk 0 must be rejected");
		}
		catch (const ZipException&)
		{
		}
	}

	{
		std::string data = localFile({});
		const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
		data += centralDirectoryEntry({});
		const Poco::UInt64 firstRecordOffset = data.size();
		data += zip64EndOfCentralDirectory(firstRecordOffset, directoryOffset);
		const Poco::UInt64 secondRecordOffset = data.size();
		data += zip64EndOfCentralDirectory(secondRecordOffset, directoryOffset);
		data += endOfCentralDirectory(directoryOffset);
		std::istringstream istr(data);
		try
		{
			ZipArchive arch(istr);
			fail("a second ZIP64 end of central directory record for disk 0 must be rejected");
		}
		catch (const ZipException&)
		{
		}
	}
}


void ZipTest::testIllegalHeader()
{
	// ZipUtil::sync() stops at a data descriptor signature, but no record starts with it.
	std::string garbage("XXXX");
	garbage.append(ZipDataInfo::HEADER, ZipCommon::HEADER_SIZE);

	{
		std::istringstream istr(garbage);
		try
		{
			ZipArchive arch(istr);
			fail("an archive without a known record must be rejected");
		}
		catch (const ZipException& exc)
		{
			assertMessageEqual ("Illegal header in zip file", exc.message());
		}
	}

	{
		std::istringstream istr(singleEntryArchive(ZipCommon::CM_STORE) + garbage);
		try
		{
			ZipArchive arch(istr);
			fail("garbage after the end of central directory record must be rejected");
		}
		catch (const ZipException& exc)
		{
			assertMessageEqual ("Garbage after directory header", exc.message());
		}
	}
}


void ZipTest::testReplaceUnsupportedMethod()
{
	Poco::TemporaryFile zipFile;
	Poco::TemporaryFile replacementFile;
	{
		Poco::FileOutputStream out(zipFile.path());
		out << singleEntryArchive(ZipCommon::CM_BZIP2);
	}
	{
		Poco::FileOutputStream out(replacementFile.path());
		out << "replacement";
	}

	ZipManipulator zm(zipFile.path(), false);
	zm.replaceFile(std::string(ENTRY_NAME), replacementFile.path());
	try
	{
		zm.commit();
		fail("an entry must not be written with an unsupported compression method");
	}
	catch (const ZipException&)
	{
	}
	assertTrue (!Poco::File(zipFile.path() + ".tmp").exists());
}


void ZipTest::testOutputStreamRejectsUnsupportedEntry()
{
	// The ZipStreamBuf constructor throws while the ZipOutputStream is
	// constructed; the partly constructed stream must be destroyed cleanly.
	{
		std::string data = localFile({.flags = ENCRYPTION_FLAG});
		const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
		data += centralDirectoryEntry({.flags = ENCRYPTION_FLAG});
		data += endOfCentralDirectory(directoryOffset);
		std::istringstream istr(data);
		const ZipArchive arch(istr);
		const auto itHeader = arch.findHeader(std::string(ENTRY_NAME));
		assertTrue (itHeader != arch.headerEnd());
		ZipLocalFileHeader hdr = itHeader->second;
		assertTrue (hdr.isEncrypted());
		std::ostringstream ostr;
		try
		{
			ZipOutputStream zipout(ostr, hdr, true);
			fail("an encrypted entry must be rejected");
		}
		catch (const Poco::NotImplementedException&)
		{
		}
	}

	{
		ZipLocalFileHeader hdr(Poco::Path(std::string(ENTRY_NAME)), Poco::DateTime(), ZipCommon::CM_BZIP2, ZipCommon::CL_NORMAL);
		std::ostringstream ostr;
		try
		{
			ZipOutputStream zipout(ostr, hdr, true);
			fail("an entry with an unsupported compression method must be rejected");
		}
		catch (const ZipException&)
		{
		}
	}
}


void ZipTest::testDecompressFailedEntryWithDataDescriptor()
{
	// Decompress cannot extract the entry and declines it; the central directory after
	// the entry data and its data descriptor must still be found.
	std::ostringstream ostr;
	Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writer.writeRaw(localFile({.flags = DATA_DESCRIPTOR_FLAG, .method = ZipCommon::CM_BZIP2}));
	writer.writeRaw(ZipDataInfo::HEADER, ZipCommon::HEADER_SIZE);
	writer << ENTRY_CRC << ENTRY_SIZE << ENTRY_SIZE;
	const auto directoryOffset = static_cast<Poco::UInt32>(ostr.str().size());
	writer.writeRaw(centralDirectoryEntry({.flags = DATA_DESCRIPTOR_FLAG, .method = ZipCommon::CM_BZIP2}));
	writer.writeRaw(endOfCentralDirectory(directoryOffset));
	std::istringstream istr(ostr.str());

	Poco::TemporaryFile outputDir;
	Decompress dec(istr, outputDir.path());
	dec.EError += Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	const ZipArchive arch = dec.decompressAllFiles();
	dec.EError -= Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
	assertEqual (1, _errCnt);
	assertTrue (arch.findFileInfo(std::string(ENTRY_NAME)) != arch.fileInfoEnd());
	const auto itHeader = arch.findHeader(std::string(ENTRY_NAME));
	assertTrue (itHeader != arch.headerEnd());
	assertEqual (ENTRY_CRC, itHeader->second.getCRC());
	assertTrue (dec.mapping().empty());
	std::vector<std::string> files;
	outputDir.list(files);
	assertTrue (files.empty());
}


void ZipTest::testSizeOrOffsetOutOfRange()
{
	const std::string outOfRangeField = zip64ExtraField({OUT_OF_RANGE});
	const std::string compressedSizeArchive = localFile({.versionNeeded = VERSION_45, .compressedSize = ZipCommon::ZIP64_MAGIC, .extraField = outOfRangeField});

	// A compressed size that moves the position after the entry back to the start of its local file header.
	const std::size_t headerSize = compressedSizeArchive.size() - ENTRY_DATA.size();
	const Poco::UInt64 wrappingSize = std::numeric_limits<Poco::UInt64>::max() - headerSize + 1;

	const auto directoryEntryArchive = [](const Entry& directoryEntry)
	{
		std::string data = localFile({});
		const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
		data += centralDirectoryEntry(directoryEntry);
		data += endOfCentralDirectory(directoryOffset);
		return data;
	};

	std::ostringstream descriptorArchive;
	Poco::BinaryWriter writer(descriptorArchive, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writer.writeRaw(localFile({.versionNeeded = VERSION_45, .flags = DATA_DESCRIPTOR_FLAG, .compressedSize = 0, .uncompressedSize = 0, .extraField = zip64ExtraField({0, 0})}));
	writer.writeRaw(ZipDataInfo::HEADER, ZipCommon::HEADER_SIZE);
	writer << ENTRY_CRC << static_cast<Poco::UInt64>(ENTRY_SIZE) << OUT_OF_RANGE;

	const std::string archives[] =
	{
		compressedSizeArchive,
		localFile({.versionNeeded = VERSION_45, .compressedSize = ZipCommon::ZIP64_MAGIC, .extraField = zip64ExtraField({wrappingSize})}),
		localFile({.versionNeeded = VERSION_45, .uncompressedSize = ZipCommon::ZIP64_MAGIC, .extraField = outOfRangeField}),
		directoryEntryArchive({.compressedSize = ZipCommon::ZIP64_MAGIC, .extraField = outOfRangeField}),
		directoryEntryArchive({.uncompressedSize = ZipCommon::ZIP64_MAGIC, .extraField = outOfRangeField}),
		directoryEntryArchive({.localHeaderOffset = ZipCommon::ZIP64_MAGIC, .extraField = outOfRangeField}),
		descriptorArchive.str()
	};
	for (const std::string& archive: archives)
	{
		std::istringstream istr(archive);
		try
		{
			ZipArchive arch(istr);
			fail("a size or an offset out of range must be rejected");
		}
		catch (const ZipException&)
		{
		}
	}

	std::string data = localFile({.versionNeeded = VERSION_45, .compressedSize = ZipCommon::ZIP64_MAGIC, .uncompressedSize = ZipCommon::ZIP64_MAGIC, .extraField = zip64ExtraField({ENTRY_SIZE, ENTRY_SIZE})});
	const auto zip64DirectoryOffset = static_cast<Poco::UInt32>(data.size());
	data += centralDirectoryEntry({.compressedSize = ZipCommon::ZIP64_MAGIC, .uncompressedSize = ZipCommon::ZIP64_MAGIC, .localHeaderOffset = ZipCommon::ZIP64_MAGIC, .extraField = zip64ExtraField({ENTRY_SIZE, ENTRY_SIZE, 0})});
	data += endOfCentralDirectory(zip64DirectoryOffset);
	std::istringstream istr(data);
	ZipArchive arch(istr);
	const auto itHeader = arch.findHeader(std::string(ENTRY_NAME));
	assertTrue (itHeader != arch.headerEnd());
	assertEqual (ENTRY_SIZE, itHeader->second.getCompressedSize());
	assertEqual (ENTRY_SIZE, itHeader->second.getUncompressedSize());
	const auto itInfo = arch.findFileInfo(std::string(ENTRY_NAME));
	assertTrue (itInfo != arch.fileInfoEnd());
	assertEqual (ENTRY_SIZE, itInfo->second.getCompressedSize());
	assertEqual (ENTRY_SIZE, itInfo->second.getUncompressedSize());
	assertEqual (0, itInfo->second.getOffset());
}


void ZipTest::testKeepEntryBeyondEndOfArchive()
{
	Poco::TemporaryFile zipFile;
	{
		Poco::FileOutputStream out(zipFile.path());
		out << localFile({.compressedSize = ENTRY_SIZE + 1});
	}

	ZipManipulator zm(zipFile.path(), false);
	try
	{
		zm.commit();
		fail("an entry whose data ends after the end of the archive must not be copied");
	}
	catch (const Poco::IOException&)
	{
	}
	assertTrue (!Poco::File(zipFile.path() + ".tmp").exists());
}


void ZipTest::testKeepEntryWithUnreadDataDescriptor()
{
	std::ostringstream ostr;
	Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writer.writeRaw(localFile({.flags = DATA_DESCRIPTOR_FLAG}));
	writer.writeRaw(ZipDataInfo::HEADER, ZipCommon::HEADER_SIZE);
	writer << ENTRY_CRC << ENTRY_SIZE << ENTRY_SIZE;
	writer.writeRaw(localFile({.name = "b.txt"}));
	writer.writeRaw(localFile({.flags = DATA_DESCRIPTOR_FLAG, .name = "d/", .data = {}}));
	writer.writeRaw(ZipDataInfo::HEADER, ZipCommon::HEADER_SIZE);
	writer.writeRaw(std::string(12, '\0'));                // CRC and sizes
	std::istringstream istr(ostr.str());
	CopyHeadersCallback callback;
	const ZipArchive arch(istr, callback);
	assertEqual (std::size_t{3}, callback.headers().size());
	istr.clear();

	std::ostringstream copy;
	Compress c(copy, true);
	try
	{
		Keep(callback.headers()[0]).execute(c, istr);
		fail("an entry must not be copied when its size is not known");
	}
	catch (const ZipException& exc)
	{
		assertMessageEqual ("Data descriptor not read yet: a.txt", exc.message());
	}
	assertTrue (copy.str().empty());

	// The sizes of these entries are known without a data descriptor.
	Keep(callback.headers()[1]).execute(c, istr);
	Keep(callback.headers()[2]).execute(c, istr);
	const ZipArchive copied = c.close();
	const auto it = copied.findHeader("b.txt");
	assertTrue (it != copied.headerEnd());
	assertEqual (static_cast<Poco::UInt64>(ENTRY_SIZE), it->second.getCompressedSize());
	assertTrue (copied.findHeader("d/") != copied.headerEnd());
}


void ZipTest::testKeepEntryWithoutRoomForZip64Field()
{
	// The copy replaces the empty ZIP64 extra field with one that holds both sizes, which makes the extra field
	// one byte longer than its maximum length.
	const std::size_t otherSize = std::numeric_limits<Poco::UInt16>::max() + 1 - zip64ExtraField({ENTRY_SIZE, ENTRY_SIZE}).size() - ZipCommon::EXTRA_FIELD_HEADER_SIZE;
	Poco::TemporaryFile zipFile;
	{
		Poco::FileOutputStream out(zipFile.path());
		out << localFile({.extraField = zip64ExtraField({}) + otherExtraField(std::string(otherSize, '\0'))});
	}

	ZipManipulator zm(zipFile.path(), false);
	try
	{
		zm.commit();
		fail("an entry must not be copied when its extra field has no room for the ZIP64 extra field");
	}
	catch (const ZipException& exc)
	{
		assertMessageEqual ("Extra field too long to add the ZIP64 extra field: a.txt", exc.message());
	}
	assertTrue (!Poco::File(zipFile.path() + ".tmp").exists());
}


void ZipTest::testKeepEntryKeepsOtherExtraFields()
{
	const std::string zip64Field = zip64ExtraField({ENTRY_SIZE, ENTRY_SIZE});
	const std::string otherField = otherExtraField(std::string_view("\xab\xcd", 2));
	// The last field declares more data than the extra field holds.
	const std::string truncatedField = otherExtraField(std::string(16, '\0')).substr(0, ZipCommon::EXTRA_FIELD_HEADER_SIZE + 2);
	const std::string partialHeader("\x66", 1); // fewer bytes than an extra field header
	// Fills the extra field of the copy to its maximum length.
	const std::string fillingField = otherExtraField(std::string(std::numeric_limits<Poco::UInt16>::max() - zip64Field.size() - ZipCommon::EXTRA_FIELD_HEADER_SIZE, '\0'));
	struct Case
	{
		std::string extraField;       // in the local file header of the source archive
		std::string copiedExtraField; // in the local file header of the copy
	};
	// The first ZIP64 extra field is replaced in place and a later one is removed; the other fields and the bytes
	// after the last complete field are kept.
	const Case cases[] =
	{
		{zip64ExtraField({}) + otherField + zip64ExtraField({}) + truncatedField, zip64Field + otherField + truncatedField},
		{zip64ExtraField({}) + partialHeader, zip64Field + partialHeader},
		{zip64ExtraField({}) + fillingField, zip64Field + fillingField}
	};
	for (const Case& c: cases)
	{
		Poco::TemporaryFile zipFile;
		{
			std::string data = localFile({.extraField = c.extraField});
			const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
			data += centralDirectoryEntry({});
			data += endOfCentralDirectory(directoryOffset);
			Poco::FileOutputStream out(zipFile.path());
			out << data;
		}
		{
			ZipManipulator zm(zipFile.path(), false);
			zm.commit();
		}
		Poco::FileInputStream in(zipFile.path());
		const ZipArchive archive(in);
		const auto it = archive.findHeader(std::string(ENTRY_NAME));
		assertTrue (it != archive.headerEnd());
		const ZipLocalFileHeader& header = it->second;
		assertEqual (c.copiedExtraField, header.getExtraField());
		assertEqual (ENTRY_SIZE, header.getCompressedSize());
		assertEqual (ENTRY_SIZE, header.getUncompressedSize());
		// The entry starts the archive; its header holds the sizes in the ZIP64 extra field only.
		assertTrue (fileContent(zipFile.path()).starts_with(localFile({.versionNeeded = VERSION_45, .compressedSize = ZipCommon::ZIP64_MAGIC, .uncompressedSize = ZipCommon::ZIP64_MAGIC, .extraField = c.copiedExtraField})));
		ZipInputStream zipIn(in, header);
		std::string data;
		Poco::StreamCopier::copyToString(zipIn, data);
		assertEqual (std::string(ENTRY_DATA), data);
	}
}


void ZipTest::testSetZip64DataAddsZip64ExtraField()
{
	const std::string otherField = otherExtraField(std::string_view("\xab\xcd", 2));
	const std::string partialHeader("\x66", 1); // fewer bytes than an extra field header
	std::istringstream istr(localFile({.extraField = otherField + partialHeader}));
	SkipCallback callback;
	ZipLocalFileHeader header(istr, false, callback);
	header.setZip64Data();
	const std::string extraField = otherField + zip64ExtraField({ENTRY_SIZE, ENTRY_SIZE}) + partialHeader;
	assertEqual (localFile({.versionNeeded = VERSION_45, .data = {}, .compressedSize = ZipCommon::ZIP64_MAGIC, .uncompressedSize = ZipCommon::ZIP64_MAGIC, .extraField = extraField}), header.createHeader());
}


void ZipTest::testSetZip64DataWithoutRoomLeavesHeaderUnchanged()
{
	const std::string otherField = otherExtraField(std::string(std::numeric_limits<Poco::UInt16>::max() - ZipCommon::EXTRA_FIELD_HEADER_SIZE, '\0'));
	std::istringstream istr(localFile({.extraField = otherField}));
	SkipCallback callback;
	ZipLocalFileHeader header(istr, false, callback);
	const std::string rawHeader = header.createHeader();
	const std::string extraField = header.getExtraField();
	try
	{
		header.setZip64Data();
		fail("the ZIP64 extra field must not be added to an extra field of the maximum length");
	}
	catch (const ZipException&)
	{
	}
	assertEqual (rawHeader, header.createHeader());
	assertEqual (extraField, header.getExtraField());
}


void ZipTest::testKeepEntryKeepsCentralExtraFields()
{
	// Info-ZIP extended timestamp (0x5455) has different payloads in local and central headers.
	const std::string localField = otherExtraField(std::string_view("\x11\x22\x33\x44", 4));
	const std::string centralField = otherExtraField(std::string_view("\xab\xcd", 2));
	const std::string truncatedField = otherExtraField(std::string(16, '\0')).substr(0, ZipCommon::EXTRA_FIELD_HEADER_SIZE + 2);
	const std::string partialHeader("\x66", 1); // fewer bytes than an extra field header
	struct Case
	{
		std::string centralExtraField;       // in the central directory record of the source archive
		std::string copiedCentralExtraField; // in the central directory record of the copy
	};
	// ZIP64 extra fields of the source central directory record are dropped when ZIP64 is not
	// needed; the other fields and the bytes after the last complete field are kept.
	const Case cases[] =
	{
		{centralField, centralField},
		{zip64ExtraField({ENTRY_SIZE}) + centralField + zip64ExtraField({}) + truncatedField, centralField + truncatedField},
		{zip64ExtraField({}) + partialHeader, partialHeader}
	};
	for (const Case& c: cases)
	{
		Poco::TemporaryFile zipFile;
		{
			std::string data = localFile({.extraField = localField});
			const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
			const std::string cdEntry = centralDirectoryEntry({.extraField = c.centralExtraField});
			data += cdEntry;
			data += endOfCentralDirectory(directoryOffset, {}, ENTRY_COUNT, static_cast<Poco::UInt32>(cdEntry.size()));
			Poco::FileOutputStream out(zipFile.path());
			out << data;
		}
		{
			ZipManipulator zm(zipFile.path(), false);
			zm.commit();
		}
		Poco::FileInputStream in(zipFile.path());
		const ZipArchive archive(in);
		const auto itHeader = archive.findHeader(std::string(ENTRY_NAME));
		assertTrue (itHeader != archive.headerEnd());
		assertEqual (localField, itHeader->second.getExtraField());
		const auto itInfo = archive.findFileInfo(std::string(ENTRY_NAME));
		assertTrue (itInfo != archive.fileInfoEnd());
		assertEqual (c.copiedCentralExtraField, itInfo->second.getExtraField());
	}
}


void ZipTest::testFileInfoSetZip64DataKeepsOtherExtraFields()
{
	constexpr Poco::UInt64 OFFSET_ABOVE_4GIB = static_cast<Poco::UInt64>(1) << 32;
	const std::string zip64Field = zip64ExtraField({OFFSET_ABOVE_4GIB});
	const std::string otherField = otherExtraField(std::string_view("\xab\xcd", 2));
	const std::string truncatedField = otherExtraField(std::string(16, '\0')).substr(0, ZipCommon::EXTRA_FIELD_HEADER_SIZE + 2);
	const std::string partialHeader("\x66", 1); // fewer bytes than an extra field header
	const std::string fillingField = otherExtraField(std::string(std::numeric_limits<Poco::UInt16>::max() - zip64Field.size() - ZipCommon::EXTRA_FIELD_HEADER_SIZE, '\0'));

	struct Case
	{
		std::string sourceExtraField;
		std::string expectedExtraField;
	};
	const Case cases[] =
	{
		{otherField + partialHeader, otherField + zip64Field + partialHeader},
		{zip64ExtraField({}) + otherField + zip64ExtraField({}) + truncatedField, zip64Field + otherField + truncatedField},
		{zip64ExtraField({}) + fillingField, zip64Field + fillingField}
	};
	for (const Case& c: cases)
	{
		std::istringstream istr(centralDirectoryEntry({.extraField = c.sourceExtraField}));
		ZipFileInfo info(istr, false);
		info.setOffset(OFFSET_ABOVE_4GIB);
		info.setZip64Data();
		assertEqual (c.expectedExtraField, info.getExtraField());
		assertEqual (centralDirectoryEntry({.versionMadeBy = VERSION_45, .versionNeeded = VERSION_45, .localHeaderOffset = ZipCommon::ZIP64_MAGIC, .extraField = c.expectedExtraField}), info.createHeader());
	}

	// Without room for the ZIP64 extra field, setZip64Data() throws and leaves the record unchanged.
	const std::string fullField = otherExtraField(std::string(std::numeric_limits<Poco::UInt16>::max() - ZipCommon::EXTRA_FIELD_HEADER_SIZE, '\0'));
	std::istringstream istr(centralDirectoryEntry({.extraField = fullField}));
	ZipFileInfo info(istr, false);
	info.setOffset(OFFSET_ABOVE_4GIB);
	const std::string rawHeader = info.createHeader();
	const std::string extraField = info.getExtraField();
	try
	{
		info.setZip64Data();
		fail("the ZIP64 extra field must not be added to an extra field of the maximum length");
	}
	catch (const ZipException& exc)
	{
		assertMessageEqual ("Extra field too long to add the ZIP64 extra field: a.txt", exc.message());
	}
	assertEqual (rawHeader, info.createHeader());
	assertEqual (extraField, info.getExtraField());
}


void ZipTest::testReplaceNestedFileBeforeDirectoryKeepsDirectoryMetadata()
{
	// The file precedes its parent directory entries in the archive; replacing it must not
	// synthesize parent directories ahead of the original ones.
	const std::string dirLocalExtra = otherExtraField(std::string_view("\x11\x22\x33\x44", 4));
	const std::string dirCentralExtra = otherExtraField(std::string_view("\xab\xcd", 2));
	const std::string parentLocalExtra = otherExtraField(std::string_view("\x55\x66\x77\x88", 4));
	const std::string parentCentralExtra = otherExtraField(std::string_view("\xef\x01", 2));
	constexpr Poco::UInt32 DIR_ATTRIBUTES = (static_cast<Poco::UInt32>(ZipFileInfo::UNIX_DIRECTORY_TYPE | 0750) << 16) | 0x10u;
	constexpr Poco::UInt32 PARENT_ATTRIBUTES = (static_cast<Poco::UInt32>(ZipFileInfo::UNIX_DIRECTORY_TYPE | 0755) << 16) | 0x10u;

	const Entry fileEntry{.name = "a/b/m.txt"};
	const Entry dirLocal{.name = "a/b/", .data = {}, .crc = 0, .compressedSize = 0, .uncompressedSize = 0, .extraField = dirLocalExtra};
	const Entry parentLocal{.name = "a/", .data = {}, .crc = 0, .compressedSize = 0, .uncompressedSize = 0, .extraField = parentLocalExtra};

	std::string data;
	const auto fileOffset = static_cast<Poco::UInt32>(data.size());
	data += localFile(fileEntry);
	const auto dirOffset = static_cast<Poco::UInt32>(data.size());
	data += localFile(dirLocal);
	const auto parentOffset = static_cast<Poco::UInt32>(data.size());
	data += localFile(parentLocal);

	const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
	std::string centralDir;
	centralDir += centralDirectoryEntry({.name = "a/b/m.txt", .localHeaderOffset = fileOffset});
	centralDir += centralDirectoryEntry({.versionMadeBy = VERSION_20_UNIX, .name = "a/b/", .crc = 0, .compressedSize = 0, .uncompressedSize = 0, .externalAttributes = DIR_ATTRIBUTES, .localHeaderOffset = dirOffset, .extraField = dirCentralExtra});
	centralDir += centralDirectoryEntry({.versionMadeBy = VERSION_20_UNIX, .name = "a/", .crc = 0, .compressedSize = 0, .uncompressedSize = 0, .externalAttributes = PARENT_ATTRIBUTES, .localHeaderOffset = parentOffset, .extraField = parentCentralExtra});
	data += centralDir;
	data += endOfCentralDirectory(directoryOffset, {}, 3, static_cast<Poco::UInt32>(centralDir.size()));

	Poco::TemporaryFile zipFile;
	Poco::TemporaryFile replacementFile;
	{
		Poco::FileOutputStream out(zipFile.path());
		out << data;
	}
	{
		Poco::FileOutputStream out(replacementFile.path());
		out << "replaced content";
	}

	{
		ZipManipulator zm(zipFile.path(), false);
		zm.replaceFile("a/b/m.txt", replacementFile.path());
		zm.commit();
	}

	const EntryOrder order = entryOrder(zipFile.path());
	const std::vector<std::string> expectedOrder = {"a/b/m.txt", "a/b/", "a/"};
	assertTrue (expectedOrder == order.local);
	assertTrue (expectedOrder == order.central);

	Poco::FileInputStream in(zipFile.path());
	ZipArchive archive(in);
	archive.checkConsistency();
	const auto itFile = archive.findHeader("a/b/m.txt");
	assertTrue (itFile != archive.headerEnd());
	in.clear();
	ZipInputStream zipIn(in, itFile->second);
	std::string content;
	Poco::StreamCopier::copyToString(zipIn, content);
	assertEqual (std::string("replaced content"), content);

	const auto itDirHeader = archive.findHeader("a/b/");
	assertTrue (itDirHeader != archive.headerEnd());
	assertEqual (dirLocalExtra, itDirHeader->second.getExtraField());
	const auto itDirInfo = archive.findFileInfo("a/b/");
	assertTrue (itDirInfo != archive.fileInfoEnd());
	assertEqual (dirCentralExtra, itDirInfo->second.getExtraField());
	assertEqual (static_cast<Poco::UInt16>(ZipFileInfo::UNIX_DIRECTORY_TYPE | 0750), itDirInfo->second.getUnixMode());

	const auto itParentHeader = archive.findHeader("a/");
	assertTrue (itParentHeader != archive.headerEnd());
	assertEqual (parentLocalExtra, itParentHeader->second.getExtraField());
	const auto itParentInfo = archive.findFileInfo("a/");
	assertTrue (itParentInfo != archive.fileInfoEnd());
	assertEqual (parentCentralExtra, itParentInfo->second.getExtraField());
	assertEqual (static_cast<Poco::UInt16>(ZipFileInfo::UNIX_DIRECTORY_TYPE | 0755), itParentInfo->second.getUnixMode());
}


void ZipTest::testManipulatorDifferingLocalAndCentralOrder()
{
	// Local headers list z.txt before a.txt, while the central directory lists a.txt before z.txt.
	// commit() preserves the local-header order and writes the central directory in the same order.
	const std::string localExtraZ = otherExtraField(std::string_view("\x10\x20", 2));
	const std::string centralExtraZ = otherExtraField(std::string_view("\x30\x40", 2));
	const std::string localExtraA = otherExtraField(std::string_view("\x50\x60", 2));
	const std::string centralExtraA = otherExtraField(std::string_view("\x70\x80", 2));
	constexpr Poco::UInt32 MODE_Z = static_cast<Poco::UInt32>(ZipFileInfo::UNIX_REGULAR_FILE_TYPE | 0755) << 16;
	constexpr Poco::UInt32 MODE_A = static_cast<Poco::UInt32>(ZipFileInfo::UNIX_REGULAR_FILE_TYPE | 0640) << 16;

	std::string data;
	const auto offsetZ = static_cast<Poco::UInt32>(data.size());
	data += localFile({.name = "z.txt", .extraField = localExtraZ});
	const auto offsetA = static_cast<Poco::UInt32>(data.size());
	data += localFile({.name = "a.txt", .extraField = localExtraA});

	const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
	std::string centralDir;
	centralDir += centralDirectoryEntry({.versionMadeBy = VERSION_20_UNIX, .name = "a.txt", .externalAttributes = MODE_A, .localHeaderOffset = offsetA, .extraField = centralExtraA});
	centralDir += centralDirectoryEntry({.versionMadeBy = VERSION_20_UNIX, .name = "z.txt", .externalAttributes = MODE_Z, .localHeaderOffset = offsetZ, .extraField = centralExtraZ});
	data += centralDir;
	data += endOfCentralDirectory(directoryOffset, {}, 2, static_cast<Poco::UInt32>(centralDir.size()));

	Poco::TemporaryFile zipFile;
	{
		Poco::FileOutputStream out(zipFile.path());
		out << data;
	}

	const EntryOrder sourceOrder = entryOrder(zipFile.path());
	const std::vector<std::string> expectedSourceLocal = {"z.txt", "a.txt"};
	const std::vector<std::string> expectedSourceCentral = {"a.txt", "z.txt"};
	assertTrue (expectedSourceLocal == sourceOrder.local);
	assertTrue (expectedSourceCentral == sourceOrder.central);

	{
		ZipManipulator zm(zipFile.path(), false);
		zm.commit();
	}

	const EntryOrder resultOrder = entryOrder(zipFile.path());
	const std::vector<std::string> expectedOrder = {"z.txt", "a.txt"};
	assertTrue (expectedOrder == resultOrder.local);
	assertTrue (expectedOrder == resultOrder.central);

	Poco::FileInputStream in(zipFile.path());
	ZipArchive archive(in);
	archive.checkConsistency();

	const auto itHeaderZ = archive.findHeader("z.txt");
	assertTrue (itHeaderZ != archive.headerEnd());
	assertEqual (localExtraZ, itHeaderZ->second.getExtraField());
	const auto itInfoZ = archive.findFileInfo("z.txt");
	assertTrue (itInfoZ != archive.fileInfoEnd());
	assertEqual (centralExtraZ, itInfoZ->second.getExtraField());
	assertEqual (static_cast<Poco::UInt16>(ZipFileInfo::UNIX_REGULAR_FILE_TYPE | 0755), itInfoZ->second.getUnixMode());

	const auto itHeaderA = archive.findHeader("a.txt");
	assertTrue (itHeaderA != archive.headerEnd());
	assertEqual (localExtraA, itHeaderA->second.getExtraField());
	const auto itInfoA = archive.findFileInfo("a.txt");
	assertTrue (itInfoA != archive.fileInfoEnd());
	assertEqual (centralExtraA, itInfoA->second.getExtraField());
	assertEqual (static_cast<Poco::UInt16>(ZipFileInfo::UNIX_REGULAR_FILE_TYPE | 0640), itInfoA->second.getUnixMode());
}


void ZipTest::testCommitKeepsTemporaryFileItDidNotOpen()
{
	// A temporary file that commit() did not open may be the only copy of an archive whose earlier commit failed.
	Poco::TemporaryFile dir; // for the archive and its temporary file
	dir.createDirectories();
	const std::string zipFile(Poco::Path(Poco::Path::forDirectory(dir.path()), "test.zip").toString());
	const std::string tmpFile(zipFile + ".tmp");
	{
		Poco::FileOutputStream out(zipFile);
		out << localFile({});
	}
	{
		Poco::FileOutputStream out(tmpFile);
		out << ENTRY_DATA;
	}

	ZipManipulator zm(zipFile, false);
	Poco::File(zipFile).remove();
	try
	{
		zm.commit();
		fail("commit() must fail when the archive does not exist");
	}
	catch (const Poco::FileNotFoundException& exc)
	{
		assertMessageEqual (zipFile, exc.message());
	}
	assertEqual (std::string(ENTRY_DATA), fileContent(tmpFile));
}


void ZipTest::testDataDescriptorEntryAbove4GiB()
{
	// The archive starts at 4 GiB: the entry needs ZIP64 for its offset, but its local file header has
	// no ZIP64 extra field, so its data descriptor has 4-byte sizes.
	constexpr Poco::UInt64 OFFSET_ABOVE_4GIB = static_cast<Poco::UInt64>(1) << 32;
	const Entry entries[] =
	{
		{.flags = DATA_DESCRIPTOR_FLAG},
		{.flags = DATA_DESCRIPTOR_FLAG, .method = ZipCommon::CM_DEFLATE, .data = DEFLATED_DATA, .compressedSize = static_cast<Poco::UInt32>(DEFLATED_DATA.size())}
	};
	for (const Entry& entry: entries)
	{
		std::ostringstream ostr;
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		writer.writeRaw(localFile(entry));
		writer.writeRaw(ZipDataInfo::HEADER, ZipCommon::HEADER_SIZE);
		writer << ENTRY_CRC << entry.compressedSize << entry.uncompressedSize;
		const auto directoryOffset = static_cast<Poco::UInt32>(ostr.str().size());
		Entry directoryEntry = entry;
		directoryEntry.localHeaderOffset = ZipCommon::ZIP64_MAGIC;
		directoryEntry.extraField = zip64ExtraField({OFFSET_ABOVE_4GIB});
		writer.writeRaw(centralDirectoryEntry(directoryEntry));
		writer.writeRaw(endOfCentralDirectory(directoryOffset));
		OffsetStreamBuf buf(ostr.str(), static_cast<std::streamoff>(OFFSET_ABOVE_4GIB));
		std::istream istr(&buf);

		ZipArchive arch(istr);
		const auto it = arch.findHeader(std::string(ENTRY_NAME));
		assertTrue (it != arch.headerEnd());
		istr.clear();
		ZipInputStream zipin(istr, it->second, true);
		std::string data;
		Poco::StreamCopier::copyToString(zipin, data);
		assertEqual (std::string(ENTRY_DATA), data);
		assertTrue (zipin.crcValid());
	}
}


void ZipTest::testEmptyFileName()
{
	const Entry entry{.name = "", .uncompressedSize = 0};
	std::string data = localFile(entry);
	const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
	data += centralDirectoryEntry(entry);
	data += endOfCentralDirectory(directoryOffset);
	std::istringstream istr(data);

	ZipArchive arch(istr);
	const auto itHeader = arch.findHeader("");
	assertTrue (itHeader != arch.headerEnd());
	assertTrue (!itHeader->second.isDirectory());
	assertTrue (itHeader->second.isFile());
	const auto itInfo = arch.findFileInfo("");
	assertTrue (itInfo != arch.fileInfoEnd());
	assertTrue (!itInfo->second.isDirectory());
	assertTrue (itInfo->second.isFile());
}


void ZipTest::testDuplicateFileNames()
{
	const std::string names[] = { "a.txt", "a.txt.duplicate-2", "a.txt", "a.txt", "a.txt" };
	std::string data;
	for (const std::string& name: names)
	{
		data += localFile({.name = name});
	}
	std::istringstream istr(data);

	ZipArchive arch(istr);
	std::vector<std::string> headerNames;
	for (auto it = arch.headerBegin(); it != arch.headerEnd(); ++it)
	{
		headerNames.push_back(it->first);
	}
	const std::vector<std::string> expected = { "a.txt", "a.txt.duplicate-1", "a.txt.duplicate-2", "a.txt.duplicate-3", "a.txt.duplicate-4" };
	assertTrue (headerNames == expected);
}


void ZipTest::verifyTruncatedArchive(const std::vector<std::string>& records, std::string_view fileComment, std::string_view archiveComment)
{
	std::string data;
	std::set<std::size_t> acceptedLengths;
	for (const std::string& record: records)
	{
		// The parser takes a record signature that ends early for the end of the archive.
		for (std::size_t i = 0; i < ZipCommon::HEADER_SIZE; ++i)
		{
			acceptedLengths.insert(data.size() + i);
		}
		data += record;
	}
	// An archive comment that runs past the end of the data is cut.
	const std::size_t commentStart = data.size() - archiveComment.size();
	for (std::size_t length = commentStart; length <= data.size(); ++length)
	{
		acceptedLengths.insert(length);
	}

	for (std::size_t length = 0; length <= data.size(); ++length)
	{
		std::istringstream istr(data.substr(0, length));
		bool accepted = true;
		try
		{
			ZipArchive arch(istr);
			for (auto it = arch.headerBegin(); it != arch.headerEnd(); ++it)
			{
				assertTrue (it->second.getFileName() == ENTRY_NAME);
			}
			for (auto it = arch.fileInfoBegin(); it != arch.fileInfoEnd(); ++it)
			{
				assertTrue (it->second.getFileName() == ENTRY_NAME);
				assertTrue (it->second.getFileComment() == fileComment);
			}
			assertTrue (arch.getZipComment() == (length >= commentStart ? archiveComment.substr(0, length - commentStart) : std::string_view()));
		}
		catch (const Poco::IOException&)
		{
			accepted = false;
		}
		if (accepted != acceptedLengths.contains(length))
		{
			fail("archive of " + std::to_string(data.size()) + " bytes cut after " + std::to_string(length) + " bytes: " + (accepted ? "accepted" : "rejected"));
		}
	}
}


void ZipTest::testTruncatedArchive()
{
	constexpr std::string_view FILE_COMMENT = "file comment";
	constexpr std::string_view ARCHIVE_COMMENT = "archive comment";
	const std::string extraField("UT\0\0", 4); // an extended timestamp field without data
	const std::string entry = localFile({.extraField = extraField});
	verifyTruncatedArchive(
		{
			entry,
			centralDirectoryEntry({.extraField = extraField, .comment = FILE_COMMENT}),
			endOfCentralDirectory(static_cast<Poco::UInt32>(entry.size()), ARCHIVE_COMMENT)
		},
		FILE_COMMENT,
		ARCHIVE_COMMENT);

	const std::string plainEntry = localFile({});
	const std::string plainDirectory = centralDirectoryEntry({});
	const auto plainDirectoryOffset = static_cast<Poco::UInt32>(plainEntry.size());
	verifyTruncatedArchive(
		{
			plainEntry,
			plainDirectory,
			// The parser reads a ZIP64 end of central directory record together with its locator.
			zip64EndOfCentralDirectory(plainEntry.size() + plainDirectory.size(), plainDirectoryOffset),
			endOfCentralDirectory(plainDirectoryOffset)
		});

	std::ostringstream descriptorEntry;
	Poco::BinaryWriter writer(descriptorEntry, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writer.writeRaw(localFile({.flags = DATA_DESCRIPTOR_FLAG}));
	writer.writeRaw(ZipDataInfo::HEADER, ZipCommon::HEADER_SIZE);
	writer << ENTRY_CRC << ENTRY_SIZE << ENTRY_SIZE;
	verifyTruncatedArchive(
		{
			descriptorEntry.str(),
			centralDirectoryEntry({.flags = DATA_DESCRIPTOR_FLAG}),
			endOfCentralDirectory(static_cast<Poco::UInt32>(descriptorEntry.str().size()))
		});
}


void ZipTest::testTruncatedDataDescriptor()
{
	// The callback leaves the data descriptor to ZipLocalFileHeader.
	SkipDataCallback callback;

	std::ostringstream entry;
	Poco::BinaryWriter writer(entry, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writer.writeRaw(localFile({.flags = DATA_DESCRIPTOR_FLAG}));
	const std::size_t descriptorOffset = entry.str().size();
	writer.writeRaw(ZipDataInfo::HEADER, ZipCommon::HEADER_SIZE);
	writer << ENTRY_CRC << ENTRY_SIZE << ENTRY_SIZE;

	std::ostringstream zip64Entry;
	Poco::BinaryWriter zip64Writer(zip64Entry, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	zip64Writer.writeRaw(localFile({.versionNeeded = VERSION_45, .flags = DATA_DESCRIPTOR_FLAG, .compressedSize = 0, .uncompressedSize = 0, .extraField = zip64ExtraField({0, 0})}));
	const std::size_t zip64DescriptorOffset = zip64Entry.str().size();
	zip64Writer.writeRaw(ZipDataInfo::HEADER, ZipCommon::HEADER_SIZE);
	zip64Writer << ENTRY_CRC << static_cast<Poco::UInt64>(ENTRY_SIZE) << static_cast<Poco::UInt64>(ENTRY_SIZE);

	const std::pair<std::string, std::size_t> entries[] =
	{
		{entry.str(), descriptorOffset},
		{zip64Entry.str(), zip64DescriptorOffset}
	};
	for (const auto& [data, offset]: entries)
	{
		for (std::size_t length = offset; length < data.size(); ++length)
		{
			std::istringstream istr(data.substr(0, length));
			try
			{
				ZipLocalFileHeader header(istr, false, callback);
				fail("a truncated data descriptor must be rejected");
			}
			catch (const Poco::IOException&)
			{
			}
		}

		std::istringstream istr(data);
		ZipLocalFileHeader header(istr, false, callback);
		assertEqual (ENTRY_CRC, header.getCRC());
		assertEqual (ENTRY_SIZE, header.getCompressedSize());
		assertEqual (ENTRY_SIZE, header.getUncompressedSize());
	}
}


void ZipTest::testDataDescriptorCompressedSizeOutOfRange()
{
	SkipDataCallback callback;

	std::ostringstream ostr;
	Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
	writer.writeRaw(localFile({.versionNeeded = VERSION_45, .flags = DATA_DESCRIPTOR_FLAG, .compressedSize = 0, .uncompressedSize = 0, .extraField = zip64ExtraField({0, 0})}));
	writer.writeRaw(ZipDataInfo::HEADER, ZipCommon::HEADER_SIZE);
	writer << ENTRY_CRC << OUT_OF_RANGE << static_cast<Poco::UInt64>(ENTRY_SIZE);
	std::istringstream istr(ostr.str());
	try
	{
		// Read through ZipArchive, the entry is rejected earlier, when SkipCallback fails to seek past its data.
		ZipLocalFileHeader header(istr, false, callback);
		fail("a compressed size out of range in a data descriptor must be rejected");
	}
	catch (const ZipException&)
	{
	}
}


void ZipTest::testSyncAtEndOfArchive()
{
	// ZipUtil::sync() finds the first two bytes of a signature and the archive ends after one more.
	std::istringstream istr("XXXXPK\x03");
	ZipArchive arch(istr);
	assertTrue (arch.headerBegin() == arch.headerEnd());
}


void ZipTest::testNulCharacterInName()
{
	// File system calls end a name at a NUL character.
	constexpr std::string_view FILE_NAME("a\0b.txt", 7);
	constexpr std::string_view PATH_NAME("d\0/b.txt", 8);
	std::string data = localFile({.name = FILE_NAME});
	const auto secondOffset = static_cast<Poco::UInt32>(data.size());
	data += localFile({.name = PATH_NAME});
	const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
	data += centralDirectoryEntry({.name = FILE_NAME});
	data += centralDirectoryEntry({.name = PATH_NAME, .localHeaderOffset = secondOffset});
	data += endOfCentralDirectory(directoryOffset);

	{
		std::istringstream istr(data);
		Poco::TemporaryFile outputDir;
		Decompress dec(istr, outputDir.path());
		dec.EError += Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
		dec.decompressAllFiles(false);
		dec.EError -= Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
		assertEqual (2, _errCnt);
		assertTrue (dec.mapping().empty());
		std::vector<std::string> files;
		outputDir.list(files);
		assertTrue (files.empty());
	}

	{
		Poco::TemporaryFile zipFile;
		{
			Poco::FileOutputStream out(zipFile.path());
			out << data;
		}

		ZipManipulator zm(zipFile.path(), false);
		try
		{
			zm.commit();
			fail("an entry name with a NUL character must not be copied");
		}
		catch (const ZipException&)
		{
		}
		assertTrue (!Poco::File(zipFile.path() + ".tmp").exists());
	}
}


void ZipTest::testNulCharacterInNewName()
{
	const std::string nulName("n\0m.txt", 7);
	Poco::TemporaryFile zipFile;
	Poco::TemporaryFile localFile;
	{
		Poco::FileOutputStream out(zipFile.path());
		out << singleEntryArchive(ZipCommon::CM_STORE);
	}
	{
		Poco::FileOutputStream out(localFile.path());
		out << "data";
	}

	ZipManipulator zm(zipFile.path(), false);
	try
	{
		zm.renameFile(std::string(ENTRY_NAME), nulName);
		fail("an entry must not be renamed to a name with a NUL character");
	}
	catch (const ZipException&)
	{
	}
	zm.addFile(nulName, localFile.path());
	try
	{
		zm.commit();
		fail("an entry with a NUL character in its name must not be added");
	}
	catch (const ZipException&)
	{
	}
	assertTrue (!Poco::File(zipFile.path() + ".tmp").exists());
}


void ZipTest::testDuplicateNamesDataOffsets()
{
	const std::string_view contents[] = { "first", "second", "third" };
	std::vector<Entry> entries;
	std::string data;
	for (const std::string_view content: contents)
	{
		Poco::Checksum crc(Poco::Checksum::TYPE_CRC32);
		crc.update(content.data(), content.size());
		const auto size = static_cast<Poco::UInt32>(content.size());
		entries.push_back({.data = content, .crc = crc.checksum(), .compressedSize = size, .uncompressedSize = size, .localHeaderOffset = static_cast<Poco::UInt32>(data.size())});
		data += localFile(entries.back());
	}
	const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
	for (const Entry& entry: entries)
	{
		data += centralDirectoryEntry(entry);
	}
	data += endOfCentralDirectory(directoryOffset);
	std::istringstream istr(data);

	ZipArchive arch(istr);
	const std::string names[] = { "a.txt", "a.txt.duplicate-1", "a.txt.duplicate-2" };
	for (std::size_t i = 0; i < std::size(names); ++i)
	{
		const auto it = arch.findHeader(names[i]);
		assertTrue (it != arch.headerEnd());
		istr.clear();
		ZipInputStream zipin(istr, it->second, true);
		std::string content;
		Poco::StreamCopier::copyToString(zipin, content);
		assertEqual (std::string(contents[i]), content);
		assertTrue (zipin.crcValid());
	}
}


void ZipTest::testParseContinuesAtEndOfEntryData()
{
	// The data of each outer entry holds a complete local entry that the central directory does not list.
	const std::string inner = localFile({.name = "inner.txt"});
	const auto innerSize = static_cast<Poco::UInt32>(inner.size());
	// The inflater takes the four bytes after the deflate stream as its Adler-32 checksum, and the filler
	// is larger than the buffers of the inflater, so that the extraction leaves the stream within the data.
	constexpr std::string_view ENTRY_DATA_ADLER32("\x06\x2c\x02\x15", 4);
	const std::string deflatedData = std::string(DEFLATED_DATA) + std::string(ENTRY_DATA_ADLER32) + std::string(64 * KB, '\0') + inner;
	const Entry outerEntries[] =
	{
		{.method = ZipCommon::CM_BZIP2, .name = "a.bin", .data = inner, .compressedSize = innerSize, .uncompressedSize = innerSize},
		{.name = "d/", .data = inner, .compressedSize = innerSize, .uncompressedSize = 0},
		{.method = ZipCommon::CM_DEFLATE, .data = deflatedData, .compressedSize = static_cast<Poco::UInt32>(deflatedData.size())},
		{.flags = DATA_DESCRIPTOR_FLAG, .method = ZipCommon::CM_BZIP2, .name = "a.bin", .data = inner, .compressedSize = innerSize, .uncompressedSize = innerSize}
	};
	for (const Entry& outer: outerEntries)
	{
		std::ostringstream ostr;
		Poco::BinaryWriter writer(ostr, Poco::BinaryWriter::LITTLE_ENDIAN_BYTE_ORDER);
		writer.writeRaw(localFile(outer));
		if ((outer.flags & DATA_DESCRIPTOR_FLAG) != 0)
		{
			writer.writeRaw(ZipDataInfo::HEADER, ZipCommon::HEADER_SIZE);
			writer << outer.crc << outer.compressedSize << outer.uncompressedSize;
		}
		const auto directoryOffset = static_cast<Poco::UInt32>(ostr.str().size());
		writer.writeRaw(centralDirectoryEntry(outer));
		writer.writeRaw(endOfCentralDirectory(directoryOffset));
		const std::string data = ostr.str();

		{
			std::istringstream istr(data);
			Poco::TemporaryFile outputDir;
			Decompress dec(istr, outputDir.path());
			dec.EError += Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
			dec.decompressAllFiles(false);
			dec.EError -= Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
			const Poco::Path outputPath = Poco::Path::forDirectory(outputDir.path());
			assertTrue (!dec.mapping().contains("inner.txt"));
			assertTrue (!Poco::File(Poco::Path(outputPath, "inner.txt")).exists());
			if (outer.method == ZipCommon::CM_DEFLATE)
			{
				assertTrue (dec.mapping().contains(std::string(ENTRY_NAME)));
				Poco::FileInputStream in(Poco::Path(outputPath, std::string(ENTRY_NAME)).toString());
				std::string content;
				Poco::StreamCopier::copyToString(in, content);
				assertEqual (std::string(ENTRY_DATA), content);
			}
		}

		{
			std::istringstream istr(data);
			ZipArchive arch(istr);
			std::vector<std::string> names;
			for (auto it = arch.headerBegin(); it != arch.headerEnd(); ++it)
			{
				names.push_back(it->first);
			}
			assertTrue (names == std::vector<std::string>{std::string(outer.name)});
		}
	}
}


void ZipTest::testDecompressTruncatedEntryData()
{
	// The archives end within the data of their second entry and have no central directory. Decompress reads
	// the data of b.txt up to the end of the archive and declines b.bin without reading its data, each with
	// and without a data descriptor.
	const std::string archives[] =
	{
		localFile({}) + localFile({.name = "b.txt", .compressedSize = 2 * ENTRY_SIZE, .uncompressedSize = 2 * ENTRY_SIZE}),
		localFile({}) + localFile({.flags = DATA_DESCRIPTOR_FLAG, .name = "b.txt", .compressedSize = 2 * ENTRY_SIZE, .uncompressedSize = 2 * ENTRY_SIZE}),
		localFile({}) + localFile({.method = ZipCommon::CM_BZIP2, .name = "b.bin", .compressedSize = 2 * ENTRY_SIZE, .uncompressedSize = 2 * ENTRY_SIZE}),
		localFile({}) + localFile({.flags = DATA_DESCRIPTOR_FLAG, .method = ZipCommon::CM_BZIP2, .name = "b.bin", .compressedSize = 2 * ENTRY_SIZE, .uncompressedSize = 2 * ENTRY_SIZE})
	};
	const auto decompress = [this](std::istream& istr)
	{
		_errCnt = 0;
		Poco::TemporaryFile outputDir;
		Decompress dec(istr, outputDir.path());
		dec.EError += Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
		dec.decompressAllFiles(false);
		dec.EError -= Poco::Delegate<ZipTest, std::pair<const Poco::Zip::ZipLocalFileHeader, const std::string>>(this, &ZipTest::onDecompressError);
		assertEqual (1, _errCnt);
		assertEqual (std::size_t{1}, dec.mapping().size());
		assertTrue (dec.mapping().contains(std::string(ENTRY_NAME)));
	};
	for (const std::string& data: archives)
	{
		// The result does not depend on the type of the stream.
		std::istringstream istr(data);
		decompress(istr);
		Poco::TemporaryFile zipFile;
		{
			Poco::FileOutputStream out(zipFile.path());
			out << data;
		}
		Poco::FileInputStream fileStream(zipFile.path());
		decompress(fileStream);
	}
}


void ZipTest::testUnixMode()
{
	// Info-ZIP on Unix wrote attributes.zip with "zip -y".
	Poco::FileInputStream in(getTestFile("data", "attributes.zip"));
	const ZipArchive archive(in);
	const auto itLink = archive.findFileInfo("link.txt");
	assertTrue (itLink != archive.fileInfoEnd());
	assertTrue (itLink->second.isSymbolicLink());
	assertEqual (0120755, static_cast<int>(itLink->second.getUnixMode()));
	assertTrue (ZipCommon::HS_UNIX == itLink->second.getHostSystem());
	const auto itTool = archive.findFileInfo("tool.sh");
	assertTrue (itTool != archive.fileInfoEnd());
	assertTrue (!itTool->second.isSymbolicLink());
	assertEqual (0100755, static_cast<int>(itTool->second.getUnixMode()));
	const auto itTarget = archive.findFileInfo("target.txt");
	assertTrue (itTarget != archive.fileInfoEnd());
	assertTrue (!itTarget->second.isSymbolicLink());
	assertEqual (0100644, static_cast<int>(itTarget->second.getUnixMode()));
}


void ZipTest::testUnixModeOfHostOSX()
{
	constexpr Poco::UInt16 VERSION_20_OSX = 0x1314; // version made by 2.0, host system OS X
	const std::pair<Poco::UInt16, bool> versions[] = {{VERSION_20_OSX, true}, {VERSION_20, false}};
	for (const auto& [versionMadeBy, symbolicLink]: versions)
	{
		std::string data = localFile({});
		const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
		data += centralDirectoryEntry({.versionMadeBy = versionMadeBy, .externalAttributes = SYMBOLIC_LINK_ATTRIBUTES});
		data += endOfCentralDirectory(directoryOffset);
		std::istringstream istr(data);
		const ZipArchive archive(istr);
		const auto it = archive.findFileInfo(std::string(ENTRY_NAME));
		assertTrue (it != archive.fileInfoEnd());
		assertTrue (symbolicLink == it->second.isSymbolicLink());
	}
}


void ZipTest::testSetUnixMode()
{
	// Host FAT with a Unix mode in the upper bits and the MS-DOS directory bit in the lower bits.
	constexpr Poco::UInt32 VERSION_MADE_BY_POS = 4;
	constexpr Poco::UInt32 VERSION_MADE_BY_HOST_POS = VERSION_MADE_BY_POS + 1;
	constexpr Poco::UInt32 VERSION_NEEDED_POS = 6;
	constexpr Poco::UInt32 EXTERNAL_FILE_ATTRIBUTES_POS = 38;
	std::string data = localFile({});
	const auto directoryOffset = static_cast<Poco::UInt32>(data.size());
	data += centralDirectoryEntry({.externalAttributes = 0x81A40010});
	data += endOfCentralDirectory(directoryOffset);
	std::istringstream istr(data);
	const ZipArchive archive(istr);
	const auto it = archive.findFileInfo(std::string(ENTRY_NAME));
	assertTrue (it != archive.fileInfoEnd());
	ZipFileInfo info(it->second);
	assertEqual (0, static_cast<int>(info.getUnixMode()));
	assertTrue (!info.isSymbolicLink());
	info.setUnixMode(ZipFileInfo::UNIX_SYMBOLIC_LINK_MODE);
	assertTrue (info.isSymbolicLink());
	assertTrue (ZipCommon::HS_UNIX == info.getHostSystem());
	const std::string header = info.createHeader();
	assertEqual (VERSION_20 & 0xFF, static_cast<int>(static_cast<unsigned char>(header[VERSION_MADE_BY_POS])));
	assertEqual (3, static_cast<int>(header[VERSION_MADE_BY_HOST_POS]));
	assertEqual (static_cast<int>(VERSION_20), static_cast<int>(ZipUtil::get16BitValue(header.data(), VERSION_NEEDED_POS)));
	assertEqual (0xA1FF0000u, ZipUtil::get32BitValue(header.data(), EXTERNAL_FILE_ATTRIBUTES_POS));

	const std::pair<Poco::UInt16, Poco::UInt32> fileModes[] =
	{
		{0100444, 0x81240001},
		{0100644, 0x81A40000}
	};
	for (const auto& [mode, attributes]: fileModes)
	{
		info.setUnixMode(mode);
		assertEqual (attributes, ZipUtil::get32BitValue(info.createHeader().data(), EXTERNAL_FILE_ATTRIBUTES_POS));
	}

	constexpr std::string_view DIRECTORY_NAME = "d/";
	const Entry directory{.name = DIRECTORY_NAME, .data = {}, .crc = 0, .compressedSize = 0, .uncompressedSize = 0};
	std::string directoryData = localFile(directory);
	const auto directoryRecordOffset = static_cast<Poco::UInt32>(directoryData.size());
	const std::string directoryRecord = centralDirectoryEntry(directory);
	directoryData += directoryRecord;
	directoryData += endOfCentralDirectory(directoryRecordOffset, {}, ENTRY_COUNT, static_cast<Poco::UInt32>(directoryRecord.size()));
	std::istringstream directoryIn(directoryData);
	const ZipArchive directoryArchive(directoryIn);
	const auto itDirectory = directoryArchive.findFileInfo(std::string(DIRECTORY_NAME));
	assertTrue (itDirectory != directoryArchive.fileInfoEnd());
	ZipFileInfo directoryInfo(itDirectory->second);
	assertTrue (directoryInfo.isDirectory());
	const std::pair<Poco::UInt16, Poco::UInt32> directoryModes[] =
	{
		{0040755, 0x41ED0010},
		{0040555, 0x416D0011}
	};
	for (const auto& [mode, attributes]: directoryModes)
	{
		directoryInfo.setUnixMode(mode);
		assertEqual (attributes, ZipUtil::get32BitValue(directoryInfo.createHeader().data(), EXTERNAL_FILE_ATTRIBUTES_POS));
	}
}


void ZipTest::testDecompressSymbolicLinkModes()
{
	const std::string archive = fileContent(getTestFile("data", "attributes.zip"));
	std::istringstream istr(archive);
	Poco::TemporaryFile defaultDir;
	const Decompress dec(istr, defaultDir.path());
	assertTrue (dec.getSymbolicLinkMode() == Decompress::SymbolicLinkMode::AS_FILE);

	const Decompress::SymbolicLinkMode modes[] = {Decompress::SymbolicLinkMode::AS_FILE, Decompress::SymbolicLinkMode::CONTAINED};
	for (const Decompress::SymbolicLinkMode mode: modes)
	{
		Poco::TemporaryFile outputDir;
		const Decompress::ZipMapping mapping = extract(archive, outputDir.path(), mode);
		assertEqual (0, _errCnt);
		assertTrue (mapping.contains("link.txt"));
		const Poco::Path outputPath = Poco::Path::forDirectory(outputDir.path());
		const std::string link = Poco::Path(outputPath, "link.txt").toString();
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
		if (mode == Decompress::SymbolicLinkMode::CONTAINED)
		{
			assertTrue (Poco::File(link).isLink());
			assertEqual ("target.txt", linkTarget(link));
			assertEqual (fileContent(Poco::Path(outputPath, "target.txt").toString()), fileContent(link));
			continue;
		}
#endif
		assertTrue (!Poco::File(link).isLink());
		assertTrue (Poco::File(link).isFile());
		assertEqual ("target.txt", fileContent(link));
	}
}


void ZipTest::testDecompressRefusesEscapingSymbolicLinks()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	const std::pair<std::string, std::string> refused[] =
	{
		{"abs", "/etc/passwd"},
		{"up", "../x"},
		{"dir/up", "../../x"},
		{"dir/mixed", "a/../b"},
		{"long", std::string(ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE + 1, 'x')},
		{"empty", ""},
		{"nul", std::string("a\0b", 3)}
	};
	const std::pair<std::string, std::string> accepted[] =
	{
		{"dir/sibling", "../file.txt"},
		{"dangling", "missing"},
		{"dot", "."},
		{"dotslash", "./file.txt"},
		{"double", "dir//sibling"}
	};
	std::vector<ArchiveEntry> entries = {{.name = "file.txt", .content = "content"}};
	for (const auto& [name, target]: refused)
	{
		entries.push_back({.name = name, .content = target, .symbolicLink = true});
	}
	for (const auto& [name, target]: accepted)
	{
		entries.push_back({.name = name, .content = target, .symbolicLink = true});
	}

	Poco::TemporaryFile outputDir;
	const Decompress::ZipMapping mapping = extract(createArchive(entries), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	assertEqual (std::size(refused), _errCnt);
	const Poco::Path outputPath = Poco::Path::forDirectory(outputDir.path());
	for (const auto& [name, target]: refused)
	{
		const Poco::File link(Poco::Path(outputPath, Poco::Path(name)));
		assertTrue (!link.exists());
		assertTrue (!link.isLink());
		assertTrue (!mapping.contains(name));
	}
	for (const auto& [name, target]: accepted)
	{
		const std::string link = Poco::Path(outputPath, Poco::Path(name)).toString();
		assertTrue (Poco::File(link).isLink());
		assertEqual (target, linkTarget(link));
		assertTrue (mapping.contains(name));
	}
#endif
}


void ZipTest::testDecompressSymbolicLinkUnrestricted()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	const Poco::TemporaryFile target;
	const std::string absoluteTarget = Poco::Path(target.path()).absolute().toString();
	Poco::TemporaryFile outputDir;
	extract(createArchive({{.name = "abs", .content = absoluteTarget, .symbolicLink = true}, {.name = "up", .content = "../x", .symbolicLink = true}}), outputDir.path(), Decompress::SymbolicLinkMode::UNRESTRICTED);
	assertEqual (0, _errCnt);
	const Poco::Path outputPath = Poco::Path::forDirectory(outputDir.path());
	const std::string absoluteLink = Poco::Path(outputPath, "abs").toString();
	const std::string upLink = Poco::Path(outputPath, "up").toString();
	assertTrue (Poco::File(absoluteLink).isLink());
	assertEqual (absoluteTarget, linkTarget(absoluteLink));
	assertTrue (Poco::File(upLink).isLink());
	assertEqual ("../x", linkTarget(upLink));
#endif
}


void ZipTest::testDecompressSymbolicLinkWithoutCentralDirectory()
{
	// Only the central directory marks an entry as a symbolic link.
	const std::string archive = createArchive({{.name = "link", .content = "target.txt", .symbolicLink = true}});
	const std::string localEntries = archive.substr(0, archive.find(std::string_view(ZipFileInfo::HEADER, ZipCommon::HEADER_SIZE)));
	Poco::TemporaryFile outputDir;
	extract(localEntries, outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	assertEqual (0, _errCnt);
	const Poco::File link(Poco::Path(Poco::Path::forDirectory(outputDir.path()), "link"));
	assertTrue (!link.isLink());
	assertTrue (link.isFile());
	assertEqual ("target.txt", fileContent(link.path()));
}


void ZipTest::testDecompressDeflatedSymbolicLink()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	Poco::TemporaryFile outputDir;
	extract(createArchive({{.name = "file.txt", .content = "content"}, {.name = "link", .content = "file.txt", .symbolicLink = true, .method = ZipCommon::CM_DEFLATE}}), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	assertEqual (0, _errCnt);
	const std::string link = Poco::Path(Poco::Path::forDirectory(outputDir.path()), "link").toString();
	assertTrue (Poco::File(link).isLink());
	assertEqual ("file.txt", linkTarget(link));
#endif
}


void ZipTest::testDecompressFlatSymbolicLinks()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// Flattening moves a link to the output directory, so its target may not move up.
	Poco::TemporaryFile outputDir;
	extract(createArchive({{.name = "dir/up", .content = "../x", .symbolicLink = true}, {.name = "dir/near", .content = "file.txt", .symbolicLink = true}}), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED, true);
	assertEqual (1, _errCnt);
	const Poco::Path outputPath = Poco::Path::forDirectory(outputDir.path());
	const Poco::File up(Poco::Path(outputPath, "up"));
	assertTrue (!up.exists());
	assertTrue (!up.isLink());
	const std::string near = Poco::Path(outputPath, "near").toString();
	assertTrue (Poco::File(near).isLink());
	assertEqual ("file.txt", linkTarget(near));
#endif
}


void ZipTest::testDecompressTwiceKeepsSymbolicLinkTarget()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	const std::string archive = createArchive({{.name = "target.txt", .content = "original"}, {.name = "link", .content = "target.txt", .symbolicLink = true}});
	const Decompress::SymbolicLinkMode modes[] = {Decompress::SymbolicLinkMode::CONTAINED, Decompress::SymbolicLinkMode::UNRESTRICTED};
	for (const Decompress::SymbolicLinkMode mode: modes)
	{
		Poco::TemporaryFile outputDir;
		extract(archive, outputDir.path(), mode);
		assertEqual (0, _errCnt);
		extract(archive, outputDir.path(), mode);
		assertEqual (0, _errCnt);
		const Poco::Path outputPath = Poco::Path::forDirectory(outputDir.path());
		assertEqual ("original", fileContent(Poco::Path(outputPath, "target.txt").toString()));
		const std::string link = Poco::Path(outputPath, "link").toString();
		assertTrue (Poco::File(link).isLink());
		assertEqual ("target.txt", linkTarget(link));
	}
#endif
}


void ZipTest::testDecompressSymbolicLinkReplacedByDirectory()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// The duplicate "a" fails its CRC check, which removes the extracted file "a"; "a/x" then creates the directory "a".
	Entry corrupt = storedEntry("a", "y");
	corrupt.crc = ~corrupt.crc;
	const std::vector<Entry> entries = {storedEntry("a", "x", true), corrupt, storedEntry("a/x", "data"), storedEntry("z", "a/x", true)};

	Poco::TemporaryFile outputDir;
	const Decompress::ZipMapping mapping = extract(archiveOf(entries, recordsOf(entries)), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	assertEqual (1, _errCnt);
	assertTrue (mapping.contains("a"));
	const Poco::Path outputPath = Poco::Path::forDirectory(outputDir.path());
	assertTrue (Poco::File(Poco::Path(outputPath, "a")).isDirectory());
	assertEqual ("data", fileContent(Poco::Path(outputPath, Poco::Path("a/x")).toString()));
	const std::string link = Poco::Path(outputPath, "z").toString();
	assertTrue (Poco::File(link).isLink());
	assertEqual ("a/x", linkTarget(link));
#endif
}


void ZipTest::testDecompressRefusesEntryBelowSymbolicLink()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	Poco::TemporaryFile outside;
	outside.createDirectories();
	Poco::TemporaryFile outputDir;
	outputDir.createDirectories();
	Poco::File(Poco::Path(outside.path()).absolute().toString()).linkTo(Poco::Path(Poco::Path::forDirectory(outputDir.path()), "escape").toString());
	std::vector<std::string> files;

	const Decompress::ZipMapping mapping = extract(createArchive({{.name = "escape/file.txt", .content = "data"}}), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	assertEqual (1, _errCnt);
	assertTrue (mapping.empty());
	outside.list(files);
	assertTrue (files.empty());

	// Compress adds the parent directory "escape/" too; both entries are reported.
	extract(createArchive({{.name = "escape/sub/"}}), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	assertEqual (2, _errCnt);
	outside.list(files);
	assertTrue (files.empty());
#endif
}


void ZipTest::testDecompressFileBelowSymbolicLinkEntry()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// Links are created after all entries are extracted, so no entry is written through one.
	Poco::TemporaryFile outside;
	outside.createDirectories();
	const ArchiveEntry link{.name = "c", .content = Poco::Path(outside.path()).absolute().toString(), .symbolicLink = true};
	const ArchiveEntry file{.name = "c/x", .content = "data"};
	const std::vector<ArchiveEntry> orders[] = {{link, file}, {file, link}};
	for (const std::vector<ArchiveEntry>& entries: orders)
	{
		Poco::TemporaryFile outputDir;
		extract(createArchive(entries), outputDir.path(), Decompress::SymbolicLinkMode::UNRESTRICTED);
		assertEqual (1, _errCnt);
		std::vector<std::string> files;
		outside.list(files);
		assertTrue (files.empty());
	}
#endif
}


void ZipTest::testDecompressSymbolicLinkOverwrittenByFile()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// Flattening gives both entries the output file "a"; the last entry wins, also with the content of the link target.
	struct Case
	{
		ArchiveEntry first;
		ArchiveEntry second;
		bool symbolicLink;   // whether "a" is a symbolic link
		std::string content; // the content or the target of "a"
	};
	const Case cases[] =
	{
		{{.name = "d1/a", .content = "x", .symbolicLink = true}, {.name = "d2/a", .content = "file.txt"}, false, "file.txt"},
		{{.name = "d1/a", .content = "x", .symbolicLink = true}, {.name = "d2/a", .content = "y"}, false, "y"},
		{{.name = "d1/a", .content = "x", .symbolicLink = true}, {.name = "d2/a", .content = "x"}, false, "x"},
		{{.name = "d1/a", .content = "data"}, {.name = "d2/a", .content = "x", .symbolicLink = true}, true, "x"},
		{{.name = "d1/a", .content = "y", .symbolicLink = true}, {.name = "d2/a", .content = "y", .symbolicLink = true}, true, "y"}
	};
	for (const Case& c: cases)
	{
		Poco::TemporaryFile outputDir;
		extract(createArchive({c.first, c.second}), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED, true);
		assertEqual (0, _errCnt);
		const std::string path = Poco::Path(Poco::Path::forDirectory(outputDir.path()), "a").toString();
		assertTrue (c.symbolicLink == Poco::File(path).isLink());
		assertEqual (c.content, c.symbolicLink ? linkTarget(path) : fileContent(path));
	}
#endif
}


void ZipTest::testDecompressRefusesOutputDirectoryAsEntry()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// Each name makes the output directory, or its parent, the output file; the output directory is a link.
	const std::vector<Entry> entries = {storedEntry("", "x"), storedEntry("./", "x"), storedEntry(".", "x"), storedEntry("a/.", "x"), storedEntry("a/..", "x")};
	const std::string archive = archiveOf(entries, recordsOf(entries));
	Poco::TemporaryFile root;
	root.createDirectories();
	const Poco::Path rootPath = Poco::Path::forDirectory(root.path());
	Poco::File realDir(Poco::Path(rootPath, Poco::Path::forDirectory("real")));
	realDir.createDirectories();
	const std::string outputDir = Poco::Path(rootPath, "out").toString();
	Poco::File("real").linkTo(outputDir);
	const Decompress::SymbolicLinkMode modes[] = {Decompress::SymbolicLinkMode::AS_FILE, Decompress::SymbolicLinkMode::CONTAINED, Decompress::SymbolicLinkMode::UNRESTRICTED};
	for (const Decompress::SymbolicLinkMode mode: modes)
	{
		extract(archive, outputDir, mode);
		assertEqual (static_cast<int>(entries.size()), _errCnt);
		assertTrue (Poco::File(outputDir).isLink());
		assertEqual ("real", linkTarget(outputDir));
		std::vector<std::string> files;
		realDir.list(files);
		assertTrue (files.empty());
	}
#endif
}


void ZipTest::testDecompressSymbolicLinkTargetWithSlash()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// The target is stored unchanged: "t/" does not resolve, because t is a regular file.
	const std::string archive = createArchive({{.name = "t", .content = "data"}, {.name = "l", .content = "t/", .symbolicLink = true}});
	const Decompress::SymbolicLinkMode modes[] = {Decompress::SymbolicLinkMode::CONTAINED, Decompress::SymbolicLinkMode::UNRESTRICTED};
	for (const Decompress::SymbolicLinkMode mode: modes)
	{
		Poco::TemporaryFile outputDir;
		extract(archive, outputDir.path(), mode);
		assertEqual (0, _errCnt);
		const std::string link = Poco::Path(Poco::Path::forDirectory(outputDir.path()), "l").toString();
		assertTrue (Poco::File(link).isLink());
		assertEqual ("t/", linkTarget(link));
	}
#endif
}


void ZipTest::testDecompressSymbolicLinkInReadOnlyDirectory()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// The mode of the directory does not restrict root.
	if (::geteuid() == 0)
		return;
	// The existing file can be written, but neither removed nor replaced by a link.
	Poco::TemporaryFile outputDir;
	outputDir.createDirectories();
	const std::string path = Poco::Path(Poco::Path::forDirectory(outputDir.path()), "l").toString();
	assertTrue (Poco::File(path).createFile());
	const std::string archive = createArchive({{.name = "l", .content = "x", .symbolicLink = true}});
	outputDir.setWriteable(false);
	try
	{
		extract(archive, outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	}
	catch (...)
	{
		outputDir.setWriteable(true);
		throw;
	}
	outputDir.setWriteable(true);
	assertEqual (1, _errCnt);
	assertTrue (!Poco::File(path).isLink());
	assertEqual ("x", fileContent(path));
#endif
}


void ZipTest::testDecompressDuplicateNamesWithSymbolicLink()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// The entry that wrote "l" last decides, whatever the order of the central directory records.
	const Entry link = storedEntry("l", "x", true);
	const Entry file = storedEntry("l", "y");
	const Entry fileWithLinkContent = storedEntry("l", "x");
	struct Case
	{
		std::vector<Entry> entries;
		bool reversedRecords;
		bool checkConsistency;
		bool symbolicLink;   // whether "l" is a symbolic link
		std::string content; // the content or the target of "l"
	};
	const Case cases[] =
	{
		{{link, file}, false, true, false, "y"},
		{{file, link}, false, true, true, "x"},
		// checkConsistency pairs duplicates by generated names, so reversed records need equal contents.
		{{link, fileWithLinkContent}, true, true, false, "x"},
		{{fileWithLinkContent, link}, true, true, true, "x"},
		{{link, file}, true, false, false, "y"}
	};
	for (const Case& c: cases)
	{
		const std::vector<Record> records = c.reversedRecords ? std::vector<Record>{{1, c.entries[1]}, {0, c.entries[0]}} : recordsOf(c.entries);
		Poco::TemporaryFile outputDir;
		extract(archiveOf(c.entries, records), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED, false, false, c.checkConsistency);
		assertEqual (0, _errCnt);
		const std::string path = Poco::Path(Poco::Path::forDirectory(outputDir.path()), "l").toString();
		assertTrue (c.symbolicLink == Poco::File(path).isLink());
		assertEqual (c.content, c.symbolicLink ? linkTarget(path) : fileContent(path));
	}
#endif
}


void ZipTest::testDecompressDuplicateNamesWithoutPositions()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// Without positions a record is matched by name, which is ambiguous here; "l" keeps the content of the last entry.
	const Entry link = storedEntry("l", "x", true);
	const Entry file = storedEntry("l", "y");
	const Entry fileWithLinkContent = storedEntry("l", "x");
	struct Case
	{
		std::vector<Entry> entries;
		bool reversedRecords;
		bool checkConsistency;
	};
	const Case cases[] =
	{
		{{link, file}, false, true},
		{{file, link}, false, true},
		// checkConsistency pairs duplicates by generated names, so reversed records need equal contents.
		{{link, fileWithLinkContent}, true, true},
		{{fileWithLinkContent, link}, true, true},
		{{link, file}, true, false}
	};
	for (const Case& c: cases)
	{
		const std::vector<Record> records = c.reversedRecords ? std::vector<Record>{{1, c.entries[1]}, {0, c.entries[0]}} : recordsOf(c.entries);
		Poco::TemporaryFile outputDir;
		NonSeekableStreamBuf buffer(archiveOf(c.entries, records));
		std::istream istr(&buffer);
		extract(istr, outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED, false, false, c.checkConsistency);
		assertEqual (1, _errCnt);
		assertTrue (_lastError.find("More than one entry with this name") != std::string::npos);
		const std::string path = Poco::Path(Poco::Path::forDirectory(outputDir.path()), "l").toString();
		assertTrue (!Poco::File(path).isLink());
		assertEqual (std::string(c.entries[1].data), fileContent(path));
	}
#endif
}


void ZipTest::testDecompressSymbolicLinkWithUnsupportedMethod()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// The link entry is not extracted; the regular file of the same name is.
	Entry link = storedEntry("l", "x", true);
	link.method = ZipCommon::CM_AES;
	const std::vector<Entry> entries = {link, storedEntry("l", "x")};
	Poco::TemporaryFile outputDir;
	extract(archiveOf(entries, recordsOf(entries)), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	assertEqual (1, _errCnt);
	assertTrue (_lastError.find("Unsupported compression method") != std::string::npos);
	const std::string path = Poco::Path(Poco::Path::forDirectory(outputDir.path()), "l").toString();
	assertTrue (!Poco::File(path).isLink());
	assertEqual ("x", fileContent(path));
#endif
}


void ZipTest::testDecompressRecordsWithSameOffset()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	const Entry file = storedEntry("l", "x");
	Poco::TemporaryFile outputDir;
	const Decompress::ZipMapping mapping = extract(archiveOf({file}, {{0, file}, {0, storedEntry("l", "x", true)}}), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	assertEqual (1, _errCnt);
	assertTrue (_lastError.find("Central directory record does not match its local entry") != std::string::npos);
	assertTrue (mapping.contains("l"));
	const std::string path = Poco::Path(Poco::Path::forDirectory(outputDir.path()), "l").toString();
	assertTrue (!Poco::File(path).isLink());
	assertEqual ("x", fileContent(path));
#endif
}


void ZipTest::testDecompressRecordNameDiffersFromLocalEntry()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// The second record has the name of the first local entry and the offset of the second one.
	const std::vector<Entry> entries = {storedEntry("l", "x", true), storedEntry("l.duplicate-1", "x")};
	const Entry link = storedEntry("l", "x", true);
	const std::vector<Record> recordOrders[] = {{{0, link}, {1, link}}, {{1, link}, {0, link}}};
	for (const std::vector<Record>& records: recordOrders)
	{
		Poco::TemporaryFile outputDir;
		extract(archiveOf(entries, records), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
		assertEqual (1, _errCnt);
		assertTrue (_lastError.find("Central directory record does not match its local entry") != std::string::npos);
		const std::string path = Poco::Path(Poco::Path::forDirectory(outputDir.path()), "l").toString();
		assertTrue (Poco::File(path).isLink());
		assertEqual ("x", linkTarget(path));
	}
#endif
}


void ZipTest::testDecompressLinkRecordWithoutExtractedFile()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// The only record, the link "z", has the offset of the local entry "a"; nothing is extracted as "z".
	Poco::TemporaryFile outputDir;
	extract(archiveOf({storedEntry("a", "x")}, {{0, storedEntry("z", "x", true)}}), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	assertEqual (1, _errCnt);
	assertTrue (_lastError.find("Cannot create symbolic link z: Central directory record does not match its local entry") != std::string::npos);
	const std::string path = Poco::Path(Poco::Path::forDirectory(outputDir.path()), "a").toString();
	assertTrue (!Poco::File(path).isLink());
	assertEqual ("x", fileContent(path));
#endif
}


void ZipTest::testDecompressSymbolicLinkWithCrcMismatch()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// The link entry writes "l" last, but fails, so it does not count.
	Entry link = storedEntry("l", "x", true);
	link.crc = ~link.crc;
	const std::vector<Entry> entries = {storedEntry("l", "x"), link};
	const std::string archive = archiveOf(entries, recordsOf(entries));
	for (const bool keepIncompleteFiles: {false, true})
	{
		Poco::TemporaryFile outputDir;
		extract(archive, outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED, false, keepIncompleteFiles);
		assertEqual (1, _errCnt);
		assertTrue (_lastError.find("CRC mismatch") != std::string::npos);
		const Poco::File file(Poco::Path(Poco::Path::forDirectory(outputDir.path()), "l"));
		assertTrue (!file.isLink());
		assertTrue (keepIncompleteFiles == file.exists());
	}
#endif
}


void ZipTest::testDecompressSymbolicLinksWithUnadjustedOffsets()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	// The offsets count from the end of the prefix, as in a self-extracting archive whose offsets
	// were not adjusted. The prefix has the size of the first local entry, so the offset of the
	// link record is the start of that entry; the records are matched by name.
	const std::vector<Entry> entries = {storedEntry("f", "data"), storedEntry("l", "f", true)};
	const std::string prefix(localFile(entries[0]).size(), 'z');
	Poco::TemporaryFile outputDir;
	extract(archiveOf(entries, recordsOf(entries), prefix), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	assertEqual (0, _errCnt);
	const std::string path = Poco::Path(Poco::Path::forDirectory(outputDir.path()), "l").toString();
	assertTrue (Poco::File(path).isLink());
	assertEqual ("f", linkTarget(path));
#endif
}


void ZipTest::testDecompressSymbolicLinkOnCaseInsensitiveFileSystem()
{
#if defined(POCO_ZIP_TEST_SYMBOLIC_LINKS)
	Poco::TemporaryFile outputDir;
	outputDir.createDirectories();
	const Poco::Path outputPath = Poco::Path::forDirectory(outputDir.path());
	assertTrue (Poco::File(Poco::Path(outputPath, "case")).createFile());
	if (!Poco::File(Poco::Path(outputPath, "CASE")).exists())
		return;
	// "a" writes the file of "A" last, with the content of the link target.
	extract(createArchive({{.name = "A", .content = "x", .symbolicLink = true}, {.name = "a", .content = "x"}}), outputDir.path(), Decompress::SymbolicLinkMode::CONTAINED);
	assertEqual (0, _errCnt);
	const std::string path = Poco::Path(outputPath, "A").toString();
	assertTrue (!Poco::File(path).isLink());
	assertEqual ("x", fileContent(path));
#endif
}


CppUnit::Test* ZipTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("ZipTest");

	CppUnit_addTest(pSuite, ZipTest, testSkipSingleFile);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSingleFile);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSingleFileInDir);
	CppUnit_addTest(pSuite, ZipTest, testDecompress);
	CppUnit_addTest(pSuite, ZipTest, testDecompressFlat);
	CppUnit_addTest(pSuite, ZipTest, testDecompressVuln);
	CppUnit_addTest(pSuite, ZipTest, testDecompressFlatVuln);
	CppUnit_addTest(pSuite, ZipTest, testCrcAndSizeAfterData);
	CppUnit_addTest(pSuite, ZipTest, testCrcAndSizeAfterDataWithArchive);
	CppUnit_addTest(pSuite, ZipTest, testCrcAndSizeAfterDataEncapsulated);
	CppUnit_addTest(pSuite, ZipTest, testDecompressZip64);
	CppUnit_addTest(pSuite, ZipTest, testValidPath);
	CppUnit_addTest(pSuite, ZipTest, testMalformedZip64);
	CppUnit_addTest(pSuite, ZipTest, testZip64ExtensibleData);
	CppUnit_addTest(pSuite, ZipTest, testUnknownMethodAndHostSystem);
	CppUnit_addTest(pSuite, ZipTest, testDecompressConsistency);
	CppUnit_addTest(pSuite, ZipTest, testUnsupportedVersionNeeded);
	CppUnit_addTest(pSuite, ZipTest, testDuplicateEndOfCentralDirectory);
	CppUnit_addTest(pSuite, ZipTest, testIllegalHeader);
	CppUnit_addTest(pSuite, ZipTest, testReplaceUnsupportedMethod);
	CppUnit_addTest(pSuite, ZipTest, testOutputStreamRejectsUnsupportedEntry);
	CppUnit_addTest(pSuite, ZipTest, testDecompressFailedEntryWithDataDescriptor);
	CppUnit_addTest(pSuite, ZipTest, testSizeOrOffsetOutOfRange);
	CppUnit_addTest(pSuite, ZipTest, testKeepEntryBeyondEndOfArchive);
	CppUnit_addTest(pSuite, ZipTest, testKeepEntryWithUnreadDataDescriptor);
	CppUnit_addTest(pSuite, ZipTest, testKeepEntryWithoutRoomForZip64Field);
	CppUnit_addTest(pSuite, ZipTest, testKeepEntryKeepsOtherExtraFields);
	CppUnit_addTest(pSuite, ZipTest, testKeepEntryKeepsCentralExtraFields);
	CppUnit_addTest(pSuite, ZipTest, testSetZip64DataAddsZip64ExtraField);
	CppUnit_addTest(pSuite, ZipTest, testSetZip64DataWithoutRoomLeavesHeaderUnchanged);
	CppUnit_addTest(pSuite, ZipTest, testFileInfoSetZip64DataKeepsOtherExtraFields);
	CppUnit_addTest(pSuite, ZipTest, testReplaceNestedFileBeforeDirectoryKeepsDirectoryMetadata);
	CppUnit_addTest(pSuite, ZipTest, testManipulatorDifferingLocalAndCentralOrder);
	CppUnit_addTest(pSuite, ZipTest, testCommitKeepsTemporaryFileItDidNotOpen);
	CppUnit_addTest(pSuite, ZipTest, testDataDescriptorEntryAbove4GiB);
	CppUnit_addTest(pSuite, ZipTest, testEmptyFileName);
	CppUnit_addTest(pSuite, ZipTest, testDuplicateFileNames);
	CppUnit_addTest(pSuite, ZipTest, testTruncatedArchive);
	CppUnit_addTest(pSuite, ZipTest, testTruncatedDataDescriptor);
	CppUnit_addTest(pSuite, ZipTest, testDataDescriptorCompressedSizeOutOfRange);
	CppUnit_addTest(pSuite, ZipTest, testSyncAtEndOfArchive);
	CppUnit_addTest(pSuite, ZipTest, testNulCharacterInName);
	CppUnit_addTest(pSuite, ZipTest, testNulCharacterInNewName);
	CppUnit_addTest(pSuite, ZipTest, testDuplicateNamesDataOffsets);
	CppUnit_addTest(pSuite, ZipTest, testParseContinuesAtEndOfEntryData);
	CppUnit_addTest(pSuite, ZipTest, testDecompressTruncatedEntryData);
	CppUnit_addTest(pSuite, ZipTest, testUnixMode);
	CppUnit_addTest(pSuite, ZipTest, testUnixModeOfHostOSX);
	CppUnit_addTest(pSuite, ZipTest, testSetUnixMode);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSymbolicLinkModes);
	CppUnit_addTest(pSuite, ZipTest, testDecompressRefusesEscapingSymbolicLinks);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSymbolicLinkUnrestricted);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSymbolicLinkWithoutCentralDirectory);
	CppUnit_addTest(pSuite, ZipTest, testDecompressDeflatedSymbolicLink);
	CppUnit_addTest(pSuite, ZipTest, testDecompressFlatSymbolicLinks);
	CppUnit_addTest(pSuite, ZipTest, testDecompressTwiceKeepsSymbolicLinkTarget);
	CppUnit_addTest(pSuite, ZipTest, testDecompressRefusesEntryBelowSymbolicLink);
	CppUnit_addTest(pSuite, ZipTest, testDecompressFileBelowSymbolicLinkEntry);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSymbolicLinkReplacedByDirectory);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSymbolicLinkOverwrittenByFile);
	CppUnit_addTest(pSuite, ZipTest, testDecompressRefusesOutputDirectoryAsEntry);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSymbolicLinkTargetWithSlash);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSymbolicLinkInReadOnlyDirectory);
	CppUnit_addTest(pSuite, ZipTest, testDecompressDuplicateNamesWithSymbolicLink);
	CppUnit_addTest(pSuite, ZipTest, testDecompressDuplicateNamesWithoutPositions);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSymbolicLinkWithUnsupportedMethod);
	CppUnit_addTest(pSuite, ZipTest, testDecompressRecordsWithSameOffset);
	CppUnit_addTest(pSuite, ZipTest, testDecompressRecordNameDiffersFromLocalEntry);
	CppUnit_addTest(pSuite, ZipTest, testDecompressLinkRecordWithoutExtractedFile);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSymbolicLinkWithCrcMismatch);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSymbolicLinksWithUnadjustedOffsets);
	CppUnit_addTest(pSuite, ZipTest, testDecompressSymbolicLinkOnCaseInsensitiveFileSystem);

	return pSuite;
}
