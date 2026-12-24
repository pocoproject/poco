//
// PKCS12ContainerTest.cpp
//
// Copyright (c) 2012, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#include "PKCS12ContainerTest.h"
#include "ErrorQueueCleaner.h"
#include "CppUnit/TestCaller.h"
#include "CppUnit/TestSuite.h"
#include "Poco/Crypto/EVPPKey.h"
#include "Poco/Crypto/RSAKey.h"
#include "Poco/Crypto/KeyPairImpl.h"
#include "Poco/Crypto/CryptoException.h"
#include "Poco/Environment.h"
#include "Poco/Path.h"
#include "Poco/File.h"
#include "Poco/TemporaryFile.h"
#include <iostream>
#include <sstream>
#include <fstream>
#include <memory>
#include <utility>
#include <cstddef>
#include <openssl/err.h>
#include <openssl/bio.h>
#include <openssl/pkcs12.h>



using namespace Poco::Crypto;
using Poco::Environment;
using Poco::Path;
using Poco::File;
using Poco::TemporaryFile;


PKCS12ContainerTest::PKCS12ContainerTest(const std::string& name): CppUnit::TestCase(name)
{
}


PKCS12ContainerTest::~PKCS12ContainerTest() = default;


void PKCS12ContainerTest::testMissingFile()
{
	ErrorQueueCleaner cleaner;

	ERR_clear_error();
	try
	{
		TemporaryFile tmp;
		PKCS12Container container(tmp.path() + "/full.p12");
		fail("Opening a non-existent file must throw");
	}
	catch (const Poco::OpenFileException&) {}
	assertTrue (ERR_peek_error() == 0);
}


void PKCS12ContainerTest::testFullPKCS12()
{
	try
	{
		std::string file = getTestFilesPath("full");
		full(PKCS12Container(file.c_str(), "crypto"));

		std::ifstream ifs(file.c_str(), std::ios::binary);
		PKCS12Container pkcs(ifs, "crypto");
		full(pkcs);

		PKCS12Container pkcs2(pkcs);
		full(pkcs2);

		PKCS12Container pkcs3(pkcs);
		pkcs3 = pkcs2;
		full(pkcs3);

		pkcs3 = std::move(pkcs);
		full(pkcs3);

		PKCS12Container pkcs4(std::move(pkcs2));
		full(pkcs4);
	}
	catch (Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}


void PKCS12ContainerTest::full(const PKCS12Container& pkcs12)
{
	assertTrue ("vally" == pkcs12.getFriendlyName());

	assertTrue (pkcs12.hasKey());
	EVPPKey pKey = pkcs12.getKey();
	assertTrue (EVP_PKEY_RSA == pKey.type());

	RSAKey rsa(pkcs12);
	assertTrue (rsa.impl()->type() == KeyPairImpl::KT_RSA_IMPL);

	assertTrue (pkcs12.hasX509Certificate());
	fullCert(pkcs12.getX509Certificate());

	std::vector<int> certOrder;
	for (int i = 0; i < 2; ++i) certOrder.push_back(i);
	fullList(pkcs12.getCACerts(), pkcs12.getFriendlyNamesCA(), certOrder);
}


void PKCS12ContainerTest::fullCert(const X509Certificate& x509)
{
	std::string subjectName(x509.subjectName());
	std::string issuerName(x509.issuerName());
	std::string commonName(x509.commonName());
	std::string country(x509.subjectName(X509Certificate::NID_COUNTRY));
	std::string localityName(x509.subjectName(X509Certificate::NID_LOCALITY_NAME));
	std::string stateOrProvince(x509.subjectName(X509Certificate::NID_STATE_OR_PROVINCE));
	std::string organizationName(x509.subjectName(X509Certificate::NID_ORGANIZATION_NAME));
	std::string organizationUnitName(x509.subjectName(X509Certificate::NID_ORGANIZATION_UNIT_NAME));
	std::string emailAddress(x509.subjectName(X509Certificate::NID_PKCS9_EMAIL_ADDRESS));
	std::string serialNumber(x509.serialNumber());

	assertTrue (subjectName == "C=CH,ST=Zug,O=Crypto Vally,CN=CV Server");
	assertTrue (issuerName == "C=CH,ST=Zug,O=Crypto Vally,CN=CV Intermediate CA v3");
	assertTrue (commonName == "CV Server");
	assertTrue (country == "CH");
	assertTrue (localityName.empty());
	assertTrue (stateOrProvince == "Zug");
	assertTrue (organizationName == "Crypto Vally");
	assertTrue (organizationUnitName.empty());
	assertTrue (emailAddress.empty());
	assertTrue (serialNumber == "1000");
	assertTrue (x509.version() == 3);
	assertTrue (x509.signatureAlgorithm() == "sha256WithRSAEncryption");
}


void PKCS12ContainerTest::fullList(const PKCS12Container::CAList& caList,
		const PKCS12Container::CANameList& caNamesList,
		const std::vector<int>& certOrder)
{
	assertTrue (certOrder.size() == caList.size());
	assertTrue ((0 == caNamesList.size()) || (certOrder.size() == caNamesList.size()));

	if (caNamesList.size())
	{
		assertTrue (caNamesList[certOrder[0]].empty());
		assertTrue (caNamesList[certOrder[1]].empty());
	}

	assertTrue (caList[certOrder[0]].subjectName() == "C=CH,ST=Zug,O=Crypto Vally,CN=CV Intermediate CA v3");
	assertTrue (caList[certOrder[0]].issuerName() == "C=CH,ST=Zug,O=Crypto Vally,CN=CV Root CA v3");
	assertTrue (caList[certOrder[0]].commonName() == "CV Intermediate CA v3");
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_COUNTRY) == "CH");
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_LOCALITY_NAME).empty());
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_STATE_OR_PROVINCE) == "Zug");
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_ORGANIZATION_NAME) == "Crypto Vally");
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_ORGANIZATION_UNIT_NAME).empty());
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_PKCS9_EMAIL_ADDRESS).empty());
	assertTrue (caList[certOrder[0]].serialNumber() == "1000");
	assertTrue (caList[certOrder[0]].version() == 3);
	assertTrue (caList[certOrder[0]].signatureAlgorithm() == "sha256WithRSAEncryption");

	assertTrue (caList[certOrder[1]].subjectName() == "C=CH,ST=Zug,O=Crypto Vally,CN=CV Root CA v3");
	assertTrue (caList[certOrder[1]].issuerName() == "C=CH,ST=Zug,O=Crypto Vally,CN=CV Root CA v3");
	assertTrue (caList[certOrder[1]].commonName() == "CV Root CA v3");
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_COUNTRY) == "CH");
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_LOCALITY_NAME).empty());
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_STATE_OR_PROVINCE) == "Zug");
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_ORGANIZATION_NAME) == "Crypto Vally");
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_ORGANIZATION_UNIT_NAME).empty());
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_PKCS9_EMAIL_ADDRESS).empty());
	assertTrue (caList[certOrder[1]].serialNumber() == "C3ECA1FCEAA16055");
	assertTrue (caList[certOrder[1]].version() == 3);
	assertTrue (caList[certOrder[1]].signatureAlgorithm() == "sha256WithRSAEncryption");
}


void PKCS12ContainerTest::testCertsOnlyPKCS12()
{
	try
	{
		std::string file = getTestFilesPath("certs-only");
		certsOnly(PKCS12Container(file.c_str(), "crypto"));

		std::ifstream ifs(file.c_str(), std::ios::binary);
		certsOnly(PKCS12Container(ifs, "crypto"));
	}
	catch (Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}


void PKCS12ContainerTest::certsOnly(const PKCS12Container& pkcs12)
{
	assertTrue (!pkcs12.hasKey());
	assertTrue (!pkcs12.hasX509Certificate());
	assertTrue (pkcs12.getFriendlyName().empty());

	std::vector<int> certOrder;
	for (int i = 0; i < 5; ++i) certOrder.push_back(i);
	certsOnlyList(pkcs12.getCACerts(), pkcs12.getFriendlyNamesCA(), certOrder);
}


void PKCS12ContainerTest::certsOnlyList(const PKCS12Container::CAList& caList,
	const PKCS12Container::CANameList& caNamesList, const std::vector<int>& certOrder)
{
	assertTrue (certOrder.size() == caList.size());
	assertTrue ((0 == caNamesList.size()) || (certOrder.size() == caNamesList.size()));

	if (caNamesList.size())
	{
		assertTrue (caNamesList[certOrder[0]] == "vally-ca");
		assertTrue (caNamesList[certOrder[1]] == "vally-ca");
		assertTrue (caNamesList[certOrder[2]].empty());
		assertTrue (caNamesList[certOrder[3]].empty());
		assertTrue (caNamesList[certOrder[4]].empty());
	}

	assertTrue (caList[certOrder[0]].subjectName() == "C=CH,ST=Zug,O=Crypto Vally,CN=CV Intermediate CA v3");
	assertTrue (caList[certOrder[0]].issuerName() == "C=CH,ST=Zug,O=Crypto Vally,CN=CV Root CA v3");
	assertTrue (caList[certOrder[0]].commonName() == "CV Intermediate CA v3");
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_COUNTRY) == "CH");
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_LOCALITY_NAME).empty());
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_STATE_OR_PROVINCE) == "Zug");
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_ORGANIZATION_NAME) == "Crypto Vally");
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_ORGANIZATION_UNIT_NAME).empty());
	assertTrue (caList[certOrder[0]].subjectName(X509Certificate::NID_PKCS9_EMAIL_ADDRESS).empty());
	assertTrue (caList[certOrder[0]].serialNumber()== "1000");
	assertTrue (caList[certOrder[0]].version() == 3);
	assertTrue (caList[certOrder[0]].signatureAlgorithm() == "sha256WithRSAEncryption");

	assertTrue (caList[certOrder[1]].subjectName() == "C=CH,ST=Zug,O=Crypto Vally,CN=CV Root CA v3");
	assertTrue (caList[certOrder[1]].issuerName() == "C=CH,ST=Zug,O=Crypto Vally,CN=CV Root CA v3");
	assertTrue (caList[certOrder[1]].commonName() == "CV Root CA v3");
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_COUNTRY) == "CH");
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_LOCALITY_NAME).empty());
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_STATE_OR_PROVINCE) == "Zug");
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_ORGANIZATION_NAME) == "Crypto Vally");
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_ORGANIZATION_UNIT_NAME).empty());
	assertTrue (caList[certOrder[1]].subjectName(X509Certificate::NID_PKCS9_EMAIL_ADDRESS).empty());
	assertTrue (caList[certOrder[1]].serialNumber() == "C3ECA1FCEAA16055");
	assertTrue (caList[certOrder[1]].version() == 3);
	assertTrue (caList[certOrder[1]].signatureAlgorithm() == "sha256WithRSAEncryption");

	assertTrue (caList[certOrder[2]].subjectName() == "C=US,O=Internet Security Research Group,CN=ISRG Root X1");
	assertTrue (caList[certOrder[2]].issuerName() == "C=US,O=Internet Security Research Group,CN=ISRG Root X1");
	assertTrue (caList[certOrder[2]].commonName() == "ISRG Root X1");
	assertTrue (caList[certOrder[2]].subjectName(X509Certificate::NID_COUNTRY) == "US");
	assertTrue (caList[certOrder[2]].subjectName(X509Certificate::NID_LOCALITY_NAME).empty());
	assertTrue (caList[certOrder[2]].subjectName(X509Certificate::NID_STATE_OR_PROVINCE).empty());
	assertTrue (caList[certOrder[2]].subjectName(X509Certificate::NID_ORGANIZATION_NAME) == "Internet Security Research Group");
	assertTrue (caList[certOrder[2]].subjectName(X509Certificate::NID_ORGANIZATION_UNIT_NAME).empty());
	assertTrue (caList[certOrder[2]].subjectName(X509Certificate::NID_PKCS9_EMAIL_ADDRESS).empty());
	assertTrue (caList[certOrder[2]].serialNumber() == "8210CFB0D240E3594463E0BB63828B00");
	assertTrue (caList[certOrder[2]].version() == 3);
	assertTrue (caList[certOrder[2]].signatureAlgorithm() == "sha256WithRSAEncryption");

	assertTrue (caList[certOrder[3]].subjectName() == "C=US,O=Let's Encrypt,CN=Let's Encrypt Authority X3");
	assertTrue (caList[certOrder[3]].issuerName() == "O=Digital Signature Trust Co.,CN=DST Root CA X3");
	assertTrue (caList[certOrder[3]].commonName() == "Let's Encrypt Authority X3");
	assertTrue (caList[certOrder[3]].subjectName(X509Certificate::NID_COUNTRY) == "US");
	assertTrue (caList[certOrder[3]].subjectName(X509Certificate::NID_LOCALITY_NAME).empty());
	assertTrue (caList[certOrder[3]].subjectName(X509Certificate::NID_STATE_OR_PROVINCE).empty());
	assertTrue (caList[certOrder[3]].subjectName(X509Certificate::NID_ORGANIZATION_NAME) == "Let's Encrypt");
	assertTrue (caList[certOrder[3]].subjectName(X509Certificate::NID_ORGANIZATION_UNIT_NAME).empty());
	assertTrue (caList[certOrder[3]].subjectName(X509Certificate::NID_PKCS9_EMAIL_ADDRESS).empty());
	assertTrue (caList[certOrder[3]].serialNumber() == "0A0141420000015385736A0B85ECA708");
	assertTrue (caList[certOrder[3]].version() == 3);
	assertTrue (caList[certOrder[3]].signatureAlgorithm() == "sha256WithRSAEncryption");

	assertTrue (caList[certOrder[4]].subjectName() == "C=US,O=Let's Encrypt,CN=Let's Encrypt Authority X3");
	assertTrue (caList[certOrder[4]].issuerName() == "C=US,O=Internet Security Research Group,CN=ISRG Root X1");
	assertTrue (caList[certOrder[4]].commonName() == "Let's Encrypt Authority X3");
	assertTrue (caList[certOrder[4]].subjectName(X509Certificate::NID_COUNTRY) == "US");
	assertTrue (caList[certOrder[4]].subjectName(X509Certificate::NID_LOCALITY_NAME).empty());
	assertTrue (caList[certOrder[4]].subjectName(X509Certificate::NID_STATE_OR_PROVINCE).empty());
	assertTrue (caList[certOrder[4]].subjectName(X509Certificate::NID_ORGANIZATION_NAME) == "Let's Encrypt");
	assertTrue (caList[certOrder[4]].subjectName(X509Certificate::NID_ORGANIZATION_UNIT_NAME).empty());
	assertTrue (caList[certOrder[4]].subjectName(X509Certificate::NID_PKCS9_EMAIL_ADDRESS).empty());
	assertTrue (caList[certOrder[4]].serialNumber() == "D3B17226342332DCF40528512AEC9C6A");
	assertTrue (caList[certOrder[4]].version() == 3);
	assertTrue (caList[certOrder[4]].signatureAlgorithm() == "sha256WithRSAEncryption");

}


void PKCS12ContainerTest::testCopyWithoutKey()
{
	const PKCS12Container source(getTestFilesPath("certs-only"), "crypto");

	PKCS12Container target(getTestFilesPath("full"), "crypto");
	target = source;
	certsOnly(target);

	PKCS12Container copy(source);
	certsOnly(copy);
}


void PKCS12ContainerTest::testCopyWithoutCertificate()
{
	const PKCS12Container fullContainer(getTestFilesPath("full"), "crypto");
	EVPPKey key = fullContainer.getKey();
	const PKCS12Container source = createContainer(static_cast<EVP_PKEY*>(key), nullptr, "crypto");
	assertTrue (source.hasKey());
	assertFalse (source.hasX509Certificate());

	PKCS12Container target(fullContainer);
	target = source;
	assertTrue (target.getKey() == key);
	assertFalse (target.hasX509Certificate());
	assertTrue (target.getCACerts().empty());

	PKCS12Container copy(source);
	assertTrue (copy.getKey() == key);
	assertFalse (copy.hasX509Certificate());
	assertTrue (copy.getCACerts().empty());
}


void PKCS12ContainerTest::testCopyMovedFrom()
{
	PKCS12Container source(getTestFilesPath("full"), "crypto");
	const PKCS12Container moved(std::move(source));

	PKCS12Container target(moved);
	target = source; // NOLINT(bugprone-use-after-move)
	assertFalse (target.hasKey());
	assertFalse (target.hasX509Certificate());

	PKCS12Container copy(source); // NOLINT(bugprone-use-after-move)
	assertFalse (copy.hasKey());
	assertFalse (copy.hasX509Certificate());

	source = moved;
	full(source);
}


void PKCS12ContainerTest::testSelfAssignment()
{
	PKCS12Container pkcs(getTestFilesPath("full"), "crypto");
	PKCS12Container& self = pkcs;
	pkcs = self;
	full(pkcs);
	pkcs = std::move(self);
	full(pkcs);
}


void PKCS12ContainerTest::testPEMReadWrite()
{
	try
	{
		std::string file = getTestFilesPath("certs-only", "pem");
		X509Certificate::List certsOnly = X509Certificate::readPEM(file);
		assertTrue (certsOnly.size() == 5);
		std::vector<int> certOrder;
		for(int i = 0; i < certsOnly.size(); ++i) certOrder.push_back(i);
		certsOnlyList(certsOnly, PKCS12Container::CANameList(), certOrder);

		TemporaryFile tmpFile;
		X509Certificate::writePEM(tmpFile.path(), certsOnly);

		certsOnly.clear();
		certsOnly = X509Certificate::readPEM(tmpFile.path());
		certsOnlyList(certsOnly, PKCS12Container::CANameList(), certOrder);

		file = getTestFilesPath("full", "pem");
		X509Certificate::List full = X509Certificate::readPEM(file);
		assertTrue (full.size() == 3);
		fullCert(full[0]);
		full.erase(full.begin());
		assertTrue (full.size() == 2);

		certOrder.clear();
		for(int i = 0; i < full.size(); ++i) certOrder.push_back(i);
		fullList(full, PKCS12Container::CANameList(), certOrder);

		TemporaryFile tmpFile2;
		X509Certificate::writePEM(tmpFile2.path(), full);

		full.clear();
		full = X509Certificate::readPEM(tmpFile2.path());
		fullList(full, PKCS12Container::CANameList(), certOrder);
	}
	catch (Poco::Exception& ex)
	{
		std::cerr << ex.displayText() << std::endl;
		throw;
	}
}


void PKCS12ContainerTest::testPEMReadCorrupt()
{
	ErrorQueueCleaner cleaner;
	ERR_clear_error();

	const X509Certificate::List certs = X509Certificate::readPEM(getTestFilesPath("certs-only", "pem"));
	assertTrue (certs.size() == 5);
	assertTrue (ERR_peek_error() == 0);

	const std::string corruptEntries[] =
	{
		"-----BEGIN CERTIFICATE-----\nAAAA\n-----END CERTIFICATE-----\n", // not a certificate
		"-----BEGIN CERTIFICATE-----\nMIIB\n" // no end line
	};
	for (const auto& entry: corruptEntries)
	{
		TemporaryFile tmpFile;
		X509Certificate::writePEM(tmpFile.path(), certs);
		std::ofstream ostr(tmpFile.path(), std::ios::app);
		ostr << entry;
		ostr.close();
		try
		{
			X509Certificate::readPEM(tmpFile.path());
			fail("corrupt entry after valid certificates - must throw");
		}
		catch (OpenSSLException&)
		{
		}
		assertTrue (ERR_peek_error() == 0);
	}
}


void PKCS12ContainerTest::testIssuedBy()
{
	ErrorQueueCleaner cleaner;
	ERR_clear_error();

	const X509Certificate::List chain = X509Certificate::readPEM(getTestFilesPath("full", "pem"));
	assertTrue (chain.size() == 3);
	assertTrue (chain[0].issuedBy(chain[1]));
	assertTrue (chain[1].issuedBy(chain[2]));
	assertTrue (chain[2].issuedBy(chain[2]));
	assertTrue (ERR_peek_error() == 0);
	assertFalse (chain[0].issuedBy(chain[2]));
	assertFalse (chain[1].issuedBy(chain[0]));
	assertTrue (ERR_peek_error() == 0);
}


void PKCS12ContainerTest::testPEMWriteDeviceFull()
{
#if POCO_OS == POCO_OS_LINUX
	ErrorQueueCleaner cleaner;
	ERR_clear_error();

	// Every write to /dev/full fails with ENOSPC; other platforms have no such device.
	const std::string deviceFull("/dev/full");
	if (!File(deviceFull).exists()) return;

	const X509Certificate::List certs = X509Certificate::readPEM(getTestFilesPath("certs-only", "pem"));
	const X509Certificate::List oneCert(1, certs[0]);
	try
	{
		X509Certificate::writePEM(deviceFull, oneCert);
		fail("nothing can be written - must throw");
	}
	catch (OpenSSLException&)
	{
	}
	assertTrue (ERR_peek_error() == 0);

	try
	{
		certs[0].save(deviceFull);
		fail("nothing can be written - must throw");
	}
	catch (Poco::WriteFileException&)
	{
	}
	assertTrue (ERR_peek_error() == 0);
#endif
}


void PKCS12ContainerTest::setUp()
{
}


void PKCS12ContainerTest::tearDown()
{
}


std::string PKCS12ContainerTest::getTestFilesPath(const std::string& name, const std::string& ext)
{
	std::ostringstream ostr;
	ostr << "data/" << name << '.' << ext;
	std::string fileName(ostr.str());
	Poco::Path path(fileName);
	if (Poco::File(path).exists())
	{
		return fileName;
	}

	ostr.str("");
	ostr << "/Crypto/testsuite/data/" << name << '.' << ext;
	fileName = Poco::Environment::get("POCO_BASE") + ostr.str();
	path = fileName;

	if (!Poco::File(path).exists())
	{
		std::cerr << "Can't find " << fileName << std::endl;
		throw Poco::NotFoundException("cannot locate directory containing valid Crypto test files");
	}
	return fileName;
}


PKCS12Container PKCS12ContainerTest::createContainer(EVP_PKEY* pKey, X509* pCert, const std::string& password)
{
	std::unique_ptr<PKCS12, decltype(&PKCS12_free)> pPKCS12(PKCS12_create(password.c_str(), nullptr, pKey, pCert,
		nullptr, 0, 0, 0, 0, 0), PKCS12_free);
	std::unique_ptr<BIO, decltype(&BIO_free)> pBIO(BIO_new(BIO_s_mem()), BIO_free);
	if (pPKCS12 == nullptr || pBIO == nullptr || i2d_PKCS12_bio(pBIO.get(), pPKCS12.get()) != 1)
		throw OpenSSLException("cannot create PKCS #12 test data");
	char* pData = nullptr;
	const long size = BIO_get_mem_data(pBIO.get(), &pData);
	std::istringstream istr(std::string(pData, static_cast<std::size_t>(size)));
	return PKCS12Container(istr, password);
}


CppUnit::Test* PKCS12ContainerTest::suite()
{
	CppUnit::TestSuite* pSuite = new CppUnit::TestSuite("PKCS12ContainerTest");

	CppUnit_addTest(pSuite, PKCS12ContainerTest, testMissingFile);
	CppUnit_addTest(pSuite, PKCS12ContainerTest, testFullPKCS12);
	CppUnit_addTest(pSuite, PKCS12ContainerTest, testCertsOnlyPKCS12);
	CppUnit_addTest(pSuite, PKCS12ContainerTest, testCopyWithoutKey);
	CppUnit_addTest(pSuite, PKCS12ContainerTest, testCopyWithoutCertificate);
	CppUnit_addTest(pSuite, PKCS12ContainerTest, testCopyMovedFrom);
	CppUnit_addTest(pSuite, PKCS12ContainerTest, testSelfAssignment);
	CppUnit_addTest(pSuite, PKCS12ContainerTest, testPEMReadWrite);
	CppUnit_addTest(pSuite, PKCS12ContainerTest, testPEMReadCorrupt);
	CppUnit_addTest(pSuite, PKCS12ContainerTest, testIssuedBy);
	CppUnit_addTest(pSuite, PKCS12ContainerTest, testPEMWriteDeviceFull);

	return pSuite;
}
