//
// PKCS12Container.cpp
//
//
// Library: Crypto
// Package: Certificate
// Module:  PKCS12Container
//
// Copyright (c) 2006-2009, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif


#include "Poco/Crypto/PKCS12Container.h"
#include "Poco/StreamCopier.h"
#include <memory>
#include <sstream>
#include <utility>
#include <openssl/err.h>


namespace Poco::Crypto {


PKCS12Container::PKCS12Container(std::istream& istr, const std::string& password)
{
	std::ostringstream ostr;
	Poco::StreamCopier::copyStream(istr, ostr);
	const std::string& cont = ostr.str();

	BIO *pBIO = BIO_new_mem_buf(const_cast<char*>(cont.data()), static_cast<int>(cont.size()));
	if (pBIO != nullptr)
	{
		PKCS12* pPKCS12 = nullptr;
		d2i_PKCS12_bio(pBIO, &pPKCS12);
		BIO_free(pBIO);
		if (pPKCS12 == nullptr) throw OpenSSLException("PKCS12Container(istream&, const string&)");
		load(pPKCS12, password);
	}
	else
	{
		throw Poco::NullPointerException("PKCS12Container(istream&, const string&)");
	}
}


PKCS12Container::PKCS12Container(const std::string& path, const std::string& password)
{
	ERR_set_mark();
	std::unique_ptr<BIO, decltype(&BIO_free)> pBIO(BIO_new_file(path.c_str(), "rb"), &BIO_free);
	if (pBIO != nullptr)
	{
		ERR_clear_last_mark();
		PKCS12* pPKCS12 = d2i_PKCS12_bio(pBIO.get(), nullptr);
		if (pPKCS12 == nullptr) throw OpenSSLException("PKCS12Container(const string&, const string&)");
		load(pPKCS12, password);
	}
	else
	{
		ERR_pop_to_mark();
		throw Poco::OpenFileException("PKCS12Container: " + path);
	}
}


PKCS12Container::PKCS12Container(const PKCS12Container& other):
	_pX509Cert(other._pX509Cert != nullptr ? std::make_unique<X509Certificate>(*other._pX509Cert) : nullptr),
	_caCertList(other._caCertList),
	_caCertNames(other._caCertNames),
	_pkcsFriendlyName(other._pkcsFriendlyName)
{
	// The key is duplicated last: a constructor that throws does not run the destructor, which frees it.
	if (other._pKey != nullptr) EVPPKey::duplicate(other._pKey, &_pKey);
}


PKCS12Container::PKCS12Container(PKCS12Container&& other) noexcept:
	_pKey(other._pKey),
	_pX509Cert(std::move(other._pX509Cert)),
	_caCertList(std::move(other._caCertList)),
	_caCertNames(std::move(other._caCertNames)),
	_pkcsFriendlyName(std::move(other._pkcsFriendlyName))
{
	other._pKey = nullptr;
}


PKCS12Container& PKCS12Container::operator = (const PKCS12Container& other)
{
	PKCS12Container tmp(other);
	swap(tmp);
	return *this;
}


PKCS12Container& PKCS12Container::operator = (PKCS12Container&& other) noexcept
{
	if (&other != this)
	{
		if (_pKey != nullptr) EVP_PKEY_free(_pKey);
		_pKey = other._pKey; other._pKey = nullptr;
		_pX509Cert = std::move(other._pX509Cert);
		_caCertList = std::move(other._caCertList);
		_caCertNames = std::move(other._caCertNames);
		_pkcsFriendlyName = std::move(other._pkcsFriendlyName);
	}
	return *this;
}


void PKCS12Container::swap(PKCS12Container& cont) noexcept
{
	using std::swap;
	swap(_pKey, cont._pKey);
	swap(_pX509Cert, cont._pX509Cert);
	swap(_caCertList, cont._caCertList);
	swap(_caCertNames, cont._caCertNames);
	swap(_pkcsFriendlyName, cont._pkcsFriendlyName);
}


PKCS12Container::~PKCS12Container()
{
	if (_pKey != nullptr) EVP_PKEY_free(_pKey);
}


std::string PKCS12Container::extractFriendlyName(X509* pCert)
{
	std::string friendlyName;
	if(pCert != nullptr)
	{
		int length = 0;
		auto pBuffer = reinterpret_cast<const char*>(X509_alias_get0(pCert, &length));
		if (pBuffer != nullptr)
		{
			friendlyName.append(pBuffer, length);
		}
	}
	else throw NullPointerException("PKCS12Container::extractFriendlyName()");

	return friendlyName;
}


void PKCS12Container::load(PKCS12* pPKCS12, const std::string& password)
{
	if (pPKCS12 != nullptr)
	{
		const std::unique_ptr<PKCS12, decltype(&PKCS12_free)> pPKCS12Owner(pPKCS12, &PKCS12_free);
		EVP_PKEY* pKey = nullptr;
		X509* pCert = nullptr;
		STACK_OF(X509)* pCA = nullptr;
		if (PKCS12_parse(pPKCS12, password.c_str(), &pKey, &pCert, &pCA))
		{
			// Taken last: the constructors that call load() do not run the destructor when they throw.
			std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> pKeyOwner(pKey, &EVP_PKEY_free);
			const std::unique_ptr<X509, decltype(&X509_free)> pCertOwner(pCert, &X509_free);
			auto freeCAStack = [](STACK_OF(X509)* pStack) { sk_X509_pop_free(pStack, X509_free); };
			const std::unique_ptr<STACK_OF(X509), decltype(freeCAStack)> pCAOwner(pCA, freeCAStack);
			if (pCert != nullptr)
			{
				_pX509Cert = std::make_unique<X509Certificate>(pCert, true);
				_pkcsFriendlyName = extractFriendlyName(pCert);
			}
			else _pX509Cert.reset();

			_caCertList.clear();
			_caCertNames.clear();
			if (pCA != nullptr)
			{
				int certCount = sk_X509_num(pCA);
				for (int i = 0; i < certCount; ++i)
				{
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
					X509* pX509 = sk_X509_value(pCA, i);
#else
					// Cert order is reversed on OpenSSL < 3.
					// https://github.com/openssl/openssl/issues/16421
					// https://github.com/openssl/openssl/pull/12641
					// https://github.com/jeroen/openssl/commit/f5eb85eb0fd432406a24abda6511c449eaee6162
					X509* pX509 = sk_X509_value(pCA, (certCount - i - 1));
#endif
					if (pX509 != nullptr)
					{
						_caCertList.push_back(X509Certificate(pX509, true));
						_caCertNames.push_back(extractFriendlyName(pX509));
					}
					else
					{
						throw OpenSSLException("PKCS12Container::load()");
					}
				}
			}
			_pKey = pKeyOwner.release();
		}
		else
		{
			throw OpenSSLException();
		}
		poco_assert_dbg (_caCertList.size() == _caCertNames.size());
	}
	else
	{
		throw NullPointerException("PKCS12Container: struct PKCS12");
	}
}


} // namespace Poco::Crypto
