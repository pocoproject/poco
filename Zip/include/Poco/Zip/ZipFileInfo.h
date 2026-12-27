//
// ZipFileInfo.h
//
// Library: Zip
// Package: Zip
// Module:  ZipFileInfo
//
// Definition of the ZipFileInfo class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Zip_ZipFileInfo_INCLUDED
#define Zip_ZipFileInfo_INCLUDED


#include "Poco/Zip/Zip.h"
#include "Poco/Zip/ZipCommon.h"
#include "Poco/Zip/ZipUtil.h"

namespace Poco::Zip {


class ZipLocalFileHeader;


class Zip_API ZipFileInfo
	/// Stores a Zip directory entry of a file
{
public:
	static constexpr char HEADER[ZipCommon::HEADER_SIZE] = {'\x50', '\x4b', '\x01', '\x02'};

	static constexpr Poco::UInt16 UNIX_FILE_TYPE_MASK = 0170000;
		/// The bits of a Unix mode that hold the file type.

	static constexpr Poco::UInt16 UNIX_REGULAR_FILE_TYPE = 0100000;
		/// The file type regular file of a Unix mode.

	static constexpr Poco::UInt16 UNIX_DIRECTORY_TYPE = 0040000;
		/// The file type directory of a Unix mode.

	static constexpr Poco::UInt16 UNIX_SYMBOLIC_LINK_TYPE = 0120000;
		/// The file type symbolic link of a Unix mode.

	static constexpr Poco::UInt16 UNIX_SYMBOLIC_LINK_MODE = UNIX_SYMBOLIC_LINK_TYPE | 0777;
		/// The Unix mode of a symbolic link entry: the file type symbolic link and all permission bits.

	explicit ZipFileInfo(const ZipLocalFileHeader& header);
		/// Creates a ZipFileInfo from a ZipLocalFileHeader. A directory entry whose host system is
		/// MS-DOS gets the MS-DOS directory attribute.

	ZipFileInfo(std::istream& in, bool assumeHeaderRead);
		/// Creates the ZipFileInfo by parsing the input stream.
		/// If assumeHeaderRead is true we assume that the first 4 bytes were already read outside.

	~ZipFileInfo();
		/// Destroys the ZipFileInfo.

	[[nodiscard]] ZipCommon::CompressionMethod getCompressionMethod() const;

	[[nodiscard]] bool isEncrypted() const;

	[[nodiscard]] const Poco::DateTime& lastModifiedAt() const;

	[[nodiscard]] Poco::UInt32 getCRC() const;

	[[nodiscard]] Poco::UInt32 getHeaderSize() const;
		/// Returns the total size of the header including filename + other additional fields

	[[nodiscard]] Poco::UInt64 getCompressedSize() const;

	[[nodiscard]] Poco::UInt64 getUncompressedSize() const;

	[[nodiscard]] Poco::UInt64 getOffset() const;
		/// Where on the disk starts the localheader. Combined with the disk number gives the exact location of the header

	[[nodiscard]] const std::string& getFileName() const;

	[[nodiscard]] bool isFile() const;

	[[nodiscard]] bool isDirectory() const;

	[[nodiscard]] bool hasExtraField() const;

	[[nodiscard]] const std::string& getExtraField() const;

	[[nodiscard]] const std::string& getFileComment() const;

	void getVersionMadeBy(int& major, int& minor) const;
		/// The ZIP version used to create the file

	void getRequiredVersion(int& major, int& minor) const;
		/// The minimum version required to extract the data

	[[nodiscard]] ZipCommon::HostSystem getHostSystem() const;

	[[nodiscard]] Poco::UInt16 getDiskNumberStart() const;
		/// The number of the disk on which this file begins (multidisk archives)

	[[nodiscard]] ZipCommon::FileType getFileType() const;
		/// Binary or ASCII file?

	[[nodiscard]] std::string createHeader() const;

	void setOffset(Poco::UInt64 val);

	[[nodiscard]] bool needsZip64() const;

	void setZip64Data();

	void copyAttributes(const ZipFileInfo& info);
		/// Copies the version made by, which includes the host system, and the
		/// internal and external file attributes from the given directory entry.

	[[nodiscard]] Poco::UInt16 getUnixMode() const;
		/// Returns the Unix file mode (file type and permission bits) from the upper 16 bits of the
		/// external file attributes, or 0 if the host system of the version made by is neither Unix
		/// nor OS X.

	[[nodiscard]] bool isSymbolicLink() const;
		/// Returns true if the file type of the Unix file mode is symbolic link. The content of such an
		/// entry is the link target. The local file header of the entry does not tell.

	void setUnixMode(Poco::UInt16 mode);
		/// Sets the host system of the version made by to Unix and stores mode in the upper 16 bits of
		/// the external file attributes. The lower 16 bits get the MS-DOS attributes that correspond
		/// to mode: read-only if mode has no owner write permission, directory if its file type is
		/// directory. The file type of mode must match the entry: directory for a directory entry,
		/// another type for a file entry. The version needed to extract does not change.

private:

	void setCRC(Poco::UInt32 val);

	void setCompressedSize(Poco::UInt64 val);

	void setUncompressedSize(Poco::UInt64 val);

	void setCompressionMethod(ZipCommon::CompressionMethod cm);

	void setCompressionLevel(ZipCommon::CompressionLevel cl);

	void setRequiredVersion(int major, int minor);

	void setHostSystem(ZipCommon::HostSystem hs);

	void setLastModifiedAt(const Poco::DateTime& dt);

	void setEncryption(bool val);

	void setFileNameLength(Poco::UInt16 size);

	void setFileName(const std::string& str);

	void setExternalFileAttributes(Poco::UInt32 attrs);

	void parse(std::istream& in, bool assumeHeaderRead);

	void parseDateTime();

	[[nodiscard]] Poco::UInt32 getCRCFromHeader() const;

	[[nodiscard]] Poco::UInt32 getCompressedSizeFromHeader() const;

	[[nodiscard]] Poco::UInt32 getUncompressedSizeFromHeader() const;

	[[nodiscard]] Poco::UInt32 getOffsetFromHeader() const;

	[[nodiscard]] Poco::UInt16 getFileNameLength() const;

	[[nodiscard]] Poco::UInt16 getExtraFieldLength() const;

	[[nodiscard]] Poco::UInt16 getFileCommentLength() const;

	[[nodiscard]] Poco::UInt32 getExternalFileAttributes() const;

	void setUnixAttributes();

private:
	static constexpr int HEADER_POS = 0;
	static constexpr int VERSIONMADEBY_POS = HEADER_POS + ZipCommon::HEADER_SIZE;
	static constexpr int VERSIONMADEBY_SIZE = 2;
	static constexpr int VERSION_NEEDED_POS = VERSIONMADEBY_POS + VERSIONMADEBY_SIZE;
	static constexpr int VERSION_NEEDED_SIZE = 2;
	static constexpr int GENERAL_PURPOSE_POS = VERSION_NEEDED_POS + VERSION_NEEDED_SIZE;
	static constexpr int GENERAL_PURPOSE_SIZE = 2;
	static constexpr int COMPR_METHOD_POS = GENERAL_PURPOSE_POS + GENERAL_PURPOSE_SIZE;
	static constexpr int COMPR_METHOD_SIZE = 2;
	static constexpr int LASTMODFILETIME_POS = COMPR_METHOD_POS + COMPR_METHOD_SIZE;
	static constexpr int LASTMODFILETIME_SIZE = 2;
	static constexpr int LASTMODFILEDATE_POS = LASTMODFILETIME_POS + LASTMODFILETIME_SIZE;
	static constexpr int LASTMODFILEDATE_SIZE = 2;
	static constexpr int CRC32_POS = LASTMODFILEDATE_POS + LASTMODFILEDATE_SIZE;
	static constexpr int CRC32_SIZE = 4;
	static constexpr int COMPRESSED_SIZE_POS = CRC32_POS + CRC32_SIZE;
	static constexpr int COMPRESSED_SIZE_SIZE = 4;
	static constexpr int UNCOMPRESSED_SIZE_POS = COMPRESSED_SIZE_POS + COMPRESSED_SIZE_SIZE;
	static constexpr int UNCOMPRESSED_SIZE_SIZE = 4;
	static constexpr int FILENAME_LENGTH_POS = UNCOMPRESSED_SIZE_POS + UNCOMPRESSED_SIZE_SIZE;
	static constexpr int FILENAME_LENGTH_SIZE = 2;
	static constexpr int EXTRAFIELD_LENGTH_POS = FILENAME_LENGTH_POS + FILENAME_LENGTH_SIZE;
	static constexpr int EXTRAFIELD_LENGTH_SIZE = 2;
	static constexpr int FILECOMMENT_LENGTH_POS = EXTRAFIELD_LENGTH_POS + EXTRAFIELD_LENGTH_SIZE;
	static constexpr int FILECOMMENT_LENGTH_SIZE = 2;
	static constexpr int DISKNUMBERSTART_POS = FILECOMMENT_LENGTH_POS + FILECOMMENT_LENGTH_SIZE;
	static constexpr int DISKNUMBERSTART_SIZE = 2;
	static constexpr int INTERNALFILE_ATTR_POS = DISKNUMBERSTART_POS + DISKNUMBERSTART_SIZE;
	static constexpr int INTERNALFILE_ATTR_SIZE = 2;
	static constexpr int EXTERNALFILE_ATTR_POS = INTERNALFILE_ATTR_POS + INTERNALFILE_ATTR_SIZE;
	static constexpr int EXTERNALFILE_ATTR_SIZE = 4;
	static constexpr int RELATIVEOFFSETLOCALHEADER_POS = EXTERNALFILE_ATTR_POS + EXTERNALFILE_ATTR_SIZE;
	static constexpr int RELATIVEOFFSETLOCALHEADER_SIZE = 4;
	static constexpr int FULLHEADER_SIZE = 46;

	static constexpr int EXTRA_DATA_TAG_SIZE = 2;
	static constexpr int EXTRA_DATA_TAG_POS = 0;
	static constexpr int EXTRA_DATA_SIZE_SIZE = 2;
	static constexpr int EXTRA_DATA_SIZE_POS = EXTRA_DATA_TAG_POS + EXTRA_DATA_TAG_SIZE;
	static constexpr int EXTRA_DATA_POS = EXTRA_DATA_SIZE_POS + EXTRA_DATA_SIZE_SIZE;
	static constexpr int EXTRA_DATA_UNCOMPRESSED_SIZE_SIZE = 8;
	static constexpr int EXTRA_DATA_COMPRESSED_SIZE_SIZE = 8;
	static constexpr int EXTRA_DATA_OFFSET_SIZE = 8;
	static constexpr int FULLEXTRA_DATA_SIZE = 28;

	static constexpr int DEFAULT_UNIX_FILE_MODE = 0640;
	static constexpr int DEFAULT_UNIX_DIR_MODE  = 0755;

	static constexpr int UNIX_MODE_SHIFT = 16;
	static constexpr Poco::UInt16 UNIX_OWNER_WRITE = 0200;
	static constexpr Poco::UInt32 MSDOS_READ_ONLY = 0x01;
	static constexpr Poco::UInt32 MSDOS_DIRECTORY = 0x10;

	char           _rawInfo[FULLHEADER_SIZE] = {};
	Poco::UInt32   _crc32 = 0;
	Poco::UInt64   _compressedSize = 0;
	Poco::UInt64   _uncompressedSize = 0;
	Poco::UInt64   _localHeaderOffset = 0;
	std::string    _fileName;
	Poco::DateTime _lastModifiedAt;
	std::string    _extraField;
	std::string    _fileComment;
};


inline Poco::UInt32 ZipFileInfo::getCRCFromHeader() const
{
	return ZipUtil::get32BitValue(_rawInfo, CRC32_POS);
}


inline Poco::UInt32 ZipFileInfo::getCompressedSizeFromHeader() const
{
	return ZipUtil::get32BitValue(_rawInfo, COMPRESSED_SIZE_POS);
}


inline Poco::UInt32 ZipFileInfo::getUncompressedSizeFromHeader() const
{
	return ZipUtil::get32BitValue(_rawInfo, UNCOMPRESSED_SIZE_POS);
}

inline Poco::UInt32 ZipFileInfo::getOffsetFromHeader() const
{
	return ZipUtil::get32BitValue(_rawInfo, RELATIVEOFFSETLOCALHEADER_POS);
}


inline void ZipFileInfo::parseDateTime()
{
	_lastModifiedAt = ZipUtil::parseDateTime(_rawInfo, LASTMODFILETIME_POS, LASTMODFILEDATE_POS);
}


inline ZipCommon::CompressionMethod ZipFileInfo::getCompressionMethod() const
{
	return static_cast<ZipCommon::CompressionMethod>(ZipUtil::get16BitValue(_rawInfo, COMPR_METHOD_POS));
}


inline bool ZipFileInfo::isEncrypted() const
{
	// bit 0 indicates encryption
	return ((ZipUtil::get16BitValue(_rawInfo, GENERAL_PURPOSE_POS) & 0x0001) != 0);
}


inline const Poco::DateTime& ZipFileInfo::lastModifiedAt() const
{
	return _lastModifiedAt;
}


inline Poco::UInt64 ZipFileInfo::getOffset() const
{
	return _localHeaderOffset;
}


inline Poco::UInt32 ZipFileInfo::getCRC() const
{
	return _crc32;
}


inline Poco::UInt64 ZipFileInfo::getCompressedSize() const
{
	return _compressedSize;
}


inline Poco::UInt64 ZipFileInfo::getUncompressedSize() const
{
	return _uncompressedSize;
}


inline const std::string& ZipFileInfo::getFileName() const
{
	return _fileName;
}


inline bool ZipFileInfo::isFile() const
{
	return !isDirectory();
}


inline bool ZipFileInfo::isDirectory() const
{
	// The file name comes from the archive and can be empty.
	return getUncompressedSize() == 0 && !_fileName.empty() && _fileName.back() == '/';
}


inline Poco::UInt16 ZipFileInfo::getFileNameLength() const
{
	return ZipUtil::get16BitValue(_rawInfo, FILENAME_LENGTH_POS);
}


inline Poco::UInt16 ZipFileInfo::getExtraFieldLength() const
{
	return ZipUtil::get16BitValue(_rawInfo, EXTRAFIELD_LENGTH_POS);
}


inline bool ZipFileInfo::hasExtraField() const
{
	return getExtraFieldLength() > 0;
}


inline const std::string& ZipFileInfo::getExtraField() const
{
	return _extraField;
}


inline const std::string& ZipFileInfo::getFileComment() const
{
	return _fileComment;
}


inline Poco::UInt16 ZipFileInfo::getFileCommentLength() const
{
	return ZipUtil::get16BitValue(_rawInfo, FILECOMMENT_LENGTH_POS);
}


inline void ZipFileInfo::getVersionMadeBy(int& major, int& minor) const
{
	major = (_rawInfo[VERSIONMADEBY_POS]/10);
	minor = (_rawInfo[VERSIONMADEBY_POS]%10);
}


inline void ZipFileInfo::getRequiredVersion(int& major, int& minor) const
{
	major = (_rawInfo[VERSION_NEEDED_POS]/10);
	minor = (_rawInfo[VERSION_NEEDED_POS]%10);
}


inline ZipCommon::HostSystem ZipFileInfo::getHostSystem() const
{
	return static_cast<ZipCommon::HostSystem>(_rawInfo[VERSIONMADEBY_POS + 1]);
}


inline Poco::UInt16 ZipFileInfo::getDiskNumberStart() const
{
	return ZipUtil::get16BitValue(_rawInfo, DISKNUMBERSTART_POS);
}


inline ZipCommon::FileType ZipFileInfo::getFileType() const
{
	return static_cast<ZipCommon::FileType>(_rawInfo[INTERNALFILE_ATTR_POS] & 0x01);
}


inline Poco::UInt32 ZipFileInfo::getExternalFileAttributes() const
{
	return ZipUtil::get32BitValue(_rawInfo, EXTERNALFILE_ATTR_POS);
}


inline Poco::UInt16 ZipFileInfo::getUnixMode() const
{
	const ZipCommon::HostSystem hostSystem = getHostSystem();
	if (hostSystem == ZipCommon::HS_UNIX || hostSystem == ZipCommon::HS_OSX)
		return static_cast<Poco::UInt16>(getExternalFileAttributes() >> UNIX_MODE_SHIFT);
	return 0;
}


inline bool ZipFileInfo::isSymbolicLink() const
{
	return (getUnixMode() & UNIX_FILE_TYPE_MASK) == UNIX_SYMBOLIC_LINK_TYPE;
}


inline Poco::UInt32 ZipFileInfo::getHeaderSize() const
{
	return FULLHEADER_SIZE + getFileNameLength() + getExtraFieldLength() + getFileCommentLength();
}


inline bool ZipFileInfo::needsZip64() const
{
	return _localHeaderOffset >= ZipCommon::ZIP64_MAGIC || _compressedSize >= ZipCommon::ZIP64_MAGIC || _uncompressedSize >= ZipCommon::ZIP64_MAGIC;
}


inline void ZipFileInfo::setZip64Data()
{
	if (needsZip64())
	{
		setRequiredVersion(4, 5);
		char data[FULLEXTRA_DATA_SIZE];
		ZipUtil::set16BitValue(ZipCommon::ZIP64_EXTRA_ID, data, EXTRA_DATA_TAG_POS);
		Poco::UInt16 pos = EXTRA_DATA_POS;
		if (_uncompressedSize >= ZipCommon::ZIP64_MAGIC)
		{
			ZipUtil::set64BitValue(_uncompressedSize, data, pos); pos += 8;
		}
		if (_compressedSize >= ZipCommon::ZIP64_MAGIC)
		{
			ZipUtil::set64BitValue(_compressedSize, data, pos); pos += 8;
		}
		if (_localHeaderOffset >= ZipCommon::ZIP64_MAGIC)
		{
			ZipUtil::set64BitValue(_localHeaderOffset, data, pos); pos += 8;
		}
		ZipUtil::set16BitValue(pos - EXTRA_DATA_POS, data, EXTRA_DATA_SIZE_POS);
		_extraField = std::string(data, pos);
		ZipUtil::set16BitValue(pos, _rawInfo, EXTRAFIELD_LENGTH_POS);
	}
}


inline void ZipFileInfo::setCRC(Poco::UInt32 val)
{
	_crc32 = val;
	ZipUtil::set32BitValue(val, _rawInfo, CRC32_POS);
}


inline void ZipFileInfo::setOffset(Poco::UInt64 val)
{
	_localHeaderOffset = val;
	ZipUtil::set32BitValue(val >= ZipCommon::ZIP64_MAGIC ? ZipCommon::ZIP64_MAGIC : static_cast<Poco::UInt32>(val), _rawInfo, RELATIVEOFFSETLOCALHEADER_POS);
}


inline void ZipFileInfo::setCompressedSize(Poco::UInt64 val)
{
	_compressedSize = val;
	ZipUtil::set32BitValue(val >= ZipCommon::ZIP64_MAGIC ? ZipCommon::ZIP64_MAGIC : static_cast<Poco::UInt32>(val), _rawInfo, COMPRESSED_SIZE_POS);
}


inline void ZipFileInfo::setUncompressedSize(Poco::UInt64 val)
{
	_uncompressedSize = val;
	ZipUtil::set32BitValue(val >= ZipCommon::ZIP64_MAGIC ? ZipCommon::ZIP64_MAGIC : static_cast<Poco::UInt32>(val), _rawInfo, UNCOMPRESSED_SIZE_POS);
}


inline void ZipFileInfo::setCompressionMethod(ZipCommon::CompressionMethod cm)
{
	ZipUtil::set16BitValue(static_cast<Poco::UInt16>(cm), _rawInfo, COMPR_METHOD_POS);
}


inline void ZipFileInfo::setCompressionLevel(ZipCommon::CompressionLevel cl)
{
	// bit 1 and 2 indicate the level
	Poco::UInt16 val = static_cast<Poco::UInt16>(cl);
	val <<= 1;
	Poco::UInt16 mask = 0xfff9;
	_rawInfo[GENERAL_PURPOSE_POS] = ((_rawInfo[GENERAL_PURPOSE_POS] & mask) | val);
}


inline void ZipFileInfo::setFileNameLength(Poco::UInt16 size)
{
	ZipUtil::set16BitValue(size, _rawInfo, FILENAME_LENGTH_POS);
}


inline void ZipFileInfo::setHostSystem(ZipCommon::HostSystem hs)
{
	_rawInfo[VERSIONMADEBY_POS + 1] = static_cast<char>(hs);
	_rawInfo[VERSION_NEEDED_POS + 1] = static_cast<char>(hs);
}


inline void ZipFileInfo::setRequiredVersion(int major, int minor)
{
	poco_assert (minor < 10);
	poco_assert (major < 24);
	Poco::UInt8 val = static_cast<unsigned char>(major)*10+static_cast<unsigned char>(minor);
	_rawInfo[VERSIONMADEBY_POS] = static_cast<char>(val);
	_rawInfo[VERSION_NEEDED_POS] = static_cast<char>(val);
}


inline void ZipFileInfo::setLastModifiedAt(const Poco::DateTime& dt)
{
	_lastModifiedAt = dt;
	ZipUtil::setDateTime(dt, _rawInfo, LASTMODFILETIME_POS, LASTMODFILEDATE_POS);
}


inline void ZipFileInfo::setEncryption(bool val)
{
	if (val)
		_rawInfo[GENERAL_PURPOSE_POS] |= 0x01;
	else
		_rawInfo[GENERAL_PURPOSE_POS] &= 0xfe;
}


inline void ZipFileInfo::setFileName(const std::string& str)
{
	_fileName = str;
	setFileNameLength(static_cast<Poco::UInt16>(str.size()));
}


inline void ZipFileInfo::setExternalFileAttributes(Poco::UInt32 attrs)
{
	ZipUtil::set32BitValue(attrs, _rawInfo, EXTERNALFILE_ATTR_POS);
}


} // namespace Poco::Zip


#endif // Zip_ZipFileInfo_INCLUDED
