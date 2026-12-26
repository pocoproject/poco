//
// Replace.h
//
// Library: Zip
// Package: Manipulation
// Module:  Replace
//
// Definition of the Replace class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Zip_Replace_INCLUDED
#define Zip_Replace_INCLUDED


#include "Poco/Zip/Zip.h"
#include "Poco/Zip/ZipCommon.h"
#include "Poco/Zip/ZipOperation.h"
#include <string>


namespace Poco::Zip {


class ZipLocalFileHeader;


class Zip_API Replace: public ZipOperation
	/// Operation Replace replaces the content of an existing entry with a new one
{
public:
	Replace(const ZipLocalFileHeader& hdr, const std::string& localPath);
		/// Creates the Replace.

	void execute(Compress& c, std::istream& input) override;
		/// Performs the replace operation

private:
	const std::string _zipPath;
	const std::string _localPath;
	const ZipCommon::CompressionMethod _cm;
	const ZipCommon::CompressionLevel _cl;
};


} // namespace Poco::Zip


#endif // Zip_Replace_INCLUDED
