//
// SetSourceIP.cpp
//
// This sample demonstrates setSourceAddress() of the HTTPClientSession class,
// which selects the local address that a request is sent from.
//
// The address must belong to a network interface of the computer and have the address
// family (IPv4 or IPv6) of the server address. It does not select the interface: the
// routing table still does. To send the requests from an address through another
// interface than the default one, Linux needs a rule for the address:
//
//     ip rule add from <address> table <n>
//     ip route add default via <gateway> table <n>
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "Poco/Net/ConsoleCertificateHandler.h"
#include "Poco/Net/Context.h"
#include "Poco/Net/HTTPSClientSession.h"
#include "Poco/Net/InvalidCertificateHandler.h"
#include "Poco/Net/NetSSL.h"
#include "Poco/Net/PrivateKeyPassphraseHandler.h"
#include "Poco/Net/SSLManager.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/IPAddress.h"
#include "Poco/Net/NetException.h"
#include "Poco/Net/SocketAddress.h"
#include "Poco/Exception.h"
#include "Poco/Path.h"
#include "Poco/SharedPtr.h"
#include "Poco/StreamCopier.h"
#include "Poco/URI.h"
#include <iostream>
#include <memory>
#include <string>


using Poco::Net::ConsoleCertificateHandler;
using Poco::Net::Context;
using Poco::Net::HTTPClientSession;
using Poco::Net::HTTPRequest;
using Poco::Net::HTTPResponse;
using Poco::Net::HTTPSClientSession;
using Poco::Net::InvalidCertificateHandler;
using Poco::Net::IPAddress;
using Poco::Net::SocketAddress;
using Poco::Net::SSLManager;
using Poco::Path;
using Poco::SharedPtr;
using Poco::StreamCopier;
using Poco::URI;


class SSLInitializer
{
public:
	SSLInitializer();
	SSLInitializer(const SSLInitializer&) = delete;
	SSLInitializer(SSLInitializer&&) = delete;
	~SSLInitializer();
	SSLInitializer& operator = (const SSLInitializer&) = delete;
	SSLInitializer& operator = (SSLInitializer&&) = delete;
};


SSLInitializer::SSLInitializer()
{
	Poco::Net::initializeSSL();
}


SSLInitializer::~SSLInitializer()
{
	Poco::Net::uninitializeSSL();
}


int main(int argc, char** argv)
{
	SSLInitializer sslInitializer;

	if (argc != 3)
	{
		Path p(argv[0]);
		std::cerr << "usage: " << p.getBaseName() << " <source_address> <uri>" << std::endl;
		std::cerr << "       Send a request for <uri> from the local IP address <source_address>" << std::endl;
		std::cerr << "       and write the response to standard output." << std::endl;
		std::cerr << "       Works with http and https URIs." << std::endl;
		return 1;
	}

	try
	{
		// ask the user via console
		SharedPtr<InvalidCertificateHandler> pCertificateHandler = new ConsoleCertificateHandler(false);
		Context::Ptr pContext = new Context(Context::TLS_CLIENT_USE, "", Context::VERIFY_RELAXED, 9, true);
		SSLManager::instance().initializeClient(nullptr, pCertificateHandler, pContext);

		const URI uri(argv[2]);
		std::unique_ptr<HTTPClientSession> pSession;
		if (uri.getScheme() == "http")
			pSession = std::make_unique<HTTPClientSession>(uri.getHost(), uri.getPort());
		else if (uri.getScheme() == "https")
			pSession = std::make_unique<HTTPSClientSession>(uri.getHost(), uri.getPort());
		else
			throw Poco::UnknownURISchemeException(argv[2]);

		// with port 0, the system chooses the source port
		pSession->setSourceAddress(SocketAddress(IPAddress(argv[1]), 0));

		std::string path = uri.getPathAndQuery();
		if (path.empty()) path = "/";
		HTTPRequest request(HTTPRequest::HTTP_GET, path, HTTPRequest::HTTP_1_1);
		pSession->sendRequest(request);

		HTTPResponse response;
		std::istream& istr = pSession->receiveResponse(response);
		std::cout << response.getStatus() << " " << response.getReason() << std::endl;
		StreamCopier::copyStream(istr, std::cout);
		// A response that does not announce its length ends with the connection.
		const bool hasLength = response.hasContentLength() || response.getChunkedTransferEncoding();
		if (istr.bad() || (hasLength && !pSession->responseComplete()) || !std::cout.flush())
			throw Poco::Net::NetException("The response may be incomplete");
	}
	catch (const Poco::Exception& exc)
	{
		std::cerr << exc.displayText() << std::endl;
		return 1;
	}

	return 0;
}
