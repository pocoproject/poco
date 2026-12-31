//
// PartStore.h
//
// Library: Net
// Package: Messages
// Module:  PartStore
//
// Definition of the PartStore class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Net_PartStore_INCLUDED
#define Net_PartStore_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/PartSource.h"
#include "Poco/FileStream.h"


namespace Poco::Net {


class Net_API PartStore: public PartSource
	/// A parent class for part stores storing message parts.
{
public:
	explicit PartStore(const std::string& mediaType);
		/// Creates the PartStore for the given MIME type.

	~PartStore() override;
		/// Destroys the PartFileStore.
};


class Net_API FilePartStore: public PartStore
	/// An implementation of PartSource for persisting
	/// parts (usually email attachment files) to the file system.
{
public:
	FilePartStore(const std::string& content, const std::string& mediaType, const std::string& filename = "");
		/// Creates the FilePartStore for the given MIME type.
		/// For security purposes, attachment filename is NOT used to save file to the file system.
		/// A unique temporary file name is used to persist the file, and only the owner of
		/// the process can read and write that file.
		/// The given filename parameter is the message part (attachment) filename (see filename()) only.
		///
		/// Throws an exception if the file cannot be opened.

	~FilePartStore() override;
		/// Destroys the FilePartStore.

	[[nodiscard]] std::istream& stream() override;
		/// Returns a file input stream for the given file.

	[[nodiscard]] const std::string& filename() const override;
		/// Returns the filename portion of the path.
		/// This is the name under which the file is known
		/// to the user of this class (typically, MailMessage
		/// class). The real name of the file as saved
		/// to the filesystem can be obtained by calling
		/// path() member function.

	[[nodiscard]] const std::string& path() const;
		/// Returns the full path to the file as saved
		/// to the file system. For security reasons,
		/// file is not saved under the real file name
		/// (as specified by the user).

private:
	std::string      _filename;
	std::string      _path;
	Poco::FileStream _fstr;
};


class PartStoreFactory
	/// Parent factory class for part stores creation.
{
public:
	[[nodiscard]] virtual PartSource* createPartStore(const std::string& content, const std::string& mediaType, const std::string& filename = "") = 0;

	virtual ~PartStoreFactory() = default;
};


class FilePartStoreFactory: public PartStoreFactory
{
public:
	[[nodiscard]] PartSource* createPartStore(const std::string& content, const std::string& mediaType, const std::string& filename = "") override
	{
		return new FilePartStore(content, mediaType, filename);
	}
};


} // namespace Poco::Net


#endif // Net_PartStore_INCLUDED
