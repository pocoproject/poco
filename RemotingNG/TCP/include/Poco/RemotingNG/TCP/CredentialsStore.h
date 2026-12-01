//
// CredentialsStore.h
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  CredentialsStore
//
// Definition of the CredentialsStore class.
//
// Copyright (c) 2017, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef RemotingNG_TCP_CredentialsStore_INCLUDED
#define RemotingNG_TCP_CredentialsStore_INCLUDED


#include "Poco/RemotingNG/TCP/TCP.h"
#include "Poco/RemotingNG/Credentials.h"
#include "Poco/RefCountedObject.h"
#include "Poco/AutoPtr.h"
#include "Poco/Random.h"
#include "Poco/Mutex.h"
#include <cstddef>
#include <vector>


namespace Poco::RemotingNG::TCP {


class RemotingNGTCP_API CredentialsStore: public Poco::RefCountedObject
	/// This class holds authentication tokens and their
	/// associated credentials.
{
public:
	using Ptr = Poco::AutoPtr<CredentialsStore>;
	using CredentialsMap = std::map<Poco::UInt64, Credentials>;

	static constexpr std::size_t MAX_CHECKED_CREDENTIALS = 16;
		/// The number of credentials of a connection up to which they are
		/// compared with those of another connection and checked for a
		/// permission.

	CredentialsStore();
		/// Creates a CredentialsStore.

	~CredentialsStore() override;
		/// Destroys the CredentialsStore.

	[[nodiscard]] Poco::UInt64 addCredentials(const Credentials& creds);
		/// Adds the credentials and return a new authentication
		/// token representing them.
		///
		/// If the store holds at most MAX_CHECKED_CREDENTIALS credentials,
		/// and among them credentials with the same attributes and values,
		/// returns their token and adds nothing. A larger store adds the
		/// credentials without looking for equal ones.

	[[nodiscard]] const Credentials& getCredentials(Poco::UInt64 authToken) const;
		/// Returns the Credentials identified by the given
		/// authentication token.
		///
		/// Throws a Poco::NotFoundException if no Credentials
		/// are associated with the given authentication token.

	[[nodiscard]] std::vector<Credentials> credentials() const;
		/// Returns a copy of all credentials in the store.

	[[nodiscard]] std::size_t countCredentials() const;
		/// Returns the number of credentials in the store.

	[[nodiscard]] bool sharesCredentialsWith(const CredentialsStore& other) const;
		/// Returns true if both stores hold credentials with the same
		/// attributes, at least one, and the same values.
		///
		/// Returns false if either store holds more than
		/// MAX_CHECKED_CREDENTIALS credentials.

protected:
	[[nodiscard]] Poco::UInt64 generateAuthToken();

private:
	Poco::Random _random;
	CredentialsMap _credentials;
	mutable Poco::FastMutex _mutex;
};


} // namespace Poco::RemotingNG::TCP


#endif // RemotingNG_TCP_CredentialsStore_INCLUDED
