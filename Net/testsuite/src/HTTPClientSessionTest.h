//
// HTTPClientSessionTest.h
//
// Definition of the HTTPClientSessionTest class.
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPClientSessionTest_INCLUDED
#define HTTPClientSessionTest_INCLUDED


#include "Poco/Net/Net.h"
#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/StreamSocket.h"
#include "CppUnit/TestCase.h"
#include <string>


class HTTPClientSessionTest: public CppUnit::TestCase
{
public:
	HTTPClientSessionTest(const std::string& name);
	~HTTPClientSessionTest();

	void testGetSmall();
	void testGetSmallUnix();
	void testGetLarge();
	void testHead();
	void testPostSmallIdentity();
	void testPostLargeIdentity();
	void testPostSmallChunked();
	void testPostLargeChunked();
	void testKeepAlive();
	void testTrailer();
	void testProxy();
	void testProxyAuth();
	void testBypassProxy();
	void testExpectContinue();
	void testExpectContinueFail();
	void testServerResetReconnects();
	void testResetDropsIncompleteRequest();
	void testResetDropsCompleteRequest();
	void testDestructorAfterResetSendsNothing();
	void testAbortDropsRequest();
	void testAbortAfterServerResetDropsRequest();
	void testProxyTunnelDropsRequest();

	void setUp();
	void tearDown();

	static CppUnit::Test* suite();

private:
	using CloseFunction = void (Poco::Net::HTTPClientSession::*)();

	void assertRequestDropped(Poco::Net::HTTPRequest& request, const std::string& body, CloseFunction close);
		/// Calls close, which is reset() or abort(), while request and body are still in the
		/// buffer of the request stream. Checks that the server receives only the request sent after it.

	void resetConnection(Poco::Net::StreamSocket& peer, Poco::Net::HTTPClientSession& session);
		/// Resets the connection of the session and waits until the client has noticed it.

	std::string receiveHeader(Poco::Net::StreamSocket& peer);
		/// Returns the data received until the end of a request header.

	std::string receiveUntilClosed(Poco::Net::StreamSocket& peer);
		/// Returns all data received until the client closes the connection.
};


#endif // HTTPClientSessionTest_INCLUDED
