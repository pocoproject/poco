//
// CredentialsStore.cpp
//
// Library: RemotingNG/TCP
// Package: TCP
// Module:  CredentialsStore
//
// Copyright (c) 2017, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RemotingNG/TCP/CredentialsStore.h"
#include "Poco/Exception.h"
#include <algorithm>
#include <ranges>


namespace Poco::RemotingNG::TCP {


namespace
{
	[[nodiscard]] bool equalCredentials(const Credentials& creds1, const Credentials& creds2)
		/// Returns true if both have the same attributes with the same values.
	{
		const std::vector<std::string> names = creds1.enumerateAttributes();
		return names == creds2.enumerateAttributes() && std::ranges::all_of(names, [&creds1, &creds2](const std::string& name)
		{
			return creds1.getAttribute(name) == creds2.getAttribute(name);
		});
	}
}


CredentialsStore::CredentialsStore()
{
	_random.seed();
}

	
CredentialsStore::~CredentialsStore() = default;

	
Poco::UInt64 CredentialsStore::addCredentials(const Credentials& creds)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	// Every Transport and every event subscription of a client authenticates
	// on the connection: the store must not grow with each of them.
	// The search is linear, and the client decides how many credentials
	// a connection holds, so a large store is not searched.
	if (_credentials.size() <= MAX_CHECKED_CREDENTIALS)
	{
		const auto it = std::ranges::find_if(_credentials, [&creds](const CredentialsMap::value_type& entry)
		{
			return equalCredentials(entry.second, creds);
		});
		if (it != _credentials.end()) return it->first;
	}

	Poco::UInt64 authToken = generateAuthToken();
	_credentials[authToken] = creds;
	return authToken;
}

	
const Credentials& CredentialsStore::getCredentials(Poco::UInt64 authToken) const
{
	Poco::FastMutex::ScopedLock lock(_mutex);
	
	CredentialsMap::const_iterator it = _credentials.find(authToken);
	if (it != _credentials.end())
	{
		return it->second;
	}
	else throw Poco::NotFoundException();
}


std::vector<Credentials> CredentialsStore::credentials() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	const auto values = std::views::values(_credentials);
	return std::vector<Credentials>(values.begin(), values.end());
}


std::size_t CredentialsStore::countCredentials() const
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	return _credentials.size();
}


bool CredentialsStore::sharesCredentialsWith(const CredentialsStore& other) const
{
	std::vector<Credentials> otherCredentials;
	{
		// A copy, so that the lock of one store is never taken inside the other's.
		Poco::FastMutex::ScopedLock otherLock(other._mutex);

		// The caller holds the mutex of an EventDispatcher, and the client decides
		// how many credentials its connection holds.
		if (other._credentials.size() > MAX_CHECKED_CREDENTIALS) return false;
		const auto values = std::views::values(other._credentials);
		otherCredentials.assign(values.begin(), values.end());
	}

	Poco::FastMutex::ScopedLock lock(_mutex);

	if (_credentials.size() > MAX_CHECKED_CREDENTIALS) return false;

	return std::ranges::any_of(std::views::values(_credentials), [&otherCredentials](const Credentials& creds)
	{
		// An Authenticator may store empty credentials for every user.
		return creds.countAttributes() > 0 && std::ranges::any_of(otherCredentials, [&creds](const Credentials& otherCreds)
		{
			return equalCredentials(creds, otherCreds);
		});
	});
}


Poco::UInt64 CredentialsStore::generateAuthToken()
{
	Poco::UInt64 token = 0;
	do
	{
		Poco::UInt32 r1 = _random.next();
		Poco::UInt32 r2 = _random.next();
		Poco::UInt32 r3 = _random.next();
		token = static_cast<Poco::UInt64>(r1)*static_cast<Poco::UInt64>(r2);
		token ^= static_cast<Poco::UInt64>(r3) << 32;
	}
	while (token == 0 || _credentials.find(token) != _credentials.end());
	return token;
}


} // namespace Poco::RemotingNG::TCP


