//
// ZipArchiveInfo.h
//
// Library: Zip
// Package: Zip
// Module:  ZipArchiveInfo
//
// Definition of the ZipArchiveInfo class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Zip_ZipArchiveInfo_INCLUDED
#define Zip_ZipArchiveInfo_INCLUDED


#include "Poco/Zip/Zip.h"
#include "Poco/Zip/ZipCommon.h"
#include "Poco/Zip/ZipUtil.h"


namespace Poco::Zip {


class Zip_API ZipArchiveInfo
	/// A ZipArchiveInfo stores central directory info
{
public:
	static constexpr char HEADER[ZipCommon::HEADER_SIZE] = {'\x50', '\x4b', '\x05', '\x06'};

	ZipArchiveInfo();
		/// Default constructor, everything set to zero or empty

	ZipArchiveInfo(std::istream& in, bool assumeHeaderRead);
		/// Creates the ZipArchiveInfo by parsing the input stream.
		/// If assumeHeaderRead is true we assume that the first 4 bytes were already read outside.

	~ZipArchiveInfo();
		/// Destroys the ZipArchiveInfo.

	[[nodiscard]] Poco::UInt16 getDiskNumber() const;
		/// Get the number of the disk where this header can be found

	[[nodiscard]] Poco::UInt16 getFirstDiskForDirectoryHeader() const;
		/// Returns the number of the disk that contains the start of the directory header

	[[nodiscard]] Poco::UInt16 getNumberOfEntries() const;
		/// Returns the number of entries on this disk

	[[nodiscard]] Poco::UInt16 getTotalNumberOfEntries() const;
		/// Returns the total number of entries on all disks

	[[nodiscard]] Poco::UInt32 getCentralDirectorySize() const;
		/// Returns the size of the central directory in bytes

	[[nodiscard]] std::streamoff getHeaderOffset() const;
		/// Returns the offset of the header in relation to the begin of this disk

	[[nodiscard]] const std::string& getZipComment() const;
		/// Returns the (optional) Zip Comment

	void setZipComment(const std::string& comment);
		/// Sets the optional Zip comment.

	void setNumberOfEntries(Poco::UInt16 val);
		/// Sets the number of entries on this disk

	void setTotalNumberOfEntries(Poco::UInt16 val);
		/// Sets the total number of entries on all disks

	void setCentralDirectorySize(Poco::UInt32 val);
		/// Sets the size of the central directory in bytes

	void setCentralDirectoryOffset(Poco::UInt32 val);
		/// Sets the offset of the central directory from beginning of first disk

	void setHeaderOffset(std::streamoff val);
		/// Sets the offset of the header in relation to the begin of this disk

	[[nodiscard]] std::string createHeader() const;
		/// Creates a header

private:
	void parse(std::istream& inp, bool assumeHeaderRead);

	[[nodiscard]] Poco::UInt16 getZipCommentSize() const;

private:
	static constexpr int HEADER_POS = 0;
	static constexpr int NUMBEROFTHISDISK_POS = HEADER_POS + ZipCommon::HEADER_SIZE;
	static constexpr int NUMBEROFTHISDISK_SIZE = 2;
	static constexpr int NUMBEROFCENTRALDIRDISK_POS = NUMBEROFTHISDISK_POS + NUMBEROFTHISDISK_SIZE;
	static constexpr int NUMBEROFCENTRALDIRDISK_SIZE = 2;
	static constexpr int NUMENTRIESTHISDISK_POS = NUMBEROFCENTRALDIRDISK_POS + NUMBEROFCENTRALDIRDISK_SIZE;
	static constexpr int NUMENTRIESTHISDISK_SIZE = 2;
	static constexpr int TOTALNUMENTRIES_POS = NUMENTRIESTHISDISK_POS + NUMENTRIESTHISDISK_SIZE;
	static constexpr int TOTALNUMENTRIES_SIZE = 2;
	static constexpr int CENTRALDIRSIZE_POS = TOTALNUMENTRIES_POS + TOTALNUMENTRIES_SIZE;
	static constexpr int CENTRALDIRSIZE_SIZE = 4;
	static constexpr int CENTRALDIRSTARTOFFSET_POS = CENTRALDIRSIZE_POS + CENTRALDIRSIZE_SIZE;
	static constexpr int CENTRALDIRSTARTOFFSET_SIZE = 4;
	static constexpr int ZIPCOMMENT_LENGTH_POS = CENTRALDIRSTARTOFFSET_POS + CENTRALDIRSTARTOFFSET_SIZE;
	static constexpr int ZIPCOMMENT_LENGTH_SIZE = 2;
	static constexpr int FULLHEADER_SIZE = 22;

	char           _rawInfo[FULLHEADER_SIZE] = {};
	std::streamoff _startPos;
	std::string    _comment;
};


class Zip_API ZipArchiveInfo64
	/// A ZipArchiveInfo64 stores central directory info
{
public:
	static constexpr char HEADER[ZipCommon::HEADER_SIZE]         = {'\x50', '\x4b', '\x06', '\x06'};
	static constexpr char LOCATOR_HEADER[ZipCommon::HEADER_SIZE] = {'\x50', '\x4b', '\x06', '\x07'};

	ZipArchiveInfo64();
		/// Default constructor, everything set to zero or empty

	ZipArchiveInfo64(std::istream& in, bool assumeHeaderRead);
		/// Creates the ZipArchiveInfo64 by parsing the input stream.
		/// If assumeHeaderRead is true we assume that the first 4 bytes were already read outside.

	~ZipArchiveInfo64();
		/// Destroys the ZipArchiveInfo64.

	[[nodiscard]] Poco::UInt16 getVersionMadeBy() const;
		/// The ZIP version used to create the file

	[[nodiscard]] Poco::UInt16 getRequiredVersion() const;
		/// The minimum version required to extract the data

	[[nodiscard]] Poco::UInt32 getDiskNumber() const;
		/// Get the number of the disk where this header can be found

	[[nodiscard]] Poco::UInt32 getFirstDiskForDirectoryHeader() const;
		/// Returns the number of the disk that contains the start of the directory header

	[[nodiscard]] Poco::UInt64 getNumberOfEntries() const;
		/// Returns the number of entries on this disk

	[[nodiscard]] Poco::UInt64 getTotalNumberOfEntries() const;
		/// Returns the total number of entries on all disks

	[[nodiscard]] Poco::UInt64 getCentralDirectorySize() const;
		/// Returns the size of the central directory in bytes

	[[nodiscard]] std::streamoff getCentralDirectoryOffset() const;
		/// Returns the offset of the central directory from beginning of first disk

	[[nodiscard]] std::streamoff getHeaderOffset() const;
		/// Returns the offset of the header in relation to the begin of this disk

	void setNumberOfEntries(Poco::UInt64 val);
		/// Sets the number of entries on this disk

	void setTotalNumberOfEntries(Poco::UInt64 val);
		/// Sets the total number of entries on all disks

	void setCentralDirectorySize(Poco::UInt64 val);
		/// Set the size of the central directory in bytes

	void setCentralDirectoryOffset(Poco::UInt64 val);
		/// Returns the offset of the central directory from beginning of first disk

	void setHeaderOffset(std::streamoff val);
		/// Sets the offset of the header in relation to the begin of this disk

	void setTotalNumberOfDisks(Poco::UInt32 val);
		/// Sets the offset of the central directory from beginning of first disk

	[[nodiscard]] std::string createHeader() const;
		/// Creates a header

private:
	void parse(std::istream& inp, bool assumeHeaderRead);
	void setRequiredVersion(int major, int minor);

private:
	static constexpr int HEADER_POS = 0;
	static constexpr int RECORDSIZE_POS = HEADER_POS + ZipCommon::HEADER_SIZE;
	static constexpr int RECORDSIZE_SIZE = 8;
	static constexpr int VERSIONMADEBY_POS = RECORDSIZE_POS + RECORDSIZE_SIZE;
	static constexpr int VERSIONMADEBY_SIZE = 2;
	static constexpr int VERSION_NEEDED_POS = VERSIONMADEBY_POS + VERSIONMADEBY_SIZE;
	static constexpr int VERSION_NEEDED_SIZE = 2;
	static constexpr int NUMBEROFTHISDISK_POS = VERSION_NEEDED_POS + VERSION_NEEDED_SIZE;
	static constexpr int NUMBEROFTHISDISK_SIZE = 4;
	static constexpr int NUMBEROFCENTRALDIRDISK_POS = NUMBEROFTHISDISK_POS + NUMBEROFTHISDISK_SIZE;
	static constexpr int NUMBEROFCENTRALDIRDISK_SIZE = 4;
	static constexpr int NUMENTRIESTHISDISK_POS = NUMBEROFCENTRALDIRDISK_POS + NUMBEROFCENTRALDIRDISK_SIZE;
	static constexpr int NUMENTRIESTHISDISK_SIZE = 8;
	static constexpr int TOTALNUMENTRIES_POS = NUMENTRIESTHISDISK_POS + NUMENTRIESTHISDISK_SIZE;
	static constexpr int TOTALNUMENTRIES_SIZE = 8;
	static constexpr int CENTRALDIRSIZE_POS = TOTALNUMENTRIES_POS + TOTALNUMENTRIES_SIZE;
	static constexpr int CENTRALDIRSIZE_SIZE = 8;
	static constexpr int CENTRALDIRSTARTOFFSET_POS = CENTRALDIRSIZE_POS + CENTRALDIRSIZE_SIZE;
	static constexpr int CENTRALDIRSTARTOFFSET_SIZE = 8;
	static constexpr int FULL_HEADER_SIZE = 56;

	static constexpr int LOCATOR_HEADER_POS = 0;
	static constexpr int NUMBEROFENDOFCENTRALDIRDISK_POS = LOCATOR_HEADER_POS + ZipCommon::HEADER_SIZE;
	static constexpr int NUMBEROFENDOFCENTRALDIRDISK_SIZE = 4;
	static constexpr int ENDOFCENTRALDIROFFSET_POS = NUMBEROFENDOFCENTRALDIRDISK_POS + NUMBEROFENDOFCENTRALDIRDISK_SIZE;
	static constexpr int ENDOFCENTRALDIROFFSET_SIZE = 8;
	static constexpr int TOTALNUMBEROFENDDISKS_POS = ENDOFCENTRALDIROFFSET_POS + ENDOFCENTRALDIROFFSET_SIZE;
	static constexpr int TOTALNUMBEROFENDDISKS_SIZE = 4;

	static constexpr int FULL_LOCATOR_SIZE = 20;

	char           _rawInfo[FULL_HEADER_SIZE] = {};
	std::string     _extraField;
	char            _locInfo[FULL_LOCATOR_SIZE];
	std::streamoff _startPos;
};


//
// inlines
//

inline Poco::UInt16 ZipArchiveInfo64::getVersionMadeBy() const
{
	return ZipUtil::get16BitValue(_rawInfo, VERSIONMADEBY_POS);
}

inline Poco::UInt16 ZipArchiveInfo64::getRequiredVersion() const
{
	return ZipUtil::get16BitValue(_rawInfo, VERSION_NEEDED_POS);
}

inline Poco::UInt16 ZipArchiveInfo::getDiskNumber() const
{
	return ZipUtil::get16BitValue(_rawInfo, NUMBEROFTHISDISK_POS);
}


inline Poco::UInt16 ZipArchiveInfo::getFirstDiskForDirectoryHeader() const
{
	return ZipUtil::get16BitValue(_rawInfo, NUMBEROFCENTRALDIRDISK_POS);
}


inline Poco::UInt16 ZipArchiveInfo::getNumberOfEntries() const
{
	return ZipUtil::get16BitValue(_rawInfo, NUMENTRIESTHISDISK_POS);
}


inline Poco::UInt16 ZipArchiveInfo::getTotalNumberOfEntries() const
{
	return ZipUtil::get16BitValue(_rawInfo, TOTALNUMENTRIES_POS);
}


inline Poco::UInt32 ZipArchiveInfo::getCentralDirectorySize() const
{
	return ZipUtil::get32BitValue(_rawInfo, CENTRALDIRSIZE_POS);
}


inline std::streamoff ZipArchiveInfo::getHeaderOffset() const
{
	return _startPos;
}


inline Poco::UInt16 ZipArchiveInfo::getZipCommentSize() const
{
	return ZipUtil::get16BitValue(_rawInfo, ZIPCOMMENT_LENGTH_POS);
}


inline const std::string& ZipArchiveInfo::getZipComment() const
{
	return _comment;
}


inline void ZipArchiveInfo::setNumberOfEntries(Poco::UInt16 val)
{
	ZipUtil::set16BitValue(val, _rawInfo, NUMENTRIESTHISDISK_POS);
}


inline void ZipArchiveInfo::setTotalNumberOfEntries(Poco::UInt16 val)
{
	ZipUtil::set16BitValue(val, _rawInfo, TOTALNUMENTRIES_POS);
}


inline void ZipArchiveInfo::setCentralDirectorySize(Poco::UInt32 val)
{
	ZipUtil::set32BitValue(val, _rawInfo, CENTRALDIRSIZE_POS);
}


inline void ZipArchiveInfo::setCentralDirectoryOffset(Poco::UInt32 val)
{
	ZipUtil::set32BitValue(val, _rawInfo, CENTRALDIRSTARTOFFSET_POS);
}

inline void ZipArchiveInfo::setHeaderOffset(std::streamoff val)
{
	_startPos = val;
}


inline Poco::UInt32 ZipArchiveInfo64::getDiskNumber() const
{
	return ZipUtil::get32BitValue(_rawInfo, NUMBEROFTHISDISK_POS);
}


inline Poco::UInt32 ZipArchiveInfo64::getFirstDiskForDirectoryHeader() const
{
	return ZipUtil::get32BitValue(_rawInfo, NUMBEROFCENTRALDIRDISK_POS);
}


inline Poco::UInt64 ZipArchiveInfo64::getNumberOfEntries() const
{
	return ZipUtil::get64BitValue(_rawInfo, NUMENTRIESTHISDISK_POS);
}


inline Poco::UInt64 ZipArchiveInfo64::getTotalNumberOfEntries() const
{
	return ZipUtil::get64BitValue(_rawInfo, TOTALNUMENTRIES_POS);
}


inline Poco::UInt64 ZipArchiveInfo64::getCentralDirectorySize() const
{
	return ZipUtil::get64BitValue(_rawInfo, CENTRALDIRSIZE_POS);
}


inline std::streamoff ZipArchiveInfo64::getCentralDirectoryOffset() const
{
	return _startPos;
}


inline std::streamoff ZipArchiveInfo64::getHeaderOffset() const
{
	return _startPos;
}


inline void ZipArchiveInfo64::setRequiredVersion(int major, int minor)
{
	poco_assert (minor < 10);
	poco_assert (major < 24);
	Poco::UInt8 val = static_cast<unsigned char>(major)*10+static_cast<unsigned char>(minor);
	_rawInfo[VERSIONMADEBY_POS] = static_cast<char>(val);
	_rawInfo[VERSION_NEEDED_POS] = static_cast<char>(val);
}


inline void ZipArchiveInfo64::setNumberOfEntries(Poco::UInt64 val)
{
	ZipUtil::set64BitValue(val, _rawInfo, NUMENTRIESTHISDISK_POS);
}


inline void ZipArchiveInfo64::setTotalNumberOfEntries(Poco::UInt64 val)
{
	ZipUtil::set64BitValue(val, _rawInfo, TOTALNUMENTRIES_POS);
}


inline void ZipArchiveInfo64::setCentralDirectorySize(Poco::UInt64 val)
{
	ZipUtil::set64BitValue(val, _rawInfo, CENTRALDIRSIZE_POS);
}


inline void ZipArchiveInfo64::setCentralDirectoryOffset(Poco::UInt64 val)
{
	ZipUtil::set64BitValue(val, _rawInfo, CENTRALDIRSTARTOFFSET_POS);
}


inline void ZipArchiveInfo64::setHeaderOffset(std::streamoff val)
{
	_startPos = val;
	ZipUtil::set64BitValue(val, _locInfo, ENDOFCENTRALDIROFFSET_POS);
}


inline void ZipArchiveInfo64::setTotalNumberOfDisks(Poco::UInt32 val)
{
	ZipUtil::set32BitValue(val, _locInfo, TOTALNUMBEROFENDDISKS_POS);
}


} // namespace Poco::Zip


#endif // Zip_ZipArchiveInfo_INCLUDED
