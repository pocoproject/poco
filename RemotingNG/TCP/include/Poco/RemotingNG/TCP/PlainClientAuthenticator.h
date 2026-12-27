//
// PlainClientAuthenticator.h
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  PlainClientAuthenticator
//
// Definition of the PlainClientAuthenticator class.
//
// Copyright (c) 2017, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_TCP_PlainClientAuthenticator_INCLUDED
#define RemotingNG_TCP_PlainClientAuthenticator_INCLUDED


#include "Poco/RemotingNG/TCP/ClientAuthenticator.h"


namespace Poco::RemotingNG::TCP {


class RemotingNGTCP_API PlainClientAuthenticator: public ClientAuthenticator
	/// A very simple ClientAuthenticator for username/password
	/// based plain-text authentication.
	///
	/// Since credentials are transferred in clear text, this
	/// should only be used over an encrypted transport.
{
public:
	using Ptr = Poco::AutoPtr<PlainClientAuthenticator>;

	static const std::string PLAIN;
		/// The name of the mechanism is "PLAIN".

	PlainClientAuthenticator();
		/// Creates the PlainClientAuthenticator.

	~PlainClientAuthenticator() override;
		/// Destroys the PlainClientAuthenticator.

	// ClientAuthenticator
	[[nodiscard]] std::string startAuthentication(Credentials& clientCredentials) override;
	[[nodiscard]] bool continueAuthentication(const Credentials& serverCredentials, Credentials& clientCredentials) override;
	[[nodiscard]] bool isComplete() const override;
};


} // namespace Poco::RemotingNG::TCP


#endif // RemotingNG_TCP_PlainClientAuthenticator_INCLUDED
