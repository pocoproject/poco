//
// X509Certificate.h
//
// Library: Crypto
// Package: Certificate
// Module:  X509Certificate
//
// Definition of the X509Certificate class.
//
// Copyright (c) 2006-2009, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef Crypto_X509Certificate_INCLUDED
#define Crypto_X509Certificate_INCLUDED


#include "Poco/Crypto/Crypto.h"
#include "Poco/Crypto/OpenSSLInitializer.h"
#include "Poco/DigestEngine.h"
#include "Poco/DateTime.h"
#include "Poco/SharedPtr.h"
#include <vector>
#include <set>
#include <istream>
#include <limits>
#include <openssl/ssl.h>


namespace Poco::Crypto {


class Crypto_API X509Certificate
	/// This class represents a X509 Certificate.
{
public:
	using List = std::vector<X509Certificate>;

	enum class NID
		/// Name identifier for extracting information from
		/// a certificate subject's or issuer's distinguished name.
	{
		NID_COMMON_NAME = 13,
		NID_COUNTRY = 14,
		NID_LOCALITY_NAME = 15,
		NID_STATE_OR_PROVINCE = 16,
		NID_ORGANIZATION_NAME = 17,
		NID_ORGANIZATION_UNIT_NAME = 18,
		NID_PKCS9_EMAIL_ADDRESS = 48,
		NID_SERIAL_NUMBER = 105
	};

	using enum NID;

	explicit X509Certificate(std::istream& istr);
		/// Creates the X509Certificate object by reading
		/// a certificate in PEM format from a stream.

	explicit X509Certificate(const std::string& path);
		/// Creates the X509Certificate object by reading
		/// a certificate in PEM format from a file.

	explicit X509Certificate(X509* pCert);
		/// Creates the X509Certificate from an existing
		/// OpenSSL certificate. Ownership is taken of
		/// the certificate.
		///
		/// Ownership is taken also if the constructor throws:
		/// the certificate is then freed, and the caller must not use or free it.

	X509Certificate(X509* pCert, bool shared);
		/// Creates the X509Certificate from an existing
		/// OpenSSL certificate. Ownership is taken of
		/// the certificate. If shared is true, the
		/// certificate's reference count is incremented.
		///
		/// If shared is false, ownership is taken also if the constructor
		/// throws, and the certificate is then freed. If shared is true and the
		/// constructor throws, any reference added by the constructor is released,
		/// so the caller keeps its own reference and must still free it.

	X509Certificate(const X509Certificate& cert);
		/// Creates the certificate by copying another one.

	X509Certificate(X509Certificate&& cert) noexcept;
		/// Creates the certificate by moving another one.
		/// The moved-from certificate holds no OpenSSL certificate: certificate()
		/// and dup() return a null pointer, and calls that need the OpenSSL
		/// certificate throw NullPointerException.

	X509Certificate& operator = (const X509Certificate& cert);
		/// Assigns a certificate.

	X509Certificate& operator = (X509Certificate&& cert) noexcept;
		/// Move assignment.
		/// The moved-from certificate holds no OpenSSL certificate (see the move
		/// constructor); a self-move leaves the certificate unchanged.

	void swap(X509Certificate& cert) noexcept;
		/// Exchanges the certificate with another one.

	~X509Certificate();
		/// Destroys the X509Certificate.

	[[nodiscard]] long version() const;
		/// Returns the version of the certificate.
		/// Returns 0 if the version field of the certificate cannot be represented.

	[[nodiscard]] const std::string& serialNumber() const;
		/// Returns the certificate serial number as a
		/// string in decimal encoding.

	[[nodiscard]] const std::string& issuerName() const;
		/// Returns the certificate issuer's distinguished name.

	[[nodiscard]] std::string issuerName(NID nid) const;
		/// Extracts the information specified by the given
		/// NID (name identifier) from the certificate issuer's
		/// distinguished name, converted to UTF-8 if possible.
		/// The value can contain NUL characters.

	[[nodiscard]] const std::string& subjectName() const;
		/// Returns the certificate subject's distinguished name.

	[[nodiscard]] std::string subjectName(NID nid) const;
		/// Extracts the information specified by the given
		/// NID (name identifier) from the certificate subject's
		/// distinguished name, converted to UTF-8 if possible.
		/// The value can contain NUL characters.

	[[nodiscard]] std::string commonName() const;
		/// Returns the common name stored in the certificate
		/// subject's distinguished name, converted to UTF-8 if
		/// possible. The value can contain NUL characters.

	void extractNames(std::string& commonName, std::set<std::string>& domainNames) const;
		/// Extracts the common name and the alias domain names from the
		/// certificate.
		///
		/// Throws an OpenSSLException if the subjectAltName extension
		/// is present more than once or cannot be decoded.

	[[nodiscard]] Poco::DateTime validFrom() const;
		/// Returns the date and time the certificate is valid from.

	[[nodiscard]] Poco::DateTime expiresOn() const;
		/// Returns the date and time the certificate expires.

	[[nodiscard]] Poco::DigestEngine::Digest fingerprint(const std::string& algorithm = "SHA1") const;
		/// Computes and returns the fingerprint of the certificate,
		/// using the given algorithm. The algorithm must be supported
		/// by OpenSSL, e.g., "SHA1" or "SHA256".

	void save(std::ostream& stream) const;
		/// Writes the certificate to the given stream.
		/// The certificate is written in PEM format.

	void save(const std::string& path) const;
		/// Writes the certificate to the file given by path.
		/// The certificate is written in PEM format.

	[[nodiscard]] bool issuedBy(const X509Certificate& issuerCertificate) const;
		/// Checks whether the certificate has been issued by
		/// the issuer given by issuerCertificate. This can be
		/// used to validate a certificate chain.
		///
		/// Verifies if the certificate has been signed with the
		/// issuer's private key, using the public key from the issuer
		/// certificate.
		///
		/// Returns true if verification against the issuer certificate
		/// was successful, false otherwise.

	[[nodiscard]] bool equals(const X509Certificate& otherCertificate) const;
		/// Checks whether the certificate is equal to
		/// the other certificate, by comparing the hashes
		/// of both certificates.
		///
		/// Returns true if both certificates are identical,
		/// otherwise false.

	[[nodiscard]] const X509* certificate() const;
		/// Returns the underlying OpenSSL certificate.

	[[nodiscard]] X509* dup() const;
		/// Duplicates and returns the underlying OpenSSL certificate. Note that
		/// the caller assumes responsibility for the lifecycle of the created
		/// certificate.
		///
		/// Throws an OpenSSLException if the certificate cannot be duplicated.
		/// Returns a null pointer for a certificate that has been moved from.

	[[nodiscard]] std::string signatureAlgorithm() const;
		/// Returns the certificate signature algorithm long name.

	void print(std::ostream& out) const;
		/// Prints the certificate information to ostream.

	static List readPEM(const std::string& pemFileName);
		/// Reads and returns a list of certificates from
		/// the specified PEM file.
		///
		/// Throws an OpenSSLException if the file contains no certificate
		/// or an entry that cannot be read.

	static void writePEM(const std::string& pemFileName, const List& list);
		/// Writes the list of certificates to the specified PEM file.

protected:
	void load(std::istream& stream);
		/// Loads the certificate from the given stream. The
		/// certificate must be in PEM format.

	void load(const std::string& path);
		/// Loads the certificate from the given file. The
		/// certificate must be in PEM format.

	void init();
		/// Extracts issuer and subject name from the certificate.

private:
	[[nodiscard]] X509* checkedCertificate() const;
		/// Returns the OpenSSL certificate.
		/// Throws NullPointerException if the certificate has been moved from.

	std::string _issuerName;
	std::string _subjectName;
	std::string _serialNumber;
	X509*       _pCert;
	OpenSSLInitializer _openSSLInitializer;
};


//
// inlines
//


inline long X509Certificate::version() const
{
	// This is defined by standards (X.509 et al) to be
	// one less than the certificate version.
	// So, eg. the field of a version 3 certificate holds 2.
	// X509_get_version() returns -1 for a field that does not fit into a long,
	// and the largest long cannot be incremented, so both give 0.
	const long field = X509_get_version(checkedCertificate());
	if (field == std::numeric_limits<long>::max()) return 0;
	return field + 1;
}


inline const std::string& X509Certificate::serialNumber() const
{
	return _serialNumber;
}


inline const std::string& X509Certificate::issuerName() const
{
	return _issuerName;
}


inline const std::string& X509Certificate::subjectName() const
{
	return _subjectName;
}


inline const X509* X509Certificate::certificate() const
{
	return _pCert;
}


inline X509* X509Certificate::checkedCertificate() const
{
	poco_check_ptr(_pCert);
	return _pCert;
}


} // namespace Poco::Crypto


#endif // Crypto_X509Certificate_INCLUDED
