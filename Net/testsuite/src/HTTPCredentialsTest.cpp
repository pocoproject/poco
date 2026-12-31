//
// HTTPCredentialsTest.cpp
//
// Copyright (c) 2005-2006, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "HTTPCredentialsTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/Net/HTTPBasicCredentials.h"
#include "Poco/Net/HTTPAuthenticationParams.h"
#include "Poco/Net/HTTPDigestCredentials.h"
#include "Poco/Net/HTTPCredentials.h"
#include "Poco/Net/NetException.h"
#include "Poco/DigestEngine.h"
#include "Poco/MD5Engine.h"
#include "Poco/Timestamp.h"
#include "Poco/URI.h"
#include <utility>
#include <vector>


using Poco::Net::HTTPRequest;
using Poco::Net::HTTPResponse;
using Poco::Net::HTTPBasicCredentials;
using Poco::Net::HTTPAuthenticationParams;
using Poco::Net::HTTPDigestCredentials;
using Poco::Net::HTTPCredentials;
using Poco::Net::NotAuthenticatedException;


HTTPCredentialsTest::HTTPCredentialsTest(const std::string& name): CppUnit::TestCase(name)
{
}


HTTPCredentialsTest::~HTTPCredentialsTest() = default;


void HTTPCredentialsTest::testBasicCredentials()
{
	HTTPRequest request;
	assertTrue (!request.hasCredentials());

	HTTPBasicCredentials cred("user", "secret");
	cred.authenticate(request);
	assertTrue (request.hasCredentials());
	std::string scheme;
	std::string info;
	request.getCredentials(scheme, info);
	assertTrue (scheme == "Basic");
	assertTrue (info == "dXNlcjpzZWNyZXQ=");

	HTTPBasicCredentials cred2(request);
	assertTrue (cred2.getUsername() == "user");
	assertTrue (cred2.getPassword() == "secret");
}


void HTTPCredentialsTest::testProxyBasicCredentials()
{
	HTTPRequest request;
	assertTrue (!request.hasProxyCredentials());

	HTTPBasicCredentials cred("user", "secret");
	cred.proxyAuthenticate(request);
	assertTrue (request.hasProxyCredentials());
	std::string scheme;
	std::string info;
	request.getProxyCredentials(scheme, info);
	assertTrue (scheme == "Basic");
	assertTrue (info == "dXNlcjpzZWNyZXQ=");
}


void HTTPCredentialsTest::testBadCredentials()
{
	HTTPRequest request;

	std::string scheme;
	std::string info;
	try
	{
		request.getCredentials(scheme, info);
		fail("no credentials - must throw");
	}
	catch (NotAuthenticatedException&)
	{
	}

	request.setCredentials("Test", "SomeData");
	request.getCredentials(scheme, info);
	assertTrue (scheme == "Test");
	assertTrue (info == "SomeData");

	try
	{
		HTTPBasicCredentials cred(request);
		fail("bad scheme - must throw");
	}
	catch (NotAuthenticatedException&)
	{
	}
}


void HTTPCredentialsTest::testBasicCredentialsNoPadding()
{
	const std::string username("user");
	const std::vector<std::pair<std::string, std::string>> cases = {
		{"dXNlcjpzM2NyM3Q=", "s3cr3t"},
		{"dXNlcjpzM2NyM3Q", "s3cr3t"},
		{"dXNlcjpwdw==", "pw"},
		{"dXNlcjpwdw", "pw"},
		{"dXNlcjpwdw=", "pw"},
		{"dXNlcjpzM2Ny", "s3cr"}
	};
	for (const auto& [authInfo, password]: cases)
	{
		HTTPBasicCredentials cred(authInfo);
		assertEqual (username, cred.getUsername());
		assertEqual (password, cred.getPassword());
	}

	HTTPRequest request;
	request.setCredentials("Basic", "dXNlcjpwdw");
	HTTPBasicCredentials cred(request);
	assertEqual (username, cred.getUsername());
	assertEqual ("pw", cred.getPassword());
}


void HTTPCredentialsTest::testAuthenticationParams()
{
	const std::string authInfo("nonce=\"212573bb90170538efad012978ab811f%lu\", realm=\"TestDigest\", response=\"40e4889cfbd0e561f71e3107a2863bc4\", uri=\"/digest/\", username=\"user\"");
	HTTPAuthenticationParams params(authInfo);

	assertTrue (params["nonce"] == "212573bb90170538efad012978ab811f%lu");
	assertTrue (params["realm"] == "TestDigest");
	assertTrue (params["response"] == "40e4889cfbd0e561f71e3107a2863bc4");
	assertTrue (params["uri"] == "/digest/");
	assertTrue (params["username"] == "user");
	assertTrue (params.size() == 5);
	assertTrue (params.toString() == authInfo);

	params.clear();
	HTTPRequest request;
	request.set("Authorization", "Digest " + authInfo);
	params.fromRequest(request);

	assertTrue (params["nonce"] == "212573bb90170538efad012978ab811f%lu");
	assertTrue (params["realm"] == "TestDigest");
	assertTrue (params["response"] == "40e4889cfbd0e561f71e3107a2863bc4");
	assertTrue (params["uri"] == "/digest/");
	assertTrue (params["username"] == "user");
	assertTrue (params.size() == 5);

	params.clear();
	HTTPResponse response;
	response.set("WWW-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\"");
	params.fromResponse(response);

	assertTrue (params["realm"] == "TestDigest");
	assertTrue (params["nonce"] == "212573bb90170538efad012978ab811f%lu");
	assertTrue (params.size() == 2);

	params.clear();
	response.set("WWW-Authenticate", "NTLM TlRMTVNTUAACAAAADAAMADAAAAABAoEAASNFZ4mrze8AAAAAAAAAAGIAYgA8AAAARABPAE0AQQBJAE4AAgAMAEQATwBNAEEASQBOAAEADABTAEUAUgBWAEUAUgAEABQAZABvAG0AYQBpAG4ALgBjAG8AbQADACIAcwBlAHIAdgBlAHIALgBkAG8AbQBhAGkAbgAuAGMAbwBtAAAAAAA");
	params.fromResponse(response);

	assertTrue (params["NTLM"] == "TlRMTVNTUAACAAAADAAMADAAAAABAoEAASNFZ4mrze8AAAAAAAAAAGIAYgA8AAAARABPAE0AQQBJAE4AAgAMAEQATwBNAEEASQBOAAEADABTAEUAUgBWAEUAUgAEABQAZABvAG0AYQBpAG4ALgBjAG8AbQADACIAcwBlAHIAdgBlAHIALgBkAG8AbQBhAGkAbgAuAGMAbwBtAAAAAAA");
	assertTrue (params.size() == 1);
}


void HTTPCredentialsTest::testAuthenticationParamsMultipleHeaders()
{
	HTTPResponse response;
	response.add("WWW-Authenticate", "Unsupported realm=\"TestUnsupported\"");
	response.add("WWW-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\"");
	HTTPAuthenticationParams params(response);

	assertTrue (params["realm"] == "TestDigest");
	assertTrue (params["nonce"] == "212573bb90170538efad012978ab811f%lu");
	assertTrue (params.size() == 2);
}


void HTTPCredentialsTest::testDigestCredentials()
{
	HTTPDigestCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/digest/");
	HTTPResponse response;
	response.set("WWW-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\"");
	creds.authenticate(request, response);
	std::string auth = request.get("Authorization");
	assertTrue (auth == "Digest username=\"user\", nonce=\"212573bb90170538efad012978ab811f%lu\", realm=\"TestDigest\", uri=\"/digest/\", response=\"40e4889cfbd0e561f71e3107a2863bc4\"");
}


void HTTPCredentialsTest::testAuthenticationParamsQuoting()
{
	// A value is written so that parse() gives it back: in a quoted-string,
	// with a backslash before every quote and backslash of its own (RFC 9110,
	// section 5.6.4), and quoted at all when it is not a token.
	HTTPAuthenticationParams params;
	params.setRealm("a\"b\\c");
	params.set("nc", "00000001");
	params.set("x", "a b");
	assertEqual ("realm=\"a\\\"b\\\\c\", nc=00000001, x=\"a b\"", params.toString());

	const HTTPAuthenticationParams parsed(params.toString());
	assertEqual ("a\"b\\c", parsed.getRealm());
	assertEqual ("00000001", parsed["nc"]);
	assertEqual ("a b", parsed["x"]);
}


void HTTPCredentialsTest::testDigestCredentialsQuotedChallenge()
{
	// The realm, the nonce and the opaque value of the challenge go into the
	// Authorization header of the client, so a server that puts a quote into
	// one of them would otherwise end its parameter there and have the
	// parameters it writes next read in place of those of the client.
	HTTPDigestCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/digest/");
	HTTPResponse response;
	response.set("WWW-Authenticate", "Digest realm=\"Test\\\", uri=\\\"/admin\\\", x=\\\"\", nonce=\"n\\\\o\"");
	creds.authenticate(request, response);

	const HTTPAuthenticationParams params(request);
	assertEqual ("Test\", uri=\"/admin\", x=\"", params["realm"]);
	assertEqual ("n\\o", params["nonce"]);
	assertEqual ("/digest/", params["uri"]);
	assertEqual ("user", params["username"]);
	assertTrue (params.size() == 5);
}


void HTTPCredentialsTest::testDigestCredentialsQoP()
{
	HTTPDigestCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/digest/");
	HTTPResponse response;
	response.set("WWW-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\", opaque=\"opaque\", qop=\"auth,auth-int\"");
	creds.authenticate(request, response);

	HTTPAuthenticationParams params(request);
	assertTrue (params["nonce"] == "212573bb90170538efad012978ab811f%lu");
	assertTrue (params["realm"] == "TestDigest");
	assertTrue (params["response"] != "40e4889cfbd0e561f71e3107a2863bc4");
	assertTrue (params["uri"] == "/digest/");
	assertTrue (params["username"] == "user");
	assertTrue (params["opaque"] == "opaque");
	assertTrue (params["cnonce"] != "");
	assertTrue (params["nc"] == "00000001");
	assertTrue (params["qop"] == "auth");
	assertTrue (params.size() == 9);

	std::string cnonce = params["cnonce"];
	std::string aresp = params["response"];

	params.clear();

	creds.updateAuthInfo(request);
	params.fromRequest(request);
	assertTrue (params["nonce"] == "212573bb90170538efad012978ab811f%lu");
	assertTrue (params["realm"] == "TestDigest");
	assertTrue (params["response"] != aresp);
	assertTrue (params["uri"] == "/digest/");
	assertTrue (params["username"] == "user");
	assertTrue (params["opaque"] == "opaque");
	assertTrue (params["cnonce"] == cnonce);
	assertTrue (params["nc"] == "00000002");
	assertTrue (params["qop"] == "auth");
	assertTrue (params.size() == 9);
}

void HTTPCredentialsTest::testDigestCredentialsQoPSHA256()
{
	HTTPDigestCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/digest/");
	HTTPResponse response;
	response.set("WWW-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\", opaque=\"opaque\", qop=\"auth,auth-int\", algorithm=SHA-256");
	creds.authenticate(request, response);
	
	HTTPAuthenticationParams params(request);
	assertTrue (params["nonce"] == "212573bb90170538efad012978ab811f%lu");
	assertTrue (params["realm"] == "TestDigest");
	assertTrue (params["response"] != "40e4889cfbd0e561f71e3107a2863bc4");
	assertTrue (params["uri"] == "/digest/");
	assertTrue (params["username"] == "user");
	assertTrue (params["opaque"] == "opaque");
	assertTrue (params["cnonce"] != "");
	assertTrue (params["nc"] == "00000001");
	assertTrue (params["qop"] == "auth");
	assertTrue (params["algorithm"] == "SHA-256");
	assertTrue (params.size() == 10);

	std::string cnonce = params["cnonce"];
	std::string aresp = params["response"];

	params.clear();

	creds.updateAuthInfo(request);
	params.fromRequest(request);
	assertTrue (params["nonce"] == "212573bb90170538efad012978ab811f%lu");
	assertTrue (params["realm"] == "TestDigest");
	assertTrue (params["response"] != aresp);
	assertTrue (params["uri"] == "/digest/");
	assertTrue (params["username"] == "user");
	assertTrue (params["opaque"] == "opaque");
	assertTrue (params["cnonce"] == cnonce);
	assertTrue (params["nc"] == "00000002");
	assertTrue (params["qop"] == "auth");
	assertTrue (params.size() == 10);
}

void HTTPCredentialsTest::testCredentialsBasic()
{
	HTTPCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/basic/");
	HTTPResponse response;
	response.set("WWW-Authenticate", "Basic realm=\"TestBasic\"");
	creds.authenticate(request, response);
	assertTrue (request.get("Authorization") == "Basic dXNlcjpzM2NyM3Q=");
}


void HTTPCredentialsTest::testProxyCredentialsBasic()
{
	HTTPCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/basic/");
	HTTPResponse response;
	response.set("Proxy-Authenticate", "Basic realm=\"TestBasic\"");
	creds.proxyAuthenticate(request, response);
	assertTrue (request.get("Proxy-Authorization") == "Basic dXNlcjpzM2NyM3Q=");
}


void HTTPCredentialsTest::testCredentialsDigest()
{
	HTTPCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/digest/");
	HTTPResponse response;
	response.set("WWW-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\"");
	creds.authenticate(request, response);
	std::string auth = request.get("Authorization");
	assertTrue (auth == "Digest username=\"user\", nonce=\"212573bb90170538efad012978ab811f%lu\", realm=\"TestDigest\", uri=\"/digest/\", response=\"40e4889cfbd0e561f71e3107a2863bc4\"");
}


void HTTPCredentialsTest::testCredentialsDigestMultipleHeaders()
{
	HTTPCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/digest/");
	HTTPResponse response;
	response.add("WWW-Authenticate", "Unsupported realm=\"TestUnsupported\"");
	response.add("WWW-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\"");
	creds.authenticate(request, response);
	std::string auth = request.get("Authorization");
	assertTrue (auth == "Digest username=\"user\", nonce=\"212573bb90170538efad012978ab811f%lu\", realm=\"TestDigest\", uri=\"/digest/\", response=\"40e4889cfbd0e561f71e3107a2863bc4\"");
}


void HTTPCredentialsTest::testProxyCredentialsDigest()
{
	HTTPCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/digest/");
	HTTPResponse response;
	response.set("Proxy-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\"");
	creds.proxyAuthenticate(request, response);
	assertTrue (request.get("Proxy-Authorization") == "Digest username=\"user\", nonce=\"212573bb90170538efad012978ab811f%lu\", realm=\"TestDigest\", uri=\"/digest/\", response=\"40e4889cfbd0e561f71e3107a2863bc4\"");
}


void HTTPCredentialsTest::testExtractCredentials()
{
	Poco::URI uri("http://user:s3cr3t@host.com/");
	std::string username;
	std::string password;
	HTTPCredentials::extractCredentials(uri, username, password);
	assertTrue (username == "user");
	assertTrue (password == "s3cr3t");

	uri = "http://us%3Aer:p%40ss%2Fw%25rd@host.com/";
	HTTPCredentials::extractCredentials(uri, username, password);
	assertTrue (username == "us:er");
	assertTrue (password == "p@ss/w%rd");

	HTTPCredentials::extractCredentials("us%65r", username, password);
	assertTrue (username == "user");
	assertTrue (password.empty());

	try
	{
		HTTPCredentials::extractCredentials(std::string("user:secret%"), username, password);
		fail("malformed percent-encoding - must throw");
	}
	catch (Poco::URISyntaxException& exc)
	{
		assertTrue (exc.displayText().find("secret") == std::string::npos);
	}
}


void HTTPCredentialsTest::testIsSameOrigin()
{
	assertTrue (HTTPCredentials::isSameOrigin(Poco::URI("http://host.com/"), Poco::URI("http://host.com/other")));

	// The default port of the scheme counts when a URI has no port.
	assertTrue (HTTPCredentials::isSameOrigin(Poco::URI("http://host.com/"), Poco::URI("http://host.com:80/")));
	assertTrue (HTTPCredentials::isSameOrigin(Poco::URI("https://host.com/"), Poco::URI("https://host.com:443/")));

	// The host is compared without regard to case.
	assertTrue (HTTPCredentials::isSameOrigin(Poco::URI("http://host.com/"), Poco::URI("http://HOST.COM/")));

	// A different scheme, host or port is another origin.
	assertFalse (HTTPCredentials::isSameOrigin(Poco::URI("http://host.com/"), Poco::URI("https://host.com/")));
	assertFalse (HTTPCredentials::isSameOrigin(Poco::URI("http://host.com/"), Poco::URI("http://other.com/")));
	assertFalse (HTTPCredentials::isSameOrigin(Poco::URI("http://host.com/"), Poco::URI("http://host.com:8080/")));
	assertFalse (HTTPCredentials::isSameOrigin(Poco::URI("https://host.com/"), Poco::URI("https://host.com:80/")));
}


void HTTPCredentialsTest::testVerifyAuthInfo()
{
	HTTPDigestCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/digest/");
	HTTPResponse response;
	response.set("WWW-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\"");
	creds.authenticate(request, response);
	assertTrue (creds.verifyAuthInfo(request));

	request.set("Authorization", "Digest nonce=\"212573bb90170538efad012978ab811f%lu\", realm=\"TestDigest\", response=\"xxe4889cfbd0e561f71e3107a2863bc4\", uri=\"/digest/\", username=\"user\"");
	assertTrue (!creds.verifyAuthInfo(request));
}


void HTTPCredentialsTest::testVerifyAuthInfoQoP()
{
	HTTPDigestCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/digest/");
	HTTPResponse response;
	response.set("WWW-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\", opaque=\"opaque\", qop=\"auth,auth-int\"");
	creds.authenticate(request, response);
	assertTrue (creds.verifyAuthInfo(request));

	request.set("Authorization", "Digest cnonce=\"f9c80ffd1c3bc4ee47ed92b704ba75a4\", nc=00000001, nonce=\"212573bb90170538efad012978ab811f%lu\", opaque=\"opaque\", qop=\"auth\", realm=\"TestDigest\", response=\"ff0e90b9aa019120ea0ed6e23ce95d9a\", uri=\"/digest/\", username=\"user\"");
	assertTrue (!creds.verifyAuthInfo(request));
}

void HTTPCredentialsTest::testVerifyAuthInfoQoPSHA256() {
	HTTPDigestCredentials sha256Creds("user", "s3cr3t");
	HTTPRequest sha256Request(HTTPRequest::HTTP_GET, "/digest/");
	HTTPResponse sha256Response;
	sha256Response.set("WWW-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\", opaque=\"opaque\", qop=\"auth,auth-int\", algorithm=SHA-256");
	sha256Creds.authenticate(sha256Request, sha256Response);
	assertTrue (sha256Creds.verifyAuthInfo(sha256Request));

	sha256Request.set("Authorization", "Digest cnonce=\"f9c80ffd1c3bc4ee47ed92b704ba75a4\", nc=00000001, nonce=\"212573bb90170538efad012978ab811f%lu\", opaque=\"opaque\", qop=\"auth\", realm=\"TestDigest\", response=\"ff0e90b9aa019120ea0ed6e23ce95d9a\", uri=\"/digest/\", username=\"user\", algorithm=SHA-256");
	assertTrue (!sha256Creds.verifyAuthInfo(sha256Request));

	HTTPDigestCredentials sha256SessCreds("user", "s3cr3t");
	HTTPRequest sha256SessRequest(HTTPRequest::HTTP_GET, "/digest/");
	HTTPResponse sha256SessResponse;
	sha256SessResponse.set("WWW-Authenticate", "Digest realm=\"TestDigest\", nonce=\"212573bb90170538efad012978ab811f%lu\", opaque=\"opaque\", qop=\"auth,auth-int\", algorithm=SHA-256-sess");
	sha256SessCreds.authenticate(sha256SessRequest, sha256SessResponse);
	assertTrue (sha256SessCreds.verifyAuthInfo(sha256SessRequest));

	sha256SessRequest.set("Authorization", "Digest cnonce=\"f9c80ffd1c3bc4ee47ed92b704ba75a4\", nc=00000001, nonce=\"212573bb90170538efad012978ab811f%lu\", opaque=\"opaque\", qop=\"auth\", realm=\"TestDigest\", response=\"ff0e90b9aa019120ea0ed6e23ce95d9a\", uri=\"/digest/\", username=\"user\", algorithm=SHA-256-sess");
	assertTrue (!sha256SessCreds.verifyAuthInfo(sha256SessRequest));
}


void HTTPCredentialsTest::testVerifyAuthInfoUnsupportedQoP()
{
	HTTPDigestCredentials creds("user", "s3cr3t");
	HTTPRequest request(HTTPRequest::HTTP_GET, "/digest/");

	// A qop the client asks for that the server does not implement must not verify.
	request.set("Authorization", "Digest nonce=\"212573bb90170538efad012978ab811f\", realm=\"TestDigest\", response=\"\", uri=\"/digest/\", username=\"user\", qop=auth-int");
	assertTrue (!creds.verifyAuthInfo(request));

	request.set("Authorization", "Digest cnonce=\"f9c80ffd1c3bc4ee47ed92b704ba75a4\", nc=00000001, nonce=\"212573bb90170538efad012978ab811f\", realm=\"TestDigest\", response=\"\", uri=\"/digest/\", username=\"user\", qop=\"auth-int\"");
	assertTrue (!creds.verifyAuthInfo(request));

	request.set("Authorization", "Digest nonce=\"212573bb90170538efad012978ab811f\", realm=\"TestDigest\", response=\"\", uri=\"/digest/\", username=\"user\", qop=xyzzy");
	assertTrue (!creds.verifyAuthInfo(request));
}


void HTTPCredentialsTest::testIsAlgorithmSupported() {
	HTTPDigestCredentials sha256Creds("user", "s3cr3t");

	assertTrue (sha256Creds.isAlgorithmSupported("MD5"));
	assertTrue (sha256Creds.isAlgorithmSupported("MD5-sess"));
	assertTrue (sha256Creds.isAlgorithmSupported("SHA"));
	assertTrue (sha256Creds.isAlgorithmSupported("SHA-sess"));
	assertTrue (sha256Creds.isAlgorithmSupported("SHA-256"));
	assertTrue (sha256Creds.isAlgorithmSupported("SHA-256-sess"));
	assertTrue (sha256Creds.isAlgorithmSupported("SHA-512-256"));
	assertTrue (sha256Creds.isAlgorithmSupported("SHA-512-256-sess"));
	assertTrue (sha256Creds.isAlgorithmSupported("SHA-512"));
	assertTrue (sha256Creds.isAlgorithmSupported("SHA-512-sess"));
	assertFalse (sha256Creds.isAlgorithmSupported("random_algorithm"));
}


void HTTPCredentialsTest::testCreateNonce()
{
	// A nonce must not be reproducible from a call counter and the time of the
	// call: the MD5 digest of a counter below COUNTER_BOUND and a microsecond
	// time within the measured window must not match it. The window between the
	// two clock readings holds the reading of createNonce(), and two calls must
	// not return the same NONCE_LENGTH characters.
	constexpr int COUNTER_BOUND = 1024;
	constexpr int MAX_ATTEMPTS = 10;
	constexpr std::string::size_type NONCE_LENGTH = 32;
	constexpr Poco::Timestamp::TimeVal MAX_WINDOW = 256;
	Poco::Timestamp::TimeVal before = 0;
	Poco::Timestamp::TimeVal after = 0;
	std::string nonce;
	for (int attempt = 0; attempt < MAX_ATTEMPTS; ++attempt)
	{
		before = Poco::Timestamp().epochMicroseconds();
		nonce = HTTPDigestCredentials::createNonce();
		after = Poco::Timestamp().epochMicroseconds();
		if (after - before <= MAX_WINDOW) break;
	}
	if (after - before > MAX_WINDOW) after = before + MAX_WINDOW;

	assertTrue (nonce.size() == NONCE_LENGTH);
	assertTrue (nonce != HTTPDigestCredentials::createNonce());

	bool reproduced = false;
	for (int counter = 0; counter < COUNTER_BOUND && !reproduced; ++counter)
	{
		for (Poco::Timestamp::TimeVal now = before; now <= after; ++now)
		{
			Poco::MD5Engine md5;
			md5.update(&counter, sizeof(counter));
			md5.update(&now, sizeof(now));
			if (Poco::DigestEngine::digestToHex(md5.digest()) == nonce)
			{
				reproduced = true;
				break;
			}
		}
	}
	assertTrue (!reproduced);
}


void HTTPCredentialsTest::setUp()
{
}


void HTTPCredentialsTest::tearDown()
{
}


CppUnit::Test* HTTPCredentialsTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("HTTPCredentialsTest");

	CppUnit_addTest(pSuite, HTTPCredentialsTest, testBasicCredentials);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testProxyBasicCredentials);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testBadCredentials);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testBasicCredentialsNoPadding);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testAuthenticationParams);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testAuthenticationParamsMultipleHeaders);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testAuthenticationParamsQuoting);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testDigestCredentialsQuotedChallenge);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testDigestCredentials);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testDigestCredentialsQoP);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testDigestCredentialsQoPSHA256);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testCredentialsBasic);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testProxyCredentialsBasic);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testCredentialsDigest);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testCredentialsDigestMultipleHeaders);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testProxyCredentialsDigest);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testExtractCredentials);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testIsSameOrigin);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testVerifyAuthInfo);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testVerifyAuthInfoQoP);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testVerifyAuthInfoQoPSHA256);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testVerifyAuthInfoUnsupportedQoP);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testIsAlgorithmSupported);
	CppUnit_addTest(pSuite, HTTPCredentialsTest, testCreateNonce);

	return pSuite;
}
