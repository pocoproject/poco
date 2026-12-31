//
// PartStore.cpp
//
// Library: Net
// Package: Messages
// Module:  PartStore
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/PartStore.h"
#include "Poco/TemporaryFile.h"
#include "Poco/File.h"
#include "Poco/Exception.h"


namespace Poco::Net {


//
// PartStore
//


PartStore::PartStore(const std::string& mediaType): PartSource(mediaType)
{
}


PartStore::~PartStore() = default;


//
// FilePartStore
//


namespace
{
	std::string createPartFile()
		/// Creates an empty file in the scratch directory of the system that only
		/// the owner of the process can read and write, and returns its path.
		///
		/// TemporaryFile::tempName() only makes a name up. Opening that name
		/// leaves the part readable by every user of the system, and writes
		/// through a file or a symbolic link that is already there.
	{
		constexpr int MAX_ATTEMPTS = 10;
		for (int attempt = 0; attempt < MAX_ATTEMPTS; ++attempt)
		{
			const std::string path = TemporaryFile::tempName();
			// Creates the file exclusively, so a name that is taken is refused.
			if (File(path).createFile(true)) return path;
		}
		throw Poco::CreateFileException("Cannot create a temporary file for a message part");
	}
} // namespace


FilePartStore::FilePartStore(const std::string& content, const std::string& mediaType, const std::string& filename):
	PartStore(mediaType),
	_filename(filename),
	_path(createPartFile()),
	_fstr(_path)
{
	_fstr << content << std::flush;
	_fstr.seekg(0, std::ios::beg);
}


FilePartStore::~FilePartStore()
{
	try
	{
		_fstr.close();
		File(_path).remove();
	}
	catch (...)
	{
	}
}


std::istream& FilePartStore::stream()
{
	return _fstr;
}


const std::string& FilePartStore::filename() const
{
	return _filename;
}


const std::string& FilePartStore::path() const
{
	return _path;
}


} // namespace Poco::Net
