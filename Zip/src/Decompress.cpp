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
#include "SymbolicLinkSupport.h"
#include "Poco/File.h"
#include "Poco/Checksum.h"
#include "Poco/Exception.h"
#include "Poco/StreamCopier.h"
#include "Poco/StringTokenizer.h"
#include "Poco/Delegate.h"
#include "Poco/FileStream.h"
#include "Poco/Format.h"
#include <string>


namespace Poco::Zip {


namespace {


bool isContainedTarget(const std::string& target, int depth)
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
				throw ZipException("Entry below a symbolic link", dirName);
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
#if defined(POCO_ZIP_HAVE_SYMBOLIC_LINKS)
	return _symbolicLinkMode != SymbolicLinkMode::AS_FILE;
#else
	return false;
#endif
}


void Decompress::createSymbolicLinks(const ZipArchive& archive)
{
	// The central directory, which marks an entry as a symbolic link, follows the data of all
	// entries, so the links replace the extracted files after the archive is parsed.
	for (auto itInfo = archive.fileInfoBegin(); itInfo != archive.fileInfoEnd(); ++itInfo)
	{
		const auto& [key, info] = *itInfo;
		if (!info.isSymbolicLink())
			continue;
		const auto itMapping = _mapping.find(info.getFileName());
		const auto itHeader = archive.findHeader(key);
		if (itMapping == _mapping.end() || itHeader == archive.headerEnd())
			continue;

		const Poco::Path& file = itMapping->second;
		Poco::Path dest(_outDir, file);
		dest.makeFile();
		Poco::File aFile(dest);
		try
		{
			// Created already for another entry with the same output file, for example with flattened directories.
			if (aFile.isLink())
				continue;
			// A later entry can replace the extracted file, for example with a directory.
			if (!aFile.isFile())
				throw ZipException("Missing or not a regular file");
			// A size or CRC that differs means that another entry with the same output file was
			// extracted after this one; the last entry wins, as for regular files.
			const Poco::File::FileSize size = aFile.getSize();
			if (size != info.getUncompressedSize())
				continue;
			if (size == 0 || size > ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE)
				throw ZipException("Target empty or too long");
			Poco::FileInputStream in(dest.toString());
			std::string target;
			Poco::StreamCopier::copyToString(in, target);
			in.close();
			Poco::Checksum crc(Poco::Checksum::TYPE_CRC32);
			crc.update(target);
			if (crc.checksum() != info.getCRC())
				continue;
			if (target.find('\0') != std::string::npos)
				throw ZipException("Target contains a NUL character");
			if (_symbolicLinkMode == SymbolicLinkMode::CONTAINED)
			{
				if (hasSymbolicLinkComponent(dest))
					throw ZipException("Entry below a symbolic link");
				if (!isContainedTarget(target, file.depth()))
					throw ZipException("Target outside the output directory", target);
			}
			aFile.remove();
			Poco::File(target).linkTo(dest.toString(), Poco::File::LINK_SYMBOLIC);
		}
		catch (Poco::Exception& e)
		{
			if (aFile.exists() && aFile.isFile())
				aFile.remove();
			std::pair<const ZipLocalFileHeader, const std::string> tmp = std::make_pair(itHeader->second, "Cannot create symbolic link " + dest.toString() + ": " + e.displayText());
			_mapping.erase(itMapping);
			EError.notify(this, tmp);
		}
	}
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
