//
// Decompress.cpp
//
// Library: Zip
// Package: Zip
// Module:  Decompress
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Zip/Decompress.h"
#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Zip/ZipArchive.h"
#include "Poco/Zip/ZipStream.h"
#include "Poco/Zip/ZipException.h"
#include "Poco/Zip/ZipFileInfo.h"
#include "SymbolicLink.h"
#include "Poco/File.h"
#include "Poco/Exception.h"
#include "Poco/StreamCopier.h"
#include "Poco/StringTokenizer.h"
#include "Poco/Delegate.h"
#include "Poco/FileStream.h"
#include "Poco/Format.h"
#include "Poco/NumberFormatter.h"
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>


namespace Poco::Zip {


namespace {


[[nodiscard]] bool isContainedTarget(const std::string& target, int depth)
	/// Returns true if target does not begin with '/', has ".." components only before its first
	/// other component, and has not more of them than depth. Empty and "." components are ignored.
	///
	/// Lexical normalization is not sufficient: two links that each stay inside can lead outside together.
{
	if (target.starts_with('/'))
		return false;

	int parents = 0;
	bool descends = false;
	const Poco::StringTokenizer components(target, "/", Poco::StringTokenizer::TOK_IGNORE_EMPTY);
	for (const auto& component: components)
	{
		if (component == "..")
		{
			++parents;
			if (descends || parents > depth)
				return false;
		}
		else if (component != ".")
		{
			descends = true;
		}
	}
	return true;
}


struct RecordLookup
	/// The local entries and the central directory records of an archive, by offset and by name.
	/// If byOffset is false, a record is matched to a local entry by name.
{
	bool byOffset = true;
	std::map<Poco::UInt64, std::size_t> entryByOffset;
	std::map<Poco::UInt64, std::size_t> recordsByOffset;
	std::map<std::string, std::vector<std::size_t>> entriesByName;
	std::map<std::string, std::size_t> recordsByName;
};


[[nodiscard]] std::optional<std::size_t> findLocalEntry(const RecordLookup& lookup, const ZipFileInfo& record)
	/// Returns the index of the local entry of record, the first one of its name if byOffset is
	/// false, or nothing if there is none.
{
	if (lookup.byOffset)
	{
		const auto it = lookup.entryByOffset.find(record.getOffset());
		if (it == lookup.entryByOffset.end())
			return std::nullopt;
		return it->second;
	}
	const auto it = lookup.entriesByName.find(record.getFileName());
	if (it == lookup.entriesByName.end())
		return std::nullopt;
	return it->second.front();
}


} // namespace


Decompress::Decompress(std::istream& in, const Poco::Path& outputDir, bool flattenDirs, bool keepIncompleteFiles):
	_in(in),
	_outDir(outputDir),
	_flattenDirs(flattenDirs),
	_keepIncompleteFiles(keepIncompleteFiles),
	_mapping(),
	_symbolicLinkMode(SymbolicLinkMode::AS_FILE)
{
	_outDir.makeAbsolute();
	_outDir.makeDirectory();
	if (!_in.good()) throw Poco::IOException("Bad input stream");
	Poco::File tmp(_outDir);
	if (!tmp.exists())
	{
		tmp.createDirectories();
	}
	if (!tmp.isDirectory())
		throw Poco::IOException("Failed to create/open directory: " + _outDir.toString());
	EOk += Poco::Delegate<Decompress, std::pair<const ZipLocalFileHeader, const Poco::Path>>(this, &Decompress::onOk);

}


Decompress::~Decompress()
{
	try
	{
		EOk -= Poco::Delegate<Decompress, std::pair<const ZipLocalFileHeader, const Poco::Path>>(this, &Decompress::onOk);
	}
	catch (...)
	{
		poco_unexpected();
	}
}


ZipArchive Decompress::decompressAllFiles(const bool checkConsistency)
{
	poco_assert (_mapping.empty());
	if (createsSymbolicLinks())
	{
		_localEntries.clear();
		_lastWriters.clear();
		_archiveStart.reset();
		const std::streamoff start = _in.tellg();
		if (start >= 0)
			_archiveStart = static_cast<Poco::UInt64>(start);
	}
	ZipArchive arch(_in, *this);

	if (checkConsistency)
		arch.checkConsistency();

	if (createsSymbolicLinks())
		createSymbolicLinks(arch);

	return arch;
}


bool Decompress::handleZipEntry(std::istream& zipStream, const ZipLocalFileHeader& hdr)
{
	const bool refuseBelowLinks = createsSymbolicLinks() && _symbolicLinkMode == SymbolicLinkMode::CONTAINED;
	const std::size_t entryIndex = _localEntries.size();
	if (createsSymbolicLinks())
	{
		std::optional<Poco::UInt64> offset;
		const std::streamoff startPos = hdr.getStartPos();
		if (_archiveStart.has_value() && startPos >= 0 && static_cast<Poco::UInt64>(startPos) >= *_archiveStart)
			offset = static_cast<Poco::UInt64>(startPos) - *_archiveStart;
		_localEntries.push_back({hdr.getFileName(), hdr, offset});
	}
	if (hdr.isDirectory())
	{
		// directory have 0 size, nth to read
		if (!_flattenDirs)
		{
			const std::string& dirName = hdr.getFileName();
			if (!ZipCommon::isValidPath(dirName))
				throw ZipException("Illegal entry name", dirName);
			Poco::Path dir(_outDir, dirName);
			dir.makeDirectory();
			// dir holds dirName as one component; the check needs each directory.
			if (refuseBelowLinks && hasSymbolicLinkComponent(Poco::Path(_outDir, Poco::Path(dirName))))
			{
				std::pair<const ZipLocalFileHeader, const std::string> tmp = std::make_pair(hdr, "Entry below a symbolic link: " + dirName);
				EError.notify(this, tmp);
				return false;
			}
			Poco::File aFile(dir);
			aFile.createDirectories();
		}
		if (hdr.getCompressionMethod() == ZipCommon::CM_DEFLATE)
		{
			// If directory is stored with deflate method, two extra bytes
			// (the result of deflating a zero-length sequence) must be read.
			char buffer[2];
			zipStream.read(buffer, 2);
		}
		return true;
	}
	try
	{
		std::string fileName = hdr.getFileName();
		if (_flattenDirs)
		{
			// remove path info
			Poco::Path p(fileName);
			p.makeFile();
			fileName = p.getFileName();
		}

		if (!ZipCommon::isValidPath(fileName))
		{
			throw ZipException("Illegal entry name", fileName);
		}

		if (!hdr.hasSupportedCompressionMethod())
		{
			throw ZipException(Poco::format("Unsupported compression method (%d)", static_cast<int>(hdr.getCompressionMethod())), fileName);
		}

		Poco::Path file(fileName);
		file.makeFile();
		// Such a name would make the output directory itself, or its parent, the output file.
		const std::string& lastName = file.getFileName();
		if (lastName.empty() || lastName == "." || lastName == "..")
			throw ZipException("Illegal entry name", fileName);
		Poco::Path dest(_outDir, file);
		dest.makeFile();
		if (refuseBelowLinks && hasSymbolicLinkComponent(dest))
			throw ZipException("Entry below a symbolic link", fileName);
		if (dest.depth() > 0)
		{
			Poco::File aFile(dest.parent());
			aFile.createDirectories();
		}
		if (createsSymbolicLinks())
		{
			// FileOutputStream would write through a link that an earlier extraction created.
			Poco::File existing(dest);
			if (existing.isLink())
				existing.remove();
		}
		Poco::FileOutputStream out(dest.toString());
		auto itWriter = _lastWriters.end();
		if (createsSymbolicLinks())
		{
			const std::optional<Impl::FileId> outputId = Impl::fileId(dest);
			if (!outputId.has_value())
				throw ZipException("Output file disappeared", fileName);
			itWriter = _lastWriters.insert_or_assign(*outputId, Writer{entryIndex, false}).first;
		}
		ZipInputStream inp(zipStream, hdr, false);
		Poco::StreamCopier::copyStream(inp, out);
		out.close();
		Poco::File aFile(dest.toString());
		if (!aFile.exists() || !aFile.isFile())
		{
			std::pair<const ZipLocalFileHeader, const std::string> tmp = std::make_pair(hdr, "Failed to create output stream " + dest.toString());
			EError.notify(this, tmp);
			return false;
		}

		if (!inp.crcValid())
		{
			if (!_keepIncompleteFiles)
				aFile.remove();
			std::pair<const ZipLocalFileHeader, const std::string> tmp = std::make_pair(hdr, "CRC mismatch. Corrupt file: " + dest.toString());
			EError.notify(this, tmp);
			return false;
		}

		// cannot check against hdr.getUnCompressedSize if CRC and size are not set in hdr but in a ZipDataInfo
		// crc is typically enough to detect errors
		if (aFile.getSize() != hdr.getUncompressedSize() && !hdr.searchCRCAndSizesAfterData())
		{
			if (!_keepIncompleteFiles)
				aFile.remove();
			std::pair<const ZipLocalFileHeader, const std::string> tmp = std::make_pair(hdr, "Filesizes do not match. Corrupt file: " + dest.toString());
			EError.notify(this, tmp);
			return false;
		}

		if (itWriter != _lastWriters.end())
			itWriter->second.ok = true;
		std::pair<const ZipLocalFileHeader, const Poco::Path> tmp = std::make_pair(hdr, file);
		EOk.notify(this, tmp);
	}
	catch (Poco::Exception& e)
	{
		std::pair<const ZipLocalFileHeader, const std::string> tmp = std::make_pair(hdr, std::string("Exception: " + e.displayText()));
		EError.notify(this, tmp);
		return false;
	}
	catch (...)
	{
		std::pair<const ZipLocalFileHeader, const std::string> tmp = std::make_pair(hdr, std::string("Unknown Exception"));
		EError.notify(this, tmp);
		return false;
	}

	return true;
}


void Decompress::onOk(const void*, std::pair<const ZipLocalFileHeader, const Poco::Path>& val)
{
	_mapping.insert(std::make_pair(val.first.getFileName(), val.second));
}


bool Decompress::createsSymbolicLinks() const
{
	return Impl::HAVE_SYMBOLIC_LINKS && _symbolicLinkMode != SymbolicLinkMode::AS_FILE;
}


void Decompress::createSymbolicLinks(const ZipArchive& archive)
{
	// The central directory, which marks an entry as a symbolic link, follows the data of all
	// entries, so the links replace the extracted files after the archive is parsed.
	RecordLookup lookup;
	for (std::size_t i = 0; i < _localEntries.size(); ++i)
	{
		const LocalEntry& entry = _localEntries[i];
		if (entry.offset.has_value())
			lookup.entryByOffset.emplace(*entry.offset, i);
		else
			lookup.byOffset = false;
		lookup.entriesByName[entry.name].push_back(i);
	}
	for (auto itInfo = archive.fileInfoBegin(); itInfo != archive.fileInfoEnd(); ++itInfo)
	{
		const ZipFileInfo& record = itInfo->second;
		// A self-extracting archive may have offsets from the start of the archive data.
		if (!lookup.entryByOffset.contains(record.getOffset()))
			lookup.byOffset = false;
		++lookup.recordsByOffset[record.getOffset()];
		++lookup.recordsByName[record.getFileName()];
	}

	for (auto itInfo = archive.fileInfoBegin(); itInfo != archive.fileInfoEnd(); ++itInfo)
	{
		const ZipFileInfo& info = itInfo->second;
		if (!info.isSymbolicLink())
			continue;
		const std::optional<std::size_t> entry = findLocalEntry(lookup, info);
		if (!entry.has_value())
			continue;

		const std::string& name = info.getFileName();
		const auto itMapping = _mapping.find(name);
		const bool extracted = itMapping != _mapping.end();
		const Poco::Path dest = extracted ? Poco::Path(_outDir, itMapping->second).makeFile() : Poco::Path();
		const std::string link = extracted ? dest.toString() : name;
		if (lookup.byOffset && (_localEntries[*entry].name != name || lookup.recordsByOffset.at(info.getOffset()) != 1))
		{
			notifySymbolicLinkError(*entry, link, "Central directory record does not match its local entry");
		}
		else if (!lookup.byOffset && (lookup.entriesByName.at(name).size() != 1 || lookup.recordsByName.at(name) != 1))
		{
			notifySymbolicLinkError(*entry, link, "More than one entry with this name");
		}
		else if (extracted)
		{
			replaceBySymbolicLink(itMapping, dest, *entry);
		}
	}
}


void Decompress::replaceBySymbolicLink(ZipMapping::iterator itMapping, const Poco::Path& dest, std::size_t entry)
{
	if (_symbolicLinkMode == SymbolicLinkMode::CONTAINED && hasSymbolicLinkComponent(dest))
	{
		_mapping.erase(itMapping);
		notifySymbolicLinkError(entry, dest.toString(), "Entry below a symbolic link");
		return;
	}

	std::optional<Impl::FileId> id;
	try
	{
		id = Impl::fileId(dest);
	}
	catch (Poco::Exception& e)
	{
		_mapping.erase(itMapping);
		notifySymbolicLinkError(entry, dest.toString(), e.displayText());
		return;
	}
	// Without a file, whatever removed it was reported; a later entry that wrote the file wins.
	if (!id.has_value())
		return;
	const auto itWriter = _lastWriters.find(*id);
	if (itWriter == _lastWriters.end() || itWriter->second.entry != entry || !itWriter->second.ok)
		return;

	Poco::File aFile(dest);
	try
	{
		if (aFile.isLink() || !aFile.isFile())
			throw ZipException("Not a regular file");
		if (aFile.getSize() > ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE)
			throw ZipException("Target longer than " + Poco::NumberFormatter::format(ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE) + " bytes");
		Poco::FileInputStream in(dest.toString());
		std::string target;
		Poco::StreamCopier::copyToString(in, target);
		in.close();
		Impl::checkSymbolicLinkTarget(target, itMapping->first);
		if (_symbolicLinkMode == SymbolicLinkMode::CONTAINED && !isContainedTarget(target, itMapping->second.depth()))
			throw ZipException("Target outside the output directory", target);
		aFile.remove();
		Impl::createSymbolicLink(target, dest);
	}
	catch (Poco::Exception& e)
	{
		std::string reason = e.displayText();
		try
		{
			if (aFile.exists() && !aFile.isLink() && aFile.isFile())
				aFile.remove();
		}
		catch (Poco::Exception& removeError)
		{
			reason += "; cannot remove the extracted file: " + removeError.displayText();
		}
		_mapping.erase(itMapping);
		notifySymbolicLinkError(entry, dest.toString(), reason);
	}
}


void Decompress::notifySymbolicLinkError(std::size_t entry, const std::string& link, const std::string& reason)
{
	std::pair<const ZipLocalFileHeader, const std::string> tmp = std::make_pair(_localEntries[entry].header, "Cannot create symbolic link " + link + ": " + reason);
	EError.notify(this, tmp);
}


bool Decompress::hasSymbolicLinkComponent(const Poco::Path& path) const
{
	Poco::Path dir(_outDir);
	for (int i = _outDir.depth(); i < path.depth(); ++i)
	{
		dir.pushDirectory(path[i]);
		const Poco::File aDir(dir);
		if (aDir.isLink())
			return true;
		// Nothing below a missing directory or a file can exist; lstat() below a file fails with ENOTDIR.
		if (!aDir.exists() || !aDir.isDirectory())
			return false;
	}
	return false;
}


} // namespace Poco::Zip
