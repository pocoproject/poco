//
// ZipFileInfo.cpp
//
// Library: Zip
// Package: Zip
// Module:  ZipFileInfo
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Zip/ZipFileInfo.h"
#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Zip/ZipException.h"
#include "ExtraField.h"
#include "Poco/Buffer.h"
#include "Poco/Exception.h"
#include <cstring>
#include <istream>
#include <limits>
#include <string_view>
#include <utility>


namespace Poco::Zip {


ZipFileInfo::ZipFileInfo(const ZipLocalFileHeader& header):
	_rawInfo(),
	_crc32(0),
	_compressedSize(0),
	_uncompressedSize(0),
	_localHeaderOffset(0),
	_fileName(),
	_lastModifiedAt(),
	_extraField()
{
	std::memset(_rawInfo, 0, FULLHEADER_SIZE);
	std::memcpy(_rawInfo, HEADER, ZipCommon::HEADER_SIZE);
	setCompressedSize(header.getCompressedSize());
	setUncompressedSize(header.getUncompressedSize());
	setCRC(header.getCRC());
	setCompressionMethod(header.getCompressionMethod());
	setCompressionLevel(header.getCompressionLevel());
	setRequiredVersion(header.getMajorVersionNumber(), header.getMinorVersionNumber());
	setHostSystem(header.getHostSystem());
	setLastModifiedAt(header.lastModifiedAt());
	setEncryption(false);
	setFileName(header.getFileName());

	if (getHostSystem() == ZipCommon::HS_UNIX)
		setUnixAttributes();
	else if (getHostSystem() == ZipCommon::HS_FAT && isDirectory())
		setExternalFileAttributes(MSDOS_DIRECTORY);

	_rawInfo[GENERAL_PURPOSE_POS+1] |= 0x08; // Set "language encoding flag" to indicate that filenames and paths are in UTF-8.

	if (header.searchCRCAndSizesAfterData())
		_rawInfo[GENERAL_PURPOSE_POS] |= 0x08;
}


ZipFileInfo::ZipFileInfo(std::istream& in, bool assumeHeaderRead):
	_rawInfo(),
	_crc32(0),
	_compressedSize(0),
	_uncompressedSize(0),
	_localHeaderOffset(0),
	_fileName(),
	_lastModifiedAt(),
	_extraField()
{
	// sanity check
	poco_assert_dbg (RELATIVEOFFSETLOCALHEADER_POS + RELATIVEOFFSETLOCALHEADER_SIZE == FULLHEADER_SIZE);
	parse(in, assumeHeaderRead);
}


ZipFileInfo::~ZipFileInfo()
{
}


void ZipFileInfo::parse(std::istream& inp, bool assumeHeaderRead)
{
	if (!assumeHeaderRead)
	{
		inp.read(_rawInfo, ZipCommon::HEADER_SIZE);
		if (inp.gcount() != ZipCommon::HEADER_SIZE)
			throw Poco::IOException("Failed to read file info header");
		if (std::memcmp(_rawInfo, HEADER, ZipCommon::HEADER_SIZE) != 0)
			throw Poco::DataFormatException("Bad file info header");
	}
	else
	{
		std::memcpy(_rawInfo, HEADER, ZipCommon::HEADER_SIZE);
	}

	// read the rest of the header
	inp.read(_rawInfo + ZipCommon::HEADER_SIZE, static_cast<std::streamsize>(FULLHEADER_SIZE) - ZipCommon::HEADER_SIZE);
	if (inp.gcount() != static_cast<std::streamsize>(FULLHEADER_SIZE) - ZipCommon::HEADER_SIZE)
		throw Poco::IOException("Failed to read file info header");
	_crc32 = getCRCFromHeader();
	_compressedSize = getCompressedSizeFromHeader();
	_uncompressedSize = getUncompressedSizeFromHeader();
	_localHeaderOffset = getOffsetFromHeader();
	parseDateTime();
	Poco::UInt16 len = getFileNameLength();
	if (len > 0)
	{
		Poco::Buffer<char> buf(len);
		inp.read(buf.begin(), len);
		if (inp.gcount() != len)
			throw Poco::IOException("Failed to read file name");
		_fileName = std::string(buf.begin(), len);
	}
	if (hasExtraField())
	{
		len = getExtraFieldLength();
		if (len > 0)
		{
			Poco::Buffer<char> xtra(len);
			inp.read(xtra.begin(), len);
			if (inp.gcount() != len)
				throw Poco::IOException("Failed to read extra field");
			_extraField = std::string(xtra.begin(), len);
			// The field sizes come from the archive, so every read is bounded by
			// the buffer that was actually read rather than by the declared size.
			const char* const end = xtra.begin() + len;
			char* ptr = xtra.begin();
			while (end - ptr >= ZipCommon::EXTRA_FIELD_HEADER_SIZE)
			{
				const Poco::UInt16 id = ZipUtil::get16BitValue(ptr, 0);
				const Poco::UInt16 size = ZipUtil::get16BitValue(ptr, 2);
				ptr += ZipCommon::EXTRA_FIELD_HEADER_SIZE;
				if (size > end - ptr) break;
				if (id == ZipCommon::ZIP64_EXTRA_ID)
				{
					char* field = ptr;
					Poco::UInt16 remaining = size;
					const auto readNext = [&field, &remaining]()
					{
						const Poco::UInt64 value = ZipUtil::get64BitValue(field, 0);
						field += ZipCommon::ZIP64_VALUE_SIZE;
						remaining -= ZipCommon::ZIP64_VALUE_SIZE;
						return value;
					};
					if (remaining >= ZipCommon::ZIP64_VALUE_SIZE && getUncompressedSizeFromHeader() == ZipCommon::ZIP64_MAGIC)
						setUncompressedSize(readNext());
					if (remaining >= ZipCommon::ZIP64_VALUE_SIZE && getCompressedSizeFromHeader() == ZipCommon::ZIP64_MAGIC)
						setCompressedSize(readNext());
					if (remaining >= ZipCommon::ZIP64_VALUE_SIZE && getOffsetFromHeader() == ZipCommon::ZIP64_MAGIC)
						setOffset(readNext());
				}
				ptr += size;
			}
		}
	}
	ZipUtil::verifySizeOrOffset(_compressedSize, "Compressed size out of range", _fileName);
	ZipUtil::verifySizeOrOffset(_uncompressedSize, "Uncompressed size out of range", _fileName);
	ZipUtil::verifySizeOrOffset(_localHeaderOffset, "Local header offset out of range", _fileName);
	len = getFileCommentLength();
	if (len > 0)
	{
		Poco::Buffer<char> buf2(len);
		inp.read(buf2.begin(), len);
		if (inp.gcount() != len)
			throw Poco::IOException("Failed to read file comment");
		_fileComment = std::string(buf2.begin(), len);
	}
}


std::string ZipFileInfo::createHeader() const
{
	std::string result(_rawInfo, FULLHEADER_SIZE);
	result.append(_fileName);
	result.append(_extraField);
	result.append(_fileComment);
	return result;
}


void ZipFileInfo::setZip64Data()
{
	if (needsZip64())
	{
		char data[FULLEXTRA_DATA_SIZE];
		ZipUtil::set16BitValue(ZipCommon::ZIP64_EXTRA_ID, data, EXTRA_DATA_TAG_POS);
		Poco::UInt16 pos = EXTRA_DATA_POS;
		if (_uncompressedSize >= ZipCommon::ZIP64_MAGIC)
		{
			ZipUtil::set64BitValue(_uncompressedSize, data, pos); pos += EXTRA_DATA_UNCOMPRESSED_SIZE_SIZE;
		}
		if (_compressedSize >= ZipCommon::ZIP64_MAGIC)
		{
			ZipUtil::set64BitValue(_compressedSize, data, pos); pos += EXTRA_DATA_COMPRESSED_SIZE_SIZE;
		}
		if (_localHeaderOffset >= ZipCommon::ZIP64_MAGIC)
		{
			ZipUtil::set64BitValue(_localHeaderOffset, data, pos); pos += EXTRA_DATA_OFFSET_SIZE;
		}
		ZipUtil::set16BitValue(pos - EXTRA_DATA_POS, data, EXTRA_DATA_SIZE_POS);
		std::string extraField = Impl::replaceZip64ExtraField(_extraField, std::string_view(data, pos));
		if (extraField.size() > std::numeric_limits<Poco::UInt16>::max())
			throw ZipException("Extra field too long to add the ZIP64 extra field", _fileName);

		setRequiredVersion(4, 5);
		_extraField = std::move(extraField);
		setExtraFieldSize(static_cast<Poco::UInt16>(_extraField.size()));
	}
}


void ZipFileInfo::copyAttributes(const ZipFileInfo& info)
{
	// setHostSystem() also changes the version needed to extract, which belongs to this entry.
	std::memcpy(_rawInfo + VERSIONMADEBY_POS, info._rawInfo + VERSIONMADEBY_POS, VERSIONMADEBY_SIZE);
	std::memcpy(_rawInfo + INTERNALFILE_ATTR_POS, info._rawInfo + INTERNALFILE_ATTR_POS, INTERNALFILE_ATTR_SIZE);
	setExternalFileAttributes(info.getExternalFileAttributes());
}


void ZipFileInfo::copyExtraFields(const ZipFileInfo& info)
{
	_extraField = Impl::replaceZip64ExtraField(info._extraField, {});
	setExtraFieldSize(static_cast<Poco::UInt16>(_extraField.size()));
}


void ZipFileInfo::setUnixMode(Poco::UInt16 mode)
{
	poco_assert_dbg (((mode & UNIX_FILE_TYPE_MASK) == UNIX_DIRECTORY_TYPE) == isDirectory());
	// setHostSystem() would also change the version needed to extract.
	_rawInfo[VERSIONMADEBY_POS + 1] = static_cast<char>(ZipCommon::HS_UNIX);
	Poco::UInt32 attributes = static_cast<Poco::UInt32>(mode) << UNIX_MODE_SHIFT;
	if ((mode & UNIX_OWNER_WRITE) == 0)
		attributes |= MSDOS_READ_ONLY;
	if ((mode & UNIX_FILE_TYPE_MASK) == UNIX_DIRECTORY_TYPE)
		attributes |= MSDOS_DIRECTORY;
	setExternalFileAttributes(attributes);
}


void ZipFileInfo::setUnixAttributes()
{
	bool isDir = isDirectory();
	int mode;
	if (isDir)
		mode = DEFAULT_UNIX_DIR_MODE;
	else
		mode = DEFAULT_UNIX_FILE_MODE;
	Poco::UInt32 attrs = (mode << 16) | (isDir ? 0x10 : 0);
	setExternalFileAttributes(attrs);
}


} // namespace Poco::Zip
