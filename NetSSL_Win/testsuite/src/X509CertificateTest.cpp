//
// X509CertificateTest.cpp
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "X509CertificateTest.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Net/X509Certificate.h"
#include <sstream>
#include <string>


using Poco::Net::X509Certificate;


namespace
{
	// subject CN=test, subjectAltName DNS:f*.example.com
	const std::string PARTIAL_WILDCARD_CERT(
		"-----BEGIN CERTIFICATE-----\n"
		"MIIBjzCCATagAwIBAgIUHipMSw5jcxotLddQSTzt/WGC6MgwCgYIKoZIzj0EAwIw\n"
		"DzENMAsGA1UEAwwEdGVzdDAgFw0yNjEwMTIxMjI2MDVaGA8yMTI2MDkxODEyMjYw\n"
		"NVowDzENMAsGA1UEAwwEdGVzdDBZMBMGByqGSM49AgEGCCqGSM49AwEHA0IABB4l\n"
		"TbuJFY7lJeZ9OTrzqcTBJ7amHHBe39eNAJ9pWptg3n/0+tJILHpErhrhczWWZmJO\n"
		"m1WU+w5mmBn5u9HCmZWjbjBsMB0GA1UdDgQWBBT30KcfyzgM/2wZhwKudQsDfvzH\n"
		"FTAfBgNVHSMEGDAWgBT30KcfyzgM/2wZhwKudQsDfvzHFTAPBgNVHRMBAf8EBTAD\n"
		"AQH/MBkGA1UdEQQSMBCCDmYqLmV4YW1wbGUuY29tMAoGCCqGSM49BAMCA0cAMEQC\n"
		"IAKqZ7lPN9G5yokrLa9cU1ij9PVdANmSoS4q/hl2XYsGAiBGQoiGxUPDpd1dUnDX\n"
		"3KQh/EAMHJIanJX6YnG815mzeQ==\n"
		"-----END CERTIFICATE-----\n");

	// subject CN=test, subjectAltName DNS:*.example.com
	const std::string WILDCARD_CERT(
		"-----BEGIN CERTIFICATE-----\n"
		"MIIBjzCCATWgAwIBAgIUIC5QuL31zGe9beY5yunShZk5W40wCgYIKoZIzj0EAwIw\n"
		"DzENMAsGA1UEAwwEdGVzdDAgFw0yNjEwMTIxMjI2MDVaGA8yMTI2MDkxODEyMjYw\n"
		"NVowDzENMAsGA1UEAwwEdGVzdDBZMBMGByqGSM49AgEGCCqGSM49AwEHA0IABKlN\n"
		"1MG5vuRg916APg0Kau3wceZrfvVzaOZ//jyDv0SEx8uy6XUedyPaPpU8PpJy2HDV\n"
		"Tplc3NgtnYdYOnijC4ijbTBrMB0GA1UdDgQWBBQ0ScUyq2bHRNvDQtm7sQtMhHP3\n"
		"QjAfBgNVHSMEGDAWgBQ0ScUyq2bHRNvDQtm7sQtMhHP3QjAPBgNVHRMBAf8EBTAD\n"
		"AQH/MBgGA1UdEQQRMA+CDSouZXhhbXBsZS5jb20wCgYIKoZIzj0EAwIDSAAwRQIg\n"
		"XtYRjNic21AklyCblYr3Ts7vS+bIXaXNt8j2ys6kdYACIQDBdkau8aBHIt0K1LsF\n"
		"rYB6/wioeK6zPeRJXjRrGZeF/Q==\n"
		"-----END CERTIFICATE-----\n");

	// subject CN=test, subjectAltName DNS:10.0.0.1
	const std::string DNS_NAME_ADDRESS_CERT(
		"-----BEGIN CERTIFICATE-----\n"
		"MIIBiTCCATCgAwIBAgIUZ1M46BhWoui4kufyYeuQKz+WucQwCgYIKoZIzj0EAwIw\n"
		"DzENMAsGA1UEAwwEdGVzdDAgFw0yNjEwMTIxMjI2MDVaGA8yMTI2MDkxODEyMjYw\n"
		"NVowDzENMAsGA1UEAwwEdGVzdDBZMBMGByqGSM49AgEGCCqGSM49AwEHA0IABJhO\n"
		"pj6iFm8BCGacyuysaouUW1Wnz0HGPa+eJrGu22vviEtYcJlbZDfs5+4jfvGzTuPi\n"
		"12Ctr90+HUTF4DanWT6jaDBmMB0GA1UdDgQWBBT2YBcUN0Ws1ive/DxaEPsXC4uK\n"
		"JjAfBgNVHSMEGDAWgBT2YBcUN0Ws1ive/DxaEPsXC4uKJjAPBgNVHRMBAf8EBTAD\n"
		"AQH/MBMGA1UdEQQMMAqCCDEwLjAuMC4xMAoGCCqGSM49BAMCA0cAMEQCICkTMSpf\n"
		"wxAN6u2HZpZXErnK5bBdKoo6cuFzC5u/s/YbAiAPh1jI7vTw+828k8dH/AdPsWnC\n"
		"2Ap3kpOMJOMSg6kmqQ==\n"
		"-----END CERTIFICATE-----\n");

	// subject CN=10.0.0.1, no subjectAltName
	const std::string COMMON_NAME_ADDRESS_CERT(
		"-----BEGIN CERTIFICATE-----\n"
		"MIIBfTCCASOgAwIBAgIUGnqF7KwmQC8ikrEBo4Z09LSkSOkwCgYIKoZIzj0EAwIw\n"
		"EzERMA8GA1UEAwwIMTAuMC4wLjEwIBcNMjYxMDEyMTIyNjA1WhgPMjEyNjA5MTgx\n"
		"MjI2MDVaMBMxETAPBgNVBAMMCDEwLjAuMC4xMFkwEwYHKoZIzj0CAQYIKoZIzj0D\n"
		"AQcDQgAE47TaN/15zpNvL5/YFcFQ6Sy0FkjBOLl627K1wwe+5dBy9JHf1fsJOlDz\n"
		"ekLzYvHVp0Vb3Ii6m7f1cqerMnwnNqNTMFEwHQYDVR0OBBYEFA00WjosN1nLKQcj\n"
		"z/8mFfNVs5QxMB8GA1UdIwQYMBaAFA00WjosN1nLKQcjz/8mFfNVs5QxMA8GA1Ud\n"
		"EwEB/wQFMAMBAf8wCgYIKoZIzj0EAwIDSAAwRQIhAPC9P8slzDjnR53KcUW+OjTC\n"
		"9fCaK9h/rUyMPRvVvgPCAiBhvnTwoJFq8P+i/MMDVKMdmpdQ2d3PcdCk5znjOBy5\n"
		"Eg==\n"
		"-----END CERTIFICATE-----\n");

	// subject CN=test, subjectAltName IP:10.0.0.1
	const std::string IP_ADDRESS_CERT(
		"-----BEGIN CERTIFICATE-----\n"
		"MIIBhjCCASygAwIBAgIUHJnA934IZ1ZmASxPDygRc8pOizkwCgYIKoZIzj0EAwIw\n"
		"DzENMAsGA1UEAwwEdGVzdDAgFw0yNjEwMTIxMjI2MDVaGA8yMTI2MDkxODEyMjYw\n"
		"NVowDzENMAsGA1UEAwwEdGVzdDBZMBMGByqGSM49AgEGCCqGSM49AwEHA0IABHWe\n"
		"s2od1AoalGYMx+1DKepo8SNIg8n644iChWCsq07axsx8N9HAy4B4lBbIWSODElHj\n"
		"eY6Rbi5hroPAN5mIlvujZDBiMB0GA1UdDgQWBBQj8o5aOtAD7hwVjUFUcTbfh60K\n"
		"ZTAfBgNVHSMEGDAWgBQj8o5aOtAD7hwVjUFUcTbfh60KZTAPBgNVHRMBAf8EBTAD\n"
		"AQH/MA8GA1UdEQQIMAaHBAoAAAEwCgYIKoZIzj0EAwIDSAAwRQIgEi/gkvXvDXLh\n"
		"fOOKy5EimQEWNKeK/04CDbGiN+CH63ICIQDnBLcEzFB6BFJsdnRM6ZSylZMrRCs2\n"
		"Ead7AzC7vQg9PQ==\n"
		"-----END CERTIFICATE-----\n");

	// subject CN=test, subjectAltName DNS:localhost
	const std::string LOCALHOST_CERT(
		"-----BEGIN CERTIFICATE-----\n"
		"MIIBajCCARCgAwIBAgIUOKWw9lfC6SxnpWhEsuB3G6FF0mMwCgYIKoZIzj0EAwIw\n"
		"DzENMAsGA1UEAwwEdGVzdDAgFw0yNjEyMjcxMTI1MDJaGA8yMTI2MTIwMzExMjUw\n"
		"MlowDzENMAsGA1UEAwwEdGVzdDBZMBMGByqGSM49AgEGCCqGSM49AwEHA0IABP6O\n"
		"4MnYRg/tV821OVICYUOD8sE+x+Sb2+BFaWsAFK4oXxQmk/20hK1Tu1Sxm6VGzVVq\n"
		"LUroqN5+03ZkC4qvXGOjSDBGMB0GA1UdDgQWBBRweH8SlNob4T45BwjwO2RSamMw\n"
		"3DAPBgNVHRMBAf8EBTADAQH/MBQGA1UdEQQNMAuCCWxvY2FsaG9zdDAKBggqhkjO\n"
		"PQQDAgNIADBFAiA0whKjtRhGtMNUkLLfVgmswpr+jUeT8CqX2gY+TNghbAIhANoE\n"
		"nsaPXYeZyFgCFGxpB+eQt1d4MTPo+IkwOBuLRgqX\n"
		"-----END CERTIFICATE-----\n");

	// subject CN=test, subjectAltName DNS:*.0.0.1
	const std::string WILDCARD_ADDRESS_CERT(
		"-----BEGIN CERTIFICATE-----\n"
		"MIIBaDCCAQ6gAwIBAgIUHxjc27vO9IzXY/8c5orayL1NxSowCgYIKoZIzj0EAwIw\n"
		"DzENMAsGA1UEAwwEdGVzdDAgFw0yNjEyMjcxMTI1MDJaGA8yMTI2MTIwMzExMjUw\n"
		"MlowDzENMAsGA1UEAwwEdGVzdDBZMBMGByqGSM49AgEGCCqGSM49AwEHA0IABMSg\n"
		"UFFrS9Ohj6t5KoksaTCrf4zIKLlV5FQ1bwqK3vz7hhhu4eNkgDZaB4y2tLB6M9O0\n"
		"+QjNVXO4Tz9uyYXeU2OjRjBEMB0GA1UdDgQWBBTmC88NX74p02zoqfLadmmwDLcC\n"
		"1TAPBgNVHRMBAf8EBTADAQH/MBIGA1UdEQQLMAmCByouMC4wLjEwCgYIKoZIzj0E\n"
		"AwIDSAAwRQIhAKpJTiVPKBj4/uETg2HeA62lqZezAim/tAw8vN3IuGlDAiBQNKgD\n"
		"nssXcM9unW+HMX6lP1L819sYavC+yhOyVVNsrA==\n"
		"-----END CERTIFICATE-----\n");

	// subject CN=www.example.com, no subjectAltName
	const std::string COMMON_NAME_CERT(
		"-----BEGIN CERTIFICATE-----\n"
		"MIIBijCCATGgAwIBAgIUDvc7h1iT6sMsEUaxuu4CYDwzmxcwCgYIKoZIzj0EAwIw\n"
		"GjEYMBYGA1UEAwwPd3d3LmV4YW1wbGUuY29tMCAXDTI2MTAxMjEyMjYwNVoYDzIx\n"
		"MjYwOTE4MTIyNjA1WjAaMRgwFgYDVQQDDA93d3cuZXhhbXBsZS5jb20wWTATBgcq\n"
		"hkjOPQIBBggqhkjOPQMBBwNCAARyKmzOQ3OWmln58AL7N2wXmzA1nojWxGm2wInI\n"
		"oNINldDMkqYhQ4oxSRcHLkAOiX1p8SmP9e15tBCUZv8Z6MXlo1MwUTAdBgNVHQ4E\n"
		"FgQUdSPj2sobN5mcMmVgn23SXD89W04wHwYDVR0jBBgwFoAUdSPj2sobN5mcMmVg\n"
		"n23SXD89W04wDwYDVR0TAQH/BAUwAwEB/zAKBggqhkjOPQQDAgNHADBEAiBknx/1\n"
		"5EMWud7YZgJyRpNToOhIqIYekQDVHlSxfgBHJgIgZH6k/RaCeb0RmEBzjViK5Xy5\n"
		"4IbhfFJ6W6/IDD48rAk=\n"
		"-----END CERTIFICATE-----\n");

	// subject CN=xn--bcher-kva.example, subjectAltName DNS:xn--bcher-kva.example,
	// DNS:*.xn--bcher-kva.example
	const std::string ENCODED_IDN_CERT(
		"-----BEGIN CERTIFICATE-----\n"
		"MIIBsTCCAVegAwIBAgIUJKDgQD4k3Cwjd9aU4DNODs4R05EwCgYIKoZIzj0EAwIw\n"
		"IDEeMBwGA1UEAwwVeG4tLWJjaGVyLWt2YS5leGFtcGxlMCAXDTI2MTIyNzExNDcw\n"
		"MFoYDzIxMjYxMjAzMTE0NzAwWjAgMR4wHAYDVQQDDBV4bi0tYmNoZXIta3ZhLmV4\n"
		"YW1wbGUwWTATBgcqhkjOPQIBBggqhkjOPQMBBwNCAARHAgQDBPGh4b3PnHGWm8Qr\n"
		"nVpo9cowkByCY0oXn/ejbGOs3s6MQuwfiZNyJPtYbdI5FoGH+WKdh2YRn7laHdil\n"
		"o20wazAdBgNVHQ4EFgQU+E0fZa9js+71cbJ4HomcUprb63AwDwYDVR0TAQH/BAUw\n"
		"AwEB/zA5BgNVHREEMjAwghV4bi0tYmNoZXIta3ZhLmV4YW1wbGWCFyoueG4tLWJj\n"
		"aGVyLWt2YS5leGFtcGxlMAoGCCqGSM49BAMCA0gAMEUCIQDSazvox8nh6XLWtiz8\n"
		"Eb2KDS+tYqN1UiLADsG+UV+LxAIgLwvlvtd7IDCz7Kir32oEPcvR4JBM+7WUZB/h\n"
		"Nixuxdk=\n"
		"-----END CERTIFICATE-----\n");

	// subject CN=test, subjectAltName DNS:www.example.com<NUL>.attacker.example
	const std::string EMBEDDED_NUL_CERT(
		"-----BEGIN CERTIFICATE-----\n"
		"MIIBozCCAUqgAwIBAgIUSE8pZD7YYOI4uNNWJ4SyK5c2QYgwCgYIKoZIzj0EAwIw\n"
		"DzENMAsGA1UEAwwEdGVzdDAgFw0yNjEyMjIxOTU0MDZaGA8yMTI2MTEyODE5NTQw\n"
		"NlowDzENMAsGA1UEAwwEdGVzdDBZMBMGByqGSM49AgEGCCqGSM49AwEHA0IABAaK\n"
		"fm9RgxmzENulach2MJq4/mCqMWBhSdwJ0BzJKPNPdxZGqQW5W8ye5a53n3iPbTUA\n"
		"GY/DoT502QJKKfVx4wmjgYEwfzAdBgNVHQ4EFgQUgTTNMt2XbAKLBk1LuxkTLISV\n"
		"OGAwHwYDVR0jBBgwFoAUgTTNMt2XbAKLBk1LuxkTLISVOGAwDwYDVR0TAQH/BAUw\n"
		"AwEB/zAsBgNVHREEJTAjgiF3d3cuZXhhbXBsZS5jb20ALmF0dGFja2VyLmV4YW1w\n"
		"bGUwCgYIKoZIzj0EAwIDRwAwRAIgIPafJ5dM+oaC7Ij8u70iPxefu6oms0bSQjqs\n"
		"F7Ol2dsCIDb8Zx8xqUOVaRlzOL41f/nDrfKp2Wk3pNPa8DgBpKmL\n"
		"-----END CERTIFICATE-----\n");


	class WildcardMatcher: public X509Certificate
	{
	public:
		using X509Certificate::matchWildcard;
	};


	bool verify(const std::string& pem, const std::string& hostName)
	{
		std::istringstream istr(pem);
		X509Certificate cert(istr);
		return cert.verify(hostName);
	}
}


X509CertificateTest::X509CertificateTest(const std::string& name): CppUnit::TestCase(name)
{
}


X509CertificateTest::~X509CertificateTest()
{
}


void X509CertificateTest::testVerifyWildcard()
{
	assertTrue (verify(WILDCARD_CERT, "foo.example.com"));
	assertTrue (verify(WILDCARD_CERT, "FOO.Example.COM"));
	assertFalse (verify(WILDCARD_CERT, "example.com"));
	assertFalse (verify(WILDCARD_CERT, "foo.bar.example.com"));
	// the common name (test) is not considered when the certificate has a DNS name
	assertFalse (verify(WILDCARD_CERT, "test"));
}


void X509CertificateTest::testVerifyPartialWildcard()
{
	assertFalse (verify(PARTIAL_WILDCARD_CERT, "foo.example.com"));
	assertFalse (verify(PARTIAL_WILDCARD_CERT, "f.example.com"));
}


void X509CertificateTest::testVerifyIPAddress()
{
	assertTrue (verify(IP_ADDRESS_CERT, "10.0.0.1"));
	assertFalse (verify(IP_ADDRESS_CERT, "10.0.0.2"));
}


void X509CertificateTest::testVerifyIPAddressAgainstDNSName()
{
	// the DNS name is the text of the address; it is not resolved
	assertTrue (verify(DNS_NAME_ADDRESS_CERT, "10.0.0.1"));
	assertFalse (verify(DNS_NAME_ADDRESS_CERT, "10.0.0.2"));
}


void X509CertificateTest::testVerifyIPAddressAgainstCommonName()
{
	// the common name is the text of the address and there is no DNS name
	assertTrue (verify(COMMON_NAME_ADDRESS_CERT, "10.0.0.1"));
	assertFalse (verify(COMMON_NAME_ADDRESS_CERT, "10.0.0.2"));
}


void X509CertificateTest::testVerifyCommonName()
{
	assertTrue (verify(COMMON_NAME_CERT, "www.example.com"));
	assertFalse (verify(COMMON_NAME_CERT, "example.com"));
}


void X509CertificateTest::testVerifyIPAddressIsNotResolved()
{
	assertTrue (verify(LOCALHOST_CERT, "localhost"));
	assertFalse (verify(LOCALHOST_CERT, "127.0.0.1"));
	assertFalse (verify(LOCALHOST_CERT, "::1"));
}


void X509CertificateTest::testVerifyIPAddressAgainstWildcard()
{
	assertFalse (verify(WILDCARD_ADDRESS_CERT, "10.0.0.1"));
}


void X509CertificateTest::testMatchWildcard()
{
	assertTrue (WildcardMatcher::matchWildcard("*.example.com", "www.example.com"));
	assertFalse (WildcardMatcher::matchWildcard("*.example.com", "www.sub.example.com"));
	assertFalse (WildcardMatcher::matchWildcard("*.example.com", ".example.com"));
	assertFalse (WildcardMatcher::matchWildcard("*.example.com", "www.example.com."));
	assertFalse (WildcardMatcher::matchWildcard("*.example.com.", "www.example.com."));
	assertFalse (WildcardMatcher::matchWildcard("*", "localhost"));
	assertFalse (WildcardMatcher::matchWildcard("*.com", "example.com"));
	assertFalse (WildcardMatcher::matchWildcard("*.*.com", "www.example.com"));
	assertFalse (WildcardMatcher::matchWildcard("www.*.com", "www.example.com"));
	assertFalse (WildcardMatcher::matchWildcard("w?w.example.com", "www.example.com"));
}


void X509CertificateTest::testVerifyInternationalizedName()
{
	// U+00FC in UTF-8
	const std::string host("b\xC3\xBC" "cher.example");
	assertTrue (verify(ENCODED_IDN_CERT, "xn--bcher-kva.example"));
	assertTrue (verify(ENCODED_IDN_CERT, "XN--BCHER-KVA.EXAMPLE"));
	assertTrue (verify(ENCODED_IDN_CERT, "www.xn--bcher-kva.example"));
	assertTrue (verify(ENCODED_IDN_CERT, host));
	assertTrue (verify(ENCODED_IDN_CERT, "www." + host));
	assertFalse (verify(ENCODED_IDN_CERT, "bucher.example"));
	assertFalse (verify(ENCODED_IDN_CERT, "b\xC3\xB6" "cher.example"));
	assertFalse (verify(ENCODED_IDN_CERT, "a.www.xn--bcher-kva.example"));
	assertFalse (verify(ENCODED_IDN_CERT, "a.www." + host));
}


void X509CertificateTest::testVerifyEmbeddedNulInCertificate()
{
	assertFalse (verify(EMBEDDED_NUL_CERT, "www.example.com"));
	assertFalse (verify(EMBEDDED_NUL_CERT, "www.example.com.attacker.example"));
}


void X509CertificateTest::setUp()
{
}


void X509CertificateTest::tearDown()
{
}


CppUnit::Test* X509CertificateTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("X509CertificateTest");

	CppUnit_addTest(pSuite, X509CertificateTest, testVerifyWildcard);
	CppUnit_addTest(pSuite, X509CertificateTest, testVerifyPartialWildcard);
	CppUnit_addTest(pSuite, X509CertificateTest, testVerifyIPAddress);
	CppUnit_addTest(pSuite, X509CertificateTest, testVerifyIPAddressAgainstDNSName);
	CppUnit_addTest(pSuite, X509CertificateTest, testVerifyIPAddressAgainstCommonName);
	CppUnit_addTest(pSuite, X509CertificateTest, testVerifyCommonName);
	CppUnit_addTest(pSuite, X509CertificateTest, testVerifyIPAddressIsNotResolved);
	CppUnit_addTest(pSuite, X509CertificateTest, testVerifyIPAddressAgainstWildcard);
	CppUnit_addTest(pSuite, X509CertificateTest, testMatchWildcard);
	CppUnit_addTest(pSuite, X509CertificateTest, testVerifyInternationalizedName);
	CppUnit_addTest(pSuite, X509CertificateTest, testVerifyEmbeddedNulInCertificate);

	return pSuite;
}
