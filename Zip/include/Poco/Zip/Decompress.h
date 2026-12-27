//
// Decompress.h
//
// Library: Zip
// Package: Zip
// Module:  Decompress
//
// Definition of the Decompress class.
//
// Copyright (c) 2007, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Zip_Decompress_INCLUDED
#define Zip_Decompress_INCLUDED


#include "Poco/Zip/Zip.h"
#include "Poco/Zip/ParseCallback.h"
#include "Poco/Zip/ZipArchive.h"
#include "Poco/Zip/ZipLocalFileHeader.h"
#include "Poco/Path.h"
#include "Poco/BasicEvent.h"
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>


namespace Poco::Zip {


class ZipArchive;


class Zip_API Decompress: public ParseCallback
	/// Decompress extracts files from zip files, can be used to extract single files or all files
{
public:
	using ZipMapping = std::map<std::string, Poco::Path>;
		/// Maps key of FileInfo entries to their local decompressed representation

	enum class SymbolicLinkMode
		/// What Decompress does with a symbolic link entry.
	{
		AS_FILE,      /// Extract it as a regular file that contains the link target.
		CONTAINED,    /// Create the link if it stays within the output directory, otherwise report an error.
		UNRESTRICTED  /// Create the link whatever its target is.
	};

	Poco::BasicEvent<std::pair<const ZipLocalFileHeader, const std::string>> EError;
		/// Thrown whenever an error is detected when handling a ZipLocalFileHeader entry. The string contains an error message

	Poco::BasicEvent<std::pair<const ZipLocalFileHeader, const Poco::Path>> EOk;
		/// Thrown whenever a file was successfully decompressed

	Decompress(std::istream& in, const Poco::Path& outputDir, bool flattenDirs = false, bool keepIncompleteFiles = false);
		/// Creates the Decompress. Note that istream must be good and at the very beginning of the file!
		/// Calling decompressAllFiles will cause the stream to be in state failed once the zip file is processed.
		/// outputDir must be a directory. If it doesn't exist yet, it will be automatically created.
		/// If flattenDirs is set to true, the directory structure of the zip file is not recreated.
		/// Instead, all files are extracted into one single directory.

	Decompress(const Decompress&) = delete;
	Decompress& operator = (const Decompress&) = delete;

	~Decompress() override;
		/// Destroys the Decompress.

	ZipArchive decompressAllFiles(const bool checkConsistency = true);
		/// Decompresses all files stored in the zip File. Can only be called once per Decompress object.
		/// Use mapping to retrieve the location of the decompressed files
		/// if checkConsistency is set to false, archive won't be checked for consistency before decompression

	bool handleZipEntry(std::istream& zipStream, const ZipLocalFileHeader& hdr) override;

	[[nodiscard]] const ZipMapping& mapping() const;
		/// A ZipMapping stores as key the full name of the ZipFileInfo/ZipLocalFileHeader and as value the decompressed file
		/// If for a ZipFileInfo no mapping exists, there was an error during decompression and the entry is considered to be corrupt

	void setSymbolicLinkMode(SymbolicLinkMode mode);
		/// Sets how symbolic link entries are extracted. Must be called before decompressAllFiles().
		/// The default is SymbolicLinkMode::AS_FILE. On Windows and VxWorks every mode acts as AS_FILE.

	[[nodiscard]] SymbolicLinkMode getSymbolicLinkMode() const;
		/// Returns how symbolic link entries are extracted.

private:
	void onOk(const void*, std::pair<const ZipLocalFileHeader, const Poco::Path>& val);

	[[nodiscard]] bool createsSymbolicLinks() const;
		/// Returns true if the mode is not AS_FILE and the platform supports symbolic links.

	void createSymbolicLinks(const ZipArchive& archive);
		/// Replaces the extracted files of the symbolic link entries of archive with symbolic links.
		/// A central directory record is matched to its local entry by the offset of the local header,
		/// or by name if the stream has no positions or an offset is not that of a local entry. A link
		/// is created only if that local entry was the last one to write the extracted file, and wrote
		/// it without error.

	void replaceBySymbolicLink(ZipMapping::iterator itMapping, const Poco::Path& dest, std::size_t entry);
		/// Replaces the extracted file dest of the mapping by a symbolic link to its content, if the
		/// local entry with the index entry was the last one to write it and wrote it without error.
		/// If the link is not created for another reason, the extracted file is removed if possible,
		/// except below a symbolic link or if its status cannot be read, the mapping is erased and
		/// EError is notified.

	void notifySymbolicLinkError(std::size_t entry, const std::string& link, const std::string& reason);
		/// Notifies EError, with the header of the local entry with the index entry, that the symbolic
		/// link is not created, for the given reason. link is the output path, or the name of the
		/// central directory record if nothing is extracted under that name.

	[[nodiscard]] bool hasSymbolicLinkComponent(const Poco::Path& path) const;
		/// Returns true if a directory of path below the output directory is a symbolic link. path is
		/// absolute and below the output directory; for a directory path, the directory itself counts.

	struct LocalEntry
		/// A local entry of the archive.
	{
		std::string name;
		ZipLocalFileHeader header;
		std::optional<Poco::UInt64> offset; // from the start of the archive; empty if the stream has no positions
	};

	struct Writer
		/// The local entry that opened an extracted file last.
	{
		std::size_t entry; // index into _localEntries
		bool ok;           // false when the file is opened, true when the entry is extracted without error
	};

private:
	std::istream& _in;
	Poco::Path    _outDir;
	bool          _flattenDirs;
	bool          _keepIncompleteFiles;
	ZipMapping    _mapping;
	SymbolicLinkMode _symbolicLinkMode = SymbolicLinkMode::AS_FILE;
	// Maintained only if createsSymbolicLinks().
	std::optional<Poco::UInt64> _archiveStart;   // position of the stream when decompressAllFiles() starts
	std::vector<LocalEntry> _localEntries;       // every local entry, in stream order
	std::map<std::pair<Poco::UInt64, Poco::UInt64>, Writer> _lastWriters; // extracted file (device, inode) -> local entry that opened it last
};


inline const Decompress::ZipMapping& Decompress::mapping() const
{
	return _mapping;
}


inline void Decompress::setSymbolicLinkMode(SymbolicLinkMode mode)
{
	_symbolicLinkMode = mode;
}


inline Decompress::SymbolicLinkMode Decompress::getSymbolicLinkMode() const
{
	return _symbolicLinkMode;
}


} // namespace Poco::Zip


#endif // Zip_Decompress_INCLUDED
