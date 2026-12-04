//
// Compress.h
//
// Library: Zip
// Package: Zip
// Module:  Compress
//
// Definition of the Compress class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Zip_Compress_INCLUDED
#define Zip_Compress_INCLUDED


#include "Poco/Zip/Zip.h"
#include "Poco/Zip/ZipArchive.h"
#include "Poco/BasicEvent.h"
#include <istream>
#include <optional>
#include <ostream>
#include <set>


namespace Poco::Zip {


class Zip_API Compress
	/// Compresses a directory or files as zip.
{
public:
	Poco::BasicEvent<const ZipLocalFileHeader> EDone;

	Compress(std::ostream& out, bool seekableOut, bool forceZip64 = false);
		/// seekableOut determines how we write the zip, setting it to true is recommended for local files (smaller zip file),
		/// if you are compressing directly to a network, you MUST set it to false
		/// If forceZip64 is set true then the file header is allocated with zip64 extension so that it can be updated after the file data is written
		/// if seekableOut is true in case the compressed or uncompressed size exceeds 32 bits.

	~Compress();

	void addFile(std::istream& input, const Poco::DateTime& lastModifiedAt, const Poco::Path& fileName, ZipCommon::CompressionMethod cm = ZipCommon::CM_DEFLATE, ZipCommon::CompressionLevel cl = ZipCommon::CL_MAXIMUM);
		/// Adds a single file to the Zip File. fileName must not be a directory name.

	void addFile(const Poco::Path& file, const Poco::Path& fileName, ZipCommon::CompressionMethod cm = ZipCommon::CM_DEFLATE, ZipCommon::CompressionLevel cl = ZipCommon::CL_MAXIMUM);
		/// Adds a single file to the Zip File. fileName must not be a directory name. The file must exist physically!

	void addSymbolicLink(const std::string& target, const Poco::DateTime& lastModifiedAt, const Poco::Path& fileName);
		/// Adds a symbolic link entry that points to target. fileName must not be a directory name.
		/// target is stored as given; it must not be empty, contain a NUL character or be longer
		/// than ZipCommon::MAX_SYMBOLIC_LINK_TARGET_SIZE. Throws a ZipException otherwise.

	void addDirectory(const Poco::Path& entryName, const Poco::DateTime& lastModifiedAt);
		/// Adds a directory entry excluding all children to the Zip file, entryName must not be empty.

	void addRecursive(const Poco::Path& entry, ZipCommon::CompressionLevel cl = ZipCommon::CL_MAXIMUM, bool excludeRoot = true, const Poco::Path& name = Poco::Path());
		/// Adds a directory entry recursively to the zip file, set excludeRoot to false to exclude the parent directory.
		/// If excludeRoot is true you can specify an empty name to add the files as relative files

	void addRecursive(const Poco::Path& entry, ZipCommon::CompressionMethod cm, ZipCommon::CompressionLevel cl = ZipCommon::CL_MAXIMUM, bool excludeRoot = true, const Poco::Path& name = Poco::Path());
		/// Adds a directory entry recursively to the zip file, set excludeRoot to false to exclude the parent directory.
		/// If excludeRoot is true you can specify an empty name to add the files as relative files

	void setZipComment(const std::string& comment);
		/// Sets the Zip file comment.

	[[nodiscard]] const std::string& getZipComment() const;
		/// Returns the Zip file comment.

	ZipArchive close();
		/// Finalizes the ZipArchive, closes it.

	void setStoreExtensions(const std::set<std::string>& extensions);
		/// Sets the file extensions for which the CM_STORE compression method
		/// is used if CM_AUTO is specified in addFile() or addRecursive().
		/// For all other extensions, CM_DEFLATE is used. This is used to avoid
		/// double compression of already compressed file formats, which usually
		/// leads to worse results. Extensions will be converted to lower case.
		///
		/// The default extensions are:
		///   - gif
		///   - jpg
		///   - jpeg
		///   - png

	[[nodiscard]] const std::set<std::string>& getStoreExtensions() const;
		/// Returns the file extensions for which the CM_STORE compression method
		/// is used if CM_AUTO is specified in addFile() or addRecursive().
		///
		/// See setStoreExtensions() for more information.

	void setPreserveSymbolicLinks(bool flag);
		/// If flag is true, addFile(const Poco::Path&, ...) and addRecursive() store a symbolic link as
		/// a symbolic link entry instead of following it. The default is false. The option has no
		/// effect on Windows and VxWorks.

	[[nodiscard]] bool getPreserveSymbolicLinks() const;
		/// Returns true if symbolic links are stored as symbolic link entries.
		///
		/// See setPreserveSymbolicLinks() for more information.

private:
	enum
	{
		COMPRESS_CHUNK_SIZE = 8192
	};

	Compress(const Compress&);
	Compress& operator=(const Compress&);

	void addEntry(std::istream& input, const Poco::DateTime& lastModifiedAt, const Poco::Path& fileName, ZipCommon::CompressionMethod cm = ZipCommon::CM_DEFLATE, ZipCommon::CompressionLevel cl = ZipCommon::CL_MAXIMUM, bool symbolicLink = false);
		/// Either adds a file or a single directory entry (excluding subchildren) to the Zip file. the compression level will be ignored
		/// for directories. If symbolicLink is true, the central directory entry gets the Unix mode of a symbolic link.

	void addFileRaw(std::istream& in, const ZipLocalFileHeader& hdr, const Poco::Path& fileName, const std::optional<ZipFileInfo>& info);
		/// Copies an already compressed ZipEntry from in. The directory entry of the copy
		/// gets the attributes of info, or the default attributes if info is empty.

	[[nodiscard]] bool storesAsSymbolicLink(const Poco::Path& file) const;
		/// Returns true if the option is set, the platform supports symbolic links and file is one.

private:
	std::set<std::string>        _storeExtensions;
	std::ostream&                _out;
	bool                         _seekableOut;
	bool						 _forceZip64;
	ZipArchive::FileHeaders      _files;
	ZipArchive::FileInfos        _infos;
	ZipArchive::DirectoryInfos   _dirs;
	ZipArchive::DirectoryInfos64 _dirs64;
	Poco::UInt64				 _offset;
    std::string                  _comment;
	bool                         _preserveSymbolicLinks;

	friend class Keep;
	friend class Rename;
};


//
// inlines
//


inline void Compress::setZipComment(const std::string& comment)
{
	_comment = comment;
}


inline const std::string& Compress::getZipComment() const
{
	return _comment;
}


inline const std::set<std::string>& Compress::getStoreExtensions() const
{
	return _storeExtensions;
}


inline void Compress::setPreserveSymbolicLinks(bool flag)
{
	_preserveSymbolicLinks = flag;
}


inline bool Compress::getPreserveSymbolicLinks() const
{
	return _preserveSymbolicLinks;
}


} // namespace Poco::Zip


#endif // Zip_Compress_INCLUDED
