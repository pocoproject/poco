//
// HTTPSClientSessionTest.h
//
// Definition of the HTTPSClientSessionTest class.
//
// Copyright (c) 2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef HTTPSClientSessionTest_INCLUDED
#define HTTPSClientSessionTest_INCLUDED


#include "Poco/Net/Net.h"
#include "CppUnit/TestCase.h"


namespace Poco::Net {

class HTTPSClientSession;

} // namespace Poco::Net


class HTTPSClientSessionTest: public CppUnit::TestCase
{
public:
	explicit HTTPSClientSessionTest(const std::string& name);
	~HTTPSClientSessionTest() override;

	void testFromSocket();
	void testGetSmall();
	void testSourceAddress();
	void testGetLarge();
	void testHead();
	void testPostSmallIdentity();
	void testPostLargeIdentity();
	void testPostSmallChunked();
	void testPostLargeChunked();
	void testPostLargeChunkedKeepAlive();
	void testKeepAlive();
	void testInterop();
	void testAbortDropsRequest();
	void testMultipleSSLInit();
	void testProxy();
	void testCachedSession();
	void testUnknownContentLength();
	void testServerAbort();
	void testServerAbortContentLength();
	void testServerAbortChunked();
	void testServerAbortChunkedFraming();
	void testServerAbortHeader();
	void testProxyConfig();
	void testProxySetters();
	void testStalledPeerTimeout();
	void testHttpsProxyTunnel();
	void testGlobalHttpsProxyTunnel();
	void testHttpsProxyTunnelVerifiesTargetName();
	void testHttpsProxyTunnelClosed();
	void testHttpsProxyTunnelStalled();
	void testHttpsProxyTunnelCorruptedRecord();
	void testHttpsProxyTunnelClosedInBody();
	void testHttpsProxyTunnelCloseEndsHandshake();
	void testChunkedTerminatorInPendingTLSDataKeepsConnection();
	void testHttpsProxyTunnelReconnectDiscardsBufferedData();
	void testReconnectChecksNewHost();
	void testReconnectKeepsSocketPeerHostName();
	void testReconnectResumesSessionOfSameHost();
	void testReconnectOffersGivenSessionToSameHostOnly();
	void testResolvedAddressVerifiesHostName();
	void testSessionPool();
	void testDecryptedStrayDataPreventsReuse();

	void setUp() override;
	void tearDown() override;

	static CppUnit::Test* suite();

private:
	bool getSmallReusesSession(Poco::Net::HTTPSClientSession& session, const std::string& host);
		/// Resets session, sets host, gets /small, checks the body and
		/// returns whether the TLS session was resumed.
};


#endif // HTTPSClientSessionTest_INCLUDED
