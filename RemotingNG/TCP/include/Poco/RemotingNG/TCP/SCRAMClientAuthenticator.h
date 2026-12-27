//
// SCRAMClientAuthenticator.h
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  SCRAMClientAuthenticator
//
// Definition of the SCRAMClientAuthenticator class.
//
// Copyright (c) 2017, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_TCP_SCRAMClientAuthenticator_INCLUDED
#define RemotingNG_TCP_SCRAMClientAuthenticator_INCLUDED


#include "Poco/RemotingNG/TCP/ClientAuthenticator.h"


namespace Poco::RemotingNG::TCP {


class RemotingNGTCP_API SCRAMClientAuthenticator: public ClientAuthenticator
	/// This ClientAuthenticator implementation provides the SCRAM-SHA-1
	/// (Salted Challenge Response Authentication Mechanism with SHA-1)
	/// authentication mechanism.
	///
	/// SCRAM specifies the authentication message exchange between the client
	/// and the server.
	/// It uses the PBKDF2 algorithm from the Public-Key Cryptography Standards (PKCS)
	/// and has the following features:
	///
	///   - The password is never transmitted in plain text, only a hash of the
	///     password is transmitted.
	///   - The server does not need to store the passwords in plain text (or
	///     encrypted); salted hashes of the passwords are sufficient.
	///   - The protocol allows for authenticating the client against the server
	///     and also authentication the server against the client.
{
public:
	using Ptr = Poco::AutoPtr<SCRAMClientAuthenticator>;

	static const std::string SCRAM_SHA1;
		/// The name of the mechanism is "SCRAM-SHA-1".

	static constexpr int MIN_ITERATIONS = 4096;
		/// The default smallest PBKDF2 iteration count accepted from the server
		/// (RFC 5802, section 5.1). continueAuthentication() throws
		/// Poco::RemotingNG::AuthenticationFailedException for a smaller one.

	explicit SCRAMClientAuthenticator(int minIterations = MIN_ITERATIONS);
		/// Creates the SCRAMClientAuthenticator, which refuses a server that
		/// announces fewer than minIterations PBKDF2 iterations.
		///
		/// A smaller minIterations is meant only for an existing server whose
		/// stored password hashes use fewer iterations, until its users have set
		/// new passwords.

	~SCRAMClientAuthenticator() override;
		/// Destroys the SCRAMClientAuthenticator.

	// ClientAuthenticator
	[[nodiscard]] std::string startAuthentication(Credentials& clientCredentials) override;
	[[nodiscard]] bool continueAuthentication(const Credentials& serverCredentials, Credentials& clientCredentials) override;
	[[nodiscard]] bool isComplete() const override;

protected:
	[[nodiscard]] std::string hashCredentials(const Credentials& creds);

	static const std::string DEFAULT_CRED_MD5_SALT;

	enum class State
	{
		STATE_INIT,
		STATE_START,
		STATE_CLIENT_AUTH,
		STATE_COMPLETE,
	};

	using enum State;

private:
	void reset();
		/// Forgets the credentials and the state of the conversation, so that
		/// the next startAuthentication() begins a new one.

	const int _minIterations;
	State _state = STATE_INIT;
	Credentials _creds;
	std::string _nonce;
	std::string _saltedPassword;
	std::string _authMessage;
};


} // namespace Poco::RemotingNG::TCP


#endif // RemotingNG_TCP_SCRAMClientAuthenticator_INCLUDED
