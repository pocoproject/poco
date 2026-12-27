//
// X509Certificate.h
//
// Library: NetSSL_OpenSSL
// Package: SSLCore
// Module:  X509Certificate
//
// Definition of the X509Certificate class.
//
// Copyright (c) 2006-2009, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef NetSSL_X509Certificate_INCLUDED
#define NetSSL_X509Certificate_INCLUDED


#include "Poco/Net/NetSSL.h"
#include "Poco/Net/SocketDefs.h"
#include "Poco/Crypto/X509Certificate.h"
#include "Poco/DateTime.h"
#include "Poco/SharedPtr.h"
#include <set>


namespace Poco::Net {


class HostEntry;


class NetSSL_API X509Certificate: public Poco::Crypto::X509Certificate
	/// This class extends Poco::Crypto::X509Certificate with the
	/// feature to validate a certificate.
{
public:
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

	X509Certificate(X509* pCert, bool shared);
		/// Creates the X509Certificate from an existing
		/// OpenSSL certificate. Ownership is taken of
		/// the certificate. If shared is true, the
		/// certificate's reference count is incremented.

	explicit X509Certificate(const Poco::Crypto::X509Certificate& cert);
		/// Creates the certificate by copying another one.

	X509Certificate(const X509Certificate& cert);
		/// Creates the certificate by copying another one.

	X509Certificate(X509Certificate&& cert) noexcept;
		/// Creates the certificate by moving another one.
		/// The moved-from certificate holds no OpenSSL certificate, as a moved-from Poco::Crypto::X509Certificate.

	X509Certificate& operator = (const Poco::Crypto::X509Certificate& cert);
		/// Assigns a certificate.

	X509Certificate& operator = (const X509Certificate& cert);
		/// Assigns a certificate.

	X509Certificate& operator = (X509Certificate&& cert) noexcept;
		/// Moves a certificate.
		/// The moved-from certificate holds no OpenSSL certificate, as a moved-from Poco::Crypto::X509Certificate.

	~X509Certificate();
		/// Destroys the X509Certificate.

	[[nodiscard]] bool verify(const std::string& hostName) const;
		/// Verifies the validity of the certificate against the host name.
		///
		/// For this check to be successful, the certificate must contain
		/// a domain name that matches the domain name
		/// of the host.
		///
		/// A wildcard must be the complete leftmost label ("*.example.com");
		/// a partial wildcard ("f*.example.com") matches no host name.
		/// The common name of the subject is not considered.
		/// A host name that contains a NUL character, a '*' or an empty label never matches.
		/// An internationalized host name in UTF-8 is encoded with DNS::encodeIDN()
		/// first; one that cannot be encoded never matches.
		///
		/// If hostName is an IP address, it matches only an IP address
		/// in the subject alternative names.
		///
		/// Returns true if verification succeeded, or false otherwise.

	[[nodiscard]] static bool verify(const Poco::Crypto::X509Certificate& cert, const std::string& hostName);
		/// Verifies the validity of the certificate against the host name.
		///
		/// For this check to be successful, the certificate must contain
		/// a domain name that matches the domain name
		/// of the host.
		///
		/// A wildcard must be the complete leftmost label ("*.example.com");
		/// a partial wildcard ("f*.example.com") matches no host name.
		/// The common name of the subject is not considered.
		/// A host name that contains a NUL character, a '*' or an empty label never matches.
		/// An internationalized host name in UTF-8 is encoded with DNS::encodeIDN()
		/// first; one that cannot be encoded never matches.
		///
		/// If hostName is an IP address, it matches only an IP address
		/// in the subject alternative names.
		///
		/// Returns true if verification succeeded, or false otherwise.

protected:
	[[nodiscard]] static bool containsWildcards(const std::string& commonName);
	[[nodiscard]] static bool matchWildcard(const std::string& alias, const std::string& hostName);

private:
	static constexpr int NAME_BUFFER_SIZE = 256;
};


} // namespace Poco::Net


#endif // NetSSL_X509Certificate_INCLUDED
