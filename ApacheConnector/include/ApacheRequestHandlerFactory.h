//
// ApacheRequestHandlerFactory.h
//
// Copyright (c) 2006-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ApacheConnector_ApacheRequestHandlerFactory_INCLUDED
#define ApacheConnector_ApacheRequestHandlerFactory_INCLUDED


#include "ApacheServerRequest.h"
#include "Poco/Net/HTTPRequestHandlerFactory.h"
#include "Poco/ClassLoader.h"
#include "Poco/Mutex.h"
#include <map>


class ApacheRequestHandlerFactory
	/// Creates request handlers with the factories that the
	/// AddPocoRequestHandler directive registers for paths.
{
public:
	ApacheRequestHandlerFactory();
		/// Constructs the ApacheRequestHandlerFactory

	[[nodiscard]] Poco::Net::HTTPRequestHandler* createRequestHandler(const std::string& path, const Poco::Net::HTTPServerRequest& request);
		/// Creates a new request handler for the given HTTP request with
		/// the factory that is registered for the path, see mustHandle().
		///
		/// Returns a null pointer if there is no such factory, or if
		/// the factory does not create a request handler.

	[[nodiscard]] bool mustHandle(const std::string& path);
		/// Returns true if a factory is registered for the path or for
		/// one above it. The path is the one that Apache has decoded
		/// and normalized (request_rec::uri).

	void handleURIs(const std::string& uris);
		/// Parses the given string for dllName, factoryName and the URIs to handle
		/// by the request-handler

	void addRequestHandlerFactory(const std::string& dllPath, const std::string& factoryName, const std::string& uri);
		/// Adds the request handler from the given dll with the given name and
		/// registers that handler with the given uri

private:
	typedef std::map<std::string, Poco::Net::HTTPRequestHandlerFactory*> RequestHandlerFactories;

	[[nodiscard]] Poco::Net::HTTPRequestHandlerFactory* findFactory(const std::string& path) const;
		/// Returns the factory with the longest matching path, or
		/// a null pointer. The mutex must be locked.

	RequestHandlerFactories _requestHandlers;
	Poco::ClassLoader<Poco::Net::HTTPRequestHandlerFactory> _loader;
	Poco::FastMutex _mutex;
};


#endif // ApacheConnector_ApacheRequestHandlerFactory_INCLUDED
