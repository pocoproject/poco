//
// CryptoException.h
//
//
// Library: Crypto
// Package: Crypto
// Module:  CryptoException
//
// Definition of the CryptoException class.
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Crypto_CryptoException_INCLUDED
#define Crypto_CryptoException_INCLUDED


#include "Poco/Crypto/Crypto.h"
#include "Poco/Exception.h"


namespace Poco::Crypto {


POCO_DECLARE_EXCEPTION(Crypto_API, CryptoException, Poco::Exception)


class Crypto_API OpenSSLException : public CryptoException
	/// An exception class for errors reported by OpenSSL.
	///
	/// The constructors append the pending errors of the OpenSSL error
	/// queue to the message and leave the queue empty.
{
public:
	explicit OpenSSLException(int code = 0);
	explicit OpenSSLException(const std::string& msg, int code = 0);
	OpenSSLException(const std::string& msg, const std::string& arg, int code = 0);
	OpenSSLException(const std::string& msg, const Poco::Exception& exc, int code = 0);
	OpenSSLException(const OpenSSLException& exc);
	~OpenSSLException() noexcept override;
	OpenSSLException& operator = (const OpenSSLException& exc);
	[[nodiscard]] const char* name() const noexcept override;
	[[nodiscard]] const char* className() const noexcept override;
	[[nodiscard]] Poco::Exception* clone() const override;
	[[noreturn]] void rethrow() const override;

private:
	void setExtMessage();
};


} // namespace Poco::Crypto


#endif // Crypto_CryptoException_INCLUDED
