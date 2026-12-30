//
// EVPCipherImpl.cpp
//
// Library: Crypto
// Package: EVP
// Module:  EVPCipherImpl
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Crypto/EVPCipherImpl.h"
#include "Poco/Crypto/CryptoTransform.h"
#include "Poco/Exception.h"
#include "Poco/Logger.h"
#include <openssl/err.h>
#include <openssl/evp.h>
#include <cstring>


namespace Poco::Crypto {


namespace
{
	[[noreturn]] void throwError(std::string&& msg)
	{
		unsigned long err;
		while ((err = ERR_get_error()))
		{
			if (!msg.empty()) msg.append("; ");
			msg.append(ERR_error_string(err, nullptr));
		}

		throw Poco::IOException(msg);
	}

	class EVPPKeyContext
	{
	public:
		EVPPKeyContext() = delete;
		explicit EVPPKeyContext(const EVP_PKEY* pEVP) : _pCtx(EVP_PKEY_CTX_new(const_cast<EVP_PKEY*>(pEVP), nullptr))
		{
			if (_pCtx == nullptr)
			{
				std::string fmt = "EVPPKeyContext():%s()";
				throwError(Poco::format(fmt, std::string("EVP_PKEY_CTX_new")));
			}
		}

		~EVPPKeyContext()
		{
			EVP_PKEY_CTX_free(_pCtx);
		}

		[[nodiscard]] EVP_PKEY_CTX* get() const
		{
			return _pCtx;
		}

	private:
		EVP_PKEY_CTX* _pCtx = nullptr;
	};

	class EVPEncryptImpl: public CryptoTransform
	{
	public:
		explicit EVPEncryptImpl(const EVP_PKEY* pEVP):
			_pEVP(pEVP),
			_pCtx(_pEVP)
		{
			std::string fmt = "EVPEncryptImpl():%s()";
			poco_check_ptr(_pEVP);

			if (EVP_PKEY_encrypt_init(_pCtx.get()) <= 0)
				throwError(Poco::format(fmt, std::string("EVP_PKEY_encrypt_init")));

			_blockSize = EVP_PKEY_size(const_cast<EVP_PKEY*>(_pEVP));
			if (!_blockSize)
				throwError(Poco::format(fmt, std::string("EVP_PKEY_size")));
			_pBuf = new unsigned char[_blockSize];
		}

		~EVPEncryptImpl() override
		{
			delete [] _pBuf;
		}

		[[nodiscard]] std::size_t blockSize() const override
		{
			return _blockSize;
		}

		[[nodiscard]] std::string getTag(std::size_t) override
		{
			return "";
		}

		void setTag(const std::string&) override
		{
		}

		std::streamsize transform(const unsigned char* input, std::streamsize inputLength,
			unsigned char* output, std::streamsize outputLength) override
		{
			std::string fmt = "EVPEncryptImpl::transform():%s()";
			std::streamsize maxSize = static_cast<std::streamsize>(maxDataSize(input, inputLength));
			std::streamsize evpSize = static_cast<std::streamsize>(_blockSize);
			poco_assert_dbg(_pos <= maxSize);
			poco_assert (outputLength >= evpSize);
			int rc = 0;
			while (inputLength > 0)
			{
				poco_assert_dbg (maxSize >= _pos);
				std::streamsize missing = maxSize - _pos;
				if (missing == 0)
				{
					poco_assert (outputLength >= evpSize);
					std::size_t outLen;
					if (EVP_PKEY_encrypt(_pCtx.get(), nullptr, &outLen, _pBuf, static_cast<std::size_t>(maxSize)) <= 0)
						throwError(Poco::format(fmt, std::string("EVP_PKEY_encrypt(NULL)")));
					if (EVP_PKEY_encrypt(_pCtx.get(), output, &outLen, _pBuf, static_cast<std::size_t>(maxSize)) <= 0)
						throwError(Poco::format(fmt, std::string("EVP_PKEY_encrypt")));
					rc += static_cast<int>(outLen);
					output += outLen;
					outputLength -= outLen;
					_pos = 0;

				}
				else
				{
					if (missing > inputLength) missing = inputLength;
					std::memcpy(_pBuf + _pos, input, static_cast<std::size_t>(missing));
					input += missing;
					_pos += missing;
					inputLength -= missing;
				}
			}
			return rc;
		}

		std::streamsize finalize(unsigned char*	output, std::streamsize length) override
		{
			poco_assert (length >= static_cast<std::streamsize>(blockSize()));
			poco_assert (static_cast<std::size_t>(_pos) <= maxDataSize(output, length));
			std::string fmt = "EVPEncryptImpl::finalize():%s()";
			std::size_t outLen = 0;
			if (_pos > 0)
			{
				if (EVP_PKEY_encrypt(_pCtx.get(), nullptr, &outLen, _pBuf, static_cast<std::size_t>(_pos)) <= 0)
					throwError(Poco::format(fmt, std::string("EVP_PKEY_encrypt")));
				if (EVP_PKEY_encrypt(_pCtx.get(), output, &outLen, _pBuf, static_cast<std::size_t>(_pos)) <= 0)
					throwError(Poco::format(fmt, std::string("EVP_PKEY_encrypt")));
			}
			return static_cast<std::streamsize>(outLen);
		}

	private:
		std::size_t maxDataSize(const unsigned char* pIO, std::streamsize length)
		{
			std::string fmt = "EVPEncryptImpl::maxDataSize():%s()";
			std::size_t outLength = 0;
			if (EVP_PKEY_encrypt(_pCtx.get(), nullptr, &outLength, pIO, length) <= 0)
				throwError(Poco::format(fmt, std::string("EVP_PKEY_encrypt")));
			return outLength;
		}

		const EVP_PKEY* _pEVP;
		EVPPKeyContext  _pCtx;
		int             _blockSize;
		std::streamsize _pos = 0;
		unsigned char*  _pBuf = nullptr;
	};


	class EVPDecryptImpl: public CryptoTransform
	{
	public:
		explicit EVPDecryptImpl(const EVP_PKEY* pEVP):
			_pEVP(pEVP),
			_pCtx(_pEVP)
		{
			std::string fmt = "EVPDecryptImpl():%s()";
			poco_check_ptr(_pEVP);

			if (EVP_PKEY_decrypt_init(_pCtx.get()) <= 0)
				throwError(Poco::format(fmt, std::string("EVP_PKEY_decrypt_init")));

			_blockSize = EVP_PKEY_size(const_cast<EVP_PKEY*>(_pEVP));
			if (!_blockSize)
				throwError(Poco::format(fmt, std::string("EVP_PKEY_size")));
			_pBuf = new unsigned char[_blockSize];
		}

		~EVPDecryptImpl() override
		{
			delete [] _pBuf;
		}

		[[nodiscard]] std::size_t blockSize() const override
		{
			return _blockSize;
		}

		[[nodiscard]] std::string getTag(std::size_t) override
		{
			return "";
		}

		void setTag(const std::string&) override
		{
		}

		std::streamsize transform(const unsigned char* input, std::streamsize inputLength,
			unsigned char* output, std::streamsize outputLength) override
		{
			std::string fmt = "EVPDecryptImpl::transform():%s()";
			std::streamsize evpSize = static_cast<std::streamsize>(_blockSize);
			poco_assert_dbg(_pos <= evpSize);
			poco_assert (outputLength >= evpSize);
			int rc = 0;
			while (inputLength > 0)
			{
				poco_assert_dbg (evpSize >= _pos);
				std::streamsize missing = evpSize - _pos;
				if (missing == 0)
				{
					std::size_t outLen = 0;
					if (EVP_PKEY_decrypt(_pCtx.get(), nullptr, &outLen, _pBuf, static_cast<std::size_t>(_pos)) <= 0)
						throwError(Poco::format(fmt, std::string("EVP_PKEY_decrypt(NULL)")));
					if (EVP_PKEY_decrypt(_pCtx.get(), output, &outLen, _pBuf, static_cast<std::size_t>(_pos)) <= 0)
						throwError(Poco::format(fmt, std::string("EVP_PKEY_decrypt")));
					rc += static_cast<int>(outLen);
					output += outLen;
					outputLength -= outLen;
					_pos = 0;
				}
				else
				{
					if (missing > inputLength) missing = inputLength;
					std::memcpy(_pBuf + _pos, input, static_cast<std::size_t>(missing));
					input += missing;
					_pos += missing;
					inputLength -= missing;
				}
			}
			return rc;
		}

		std::streamsize finalize(unsigned char* output, std::streamsize length) override
		{
			poco_assert (length >= _blockSize);
			std::string fmt = "EVPDecryptImpl::finalize():%s()";
			std::size_t outLen = 0;
			if (EVP_PKEY_decrypt(_pCtx.get(), nullptr, &outLen, _pBuf, static_cast<std::size_t>(_pos)) <= 0)
					throwError(Poco::format(fmt, std::string("EVP_PKEY_decrypt(NULL)")));
			poco_assert (static_cast<std::size_t>(length) >= outLen);
			if (_pos > 0)
			{
				if (EVP_PKEY_decrypt(_pCtx.get(), output, &outLen, _pBuf, static_cast<std::size_t>(_pos)) <= 0)
					throwError(Poco::format(fmt, std::string("EVP_PKEY_decrypt")));
			}
			return outLen;
		}

	private:
		const EVP_PKEY* _pEVP;
		EVPPKeyContext  _pCtx;
		int             _blockSize;
		std::streamsize _pos = 0;
		unsigned char*  _pBuf = nullptr;
	};
}


EVPCipherImpl::EVPCipherImpl(const EVPPKey& key):
	_key(key)
{
}


EVPCipherImpl::~EVPCipherImpl() = default;


CryptoTransform::Ptr EVPCipherImpl::createEncryptor()
{
	return new EVPEncryptImpl(_key.handle());
}


CryptoTransform::Ptr EVPCipherImpl::createDecryptor()
{
	return new EVPDecryptImpl(_key.handle());
}


} // namespace Poco::Crypto
