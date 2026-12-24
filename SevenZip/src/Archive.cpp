//
// Archive.cpp
//
// Library: SevenZip
// Package: SevenZip
// Module:  Archive
//
// Definition of the Archive class.
//
// Copyright (c) 2014, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/SevenZip/Archive.h"
#include "Poco/TextConverter.h"
#include "Poco/UTF8Encoding.h"
#include "Poco/UTF16Encoding.h"
#include "Poco/UnicodeConverter.h"
#include "Poco/FileStream.h"
#include "Poco/File.h"
#include "Poco/Path.h"
#include "Poco/Mutex.h"
#include "Poco/Exception.h"
#include "Poco/StringTokenizer.h"
#include <algorithm>
#include "7z.h"
#include "7zAlloc.h"
#include "7zCrc.h"
#include "7zFile.h"


namespace Poco::SevenZip {


namespace
{
	// Poco::Path copies a ".." into the built path verbatim, so it is resolved
	// by the file system, not by Poco::Path. The name is therefore checked as a
	// raw string with both '/' and '\' as separators, since Windows honours
	// either, and components that Windows canonicalizes to ".." by stripping
	// trailing dots and spaces are rejected as well.
	bool isSafeEntryPath(const std::string& entryPath)
	{
		if (entryPath.empty()) return false;

		try
		{
			if (Poco::Path(entryPath, Poco::Path::PATH_UNIX).isAbsolute() ||
				Poco::Path(entryPath, Poco::Path::PATH_WINDOWS).isAbsolute())
				return false;
		}
		catch (const Poco::PathSyntaxException&)
		{
			return false;
		}

		const Poco::StringTokenizer components(entryPath, "/\\", Poco::StringTokenizer::TOK_IGNORE_EMPTY);
		for (const auto& component: components)
		{
			if (component.find_first_not_of(". ") == std::string::npos &&
				std::count(component.begin(), component.end(), '.') > 1)
				return false;
		}
		return true;
	}


	// Second layer behind isSafeEntryPath(). baseDir is a directory path, so the
	// prefix compare includes the trailing separator and "/tmp/dest-evil" cannot
	// match base "/tmp/dest/".
	bool isContainedIn(const Poco::Path& baseDir, const Poco::Path& target)
	{
		const std::string base(baseDir.toString());
		const std::string resolved(Poco::Path(target.toString(), Poco::Path::PATH_NATIVE).toString());
		return resolved.size() >= base.size() && resolved.compare(0, base.size(), base) == 0;
	}
}


class ArchiveImpl
{
public:
	explicit ArchiveImpl(const std::string& path):
		_path(path)
	{
		initialize();
		open();
	}

	~ArchiveImpl()
	{
		try
		{
			close();
		}
		catch (...)
		{
			poco_unexpected();
		}
	}

	[[nodiscard]] const std::string& path() const
	{
		return _path;
	}

	[[nodiscard]] std::size_t size() const
	{
		return _entries.size();
	}

	[[nodiscard]] Archive::ConstIterator begin() const
	{
		return _entries.begin();
	}

	[[nodiscard]] Archive::ConstIterator end() const
	{
		return _entries.end();
	}

	std::string extract(const ArchiveEntry& entry, const std::string& destPath)
	{
		Poco::Path basePath;
		if (destPath.empty())
		{
			basePath = Poco::Path::current();
		}
		else
		{
			basePath = destPath;
		}
		basePath.makeDirectory();
		basePath.makeAbsolute();
		if (!isSafeEntryPath(entry.path()))
			throw Poco::InvalidArgumentException("7-Zip entry path escapes the destination directory", entry.path());
		Poco::Path entryPath(entry.path(), Poco::Path::PATH_UNIX);
		Poco::Path extractedPath(basePath);
		extractedPath.append(entryPath);
		extractedPath.makeAbsolute();
		if (!isContainedIn(basePath, extractedPath))
			throw Poco::InvalidArgumentException("7-Zip entry path escapes the destination directory", entry.path());

		if (entry.isFile())
		{
			Poco::UInt32 blockIndex = 0;
			Byte* pOutBuffer = nullptr;
			std::size_t outBufferSize = 0;
			std::size_t offset = 0;
			std::size_t extractedSize = 0;
			int err = SzArEx_Extract(
				&_db,
				&_lookStream.vt,
				entry.index(),
				&blockIndex,
				&pOutBuffer,
				&outBufferSize,
				&offset,
				&extractedSize,
				&_szAlloc,
				&_szAllocTemp);
			if (err == SZ_OK)
			{
				try
				{
					poco_assert (extractedSize == entry.size());

					Poco::Path parent = extractedPath.parent();
					Poco::File dir(parent.toString());
					dir.createDirectories();

					Poco::FileOutputStream ostr(extractedPath.toString());
					ostr.write(reinterpret_cast<const char*>(pOutBuffer) + offset, extractedSize);
					IAlloc_Free(&_szAlloc, pOutBuffer);
				}
				catch (...)
				{
					IAlloc_Free(&_szAlloc, pOutBuffer);
					throw;
				}
			}
			else
			{
				handleError(err, entry.path());
			}
		}
		else
		{
			Poco::File dir(extractedPath.toString());
			dir.createDirectories();
		}

		return extractedPath.toString();
	}

protected:
	void initialize()
	{
		FileInStream_CreateVTable(&_archiveStream);
		LookToRead2_CreateVTable(&_lookStream, False);
		_lookStream.buf = _lookStreamBuf;
		_lookStream.bufSize = sizeof(_lookStreamBuf);

		Poco::FastMutex::ScopedLock lock(_initMutex);
		if (!_initialized)
		{
			CrcGenerateTable();
			_initialized = true;
		}
	}

	void open()
	{
		checkFile();

#if defined(_WIN32)
		std::wstring wpath;
		Poco::UnicodeConverter::toUTF16(_path, wpath);
		if (InFile_OpenW(&_archiveStream.file, wpath.c_str()) != SZ_OK)
		{
			throw Poco::OpenFileException(_path);
		}
#else
		if (InFile_Open(&_archiveStream.file, _path.c_str()) != SZ_OK)
		{
			throw Poco::OpenFileException(_path);
		}
#endif

		_lookStream.realStream = &_archiveStream.vt;
		LookToRead2_INIT(&_lookStream);

		SzArEx_Init(&_db);
		int err = SzArEx_Open(&_db, &_lookStream.vt, &_szAlloc, &_szAllocTemp);
		if (err == SZ_OK)
		{
			loadEntries();
		}
		else
		{
			handleError(err);
		}
	}

	void close()
	{
		SzArEx_Free(&_db, &_szAlloc);
		File_Close(&_archiveStream.file);
	}

	void loadEntries()
	{
		_entries.reserve(_db.NumFiles);
		for (Poco::UInt32 i = 0; i < _db.NumFiles; i++)
		{
			ArchiveEntry::EntryType type = SzArEx_IsDir(&_db, i) ? ArchiveEntry::ENTRY_DIRECTORY : ArchiveEntry::ENTRY_FILE;
			Poco::UInt32 attributes = SzBitWithVals_Check(&_db.Attribs, i) ? _db.Attribs.Vals[i] : 0;
			Poco::UInt64 size = SzArEx_GetFileSize(&_db, i);

			std::vector<Poco::UInt16> utf16Path;
			std::size_t utf16PathLen = SzArEx_GetFileNameUtf16(&_db, i, nullptr);
			utf16Path.resize(utf16PathLen, 0);
			utf16PathLen--; // we don't need terminating 0 later on
			SzArEx_GetFileNameUtf16(&_db, i, &utf16Path[0]);
			Poco::UTF8Encoding utf8Encoding;
			Poco::UTF16Encoding utf16Encoding;
			Poco::TextConverter converter(utf16Encoding, utf8Encoding);
			std::string utf8Path;
			converter.convert(&utf16Path[0], utf16PathLen*sizeof(Poco::UInt16), utf8Path);

			Poco::Timestamp lastModified(0);
			if (SzBitWithVals_Check(&_db.MTime, i))
			{
				Poco::Timestamp::TimeVal tv(0);
				tv = (static_cast<Poco::UInt64>(_db.MTime.Vals[i].High) << 32) + _db.MTime.Vals[i].Low;
				tv -= (static_cast<Poco::Int64>(0x019DB1DE) << 32) + 0xD53E8000;
				tv /= 10;
				lastModified = tv;
			}

			ArchiveEntry entry(type, utf8Path, size, lastModified, attributes, i);
			_entries.push_back(entry);
		}
	}

	void checkFile()
	{
		Poco::File f(_path);
		if (!f.exists())
		{
			throw Poco::FileNotFoundException(_path);
		}
		if (!f.isFile())
		{
			throw Poco::OpenFileException("not a file", _path);
		}
		if (!f.canRead())
		{
			throw Poco::FileAccessDeniedException(_path);
		}
	}

	[[noreturn]] void handleError(int err)
	{
		std::string arg;
		handleError(err, arg);
	}

	[[noreturn]] void handleError(int err, const std::string& arg)
	{
		switch (err)
		{
		case SZ_ERROR_DATA:
			throw Poco::DataFormatException("archive", _path, err);
		case SZ_ERROR_MEM:
			throw Poco::RuntimeException("7z library out of memory", err);
		case SZ_ERROR_CRC:
			throw Poco::DataException("CRC error", arg, err);
		case SZ_ERROR_UNSUPPORTED:
			throw Poco::DataException("unsupported archive format", arg, err);
		case SZ_ERROR_PARAM:
			throw Poco::InvalidArgumentException("7z library", err);
		case SZ_ERROR_INPUT_EOF:
			throw Poco::ReadFileException("EOF while reading archive", _path, err);
		case SZ_ERROR_OUTPUT_EOF:
			throw Poco::WriteFileException(arg, err);
		case SZ_ERROR_READ:
			throw Poco::ReadFileException(_path, err);
		case SZ_ERROR_WRITE:
			throw Poco::WriteFileException(arg, err);
		default:
			throw Poco::IOException("7z error", arg, err);
		}
	}

private:
	static constexpr std::size_t LOOK_STREAM_BUF_SIZE = (1 << 14); // 16 KB buffer
	std::string _path;
	Archive::EntryVec _entries;
	CFileInStream _archiveStream;
	CLookToRead2 _lookStream;
	Byte _lookStreamBuf[LOOK_STREAM_BUF_SIZE];
	CSzArEx _db;
	static ISzAlloc _szAlloc;
	static ISzAlloc _szAllocTemp;
	static Poco::FastMutex _initMutex;
	static bool _initialized;
};


ISzAlloc ArchiveImpl::_szAlloc     = { SzAlloc, SzFree };
ISzAlloc ArchiveImpl::_szAllocTemp = { SzAlloc, SzFree };
Poco::FastMutex ArchiveImpl::_initMutex;
bool ArchiveImpl::_initialized(false);


Archive::Archive(const std::string& path):
	_pImpl(new ArchiveImpl(path))
{
}


Archive::~Archive()
{
	delete _pImpl;
}


const std::string& Archive::path() const
{
	return _pImpl->path();
}


std::size_t Archive::size() const
{
	return _pImpl->size();
}


Archive::ConstIterator Archive::begin() const
{
	return _pImpl->begin();
}


Archive::ConstIterator Archive::end() const
{
	return _pImpl->end();
}


void Archive::extract(const std::string& destPath)
{
	for (ConstIterator it = begin(); it != end(); ++it)
	{
		ExtractedEventArgs extractedArgs;
		extractedArgs.entry = *it;
		bool success = true;
		try
		{
			extractedArgs.extractedPath = _pImpl->extract(*it, destPath);
		}
		catch (Poco::Exception& exc)
		{
			success = false;
			FailedEventArgs failedArgs;
			failedArgs.entry = *it;
			failedArgs.pException = &exc;
			failed(this, failedArgs);
		}
		if (success)
		{
			extracted(this, extractedArgs);
		}
	}
}


std::string Archive::extract(const ArchiveEntry& entry, const std::string& destPath)
{
	return _pImpl->extract(entry, destPath);
}


} // namespace Poco::SevenZip
