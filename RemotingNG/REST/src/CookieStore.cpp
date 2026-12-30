//
// CookieStore.cpp
//
// Library: RemotingNG/REST
// Package: REST
// Module:  CookieStore
//
// Copyright (c) 2006-2012, Applied Informatics Software Engineering GmbH.
// All rights reserved.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/RemotingNG/REST/CookieStore.h"


namespace Poco::RemotingNG::REST {


CookieStore::CookieStore() = default;

	
CookieStore::~CookieStore() = default;


void CookieStore::addCookies(Poco::Net::HTTPRequest& request)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	Poco::Timestamp now;
	Poco::Net::NameValueCollection cookies;
	for (const auto& entry: _cookies)
	{
		if (entry.second.expireTime == Poco::Timestamp(0) || now <= entry.second.expireTime)
		{
			cookies.add(entry.second.cookie.getName(), entry.second.cookie.getValue());
		}
	}
	if (!cookies.empty())
	{
		request.setCookies(cookies);
	}
}


void CookieStore::updateCookies(const Poco::Net::HTTPResponse& response)
{
	Poco::FastMutex::ScopedLock lock(_mutex);

	std::vector<Poco::Net::HTTPCookie> cookies;
	response.getCookies(cookies);
	Poco::Timestamp now;
	for (const auto& cookie: cookies)
	{
		if (cookie.getMaxAge() == -1)
		{
			CookieInfo ci;
			ci.cookie = cookie;
			ci.expireTime = 0;
			_cookies[cookie.getName()] = ci;
		}
		else if (cookie.getMaxAge() == 0)
		{
			_cookies.erase(cookie.getName());
		}
		else
		{
			CookieInfo ci;
			ci.cookie = cookie;
			ci.expireTime += cookie.getMaxAge()*Poco::Timestamp::resolution();
			_cookies[cookie.getName()] = ci;
		}	
	}
}


} // namespace Poco::RemotingNG::REST
