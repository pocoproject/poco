//
// PrivateKeyFile.h
//
// Library: Crypto
// Package: CryptoCore
// Module:  EVPPKey
//
// Definition of the openPrivateKeyFile() function.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Crypto_PrivateKeyFile_INCLUDED
#define Crypto_PrivateKeyFile_INCLUDED


#include "Poco/Crypto/Crypto.h"
#include "Poco/Error.h"
#include "Poco/Exception.h"
#include "Poco/Platform.h"
#include <string>
#include <openssl/bio.h>
#if defined(POCO_OS_FAMILY_UNIX)
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif


namespace Poco::Crypto {


inline void openPrivateKeyFile(BIO* bio, const std::string& path)
	/// Opens the file with the given path for writing a private key to the given file BIO.
	///
	/// On Unix platforms, only the owner can read and write a file that is created.
	/// The permissions of an existing file are kept.
	///
	/// Throws a CreateFileException if the file cannot be opened.
{
#if defined(POCO_OS_FAMILY_UNIX)
	const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
	if (fd == -1) throw CreateFileException(path, Error::getMessage(errno));
	std::FILE* pFile = ::fdopen(fd, "wb");
	if (pFile == nullptr)
	{
		const int error = errno;
		::close(fd);
		throw CreateFileException(path, Error::getMessage(error));
	}
	BIO_set_fp(bio, pFile, BIO_CLOSE);
#else
	if (BIO_write_filename(bio, const_cast<char*>(path.c_str())) <= 0)
	{
		std::string msg("Cannot create private key file");
		throw CreateFileException(getError(msg), path);
	}
#endif
}


} // namespace Poco::Crypto


#endif // Crypto_PrivateKeyFile_INCLUDED
