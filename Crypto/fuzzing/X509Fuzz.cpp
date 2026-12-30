//
// X509Fuzz.cpp
//
// Feeds one DER X.509 certificate into Poco::Crypto::X509Certificate via an
// in-memory PEM wrapper, then exercises accessors and key extraction.
//
// Copyright (c) 2026, Aleph ONE Software Engineering LLC.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Crypto/Crypto.h"
#include "Poco/Crypto/CryptoException.h"
#include "Poco/Crypto/ECKey.h"
#include "Poco/Crypto/EVPPKey.h"
#include "Poco/Crypto/RSAKey.h"
#include "Poco/Crypto/X509Certificate.h"
#include "Poco/Base64Encoder.h"
#include "Poco/Exception.h"
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <set>
#include <sstream>
#include <string>


using namespace Poco;
using namespace Poco::Crypto;


namespace
{

	constexpr std::size_t MAX_INPUT_SIZE = 16384;

	template <typename F>
	void attempt(F f)
		/// Runs f and passes over OpenSSLException, IOException and
		/// NotImplementedException. Anything else is a finding.
	{
		try
		{
			f();
		}
		catch (const OpenSSLException&)
		{
		}
		catch (const IOException&)
		{
		}
		catch (const NotImplementedException&)
		{
		}
	}


	std::string derToPem(const std::string& der)
		/// Wraps DER certificate bytes as a PEM CERTIFICATE block in memory.
	{
		std::ostringstream pem;
		pem << "-----BEGIN CERTIFICATE-----\n";
		{
			Base64Encoder enc(pem);
			enc.write(der.data(), static_cast<std::streamsize>(der.size()));
			enc.close();
		}
		std::string encoded = pem.str();
		// The encoder ends a line after every 54 input bytes (72 characters),
		// so the output ends with a break exactly when the input length is a
		// multiple of 54; write the break in front of the END line only when
		// it is missing, or an empty line would make OpenSSL reject the block.
		if (encoded.back() != '\n')
			encoded += '\n';
		encoded += "-----END CERTIFICATE-----\n";
		return encoded;
	}
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
	if (size > MAX_INPUT_SIZE) return 0;

	[[maybe_unused]] static const bool initialized = []
	{
		initializeCrypto();
		return true;
	}();

	const std::string der(reinterpret_cast<const char*>(data), size);
	const std::string pem = derToPem(der);

	attempt([&]
	{
		std::istringstream in(pem);
		X509Certificate cert(in);

		static_cast<void>(cert.version());
		static_cast<void>(cert.serialNumber());
		static_cast<void>(cert.issuerName());
		static_cast<void>(cert.subjectName());
		static_cast<void>(cert.commonName());
		static_cast<void>(cert.issuerName(X509Certificate::NID_COMMON_NAME));
		static_cast<void>(cert.subjectName(X509Certificate::NID_PKCS9_EMAIL_ADDRESS));
		static_cast<void>(cert.subjectName(X509Certificate::NID_SERIAL_NUMBER));

		try
		{
			static_cast<void>(cert.validFrom());
		}
		catch (const SyntaxException&)
		{
		}
		catch (const NotImplementedException&)
		{
		}

		try
		{
			static_cast<void>(cert.expiresOn());
		}
		catch (const SyntaxException&)
		{
		}
		catch (const NotImplementedException&)
		{
		}

		try
		{
			static_cast<void>(cert.signatureAlgorithm());
		}
		catch (const OpenSSLException&)
		{
		}
		catch (const NotFoundException&)
		{
		}

		attempt([&]
		{
			std::string cn;
			std::set<std::string> domains;
			cert.extractNames(cn, domains);
		});
		attempt([&] { static_cast<void>(cert.fingerprint("SHA1")); });
		attempt([&] { static_cast<void>(cert.fingerprint("SHA256")); });

		try
		{
			static_cast<void>(cert.issuedBy(cert));
		}
		catch (const InvalidArgumentException&)
		{
		}

		static_cast<void>(cert.equals(cert));

		attempt([&]
		{
			EVPPKey key(cert);
		});
		attempt([&]
		{
			RSAKey key(cert);
		});
		attempt([&]
		{
			ECKey key(cert);
		});

		try
		{
			std::ostringstream out;
			cert.save(out);
			std::istringstream again(out.str());
			// OpenSSL cannot read back some certificates that it saved itself.
			try
			{
				X509Certificate copy(again);
				if (!cert.equals(copy))
				{
					std::cerr << "X509Fuzz: saved certificate does not equal the original" << '\n';
					std::abort();
				}
			}
			catch (const IOException&)
			{
			}
		}
		catch (const OpenSSLException&)
		{
			std::cerr << "X509Fuzz: save/restore round trip failed with OpenSSLException" << '\n';
			std::abort();
		}
		catch (const IOException&)
		{
			std::cerr << "X509Fuzz: save/restore round trip failed with IOException" << '\n';
			std::abort();
		}
		catch (const NotImplementedException&)
		{
			std::cerr << "X509Fuzz: save/restore round trip is not implemented" << '\n';
			std::abort();
		}
	});

	return 0;
}
