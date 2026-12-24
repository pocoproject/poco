//
// ApacheRequestHandlerFactory.cpp
//
// Copyright (c) 2006-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "ApacheRequestHandlerFactory.h"
#include "ApacheConnector.h"
#include "Poco/Net/HTTPRequestHandler.h"
#include "Poco/StringTokenizer.h"
#include "Poco/Manifest.h"
#include "Poco/File.h"
#include <ranges>
#include <vector>


using Poco::StringTokenizer;
using Poco::FastMutex;


ApacheRequestHandlerFactory::ApacheRequestHandlerFactory() = default;


Poco::Net::HTTPRequestHandler* ApacheRequestHandlerFactory::createRequestHandler(const std::string& path, const Poco::Net::HTTPServerRequest& request)
{
	FastMutex::ScopedLock lock(_mutex);

	Poco::Net::HTTPRequestHandlerFactory* pFactory = findFactory(path);
	return pFactory != nullptr ? pFactory->createRequestHandler(request) : nullptr;
}


void ApacheRequestHandlerFactory::handleURIs(const std::string& uris)
{
	FastMutex::ScopedLock lock(_mutex);

	StringTokenizer st(uris, " \t", StringTokenizer::TOK_TRIM | StringTokenizer::TOK_IGNORE_EMPTY);
	StringTokenizer::Iterator it = st.begin();
	StringTokenizer::Iterator itEnd = st.end();
	std::string factoryName = (*it);
	it++;
	std::string dllName = (*it);
	it++;

	for (; it != itEnd; it++)
	{
		addRequestHandlerFactory(dllName, factoryName, *it);
	}
}


void ApacheRequestHandlerFactory::addRequestHandlerFactory(const std::string& dllPath, const std::string& factoryName, const std::string& uri)
{
	try
	{
		_loader.loadLibrary(dllPath);
		Poco::Net::HTTPRequestHandlerFactory* pFactory = _loader.classFor(factoryName).create();
		_requestHandlers.insert(std::make_pair(uri, pFactory));
	}
	catch (Poco::Exception& exc)
	{
		ApacheConnector::log(__FILE__, __LINE__, ApacheConnector::PRIO_ERROR, 0, exc.displayText().c_str());
	}
}


bool ApacheRequestHandlerFactory::mustHandle(const std::string& path)
{
	FastMutex::ScopedLock lock(_mutex);

	return findFactory(path) != nullptr;
}


Poco::Net::HTTPRequestHandlerFactory* ApacheRequestHandlerFactory::findFactory(const std::string& path) const
{
	// In reverse order, the longest of the matching paths comes first.
	for (const auto& [registered, pFactory]: _requestHandlers | std::views::reverse)
	{
		if (path.starts_with(registered)
			&& (path.size() == registered.size() || registered.ends_with('/') || path[registered.size()] == '/'))
		{
			return pFactory;
		}
	}

	return nullptr;
}
