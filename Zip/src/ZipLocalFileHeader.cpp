//
// ZipLocalFileHeader.cpp
//
// Library: Zip
// Package: Zip
// Module:  ZipLocalFileHeader
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier: BSL-1.0
//


#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Zip/ZipDataInfo.h"
#include "Poco/Zip/ParseCallback.h"
#include "Poco/Zip/ZipException.h"
#include "Poco/Buffer.h"
#include "Poco/Exception.h"
#include "Poco/File.h"
#include "Poco/Format.h"
#include <cstring>
#include <ios>
#include <limits>
#include <utility>


namespace Poco::Zip {


ZipLocalFileHeader::ZipLocalFileHeader(const Poco::Path& fileName,
    const Poco::DateTime& lastModifiedAt,
    ZipCommon::CompressionMethod cm,
    ZipCommon::CompressionLevel cl,
    bool forceZip64):
    _forceZip64(forceZip64),
    _rawHeader(),
    _startPos(-1),
    _endPos(-1),
    _fileName(),
    _lastModifiedAt(),
    _extraField(),
    _crc32(0),
    _compressedSize(0),
    _uncompressedSize(0)
{
    std::memcpy(_rawHeader, HEADER, ZipCommon::HEADER_SIZE);
    std::memset(_rawHeader+ZipCommon::HEADER_SIZE, 0, static_cast<std::size_t>(FULLHEADER_SIZE) - ZipCommon::HEADER_SIZE);
    setHostSystem(ZipCommon::HS_FAT);
    setEncryption(false);
    setExtraFieldSize(0);
    setLastModifiedAt(lastModifiedAt);
    init(fileName, cm, cl);
}


ZipLocalFileHeader::ZipLocalFileHeader(std::istream& inp, bool assumeHeaderRead, ParseCallback& callback):
    _forceZip64(false),
    _rawHeader(),
    _startPos(inp.tellg()),
    _endPos(-1),
    _fileName(),
    _lastModifiedAt(),
    _extraField(),
    _crc32(0),
    _compressedSize(0),
    _uncompressedSize(0)
{
    poco_assert_dbg( (EXTRA_FIELD_POS+EXTRA_FIELD_LENGTH) == FULLHEADER_SIZE);

    if (assumeHeaderRead)
        _startPos -= ZipCommon::HEADER_SIZE;

    parse(inp, assumeHeaderRead);

    bool ok = callback.handleZipEntry(inp, *this);

    // The stream is repositioned only if it can report its position (_startPos is not negative) and the
    // callback has not read past its end, which it does if the entry data is truncated.
    const bool reposition = _startPos >= 0 && inp.good();
    if (searchCRCAndSizesAfterData())
    {
        bool atDataDescriptor = ok;
        if (!ok && reposition)
        {
            // A declined entry may have left the stream anywhere in its data: search its data descriptor from the start.
            // If there is none before the end of the stream, the parse ends there.
            inp.seekg(getDataStartPos(), std::ios::beg);
            if (!inp.good()) throw Poco::IOException("Failed to seek on input stream");
            ZipUtil::syncDataDescriptor(inp, _forceZip64);
            atDataDescriptor = inp.good();
        }
        if (atDataDescriptor)
        {
            char header[ZipCommon::HEADER_SIZE]={'\x00', '\x00', '\x00', '\x00'};
            inp.read(header, ZipCommon::HEADER_SIZE);
            if (inp.gcount() != ZipCommon::HEADER_SIZE)
                throw Poco::IOException("Failed to read data info header");
            if (_forceZip64)
            {
                ZipDataInfo64 nfo(inp, true);
                if (!nfo.isValid())
                    throw Poco::IOException("Failed to read data info header");
                setCRC(nfo.getCRC32());
                setCompressedSize(nfo.getCompressedSize());
                setUncompressedSize(nfo.getUncompressedSize());
                ZipUtil::verifySizeOrOffset(_compressedSize, "Compressed size out of range", _fileName);
                ZipUtil::verifySizeOrOffset(_uncompressedSize, "Uncompressed size out of range", _fileName);
            }
            else
            {
                ZipDataInfo nfo(inp, true);
                if (!nfo.isValid())
                    throw Poco::IOException("Failed to read data info header");
                setCRC(nfo.getCRC32());
                setCompressedSize(nfo.getCompressedSize());
                setUncompressedSize(nfo.getUncompressedSize());
            }
        }
        else if (!reposition)
        {
            // A declined entry may have a data descriptor after its data, so the next record is searched for.
            ZipUtil::sync(inp);
        }
    }
    else if (reposition)
    {
        // The callback may have read less than the data of the entry, or nothing. If the data runs past the
        // end of the stream, the seek fails or the next read finds the end, and the parse ends there.
        const std::streamoff dataEnd = getDataEndPos();
        if (inp.tellg() != dataEnd)
            inp.seekg(dataEnd, std::ios::beg);
    }
    else if (!ok)
    {
        ZipUtil::sync(inp);
    }
    _endPos = _startPos + getHeaderSize() + _compressedSize; // exclude the data block!
}


ZipLocalFileHeader::~ZipLocalFileHeader()
{
}


void ZipLocalFileHeader::parse(std::istream& inp, bool assumeHeaderRead)
{
    if (!assumeHeaderRead)
    {
        inp.read(_rawHeader, ZipCommon::HEADER_SIZE);
		if (inp.gcount() != ZipCommon::HEADER_SIZE)
			throw Poco::IOException("Failed to read local file header");
		if (std::memcmp(_rawHeader, HEADER, ZipCommon::HEADER_SIZE) != 0)
			throw Poco::DataFormatException("Bad local file header");
    }
    else
    {
        std::memcpy(_rawHeader, HEADER, ZipCommon::HEADER_SIZE);
    }

    // read the rest of the header
    inp.read(_rawHeader + ZipCommon::HEADER_SIZE, static_cast<std::streamsize>(FULLHEADER_SIZE) - ZipCommon::HEADER_SIZE);
    if (inp.gcount() != static_cast<std::streamsize>(FULLHEADER_SIZE) - ZipCommon::HEADER_SIZE)
        throw Poco::IOException("Failed to read local file header");
    const int hostSystem = static_cast<unsigned char>(_rawHeader[VERSION_POS + 1]);
    if (hostSystem >= static_cast<int>(ZipCommon::HS_UNUSED))
        throw ZipException(Poco::format("Unsupported host system (%d)", hostSystem));
    const int version = static_cast<unsigned char>(_rawHeader[VERSION_POS]);
    if (version / 10 > 4) // ZIP64 needs version 4.5
        throw ZipException(Poco::format("Unsupported version needed to extract (%d.%d)", version / 10, version % 10));
    // Note: compression method is not validated here to allow parsing archives with
    // unsupported methods (BZIP2, LZMA, etc.). Validation happens at decompression time.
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

    if (!searchCRCAndSizesAfterData())
    {
        _crc32 = getCRCFromHeader();
        _compressedSize = getCompressedSizeFromHeader();
        _uncompressedSize = getUncompressedSizeFromHeader();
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
					_forceZip64 = true;
					char* field = ptr;
					Poco::UInt16 remaining = size;
					if (remaining >= ZipCommon::ZIP64_VALUE_SIZE && getUncompressedSizeFromHeader() == ZipCommon::ZIP64_MAGIC)
					{
						setUncompressedSize(ZipUtil::get64BitValue(field, 0));
						field += ZipCommon::ZIP64_VALUE_SIZE;
						remaining -= ZipCommon::ZIP64_VALUE_SIZE;
					}
					if (remaining >= ZipCommon::ZIP64_VALUE_SIZE && getCompressedSizeFromHeader() == ZipCommon::ZIP64_MAGIC)
					{
						setCompressedSize(ZipUtil::get64BitValue(field, 0));
					}
				}
				ptr += size;
			}
        }
    }
    ZipUtil::verifySizeOrOffset(_compressedSize, "Compressed size out of range", _fileName);
    ZipUtil::verifySizeOrOffset(_uncompressedSize, "Uncompressed size out of range", _fileName);
}


bool ZipLocalFileHeader::searchCRCAndSizesAfterData() const
{
	// Check bit 3 of general purpose flags for all compression methods.
	// This flag indicates that CRC-32 and sizes are in a data descriptor
	// after the compressed data, not in the local file header.
	return ((ZipUtil::get16BitValue(_rawHeader, GENERAL_PURPOSE_POS) & 0x0008) != 0);
}


void ZipLocalFileHeader::setFileName(const std::string& fileName, bool isDirectory)
{
    poco_assert (!fileName.empty());
    Poco::Path aPath(fileName);

    if (isDirectory)
    {
        aPath.makeDirectory();
        setCRC(0);
        setCompressedSize(0);
        setUncompressedSize(0);
        setCompressionMethod(ZipCommon::CM_STORE);
        setCompressionLevel(ZipCommon::CL_NORMAL);
    }
    else
    {
        aPath.makeFile();
    }
    _fileName = aPath.toString(Poco::Path::PATH_UNIX);
    if (_fileName[0] == '/')
        _fileName = _fileName.substr(1);
    if (isDirectory)
    {
        poco_assert_dbg (_fileName[_fileName.size()-1] == '/');
    }
    setFileNameLength(static_cast<Poco::UInt16>(_fileName.size()));
}


void ZipLocalFileHeader::init(const Poco::Path& fName, ZipCommon::CompressionMethod cm, ZipCommon::CompressionLevel cl)
{
    poco_assert (_fileName.empty());
    setSearchCRCAndSizesAfterData(false);
    Poco::Path fileName(fName);
    fileName.setDevice(""); // clear device!
    setFileName(fileName.toString(Poco::Path::PATH_UNIX), fileName.isDirectory());
    setRequiredVersion(2, 0);
    if (fileName.isFile())
    {
        setCompressionMethod(cm);
        setCompressionLevel(cl);
    }
    else
        setCompressionMethod(ZipCommon::CM_STORE);

    if (needsZip64())
        setZip64Data();

    _rawHeader[GENERAL_PURPOSE_POS+1] |= 0x08; // Set "language encoding flag" to indicate that filenames and paths are in UTF-8.
}


void ZipLocalFileHeader::setZip64Data()
{
	char data[FULLEXTRA_DATA_SIZE];
	ZipUtil::set16BitValue(ZipCommon::ZIP64_EXTRA_ID, data, EXTRA_DATA_TAG_POS);
	Poco::UInt16 pos = EXTRA_DATA_POS;
	ZipUtil::set64BitValue(_uncompressedSize, data, pos); pos += EXTRA_DATA_UNCOMPRESSED_SIZE_SIZE;
	ZipUtil::set64BitValue(_compressedSize, data, pos); pos += EXTRA_DATA_COMPRESSED_SIZE_SIZE;
	ZipUtil::set16BitValue(pos - EXTRA_DATA_POS, data, EXTRA_DATA_SIZE_POS);
	const std::string zip64Field(data, pos);

	// Bytes after the last complete field are kept as they are.
	std::string extraField;
	bool hasZip64Field = false;
	std::string::size_type fieldPos = 0;
	while (_extraField.size() - fieldPos >= ZipCommon::EXTRA_FIELD_HEADER_SIZE)
	{
		const char* pField = _extraField.data() + fieldPos;
		const std::string::size_type fieldSize = ZipCommon::EXTRA_FIELD_HEADER_SIZE + ZipUtil::get16BitValue(pField, EXTRA_DATA_SIZE_POS);
		if (fieldSize > _extraField.size() - fieldPos) break;
		if (ZipUtil::get16BitValue(pField, EXTRA_DATA_TAG_POS) != ZipCommon::ZIP64_EXTRA_ID)
		{
			extraField.append(pField, fieldSize);
		}
		else if (!hasZip64Field)
		{
			extraField.append(zip64Field);
			hasZip64Field = true;
		}
		fieldPos += fieldSize;
	}
	if (!hasZip64Field) extraField.append(zip64Field);
	extraField.append(_extraField, fieldPos);
	if (extraField.size() > std::numeric_limits<Poco::UInt16>::max())
		throw ZipException("Extra field too long to add the ZIP64 extra field", _fileName);

	setRequiredVersion(4, 5);
	ZipUtil::set32BitValue(ZipCommon::ZIP64_MAGIC, _rawHeader, UNCOMPRESSED_SIZE_POS);
	ZipUtil::set32BitValue(ZipCommon::ZIP64_MAGIC, _rawHeader, COMPRESSED_SIZE_POS);
	_extraField = std::move(extraField);
	setExtraFieldSize(static_cast<Poco::UInt16>(_extraField.size()));
}


std::string ZipLocalFileHeader::createHeader() const
{
    std::string result(_rawHeader, FULLHEADER_SIZE);
    result.append(_fileName);
    result.append(_extraField);
    return result;
}


} // namespace Poco::Zip
