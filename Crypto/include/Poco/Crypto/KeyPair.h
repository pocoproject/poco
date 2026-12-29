//
// KeyPair.h
//
// Library: Crypto
// Package: CryptoCore
// Module:  KeyPair
//
// Definition of the KeyPair class.
//
// Copyright (c) 2008, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Crypto_KeyPair_INCLUDED
#define Crypto_KeyPair_INCLUDED


#include "Poco/Crypto/Crypto.h"
#include "Poco/Crypto/KeyPairImpl.h"


namespace Poco::Crypto {


class X509Certificate;


class Crypto_API KeyPair
	/// This is a parent class for classes storing a key pair, consisting
	/// of private and public key. Storage of the private key is optional.
	///
	/// If a private key is available, the KeyPair can be
	/// used for decrypting data (encrypted with the public key)
	/// or computing secure digital signatures.
	///
	/// Copies share the key. A move copies, so a moved-from KeyPair keeps its key.
{
public:
	enum class Type
	{
		KT_RSA = static_cast<int>(KeyPairImpl::KT_RSA_IMPL),
		KT_EC = static_cast<int>(KeyPairImpl::KT_EC_IMPL)
	};

	using enum Type;

	explicit KeyPair(KeyPairImpl::Ptr pKeyPairImpl = nullptr);
		/// Extracts the RSA public key from the given certificate.

	KeyPair(const KeyPair& other) noexcept;
		/// Copy constructor.

	KeyPair& operator = (const KeyPair& other) noexcept;
		/// Assignment.

	virtual ~KeyPair();
		/// Destroys the KeyPair.

	[[nodiscard]] virtual int size() const;
		/// Returns the RSA modulus size.

	virtual void save(const std::string& publicKeyPairFile,
		const std::string& privateKeyPairFile = "",
		const std::string& privateKeyPairPassphrase = "") const;
		/// Exports the public and private keys to the given files.
		///
		/// If an empty filename is specified, the corresponding key
		/// is not exported.
		///
		/// On Unix platforms, only the owner can read and write a private key
		/// file that this function creates. The permissions of an existing file
		/// are kept.

	virtual void save(std::ostream* pPublicKeyPairStream,
		std::ostream* pPrivateKeyPairStream = nullptr,
		const std::string& privateKeyPairPassphrase = "") const;
		/// Exports the public and private key to the given streams.
		///
		/// If a null pointer is passed for a stream, the corresponding
		/// key is not exported.

	[[nodiscard]] KeyPairImpl::Ptr impl() const;
		/// Returns the impl object.

	[[nodiscard]] const std::string& name() const;
		/// Returns key pair name

	[[nodiscard]] Type type() const;
		/// Returns key pair type

private:
	KeyPairImpl::Ptr _pImpl;
};


//
// inlines
//
inline int KeyPair::size() const
{
	return _pImpl->size();
}


inline void KeyPair::save(const std::string& publicKeyFile,
	const std::string& privateKeyFile,
	const std::string& privateKeyPassphrase) const
{
	_pImpl->save(publicKeyFile, privateKeyFile, privateKeyPassphrase);
}


inline void KeyPair::save(std::ostream* pPublicKeyStream,
	std::ostream* pPrivateKeyStream,
	const std::string& privateKeyPassphrase) const
{
	_pImpl->save(pPublicKeyStream, pPrivateKeyStream, privateKeyPassphrase);
}


inline const std::string& KeyPair::name() const
{
	return _pImpl->name();
}


inline KeyPairImpl::Ptr KeyPair::impl() const
{
	return _pImpl;
}


inline KeyPair::Type KeyPair::type() const
{
	return static_cast<KeyPair::Type>(impl()->type());
}


} // namespace Poco::Crypto


#endif // Crypto_KeyPair_INCLUDED
