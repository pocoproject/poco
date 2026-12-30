//
// ApacheConnectorTest.h
//
// Definition of the ApacheConnectorTest class.
//
// Copyright (c) 2026, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ApacheConnectorTest_INCLUDED
#define ApacheConnectorTest_INCLUDED


#include "Poco/Net/HTTPClientSession.h"
#include "Poco/Net/HTTPRequest.h"
#include "Poco/Net/HTTPResponse.h"
#include "Poco/ProcessRunner.h"
#include "Poco/TemporaryFile.h"
#include "Poco/Types.h"
#include "CppUnit/TestCase.h"
#include <memory>
#include <string>


class ApacheConnectorTest: public CppUnit::TestCase
	/// Runs mod_poco with the handlers of TestHandlers.cpp in an
	/// Apache httpd, one for every test, and checks the responses.
{
public:
	ApacheConnectorTest() = delete;
	explicit ApacheConnectorTest(const std::string& name);
	~ApacheConnectorTest() override;

	void setUp() override;
	void tearDown() override;

	void testSendBufferContentType();
	void testSendContentType();
	void testSendFileContentType();
	void testFilteredContentType();
	void testSendBufferLength();
	void testSendMissingFile();
	void testSendDirectory();
	void testSendLargeFile();
	void testChunkedTransferEncoding();
	void testResponseHeaders();
	void testKeepAlive();
	void testConnectionClose();
	void testContentLengthClosesConnection();
	void testHandlerReceivesRequest();
	void testRedirect();
	void testRequireAuthentication();
	void testHandlerException();
	void testExceptionInShortResponse();
	void testExceptionInLongResponse();
	void testExceptionInCachedResponse();
	void testExceptionAfterResponse();
	void testHandlerPaths();
	void testUnhandledURI();
	void testLogMessage();

	static CppUnit::Test* suite();

private:
	void startApache();
		/// Starts Apache on a free port and returns when it accepts connections.

	void writeConfiguration() const;
		/// Writes the configuration file of Apache.

	[[nodiscard]] std::string readErrorLog() const;
		/// Returns the content of the error log, which is
		/// empty if Apache has not created the file.

	static std::string sendRequest(
		Poco::Net::HTTPClientSession& session,
		Poco::Net::HTTPRequest& request,
		Poco::Net::HTTPResponse& response,
		const std::string& body = "");
		/// Sends the request, receives the response and returns its body.

	std::string sendRequest(
		Poco::Net::HTTPRequest& request,
		Poco::Net::HTTPResponse& response,
		const std::string& body = "") const;
		/// Does the same on a new connection.

	void requestFile(const std::string& method, const std::string& name, Poco::Net::HTTPResponse& response) const;
		/// Requests a file of the test directory.

	static void checkClosed(Poco::Net::HTTPClientSession& session);
		/// Checks that Apache closes the connection.

	void checkContentType(
		const std::string& uri,
		const std::string& expectedBody,
		const std::string& encoding = "identity");
		/// Checks that content types of different lengths arrive unchanged,
		/// together with the body, in responses with the given content encoding.

	Poco::TemporaryFile _directory;
	Poco::UInt16 _port = 0;
	std::unique_ptr<Poco::ProcessRunner> _pApache;
};


#endif // ApacheConnectorTest_INCLUDED
