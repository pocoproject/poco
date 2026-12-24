//
// Envelope.cpp
//
// Library: Crypto
// Package: Envelope
// Module:  Envelope
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Crypto/Envelope.h"
#include "Poco/Exception.h"


namespace Poco::Crypto {


Envelope::Envelope(int cipherNID): _pCipher(EVP_get_cipherbynid(cipherNID)),
	_pCtx(EVP_CIPHER_CTX_new())
{
	poco_check_ptr(_pCipher);
	poco_check_ptr(_pCtx);
	if (1 != EVP_CIPHER_CTX_reset(_pCtx))
		handleErrors(std::string("Envelope():EVP_CIPHER_CTX_reset()"));
	_iv.resize(ivSize(), 0);
}


Envelope::Envelope(const EVPPKey& key, int cipherNID):
	Envelope(cipherNID)
{
	addKey(key);
}


Envelope::Envelope(const EVPPKeyVec& keys, int cipherNID):
	Envelope(cipherNID)
{
	for (const auto& k : keys) addKey(k);
}


Envelope::~Envelope()
{
	for (auto& pK : _pubKeys)
		EVP_PKEY_free(pK);
	EVP_CIPHER_CTX_free(_pCtx);
}


void Envelope::addKey(const EVPPKey& key)
{
	EVP_PKEY* pKey = nullptr;
	EVPPKey::duplicate(static_cast<const EVP_PKEY*>(key), &pKey);
	const int keySize = EVP_PKEY_size(pKey);
	if (keySize <= 0)
	{
		EVP_PKEY_free(pKey);
		handleErrors(std::string("Envelope::addKey():EVP_PKEY_size()"));
	}
	_pubKeys.push_back(pKey);
	_encKeys.emplace_back(keySize);
}


const Envelope::ByteVec& Envelope::seal(const ByteVec& plainData)
{
	if (_pubKeys.empty())
		throw Poco::IllegalStateException("Envelope::seal(): no public key");

	EncKeyVec encKeys(_encKeys);
	std::vector<Byte*> pEncKeys;
	for (auto& k : encKeys) pEncKeys.push_back(k.data());
	std::vector<int> encKeysSizes(encKeys.size(), 0);

	int noOfKeys = static_cast<int>(_pubKeys.size());
	if (noOfKeys != EVP_SealInit(_pCtx, _pCipher, pEncKeys.data(), encKeysSizes.data(), _iv.data(), _pubKeys.data(), noOfKeys))
		handleErrors(std::string("Envelope::seal():EVP_SealInit()"));

	for (std::size_t i = 0; i < encKeys.size(); ++i) encKeys[i].resize(encKeysSizes[i]);
	_encKeys = std::move(encKeys);

	int cipherTextLen = 0, len = 0;
	int plainDataSize = static_cast<int>(plainData.size());
	_encContent.resize(plainDataSize + blockSize());
	if (1 != EVP_SealUpdate(_pCtx, &_encContent[0], &len, plainData.data(), plainDataSize))
		handleErrors(std::string("Envelope::seal():EVP_SealUpdate()"));

	cipherTextLen = len;
	poco_assert (static_cast<std::size_t>(cipherTextLen) < _encContent.size());

	if(1 != EVP_SealFinal(_pCtx, &_encContent[len], &len))
		handleErrors(std::string("Envelope::seal():EVP_SealFinal()"));
	cipherTextLen += len;
	poco_assert (static_cast<std::size_t>(cipherTextLen) <= _encContent.size());
	_encContent.resize(cipherTextLen);

	return _encContent;
}


const Envelope::ByteVec& Envelope::seal(const std::string& plainText)
{
	return seal(ByteVec(plainText.begin(), plainText.end()));
}


Envelope::ByteVec Envelope::open(const EVPPKey& privKey, const ByteVec& encKey, const ByteVec& iv)
{
	if (iv.size() > 0) _iv = iv;
	int encContentLen = static_cast<int>(_encContent.size());
	int blockSz = blockSize();
	int mod = encContentLen % blockSz;
	if (mod || (encContentLen < blockSz))
	{
		throw Poco::InvalidArgumentException(
			Poco::format("Envelope::open(): bad encrypted buffer size: %z (must be N x %d)",
				_encContent.size(), blockSz));
	}

	int encKeyLen = static_cast<int>(encKey.size());
	EVP_PKEY* pKey = const_cast<EVP_PKEY*>(static_cast<const EVP_PKEY*>(privKey));
	if (1 != EVP_OpenInit(_pCtx, _pCipher, &encKey[0], encKeyLen, &_iv[0], pKey))
		handleErrors(std::string("Envelope::open():EVP_OpenInit()"));

	ByteVec plainData(_encContent.size()+blockSz, 0);
	int len = 0;
	if(1 != EVP_OpenUpdate(_pCtx, &plainData[0], &len, &_encContent[0], encContentLen))
		handleErrors(std::string("Envelope::open():EVP_OpenUpdate()"));
	int totalLen = len;
	
	if(1 != EVP_OpenFinal(_pCtx, &plainData[len], &len))
		handleErrors(std::string("Envelope::open():EVP_OpenFinal()"));
	totalLen += len;
	plainData.resize(totalLen);
	return plainData;
}


void Envelope::handleErrors(std::string&& msg)
{
	unsigned long err;
	while ((err = ERR_get_error()))
	{
		if (!msg.empty()) msg.append("\n");
		msg.append(ERR_error_string(err, nullptr));
	}
	throw CryptoException(msg);
}


} // namespace Poco::Crypto
