//
// Compress.cpp
//
// Library: Zip
// Package: Zip
// Module:	Compress
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier: BSL-1.0
//


#include "Poco/Zip/Compress.h"
#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Zip/ZipStream.h"
#include "Poco/Zip/ZipArchiveInfo.h"
#include "Poco/Zip/ZipDataInfo.h"
#include "Poco/Zip/ZipException.h"
#include "SymbolicLink.h"
#include "Poco/StreamCopier.h"
#include "Poco/File.h"
#include "Poco/FileStream.h"
#include "Poco/String.h"
#include <algorithm>
#include <filesystem>
#include <sstream>
#include <system_error>
#include <vector>


namespace Poco::Zip {


namespace {


#if defined(POCO_OS_FAMILY_UNIX)
constexpr bool HAVE_UNIX_MODE = true;
#else
// The permissions that the standard library reports there are derived from the read-only attribute.
constexpr bool HAVE_UNIX_MODE = false;
#endif


} // namespace


Compress::Compress(std::ostream& out, bool seekableOut, bool forceZip64):
	_out(out),
	_seekableOut(seekableOut),
	_forceZip64(forceZip64),
	_files(),
	_infos(),
	_dirs()
{
	_storeExtensions.insert("gif");
	_storeExtensions.insert("png");
	_storeExtensions.insert("jpg");
	_storeExtensions.insert("jpeg");
}


Compress::~Compress() = default;


void Compress::addEntry(std::istream& in, const Poco::DateTime& lastModifiedAt, const Poco::Path& fileName, ZipCommon::CompressionMethod cm, ZipCommon::CompressionLevel cl, std::optional<Poco::UInt16> unixMode)
{
	if (cm == ZipCommon::CM_AUTO)
	{
		std::string ext = Poco::toLower(fileName.getExtension());
		if (_storeExtensions.contains(ext))
		{
			cm = ZipCommon::CM_STORE;
			cl = ZipCommon::CL_NORMAL;
		}
		else
		{
			cm = ZipCommon::CM_DEFLATE;
		}
	}

	std::string fn = ZipUtil::validZipEntryFileName(fileName);

	if (!in.good())
		throw ZipException("Invalid input stream");

	// Check if stream is empty.
	// In this case, we have to set compression to STORE, otherwise
	// extraction will fail with various tools.
	const int eof = std::char_traits<char>::eof();
	int firstChar = in.get();
	if (firstChar == eof)
	{
		cm = ZipCommon::CM_STORE;
		cl = ZipCommon::CL_NORMAL;
	}

	std::streamoff localHeaderOffset = _offset;
	ZipLocalFileHeader hdr(fileName, lastModifiedAt, cm, cl, _forceZip64);
	std::streampos pos = in.tellg();
	in.seekg(0, in.end);
	std::streampos length = in.tellg();
	in.seekg(pos);
	if (length >= ZipCommon::ZIP64_MAGIC)
		hdr.setZip64Data();
	hdr.setStartPos(localHeaderOffset);

	ZipOutputStream zipOut(_out, hdr, _seekableOut);
	if (firstChar != eof)
	{
		zipOut.put(static_cast<char>(firstChar));
		Poco::StreamCopier::copyStream(in, zipOut);
	}
	Poco::UInt64 extraDataSize;
	zipOut.close(extraDataSize);
	_offset = hdr.getEndPos();
	_offset += extraDataSize;
	_files.insert(std::make_pair(fileName.toString(Poco::Path::PATH_UNIX), hdr));
	if (!_out) throw Poco::IOException("Bad output stream");
	ZipFileInfo nfo(hdr);
	nfo.setOffset(localHeaderOffset);
	nfo.setZip64Data();
	if (unixMode.has_value())
		nfo.setUnixMode(*unixMode);
	_infos.insert(std::make_pair(fileName.toString(Poco::Path::PATH_UNIX), nfo));
	EDone.notify(this, hdr);
}


void Compress::addFileRaw(std::istream& in, const ZipLocalFileHeader& h, const Poco::Path& fileName, const std::optional<ZipFileInfo>& info)
{
	if (!in.good())
		throw ZipException("Invalid input stream");
	// A header that was copied in a ParseCallback has no end position, and no sizes if they are in a data descriptor.
	if (h.isFile() && h.searchCRCAndSizesAfterData() && h.getEndPos() < 0)
		throw ZipException("Data descriptor not read yet", h.getFileName());

	std::string fn = ZipUtil::validZipEntryFileName(fileName);
	//bypass the header of the input stream and point to the first byte of the data payload
	in.seekg(h.getDataStartPos(), std::ios_base::beg);
	if (!in.good()) throw Poco::IOException("Failed to seek on input stream");

	std::streamoff localHeaderOffset = _offset;
	ZipLocalFileHeader hdr(h);
	hdr.setFileName(fn, h.isDirectory());
	hdr.setStartPos(localHeaderOffset);
	if (hdr.needsZip64())
		hdr.setZip64Data();
	//bypass zipoutputstream
	//write the header directly
	// This header is final and the entry data follows it: the CRC and the sizes of the copied entry are known, and an
	// entry with a data descriptor carries them in the descriptor after its data.
	std::string header = hdr.createHeader();
	_out.write(header.c_str(), static_cast<std::streamsize>(header.size()));
	// now fwd the payload to _out in chunks of size CHUNKSIZE
	Poco::UInt64 totalSize = hdr.getCompressedSize();
	if (totalSize > 0)
	{
		Poco::Buffer<char> buffer(COMPRESS_CHUNK_SIZE);
		Poco::UInt64 remaining = totalSize;
		while (remaining > 0)
		{
			if (remaining > COMPRESS_CHUNK_SIZE)
			{
				in.read(buffer.begin(), COMPRESS_CHUNK_SIZE);
				std::streamsize n = in.gcount();
				if (n != COMPRESS_CHUNK_SIZE)
					throw Poco::IOException("Failed to read entry data");
				_out.write(buffer.begin(), n);
				remaining -= COMPRESS_CHUNK_SIZE;
			}
			else
			{
				in.read(buffer.begin(), remaining);
				std::streamsize n = in.gcount();
				if (n != static_cast<std::streamsize>(remaining))
					throw Poco::IOException("Failed to read entry data");
				_out.write(buffer.begin(), n);
				remaining = 0;
			}
		}
	}
	hdr.setStartPos(localHeaderOffset); // This resets EndPos now that compressed Size is known
	_offset = hdr.getEndPos();
	//write optional block afterwards
	if (hdr.searchCRCAndSizesAfterData())
	{
		// The values come from the source descriptor, which was read when the archive was parsed. The format follows
		// the written header: a header with a ZIP64 extra field needs a ZIP64 descriptor, whatever the source had.
		if (hdr.needsZip64())
		{
			ZipDataInfo64 dataInfo;
			dataInfo.setCRC32(hdr.getCRC());
			dataInfo.setCompressedSize(hdr.getCompressedSize());
			dataInfo.setUncompressedSize(hdr.getUncompressedSize());
			_out.write(dataInfo.getRawHeader(), static_cast<std::streamsize>(dataInfo.getFullHeaderSize()));
			_offset += dataInfo.getFullHeaderSize();
		}
		else
		{
			ZipDataInfo dataInfo;
			dataInfo.setCRC32(hdr.getCRC());
			dataInfo.setCompressedSize(static_cast<Poco::UInt32>(hdr.getCompressedSize()));
			dataInfo.setUncompressedSize(static_cast<Poco::UInt32>(hdr.getUncompressedSize()));
			_out.write(dataInfo.getRawHeader(), static_cast<std::streamsize>(dataInfo.getFullHeaderSize()));
			_offset += dataInfo.getFullHeaderSize();
		}
	}

	if (!_out) throw Poco::IOException("Bad output stream");
	ZipFileInfo nfo(hdr);
	nfo.setOffset(localHeaderOffset);
	if (info.has_value())
		nfo.copyExtraFields(*info);
	nfo.setZip64Data();
	if (info.has_value())
		nfo.copyAttributes(*info);
	_files.insert(std::make_pair(fileName.toString(Poco::Path::PATH_UNIX), hdr));
	_infos.insert(std::make_pair(fileName.toString(Poco::Path::PATH_UNIX), nfo));
	EDone.notify(this, hdr);
}


void Compress::addFile(std::istream& in, const Poco::DateTime& lastModifiedAt, const Poco::Path& fileName, ZipCommon::CompressionMethod cm, ZipCommon::CompressionLevel cl)
{
	if (!fileName.isFile())
		throw ZipException("Not a file: "+ fileName.toString());

	if (fileName.depth() > 1)
	{
		addDirectory(fileName.parent(), lastModifiedAt);
	}
	addEntry(in, lastModifiedAt, fileName, cm, cl);
}


void Compress::addFile(const Poco::Path& file, const Poco::Path& fileName, ZipCommon::CompressionMethod cm, ZipCommon::CompressionLevel cl)
{
	addFileEntry(file, fileName, cm, cl, true);
}


void Compress::addFileEntry(const Poco::Path& file, const Poco::Path& fileName, ZipCommon::CompressionMethod cm, ZipCommon::CompressionLevel cl, bool addParentDirs)
{
	// Before anything opens the file: a dangling link cannot be opened.
	if (storesAsSymbolicLink(file))
	{
		const Impl::SymbolicLink link = Impl::readSymbolicLink(file);
		if (addParentDirs && fileName.depth() > 1)
		{
			Poco::File aParent(file.parent());
			addDirectory(fileName.parent(), Poco::DateTime(aParent.getLastModified()));
		}
		addSymbolicLinkEntry(link.target, link.lastModifiedAt, fileName, preservedUnixMode(file, ZipFileInfo::UNIX_SYMBOLIC_LINK_TYPE).value_or(ZipFileInfo::UNIX_SYMBOLIC_LINK_MODE), addParentDirs);
		return;
	}
	Poco::File aFile(file);
	Poco::FileInputStream in(file.toString());
	if (addParentDirs && fileName.depth() > 1)
	{
		Poco::File aParent(file.parent());
		addDirectory(fileName.parent(), Poco::DateTime(aParent.getLastModified()));
	}
	if (!fileName.isFile())
		throw ZipException("Not a file: "+ fileName.toString());
	const std::optional<Poco::UInt16> unixMode = preservedUnixMode(file, ZipFileInfo::UNIX_REGULAR_FILE_TYPE);
	addEntry(in, Poco::DateTime(aFile.getLastModified()), fileName, cm, cl, unixMode);
}


void Compress::addSymbolicLink(const std::string& target, const Poco::DateTime& lastModifiedAt, const Poco::Path& fileName)
{
	addSymbolicLinkEntry(target, lastModifiedAt, fileName, ZipFileInfo::UNIX_SYMBOLIC_LINK_MODE);
}


void Compress::addSymbolicLinkEntry(const std::string& target, const Poco::DateTime& lastModifiedAt, const Poco::Path& fileName, Poco::UInt16 unixMode, bool addParentDirs)
{
	if (!fileName.isFile())
		throw ZipException("Not a file: "+ fileName.toString());
	Impl::checkSymbolicLinkTarget(target, fileName.toString());

	if (addParentDirs && fileName.depth() > 1)
	{
		addDirectory(fileName.parent(), lastModifiedAt);
	}
	std::istringstream in(target);
	addEntry(in, lastModifiedAt, fileName, ZipCommon::CM_STORE, ZipCommon::CL_NORMAL, unixMode);
}


void Compress::addDirectory(const Poco::Path& entryName, const Poco::DateTime& lastModifiedAt)
{
	addDirectoryEntry(entryName, lastModifiedAt, std::nullopt);
}


void Compress::addDirectoryEntry(const Poco::Path& entryName, const Poco::DateTime& lastModifiedAt, std::optional<Poco::UInt16> unixMode)
{
	if (!entryName.isDirectory())
		throw ZipException("Not a directory: "+ entryName.toString());

	std::string fileStr = entryName.toString(Poco::Path::PATH_UNIX);
	if (_files.contains(fileStr))
		return; // ignore duplicate add
	if (fileStr == "/")
		throw ZipException("Illegal entry name /");
	if (fileStr.empty())
		throw ZipException("Illegal empty entry name");
	if (!ZipCommon::isValidPath(fileStr))
		throw ZipException("Illegal entry name " + fileStr + " containing parent directory reference");

	if (entryName.depth() > 1)
	{
		addDirectory(entryName.parent(), lastModifiedAt);
	}

	std::streamoff localHeaderOffset = _offset;
	ZipCommon::CompressionMethod cm = ZipCommon::CM_STORE;
	ZipCommon::CompressionLevel cl = ZipCommon::CL_NORMAL;
	ZipLocalFileHeader hdr(entryName, lastModifiedAt, cm, cl);
	hdr.setStartPos(localHeaderOffset);
	ZipOutputStream zipOut(_out, hdr, _seekableOut);
	Poco::UInt64 extraDataSize;
	zipOut.close(extraDataSize);
	hdr.setStartPos(localHeaderOffset); // reset again now that compressed Size is known
	_offset = hdr.getEndPos();
	if (hdr.searchCRCAndSizesAfterData())
		_offset += extraDataSize;
	_files.insert(std::make_pair(entryName.toString(Poco::Path::PATH_UNIX), hdr));
	if (!_out) throw Poco::IOException("Bad output stream");
	ZipFileInfo nfo(hdr);
	nfo.setOffset(localHeaderOffset);
	nfo.setZip64Data();
	if (unixMode.has_value())
		nfo.setUnixMode(*unixMode);
	_infos.insert(std::make_pair(entryName.toString(Poco::Path::PATH_UNIX), nfo));
	EDone.notify(this, hdr);
}


void Compress::addRecursive(const Poco::Path& entry, ZipCommon::CompressionLevel cl, bool excludeRoot, const Poco::Path& name)
{
	addRecursive(entry, ZipCommon::CM_DEFLATE, cl, excludeRoot, name);
}


void Compress::addRecursive(const Poco::Path& entry, ZipCommon::CompressionMethod cm, ZipCommon::CompressionLevel cl, bool excludeRoot, const Poco::Path& name)
{
	Poco::File aFile(entry);
	if (!aFile.isDirectory())
		throw ZipException("Not a directory: "+ entry.toString());
	Poco::Path aName(name);
	aName.makeDirectory();
	if (!excludeRoot)
	{
		if (aName.depth() == 0)
		{
			Poco::Path tmp(entry);
			tmp.makeAbsolute(); // eliminate ../
			aName = Poco::Path(tmp[tmp.depth()-1]);
			aName.makeDirectory();
		}

		const std::optional<Poco::UInt16> unixMode = preservedUnixMode(entry, ZipFileInfo::UNIX_DIRECTORY_TYPE);
		addDirectoryEntry(aName, Poco::DateTime(aFile.getLastModified()), unixMode);
	}

	// iterate over children
	std::vector<std::string> children;
	aFile.list(children);
	for (const auto& child: children)
	{
		Poco::Path realFile(entry, child);
		Poco::Path renamedFile(aName, child);
		Poco::File childFile(realFile);
		if (!storesAsSymbolicLink(realFile) && childFile.isDirectory())
		{
			realFile.makeDirectory();
			renamedFile.makeDirectory();
			addRecursive(realFile, cm, cl, false, renamedFile);
		}
		else
		{
			realFile.makeFile();
			renamedFile.makeFile();
			addFile(realFile, renamedFile, cm, cl);
		}
	}
}


ZipArchive Compress::close()
{
	if (!_dirs.empty() || ! _dirs64.empty())
		return ZipArchive(_files, _infos, _dirs, _dirs64);

	poco_assert (_infos.size() == _files.size());
	Poco::UInt64 centralDirSize64 = 0;
	Poco::UInt64 centralDirStart64 = _offset;
	// Write the central directory records in the order of their local entries.
	std::vector<const ZipFileInfo*> orderedInfos;
	orderedInfos.reserve(_infos.size());
	for (const auto& [name, info]: _infos)
	{
		orderedInfos.push_back(&info);
	}
	std::sort(orderedInfos.begin(), orderedInfos.end(), [](const ZipFileInfo* a, const ZipFileInfo* b)
	{
		return a->getOffset() < b->getOffset();
	});
	bool needZip64 = _forceZip64;
	needZip64 = needZip64 || _files.size() >= ZipCommon::ZIP64_MAGIC_SHORT || centralDirStart64 >= ZipCommon::ZIP64_MAGIC;
	for (const ZipFileInfo* pInfo: orderedInfos)
	{
		const ZipFileInfo& nfo = *pInfo;
		needZip64 = needZip64 || nfo.needsZip64();

		std::string info(nfo.createHeader());
		_out.write(info.c_str(), static_cast<std::streamsize>(info.size()));
		Poco::UInt32 entrySize = static_cast<Poco::UInt32>(info.size());
		centralDirSize64 += entrySize;
		_offset += entrySize;
	}
	if (!_out) throw Poco::IOException("Bad output stream");

	Poco::UInt64 numEntries64 = _infos.size();
	needZip64 = needZip64 || _offset >= ZipCommon::ZIP64_MAGIC;
	std::optional<ZipArchiveInfo64> central64;
	if (needZip64)
	{
		ZipArchiveInfo64 central;
		central.setCentralDirectorySize(centralDirSize64);
		central.setCentralDirectoryOffset(centralDirStart64);
		central.setNumberOfEntries(numEntries64);
		central.setTotalNumberOfEntries(numEntries64);
		central.setHeaderOffset(_offset);
		central.setTotalNumberOfDisks(1);
		std::string centr(central.createHeader());
		_out.write(centr.c_str(), static_cast<std::streamsize>(centr.size()));
		_out.flush();
		_offset += centr.size();
		central64 = central;
	}

	Poco::UInt16 numEntries = numEntries64 >= ZipCommon::ZIP64_MAGIC_SHORT ? ZipCommon::ZIP64_MAGIC_SHORT : static_cast<Poco::UInt16>(numEntries64);
	Poco::UInt32 centralDirStart = centralDirStart64 >= ZipCommon::ZIP64_MAGIC ? ZipCommon::ZIP64_MAGIC : static_cast<Poco::UInt32>(centralDirStart64);
	Poco::UInt32 centralDirSize = centralDirSize64 >= ZipCommon::ZIP64_MAGIC ? ZipCommon::ZIP64_MAGIC : static_cast<Poco::UInt32>(centralDirSize64);
	Poco::UInt32 offset = _offset >= ZipCommon::ZIP64_MAGIC ? ZipCommon::ZIP64_MAGIC : static_cast<Poco::UInt32>(_offset);
	ZipArchiveInfo central;
	central.setCentralDirectorySize(centralDirSize);
	central.setCentralDirectoryOffset(centralDirStart);
	central.setNumberOfEntries(numEntries);
	central.setTotalNumberOfEntries(numEntries);
	central.setHeaderOffset(offset);
	if (!_comment.empty() && _comment.size() <= 65535)
	{
		central.setZipComment(_comment);
	}
	std::string centr(central.createHeader());
	_out.write(centr.c_str(), static_cast<std::streamsize>(centr.size()));
	_out.flush();
	if (!_out) throw Poco::IOException("Bad output stream");
	_offset += centr.size();
	// A repeated close() returns the stored records, so they are stored only after the last record is written.
	if (central64.has_value()) _dirs64.insert(std::make_pair(0, *central64));
	_dirs.insert(std::make_pair(static_cast<Poco::UInt16>(0), central));
	return ZipArchive(_files, _infos, _dirs, _dirs64);
}


bool Compress::storesAsSymbolicLink(const Poco::Path& file) const
{
	return Impl::HAVE_SYMBOLIC_LINKS && _preserveSymbolicLinks && Poco::File(file).isLink();
}


std::optional<Poco::UInt16> Compress::preservedUnixMode(const Poco::Path& file, Poco::UInt16 fileType) const
{
	if constexpr (HAVE_UNIX_MODE)
	{
		if (_preserveUnixMode)
		{
			const std::string path = file.toString();
			// Poco paths are UTF-8, which std::filesystem::path takes as char8_t.
			const std::filesystem::path fsPath(std::u8string(path.begin(), path.end()));
			std::error_code error;
			const std::filesystem::file_status status = fileType == ZipFileInfo::UNIX_SYMBOLIC_LINK_TYPE
				? std::filesystem::symlink_status(fsPath, error)
				: std::filesystem::status(fsPath, error);
			if (error)
				throw Poco::IOException("Cannot get the status of " + path, error.message());
			const std::filesystem::perms permissions = status.permissions() & std::filesystem::perms::mask;
			return static_cast<Poco::UInt16>(fileType | static_cast<Poco::UInt16>(permissions));
		}
	}
	return std::nullopt;
}


void Compress::setStoreExtensions(const std::set<std::string>& extensions)
{
	_storeExtensions.clear();
	for (const auto& extension: extensions)
	{
		_storeExtensions.insert(Poco::toLower(extension));
	}
}


} // namespace Poco::Zip
