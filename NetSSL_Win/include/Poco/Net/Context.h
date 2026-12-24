//
// Context.h
//
// Library: NetSSL_Win
// Package: SSLCore
// Module:  Context
//
// Definition of the Context class.
//
// Copyright (c) 2006-2014, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef NetSSL_Context_INCLUDED
#define NetSSL_Context_INCLUDED


#include "Poco/Net/NetSSL.h"
#include "Poco/Net/X509Certificate.h"
#include "Poco/RefCountedObject.h"
#include "Poco/AutoPtr.h"
#include "Poco/Mutex.h"
#include <vector>
#if defined(POCO_OS_FAMILY_WINDOWS)
#include "Poco/UnWindows.h"
#include <wincrypt.h>
#include <subauth.h>
#include <schannel.h>
#ifndef SECURITY_WIN32
#define SECURITY_WIN32
#endif
#include <security.h>
#include <sspi.h>
#endif


namespace Poco::Net {


class NetSSL_Win_API Context: public Poco::RefCountedObject
	/// This class encapsulates context information for
	/// an SSL server or client, such as the certificate
	/// verification mode and which certificates and
	/// protocols to use.
	///
	/// The Context class is also used to control
	/// SSL session caching on the server and client side.
{
public:
	using Ptr = Poco::AutoPtr<Context>;

	enum class Usage
	{
		TLS_CLIENT_USE,     /// Context is used by a client for TLSv1 or higher. Use requireMinimumProtocol() or disableProtocols() to disable undesired older versions.
		TLS_SERVER_USE      /// Context is used by a server for TLSv1 or higher. Use requireMinimumProtocol() or disableProtocols() to disable undesired older versions.
	};

	using enum Usage;

	enum class VerificationMode
	{
		VERIFY_NONE    = 0,
			/// Server: The server will not send a client certificate
			/// request to the client, so the client will not send a certificate.
			///
			/// Client: If not using an anonymous cipher (by default disabled),
			/// the server will send a certificate which will be checked, but
			/// the result of the check will be ignored.

		VERIFY_RELAXED = 1,
			/// Server: The server sends a client certificate request to the
			/// client. The certificate returned (if any) is checked.
			/// If the verification process fails, the TLS/SSL handshake is
			/// immediately terminated with an alert message containing the
			/// reason for the verification failure.
			///
			/// Client: The server certificate is verified, if one is provided.
			/// If the verification process fails, the TLS/SSL handshake is
			/// immediately terminated with an alert message containing the
			/// reason for the verification failure.
			///
			/// With extended certificate verification,
			/// SecureStreamSocket::verifyPeerCertificate() does not verify the
			/// certificate if the peer host name (not resolved) is "localhost" or
			/// a loopback IP address literal and the socket is connected to a
			/// loopback address, unless SecureStreamSocket::attach() marked the
			/// socket as tunneled, as HTTPSClientSession does for a proxy tunnel.
			/// VERIFY_STRICT always verifies the certificate.

		VERIFY_STRICT  = 2,
			/// Server: If the client did not return a certificate, the TLS/SSL
			/// handshake is immediately terminated with a handshake failure
			/// alert.
			///
			/// Client: Same as VERIFY_RELAXED, but Windows also verifies the
			/// certificate during the handshake, with the root certificates of
			/// the system only. A server certificate that is trusted only because
			/// of addTrustedCert() is refused.

		VERIFY_ONCE    = 1
			/// Same as VERIFY_RELAXED (provided for interface compatibility with
			/// the OpenSSL implementation.
	};

	using enum VerificationMode;

	enum Protocols
	{
		PROTO_SSLV2   = 0x01,
		PROTO_SSLV3   = 0x02,
		PROTO_TLSV1   = 0x04,
		PROTO_TLSV1_1 = 0x08,
		PROTO_TLSV1_2 = 0x10,
		PROTO_TLSV1_3 = 0x20
	};

	enum Options
	{
		OPT_PERFORM_REVOCATION_CHECK    = 0x01,
			/// Check certificates against revocation list.
		OPT_TRUST_ROOTS_WIN_CERT_STORE  = 0x02,
			/// Trust root certificates from Windows root certificate store.
		OPT_USE_MACHINE_STORE           = 0x04,
			/// If specified, the windows machine certificate store is used (server only).
			/// Otherwise, the user's certificate store is used.
		OPT_USE_STRONG_CRYPTO           = 0x08,
			/// Disable known weak cryptographic algorithms, cipher suites, and
			/// SSL/TLS protocol versions that may be otherwise enabled for better interoperability.
		OPT_LOAD_CERT_FROM_FILE         = 0x10,
			/// Load certificate and private key from a PKCS #12 (.pfx) file,
			/// and not from the certificate store.
		OPT_USE_CERT_HASH               = 0x20,
			/// Find the certificate using thumbprint.
		OPT_DEFAULTS                    = OPT_PERFORM_REVOCATION_CHECK | OPT_TRUST_ROOTS_WIN_CERT_STORE | OPT_USE_STRONG_CRYPTO
	};

	Context(Usage usage,
		const std::string& certificateInfoOrPath,
		VerificationMode verMode = VERIFY_RELAXED,
		int options = OPT_DEFAULTS,
		const std::string& certificateStoreName = CERT_STORE_MY);
			/// Creates a Context.
			///
			///   * usage specifies whether the context is used by a client or server.
			///   * certificateInfoOrPath specifies either the subject name or thumbprint of the certificate to use,
			///     or the path of a PKCS #12 file containing the certificate and corresponding private key.
			///     If a subject name is specified, the certificate must be located in the certificate
			///     store specified by certificateStoreName. If a path is given, the OPT_LOAD_CERT_FROM_FILE
			///     option must be set.
			///   * verificationMode specifies whether and how peer certificates are validated.
			///   * options is a combination of Option flags.
			///   * certificateStoreName specifies the name of the Windows certificate store
			///     to use for loading the certificate. Predefined constants
			///     CERT_STORE_MY, CERT_STORE_ROOT, etc. can be used.
			///
			/// Note: you can use OpenSSL to convert a certificate and private key in PEM format
			/// into PKCS #12 format required to import into the Context:
			///
			///     openssl pkcs12 -export -inkey cert.key -in cert.crt -out cert.pfx

	Context(const Context&) = delete;
	Context& operator = (const Context&) = delete;

	~Context() override;
		/// Destroys the Context.

	[[nodiscard]] VerificationMode verificationMode() const;
		/// Returns the certificate verification mode.

	[[nodiscard]] Usage usage() const;
		/// Returns whether the context is for use by a client or by a server.

	[[nodiscard]] bool isForServerUse() const;
		/// Returns true iff the context is for use by a server.

	[[nodiscard]] bool sessionCacheEnabled() const;
		/// Returns true iff the session cache is enabled.

	void enableExtendedCertificateVerification(bool flag = true);
		/// Enable or disable the automatic post-connection
		/// extended certificate verification.
		///
		/// See X509Certificate::verify() for more information.

	[[nodiscard]] bool extendedCertificateVerificationEnabled() const;
		/// Returns true iff automatic extended certificate
		/// verification is enabled.

	[[nodiscard]] int options() const;
		/// Returns the options flags.

	void addTrustedCert(const Poco::Net::X509Certificate& cert);
		/// Adds a copy of the certificate to the trusted certificates.
		///
		/// A client needs VERIFY_RELAXED for this, see VERIFY_STRICT.

	void disableProtocols(int protocols);
		/// Disables the given protocols.
		///
		/// The protocols to be disabled are specified by OR-ing
		/// values from the Protocols enumeration, e.g.:
		///
		///   context.disableProtocols(PROTO_SSLV2 | PROTO_SSLV3);
		///
		/// Protocols disabled by an earlier call stay disabled.

	void requireMinimumProtocol(Protocols protocol);
		/// Disables all protocol version lower than the given one.
		/// To require at least TLS 1.2 or later:
		///
		///   context.requireMinimumProtocol(PROTO_TLSV1_2);
		///
		/// Replaces the minimum of an earlier call. Protocols disabled
		/// with disableProtocols() stay disabled.

	[[nodiscard]] Poco::Net::X509Certificate certificate();
		/// Loads or imports and returns the certificate specified in the constructor.
		///
		/// Throws a NoCertificateException if the certificate cannot
		/// be found or no certificate name has been provided in the constructor.
		///
		/// May also throw a filesystem-related exception if the certificate file
		/// cannot be found.

	[[nodiscard]] HCERTSTORE certificateStore() const;
		/// Returns a handle to the certificate store.

	[[nodiscard]] CredHandle& credentials();
		/// Returns a reference to the Schannel credentials for this Context.
		///
		/// Throws an SSLContextException if disableProtocols() and
		/// requireMinimumProtocol() leave no protocol version enabled.

	static const std::string CERT_STORE_MY;
	static const std::string CERT_STORE_ROOT;
	static const std::string CERT_STORE_TRUST;
	static const std::string CERT_STORE_CA;
	static const std::string CERT_STORE_USERDS;

protected:
	void init();
	void loadCertificate();
	void importCertificate();
	void importCertificate(const char* pBuffer, std::size_t size);
	SECURITY_STATUS acquireSchannelCredentials(CredHandle& credHandle) const;
	SECURITY_STATUS acquireSchannelCredentialsLegacy(CredHandle& credHandle) const;
	[[nodiscard]] DWORD proto() const;
	[[nodiscard]] DWORD disabledProtocols() const;

private:
	Usage                      _usage;
	Context::VerificationMode  _mode;
	int                        _options;
	int                        _disabledProtocols = 0;
	int                        _protocolsBelowMinimum = 0;
	bool                       _extendedCertificateVerification = true;
	std::string                _certInfoOrPath;
	std::string                _certStoreName;
	HCERTSTORE                 _hMemCertStore = nullptr;
	HCERTSTORE                 _hCollectionCertStore = nullptr;
	HCERTSTORE                 _hRootCertStore = nullptr;
	HCERTSTORE                 _hCertStore = nullptr;
	PCCERT_CONTEXT             _pCert = nullptr;
	CredHandle                 _hCreds;
	SecurityFunctionTableW&    _securityFunctions;
	mutable Poco::FastMutex    _mutex;
};


//
// inlines
//
inline Context::VerificationMode Context::verificationMode() const
{
	return _mode;
}


inline Context::Usage Context::usage() const
{
	return _usage;
}


inline int Context::options() const
{
	return _options;
}


inline bool Context::isForServerUse() const
{
	return _usage == TLS_SERVER_USE;
}


inline bool Context::extendedCertificateVerificationEnabled() const
{
	return _extendedCertificateVerification;
}


inline bool Context::sessionCacheEnabled() const
{
	return true;
		/// Session cache is always enabled with Schannel.
}


inline HCERTSTORE Context::certificateStore() const
{
	return _hCollectionCertStore;
}


} // namespace Poco::Net


#endif // NetSSL_Context_INCLUDED
