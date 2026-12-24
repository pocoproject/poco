//
// ApacheServerRequest.h
//
// Copyright (c) 2006-2011, Applied Informatics Software Engineering GmbH.
// and Contributors.
//
// SPDX-License-Identifier:	BSL-1.0
//


#ifndef ApacheConnector_ApacheServerRequest_INCLUDED
#define ApacheConnector_ApacheServerRequest_INCLUDED


#include "ApacheConnector.h"
#include "ApacheStream.h"
#include "Poco/Net/HTTPServerRequest.h"
#include <set>


class ApacheServerResponse;


class ApacheServerRequest: public Poco::Net::HTTPServerRequest
{
public:
	ApacheServerRequest(
		ApacheRequestRec* pApacheRequest,
		const char* serverName,
		int serverPort,
		const char* clientName,
		int clientPort);
		/// Creates a new ApacheServerRequest.

	~ApacheServerRequest() override;
		/// Destroys the ApacheServerRequest.

	[[nodiscard]] std::istream& stream() override;
		/// Returns the input stream for reading
		/// the request body.
		///
		/// The stream is valid until the HTTPServerRequest
		/// object is destroyed.

	[[nodiscard]] bool expectContinue() const;
		/// Returns true if the client expects a
		/// 100 Continue response.

	[[nodiscard]] const Poco::Net::SocketAddress& clientAddress() const override;
		/// Returns the client's address.

	[[nodiscard]] const Poco::Net::SocketAddress& serverAddress() const override;
		/// Returns the server's address.

	[[nodiscard]] const Poco::Net::HTTPServerParams& serverParams() const override;
		/// Returns a reference to the server parameters.

	[[nodiscard]] Poco::Net::HTTPServerResponse& response() const override;
		/// Returns a reference to the associated response

	[[nodiscard]] bool secure() const override;
		/// Returns true if the request is using a secure
		/// connection. Returns false if no secure connection
		/// is used, or if it is not known whether a secure
		/// connection is used.

protected:
	void setResponse(ApacheServerResponse* pResponse);

private:
	ApacheRequestRec*        _pApacheRequest;
	ApacheServerResponse*    _pResponse = nullptr;
	ApacheInputStream*       _pStream;
	Poco::Net::SocketAddress _serverAddress;
	Poco::Net::SocketAddress _clientAddress;

	friend class ApacheServerResponse;
};


//
// inlines
//
inline std::istream& ApacheServerRequest::stream()
{
	poco_check_ptr (_pStream);

	return *_pStream;
}


inline const Poco::Net::SocketAddress& ApacheServerRequest::clientAddress() const
{
	return _clientAddress;
}


inline const Poco::Net::SocketAddress& ApacheServerRequest::serverAddress() const
{
	return _serverAddress;
}


#endif // ApacheConnector_ApacheServerRequest_INCLUDED
