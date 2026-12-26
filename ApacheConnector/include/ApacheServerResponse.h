//
// ApacheServerResponse.h
//
// Copyright (c) 2006-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ApacheConnector_ApacheServerResponse_INCLUDED
#define ApacheConnector_ApacheServerResponse_INCLUDED


#include "ApacheConnector.h"
#include "ApacheStream.h"
#include "Poco/Net/Net.h"
#include "Poco/Net/HTTPServerResponse.h"


class ApacheServerRequest;


class ApacheServerResponse: public Poco::Net::HTTPServerResponse
	/// This subclass of HTTPResponse is used for
	/// representing server-side HTTP responses for apache.
	///
	/// A ApacheServerResponse is passed to the
	/// handleRequest() method of HTTPRequestHandler.
	///
	/// handleRequest() must set a status code
	/// and optional reason phrase, set headers
	/// as necessary, and provide a message body.
{
public:
	explicit ApacheServerResponse(ApacheServerRequest* pRequest);
		/// Creates the ApacheServerResponse.

	~ApacheServerResponse() override;
		/// Destroys the ApacheServerResponse.

	void sendContinue() override;
		/// Sends a 100 Continue response to the
		/// client.

	void sendErrorResponse(int status);
		/// Sends an error response with the given
		/// status back to the client.

	void abort();
		/// Ends a response that has been started but not completed, so
		/// that a client of HTTP/1.1 or later can detect it. The client
		/// receives an error response instead if Apache has not sent
		/// the headers yet.
		///
		/// Does nothing after sendFile(), sendBuffer() or redirect().

	std::ostream& send() override;
		/// Sends the response header to the client and
		/// returns an output stream for sending the
		/// response body.
		///
		/// The returned stream is valid until the response
		/// object is destroyed.
		///
		/// The connection is closed after the response if the
		/// Content-Length header has been set.
		///
		/// Must not be called after sendFile(), sendBuffer()
		/// or redirect() has been called.

	void sendFile(const std::string& path, const std::string& mediaType) override;
		/// Sends the response header to the client, followed
		/// by the content of the given file.
		///
		/// Must not be called after send(), sendBuffer()
		/// or redirect() has been called.
		///
		/// Throws a FileNotFoundException if the file
		/// cannot be found, or an OpenFileException if
		/// the file cannot be opened.

	void sendBuffer(const void* pBuffer, std::size_t length) override;
		/// Sends the response header to the client, followed
		/// by the contents of the given buffer.
		///
		/// The Content-Length header of the response is set
		/// to length and chunked transfer encoding is disabled.
		///
		/// If both the HTTP message header and body (from the
		/// given buffer) fit into one single network packet, the
		/// complete response can be sent in one network packet.
		///
		/// Must not be called after send(), sendFile()
		/// or redirect() has been called.

	void redirect(const std::string& uri, Poco::Net::HTTPResponse::HTTPStatus status) override;
		/// Sets the status code, which must be one of
		/// HTTP_MOVED_PERMANENTLY (301), HTTP_FOUND (302),
		/// or HTTP_SEE_OTHER (303),
		/// and sets the "Location" header field
		/// to the given URI, which according to
		/// the HTTP specification, must be absolute.
		///
		/// Must not be called after send() has been called.

	void requireAuthentication(const std::string& realm) override;
		/// Sets the status code to 401 (Unauthorized)
		/// and sets the "WWW-Authenticate" header field
		/// according to the given realm.

	[[nodiscard]] bool sent() const override;
		/// Returns true if the response (header) has been sent.

private:
	void initApacheOutputStream();
		/// Initializes the ApacheOutputStram

	ApacheOutputStream* _pStream = nullptr;
	ApacheRequestRec*   _pApacheRequest;
	bool _complete = false;
};


//
// inlines
//
inline bool ApacheServerResponse::sent() const
{
	return _pStream != nullptr;
}


#endif // ApacheConnector_ApacheServerResponse_INCLUDED
