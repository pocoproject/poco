//
// WriteFile.h
//
// Definition of the writeFile() test helper.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef WriteFile_INCLUDED
#define WriteFile_INCLUDED


#include "Poco/FileStream.h"
#include <ios>
#include <string>


inline void writeFile(const std::string& path, const std::string& content)
	/// Writes content to the file.
{
	Poco::FileOutputStream ostr(path);
	ostr.write(content.data(), static_cast<std::streamsize>(content.size()));
	ostr.close();
}


#endif // WriteFile_INCLUDED
