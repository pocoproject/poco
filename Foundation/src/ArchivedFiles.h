//
// ArchivedFiles.h
//
// Library: Foundation
// Package: Logging
// Module:  FileChannel
//
// Declaration of the listArchivedFiles() function.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Foundation_ArchivedFiles_INCLUDED
#define Foundation_ArchivedFiles_INCLUDED


#include "Poco/Foundation.h"
#include "Poco/File.h"
#include <string>
#include <vector>


namespace Poco {


void listArchivedFiles(const std::string& path, std::vector<File>& files);
	/// Appends the files named <path>.* to files.


} // namespace Poco


#endif // Foundation_ArchivedFiles_INCLUDED
