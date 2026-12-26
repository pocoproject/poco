//
// CipherImpl.cpp
//
// Library: Crypto
// Package: Cipher
// Module:  CipherImpl
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Crypto/CipherImpl.h"
#include "Poco/Crypto/CryptoTransform.h"
#include "Poco/Exception.h"
#include "Poco/Buffer.h"
#include <openssl/err.h>


namespace Poco::Crypto {


namespace
{
	[[noreturn]] void throwError()
	{
		unsigned long err;
		std::string msg;

		while ((err = ERR_get_error()))
		{
			if (!msg.empty())
				msg.append("; ");
			msg.append(ERR_error_string(err, nullptr));
		}

		throw Poco::IOException(msg);
	}


	class CryptoTransformImpl: public CryptoTransform
	{
	public:
		using ByteVec = Cipher::ByteVec;

		enum class Direction
		{
			DIR_ENCRYPT,
			DIR_DECRYPT
		};

		using enum Direction;

		CryptoTransformImpl(
			const EVP_CIPHER* pCipher,
			const ByteVec&    key,
			const ByteVec&    iv,
			Direction         dir);

		~CryptoTransformImpl() override;

		[[nodiscard]] std::size_t blockSize() const override;
		int setPadding(int padding) override;
		[[nodiscard]] std::string getTag(std::size_t tagSize) override;
		void setTag(const std::string& tag) override;

		std::streamsize transform(
			const unsigned char* input,
			std::streamsize      inputLength,
			unsigned char*       output,
			std::streamsize      outputLength) override;

		std::streamsize finalize(
			unsigned char*  output,
			std::streamsize length) override;

	private:
		const EVP_CIPHER* _pCipher;
		EVP_CIPHER_CTX*   _pContext;
		ByteVec           _key;
		ByteVec           _iv;
		bool              _transformed = false;
	};


	CryptoTransformImpl::CryptoTransformImpl(
		const EVP_CIPHER* pCipher,
		const ByteVec&    key,
		const ByteVec&    iv,
		Direction         dir):
		_pCipher(pCipher),
		_key(key),
		_iv(iv)
	{
		_pContext = EVP_CIPHER_CTX_new();
		if (_pContext == nullptr) throwError();
		try
		{
			const int enc = (dir == DIR_ENCRYPT) ? 1 : 0;
			// OpenSSL accepts the IV length only after the cipher and before the IV.
			int rc = EVP_CipherInit_ex(_pContext, _pCipher, nullptr, nullptr, nullptr, enc);
			if (rc == 0) throwError();

			if (static_cast<int>(_iv.size()) != EVP_CIPHER_iv_length(_pCipher) && EVP_CIPHER_mode(_pCipher) == EVP_CIPH_GCM_MODE)
			{
				rc = EVP_CIPHER_CTX_ctrl(_pContext, EVP_CTRL_GCM_SET_IVLEN, static_cast<int>(_iv.size()), nullptr);
				if (rc == 0) throwError();
			}

			rc = EVP_CipherInit_ex(
				_pContext,
				nullptr,
				nullptr,
				&_key[0],
				_iv.empty() ? nullptr : &_iv[0],
				enc);
			if (rc == 0) throwError();
		}
		catch (...)
		{
			EVP_CIPHER_CTX_free(_pContext);
			throw;
		}
	}


	CryptoTransformImpl::~CryptoTransformImpl()
	{
		EVP_CIPHER_CTX_reset(_pContext);
		EVP_CIPHER_CTX_free(_pContext);
	}


	std::size_t CryptoTransformImpl::blockSize() const
	{
		return EVP_CIPHER_CTX_block_size(_pContext);
	}


	int CryptoTransformImpl::setPadding(int padding)
	{
		return EVP_CIPHER_CTX_set_padding(_pContext, padding);
	}


	std::string CryptoTransformImpl::getTag(std::size_t tagSize)
	{
		std::string tag;
		Poco::Buffer<char> buffer(tagSize);
		int rc = EVP_CIPHER_CTX_ctrl(_pContext, EVP_CTRL_GCM_GET_TAG, static_cast<int>(tagSize), buffer.begin());
		if (rc == 0) throwError();
		tag.assign(buffer.begin(), tagSize);
		return tag;
	}


	void CryptoTransformImpl::setTag(const std::string& tag)
	{
		int rc = EVP_CIPHER_CTX_ctrl(_pContext, EVP_CTRL_GCM_SET_TAG, static_cast<int>(tag.size()), const_cast<char*>(tag.data()));
		if (rc == 0) throwError();
	}


	std::streamsize CryptoTransformImpl::transform(
		const unsigned char* input,
		std::streamsize      inputLength,
		unsigned char*       output,
		std::streamsize      outputLength)
	{
		poco_assert (outputLength >= (inputLength + static_cast<std::streamsize>(blockSize()) - 1));

		// OpenSSL starts a new data unit with the same IV in every call.
		if (_transformed && EVP_CIPHER_mode(_pCipher) == EVP_CIPH_XTS_MODE)
			throw Poco::IllegalStateException("XTS mode requires all data in one call of transform()");
		_transformed = true;

		int outLen = static_cast<int>(outputLength);
		int rc = EVP_CipherUpdate(
			_pContext,
			output,
			&outLen,
			input,
			static_cast<int>(inputLength));
		if (rc == 0)
			throwError();

		return static_cast<std::streamsize>(outLen);
	}


	std::streamsize CryptoTransformImpl::finalize(
		unsigned char*	output,
		std::streamsize length)
	{
		poco_assert (length >= static_cast<std::streamsize>(blockSize()));

		int len = static_cast<int>(length);

		// Use the '_ex' version that does not perform implicit cleanup since we
		// will call EVP_CIPHER_CTX_reset() from the dtor as there is no
		// guarantee that finalize() will be called if an error occurred.
		int rc = EVP_CipherFinal_ex(_pContext, output, &len);

		if (rc == 0)
			throwError();

		return static_cast<std::streamsize>(len);
	}
}


CipherImpl::CipherImpl(const CipherKey& key):
	_key(key)
{
}


CipherImpl::~CipherImpl() = default;


CryptoTransform::Ptr CipherImpl::createEncryptor()
{
	CipherKeyImpl::Ptr p = _key.impl();
	return new CryptoTransformImpl(p->cipher(), p->getKey(), p->getIV(), CryptoTransformImpl::DIR_ENCRYPT);
}


CryptoTransform::Ptr CipherImpl::createDecryptor()
{
	CipherKeyImpl::Ptr p = _key.impl();
	return new CryptoTransformImpl(p->cipher(), p->getKey(), p->getIV(), CryptoTransformImpl::DIR_DECRYPT);
}


} // namespace Poco::Crypto
