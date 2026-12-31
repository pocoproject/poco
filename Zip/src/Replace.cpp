//
// Replace.cpp
//
// Library: Zip
// Package: Manipulation
// Module:  Replace
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Zip/Replace.h"
#include "Poco/Zip/Compress.h"
#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Zip/ZipUtil.h"
#include "Poco/Path.h"


namespace Poco::Zip {


Replace::Replace(const ZipLocalFileHeader& hdr, const std::string& localPath):
	_zipPath(hdr.getFileName()),
	_localPath(localPath),
	_cm(hdr.getCompressionMethod()),
	_cl(hdr.getCompressionLevel())
{
}


void Replace::execute(Compress& c, std::istream&)
{
	c.addFileEntry(Poco::Path(_localPath), Poco::Path(ZipUtil::validZipEntryFileName(_zipPath)), _cm, _cl, false);
}


} // namespace Poco::Zip
