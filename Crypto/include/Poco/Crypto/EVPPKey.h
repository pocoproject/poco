//
// EVPPKey.h
//
//
// Library: Crypto
// Package: CryptoCore
// Module:  EVPPKey
//
// Definition of the EVPPKey class.
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Crypto_EVPPKeyImpl_INCLUDED
#define Crypto_EVPPKeyImpl_INCLUDED


#include "Poco/Crypto/Crypto.h"
#include "Poco/Crypto/CryptoException.h"
#include "Poco/StreamCopier.h"
#include "Poco/Format.h"
#include <openssl/ec.h>
#include <openssl/rsa.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/err.h>
#include <sstream>
#include <map>
#include <memory>
#include <type_traits>


namespace Poco::Crypto {

//class [[deprecated]] ECKey;
//class [[deprecated]] RSAKey;
class ECKey;
class RSAKey;
class PKCS12Container;
class X509Certificate;


class Crypto_API EVPPKey
	/// Utility class for conversion of native keys to EVP.
	/// Currently, only RSA and EC keys are supported.
{
public:
	explicit EVPPKey(const std::string& ecCurveName);
		/// Constructs EVPPKey from ECC curve name.
		///
		/// Only EC keys can be wrapped by an EVPPKey
		/// created using this constructor.

	explicit EVPPKey(const char* ecCurveName);
		/// Constructs EVPPKey from ECC curve name.
		///
		/// Only EC keys can be wrapped by an EVPPKey
		/// created using this constructor.

	explicit EVPPKey(const X509Certificate& cert);
		/// Constructs EVPPKey from the given certificate.

	explicit EVPPKey(const PKCS12Container& cert);
		/// Constructs EVPPKey from the given container.

	EVPPKey(int type, int param);
		/// Creates the EVPPKey.
		/// Creates a new public/private keypair using the given parameters.
		/// Can be used to sign data and verify signatures.
		///
		/// Suported types:
		///   - EVP_PKEY_RSA
		///   - EVP_PKEY_EC
		///
		/// Parameters:
		///   - for EVP_PKEY_RSA: key length in bits
		///   - for EVP_PKEY_EC: curve NID

#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	explicit EVPPKey(const std::vector<unsigned char>* publicKey, const std::vector<unsigned char>* privateKey, unsigned long exponent, int type);
#endif
	
	explicit EVPPKey(EVP_PKEY* pEVPPKey);
		/// Constructs EVPPKey from EVP_PKEY pointer.
		/// The content behind the supplied pointer is internally duplicated.

#if !POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	template<typename K>
	explicit EVPPKey(K* pKey): _pEVPPKey(EVP_PKEY_new())
		/// Constructs EVPPKey from a "native" OpenSSL (RSA or EC_KEY),
		/// or a Poco wrapper (RSAKey, ECKey) key pointer.
	{
		if (_pEVPPKey == nullptr) throw OpenSSLException();
		setKey(pKey);
	}
#endif

	EVPPKey(const std::string& publicKeyFile, const std::string& privateKeyFile, const std::string& privateKeyPassphrase = "");
		/// Creates the EVPPKey, by reading public and private key from the given files and
		/// using the given passphrase for the private key. Can only by used for signing if
		/// a private key is available.

	EVPPKey(std::istream* pPublicKeyStream, std::istream* pPrivateKeyStream, const std::string& privateKeyPassphrase = "");
		/// Creates the EVPPKey. Can only by used for signing if pPrivKey
		/// is not null. If a private key file is specified, you don't need to
		/// specify a public key file. OpenSSL will auto-create it from the private key.

	EVPPKey(const EVPPKey& other);
		/// Copy constructor.

	EVPPKey(EVPPKey&& other) noexcept;
		/// Move constructor.
		/// The moved-from EVPPKey holds no key: it can be copied and assigned,
		/// handle() returns a null pointer, type() returns NID_undef,
		/// and calls that need the key throw NullPointerException.

	EVPPKey& operator = (const EVPPKey& other);
		/// Assignment operator.

	EVPPKey& operator = (EVPPKey&& other) noexcept;
		/// Assignment move operator.
		/// The moved-from EVPPKey holds no key (see the move constructor);
		/// a self-move leaves the EVPPKey unchanged.

	~EVPPKey();
		/// Destroys the EVPPKey.

	[[nodiscard]] bool operator == (const EVPPKey& other) const;
		/// Comparison operator.
		/// Returns true if public key components and parameters
		/// of the other key are equal to this key.
		///
		/// Works as expected when one key contains only public key,
		/// while the other one contains private (thus also public) key.
		///
		/// Throws an OpenSSLException if OpenSSL cannot compare the keys.

	[[nodiscard]] bool operator != (const EVPPKey& other) const;
		/// Comparison operator.
		/// Returns true if public key components and parameters
		/// of the other key are different from this key.
		///
		/// Works as expected when one key contains only public key,
		/// while the other one contains private (thus also public) key.
		///
		/// Throws an OpenSSLException if OpenSSL cannot compare the keys.

	void save(const std::string& publicKeyFile, const std::string& privateKeyFile = "", const std::string& privateKeyPassphrase = "") const;
		/// Exports the public and/or private keys to the given files.
		///
		/// If an empty filename is specified, the corresponding key
		/// is not exported.
		///
		/// On Unix platforms, only the owner can read and write a private key
		/// file that this function creates. The permissions of an existing file
		/// are kept.

	void save(std::ostream* pPublicKeyStream, std::ostream* pPrivateKeyStream = nullptr, const std::string& privateKeyPassphrase = "") const;
		/// Exports the public and/or private key to the given streams.
		///
		/// If a null pointer is passed for a stream, the corresponding
		/// key is not exported.

	[[nodiscard]] int type() const;
		/// Retuns the EVPPKey type NID.

	[[nodiscard]] const std::string& name() const;
		/// Retuns the EVPPKey name.

	[[nodiscard]] bool isSupported(int type) const;
		/// Returns true if OpenSSL type is supported

	[[nodiscard]] const EVP_PKEY* handle() const;
		/// Returns const pointer to the OpenSSL EVP_PKEY structure owned by
		/// the EVPPKey, or null if the EVPPKey holds no key.

	[[nodiscard]] EVP_PKEY* handle();
		/// Returns pointer to the OpenSSL EVP_PKEY structure owned by
		/// the EVPPKey, or null if the EVPPKey holds no key.

	static EVP_PKEY* duplicate(const EVP_PKEY* pFromKey, EVP_PKEY** pToKey);
		/// Duplicates pFromKey into *pToKey and returns
		/// the pointer to duplicated EVP_PKEY.

private:
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)	
	void setKeyFromParameters(OSSL_PARAM* parameters);
#endif
	static int type(const EVP_PKEY* pEVPPKey);
	void checkType();
	void newECKey(const char* group);
	void duplicate(EVP_PKEY* pEVPPKey);

#if !POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	void setKey(ECKey* pKey);
	void setKey(RSAKey* pKey);
	void setKey(EC_KEY* pKey);
	void setKey(RSA* pKey);
#endif

	static int passCB(char* buf, int size, int, void* pass);

	using PEM_read_BIO_Key_fn = EVP_PKEY* (*)(BIO*, EVP_PKEY**, pem_password_cb*, void*);
	using EVP_PKEY_get_Key_fn = void* (*)(EVP_PKEY*);

	// The following load*() functions are used by both native and EVP_PKEY type key
	// loading from a file or a stream.
	// When used for EVP key loading, getFunc is null (ie. native key is not extracted
	// from the loaded EVP_PKEY).
	template <typename K, typename F>
	static bool loadKey(K** ppKey,
		PEM_read_BIO_Key_fn readFunc,
		F getFunc,
		const std::string& keyFile,
		const std::string& pass = "")
	{
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
		// Native key extraction is only compiled for OpenSSL < 3.0; the RSA and
		// EC_KEY types are not even declared when deprecated APIs are disabled.
		poco_assert_dbg ((std::is_same_v<K, EVP_PKEY> && getFunc == nullptr));
#else
		poco_assert_dbg (((std::is_same_v<K, RSA> || std::is_same_v<K, EC_KEY>) && getFunc != nullptr) ||
						(std::is_same_v<K, EVP_PKEY> && getFunc == nullptr));
#endif
		poco_check_ptr (ppKey);
		poco_assert_dbg (*ppKey == nullptr);

		std::unique_ptr<BIO, decltype(&BIO_free)> pBIO(nullptr, &BIO_free);
		if (!keyFile.empty())
		{
			if (getFunc == nullptr) *ppKey = reinterpret_cast<K*>(EVP_PKEY_new());
			EVP_PKEY* pKey = getFunc != nullptr ? EVP_PKEY_new() : reinterpret_cast<EVP_PKEY*>(*ppKey);
			if (pKey != nullptr)
			{
				pBIO.reset(BIO_new_file(keyFile.c_str(), "rb"));
				if (pBIO != nullptr)
				{
					pem_password_cb* pCB = &passCB;
					void* pPassword = const_cast<char*>(pass.c_str());
					if (readFunc(pBIO.get(), &pKey, pCB, pPassword) != nullptr)
					{
						if(getFunc != nullptr)
						{
							*ppKey = static_cast<K*>(getFunc(pKey));
							EVP_PKEY_free(pKey);
						}
						else
						{
							poco_assert_dbg ((std::is_same_v<K, EVP_PKEY>));
							*ppKey = reinterpret_cast<K*>(pKey);
						}
						if (*ppKey == nullptr) goto error;
						return true;
					}
					EVP_PKEY_free(pKey);
					if (getFunc == nullptr) *ppKey = nullptr;
					goto error;
				}
				else
				{
					std::string msg = Poco::format("EVPPKey::loadKey('%s')\n", keyFile);
					getError(msg);
					EVP_PKEY_free(pKey);
					if (getFunc == nullptr) *ppKey = nullptr;
					throw IOException(msg);
				}
			}
			else goto error;
		}
		return false;

	error:
		std::string msg = Poco::format("EVPPKey::loadKey('%s')\n", keyFile);
		getError(msg);
		throw OpenSSLException(msg);
	}

	template <typename K, typename F>
	static bool loadKey(K** ppKey,
		PEM_read_BIO_Key_fn readFunc,
		F getFunc,
		std::istream* pIstr,
		const std::string& pass = "")
	{
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
		// Native key extraction is only compiled for OpenSSL < 3.0; the RSA and
		// EC_KEY types are not even declared when deprecated APIs are disabled.
		poco_assert_dbg ((std::is_same_v<K, EVP_PKEY> && getFunc == nullptr));
#else
		poco_assert_dbg (((std::is_same_v<K, RSA> || std::is_same_v<K, EC_KEY>) && getFunc != nullptr) ||
						(std::is_same_v<K, EVP_PKEY> && getFunc == nullptr));
#endif
		poco_check_ptr(ppKey);
		poco_assert_dbg(*ppKey == nullptr);

		BIO* pBIO = nullptr;
		if (pIstr != nullptr)
		{
			std::ostringstream ostr;
			Poco::StreamCopier::copyStream(*pIstr, ostr);
			std::string key = ostr.str();
			pBIO = BIO_new_mem_buf(const_cast<char*>(key.data()), static_cast<int>(key.size()));
			if (pBIO != nullptr)
			{
				if (getFunc == nullptr) *ppKey = reinterpret_cast<K*>(EVP_PKEY_new());
				EVP_PKEY* pKey = getFunc != nullptr ? EVP_PKEY_new() : reinterpret_cast<EVP_PKEY*>(*ppKey);
				if (pKey != nullptr)
				{
					pem_password_cb* pCB = &passCB;
					void* pPassword = const_cast<char*>(pass.c_str());
					if (readFunc(pBIO, &pKey, pCB, pPassword) != nullptr)
					{
						BIO_free(pBIO); pBIO = nullptr;
						if (getFunc != nullptr)
						{
							*ppKey = static_cast<K*>(getFunc(pKey));
							EVP_PKEY_free(pKey);
						}
						else
						{
							poco_assert_dbg ((std::is_same_v<K, EVP_PKEY>));
							*ppKey = reinterpret_cast<K*>(pKey);
						}
						if (*ppKey == nullptr) goto error;
						return true;
					}
					EVP_PKEY_free(pKey);
					if (getFunc == nullptr) *ppKey = nullptr;
					goto error;
				}
				else goto error;
			}
			else goto error;
		}
		return false;

	error:
		std::string msg = "EVPPKey::loadKey(istream)\n";
		getError(msg);
		if (pBIO != nullptr) BIO_free(pBIO);
		throw OpenSSLException(msg);
	}

	EVP_PKEY* _pEVPPKey = nullptr;
	static const std::map<int, std::string> KNOWN_TYPES;

	friend class ECKeyImpl;
	friend class RSAKeyImpl;
};


//
// inlines
//


inline bool EVPPKey::operator == (const EVPPKey& other) const
{
	poco_check_ptr (other._pEVPPKey);
	poco_check_ptr (_pEVPPKey);
	ERR_set_mark();
#if POCO_OPENSSL_VERSION_PREREQ(3, 0, 0)
	const int rc = EVP_PKEY_eq(_pEVPPKey, other._pEVPPKey);
#else
	const int rc = EVP_PKEY_cmp(_pEVPPKey, other._pEVPPKey);
#endif
	if (rc == 0 || rc == -1)
	{
		// A mismatch is a result, not a failure; OpenSSL 3 queues an error for keys of different types.
		ERR_pop_to_mark();
		return false;
	}
	ERR_clear_last_mark();
	if (rc == 1) return true;
	throw OpenSSLException("EVPPKey::operator ==(): OpenSSL cannot compare the keys");
}


inline bool EVPPKey::operator != (const EVPPKey& other) const
{
	return !(other == *this);
}


inline int EVPPKey::type(const EVP_PKEY* pEVPPKey)
{
	if (pEVPPKey == nullptr) return NID_undef;

	return EVP_PKEY_type(EVP_PKEY_base_id(pEVPPKey));
}


inline int EVPPKey::type() const
{
	return type(_pEVPPKey);
}


inline bool EVPPKey::isSupported(int type) const
{
	return type == EVP_PKEY_EC || type == EVP_PKEY_RSA;
}


inline const EVP_PKEY* EVPPKey::handle() const
{
	return _pEVPPKey;
}


inline EVP_PKEY* EVPPKey::handle()
{
	return _pEVPPKey;
}


} // namespace Poco::Crypto


#endif // Crypto_EVPPKeyImpl_INCLUDED
