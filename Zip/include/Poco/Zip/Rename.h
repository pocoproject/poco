//
// Rename.h
//
// Library: Zip
// Package: Manipulation
// Module:  Rename
//
// Definition of the Rename class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Zip_Rename_INCLUDED
#define Zip_Rename_INCLUDED


#include "Poco/Zip/Zip.h"
#include "Poco/Zip/ZipOperation.h"
#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Zip/ZipFileInfo.h"
#include <optional>


namespace Poco::Zip {


class Zip_API Rename: public ZipOperation
	/// Renames an existing Zip Entry
{
public:
	Rename(const ZipLocalFileHeader& hdr, const std::string& newZipEntryName);
		/// Creates the Rename.

	Rename(const ZipLocalFileHeader& hdr, const ZipFileInfo& info, const std::string& newZipEntryName);
		/// Creates the Rename. The renamed entry gets the
		/// attributes and extra fields of the directory entry info.

	void execute(Compress& c, std::istream& input) override;
		/// Performs the rename operation.
		/// Throws a ZipException if the entry has a data descriptor and the header was copied
		/// in a ParseCallback, before the descriptor was read.

private:
	const ZipLocalFileHeader _hdr;
	const std::optional<ZipFileInfo> _info;
	const std::string _newZipEntryName;
};


} // namespace Poco::Zip


#endif // Zip_Rename_INCLUDED
